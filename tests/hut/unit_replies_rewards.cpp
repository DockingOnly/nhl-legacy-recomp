#include "deck.h"
#include "unit_replies.h"

using namespace hut_test;

namespace {

Fields Kickoff(const std::vector<i64>& dressed) { return {tdf::Ints("ACID", dressed), tdf::I("STAT", 1), tdf::I("UID", kUserId)}; }
Fields Whistle(i64 coins, i64 result) { return {tdf::I("CRED", coins), tdf::I("PGMR", result), tdf::I("STAT", 2), tdf::I("UID", kUserId)}; }
Fields Final(i64 id, i64 stage, bool won, i64 own = 3, i64 other = 2, bool overtime = false) {
  return {tdf::I("ID", id), tdf::I("OT", overtime), tdf::I("SCAW", other), tdf::I("SCHO", own), tdf::I("STAT", stage), tdf::I("UWNG", won)};
}
std::vector<i64> Dressed(Replies& f) {
  const Squad& s = f.MakeSquad();
  return {s.players.begin(), s.players.begin() + kSquadDressed};
}

}  // namespace

// The game never took in the second start's answer, so it ends that match with the first one's ID.
TEST(replies_an_old_id_ends_the_match_being_played) {
  Replies f;
  const auto dressed = Dressed(f);
  const i64 old = Num(f.Send(0x3E8).fields, "ID");
  f.Send(0x131, Kickoff(dressed));
  f.Send(0x131, Whistle(100, 1));
  f.Send(0x3E9, Final(old, 2, true));
  f.Send(0x3E8);
  f.Send(0x131, Kickoff(dressed));
  f.Send(0x131, Whistle(100, 1));
  f.Send(0x3E9, Final(old, 2, true));
  MatchRecord m = LoadRecord(f.Player());
  CHECK_EQ(m.finished, i64{2});
  CHECK_EQ(m.won, i64{2});
  f.Send(0x3E9, Final(old, 2, true));  // and once more: nothing is being played
  m = LoadRecord(f.Player());
  CHECK_EQ(m.finished, i64{2});
}

TEST(replies_match_pays_once) {
  Replies f;
  const auto dressed = Dressed(f);
  const i64 id = Num(f.Send(0x3E8, {tdf::I("GMID", 1), tdf::I("TID", 0)}).fields, "ID");
  CHECK(id > 0);
  Reply r = f.Send(0x131, Kickoff(dressed));
  CHECK_EQ(Num(r.fields, "CRED"), i64{1000});  // the balance, or the game would show 0
  CHECK(Num(Sub(r.fields, "VER"), "VGEN") > 0);
  r = f.Send(0x131, Whistle(400, 1));
  CHECK_EQ(Num(r.fields, "CRED"), i64{1400});
  CHECK_EQ(Num(r.fields, "BNUS"), i64{0});
  CHECK_EQ(Num(f.Send(0x3E9, Final(id, 2, true)).fields, "NUM"), i64{0});
  // All of it again.
  CHECK_EQ(Num(f.Send(0x131, Whistle(400, 1)).fields, "CRED"), i64{1400});
  f.Send(0x3E9, Final(id, 2, true));
  const MatchRecord m = LoadRecord(f.Player());
  CHECK_EQ(m.played, i64{1});
  CHECK_EQ(m.won, i64{1});
  CHECK_EQ(m.win_streak, i64{1});
  CHECK_EQ(m.started, i64{1});
  CHECK_EQ(m.finished, i64{1});
  const Reply& reliability = f.Send(0x3EA);
  CHECK_EQ(Num(reliability.fields, "MST"), i64{1});
  CHECK_EQ(Num(reliability.fields, "MFI"), i64{1});
}

TEST(replies_match_in_another_order) {
  // The face-off's two requests go out together, and so do the end's.
  Replies f;
  f.Send(0x131, Kickoff(Dressed(f)));
  const i64 id = Num(f.Send(0x3E8).fields, "ID");
  f.Send(0x3E9, Final(id, 2, false, 2, 3, true));
  CHECK_EQ(Num(f.Send(0x131, Whistle(150, 4)).fields, "CRED"), i64{1150});
  CHECK_EQ(Num(f.Send(0x131, Whistle(150, 4)).fields, "CRED"), i64{1150});
  const MatchRecord m = LoadRecord(f.Player());
  CHECK_EQ(m.started, i64{1});
  CHECK_EQ(m.played, i64{1});
  CHECK_EQ(m.overtime, i64{1});
  CHECK_EQ(m.lost, i64{0});
}

