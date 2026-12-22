// The HUT save folder (src/hut/save*.cpp). Everything is written under a folder of each test's own
// in the temp folder.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "check.h"
#include "save.h"
#include "save_format.h"

#ifdef _WIN32
#include <windows.h>
#include <sddl.h>
#endif

using namespace nhllegacy::hut;
namespace fs = std::filesystem;

namespace {

constexpr i64 kXuid = static_cast<i64>(0xE000012345678ABCull);  // the top bit set, as LIVE's are
const char* const kName = "E000012345678ABC.hut";

struct Temp {
  fs::path root, folder;
  Temp() {
    std::random_device random;
    root = fs::temp_directory_path() / std::format("nhllegacy-hut-save-{:08x}{:08x}", random(), random());
    fs::create_directories(root);
    folder = root / fs::path(u8"Jörg's 保存 ☃") / "hut";  // made by the first commit
  }
  ~Temp() {
    std::error_code error;
    fs::remove_all(root, error);
  }
  fs::path File(const char* suffix = "") const { return folder / (std::string(kName) + suffix); }
};

struct Logged {
  std::vector<std::pair<LogLevel, std::string>> lines;
  LogFn Fn() {
    return [this](LogLevel level, std::string_view text) { lines.emplace_back(level, text); };
  }
  int Count(std::string_view part) const {
    int n = 0;
    for (const auto& [level, text] : lines) n += text.find(part) != std::string::npos;
    return n;
  }
};

tdf::Bytes Slurp(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return tdf::Bytes(std::istreambuf_iterator<char>(file), {});
}

void Spit(const fs::path& path, const tdf::Bytes& bytes) {
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

int Aside(const Temp& t, const char* why) {
  int n = 0;
  std::error_code error;
  for (const auto& entry : fs::directory_iterator(t.folder, error))
    n += entry.path().filename().u8string().find(std::u8string(why, why + std::strlen(why))) != std::u8string::npos;
  return n;
}

// Every member of a card set to something of its own.
Card FullCard(int n) {
  Card c;
  c.dbid = 0x01000000 + n;
  c.deck = kDeckStickerBook;
  c.sub = n % 6;
  c.position = n % 6;
  c.rating = 60 + n % 39;
  c.level = 1 + n % 3;
  c.rare = n % 2;
  c.free = n % 3 == 0;
  c.totw = n % 5 == 0;
  c.team = 1 + n % 30;
  c.original_team = 2 + n % 30;
  c.jersey = 1 + n % 98;
  c.captaincy = n % 3;
  c.contract = 7 + n % 9;
  c.career = 82;
  c.injury_type = 3;
  c.injury_games = 4;
  c.form = -2;
  c.training_slots = 5;
  c.training_used = 6;
  c.training_duration = 8;
  c.state = 9;
  c.price = 250 + n;
  c.salary = 100000 + n;
  c.owners = 2;
  c.issued = 1'700'000'000'000 + n;
  c.attributes = {1, 2, 3, 4, 99};
  c.stats = {n, 1, 0, -1, 5};
  c.training = {0, 0, 7, 0, 0};
  c.boosts = {{35, 4}, {0, -1}};
  c.strings = {"Zdeno", "Ch\xc3\xa1ra"};
  c.birth_month = 3;
  c.birth_day = 18;
  c.available = n % 7 != 0;
  c.roster_position = n % 5, c.roster_jersey = n % 99, c.roster_captaincy = n % 2;
  return c;
}

PlayerSave FullSave(int cards = 1000) {
  PlayerSave p;
  p.created = 1'750'000'000;
  p.roster = "ROSTER 2026-27";
  p.credits = 9'000'000'000;
  p.version_escrow = 3, p.version_general = 4, p.version_unassigned = 5;
  p.gamer_info = {tdf::S("NAME", "The Testers"), tdf::S("TMAB", "TST"), tdf::Struct("NONE", {}),
                  tdf::Ints("ZERO", {}), tdf::I("XUID", kXuid)};
  for (int n = 0; n < cards; ++n) p.AddCard(FullCard(n));
  Squad s;
  s.id = p.next_squad_id++;
  s.name = "First";
  for (int i = 0; i < kSquadDressed; ++i) s.players[i] = i + 1;
  for (int i = 0; i < kSquadLines; ++i) s.lines[i] = i % 3 ? i % kSquadDressed : kNoCard;
  s.rating = 80, s.offense = 81, s.defense = 79, s.goalie = 85, s.chemistry = 50, s.formation = 2;
  s.manager = 11, s.patent = 12, s.salary = 13;
  p.squads.push_back(s);
  p.active_squad = s.id;
  p.settings = {{"FirstTimeFlag", "0"}, {"empty", ""}};
  p.sections["matches"] = {tdf::I("NEXT", 4), tdf::Structs("LIST", {}), tdf::B("RAW", tdf::Blob{0, 0, 255})};
  p.sections["store"] = {};
  return p;
}

// Writes `credits` = 1, then 2: the save holds 2 and the .bak holds 1.
void TwoCommits(const Temp& t) {
  auto store = OpenSaveFolder(t.folder, {});
  PlayerSave& p = store->Player(kXuid);
  p.created = 1;
  p.credits = 1;
  CHECK(store->Commit(kXuid));
  p.credits = 2;
  CHECK(store->Commit(kXuid));
}

i64 Load(const Temp& t, Logged& log) { return OpenSaveFolder(t.folder, log.Fn())->Player(kXuid).credits; }

}  // namespace

TEST(save_new_player) {
  Temp t;
  Logged log;
  auto store = OpenSaveFolder(t.folder, log.Fn());
  CHECK_EQ(store->Player(kXuid).created, i64{0});
  CHECK(!fs::exists(t.folder));  // nothing is made until something is written
  CHECK(log.lines.empty());
  CHECK(store->Commit(kXuid));  // also an untouched save
  CHECK(fs::exists(t.File()));
  CHECK(!fs::exists(t.File(".tmp")));
}

TEST(save_round_trip_1000_cards) {
  Temp t;
  const PlayerSave original = FullSave();
  double ms = 0;
  {
    auto store = OpenSaveFolder(t.folder, {});
    store->Player(kXuid) = original;
    CHECK(store->Commit(kXuid));  // the first makes the folder
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 10; ++i) CHECK(store->Commit(kXuid));
    ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 10;
  }
  std::printf("     a commit of 1000 cards: %.1f ms, %llu bytes\n", ms,
              static_cast<unsigned long long>(fs::file_size(t.File())));
  CHECK(ms < 100);

