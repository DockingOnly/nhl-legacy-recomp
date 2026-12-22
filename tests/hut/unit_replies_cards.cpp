#include "hut_auction.h"
#include "unit_replies.h"

using namespace hut_test;

namespace {

Fields Search(std::vector<Field> set = {}) {
  Fields f = {tdf::I("AHSD", 255), tdf::I("BASE", 0),  tdf::I("COLL", 0),  tdf::I("COUN", -1), tdf::I("CTCY", -1),
              tdf::I("CTYP", 1),   tdf::I("FORM", -1), tdf::I("LEAG", -1), tdf::I("LEV", 10),  tdf::I("NAT", -1),
              tdf::I("NUMR", 100), tdf::I("POS", -1),  tdf::I("STAT", 0),  tdf::I("STRT", 0),  tdf::I("TEAM", -1),
              tdf::I("UID", kUserId)};
  for (Field& x : set) SetField(f, x);
  return f;
}

}  // namespace

TEST(replies_move_card) {
  Replies f;
  const i64 cid = f.Player().cards[0].cid, general = f.Player().version_general, escrow = f.Player().version_escrow;
  Reply r = f.Send(0x130, {tdf::I("CID", cid), tdf::I("DECK", kDeckEscrow)});
  CHECK_EQ(r.error, 0u);
  CHECK_EQ(f.Player().FindCard(cid)->deck, int{kDeckEscrow});
  CHECK_EQ(Num(Sub(r.fields, "VER"), "VESC"), escrow + 1);
  CHECK_EQ(Num(Sub(r.fields, "VER"), "VGEN"), general + 1);
  CHECK_EQ(Num(Sub(r.fields, "VER"), "VUNA"), i64{-1});
  // Already there, as a won bid sends it: nothing changes, no version either.
  r = f.Send(0x130, {tdf::I("CID", cid), tdf::I("DECK", kDeckEscrow)});
  CHECK_EQ(r.error, 0u);
  for (const tdf::Tag tag : {tdf::Tag("VESC"), tdf::Tag("VGEN"), tdf::Tag("VUNA")})
    CHECK_EQ(Num(Sub(r.fields, "VER"), tag), i64{-1});
  CHECK_EQ(f.Player().version_escrow, escrow + 1);

  CHECK_EQ(f.Send(0x130, {tdf::I("CID", 9999), tdf::I("DECK", 7)}).error, 0x00040000u);
  CHECK_EQ(f.Send(0x130, {tdf::I("CID", cid), tdf::I("DECK", 55)}).error, 0x005A0000u);
  f.Player().cards[2].available = false;
  CHECK_EQ(f.Send(0x130, {tdf::I("CID", f.Player().cards[2].cid), tdf::I("DECK", 6)}).error, 0x00040000u);
}

TEST(replies_move_card_full_piles) {
  Replies f;
  auto& cards = f.Player().cards;
  for (int k = 0; k < 30; ++k) cards[k].deck = kDeckEscrow;
  CHECK_EQ(f.Send(0x130, {tdf::I("CID", cards[30].cid), tdf::I("DECK", kDeckEscrow)}).error, 0x000F0000u);
  // Changing places with one that is there is fine.
  CHECK_EQ(f.Send(0x130, {tdf::I("CID", cards[30].cid), tdf::I("DECK", kDeckEscrow), tdf::I("SWAP", cards[0].cid)}).error, 0u);
  CHECK_EQ(cards[30].deck, int{kDeckEscrow});
  CHECK_EQ(cards[0].deck, int{kDeckStickerBook});
  for (Card& c : cards) c.deck = kDeckStickerBook;
  for (int k = 0; k < 40; ++k) cards[k].deck = kDeckUnassigned;
  CHECK_EQ(f.Send(0x130, {tdf::I("CID", cards[45].cid), tdf::I("DECK", kDeckUnassigned)}).error, 0x00200000u);
}

