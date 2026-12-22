// The player's club (club_items.cpp): who gets which team, and its logo and jerseys as cards.

#include <set>

#include "check.h"
#include "club_items.h"
#include "fixtures.h"
#include "unit_roster_fake.h"

using namespace nhllegacy::hut;
using namespace hut_test;

namespace {

struct Club : Fixture {
  Club() {
    RegisterHutNewPlayer(d, ctx);
    SignIn();
  }
  // What login and deckInfo do.
  void Visit() {
    RefreshCatalog(ctx, session);
    SeedNewPlayer(ctx, session);
  }
  void Load(FakeRoster& roster, std::string_view version) { game.SetRoster(roster.Snapshot(version)); }
  i64 Team() { return tdf::Int(Player().sections["club"], "TEAM", -1); }
  void Join(int team) { Player().sections["club"] = {tdf::I("TEAM", team)}; }
  std::vector<Card> Items() { return ClubItems(ctx, Player()); }
};

void CheckItems(const std::vector<Card>& items, int team, int home, int away) {
  CHECK_EQ(items.size(), std::size_t{3});
  if (items.size() != 3) return;
  using Stats = std::array<int, 5>;
  CHECK(items[0].stats == (Stats{team, 0, 0, 1, 0}));
  CHECK(items[1].stats == (Stats{home, 0, 0, 2, 0}));
  CHECK(items[2].stats == (Stats{away, 0, 0, 3, 0}));
  for (int k = 0; k < 3; ++k) {
    CHECK_EQ(items[k].sub, k ? 11 : 13);
    CHECK_EQ(items[k].team, team);
    CHECK_EQ(items[k].state, 100 + k);
    CHECK_EQ(items[k].deck, int{kDeckActive});
    CHECK_EQ(items[k].level, 1);
    CHECK_EQ(items[k].cid, i64{800000001 + k});
    CHECK_EQ(items[k].dbid, i32{(800000001 + k) & 0xFFFFFF});
    CHECK(!items[k].IsPlayer());
  }
}

}  // namespace

TEST(catalog_team_jerseys) {
  FakeRoster fake;
  const auto catalog = BuildCatalog(*fake.Snapshot(), Recipe{});
  CHECK_EQ(catalog->opponents.size(), std::size_t{2});
  for (const CatalogOpponent& o : catalog->opponents) {
    CHECK_EQ(o.jersey_home, o.team ? 9 : 4);
    CHECK_EQ(o.jersey_away, o.team ? 10 : 5);
    CHECK_EQ(catalog->Team(o.team)->jersey_home, o.jersey_home);
    CHECK_EQ(catalog->Team(o.team)->jersey_away, o.jersey_away);
  }
  fake.jersey.name = "gone";
  const auto bare = BuildCatalog(*fake.Snapshot(), Recipe{});
  CHECK_EQ(bare->cards.size(), catalog->cards.size());
  CHECK_EQ(bare->opponents.size(), std::size_t{2});
  for (const CatalogOpponent& o : bare->opponents) CHECK_EQ(o.jersey_home + o.jersey_away, 0);
}

TEST(club_items_follow_the_roster) {
  Club f;
  FakeRoster first, second, bare;
  CHECK(f.Items().empty());  // no club yet
  f.Load(first, "one");
  f.Visit();
  f.Join(1);
  CheckItems(f.Items(), 1, 9, 10);
  for (FakeRow& r : second.jersey.rows)
    if (r.number["gXCm"] == 1) r.number["xnYt"] += 3;
  f.Load(second, "two");
  f.Visit();
  CHECK_EQ(f.Team(), i64{1});
  CheckItems(f.Items(), 1, 12, 13);
  bare.jersey.name = "gone";
  f.Load(bare, "three");
  f.Visit();
  CheckItems(f.Items(), 1, 0, 0);  // the logo is still right
  // A team the roster doesn't have: nothing, and the save keeps it.
  for (int team : {2, 42, 200, 255, 256, -5}) {
    f.Join(team);
    CHECK(f.Items().empty());
  }
  f.Join(1);
  f.ctx.catalog = nullptr;
  CHECK(f.Items().empty());
}

