// The catalog of real rosters: the user's own game folder and roster saves, read and never
// written. Each test says so and passes when they aren't there. Nothing here names a player.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <set>

#include "catalog.h"
#include "check.h"
#include "roster_tdb.h"
#include "store_packs.h"

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "../../thirdparty/stb/stb_image.h"  // its zlib decoder
#ifdef __clang__
#pragma clang diagnostic pop
#endif

using namespace nhllegacy::hut;
namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<u8>;

u32 Be(const Bytes& b, std::size_t at, int size) {
  u32 out = 0;
  for (int k = 0; k < size; ++k) out = out << 8 | (at + k < b.size() ? b[at + k] : 0);
  return out;
}

Bytes ReadAll(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(in), {});
}

// `wanted` in the repo, or in the checkout this worktree hangs under (which has the game).
fs::path Up(const fs::path& wanted) {
  std::error_code none;
  for (fs::path at = fs::weakly_canonical(HUT_REPO_ROOT, none);; at = at.parent_path()) {
    if (fs::exists(at / wanted, none)) return at / wanted;
    if (!at.has_relative_path()) return {};
  }
}

// One file of an EB archive (the game folder's .big), as scripts/roster/build.py reads it.
Bytes FromBig(const Bytes& big, const std::string& folder, const std::string& file) {
  const auto text = [&](std::size_t at, std::size_t size) {
    std::string out;
    for (; size && at < big.size() && big[at]; ++at, --size) out += static_cast<char>(big[at]);
    return out;
  };
  const u32 count = Be(big, 4, 4), shift = Be(big, 10, 1), names = Be(big, 12, 4);
  const u32 name_size = Be(big, 20, 1), folder_size = Be(big, 21, 1);
  const u32 folders = (names + count * name_size + 15) & ~15u;
  for (u32 k = 0; k < count; ++k) {
    const u32 at = names + k * name_size;
    if (text(at + 2, name_size - 2) != file || text(folders + Be(big, at, 2) * folder_size, folder_size) != folder)
      continue;
    const std::size_t start = std::size_t{Be(big, 0x30 + 16 * k, 4)} << shift;
    const std::size_t size = Be(big, 0x30 + 16 * k + 8, 4);
    if (start + size > big.size()) break;
    return Bytes(big.begin() + start, big.begin() + start + size);
  }
  return {};
}

// The database in a roster save (scripts/roster/gamesave.py).
Bytes FromSave(const Bytes& save) {
  for (std::size_t at = 0x1C; at + 16 <= save.size(); at += 16 + Be(save, at + 8, 4)) {
    if (Be(save, at, 4) != 1) continue;
    const std::size_t body = at + 16;
    if (body + 4 > save.size()) break;
    const u32 size = save[body] | save[body + 1] << 8 | save[body + 2] << 16 | static_cast<u32>(save[body + 3]) << 24;
    if (size > save.size() - body - 4) break;
    int out = 0;
    char* data = stbi_zlib_decode_malloc(reinterpret_cast<const char*>(&save[body + 4]),
                                         static_cast<int>(size), &out);
    if (!data) break;
    Bytes result(data, data + out);
    std::free(data);
    return result;
  }
  return {};
}

std::shared_ptr<RosterSnapshot> Decode(const Bytes& db, std::string_view version) {
  std::vector<TdbTable> tables;
  CHECK_EQ(ReadTdbFile(db, tables), std::string());
  std::string why;
  const auto start = std::chrono::steady_clock::now();
  auto roster = DecodeRoster(tables, version, why);
  const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  CHECK_EQ(why, std::string());
  if (roster) {
    std::printf("     %s: decoded in %.1f ms\n", roster->version.c_str(), ms);
    CHECK(*roster == *DecodeRoster(tables, version, why));  // taken twice, the same
  }
  return roster;
}

std::shared_ptr<RosterSnapshot> DiscRoster() {
  const fs::path big = Up("game/extracted/cacheboot.big");
  if (big.empty()) {
    std::printf("     skipped: no game/extracted/cacheboot.big\n");
    return nullptr;
  }
  const Bytes db = FromBig(ReadAll(big), "db", "nhlng.db");
  CHECK(!db.empty());
  return Decode(db, "disc");
}

// The newest 2026-27 roster that scripts/roster/build.py made, among the test runs' own saves.
std::shared_ptr<RosterSnapshot> NewRoster() {
  const fs::path saves = Up("out/roster-saves");
  std::set<fs::path> found;
  std::error_code none;
  if (!saves.empty())
    for (const auto& e : fs::recursive_directory_iterator(saves, none))
      if (e.is_regular_file() && e.path().filename().string().starts_with("ROSTER ") &&
          e.path().parent_path().filename() == e.path().filename())
        found.insert(e.path());
  if (found.empty()) {
    std::printf("     skipped: no ROSTER save under out/roster-saves\n");
    return nullptr;
  }
  const Bytes db = FromSave(ReadAll(*found.rbegin()));
  CHECK(!db.empty());
  return Decode(db, "2026-27");
}

std::shared_ptr<const Catalog> Timed(const RosterSnapshot& roster) {
  const auto start = std::chrono::steady_clock::now();
  auto catalog = BuildCatalog(roster, Recipe{});
  const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  int tiers[4] = {}, rare[4] = {}, nhl[4] = {};
  for (const CatalogCard& c : catalog->cards) {
    ++tiers[c.level], rare[c.level] += c.rare, nhl[c.level] += c.league == 0;
  }
  std::printf("     %s: %zu cards in %.0f ms; gold %d (%d rare, %d NHL), silver %d (%d, %d), "
              "bronze %d (%d, %d); %zu teams, %zu opponents\n",
              roster.version.c_str(), catalog->cards.size(), ms, tiers[3], rare[3], nhl[3], tiers[2],
              rare[2], nhl[2], tiers[1], rare[1], nhl[1], catalog->teams.size(),
              catalog->opponents.size());
#ifdef NDEBUG
  CHECK_MSG(ms < 1000, "a catalog takes well under a second");
#endif
  return catalog;
}

