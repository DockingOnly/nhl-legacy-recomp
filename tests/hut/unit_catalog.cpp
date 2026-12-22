// The catalog (catalog*.cpp) from the made-up roster of unit_roster_fake.h.

#include <algorithm>
#include <fstream>
#include <iterator>

#include "catalog_person.h"
#include "catalog_rating.h"
#include "check.h"
#include "fixtures.h"
#include "unit_roster_fake.h"

using namespace nhllegacy::hut;
using namespace hut_test;

namespace {

// Everything a catalog holds, as text.
std::string Dump(const Catalog& c) {
  std::ostringstream s;
  s << c.roster_version << ' ' << c.game_overall << '\n';
  for (const CatalogCard& k : c.cards) {
    s << k.dbid << ' ' << k.position << ' ' << k.rating << ' ' << k.level << k.rare << ' ' << k.team
      << ' ' << k.league << ' ' << k.jersey << ' ' << k.captaincy << ' ' << k.first_name << ' '
      << k.last_name << ' ' << k.birth_month << ' ' << k.birth_day << ' ' << k.quick_sell << ' '
      << k.market_price;
    for (int a : k.attributes) s << ' ' << a;
    s << '\n';
  }
  for (const CatalogTeam& t : c.teams)
    s << t.index << ' ' << t.name << ' ' << t.abbreviation << ' ' << t.league << '\n';
  for (const CatalogOpponent& o : c.opponents) {
    s << o.team << ' ' << o.name << ' ' << o.abbreviation << ' ' << o.squad.id << o.squad.name << ' '
      << o.squad.rating << ' ' << o.squad.offense << ' ' << o.squad.defense << ' ' << o.squad.goalie;
    for (int at : o.cards) s << ' ' << at;
    for (i64 p : o.squad.players) s << ' ' << p;
    for (i64 l : o.squad.lines) s << ' ' << l;
    s << '\n';
  }
  for (int at : c.by_person) s << at << ' ';
  return s.str();
}

Card CardOf(const Catalog& c, int dbid) {
  const CatalogCard* from = c.Find(dbid);
  CHECK(from != nullptr);
  return from ? MakeCard(*from, Recipe{}, 0) : Card{};
}

}  // namespace

TEST(catalog_one_card_a_player) {
  const auto roster = FakeRoster().Snapshot();
  const auto catalog = BuildCatalog(*roster, Recipe{});
  CHECK_EQ(catalog->cards.size(), roster->players.size());
  CHECK_EQ(catalog->cards.size(), std::size_t{45});
  CHECK_EQ(catalog->teams.size(), std::size_t{4});  // not the inactive one
  CHECK_EQ(Dump(*catalog), Dump(*BuildCatalog(*FakeRoster().Snapshot(), Recipe{})));
}

TEST(catalog_every_field_of_a_card) {
  FakeRoster fake;
  // The centre of the first line, with ratings that tell the five apart.
  FakeRow& r = *std::find_if(fake.skater.rows.begin(), fake.skater.rows.end(),
                             [](FakeRow& row) { return row.number["zIBw"] == 101; });
  const auto set = [&](const char* field, int rating) { r.number[field] = rating - 36; };
  set("bEdA", 90), set("ckxF", 88), set("pyYq", 86), set("YqOX", 85);  // skating 87.25
  set("ObeE", 80), set("Hvje", 81), set("KQBB", 82), set("DCvJ", 83);  // shooting 81.5
  set("oRUd", 95), set("YqXz", 95), set("iCvN", 95), set("ujcW", 95);  // hands 95
  set("oisw", 60), set("POYr", 63);                                    // checking 61.5
  set("OTvp", 70), set("TUty", 71), set("zRrS", 72);                   // defense 71
  const auto catalog = BuildCatalog(*fake.Snapshot("v7"), Recipe{});
  CHECK_EQ(catalog->roster_version, std::string("v7"));
  CHECK_EQ(catalog->game_overall, false);
  const CatalogCard* c = catalog->Find(101);
  CHECK(c != nullptr);
  if (!c) return;
  CHECK_EQ(c->dbid, 101);
  CHECK_EQ(c->position, int{kCenter});
  CHECK(c->attributes == (std::array<int, 5>{87, 82, 95, 62, 71}));
  CHECK_EQ(c->rating, 73);  // the stand-in: 1.75 x 397 / 5 - 66
  CHECK_EQ(c->level, 2);
  CHECK_EQ(c->rare, false);
  CHECK_EQ(c->team, 0);  // his club, not the national team he's on too
  CHECK_EQ(c->league, 0);
  CHECK_EQ(c->jersey, 4);
  CHECK_EQ(c->captaincy, 1);
  CHECK_EQ(c->first_name, std::string("First101"));
  CHECK_EQ(c->last_name, std::string("Last101"));
  CHECK_EQ(c->birth_month, 6);
  CHECK_EQ(c->birth_day, 18);
  CHECK_EQ(c->quick_sell, 63);       // 50 x 1.03^8
  CHECK_EQ(c->market_price, 150);    // 110 x 1.04^8, by 10

  const Card card = MakeCard(*c, Recipe{}, 5);
  CHECK_EQ(card.sub, int{kCenter});
  CHECK_EQ(card.original_team, 0);
  CHECK_EQ(card.price, 63);
  CHECK_EQ(card.contract, 20);
  CHECK_EQ(card.birth_day, 18);
}