  Logged log;
  auto store = OpenSaveFolder(t.folder, log.Fn());
  const PlayerSave& p = store->Player(kXuid);
  CHECK(log.lines.empty());
  CHECK(EncodeSave(p) == EncodeSave(original));
  CHECK_EQ(p.created, original.created);
  CHECK_EQ(p.roster, original.roster);
  CHECK_EQ(p.credits, original.credits);
  CHECK_EQ(p.version_escrow, i64{3});
  CHECK_EQ(p.version_general, i64{4});
  CHECK_EQ(p.version_unassigned, i64{5});
  CHECK_EQ(p.next_card_id, i64{1001});
  CHECK_EQ(p.next_squad_id, i64{2});
  CHECK_EQ(p.active_squad, i64{1});
  CHECK(p.settings == original.settings);
  CHECK_EQ(p.sections.size(), std::size_t{2});
  CHECK_EQ(p.sections.at("matches").size(), std::size_t{3});
  CHECK(p.sections.at("store").empty());
  CHECK_EQ(tdf::Int(p.gamer_info, "XUID"), kXuid);
  CHECK(tdf::Find(p.gamer_info, "NONE") != nullptr);
  CHECK(tdf::Find(p.gamer_info, "ZERO") != nullptr);
  CHECK_EQ(p.cards.size(), std::size_t{1000});
  for (std::size_t i = 0; i < p.cards.size() && i < 1000; ++i) {
    const Card &a = original.cards[i], &b = p.cards[i];
    CHECK(tdf::Encode(CardFields(a, 1)) == tdf::Encode(CardFields(b, 1)));
    CHECK(a.birth_month == b.birth_month && a.birth_day == b.birth_day && a.available == b.available &&
          a.level == b.level);
  }
  CHECK_EQ(p.squads.size(), std::size_t{1});
  const Squad &a = original.squads[0], &b = p.squads[0];
  CHECK(a.id == b.id && a.name == b.name && a.players == b.players && a.lines == b.lines);
  CHECK(a.rating == b.rating && a.offense == b.offense && a.defense == b.defense && a.goalie == b.goalie);
  CHECK(a.chemistry == b.chemistry && a.formation == b.formation && a.manager == b.manager &&
        a.patent == b.patent && a.salary == b.salary);
}

