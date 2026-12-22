// The roster's tables, from a database file and from guest memory (roster_tdb.cpp, roster.cpp).
// Everyone here is made up.

#include <algorithm>
#include <cstring>

#include "check.h"
#include "game_info.h"
#include "roster.h"
#include "squad.h"
#include "unit_roster_fake.h"

#ifdef _WIN32
#include <windows.h>
#endif

using namespace nhllegacy::hut;
using namespace hut_test;

namespace {

const RosterPlayer* Find(const RosterSnapshot& roster, int id) {
  for (const RosterPlayer& p : roster.players)
    if (p.game_id == id) return &p;
  return nullptr;
}

}  // namespace

TEST(tdb_decodes_fields) {
  // Fields that start and end inside bytes, across them, and signed ones.
  const u8 records[] = {'A', 'b', 0, 'x', 0xA5, 0xF0, 0x0F, 0x01,  //
                        'l', 'o', 'n', 'g', 0xFF, 0xFF, 0xFF, 0x00};
  TdbTable t;
  t.name = TdbName("test");
  t.records = records;
  t.record_size = 8;
  t.count = 2;
  t.deleted_bit = 63;
  t.fields = {{TdbName("text"), 0, 0, 32},  {TdbName("bits"), 3, 33, 3}, {TdbName("wide"), 3, 36, 16},
              {TdbName("sign"), 2, 36, 5},  {TdbName("full"), 3, 32, 32}, {TdbName("one_"), 3, 63, 1}};
  CHECK_EQ(CheckTable(t), std::string());
  CHECK_EQ(t.Text(0, *t.Find(TdbName("text"))), std::string("Ab"));
  CHECK_EQ(t.Text(1, *t.Find(TdbName("text"))), std::string("long"));
  CHECK_EQ(t.Number(0, *t.Find(TdbName("bits"))), i64{2});      // 1[010]0101
  CHECK_EQ(t.Number(0, *t.Find(TdbName("wide"))), i64{0x5F00});
  CHECK_EQ(t.Number(0, *t.Find(TdbName("sign"))), i64{11});     // 01011
  CHECK_EQ(t.Number(1, *t.Find(TdbName("sign"))), i64{-1});
  CHECK_EQ(t.Number(0, *t.Find(TdbName("full"))), i64{0xA5F00F01});
  CHECK(!t.Live(0));  // its last bit is set
  CHECK(t.Live(1));
  CHECK(!t.Live(2));
  CHECK(!t.Find(TdbName("nope")));
  t.fields.push_back({TdbName("over"), 3, 60, 5});
  CHECK(!CheckTable(t).empty());
}

TEST(roster_from_a_file) {
  FakeRoster fake;
  const auto roster = fake.Snapshot("abc");
  CHECK(roster != nullptr);
  if (!roster) return;
  CHECK_EQ(roster->version, std::string("abc"));
  CHECK_EQ(roster->players.size(), std::size_t{45});  // 2 x 21, 300, 301, 302
  CHECK_EQ(roster->teams.size(), std::size_t{5});
  CHECK_EQ(roster->spots.size(), std::size_t{45});
  for (int id : {303, 304, 305, 306}) CHECK(!Find(*roster, id));
  CHECK(std::is_sorted(roster->players.begin(), roster->players.end(),
                       [](const auto& a, const auto& b) { return a.game_id < b.game_id; }));

  const RosterPlayer* p = Find(*roster, 101);
  CHECK(p != nullptr);
  if (!p) return;
  CHECK_EQ(p->first_name, std::string("First101"));
  CHECK_EQ(p->last_name, std::string("Last101"));
  CHECK_EQ(p->position, 0);
  CHECK_EQ(p->right_handed, false);
  CHECK_EQ(p->jersey, 4);
  CHECK_EQ(p->team, 0);
  CHECK_EQ(p->birth_month, 101 % 12 + 1);
  CHECK_EQ(p->birth_day, 101 % 28 + 1);
  CHECK_EQ(p->ratings[RatingId(false, "speed")], 90);
  CHECK_EQ(Find(*roster, 300)->team, 40);  // row 2: the index, not the row
  CHECK_EQ(Find(*roster, 302)->team, -1);
  CHECK_EQ(Find(*roster, 302)->ratings[RatingId(true, "vision")], 65);
  CHECK_EQ(Find(*roster, 302)->ratings[25], 0);  // a goalie has 20

  const RosterSpot& s = roster->spots[1];
  CHECK_EQ(s.game_id, 101);
  CHECK_EQ(s.captaincy, 1);
  CHECK_EQ(s.dressed, true);
  u64 lines = 0;
  for (const char* l : {"l1c", "x1", "s1", "s2", "pp1c", "pp4_1c", "pk4_1c", "pk3_1c"})
    lines |= u64{1} << LineSlot(l);
  CHECK_EQ(s.lines, lines);
}