TEST(catalog_teams_and_positions) {
  const auto catalog = BuildCatalog(*FakeRoster().Snapshot(), Recipe{});
  CHECK_EQ(catalog->Find(112)->position, int{kLeftDefense});
  CHECK_EQ(catalog->Find(113)->position, int{kRightDefense});  // he shoots right
  CHECK_EQ(catalog->Find(118)->position, int{kGoalie});
  CHECK_EQ(catalog->Find(300)->team, 40);
  CHECK_EQ(catalog->Find(300)->league, 1);
  CHECK_EQ(catalog->Find(301)->team, 41);
  CHECK_EQ(catalog->Find(302)->team, kNoTeam);  // a free agent
  CHECK_EQ(catalog->Find(302)->league, -1);
  CHECK(!catalog->Team(kNoTeam));
}

TEST(catalog_opponents_have_their_own_lines) {
  const auto catalog = BuildCatalog(*FakeRoster().Snapshot(), Recipe{});
  CHECK_EQ(catalog->opponents.size(), std::size_t{2});
  if (catalog->opponents.size() != 2) return;
  const CatalogOpponent& o = catalog->opponents[0];
  CHECK_EQ(o.name, std::string("Testville Moose"));
  CHECK_EQ(o.abbreviation, std::string("TMO"));
  CHECK_EQ(o.squad.id, i64{1});
  CHECK_EQ(catalog->opponents[1].squad.id, i64{2});
  CHECK_EQ(o.cards.size(), std::size_t{kSquadDressed});
  const auto who = [&](const char* slot) {
    return catalog->cards[o.cards[o.squad.lines[LineSlot(slot)]]].dbid;
  };
  CHECK_EQ(who("l1c"), 101);
  CHECK_EQ(who("l1lw"), 100);
  CHECK_EQ(who("pp2rd"), 115);
  CHECK_EQ(who("g1"), 118);
  CHECK_EQ(who("s5"), 102);
  for (int k = 0; k < kSquadPlayers; ++k)
    CHECK_EQ(o.squad.players[k], i64{k < kSquadDressed ? k + 1 : 0});
  CHECK_EQ(o.squad.goalie, 76);  // 86 and 65
}

TEST(catalog_opponents_list_skaters_then_goalies) {
  // Whatever the roster's order is: the game turns a team down otherwise.
  FakeRoster fake;
  std::reverse(fake.spot.rows.begin(), fake.spot.rows.end());
  const auto catalog = BuildCatalog(*fake.Snapshot(), Recipe{});
  CHECK_EQ(catalog->opponents.size(), std::size_t{2});
  for (const CatalogOpponent& o : catalog->opponents) {
    CHECK_EQ(o.cards.size(), std::size_t{kSquadDressed});
    for (int k = 0; k < static_cast<int>(o.cards.size()); ++k)
      CHECK_EQ(catalog->cards[o.cards[k]].position == kGoalie, k >= kSquadDressed - 2);
    CHECK(o.squad.id >= 1 && o.squad.id <= 127);  // the game keeps a signed 8 bits of it
  }
  const CatalogOpponent& o = catalog->opponents[0];
  CHECK_EQ(catalog->cards[o.cards[o.squad.lines[LineSlot("l1c")]]].dbid, 101);
  CHECK_EQ(catalog->cards[o.cards[o.squad.lines[LineSlot("g1")]]].dbid, 118);
}