// Every NHL club has its own two jerseys. The numbers count within a team, so clubs share pairs.
void CheckJerseys(const Catalog& catalog) {
  std::map<std::pair<int, int>, int> pairs;
  int clubs = 0, bare = 0;
  for (const CatalogTeam& t : catalog.teams) {
    bare += !t.jersey_home && !t.jersey_away;
    if (!IsNhlClub(t.index, t.league)) continue;
    ++clubs;
    ++pairs[{t.jersey_home, t.jersey_away}];
    CHECK(t.jersey_home > 0 && t.jersey_away > 0 && t.jersey_home != t.jersey_away);
  }
  CHECK_EQ(clubs, 30);
  std::printf("     %s: %d NHL clubs with a home and an away jersey, %zu different pairs; %d of all "
              "teams have none\n", catalog.roster_version.c_str(), clubs, pairs.size(), bare);
}

void CheckWhole(const RosterSnapshot& roster, const Catalog& catalog) {
  CHECK(catalog.cards.size() == roster.players.size());
  CHECK(catalog.cards.size() > 5000);
  CHECK_EQ(catalog.opponents.size(), std::size_t{30});
  CheckJerseys(catalog);
  for (const CatalogOpponent& o : catalog.opponents) {
    CHECK_EQ(o.cards.size(), std::size_t{kSquadDressed});
    CHECK_EQ(o.squad.id, i64{o.team + 1});
    for (i64 slot : o.squad.lines) CHECK(slot >= 0 && slot < kSquadDressed);
  }
  for (const CatalogCard& c : catalog.cards) {
    CHECK(c.rating >= 36 && c.rating <= 99);
    CHECK(c.position >= 0 && c.position <= kGoalie);
    CHECK(c.team == kNoTeam || catalog.Team(c.team));
    CHECK(c.quick_sell > 0 && c.market_price > c.quick_sell);
    CHECK(c.birth_month >= 1 && c.birth_month <= 12 && c.birth_day >= 1 && c.birth_day <= 31);
  }
  // Nobody finds anyone but himself.
  int others = 0;
  for (const CatalogCard& c : catalog.cards) others += FindPerson(catalog, MakeCard(c, Recipe{}, 0)) != &c;
  CHECK_EQ(others, 0);
}

// Every card of `from`, looked for in `to`.
void CheckPeople(const Catalog& from, const Catalog& to) {
  int matched = 0, moved = 0, missing = 0, missing_nhl = 0;
  std::map<const CatalogCard*, int> taken;
  const auto start = std::chrono::steady_clock::now();
  for (const CatalogCard& c : from.cards) {
    const CatalogCard* now = FindPerson(to, MakeCard(c, Recipe{}, 0));
    if (now) {
      ++matched;
      moved += now->dbid != c.dbid;
      ++taken[now];
    } else {
      ++missing;
      missing_nhl += c.league == 0;
    }
  }
  const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  const auto twice = std::count_if(taken.begin(), taken.end(), [](const auto& t) { return t.second > 1; });
  std::printf("     people of %s in %s: %d matched (%d under another game_id), %d missing (%d of "
              "them NHL players), %.0f ms\n",
              from.roster_version.c_str(), to.roster_version.c_str(), matched, moved, missing,
              missing_nhl, ms);
  CHECK_EQ(twice, std::ptrdiff_t{0});  // two cards never turn into one person
  CHECK(matched > missing);
}

// A pack's cards are worth less than the pack, whether they are discarded or sold at the auction
// house. A roster with more stars makes them worth more, so this is checked on both.
void CheckPacks(const Catalog& catalog) {
  std::mt19937_64 random(11);
  constexpr int kPacks = 1500;
  for (const PackType& pack : LoadPacks(Recipe{})) {
    double quick = 0, market = 0;
    int stars = 0;
    for (int n = 0; n < kPacks; ++n) {
      bool star = false;
      for (const CatalogCard* c : DrawPack(catalog, pack, random)) {
        quick += c->quick_sell, market += c->market_price;
        star |= c->rating >= 90;
      }
      stars += star;
    }
    quick /= static_cast<double>(kPacks) * pack.price;
    market /= static_cast<double>(kPacks) * pack.price;
    std::printf("     %s: %s returns %.0f%% discarded, %.0f%% sold; %.1f%% of them have a player rated 90 or more\n",
                catalog.roster_version.c_str(), pack.name.c_str(), quick * 100, market * 100, 100.0 * stars / kPacks);
    CHECK_MSG(quick < 0.5, pack.name);
    CHECK_MSG(market * 1.05 < 1.0, pack.name);  // the most a buyer pays, auction.toml
  }
}

}  // namespace

TEST(catalog_of_the_users_rosters) {
  const auto disc = DiscRoster();
  std::shared_ptr<const Catalog> disc_catalog, new_catalog;
  if (disc) CheckWhole(*disc, *(disc_catalog = Timed(*disc)));
  const auto now = NewRoster();
  if (now) CheckWhole(*now, *(new_catalog = Timed(*now)));
  for (const auto& catalog : {disc_catalog, new_catalog})
    if (catalog) CheckPacks(*catalog);
  if (!disc_catalog || !new_catalog) return;
  CheckPeople(*disc_catalog, *new_catalog);
  CheckPeople(*new_catalog, *disc_catalog);
}