TEST(roster_team_jerseys) {
  using Pair = std::pair<int, int>;
  const auto of = [](const RosterSnapshot& roster, int index) {
    for (const RosterTeam& t : roster.teams)
      if (t.index == index) return Pair(t.jersey_home, t.jersey_away);
    return Pair(-1, -1);
  };
  FakeRoster fake;
  const auto roster = fake.Snapshot();
  CHECK(of(*roster, 0) == Pair(4, 5));  // not the row that isn't the default, nor the deleted one
  CHECK(of(*roster, 1) == Pair(9, 10));
  CHECK(of(*roster, 40) == Pair(2, 0));  // by the index, not the row
  CHECK(of(*roster, 41) == Pair(0, 0));

  // Gone, or without a field we read: no jerseys, and all the rest as it was.
  RosterSnapshot bare = *roster;
  for (RosterTeam& t : bare.teams) t.jersey_home = t.jersey_away = 0;
  FakeRoster gone, less;
  gone.jersey.name = "gone";
  less.jersey.number[3].first = "gone";
  CHECK(*gone.Snapshot() == bare);
  CHECK(*less.Snapshot() == bare);

  // The same in the game's memory, whatever is wrong with it.
  const auto odd = [&](const char* what, auto change) {
    FakeRoster in;
    FakeGuest guest = PutInGuest(in);
    change(guest);
    std::string why;
    const auto read = ReadGuestRoster(guest, "v1", why);
    CHECK_MSG(read && *read == bare, what);
    CHECK_EQ(why, std::string());
  };
  constexpr u32 kJersey = 0x40080000;
  odd("rows that are gone", [](FakeGuest& g) { g.Set32(kJersey + 56, 0x70000000); });
  odd("more rows than fit", [](FakeGuest& g) { g.Set32(kJersey + 76, 0xFFFF0000); });
  odd("no records", [](FakeGuest& g) { g.Set32(kJersey + 12, 0); });
  odd("a field elsewhere", [](FakeGuest& g) { g.Set32(kJersey + 84 + 4, 0xFFFFFFF8); });
  odd("no rows", [](FakeGuest& g) { g.Set32(kJersey + 76, 0); });
}

TEST(roster_ratings_by_name) {
  CHECK_EQ(RatingId(false, "overall"), 0);
  CHECK_EQ(RatingId(false, "wristshotpower"), 25);
  CHECK_EQ(RatingId(true, "vision"), 19);
  CHECK_EQ(RatingId(true, "wristshotpower"), -1);
}

TEST(roster_file_that_is_broken) {
  FakeRoster fake;
  const std::vector<u8> good = fake.File();
  std::vector<TdbTable> tables;
  CHECK(!ReadTdbFile({}, tables).empty());
  CHECK(!ReadTdbFile(std::vector<u8>(100), tables).empty());
  // Cut anywhere, it's refused or read, never read past its end (a run under ASan would tell).
  for (std::size_t size = 0; size < good.size(); size += 97)
    CHECK(!ReadTdbFile(std::span(good).first(size), tables).empty());
  // Any table gone, or any field a card needs.
  for (std::size_t k = 0; k < 6; ++k) {
    FakeRoster less;
    less.Tables()[k]->name = "gone";
    const std::vector<u8> file = less.File();
    CHECK_EQ(ReadTdbFile(file, tables), std::string());
    std::string why;
    CHECK(!DecodeRoster(tables, "v", why));
    CHECK_MSG(why.find("is missing") != std::string::npos, why);
  }
  FakeRoster less;
  less.bio.number[2].first = "gone";
  const std::vector<u8> file = less.File();
  CHECK_EQ(ReadTdbFile(file, tables), std::string());
  std::string why;
  CHECK(!DecodeRoster(tables, "v", why));
  CHECK_EQ(why, std::string("table cPbu has no field aljv"));
}

TEST(roster_from_guest_memory) {
  FakeRoster fake;
  FakeGuest guest = PutInGuest(fake);
  std::string why;
  const auto a = ReadGuestRoster(guest, "v1", why), b = ReadGuestRoster(guest, "v1", why);
  CHECK_EQ(why, std::string());
  CHECK(a && b);
  if (!a || !b) return;
  CHECK(*a == *b);                 // taken twice, the same
  CHECK(*a == *fake.Snapshot());   // and the same as from the file
  CHECK(!ReadGuestOverall(guest));
  PutOverall(guest);
  const auto overall = ReadGuestOverall(guest);
  CHECK(overall.has_value());
  if (overall) CHECK(*overall == FakeOverall());
}