TEST(save_empty_round_trip) {
  PlayerSave out;
  out.credits = 5;
  CHECK(DecodeSave(EncodeSave(PlayerSave{}), out) == SaveRead::kOk);
  CHECK_EQ(out.credits, i64{0});
  CHECK(out.cards.empty() && out.squads.empty() && out.settings.empty() && out.sections.empty());
}

TEST(save_truncated_or_one_bad_byte) {
  PlayerSave small = FullSave(2), out;
  const tdf::Bytes good = EncodeSave(small);
  for (std::size_t size = 0; size < good.size(); ++size)
    CHECK(DecodeSave(std::span(good).first(size), out) == SaveRead::kDamaged);
  for (std::size_t at = 0; at < good.size(); ++at) {
    tdf::Bytes bad = good;
    bad[at] ^= 0x10;
    CHECK(DecodeSave(bad, out) == SaveRead::kDamaged);
  }

  for (const bool truncate : {true, false}) {
    Temp t;
    TwoCommits(t);
    tdf::Bytes bytes = Slurp(t.File());
    if (truncate) bytes.resize(bytes.size() / 2);
    else bytes[bytes.size() / 2] ^= 1;
    Spit(t.File(), bytes);
    Logged log;
    {
      auto store = OpenSaveFolder(t.folder, log.Fn());
      CHECK_EQ(store->Player(kXuid).credits, i64{1});  // the one before
      CHECK_EQ(Aside(t, ".damaged-"), 1);
      store->Player(kXuid).credits = 7;
      CHECK(store->Commit(kXuid));
    }
    CHECK_EQ(log.Count("damaged"), 1);
    CHECK_EQ(Load(t, log), i64{7});
    CHECK_EQ(Aside(t, ".damaged-"), 1);
  }
}

TEST(save_missing_main_file) {
  Temp t;
  TwoCommits(t);
  fs::remove(t.File());
  Logged log;
  CHECK_EQ(Load(t, log), i64{1});
  CHECK_EQ(log.Count("missing"), 1);
}

TEST(save_nothing_readable) {
  Temp t;
  TwoCommits(t);
  Spit(t.File(), {1, 2, 3});
  Spit(t.File(".bak"), {});
  Logged log;
  auto store = OpenSaveFolder(t.folder, log.Fn());
  CHECK_EQ(store->Player(kXuid).created, i64{0});
  CHECK_EQ(Aside(t, ".damaged-"), 2);
  CHECK(!fs::exists(t.File()));
  CHECK_EQ(log.Count("new save"), 1);
  CHECK(store->Commit(kXuid));
  CHECK_EQ(Aside(t, ".damaged-"), 2);
}

TEST(save_newer_version_is_left_alone) {
  for (const bool main : {true, false}) {
    Temp t;
    TwoCommits(t);
    const fs::path newer = t.File(main ? "" : ".bak");
    tdf::Bytes bytes = Slurp(newer);
    bytes[4] = kSaveVersion + 1;
    const u32 checksum = SaveChecksum(bytes);
    for (int i = 0; i < 4; ++i) bytes[16 + i] = static_cast<u8>(checksum >> (8 * i));
    Spit(newer, bytes);
    if (!main) fs::remove(t.File());
    Logged log;
    auto store = OpenSaveFolder(t.folder, log.Fn());
    CHECK_EQ(store->Player(kXuid).created, i64{0});  // in memory
    store->Player(kXuid).credits = 50;
    CHECK(!store->Commit(kXuid));
    CHECK(!store->Commit(kXuid));
    CHECK_EQ(store->Player(kXuid).credits, i64{50});
    CHECK(!store->Ready(kXuid));
    CHECK(Slurp(newer) == bytes);
    CHECK_EQ(log.Count("newer version"), 1);
    CHECK_EQ(log.lines.size(), std::size_t{1});
  }
}

