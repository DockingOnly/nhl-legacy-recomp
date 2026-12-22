// hut-tests: the HUT server's host-only tests.
//
//   hut-tests                    the unit tests
//   hut-tests --golden DIR       the golden sessions in DIR (*.jsonl, with their .dump files)
//   hut-tests --replay DIR [component...]
//                                the golden sessions' requests through the C++ handlers; with
//                                components (hex), only their replies are checked
//   hut-tests --list             the tests' names
//   hut-tests NAME...            only the named unit tests
//
// Exit code: 0 when every check passed, else 1.

#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "check.h"

int RunGolden(const std::string& directory);  // golden.cpp
int RunReplay(const std::string& directory, const std::set<int>& only);  // replay.cpp

int main(int argc, char** argv) {
  std::string golden, replay;
  std::vector<std::string> names;
  bool list = false;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--golden") && i + 1 < argc) golden = argv[++i];
    else if (!std::strcmp(argv[i], "--replay") && i + 1 < argc) replay = argv[++i];
    else if (!std::strcmp(argv[i], "--list")) list = true;
    else names.push_back(argv[i]);
  }
  if (list) {
    for (const auto& c : hut_test::Registry()) std::printf("%s\n", c.name);
    return 0;
  }
  if (!golden.empty()) {
    const int sessions = RunGolden(golden);
    std::printf("golden: %d sessions, %d checks, %d failed\n", sessions, hut_test::Checks(), hut_test::Failures());
    return hut_test::Failures() == 0 && sessions > 0 ? 0 : 1;
  }
  if (!replay.empty()) {
    std::set<int> only;
    for (const auto& n : names) only.insert(std::stoi(n, nullptr, 16));
    const int requests = RunReplay(replay, only);
    std::printf("replay: %d requests, %d checks, %d failed\n", requests, hut_test::Checks(), hut_test::Failures());
    return hut_test::Failures() == 0 && requests > 0 ? 0 : 1;
  }
  int ran = 0;
  for (const auto& c : hut_test::Registry()) {
    if (!names.empty()) {
      bool wanted = false;
      for (const auto& n : names) wanted |= n == c.name;
      if (!wanted) continue;
    }
    const int before = hut_test::Failures();
    c.fn();
    ++ran;
    std::printf("%s %s\n", hut_test::Failures() == before ? "ok  " : "FAIL", c.name);
  }
  std::printf("unit: %d tests, %d checks, %d failed\n", ran, hut_test::Checks(), hut_test::Failures());
  return hut_test::Failures() == 0 && ran > 0 ? 0 : 1;
}