TEST(roster_guest_memory_that_is_odd) {
  FakeRoster fake;
  const auto refuse = [&](const char* what, auto change) {
    FakeGuest guest = PutInGuest(fake);
    change(guest);
    std::string why;
    const bool refused = !ReadGuestRoster(guest, "v1", why);
    CHECK_MSG(refused, what);
    CHECK_MSG(!why.empty(), what);
  };
  constexpr u32 kFirst = 0x40010000, kBio = 0x40020000;
  refuse("no database yet", [](FakeGuest& g) { g.Set32(0x83D93ADC, 0); });
  refuse("a stray holder", [](FakeGuest& g) { g.Set32(0x83D93ADC, 0x12345678); });
  refuse("an odd holder", [](FakeGuest& g) { g.Set32(0x83D93ADC, 0x40001001); });
  refuse("no manager", [](FakeGuest& g) { g.Set32(0x40001000, 0); });
  refuse("no database", [](FakeGuest& g) { g.Set32(0x40002008, 0); });
  refuse("no tables", [](FakeGuest& g) { g.Set32(kFakeTdb + 12, 0); });
  refuse("a load is running", [](FakeGuest& g) { g.Set8(kFakeTdb + 24, 1); });
  refuse("a list that loops", [](FakeGuest& g) { g.Set32(kFirst + 40, kFirst); });
  refuse("a list that leaves memory", [](FakeGuest& g) { g.Set32(kFirst + 40, 0xFFFFFFF0); });
  refuse("rows that are gone", [](FakeGuest& g) { g.Set32(kBio + 56, 0x70000000); });
  refuse("no rows pointer", [](FakeGuest& g) { g.Set32(kBio + 56, 0); });
  refuse("more rows than fit", [](FakeGuest& g) { g.Set32(kBio + 76, 0xFFFF0000); });
  refuse("huge records", [](FakeGuest& g) { g.Set32(kBio + 12, 0x7FFFFFFF); });
  refuse("no records", [](FakeGuest& g) { g.Set32(kBio + 12, 0); });
  refuse("a deleted bit elsewhere", [](FakeGuest& g) { g.Set32(kBio + 64, 0x10000); });
  refuse("a field elsewhere", [](FakeGuest& g) { g.Set32(kBio + 84 + 4, 0xFFFFFFF8); });
}

TEST(overall_tables_that_are_odd) {
  FakeRoster fake;
  const auto refuse = [&](const char* what, auto change) {
    FakeGuest guest = PutInGuest(fake);
    PutOverall(guest);
    change(guest);
    CHECK_MSG(!ReadGuestOverall(guest), what);
  };
  refuse("not loaded", [](FakeGuest& g) { g.Set32(0x83BD8464, 0); });
  refuse("stray", [](FakeGuest& g) { g.Set32(0x83BD8464, 0x66660000); });
  refuse("too few tables", [](FakeGuest& g) { g.Set32(0x500000CC, 13); });
  refuse("no columns", [](FakeGuest& g) { g.Set32(0x50001000 + 12 * 9, 0); });
  refuse("columns elsewhere", [](FakeGuest& g) { g.Set32(0x50001000 + 12 * 6 + 4, 0x66660000); });
  refuse("data elsewhere", [](FakeGuest& g) { g.Set32(0x50001000 + 12 * 13 + 8, 0x66660000); });
  refuse("a start past the data", [](FakeGuest& g) { g.Set32(0x50010000 + 0x2000 * 9, 0x00007000); });
}

#ifdef _WIN32
TEST(roster_published_from_a_4_gb_space) {
  constexpr u64 kSpace = u64{1} << 32;
  u8* const base = static_cast<u8*>(VirtualAlloc(nullptr, kSpace, MEM_RESERVE, PAGE_NOACCESS));
  CHECK(base != nullptr);
  if (!base) return;
  FakeRoster fake;
  FakeGuest guest = PutInGuest(fake);
  const auto load = [&] {
    for (const auto& [address, bytes] : guest.blocks()) {
      VirtualAlloc(base + address, bytes.size(), MEM_COMMIT, PAGE_READWRITE);
      std::memcpy(base + address, bytes.data(), bytes.size());
    }
  };
  GameInfo info;
  std::string why;
  CHECK(!PublishRoster(base, "v1", info, why));  // nothing there: refused, no crash
  CHECK(!why.empty());
  load();
  CHECK(!PublishRoster(base, "", info, why));
  CHECK(PublishRoster(base, "v1", info, why));
  CHECK_EQ(why, std::string());
  const auto first = info.Roster();
  CHECK(first && *first == *fake.Snapshot());
  CHECK(PublishRoster(base, "v1", info, why));
  CHECK(info.Roster() == first);  // the same version isn't read again

  PutOverall(guest);  // the overall tables have loaded since
  load();
  CHECK(PublishRoster(base, "v1", info, why));
  const auto second = info.Roster();
  CHECK(second != first && second->overall.has_value());
  CHECK(PublishRoster(base, "v1", info, why));
  CHECK(info.Roster() == second);
  CHECK(PublishRoster(base, "v2", info, why));
  CHECK_EQ(info.Roster()->version, std::string("v2"));

  base[kFakeTdb + 24] = 1;  // a load is running: the last roster stays
  CHECK(!PublishRoster(base, "v3", info, why));
  CHECK_EQ(info.Roster()->version, std::string("v2"));
  base[kFakeTdb + 24] = 0;
  const u8 stray[] = {0x7F, 0xFF, 0x00, 0x00};  // the bio's rows point at memory that isn't there
  std::memcpy(base + 0x40020000 + 56, stray, 4);
  CHECK(!PublishRoster(base, "v3", info, why));
  VirtualFree(base, 0, MEM_RELEASE);
}
#endif
