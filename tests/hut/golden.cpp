// The golden sessions: tests/hut/golden/*.jsonl as nhl_server.py --record writes them (one JSON
// line per packet), and a *.dump beside each with the text tdf.dump prints for every packet.
//
// For each Blaze packet: the frame reads back whole, the header re-frames to the same bytes, the
// body decodes, encodes again byte for byte, and Dump matches Python's.

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "blaze.h"
#include "check.h"
#include "tdf.h"

namespace fs = std::filesystem;
using namespace nhllegacy::hut;

namespace {

struct Line {
  long seq = 0;
  long conn = 0;
  long port = 0;
  std::string dir;
  std::string hex;
  bool http = false;
};

// The lines are flat objects of numbers and strings written by json.dumps; a small reader is
// enough, with \n \r \t \" \\ and \uXXXX escapes understood.
bool ParseLine(const std::string& text, Line& out, std::string& error) {
  std::size_t i = 0;
  const auto ws = [&] { while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\r')) ++i; };
  const auto string = [&](std::string& s) {
    if (i >= text.size() || text[i] != '"') return false;
    ++i;
    s.clear();
    while (i < text.size() && text[i] != '"') {
      char c = text[i++];
      if (c == '\\' && i < text.size()) {
        const char e = text[i++];
        if (e == 'n') s += '\n';
        else if (e == 'r') s += '\r';
        else if (e == 't') s += '\t';
        else if (e == 'u' && i + 4 <= text.size()) {
          const unsigned cp = static_cast<unsigned>(std::stoul(text.substr(i, 4), nullptr, 16));
          i += 4;
          if (cp < 0x80) s += static_cast<char>(cp);
          else if (cp < 0x800) { s += static_cast<char>(0xC0 | (cp >> 6)); s += static_cast<char>(0x80 | (cp & 0x3F)); }
          else { s += static_cast<char>(0xE0 | (cp >> 12)); s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); s += static_cast<char>(0x80 | (cp & 0x3F)); }
        } else s += e;
      } else s += c;
    }
    if (i >= text.size()) return false;
    ++i;
    return true;
  };
  ws();
  if (i >= text.size() || text[i++] != '{') { error = "not an object"; return false; }
  for (;;) {
    ws();
    if (i < text.size() && text[i] == '}') return true;
    std::string key;
    if (!string(key)) { error = "bad key"; return false; }
    ws();
    if (i >= text.size() || text[i++] != ':') { error = "no colon"; return false; }
    ws();
    if (i < text.size() && text[i] == '"') {
      std::string value;
      if (!string(value)) { error = "bad string"; return false; }
      if (key == "dir") out.dir = value;
      else if (key == "hex") out.hex = value;
      else if (key == "http") out.http = true;
    } else {
      const std::size_t start = i;
      while (i < text.size() && (std::isdigit(static_cast<unsigned char>(text[i])) || text[i] == '-')) ++i;
      if (start == i) { error = "bad number"; return false; }
      const long n = std::stol(text.substr(start, i - start));
      if (key == "seq") out.seq = n;
      else if (key == "conn") out.conn = n;
      else if (key == "port") out.port = n;
    }
    ws();
    if (i < text.size() && text[i] == ',') ++i;
  }
}

std::string ReadAll(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

// The .dump file: for each packet, a line "== seq N" then the dump text, in packet order.
std::map<long, std::string> ReadDumps(const fs::path& path) {
  std::map<long, std::string> dumps;
  std::istringstream in(ReadAll(path));
  std::string line, current;
  long seq = -1;
  const auto flush = [&] {
    if (seq >= 0) {
      if (!current.empty() && current.back() == '\n') current.pop_back();
      dumps[seq] = current;
    }
    current.clear();
  };
  while (std::getline(in, line)) {
    if (line.rfind("== seq ", 0) == 0) {
      flush();
      seq = std::stol(line.substr(7));
    } else {
      current += line + "\n";
    }
  }
  flush();
  return dumps;
}

int RunSession(const fs::path& path) {
  const std::string name = path.filename().string();
  const auto dumps = ReadDumps(fs::path(path).replace_extension(".dump"));
  std::istringstream in(ReadAll(path));
  std::string text;
  int packets = 0;
  long expected_seq = 1;
  std::map<long, blaze::FrameReader> readers;  // one stream per connection and direction
  while (std::getline(in, text)) {
    if (text.empty()) continue;
    Line line;
    std::string error;
    CHECK_MSG(ParseLine(text, line, error), name + ": " + error + ": " + text.substr(0, 80));
    if (!error.empty()) continue;
    CHECK_EQ(line.seq, expected_seq);
    expected_seq = line.seq + 1;
    CHECK(line.dir == "in" || line.dir == "out");
    if (line.http) continue;

    const auto wire = hut_test::FromHex(line.hex);
    const std::string where = name + " seq " + std::to_string(line.seq);
    blaze::FrameReader reader;
    reader.Feed(wire);
    auto frame = reader.Next();
    CHECK_MSG(frame.has_value(), where + ": no whole frame");
    if (!frame) continue;
    CHECK_MSG(reader.buffered() == 0 && !reader.failed(), where + ": bytes left over");
    CHECK_EQ(blaze::EncodeFrame(frame->header, frame->body), wire);

    auto fields = tdf::Decode(frame->body);
    CHECK_MSG(fields.ok(), where + ": " + fields.error());
    if (!fields) continue;
    CHECK_MSG(tdf::Encode(*fields) == frame->body, where + ": re-encoding differs");
    const auto it = dumps.find(line.seq);
    CHECK_MSG(it != dumps.end(), where + ": no dump");
    if (it != dumps.end()) CHECK_EQ(tdf::Dump(*fields), it->second);
    ++packets;
  }
  std::printf("%-40s %d packets\n", name.c_str(), packets);
  return packets;
}

}  // namespace

int RunGolden(const std::string& directory) {
  std::vector<fs::path> files;
  for (const auto& e : fs::directory_iterator(directory)) {
    if (e.path().extension() == ".jsonl") files.push_back(e.path());
  }
  std::sort(files.begin(), files.end());
  int sessions = 0, total = 0;
  for (const auto& f : files) {
    total += RunSession(f);
    ++sessions;
  }
  std::printf("%d packets\n", total);
  return sessions;
}