TEST(catalog_opponent_of_a_broken_roster) {
  // Nobody at the first line's centre: lines of our own, from everyone the club has.
  FakeRoster fake;
  fake.spot.rows[1].number["jZSh"] = 0;
  auto catalog = BuildCatalog(*fake.Snapshot(), Recipe{});
  CHECK_EQ(catalog->opponents.size(), std::size_t{2});
  const CatalogOpponent& o = catalog->opponents[0];
  CHECK_EQ(o.cards.size(), std::size_t{kSquadDressed});
  for (i64 slot : o.squad.lines) CHECK(slot >= 0 && slot < kSquadDressed);
  CHECK_EQ(catalog->cards[o.cards[o.squad.lines[LineSlot("l1c")]]].dbid, 101);
  // A club without a goalie can't play.
  std::erase_if(fake.spot.rows, [](FakeRow& r) {
    return r.number["TWSX"] == 5118 || r.number["TWSX"] == 5119;
  });
  catalog = BuildCatalog(*fake.Snapshot(), Recipe{});
  CHECK_EQ(catalog->opponents.size(), std::size_t{1});
}

TEST(catalog_rare_and_prices_from_the_recipe) {
  const auto roster = FakeRoster().Snapshot();
  const auto count = [](const Catalog& c, int level, bool rare) {
    return std::count_if(c.cards.begin(), c.cards.end(),
                         [&](const CatalogCard& k) { return k.level == level && (!rare || k.rare); });
  };
  const auto normal = BuildCatalog(*roster, Recipe{});
  for (int level = 1; level <= 3; ++level) {
    static constexpr double kShare[] = {0.10, 0.15, 0.20};
    CHECK_EQ(count(*normal, level, true),
             std::llround(kShare[level - 1] * static_cast<double>(count(*normal, level, false))));
  }
  CHECK(normal->Find(101)->rare);  // the best there is
  Recipe recipe;
  recipe.SetList("cards.rare_share", {"0", "0", "1"});
  recipe.SetList("cards.quick_sell.start", {"10", "20", "30"});
  recipe.SetList("cards.quick_sell.growth", {"1", "1", "1"});
  recipe.Set("cards.quick_sell.rare", "2");
  recipe.Set("cards.quick_sell.step", "50");
  const auto tuned = BuildCatalog(*roster, recipe);
  CHECK_EQ(count(*tuned, 3, true), count(*tuned, 3, false));
  CHECK_EQ(count(*tuned, 2, true), std::ptrdiff_t{0});
  CHECK_EQ(tuned->Find(101)->quick_sell, 50);  // 60, to the nearest 50
  recipe.SetList("cards.quick_sell.growth", {"1", "1", "9"});
  CHECK_EQ(QuickSellPrice(99, true, recipe), 0xFFFF);  // PRIC's 16 bits
  recipe.SetList("cards.quick_sell.start", {"-5", "20"});  // not three: the default
  CHECK_EQ(QuickSellPrice(50, false, Recipe{}), 20);
  // Better is never cheaper.
  for (int rating = 37; rating <= 99; ++rating) {
    CHECK(QuickSellPrice(rating, false, Recipe{}) >= QuickSellPrice(rating - 1, false, Recipe{}));
    CHECK(MarketPrice(rating, false, Recipe{}) >= MarketPrice(rating - 1, false, Recipe{}));
    CHECK(MarketPrice(rating, false, Recipe{}) > QuickSellPrice(rating, true, Recipe{}));
  }
}

