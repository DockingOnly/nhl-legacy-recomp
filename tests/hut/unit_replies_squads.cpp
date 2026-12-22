#include "unit_replies.h"

using namespace hut_test;

namespace {

bool GoaliesInPlace(const std::vector<const Fields*>& cards) {
  for (std::size_t n = 0; n < cards.size() && n < kSquadDressed; ++n)
    if (tdf::Int(*cards[n], "CID") != 0 && (tdf::Int(*cards[n], "POSI") == kGoalie) != (n >= kSquadSkaters)) return false;
  return true;
}

Fields SaveRequest(const Squad& s, i64 id) {
  return {tdf::I("CHEM", s.chemistry), tdf::I("COPY", 0), tdf::I("FORM", s.formation), tdf::Ints("LINE", s.lines),
          tdf::I("MNGR", 0), tdf::S("NAME", s.name), tdf::Ints("PLRS", s.players), tdf::I("PTNT", 0),
          tdf::I("RDEF", s.defense), tdf::I("RGK", s.goalie), tdf::I("ROFF", s.offense), tdf::I("RTNG", s.rating),
          tdf::I("SLRY", 0), tdf::I("SQID", id), tdf::I("UID", kUserId)};
}

// The test catalog with jerseys: 10 and 11 for team 0, 12 and 13 for team 1.
void AddJerseys(Fixture& f) {
  auto catalog = std::make_shared<Catalog>(*f.ctx.catalog);
  for (CatalogOpponent& o : catalog->opponents) {
    o.jersey_home = 10 + 2 * o.team;
    o.jersey_away = 11 + 2 * o.team;
  }
  f.ctx.catalog = catalog;
}

}  // namespace

TEST(replies_squad_list_and_load_active) {
  Replies f;
  const Reply& list = f.Send(0x2C5);
  CHECK_EQ(Num(list.fields, "ACTV"), f.Player().active_squad);
  CHECK_EQ(StructsOf(list.fields, "SQDS").size(), std::size_t{1});
  const Reply& r = f.Send(0x2C7);
  const Fields& squad = Sub(r.fields, "SQAD");
  const auto players = StructsOf(squad, "PLRS");
  CHECK(players.size() >= kSquadDressed);
  CHECK(GoaliesInPlace(players));
  CHECK_EQ(IntsOf(squad, "LINE").size(), std::size_t{59});
  CHECK_EQ(Num(squad, "UID"), kUserId);
  CHECK(Num(squad, "RTNG") > 0);
}

TEST(replies_squad_with_no_cards) {
  Replies f(false);
  CHECK_EQ(Num(f.Send(0x2C5).fields, "ACTV"), i64{0});
  CHECK_EQ(f.Send(0x2C7).error, 0u);
}

TEST(replies_badge_and_kits) {
  // Never the squad's players here (slice.md, run a1), and never more than five cards.
  Replies f;
  auto items = StructsOf(f.Send(0x2C7).fields, "ACTV");
  CHECK_EQ(items.size(), std::size_t{1});  // the jerseys' numbers aren't known: the badge only
  AddJerseys(f);
  f.ctx.recipe.Set("rewards.team.index", "1");
  Reply r = f.Send(0x2C7);
  items = StructsOf(r.fields, "ACTV");
  CHECK_EQ(items.size(), std::size_t{3});
  if (items.size() != 3) return;
  for (int n = 0; n < 3; ++n) {
    CHECK_EQ(Num(*items[n], "SUB"), i64{n == 0 ? 13 : 11});
    CHECK_EQ(Num(*items[n], "CDST"), i64{100 + n});
    CHECK_EQ(Num(*items[n], "TMID"), i64{1});
    const auto stat = IntsOf(*items[n], "STAT");
    CHECK_EQ(stat[0], i64{n == 0 ? 1 : 11 + n});
    CHECK_EQ(stat[3], i64{n + 1});
    CHECK(!f.Player().FindCard(Num(*items[n], "CID")));
  }
  // A kit card of his own goes first.
  Card& kit = f.AddItem(11, {42});
  const i64 cid = kit.cid;
  f.Send(0x323, {tdf::I("CID", cid), tdf::I("ATYP", 101)});
  r = f.Send(0x2C7);
  CHECK_EQ(Cids(r.fields, "ACTV")[1], cid);
  CHECK_EQ(IntsOf(*StructsOf(r.fields, "ACTV")[1], "STAT")[0], i64{42});
  CHECK_EQ(StructsOf(r.fields, "ACTV").size(), std::size_t{3});
  f.ctx.catalog = nullptr;
  CHECK_EQ(StructsOf(f.Send(0x2C7).fields, "ACTV").size(), std::size_t{1});
}