TEST(replies_a_listed_card_stays_where_it_is) {
  Replies f;
  const Squad squad = f.MakeSquad();
  const i64 cid = f.Player().cards.back().cid;
  CHECK(std::find(squad.players.begin(), squad.players.end(), cid) == squad.players.end());
  f.Send(0x130, {tdf::I("CID", cid), tdf::I("DECK", kDeckEscrow)});
  CHECK_EQ(f.Send(0x2BD, {tdf::I("CID", cid), tdf::I("CRED", 5000), tdf::I("PRD", 3600), tdf::I("RESV", 300)}).error, 0u);
  CHECK(AuctionHolds(f.ctx, f.session, cid));
  CHECK_EQ(f.Send(0x130, {tdf::I("CID", cid), tdf::I("DECK", 7)}).error, 0x00080000u);
  CHECK_EQ(f.Send(0x193, {tdf::I("CID", cid)}).error, 0x00080000u);
  CHECK_EQ(f.Send(0x194, {tdf::I("CID", cid)}).error, 0x00080000u);
  CHECK_EQ(f.Send(0x197, {tdf::I("CID", cid)}).error, 0x00080000u);
  CHECK_EQ(f.Send(0x19B, {tdf::I("CID", cid)}).error, 0x00080000u);
  CHECK_EQ(f.Send(0x133, {tdf::Structs("LIST", {{tdf::I("CID", cid), tdf::I("DTYP", 7)}})}).error, 0x00080000u);
  const i64 item = f.AddItem(201, {0, 5, 5, 5}).cid;
  CHECK_EQ(f.Send(0x195, {tdf::I("CID", item), tdf::Ints("CIDT", {cid})}).error, 0x00080000u);
  std::vector<i64> players = squad.players;
  players[0] = cid;
  CHECK_EQ(f.Send(0x2C4, {tdf::Ints("PLRS", players), tdf::I("SQID", squad.id)}).error, 0x00080000u);
  CHECK_EQ(f.Player().FindCard(cid)->deck, int{kDeckEscrow});
  CHECK(f.Player().FindCard(item) != nullptr);
  CHECK(f.Player().FindSquad(squad.id)->players == squad.players);
  CHECK_EQ(Cids(f.Send(0x12D).fields, "ECDL").size(), std::size_t{1});  // still in the pile the game draws
}

TEST(replies_a_sale_shows_in_deck_info) {
  // The clock settles listings as deckInfo is asked for: sold (the coins come, the card goes) or back.
  Replies f;
  const i64 cid = f.Player().cards.back().cid;
  f.MakeSquad();
  f.Send(0x130, {tdf::I("CID", cid), tdf::I("DECK", kDeckEscrow)});
  CHECK_EQ(f.Send(0x2BD, {tdf::I("CID", cid), tdf::I("CRED", 50), tdf::I("PRD", 3600), tdf::I("RESV", 50)}).error, 0u);
  f.now += 400000;
  const Fields& r = f.Send(0x12D).fields;
  CHECK(!AuctionHolds(f.ctx, f.session, cid));
  const bool sold = !f.Player().FindCard(cid);
  CHECK_EQ(Num(Sub(r, "GEN"), "CRED") > 1000, sold);
  CHECK_EQ(Cids(r, "ECDL").empty(), sold);
}

TEST(replies_assign_cards) {
  Replies f(false);
  for (int k = 0; k < 3; ++k) f.Player().AddCard(MakeCard(f.ctx.catalog->cards[k], f.ctx.recipe, 0)).deck = kDeckNone;
  std::vector<Fields> list;
  for (const Card& c : f.Player().cards)
    list.push_back({tdf::I("CID", c.cid), tdf::I("CSTT", 1), tdf::I("DPOS", 0), tdf::I("DTYP", 7)});
  const i64 unassigned = f.Player().version_unassigned;
  const Reply& r = f.Send(0x133, {tdf::Structs("LIST", list)});
  CHECK_EQ(r.error, 0u);
  for (const Card& c : f.Player().cards) {
    CHECK_EQ(c.deck, int{kDeckStickerBook});
    CHECK_EQ(c.state, 1);
  }
  CHECK_EQ(Num(Sub(r.fields, "VER"), "VUNA"), unassigned + 1);
  CHECK(Cids(f.Send(0x12D).fields, "UCDL").empty());
  CHECK_EQ(f.Send(0x133, {tdf::Structs("LIST", {{tdf::I("CID", 555), tdf::I("DTYP", 7)}})}).error, 0x00040000u);
}