TEST(catalog_recipe_file_is_the_codes_defaults) {
  std::ifstream in(HUT_REPO_ROOT "/assets/hut/recipe/cards.toml", std::ios::binary);
  const std::string text(std::istreambuf_iterator<char>(in), {});
  CHECK(!text.empty());
  Recipe recipe;
  CHECK_EQ(AddRecipeToml(recipe, "cards", text), std::string());
  const auto roster = FakeRoster().Snapshot();
  const auto catalog = BuildCatalog(*roster, recipe);
  CHECK_EQ(Dump(*catalog), Dump(*BuildCatalog(*roster, Recipe{})));
  const Card a = MakeCard(catalog->cards[0], recipe, 0), b = MakeCard(catalog->cards[0], Recipe{}, 0);
  CHECK_EQ(a.contract, b.contract);
  CHECK_EQ(a.career, b.career);
}

TEST(catalog_attributes_from_the_recipe) {
  RosterPlayer p;
  p.ratings.fill(50);
  p.ratings[RatingId(false, "speed")] = 91;
  Recipe recipe;
  recipe.SetList("cards.attributes.checking", {"speed", "no such rating"});
  recipe.SetList("cards.attributes.hands", {"no such rating"});
  CHECK(AttributeRule(recipe)(p) == (std::array<int, 5>{60, 50, 50, 91, 50}));
}

TEST(catalog_overall_the_games_way) {
  // One part worth everything: 3 x speed + 1 x agility between 40 and 90.
  OverallTable one;
  one.parts = {{40, 90, 100, {{RatingId(false, "speed"), 3}, {RatingId(false, "agility"), 1}}}};
  OverallTable other = one;
  other.parts[0].high = 100;
  const OverallTables tables{one, other, one};
  RosterPlayer p;
  p.ratings.fill(36);
  CHECK_EQ(GameOverall(p, tables), 36);  // nothing, but never under 36
  p.ratings[RatingId(false, "speed")] = 80;
  p.ratings[RatingId(false, "agility")] = 70;
  CHECK_EQ(GameOverall(p, tables), 75);  // (310 - 160) * 1000 / 200 = 750
  p.position = 3;
  CHECK_EQ(GameOverall(p, tables), 62);  // 150 * 1000 / 240 = 625
  p.position = 0;
  p.ratings.fill(99);
  CHECK_EQ(GameOverall(p, tables), 99);  // 999, not 1000

  auto roster = *FakeRoster().Snapshot();
  roster.overall = tables;
  const auto catalog = BuildCatalog(roster, Recipe{});
  CHECK_EQ(catalog->game_overall, true);
  CHECK_EQ(catalog->Find(101)->rating, 99);  // all 90
  CHECK_EQ(catalog->Find(112)->rating, 75);  // a defenceman, all 85: 45 of 60
}

TEST(person_names_fold) {
  CHECK_EQ(FoldName("O'Test-Name Jr."), std::string("otestnamejr"));
  CHECK_EQ(FoldName("\xC3\x89t\xC3\xA9 \xC5\xA0\xC4\x8D"), std::string("etesc"));
}

TEST(person_found_whatever_his_id) {
  FakeRoster before, after;
  const auto old = BuildCatalog(*before.Snapshot(), Recipe{});
  const Card card = CardOf(*old, 101);
  // 101 is someone else now; he himself is 300.
  std::swap(after.Bio(101).text, after.Bio(300).text);
  std::swap(after.Bio(101).number["pLKJ"], after.Bio(300).number["pLKJ"]);
  std::swap(after.Bio(101).number["iwsK"], after.Bio(300).number["iwsK"]);
  auto now = BuildCatalog(*after.Snapshot(), Recipe{});
  CHECK(FindPerson(*now, card) == now->Find(300));
  // Another spelling is still him; another birthday or name isn't.
  after.Bio(300).text["RMbQ"] = "L\xC3\xA1st-101";
  CHECK(FindPerson(*BuildCatalog(*after.Snapshot(), Recipe{}), card) != nullptr);
  after.Bio(300).number["iwsK"] += 1;
  CHECK(!FindPerson(*BuildCatalog(*after.Snapshot(), Recipe{}), card));
  // A first name written another way: the same id says it's him.
  FakeRoster nick;
  nick.Bio(101).text["PedH"] = "Firsty";
  now = BuildCatalog(*nick.Snapshot(), Recipe{});
  CHECK(FindPerson(*now, card) == now->Find(101));
  Card moved = card;
  moved.dbid = 999;
  CHECK(!FindPerson(*now, moved));
  // Without the index (a catalog a test made) the answer is the same.
  Catalog plain = *now;
  plain.by_person.clear();
  CHECK(FindPerson(plain, card) == plain.Find(101));
  // Not enough to go by.
  Card nobody;
  nobody.dbid = 101;
  CHECK(!FindPerson(*now, nobody));
}