TEST(replies_the_kit_stays_when_the_squad_changes) {
  Replies f;
  AddJerseys(f);
  Squad& s = f.MakeSquad();
  const auto badge = [&] { return IntsOf(*StructsOf(f.Send(0x2C7).fields, "ACTV")[0], "STAT")[0]; };
  // Everyone in the squad on team 1, then on team 0.
  for (Card& c : f.Player().cards) c.team = 1;
  CHECK_EQ(badge(), i64{1});
  for (Card& c : f.Player().cards) c.team = 0;
  CHECK_EQ(badge(), i64{1});
  CHECK(!s.players.empty());
}

TEST(replies_squad_gap_is_never_closed) {
  Replies f;
  f.MakeSquad().players[3] = 0;
  const i64 next = f.MakeSquad().players[4];
  const Fields& squad = Sub(f.Send(0x2C7).fields, "SQAD");
  const auto cids = Cids(squad, "PLRS");
  CHECK_EQ(cids[3], i64{0});
  CHECK_EQ(cids[4], next);
  CHECK(GoaliesInPlace(StructsOf(squad, "PLRS")));
  for (const i64 slot : IntsOf(squad, "LINE")) CHECK(slot != 3);
}

TEST(replies_squad_player_not_in_the_roster) {
  Replies f;
  const Squad s = f.MakeSquad();
  const i64 out = s.players[0], goalie = s.players[18];
  f.Player().FindCard(out)->available = false;
  f.Player().FindCard(goalie)->available = false;
  const Fields& squad = Sub(f.Send(0x2C7).fields, "SQAD");
  const auto cids = Cids(squad, "PLRS");
  for (const i64 cid : cids) CHECK(cid != out && cid != goalie);
  CHECK(cids[0] > 0);  // the best left stands in
  CHECK(cids[18] > 0);
  CHECK(GoaliesInPlace(StructsOf(squad, "PLRS")));
  CHECK_EQ(std::set<i64>(cids.begin(), cids.end()).size(), cids.size());
  // The save keeps him, for when his player is back.
  CHECK_EQ(f.MakeSquad().players[0], out);
  f.Player().FindCard(out)->available = true;
  CHECK_EQ(Cids(Sub(f.Send(0x2C7).fields, "SQAD"), "PLRS")[0], out);
}

TEST(replies_squad_save_puts_goalies_right) {
  Replies f;
  Squad s = f.MakeSquad();
  std::swap(s.players[2], s.players[18]);
  const i64 skater = s.players[18], goalie = s.players[2];
  s.players[5] = 777777;                        // not the player's
  s.players[6] = static_cast<i64>(0xBEBEBEBE);  // what the game leaves in an empty place
  const Reply& r = f.Send(0x2C4, SaveRequest(s, s.id));
  CHECK_EQ(Num(r.fields, "SQID"), s.id);
  const Squad& saved = *f.Player().FindSquad(s.id);
  CHECK_EQ(saved.players[18], goalie);
  CHECK_EQ(saved.players[2], skater);
  CHECK_EQ(saved.players[5], i64{0});
  CHECK_EQ(saved.players[6], i64{0});
  for (const i64 slot : saved.lines) CHECK(slot != 5 && slot != 6 && slot < kSquadDressed);
  CHECK_EQ(saved.lines[LineSlot("g1")], i64{18});
  CHECK_EQ(f.Player().squads.size(), std::size_t{1});
  CHECK(f.save.commits > 0);
}