TEST(replies_match_left_and_a_new_one) {
  Replies f;
  const auto dressed = Dressed(f);
  const i64 first = Num(f.Send(0x3E8).fields, "ID");
  f.Send(0x131, Kickoff(dressed));  // and the game is switched off
  const i64 second = Num(f.Send(0x3E8).fields, "ID");
  CHECK(second != first);
  f.Send(0x131, Kickoff(dressed));
  CHECK_EQ(Num(f.Send(0x131, Whistle(0, 2)).fields, "CRED"), i64{1000});  // he quits
  f.Send(0x3E9, Final(second, 1, false, 0, 4));
  MatchRecord m = LoadRecord(f.Player());
  CHECK_EQ(m.started, i64{2});
  CHECK_EQ(m.finished, i64{0});
  CHECK_EQ(m.lost, i64{1});
  // Not counted (STAT 3): nothing in the record.
  const i64 third = Num(f.Send(0x3E8).fields, "ID");
  f.Send(0x131, Kickoff(dressed));
  f.Send(0x131, Whistle(0, 0));
  f.Send(0x3E9, Final(third, 3, false, 0, 0));
  CHECK_EQ(LoadRecord(f.Player()).played, i64{1});
  // The online flags change nothing here, and an unknown match doesn't stop anything.
  f.Send(0x131, Kickoff(dressed));
  CHECK_EQ(f.Send(0x131, {tdf::I("CRED", 100), tdf::I("DISC", 1), tdf::I("PGMR", 2), tdf::I("QUIT", 1), tdf::I("STAT", 2)}).error, 0u);
  CHECK_EQ(f.Send(0x3E9, Final(98765, 2, false)).error, 0u);
}

TEST(replies_match_coins_recipe) {
  Replies f;
  f.ctx.recipe.Set("rewards.coins.scale", "2.5");
  f.Send(0x3E8);
  CHECK_EQ(Num(f.Send(0x131, Whistle(100, 1)).fields, "CRED"), i64{1250});
  f.ctx.recipe.Set("rewards.coins.most_per_match", "300");
  f.Send(0x3E8);
  CHECK_EQ(Num(f.Send(0x131, Whistle(1000, 1)).fields, "CRED"), i64{1550});
  f.Send(0x3E8);
  CHECK_EQ(Num(f.Send(0x131, Whistle(-5000, 1)).fields, "CRED"), i64{1550});
}

TEST(replies_match_list_stays_short) {
  Replies f;
  for (int k = 0; k < 120; ++k) {
    f.Send(0x3E8);
    f.Send(0x131, Whistle(1, k % 2 ? 1 : 2));
  }
  CHECK_EQ(StructsOf(f.Player().sections["matches"], "LIST").size(), std::size_t{50});
  CHECK_EQ(LoadRecord(f.Player()).played, i64{120});
  CHECK_EQ(f.Player().credits, i64{1120});
}

TEST(replies_a_cup_match) {
  // The game adds a won cup's prize to its CRED: it is paid once, and not scaled as a match's coins.
  Replies f;
  f.ctx.recipe.Set("rewards.coins.scale", "2");
  const auto dressed = Dressed(f);
  const Reply& cups = f.Send(0x38A, {tdf::I("CNUM", 50), tdf::I("STRT", 0)});
  CHECK_EQ(cups.error, 0u);
  // A cup number nobody entered is an ordinary match.
  const i64 id = Num(f.Send(0x3E8, {tdf::I("TID", 987)}).fields, "ID");
  f.Send(0x131, Kickoff(dressed));
  CHECK_EQ(Num(f.Send(0x131, Whistle(100, 1)).fields, "CRED"), i64{1200});
  Fields finish = Final(id, 2, true);
  finish.push_back(tdf::I("TRID", 987));
  CHECK_EQ(f.Send(0x3E9, finish).error, 0u);
}

TEST(replies_contracts) {
  Replies f;
  const auto dressed = Dressed(f);
  const int before = f.Player().FindCard(dressed[0])->contract;
  const auto play = [&] {
    const i64 id = Num(f.Send(0x3E8).fields, "ID");
    f.Send(0x131, Kickoff(dressed));
    f.Send(0x131, Whistle(100, 1));
    f.Send(0x131, Whistle(100, 1));
    f.Send(0x3E9, Final(id, 2, true));
  };
  play();
  CHECK_EQ(f.Player().FindCard(dressed[0])->contract, before);  // off unless asked for
  f.ctx.recipe.Set("rewards.upkeep.contracts", "true");
  play();
  int down = 0;
  for (const Card& c : f.Player().cards) down += before - c.contract;
  CHECK_EQ(down, 20);  // one game off each of the 20, once
  f.ctx.recipe.Set("rewards.upkeep.contract_games", "100");
  play();
  CHECK_EQ(f.Player().FindCard(dressed[0])->contract, 0);
}