TEST(person_two_with_one_name_and_birthday) {
  FakeRoster fake;
  const auto same = [&](int id, int as) {
    fake.Bio(id).text = fake.Bio(as).text;
    for (const char* f : {"pLKJ", "iwsK"}) fake.Bio(id).number[f] = fake.Bio(as).number[f];
  };
  same(104, 101);  // both centres
  same(118, 101);  // and a goalie
  auto catalog = BuildCatalog(*fake.Snapshot(), Recipe{});
  CHECK(FindPerson(*catalog, CardOf(*catalog, 101)) == catalog->Find(101));
  CHECK(FindPerson(*catalog, CardOf(*catalog, 104)) == catalog->Find(104));
  Card goalie = CardOf(*catalog, 118), centre = CardOf(*catalog, 101);
  goalie.dbid = centre.dbid = 999;  // from a roster with other ids
  CHECK(FindPerson(*catalog, goalie) == catalog->Find(118));
  CHECK(!FindPerson(*catalog, centre));  // either could be him: the card waits
  // Twins: the first name decides, even when the other has the card's old id.
  FakeRoster twins;
  for (const char* f : {"pLKJ", "iwsK"}) twins.Bio(104).number[f] = twins.Bio(101).number[f];
  twins.Bio(104).text["RMbQ"] = twins.Bio(101).text["RMbQ"];
  catalog = BuildCatalog(*twins.Snapshot(), Recipe{});
  Card twin = CardOf(*catalog, 104);
  twin.dbid = 101;
  CHECK(FindPerson(*catalog, twin) == catalog->Find(104));
}

