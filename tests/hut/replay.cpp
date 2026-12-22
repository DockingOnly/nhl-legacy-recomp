// hut-tests --replay DIR [component...]: the golden sessions' requests through the C++ handlers.
//
// Each session starts from an empty save (1000 coins) with the goldens' clock (1767225600) and Blaze port
// 10041, as nhl_server.py --replay does. The frames the dispatcher makes must be the recording's,
// byte for byte; a difference prints both as Dump trees. Naming components (hex, "864") checks only
// those, and prints how many packets the others would have had wrong. A minus ("-864") leaves the
// component out instead: "--replay DIR -864" checks everything but HUT.

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>

#include "check.h"
#include "deck.h"
#include "fixtures.h"

namespace fs = std::filesystem;
using namespace nhllegacy::hut;

namespace {

// The value of a key in a --record line: numbers and hex text only, so no escapes to undo.
std::string Get(const std::string& line, const std::string& key) {
  const std::size_t at = line.find("\"" + key + "\": ");
  if (at == std::string::npos) return {};
  std::size_t start = at + key.size() + 4;
  if (line[start] == '"') {
    ++start;
    return line.substr(start, line.find('"', start) - start);
  }
  return line.substr(start, line.find_first_of(",}", start) - start);
}

std::optional<blaze::Frame> Read(const blaze::Bytes& bytes) {
  blaze::FrameReader reader;
  reader.Feed(bytes);
  return reader.Next();
}

std::string Tree(const blaze::Bytes& bytes) {
  const auto frame = Read(bytes);
  if (!frame) return "(no whole frame)";
  const auto fields = tdf::Decode(frame->body);
  char head[96];
  std::snprintf(head, sizeof head, "component %#x command %#x type %#x error %#x id %u\n", frame->header.component,
                frame->header.command, frame->header.type, frame->header.error, frame->header.id);
  return head + (fields ? tdf::Dump(*fields) : "(" + fields.error() + ")");
}

}  // namespace

int RunReplay(const std::string& directory, const std::set<int>& only) {
  const bool names_wanted = std::any_of(only.begin(), only.end(), [](int c) { return c > 0; });
  const auto wanted = [&](int c) { return !only.contains(-c) && (!names_wanted || only.contains(c)); };
  std::vector<fs::path> files;
  for (const auto& e : fs::directory_iterator(directory))
    if (e.path().extension() == ".jsonl") files.push_back(e.path());
  std::sort(files.begin(), files.end());
  int requests = 0;
  for (const fs::path& path : files) {
    hut_test::Fixture f;
    f.ctx.catalog = nullptr;
    f.save.fresh.credits = 1000;  // hut.py's STARTING_CREDITS
    // The deck a session starts with, if it has one: <session>.deck.json.
    hut_test::LoadDeck(fs::path(path).replace_extension(".deck.json").string(), f);
    RegisterAll(f.d, f.ctx);
    std::map<int, Session> sessions;
    std::ifstream in(path);
    std::string line;
    std::vector<std::string> lines;
    while (std::getline(in, line))
      if (!line.empty() && line.find("\"http\"") == std::string::npos) lines.push_back(line);
    std::map<int, int> skipped;
    for (std::size_t n = 0; n < lines.size(); ++n) {
      if (Get(lines[n], "dir") != "in") continue;
      const auto request = Read(hut_test::FromHex(Get(lines[n], "hex")));
      if (!request) continue;
      std::vector<blaze::Bytes> expected;
      for (std::size_t k = n + 1; k < lines.size() && Get(lines[k], "dir") == "out"; ++k)
        expected.push_back(hut_test::FromHex(Get(lines[k], "hex")));
      const std::vector<blaze::Bytes> made = f.d.Handle(sessions[std::stoi(Get(lines[n], "conn"))], *request);
      ++requests;
      const int component = request->header.component;
      if (!wanted(component)) {
        if (made != expected) ++skipped[component];
        continue;
      }
      const std::string where = path.filename().string() + " seq " + Get(lines[n], "seq") + ", " +
                                f.d.Describe(request->header.component, request->header.command);
      CHECK_MSG(made.size() == expected.size(), where + ": " + std::to_string(made.size()) + " frames, not " +
                                                    std::to_string(expected.size()));
      for (std::size_t k = 0; k < std::min(made.size(), expected.size()); ++k)
        CHECK_MSG(made[k] == expected[k],
                  where + "\n--- expected\n" + Tree(expected[k]) + "\n--- made\n" + Tree(made[k]));
    }
    for (const auto& [component, count] : skipped)
      std::printf("%s: %d requests to component %#x not checked and different\n",
                  path.filename().string().c_str(), count, component);
  }
  return requests;
}