TEST(replies_squad_first_save_of_the_game) {
  // The game's own first squad: 20 ids, every line slot -1, ratings 0 (slice.md, run a8).
  Replies f;
  const Squad best = BuildSquad(f.Player().cards);
  Squad s;
  s.lines.assign(kSquadLines, kNoCard);
  s.players.assign(best.players.begin(), best.players.begin() + kSquadDressed);
  const Reply& r = f.Send(0x2C4, SaveRequest(s, 0));
  CHECK_EQ(Num(r.fields, "SQID"), i64{1});
  CHECK_EQ(f.Player().active_squad, i64{1});
  const Squad& saved = f.Player().squads.front();
  for (const i64 slot : saved.lines) CHECK(slot >= 0);
  CHECK(saved.rating > 0 && saved.goalie > 0);
}

TEST(replies_squad_ids_run_out) {
  Replies f;
  const Squad s = f.MakeSquad();
  std::set<i64> ids = {s.id};
  for (int k = 0; k < 18; ++k) {
    const Reply& r = f.Send(0x2C4, SaveRequest(s, 0));
    CHECK_EQ(r.error, 0u);
    ids.insert(Num(r.fields, "SQID"));
  }
  CHECK_EQ(ids.size(), std::size_t{19});
  CHECK_EQ(*ids.rbegin(), i64{19});
  CHECK_EQ(f.Send(0x2C4, SaveRequest(s, 0)).error, 0x005A0000u);
  CHECK_EQ(f.Player().squads.size(), std::size_t{19});
}

TEST(replies_squad_copy) {
  Replies f;
  const Squad s = f.MakeSquad();
  const Reply& r = f.Send(0x2C4, {tdf::I("COPY", 1), tdf::S("NAME", "The copy"), tdf::I("SQID", s.id)});
  const Squad* copy = f.Player().FindSquad(Num(r.fields, "SQID"));
  CHECK(copy && copy->id != s.id);
  if (!copy) return;
  CHECK(copy->players == s.players);
  CHECK_EQ(copy->name, std::string("The copy"));
  CHECK_EQ(f.Player().active_squad, s.id);
}

TEST(replies_squad_rename_delete_switch) {
  Replies f;
  const Squad s = f.MakeSquad();
  const i64 second = Num(f.Send(0x2C4, SaveRequest(s, 0)).fields, "SQID");
  CHECK_EQ(f.Player().active_squad, second);
  CHECK_EQ(f.Send(0x2C6, {tdf::S("NAME", "Second"), tdf::I("SQID", second)}).error, 0u);
  CHECK_EQ(f.Player().FindSquad(second)->name, std::string("Second"));
  CHECK_EQ(f.Send(0x2C6, {tdf::S("NAME", "x"), tdf::I("SQID", 12)}).error, 0x005A0000u);
  // Loading one of his own is choosing it.
  CHECK_EQ(Num(f.Send(0x2C3, {tdf::I("SQID", s.id), tdf::I("UID", kUserId)}).fields, "SQID"), s.id);
  CHECK_EQ(f.Player().active_squad, s.id);
  CHECK_EQ(f.Send(0x2C8, {tdf::I("SQID", s.id)}).error, 0u);
  CHECK_EQ(f.Player().active_squad, second);
  CHECK_EQ(f.Send(0x2C8, {tdf::I("SQID", second)}).error, 0x00280000u);
  CHECK_EQ(f.Send(0x2C8, {tdf::I("SQID", 9)}).error, 0x005A0000u);
}