TEST(replies_active_items) {
  Replies f;
  const i64 home = f.AddItem(11).cid, other = f.AddItem(11).cid;
  CHECK_EQ(Num(f.Send(0x323, {tdf::I("ATYP", 101), tdf::I("CID", home)}).fields, "CID"), home);
  CHECK_EQ(f.Player().FindCard(home)->state, 101);
  f.Send(0x133, {tdf::Structs("LIST", {{tdf::I("CID", other), tdf::I("CSTT", 101), tdf::I("DTYP", 7)}})});
  CHECK_EQ(f.Player().FindCard(other)->state, 101);
  CHECK_EQ(f.Player().FindCard(home)->state, 1);  // one home kit at a time, and 1 is a normal card
  CHECK_EQ(Cids(f.Send(0x322, Search({tdf::I("CTYP", 102), tdf::I("STAT", 101)})).fields, "SRES").size(), std::size_t{1});
  CHECK_EQ(Cids(f.Send(0x322, Search({tdf::I("CTYP", 0), tdf::I("STAT", 255)})).fields, "SRES").size(), std::size_t{1});
  CHECK_EQ(f.Send(0x323, {tdf::I("ATYP", 101), tdf::I("CID", 9999)}).error, 0x00040000u);
}

TEST(replies_view_cards) {
  Replies f;
  auto& cards = f.Player().cards;
  cards[1].available = false;
  const auto seen = Cids(f.Send(0x192, {tdf::Ints("CARD", {cards[0].cid, cards[1].cid, cards[2].cid, 4444})}).fields, "CDAT");
  CHECK_EQ(seen.size(), std::size_t{2});
  CHECK_EQ(f.Send(0x192, {tdf::Ints("CARD", {4444})}).error, 0x00040000u);
}

TEST(replies_discard_card) {
  Replies f;
  const i64 squad = f.MakeSquad().id, cid = f.MakeSquad().players[0];
  f.Player().FindCard(cid)->price = 250;
  const Reply& r = f.Send(0x193, {tdf::I("CID", cid), tdf::I("CRED", 999999)});
  CHECK_EQ(Num(r.fields, "CRED"), i64{1250});  // our price, not the request's
  CHECK_EQ(Num(r.fields, "CID"), cid);
  CHECK(!f.Player().FindCard(cid));
  CHECK_EQ(f.Player().FindSquad(squad)->players[0], i64{0});
  for (const i64 slot : f.Player().FindSquad(squad)->lines) CHECK(slot != 0);
  CHECK_EQ(f.Send(0x193, {tdf::I("CID", cid)}).error, 0x00040000u);
  CHECK_EQ(f.Player().credits, i64{1250});
  f.Player().cards[0].free = true;
  f.Player().cards[0].price = 80;
  CHECK_EQ(Num(f.Send(0x193, {tdf::I("CID", f.Player().cards[0].cid)}).fields, "CRED"), i64{1250});
}

TEST(replies_sticker_book_card) {
  Replies f;
  auto& cards = f.Player().cards;
  cards[0].deck = kDeckUnassigned;
  const Reply& r = f.Send(0x197, {tdf::I("CID", cards[0].cid), tdf::I("SWAP", cards[1].cid)});
  CHECK_EQ(r.error, 0u);
  CHECK_EQ(Num(r.fields, "CRED"), i64{1000});  // the balance: the game keeps it
  CHECK_EQ(cards[0].deck, int{kDeckStickerBook});
  CHECK_EQ(cards[1].deck, int{kDeckUnassigned});
  CHECK_EQ(f.Send(0x197, {tdf::I("CID", 0)}).error, 0x00040000u);
}