TEST(refresh_keeps_cards_across_rosters) {
  Fixture f;
  f.SignIn();
  f.ctx.catalog = nullptr;
  RefreshCatalog(f.ctx, f.session);  // no roster yet: nothing happens
  CHECK(!f.ctx.catalog);
  FakeRoster first;
  f.game.SetRoster(first.Snapshot("one"));
  RefreshCatalog(f.ctx, f.session);
  CHECK(f.ctx.catalog && f.ctx.catalog->roster_version == "one");
  CHECK_EQ(f.save.commits, 0);  // no cards, nothing to keep

  const auto add = [&](int id) { return f.Player().AddCard(CardOf(*f.ctx.catalog, id)).cid; };
  const i64 star = add(101), gone = add(102), traded = add(103), moved = add(104);
  f.Player().FindCard(star)->contract = 3;
  f.Player().FindCard(moved)->team = 40;  // a card changed his team
  Card trophy;
  trophy.sub = 145;
  const i64 other = f.Player().AddCard(trophy).cid;
  const auto kept = f.ctx.catalog;
  RefreshCatalog(f.ctx, f.session);
  CHECK(f.ctx.catalog == kept);  // cheap when nothing changed
  CHECK_EQ(f.save.commits, 0);

  FakeRoster second;
  // 101's row is a stranger's now, he took 300's; 102 left; 103 went to club 1 and got better.
  std::swap(second.Bio(101).text, second.Bio(300).text);
  std::swap(second.Bio(101).number["pLKJ"], second.Bio(300).number["pLKJ"]);
  std::swap(second.Bio(101).number["iwsK"], second.Bio(300).number["iwsK"]);
  second.Bio(102).text["RMbQ"] = "Stranger";
  for (FakeRow& r : second.spot.rows)
    if (r.number["TWSX"] == 5103 || r.number["TWSX"] == 5104) r.number["BSXd"] = 1;
  for (FakeRow& r : second.skater.rows)
    if (r.number["zIBw"] == 103)
      for (auto& [field, value] : r.number)
        if (field != "zIBw") value = 97 - 36;
  f.game.SetRoster(second.Snapshot("two"));
  RefreshCatalog(f.ctx, f.session);
  PlayerSave& p = f.Player();
  CHECK_EQ(p.roster, std::string("two"));
  CHECK_EQ(f.save.commits, 1);
  CHECK_EQ(p.cards.size(), std::size_t{5});  // nothing is ever lost
  CHECK_EQ(p.FindCard(star)->dbid, 300);
  CHECK_EQ(p.FindCard(star)->rating, 50);
  CHECK_EQ(p.FindCard(star)->level, 1);
  CHECK_EQ(p.FindCard(star)->team, 40);
  CHECK_EQ(p.FindCard(star)->contract, 3);
  CHECK_EQ(p.FindCard(star)->available, true);
  CHECK_EQ(p.FindCard(gone)->available, false);
  CHECK_EQ(p.FindCard(gone)->dbid, 102);
  CHECK_EQ(p.FindCard(traded)->team, 1);
  CHECK_EQ(p.FindCard(traded)->rating, 99);
  CHECK_EQ(p.FindCard(traded)->price, QuickSellPrice(99, p.FindCard(traded)->rare, Recipe{}));
  CHECK_EQ(p.FindCard(moved)->team, 40);
  CHECK_EQ(p.FindCard(moved)->original_team, 1);
  CHECK_EQ(p.FindCard(other)->available, true);  // not a player

  f.game.SetRoster(first.Snapshot("one"));  // the old roster again: he's back
  RefreshCatalog(f.ctx, f.session);
  CHECK_EQ(p.FindCard(gone)->available, true);
  CHECK_EQ(p.FindCard(star)->dbid, 101);
  CHECK_EQ(p.FindCard(star)->rating, 92);

  auto exact = first.Snapshot("one");  // the same roster, now with the game's overall
  exact->overall = FakeOverall();
  f.game.SetRoster(exact);
  RefreshCatalog(f.ctx, f.session);
  CHECK(f.ctx.catalog->game_overall);
  CHECK_EQ(p.FindCard(star)->rating, f.ctx.catalog->Find(101)->rating);
}

TEST(refresh_keeps_what_the_player_changed) {
  Fixture f;
  f.SignIn();
  FakeRoster roster;
  f.game.SetRoster(roster.Snapshot("one"));
  RefreshCatalog(f.ctx, f.session);
  const i64 cid = f.Player().AddCard(CardOf(*f.ctx.catalog, 101)).cid;
  const i64 untouched = f.Player().AddCard(CardOf(*f.ctx.catalog, 101)).cid;
  const auto card = [&](i64 id) -> Card& { return *f.Player().FindCard(id); };
  CHECK_EQ(card(cid).captaincy, 1);
  const int position = card(cid).position == kLeftWing ? kCenter : kLeftWing;
  card(cid).captaincy = 0;  // the letter taken off, a new position and a new number
  card(cid).position = card(cid).sub = position;
  card(cid).jersey = 98;
  // Every launch reads the roster again.
  f.ctx.catalog = nullptr;
  RefreshCatalog(f.ctx, f.session);
  CHECK_EQ(card(cid).captaincy, 0);
  CHECK_EQ(card(cid).position, position);
  CHECK_EQ(card(cid).sub, position);
  CHECK_EQ(card(cid).jersey, 98);
  // Another roster moves only the card nobody changed.
  card(untouched).captaincy = card(untouched).roster_captaincy = 2;
  card(untouched).jersey = card(untouched).roster_jersey = 55;
  f.game.SetRoster(roster.Snapshot("two"));
  RefreshCatalog(f.ctx, f.session);
  CHECK_EQ(card(untouched).captaincy, 1);
  CHECK_EQ(card(untouched).jersey, f.ctx.catalog->Find(101)->jersey);
  CHECK_EQ(card(cid).jersey, 98);
}