TEST(save_leftover_temp_file) {
  Temp t;
  TwoCommits(t);
  Spit(t.File(".tmp"), {'N', 'H', 'U', 'T', 1});
  Logged log;
  {
    auto store = OpenSaveFolder(t.folder, log.Fn());
    CHECK_EQ(store->Player(kXuid).credits, i64{2});
    CHECK(store->Commit(kXuid));
  }
  CHECK(log.lines.empty());
  CHECK(!fs::exists(t.File(".tmp")));
  // A first commit that died before its rename: a new save.
  Temp u;
  fs::create_directories(u.folder);
  Spit(u.File(".tmp"), {0, 1});
  CHECK_EQ(Load(u, log), i64{0});
}

TEST(save_folder_that_cannot_be_made) {
  Temp t;
  Spit(t.root / "taken", {});
  Logged log;
  auto store = OpenSaveFolder(t.root / "taken" / "hut", log.Fn());
  store->Player(kXuid).credits = 3;
  CHECK(!store->Commit(kXuid));
  CHECK(!store->Commit(kXuid));
  CHECK_EQ(store->Player(kXuid).credits, i64{3});
  CHECK_EQ(log.Count("couldn't be written"), 1);
  fs::remove(t.root / "taken");
  CHECK(store->Commit(kXuid));
  CHECK_EQ(log.Count("being written again"), 1);
  // Nothing in the log names a path or the player: it goes into problem reports.
  CHECK_EQ(log.Count("nhllegacy-hut"), 0);
  CHECK_EQ(log.Count("E000012345678ABC"), 0);
}

TEST(save_section_too_deep_is_not_written) {
  Temp t;
  TwoCommits(t);
  Logged log;
  auto store = OpenSaveFolder(t.folder, log.Fn());
  Fields deep;
  for (int i = 0; i < 40; ++i) deep = {tdf::Struct("IN", deep)};
  store->Player(kXuid).sections["deep"] = deep;
  CHECK(!store->Commit(kXuid));
  CHECK_EQ(Load(t, log), i64{2});
}

#ifdef _WIN32

TEST(save_read_only_folder) {
  Temp t;
  TwoCommits(t);
  const auto access = [&](const wchar_t* sddl) {
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    const bool ok = ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &descriptor, nullptr) &&
                    SetFileSecurityW(t.folder.c_str(), DACL_SECURITY_INFORMATION, descriptor);
    LocalFree(descriptor);
    return ok;
  };
  Logged log;
  auto store = OpenSaveFolder(t.folder, log.Fn());
  store->Player(kXuid).credits = 3;
  // No new files, no deleting or renaming what is there.
  CHECK(access(L"D:P(D;OICI;0x10046;;;WD)(A;OICI;FA;;;WD)"));
  CHECK(!store->Commit(kXuid));
  CHECK(!store->Commit(kXuid));
  CHECK_EQ(log.Count("couldn't be written"), 1);
  CHECK_EQ(Load(t, log), i64{2});
  CHECK(access(L"D:P(A;OICI;FA;;;WD)"));
  CHECK(store->Commit(kXuid));
  CHECK_EQ(Load(t, log), i64{3});
}