TEST(replies_apply_card) {
  Replies f;
  i64 s = 0, g = 0;
  for (const Card& c : f.Player().cards) {
    if (!s && c.position == kRightWing) s = c.cid;
    if (!g && c.position == kGoalie) g = c.cid;
  }
  const auto card = [&](i64 cid) -> Card& { return *f.Player().FindCard(cid); };
  const int contract = card(s).contract;
  const auto apply = [&](int sub, std::vector<int> stats, i64 target) {
    const i64 cid = f.AddItem(sub, stats).cid;
    const Reply& r = f.Send(0x195, {tdf::I("CID", cid), tdf::Ints("CIDT", {target})});
    // Used up when it worked, kept when it didn't.
    CHECK_EQ(f.Player().FindCard(cid) == nullptr, r.error == 0);
    if (!r.error) CHECK_EQ(Cids(r.fields, "CDAT").size(), std::size_t{1});
    return r.error >> 16;
  };

  CHECK_EQ(CardLevel(card(s).rating), 3);
  CHECK_EQ(apply(201, {0, 3, 5, 8}, s), 0u);
  CHECK_EQ(card(s).contract, contract + 8);
  CHECK_EQ(apply(58, {0, 0, 0, 7}, s), 0u);
  CHECK_EQ(card(s).training_used, 1);
  CHECK_EQ(*std::max_element(card(s).training.begin(), card(s).training.end()), 7);
  CHECK_EQ(apply(58, {0, 0, 0, 7}, g), 14u);  // a skater's training
  CHECK_EQ(apply(51, {0, 0, 0, 7}, g), 0u);
  CHECK_EQ(apply(79, {0, 0, 0, 3}, s), 0u);
  CHECK_EQ(card(s).captaincy, 1);
  CHECK_EQ(apply(83, {0, 0, 0, 98}, s), 0u);
  CHECK_EQ(card(s).jersey, 98);
  CHECK_EQ(apply(214, {0, 0, 0, 2}, s), 14u);  // not hurt
  card(s).injury_type = 2;
  card(s).injury_games = 3;
  CHECK_EQ(apply(211, {0, 0, 0, 2}, s), 14u);  // his arm, not his chest
  CHECK_EQ(apply(212, {0, 0, 0, 2}, s), 0u);
  CHECK_EQ(card(s).injury_games, 1);
  CHECK_EQ(apply(214, {0, 0, 0, 2}, s), 0u);
  CHECK_EQ(card(s).injury_type, 0);
  CHECK_EQ(apply(219, {0, 0, 0, 2}, s), 10u);
  CHECK_EQ(apply(201, {0, 3, 5, 8}, 98765), 11u);
  CHECK_EQ(f.Send(0x195, {tdf::I("CID", 98765), tdf::Ints("CIDT", {s})}).error >> 16, 10u);
  // Coins need no target.
  const i64 coins = f.AddItem(241, {0, 0, 0, 500}).cid;
  CHECK_EQ(f.Send(0x195, {tdf::I("CID", coins)}).error, 0u);
  CHECK_EQ(f.Player().credits, i64{1500});
  // Two targets, one of them wrong: neither.
  const i64 both = f.AddItem(201, {0, 3, 5, 8}).cid;
  CHECK_EQ(f.Send(0x195, {tdf::I("CID", both), tdf::Ints("CIDT", {s, 98765})}).error >> 16, 11u);
  CHECK_EQ(card(s).contract, contract + 8);

  // The letter comes off, the card stays.
  const Reply& off = f.Send(0x19B, {tdf::I("CID", s), tdf::I("RCT", 1)});
  CHECK_EQ(card(s).captaincy, 0);
  CHECK_EQ(Cids(off.fields, "CDAT").size(), std::size_t{1});
}

TEST(replies_consume_card) {
  Replies f;
  const i64 cid = f.AddItem(222).cid;
  CHECK_EQ(f.Send(0x194, {tdf::I("CID", cid)}).error, 0u);
  CHECK(!f.Player().FindCard(cid));
  const i64 player = f.Player().cards.front().cid;
  CHECK_EQ(f.Send(0x194, {tdf::I("CID", player)}).error, 0x000E0000u);
  CHECK(f.Player().FindCard(player));
}

