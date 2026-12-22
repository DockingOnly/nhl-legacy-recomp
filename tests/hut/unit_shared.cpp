// The code every part of the server shares: cards, squads, the recipe, the dispatcher.

#include <stdexcept>

#include "check.h"
#include "fixtures.h"

using namespace nhllegacy::hut;
using hut_test::Fixture;

TEST(card_fields_round_trip) {
  Card a;
  a.cid = 12;
  a.dbid = 9968;
  a.deck = kDeckStickerBook;
  a.sub = a.position = kGoalie;
  a.rating = 70;
  a.rare = a.free = true;
  a.team = 7;
  a.contract = 20;
  a.attributes = {1, 2, 3, 4, 5};
  a.boosts = {{3, -2}, {35, 4}};
  a.strings = {"First", "Last"};
  auto wire = tdf::Decode(tdf::Encode(CardFields(a, 5)));
  CHECK(wire.ok());
  CHECK_EQ(tdf::Int(*wire, "UID"), i64{5});
  CHECK_EQ(tdf::Int(*wire, "GRAD"), i64{2});  // from the rating
  Card b;
  UpdateCard(b, *wire);
  CHECK_EQ(b.cid, i64{0});  // never taken from a request
  b.cid = 12;
  CHECK(CardFields(b, 5).size() == CardFields(a, 5).size());
  CHECK_EQ(tdf::Dump(CardFields(b, 5)), tdf::Dump(CardFields(a, 5)));
}

TEST(card_update_keeps_what_is_not_sent) {
  Card c;
  c.rating = 80;
  c.contract = 9;
  UpdateCard(c, {tdf::I("USRE", 8)});
  CHECK_EQ(c.contract, 8);
  CHECK_EQ(c.rating, 80);
}

TEST(squad_slots_are_the_games) {
  CHECK_EQ(LineSlot("l1lw"), 0);
  CHECK_EQ(LineSlot("l1ld"), 12);
  CHECK_EQ(LineSlot("pp1lw"), 18);
  CHECK_EQ(LineSlot("g1"), 50);
  CHECK_EQ(LineSlot("s5"), kSquadLines - 1);
  CHECK_EQ(LineSlot("nope"), -1);
}

TEST(squad_from_a_full_collection) {
  Fixture f;
  f.SignIn();
  f.GiveEveryCard();
  const Squad s = BuildSquad(f.Player().cards);
  CHECK_EQ(s.players.size(), std::size_t{31});
  for (int k = 0; k < kSquadDressed + 7; ++k) CHECK(s.players[k] > 0);
  CHECK_EQ(s.players[kSquadDressed + 7], i64{0});
  for (i64 slot : s.lines) CHECK(slot >= 0 && slot < kSquadDressed);
  CHECK_EQ(s.goalie, 89);  // 91 and 87
}

TEST(squad_from_nothing) {
  const Squad s = BuildSquad({});
  for (i64 slot : s.lines) CHECK_EQ(slot, kNoCard);
  CHECK_EQ(s.rating, 0);
}

TEST(recipe_values) {
  Recipe r;
  CHECK_EQ(r.Int("store.price", 4), i64{4});
  r.Set("store.packs.gold.price", "7500");
  r.Set("store.packs.bronze.price", "400");
  r.SetList("store.odds", {"0.5", "2"});
  CHECK_EQ(r.Int("store.packs.gold.price", 0), i64{7500});
  const auto packs = r.Children("store.packs");
  CHECK_EQ(packs.size(), std::size_t{2});
  CHECK_EQ(packs[0], std::string("gold"));
  CHECK(r.Nums("store.odds", {}) == (std::vector<double>{0.5, 2}));
}

TEST(dispatch_unknown_is_an_error_not_an_empty_reply) {
  Fixture f;
  const Reply r = f.Call(0x816, 5);
  CHECK_EQ(r.error, kErrComponentNotFound);
}

TEST(dispatch_reply_then_notifications) {
  Fixture f;
  f.d.Add(1, 2, "test", [](Session& s, const Fields& in) {
    s.Notify(3, 4, {tdf::I("A", 1)});
    return Reply({tdf::I("OUT", tdf::Int(in, "IN") + 1)});
  });
  const Reply r = f.Call(1, 2, {tdf::I("IN", 41)});
  CHECK_EQ(tdf::Int(r.fields, "OUT"), i64{42});
  CHECK_EQ(f.notifications.size(), std::size_t{1});
  CHECK_EQ(f.notifications[0].header.component, u16{3});
}

TEST(dispatch_survives_a_handler_that_throws) {
  Fixture f;
  f.d.Add(1, 2, "test", [](Session&, const Fields&) -> Reply { throw std::runtime_error("x"); });
  CHECK(f.Call(1, 2).error != 0);
  CHECK(!f.log.empty());
}