TEST(replies_update_credits) {
  Replies f;
  CHECK_EQ(Num(f.Send(0x12E, {tdf::I("CRED", 50), tdf::I("TRST", 1)}).fields, "CRED"), i64{1050});
  CHECK_EQ(Num(f.Send(0x12E, {tdf::I("CRED", -1050), tdf::I("TRST", 1)}).fields, "CRED"), i64{0});
  CHECK_EQ(f.Send(0x12E, {tdf::I("CRED", -1), tdf::I("TRST", 1)}).error, 0x00050000u);
  CHECK_EQ(f.Player().credits, i64{0});
  CHECK(Num(f.Send(0x12E, {tdf::I("CRED", 0), tdf::I("TRST", 2)}).fields, "PENT") > 0);
  f.Send(0x12E, {tdf::I("CRED", 4'000'000'000), tdf::I("TRST", 1)});
  CHECK_EQ(f.Player().credits, kMaxCredits);
}

TEST(replies_injury_and_the_quiet_ones) {
  Replies f;
  const i64 cid = f.Player().cards.front().cid;
  const Fields hurt = {tdf::Structs("INJ", {{tdf::I("CID", cid), tdf::I("INJG", 3), tdf::I("INJT", 1)}})};
  CHECK_EQ(f.Send(0x137, hurt).error, 0u);
  CHECK_EQ(f.Player().FindCard(cid)->injury_games, 0);
  CHECK_EQ(f.Send(0x12F).error, 0u);
  CHECK_EQ(f.Send(0x132, {tdf::I("RES", 1)}).error, 0u);
  CHECK_EQ(Num(f.Send(0x138).fields, "EST"), i64{0});
}

TEST(replies_special_rewards) {
  Replies f;
  const auto reward = [&](i64 kind, i64 parameter, std::vector<Fields> scenarios = {}) {
    const Fields& r = f.Send(0x19A, {tdf::I("PARM", parameter), tdf::I("RWRD", kind), tdf::Structs("SMRW", std::move(scenarios))}).fields;
    CHECK_EQ(Num(r, "RET"), i64{0});
    return Num(r, "COIN");
  };
  CHECK_EQ(reward(0x200, 300), i64{300});
  CHECK_EQ(reward(0x200, 5000), i64{1000});
  CHECK_EQ(reward(0x400, -1), i64{0});
  CHECK_EQ(f.Player().credits, i64{2300});
  // A scenario: asked for, claimed, and claimed again with one more difficulty.
  const Fields played = {tdf::I("SMID", 4), tdf::Ints("SMRA", {1, -1, 0, -1})};
  const i64 before = f.Player().credits;
  CHECK_EQ(reward(0x1000, 1, {played}), i64{200});
  CHECK_EQ(f.Player().credits, before);
  CHECK_EQ(reward(0x1000, 0, {played}), i64{200});
  CHECK_EQ(reward(0x1000, 0, {played}), i64{0});
  CHECK_EQ(reward(0x1000, 0, {{tdf::I("SMID", 4), tdf::Ints("SMRA", {1, 1, 0, -1})}}), i64{100});
  CHECK_EQ(f.Player().credits, before + 300);
}

// A whole team pays a pack, not coins.
struct TeamPage : Replies {
  explicit TeamPage(bool with_cards = true) : Replies(with_cards) {
    auto teams = std::make_shared<Catalog>(*ctx.catalog);
    teams->teams.push_back({2, "Test Team C", "TTC", 0});  // nobody plays there
    ctx.catalog = teams;
    EnsureActiveSquad(ctx, Player());
  }
  const Fields& Team(i64 team) {
    for (const Fields* t : StructsOf(Send(0x320, {tdf::I("CONT", 4), tdf::I("VALU", 0)}).fields, "TTLS"))
      if (Num(*t, "TEAM") == team) return *t;
    static const Fields none;
    return none;
  }
  i64 Have(i64 team) {
    for (const Fields* r : StructsOf(Send(0x320, {tdf::I("CONT", 4), tdf::I("VALU", 0)}).fields, "STAT"))
      if (Num(*r, "CTVL") == team && Num(*r, "TYPE") == 1) return Num(*r, "VALU");
    return -1;
  }
  void Claim(i64 team) {
    const Reply& r = Send(0x19A, {tdf::I("PARM", team), tdf::I("RWRD", 0x800)});
    CHECK_EQ(r.error, 0u);
    CHECK_EQ(Num(r.fields, "COIN"), i64{0});
    CHECK_EQ(Player().credits, i64{1000});
  }
  std::size_t New() { return StructsOf(Send(0x12D).fields, "UCDL").size(); }
};

TEST(replies_a_whole_team_pays_a_pack_once) {
  TeamPage f;
  CHECK_EQ(f.Have(1), i64{30});
  CHECK_EQ(Num(f.Team(1), "TCTP"), i64{30});
  CHECK_EQ(Num(f.Team(1), "RWRD"), i64{1});
  CHECK_EQ(Num(f.Team(1), "ULCK"), i64{0});
  const i64 version = f.Player().version_unassigned;
  const int commits = f.save.commits;
  f.now += 60;
  f.Claim(1);
  CHECK_EQ(f.save.commits, commits + 1);
  CHECK_EQ(f.Player().version_unassigned, version + 1);
  CHECK_EQ(f.New(), std::size_t{8});  // the Big Club Pack
  CHECK_EQ(Num(f.Team(1), "ULCK"), kNow + 60);
  CHECK_EQ(Num(f.Team(0), "ULCK"), i64{0});

  f.now += 60;
  f.Claim(1);
  TeamPage again(false);  // a new server, and the same save
  again.Player() = f.Player();
  again.now = f.now;
  again.Claim(1);
  CHECK_EQ(again.New(), std::size_t{8});
  CHECK_EQ(Num(again.Team(1), "ULCK"), kNow + 60);
  again.Claim(0);  // the other team has its own
  CHECK_EQ(again.New(), std::size_t{16});
  CHECK_EQ(Num(again.Team(0), "ULCK"), kNow + 120);
  CHECK_EQ(Num(again.Team(1), "ULCK"), kNow + 60);
}

TEST(replies_a_team_not_collected_pays_nothing) {
  TeamPage f;
  Card& away = *std::find_if(f.Player().cards.begin(), f.Player().cards.end(), [](const Card& c) { return c.team == 0; });
  for (const int deck : {kDeckUnassigned, kDeckEscrow}) {  // not in the collection yet, or no longer
    away.deck = deck;
    CHECK_EQ(f.Have(0), i64{29});
    f.Claim(0);
  }
  away.deck = kDeckStickerBook;
  away.dbid = 9999;  // someone else in the team's sweater doesn't fill the place
  CHECK_EQ(f.Have(0), i64{29});
  f.Claim(0);
  CHECK_EQ(Num(f.Team(0), "ULCK"), i64{0});
  // A team without cards, whose 0 of 0 looks complete to the game, and one that isn't there.
  CHECK_EQ(Num(f.Team(2), "TCTP"), i64{0});
  CHECK_EQ(Num(f.Team(2), "RWRD"), i64{0});
  f.Claim(2);
  f.Claim(55);
  CHECK_EQ(Num(f.Team(2), "ULCK"), i64{0});
  CHECK_EQ(f.New(), std::size_t{0});
  CHECK_EQ(f.Player().cards.size(), std::size_t{60});
}

TEST(replies_a_team_pack_waits_for_room) {
  TeamPage f;
  for (int k = 0; k < 33; ++k) f.Player().AddCard(MakeCard(f.ctx.catalog->cards[k], {}, 0)).deck = kDeckUnassigned;
  const i64 version = f.Player().version_unassigned;
  f.Claim(1);  // 33 and 8
  CHECK_EQ(f.New(), std::size_t{33});
  CHECK_EQ(f.Player().version_unassigned, version);
  CHECK_EQ(Num(f.Team(1), "ULCK"), i64{0});  // so the game asks again
  f.Send(0x193, {tdf::I("CID", f.Player().cards.back().cid)});
  f.Player().credits = 1000;
  f.Claim(1);
  CHECK_EQ(f.New(), std::size_t{40});
  CHECK_EQ(Num(f.Team(1), "ULCK"), kNow);
}

TEST(replies_a_team_paid_before_the_times_were_kept) {
  TeamPage f;
  f.Player().created = kNow - 500;
  f.Player().sections["collection"] = {tdf::Ints("PAID", {1})};
  f.Claim(1);
  CHECK_EQ(f.New(), std::size_t{0});
  f.Claim(0);
  CHECK_EQ(f.New(), std::size_t{8});
  CHECK_EQ(Num(f.Team(1), "ULCK"), kNow - 500);
  CHECK_EQ(Num(f.Team(0), "ULCK"), kNow);
}

TEST(replies_a_whole_visit) {
  // Entry, a match, its reward, the players' new numbers, a card sold and a squad save; then the
  // game again, from what was saved. The end's requests are in the order of run b4.
  Replies f;
  CHECK_EQ(f.Send(0x65, {tdf::I("CP", 0)}).error, 0u);
  CHECK_EQ(Num(f.Send(0x2C5).fields, "ACTV"), i64{1});
  CHECK_EQ(f.Send(0x68).error, 0u);
  CHECK_EQ(Num(Sub(f.Send(0x12D).fields, "GEN"), "CRED"), i64{1000});
  CHECK_EQ(f.Send(0x6A).error, 0u);
  CHECK_EQ(f.Send(0x3EA).error, 0u);
  CHECK_EQ(f.Send(0x198).error, 0u);
  const Fields& squad = Sub(f.Send(0x2C7).fields, "SQAD");
  const auto cids = Cids(squad, "PLRS");
  CHECK(cids.size() >= kSquadDressed);

  const Reply& search = f.Send(0x2C9, {tdf::I("MAXN", 3), tdf::I("TOR", Num(squad, "RTNG"))});
  const auto opponents = StructsOf(search.fields, "RTLT");
  CHECK_EQ(opponents.size(), std::size_t{2});
  const Reply& other = f.Send(0x2C3, {tdf::I("SQID", Num(*opponents[0], "SQID")), tdf::I("UID", kOpponentUserId)});
  CHECK_EQ(StructsOf(other.fields, "PLRS").size(), std::size_t{20});
  const i64 id = Num(f.Send(0x3E8, {tdf::I("GMID", 1)}).fields, "ID");
  const std::vector<i64> dressed(cids.begin(), cids.begin() + kSquadDressed);
  f.Send(0x131, Kickoff(dressed));
  f.Send(0x132, {tdf::I("OID", kOpponentUserId), tdf::I("RES", 1)});
  CHECK_EQ(Num(f.Send(0x131, Whistle(412, 1)).fields, "CRED"), i64{1412});
  f.Send(0x3E9, Final(id, 2, true, 5, 1));
  std::vector<Fields> changes;
  for (const i64 cid : dressed)
    changes.push_back({tdf::I("CID", cid), tdf::I("DBID", 0), tdf::I("FTNS", 50), tdf::I("MORL", 1), tdf::I("RTNG", 0),
                       tdf::Ints("STAT", {1, 0, 0, 0, 0})});
  CHECK_EQ(StructsOf(f.Send(0x196, {tdf::Structs("CARD", changes)}).fields, "PLRS").size(), std::size_t{20});
  CHECK_EQ(Num(f.Send(0x3EA).fields, "MFI"), i64{1});

  i64 sold = 0;
  for (const Card& c : f.Player().cards)
    if (std::find(cids.begin(), cids.end(), c.cid) == cids.end()) sold = c.cid;
  const i64 price = f.Player().FindCard(sold)->price;
  CHECK_EQ(Num(f.Send(0x193, {tdf::I("CID", sold)}).fields, "CRED"), 1412 + price);
  Squad lines = *f.Player().FindSquad(1);
  std::swap(lines.lines[0], lines.lines[3]);
  f.Send(0x2C4, {tdf::Ints("LINE", lines.lines), tdf::Ints("PLRS", lines.players), tdf::I("RDEF", lines.defense),
                 tdf::I("RGK", lines.goalie), tdf::I("ROFF", lines.offense), tdf::I("RTNG", lines.rating), tdf::I("SQID", 1)});
  f.Send(0x66);

  Replies again(false);  // a new server, and the same save
  again.Player() = f.Player();
  again.now += 3600;
  CHECK_EQ(again.Send(0x65).error, 0u);
  const Fields& deck = again.Send(0x12D).fields;
  CHECK_EQ(Num(Sub(deck, "GEN"), "CRED"), 1412 + price);
  CHECK_EQ(At(IntsOf(Sub(deck, "GEN"), "STAT"), 8), i64{1});
  const Fields& after = Sub(again.Send(0x2C7).fields, "SQAD");
  CHECK(Cids(after, "PLRS") == cids);
  CHECK(IntsOf(after, "LINE") == lines.lines);
  for (std::size_t n = 0; n < kSquadDressed; ++n) {
    CHECK_EQ(At(IntsOf(*StructsOf(after, "PLRS")[n], "STAT"), 0), i64{1});
    CHECK(Num(*StructsOf(after, "PLRS")[n], "RTNG") > 0);
  }
  const auto collection = Cids(again.Send(0x322, {tdf::I("CTYP", 1), tdf::I("NUMR", 100)}).fields, "SRES");
  CHECK_EQ(collection.size(), std::size_t{59});
  CHECK(std::find(collection.begin(), collection.end(), sold) == collection.end());
}