TEST(replies_salary) {
  Replies f;
  const i64 cid = f.Player().cards.front().cid;
  CHECK_EQ(Num(f.Send(0x199, {tdf::I("PID", cid), tdf::I("SAL", 1200)}).fields, "SAL"), i64{1200});
  CHECK_EQ(f.Player().FindCard(cid)->salary, 1200);
  CHECK_EQ(f.Send(0x199, {tdf::I("PID", cid), tdf::I("SAL", -4)}).error, 0x005A0000u);
  CHECK_EQ(f.Send(0x199, {tdf::I("PID", 9999), tdf::I("SAL", 4)}).error, 0x00040000u);
}

TEST(replies_change_players_keeps_the_card) {
  // The request is a whole card of zeros but for these members, and FTNS a constant 50 (run b4).
  Replies f;
  Card& c = f.Player().cards.front();
  const i64 cid = c.cid;
  c.training_slots = 3;
  c.training_duration = 1;
  c.training = {5, 0, 0, 0, 0};
  const Card before = c;
  Card zeros;
  zeros.cid = cid;
  zeros.strings = {"", ""};
  Fields sent = CardFields(zeros, 0);
  SetField(sent, tdf::I("FTNS", 50));
  SetField(sent, tdf::I("INJG", 1));
  SetField(sent, tdf::I("INJT", 5));
  SetField(sent, tdf::I("MORL", 1));
  SetField(sent, tdf::Ints("STAT", {1, 2, 3, -4, 6}));
  const Reply& r = f.Send(0x196, {tdf::Structs("CARD", {sent, {tdf::I("CID", 9999)}})});
  CHECK_EQ(Num(r.fields, "VAL"), i64{0});
  CHECK_EQ(Cids(r.fields, "PLRS").size(), std::size_t{1});
  Card after = *f.Player().FindCard(cid);
  CHECK(after.stats == (std::array<int, 5>{1, 2, 3, -4, 6}));
  CHECK_EQ(after.training_slots, 3);                                    // MORL here only says he played
  CHECK_EQ(after.career - after.stats[0], before.career);               // no shorter, with career off
  CHECK_EQ(after.injury_games, 0);                                      // injuries and tired goalies off
  CHECK_EQ(after.training[0], 0);                                       // the training ran out
  // And nothing else moved.
  after.stats = before.stats;
  after.career = before.career;
  after.training = before.training;
  after.training_duration = before.training_duration;
  CHECK_EQ(tdf::Dump(CardFields(after, 0)), tdf::Dump(CardFields(before, 0)));
  // Someone who didn't play comes with zeros: his totals stay.
  f.Send(0x196, {tdf::Structs("CARD", {CardFields(zeros, 0)})});
  CHECK_EQ(f.Player().FindCard(cid)->stats[1], 2);
}

TEST(replies_change_players_with_upkeep) {
  Replies f;
  f.ctx.recipe.Set("rewards.upkeep.injuries", "true");
  f.ctx.recipe.Set("rewards.upkeep.career", "true");
  const Card before = f.Player().cards.front();
  const auto hurt = [&](i64 type, i64 games, i64 played) {
    f.Send(0x196, {tdf::Structs("CARD", {{tdf::I("CID", before.cid), tdf::I("INJG", games), tdf::I("INJT", type),
                                          tdf::Ints("STAT", {played, 0, 0, 0, 0})}})});
    return *f.Player().FindCard(before.cid);
  };
  const Card c = hurt(2, 4, 1);
  CHECK_EQ(c.injury_type, 2);
  CHECK_EQ(c.injury_games, 4);
  CHECK_EQ(c.career - c.stats[0], before.career - 1);
  CHECK_EQ(hurt(5, 1, 2).injury_type, 0);  // a tired goalie: its own switch
  f.ctx.recipe.Set("rewards.upkeep.goalie_fatigue", "true");
  CHECK_EQ(hurt(5, 1, 3).injury_type, 5);
}