TEST(save_held_open_is_left_alone) {
  Temp t;
  TwoCommits(t);
  const HANDLE held = CreateFileW(t.File().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
  CHECK(held != INVALID_HANDLE_VALUE);
  Logged log;
  auto store = OpenSaveFolder(t.folder, log.Fn());
  CHECK_EQ(store->Player(kXuid).created, i64{0});
  CHECK(!store->Commit(kXuid));  // what was never read is never written over
  CHECK(!store->Ready(kXuid));
  CloseHandle(held);
  CHECK(!store->Commit(kXuid));
  CHECK_EQ(log.Count("can't be opened"), 1);
  CHECK_EQ(Load(t, log), i64{2});
  // The next visit reads it again, and from then on it is saved as ever.
  CHECK(store->Ready(kXuid));
  CHECK_EQ(store->Player(kXuid).credits, i64{2});
  store->Player(kXuid).credits = 5;
  CHECK(store->Commit(kXuid));
  CHECK_EQ(Load(t, log), i64{5});
}

TEST(save_failed_commit_is_written_at_the_end) {
  Temp t;
  TwoCommits(t);
  Logged log;
  std::vector<std::string> notices;
  auto store = OpenSaveFolder(t.folder, log.Fn(), [&](std::string_view text) { notices.emplace_back(text); });
  store->Player(kXuid).credits = 7;
  const HANDLE held = CreateFileW(t.File().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  CHECK(held != INVALID_HANDLE_VALUE);
  CHECK(!store->Commit(kXuid));
  CHECK(!store->Commit(kXuid));
  CHECK_EQ(notices.size(), std::size_t{1});  // the player is told, once
  CloseHandle(held);
  store.reset();
  CHECK_EQ(Load(t, log), i64{7});
}

TEST(save_folder_has_one_owner) {
  Temp t;
  auto mine = HoldSaveFolder(t.folder, std::chrono::milliseconds(0));
  CHECK(mine != nullptr);
  CHECK(HoldSaveFolder(t.folder, std::chrono::milliseconds(60)) == nullptr);
  mine.reset();
  CHECK(HoldSaveFolder(t.folder, std::chrono::milliseconds(0)) != nullptr);
  Spit(t.root / "file", {1});  // nothing can be written there, so there is nothing to keep apart
  CHECK(HoldSaveFolder(t.root / "file" / "hut", std::chrono::milliseconds(0)) != nullptr);
}

namespace {

// The kill test's other process: commits until it is killed (10 s at most).
void CommitForever(const wchar_t* folder, const wchar_t* event) {
  auto store = OpenSaveFolder(folder, {});
  PlayerSave& p = store->Player(kXuid);
  const HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, event);
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (std::chrono::steady_clock::now() < end) {
    ++p.credits;
    p.sections["kill"] = {tdf::I("SAME", p.credits)};
    if (store->Commit(kXuid)) SetEvent(ready);
  }
  std::exit(0);
}

}  // namespace

TEST(save_survives_being_killed) {
  wchar_t folder[1024], event[128];
  if (GetEnvironmentVariableW(L"HUT_SAVE_CHILD", folder, 1024) &&
      GetEnvironmentVariableW(L"HUT_SAVE_EVENT", event, 128))
    CommitForever(folder, event);

  Temp t;
  {
    auto store = OpenSaveFolder(t.folder, {});
    store->Player(kXuid) = FullSave(200);
    store->Player(kXuid).credits = 0;
    store->Player(kXuid).sections["kill"] = {tdf::I("SAME", 0)};
    CHECK(store->Commit(kXuid));
  }
  wchar_t exe[1024];
  GetModuleFileNameW(nullptr, exe, 1024);
  const std::wstring name = L"nhllegacy-hut-" + t.root.filename().wstring();
  const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, name.c_str());
  SetEnvironmentVariableW(L"HUT_SAVE_CHILD", t.folder.c_str());
  SetEnvironmentVariableW(L"HUT_SAVE_EVENT", name.c_str());

  std::mt19937 random(std::random_device{}());
  Logged log;
  i64 last = 0;
  int kills = 0, from_bak = 0;
  for (int round = 0; round < 60; ++round) {
    ResetEvent(ready);
    std::wstring command = L"\"" + std::wstring(exe) + L"\" save_survives_being_killed";
    STARTUPINFOW startup{sizeof startup};
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup,
                        &child))
      break;
    const HANDLE either[] = {ready, child.hProcess};
    const bool started = WaitForMultipleObjects(2, either, FALSE, 5000) == WAIT_OBJECT_0;
    // Spin: Sleep's steps are too coarse to land everywhere in a commit.
    const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(random() % 20000);
    while (std::chrono::steady_clock::now() < until) {}
    TerminateProcess(child.hProcess, 1);
    WaitForSingleObject(child.hProcess, 5000);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    if (!started) break;
    ++kills;

    from_bak += !fs::exists(t.File());
    auto store = OpenSaveFolder(t.folder, log.Fn());
    const PlayerSave& p = store->Player(kXuid);
    CHECK_EQ(p.cards.size(), std::size_t{200});
    CHECK(p.credits > last);
    CHECK(p.sections.contains("kill") && tdf::Int(p.sections.at("kill"), "SAME") == p.credits);
    last = p.credits;
  }
  SetEnvironmentVariableW(L"HUT_SAVE_CHILD", nullptr);
  SetEnvironmentVariableW(L"HUT_SAVE_EVENT", nullptr);
  CloseHandle(ready);
  CHECK_EQ(kills, 60);
  CHECK_EQ(Aside(t, ".damaged-"), 0);
  CHECK_EQ(log.Count("damaged"), 0);
  std::printf("     %d kills, %lld commits, %d left only the .bak\n", kills, static_cast<long long>(last), from_bak);
}