TEST(replies_opponents) {
  Replies f;
  AddJerseys(f);
  const Reply& r = f.Send(0x2C9, {tdf::I("MAXN", 3), tdf::I("TOR", 80)});
  const auto found = StructsOf(r.fields, "RTLT");
  CHECK_EQ(found.size(), std::size_t{2});
  for (const Fields* o : found) {
    CHECK_EQ(Num(*o, "OID"), kOpponentUserId);
    const i64 id = Num(*o, "SQID"), team = Num(*o, "LOGO");
    CHECK(id >= 1 && id <= 127);
    const Reply& squad = f.Send(0x2C3, {tdf::I("SQID", id), tdf::I("UID", kOpponentUserId)});
    CHECK_EQ(Num(squad.fields, "UID"), kOpponentUserId);
    CHECK_EQ(Num(squad.fields, "SQID"), id);
    CHECK_EQ(Num(squad.fields, "LOGO"), team);
    CHECK_EQ(Num(squad.fields, "JERH"), team);
    CHECK_EQ(Num(squad.fields, "JERA"), team);
    CHECK_EQ(Num(squad.fields, "JEHA"), 10 + 2 * team);
    CHECK_EQ(Num(squad.fields, "JEAA"), 11 + 2 * team);
    const auto cards = StructsOf(squad.fields, "PLRS");
    CHECK_EQ(cards.size(), std::size_t{20});
    CHECK(GoaliesInPlace(cards));
    for (const Fields* c : cards) {
      CHECK(Num(*c, "DBID") != 0);
      CHECK(!f.Player().FindCard(Num(*c, "CID")) && Num(*c, "CID") > 0);
      CHECK_EQ(Num(*c, "UID"), kOpponentUserId);
    }
  }
  CHECK_EQ(StructsOf(f.Send(0x2C9, {tdf::I("MAXN", 1)}).fields, "RTLT").size(), std::size_t{1});
  CHECK_EQ(f.save.commits, 0);  // nothing of the player's changed
}

TEST(replies_opponents_the_game_would_refuse) {
  Replies f;
  auto catalog = std::make_shared<Catalog>(*f.ctx.catalog);
  CatalogOpponent over = catalog->opponents[0], gap = over, order = over;
  over.squad.id = 128;
  gap.squad.id = 50;
  gap.squad.players[4] = 0;
  order.squad.id = 51;
  std::swap(order.squad.players[0], order.squad.players[18]);
  catalog->opponents.insert(catalog->opponents.end(), {over, gap, order});
  f.ctx.catalog = catalog;
  for (int k = 0; k < 20; ++k)
    for (const Fields* o : StructsOf(f.Send(0x2C9, {tdf::I("MAXN", 10)}).fields, "RTLT")) CHECK(Num(*o, "SQID") <= 2);
  // Team of the Week (SQID 0): somebody, rather than nobody.
  CHECK_EQ(StructsOf(f.Send(0x2C3, {tdf::I("SQID", 0), tdf::I("UID", 0)}).fields, "PLRS").size(), std::size_t{20});
}

TEST(replies_opponents_without_a_catalog) {
  Replies f(false);
  f.ctx.catalog = nullptr;
  const Reply& r = f.Send(0x2C9, {tdf::I("MAXN", 3)});
  CHECK_EQ(r.error, 0u);
  CHECK(tdf::Find(r.fields, "RTLT"));
  CHECK_EQ(f.Send(0x2C3, {tdf::I("SQID", 1), tdf::I("UID", kOpponentUserId)}).error, 0x005B0000u);
}

TEST(replies_build_squad_short_of_players) {
  // No defenders: forwards take their places, and the goalies keep theirs.
  Replies f;
  std::vector<Card> cards;
  for (const Card& c : f.Player().cards)
    if (c.position != kLeftDefense && c.position != kRightDefense) cards.push_back(c);
  Squad s = BuildSquad(cards);
  for (int n = 0; n < kSquadDressed; ++n) CHECK(s.players[n] > 0);
  for (const i64 slot : s.lines) CHECK(slot >= 0 && slot < kSquadDressed);
  for (int n = 18; n < 20; ++n) CHECK_EQ(f.Player().FindCard(s.players[n])->position, int{kGoalie});
  // Four skaters and a goalie: gaps, and the goalie still at 18.
  cards.clear();
  int skaters = 0;
  bool goalie = false;
  for (const Card& c : f.Player().cards) {
    if (c.position == kGoalie ? goalie : skaters == 4) continue;
    (c.position == kGoalie) ? void(goalie = true) : void(++skaters);
    cards.push_back(c);
  }
  s = BuildSquad(cards);
  CHECK_EQ(std::count(s.players.begin(), s.players.begin() + kSquadSkaters, i64{0}), std::ptrdiff_t{14});
  CHECK(s.players[18] > 0);
  CHECK_EQ(s.players[19], i64{0});
  CHECK_EQ(s.lines[LineSlot("g1")], i64{18});
  CHECK_EQ(s.lines[LineSlot("g2")], kNoCard);
}