TEST(replies_search_filters) {
  Replies f;
  auto& cards = f.Player().cards;
  cards[0].available = false;
  cards[1].deck = kDeckUnassigned;
  cards[2].deck = kDeckEscrow;
  const auto count = [&](std::vector<Field> set) { return Cids(f.Send(0x322, Search(std::move(set))).fields, "SRES").size(); };
  CHECK_EQ(count({}), std::size_t{57});
  int goalies = 0, second = 0;
  for (std::size_t k = 3; k < cards.size(); ++k) goalies += cards[k].position == kGoalie, second += cards[k].team == 1;
  CHECK_EQ(count({tdf::I("POS", kGoalie)}), static_cast<std::size_t>(goalies));
  CHECK_EQ(count({tdf::I("CTYP", 135)}), static_cast<std::size_t>(goalies));
  CHECK_EQ(count({tdf::I("TEAM", 1)}), static_cast<std::size_t>(second));
  CHECK_EQ(count({tdf::I("TEAM", 0)}), static_cast<std::size_t>(57 - second));
  CHECK_EQ(count({tdf::I("LEAG", 0)}), std::size_t{57});
  CHECK_EQ(count({tdf::I("LEAG", 3)}), std::size_t{0});
  CHECK_EQ(count({tdf::I("LEV", 1)}) + count({tdf::I("LEV", 2)}) + count({tdf::I("LEV", 3)}), std::size_t{57});
  CHECK_EQ(count({tdf::I("CTYP", 101)}), std::size_t{0});
  CHECK_EQ(count({tdf::I("NAT", 5)}), std::size_t{0});  // the roster has no nationalities
  f.AddItem(13);
  CHECK_EQ(count({tdf::I("CTYP", 101)}), std::size_t{1});
  CHECK_EQ(count({tdf::I("CTYP", 0)}), std::size_t{58});
}

TEST(replies_search_pages_never_overlap) {
  Replies f;
  f.GiveEveryCard();
  f.GiveEveryCard();  // 180 cards
  std::set<i64> seen;
  i64 last = 1000;
  for (int start = 0; start < 200; start += 50) {
    const Reply& r = f.Send(0x322, Search({tdf::I("NUMR", 50), tdf::I("STRT", start)}));
    for (const Fields* c : StructsOf(r.fields, "SRES")) {
      CHECK(seen.insert(Num(*c, "CID")).second);
      CHECK(Num(*c, "RTNG") <= last);
      last = Num(*c, "RTNG");
    }
  }
  CHECK_EQ(seen.size(), std::size_t{180});
  CHECK_EQ(Cids(f.Send(0x322, Search({tdf::I("NUMR", 5000)})).fields, "SRES").size(), std::size_t{100});
  CHECK(Cids(f.Send(0x322, Search({tdf::I("STRT", 5000)})).fields, "SRES").empty());
}

TEST(replies_collection_counts) {
  Replies f;
  f.AddItem(11);
  const Fields& stat = Sub(f.Send(0x321).fields, "STAT");
  CHECK_EQ(stat.size(), std::size_t{19});
  CHECK_EQ(Num(stat, "TPLY"), i64{60});
  CHECK_EQ(Num(stat, "BPLY") + Num(stat, "SPLY") + Num(stat, "GPLY"), i64{60});
  CHECK_EQ(Num(stat, "KITC"), i64{1});

  const auto rows = [&](int page, i64 value = 0) -> const Fields& { return f.Send(0x320, {tdf::I("CONT", page), tdf::I("VALU", value)}).fields; };
  const Fields &front = rows(1), &teams = rows(4);
  CHECK(!StructsOf(front, "STAT").empty());
  CHECK_EQ(Num(*StructsOf(front, "STAT")[0], "VALU"), i64{60});
  for (const int page : {2, 3, 5}) CHECK(!StructsOf(rows(page), "STAT").empty());
  const auto totals = StructsOf(teams, "TTLS");
  CHECK_EQ(totals.size(), std::size_t{2});
  if (totals.size() == 2) CHECK_EQ(Num(*totals[0], "TCTP") + Num(*totals[1], "TCTP"), i64{60});
  CHECK(StructsOf(rows(4, 77), "TTLS").empty());
  f.ctx.recipe.Set("rewards.collection.counts", "false");
  CHECK(StructsOf(rows(1), "STAT").empty());
}