TEST(club_items_on_the_wire) {
  Club f;
  FakeRoster fake;
  f.Load(fake, "one");
  f.Visit();
  f.Join(0);
  const auto items = f.Items();
  CHECK_EQ(items.size(), std::size_t{3});
  if (items.size() != 3) return;
  const Fields home = CardFields(items[1], 7);
  CHECK_EQ(tdf::Int(home, "SUB"), i64{11});
  CHECK_EQ(tdf::Int(home, "TMID", -1), i64{0});
  CHECK_EQ(tdf::Int(home, "CDTP"), i64{4});
  CHECK_EQ(tdf::Int(home, "CDST"), i64{101});
  CHECK_EQ(tdf::Int(home, "GRAD"), i64{1});
  CHECK_EQ(tdf::Int(home, "UID"), i64{7});
}

TEST(club_of_a_new_player) {
  Club f;
  f.Visit();
  CHECK(f.Player().created != 0);
  CHECK(f.Team() == 0 || f.Team() == 1);
  CHECK_EQ(f.Items().size(), std::size_t{3});
  const i64 team = f.Team();
  const int commits = f.save.commits;
  f.Visit();  // it stays
  CHECK_EQ(f.Team(), team);
  CHECK_EQ(f.save.commits, commits);

  // The recipe's team, however it's written.
  for (const char* name : {"TTB", "ttb"}) {
    Club g;
    g.ctx.recipe.Set("store.new_player.club_team", name);
    g.Visit();
    CHECK_EQ(g.Team(), i64{1});
  }
  // One that isn't there: any.
  Club g;
  g.ctx.recipe.Set("store.new_player.club_team", "XYZ");
  g.Visit();
  CHECK(g.Team() == 0 || g.Team() == 1);
}

TEST(club_is_any_nhl_club) {
  Club f;
  auto catalog = std::make_shared<Catalog>();
  catalog->teams = {{3, "A", "AAA", 0},         {7, "B", "BBB", 0},  {29, "C", "CCC", 0},
                    {30, "All-Stars", "ALL", 0}, {5, "Minor", "MIN", 1}};
  f.ctx.catalog = catalog;
  std::set<i64> seen;
  for (int k = 0; k < 200; ++k) {
    f.Player().sections.erase("club");
    CHECK(PickClub(f.ctx, f.Player()));
    CHECK(!PickClub(f.ctx, f.Player()));
    seen.insert(f.Team());
  }
  CHECK(seen == (std::set<i64>{3, 7, 29}));
  catalog->teams.erase(catalog->teams.begin(), catalog->teams.begin() + 3);
  f.Player().sections.erase("club");
  CHECK(!PickClub(f.ctx, f.Player()));  // no NHL club to pick: it waits
}

TEST(club_of_an_old_save_and_after_a_reset) {
  Club f;
  f.Visit();
  f.Player().sections.erase("club");  // saved before clubs
  f.ctx.recipe.Set("store.new_player.club_team", "TTB");
  const std::size_t cards = f.Player().cards.size();
  const i64 credits = f.Player().credits;
  const int commits = f.save.commits;
  f.Visit();
  CHECK_EQ(f.Team(), i64{1});
  CHECK_EQ(f.save.commits, commits + 1);
  CHECK_EQ(f.Player().cards.size(), cards);
  CHECK_EQ(f.Player().credits, credits);

  f.ctx.recipe.Set("store.new_player.club_team", "TTA");
  f.Visit();
  CHECK_EQ(f.Team(), i64{1});  // only starting over picks again
  CHECK_EQ(f.Call(0x864, 0x6C).error, u32{0});
  CHECK_EQ(f.Team(), i64{0});

  // With no catalog the club waits for the next login, as the cards do.
  const auto catalog = std::exchange(f.ctx.catalog, nullptr);
  CHECK_EQ(f.Call(0x864, 0x6C).error, u32{0});
  CHECK_EQ(f.Team(), i64{-1});
  f.ctx.catalog = catalog;
  f.Visit();
  CHECK_EQ(f.Team(), i64{0});
}