#endif  // _WIN32

TEST(save_brings_over_the_python_save) {
  Temp t;
  fs::create_directories(t.folder);
  const std::string json = R"({
 "version": 1,
 "users": {
  "00000000000F4241": {
   "created": 1750000000, "credits": 1234, "versions": {"VGEN": 7, "VESC": 2, "VUNA": 3},
   "gamer_info": {"NAME": "Jos\u00e9 \ud83c\udfd2", "TMAB": "JOS", "LIST": [], "IN": {"A": -1}},
   "cards": [{"CID": 1, "DBID": 16777217, "CDTP": 7, "SUB": 2, "RTNG": 88, "STRD": ["A", "B"],
              "ATTR": [1, 2, 3, 4, 5], "AIAT": [{"ABVL": 2, "ATID": 9}]}],
   "next_card_id": 2,
   "squads": [{"SQID": 1, "NAME": "S", "PLRS": [1, 0], "LINE": [0, -1], "RTNG": 88}],
   "next_squad_id": 2, "active_squad": 1, "packs_opened": [], "deck_seeded": "R1"
  }
 },
 "util_settings": {"00000000000F4241": {"FirstTimeFlag": "1"}}
})";
  Spit(t.folder / "hut.json", tdf::Bytes(json.begin(), json.end()));
  Logged log;
  {
    auto store = OpenSaveFolder(t.folder, log.Fn());
    const PlayerSave& p = store->Player(kXuid);  // another XUID: the file's only player
    CHECK_EQ(p.credits, i64{1234});
    CHECK_EQ(p.roster, std::string("R1"));
    CHECK_EQ(p.version_general, i64{7});
    CHECK_EQ(tdf::Str(p.gamer_info, "NAME"), std::string("Jos\xc3\xa9 \xf0\x9f\x8f\x92"));
    CHECK_EQ(p.cards.size(), std::size_t{1});
    if (p.cards.size() == 1) {
      const Card& c = p.cards[0];
      CHECK(c.cid == 1 && c.dbid == 16777217 && c.deck == 7 && c.sub == 2 && c.rating == 88);
      CHECK(c.attributes[4] == 5 && c.strings.size() == 2 && c.boosts.size() == 1 && c.boosts[0].first == 9);
    }
    CHECK_EQ(p.squads.size(), std::size_t{1});
    if (p.squads.size() == 1) {
      CHECK_EQ(p.squads[0].players.size(), std::size_t{kSquadPlayers});
      CHECK_EQ(p.squads[0].lines.size(), std::size_t{kSquadLines});
      CHECK_EQ(p.squads[0].lines[1], kNoCard);
    }
    CHECK_EQ(p.settings.at("FirstTimeFlag"), std::string("1"));
    CHECK(store->Commit(kXuid));
    // Once: the folder has a save now, so another player starts new.
    CHECK_EQ(store->Player(kXuid + 1).created, i64{0});
  }
  CHECK(Slurp(t.folder / "hut.json") == tdf::Bytes(json.begin(), json.end()));
  // A reset (the launcher renames the files aside) stays a reset.
  fs::rename(t.File(), t.File(".reset-20260101-000000"));
  CHECK_EQ(Load(t, log), i64{0});

  Temp bad;
  fs::create_directories(bad.folder);
  Spit(bad.folder / "hut.json", {'{', '"', 'u'});
  CHECK_EQ(Load(bad, log), i64{0});
}
