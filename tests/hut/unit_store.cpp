// The store, a new player, starting over and the daily reward, through the dispatcher.

#include <set>

#include "check.h"
#include "fixtures.h"
#include "store_packs.h"

using namespace nhllegacy::hut;
using hut_test::Fixture;

namespace {

constexpr u16 kHut = 0x864;
constexpr u32 kPackLimit = 0x00240000;  // PACK_LIMIT_REACHED; a header holds the upper half
constexpr i64 kDay = 86400;

const std::vector<tdf::Value>& Items(const Fields& fields, tdf::Tag tag) {
  static const std::vector<tdf::Value> none;
  const Field* f = tdf::Find(fields, tag);
  const auto* list = f ? f->value.Get<tdf::ListValue>() : nullptr;
  return list ? list->items : none;
}

struct Store : Fixture {
  Store() {
    RegisterHutPacks(d, ctx);
    RegisterHutNewPlayer(d, ctx);
    SignIn();
  }
  void Seed() { SeedNewPlayer(ctx, session); }  // what login and deckInfo do
  Reply Buy(int id) { return Call(kHut, 0x191, {tdf::I("PTYP", id), tdf::I("FVTM", -1)}); }
  i64 State(tdf::Tag tag) { return tdf::Int(Player().sections["store"], tag, -1); }
  // A squad that can play: every line slot and both goalies, from cards the player has.
  void CheckFullSquad() {
    const Squad* squad = Player().FindSquad(Player().active_squad);
    CHECK(squad != nullptr);
    if (!squad) return;
    std::set<i64> dressed;
    for (int k = 0; k < kSquadDressed; ++k) {
      CHECK(Player().FindCard(squad->players[k]) != nullptr);
      dressed.insert(squad->players[k]);
    }
    CHECK_EQ(dressed.size(), std::size_t{kSquadDressed});
    for (i64 slot : squad->lines) CHECK(slot >= 0 && slot < kSquadDressed);
  }
};

}  // namespace

TEST(store_every_command_is_served) {
  Store f;
  for (u16 command : {0x6C, 0x191, 0x327, 0x328, 0x32A, 0x32B, 0x32D, 0x331}) {
    CHECK(f.d.Has(kHut, command));
    CHECK_EQ(f.Call(kHut, command).error, u32{0});
  }
}

TEST(store_pack_types) {
  Store f;
  const Reply r = f.Call(kHut, 0x328, {tdf::I("GPID", -1), tdf::I("ST", 0)});
  CHECK_EQ(tdf::Int(r.fields, "SVTM"), hut_test::kNow);
  CHECK_EQ(Items(r.fields, "FLDS").size(), std::size_t{1});
  const i64 folder = tdf::Int(*Items(r.fields, "FLDS")[0].Get<Fields>(), "ID");
  CHECK_EQ(Items(r.fields, "PTPS").size(), std::size_t{4});
  for (const tdf::Value& v : Items(r.fields, "PTPS")) {
    const Fields& p = *v.Get<Fields>();
    CHECK_EQ(p.size(), std::size_t{28});  // every member
    CHECK_EQ(tdf::Int(p, "ID"), tdf::Int(p, "PID"));
    CHECK(tdf::Int(p, "CCST") > 0);
    CHECK_EQ(tdf::Int(p, "FOLD"), folder);
    CHECK_EQ(tdf::Int(p, "AVL"), i64{1});
    CHECK_EQ(tdf::Int(p, "JPID"), i64{-1});
    CHECK(!tdf::Str(p, "NAME").empty());
  }
  // The first pack is one a new player can buy.
  CHECK(tdf::Int(*Items(r.fields, "PTPS")[0].Get<Fields>(), "CCST") <= 2000);
}

TEST(store_quantities_answer_by_place) {
  Store f;
  const Reply r = f.Call(kHut, 0x32A, {tdf::Ints("PTIL", {103, 101, 5})});
  CHECK_EQ(Items(r.fields, "PQTL").size(), std::size_t{3});
  CHECK_EQ(tdf::Int(f.Call(kHut, 0x32D).fields, "HAS", 9), i64{0});
}

TEST(store_buying_twice_pays_twice) {
  Store f;
  f.Seed();
  const std::size_t owned = f.Player().cards.size();
  const i64 version = f.Player().version_unassigned;
  std::set<i64> ids;
  for (int n = 1; n <= 2; ++n) {
    const int commits = f.save.commits;
    const Reply r = f.Buy(101);
    CHECK_EQ(r.error, u32{0});
    CHECK_EQ(f.save.commits, commits + 1);
    CHECK_EQ(tdf::Int(r.fields, "NUM"), i64{6});
    CHECK_EQ(f.Player().credits, i64{2000 - 500 * n});
    CHECK_EQ(f.Player().cards.size(), owned + 6 * n);
    CHECK_EQ(f.Player().version_unassigned, version + n);
    CHECK_EQ(tdf::Int(*tdf::Find(r.fields, "VER")->value.Get<Fields>(), "VUNA"), version + n);
    for (const tdf::Value& v : Items(r.fields, "CDAT")) {
      const Fields& card = *v.Get<Fields>();
      ids.insert(tdf::Int(card, "CID"));
      CHECK_EQ(tdf::Int(card, "CDTP"), i64{kDeckUnassigned});
      CHECK_EQ(tdf::Int(card, "FREE"), i64{0});
      CHECK(tdf::Int(card, "GRAD") >= 1);
    }
  }
  CHECK_EQ(ids.size(), std::size_t{12});
}

TEST(store_duplicates_name_the_owned_copy) {
  Store f;
  f.Seed();
  f.GiveEveryCard();
  const Reply r = f.Buy(101);
  CHECK_EQ(Items(r.fields, "DUPL").size(), std::size_t{6});
  for (const tdf::Value& v : Items(r.fields, "DUPL")) {
    const Fields& pair = *v.Get<Fields>();
    const Card* made = f.Player().FindCard(tdf::Int(pair, "CID"));
    const Card* owned = f.Player().FindCard(tdf::Int(pair, "DCID"));
    CHECK(made && owned && made != owned);
    if (!made || !owned) continue;
    CHECK_EQ(made->dbid, owned->dbid);
    CHECK_EQ(owned->deck, int{kDeckStickerBook});
  }
  // A copy at the auction house or still in the pile isn't owned yet.
  Store g;
  g.Seed();
  g.Player().cards.erase(g.Player().cards.begin(), g.Player().cards.end());
  g.GiveEveryCard();
  for (Card& c : g.Player().cards) c.deck = kDeckEscrow;
  CHECK_EQ(Items(g.Buy(101).fields, "DUPL").size(), std::size_t{0});
}

TEST(store_refusals_change_nothing) {
  const auto refused = [](Store& f, int id) {
    const i64 credits = f.Player().credits;
    const std::size_t cards = f.Player().cards.size();
    CHECK_EQ(f.Buy(id).error, kPackLimit);
    CHECK_EQ(f.Player().credits, credits);
    CHECK_EQ(f.Player().cards.size(), cards);
  };
  {
    Store f;  // not enough coins
    f.Seed();
    f.Player().credits = 499;
    refused(f, 101);
    f.Player().credits = 500;
    CHECK_EQ(f.Buy(101).error, u32{0});
    CHECK_EQ(f.Player().credits, i64{0});
  }
  {
    Store f;  // a full pile: 40 cards at most
    f.Seed();
    f.Player().credits = 100000;
    for (int n = 0; n < 34; ++n) f.Player().AddCard(MakeCard(f.ctx.catalog->cards[n], {}, 0));
    CHECK_EQ(f.Buy(101).error, u32{0});  // 40
    refused(f, 101);
    f.Player().cards.back().deck = kDeckStickerBook;
    refused(f, 101);  // 39 and 6
  }
  {
    Store f;  // no catalog
    f.Seed();
    f.ctx.catalog = nullptr;
    refused(f, 101);
  }
  {
    Store f;  // too small a catalog
    f.Seed();
    f.Player().credits = 100000;
    auto small = std::make_shared<Catalog>(*f.ctx.catalog);
    small->cards.resize(5);
    f.ctx.catalog = small;
    refused(f, 101);
  }
  {
    Store f;  // no squad: the client would build one and could crash
    f.Seed();
    f.Player().active_squad = 0;
    refused(f, 101);
  }
}

TEST(store_starter_pack_is_empty_and_never_an_error) {
  Store f;
  for (int seeded = 0; seeded < 2; ++seeded) {
    const std::size_t cards = f.Player().cards.size();
    const Reply r = f.Call(kHut, 0x191, {tdf::I("PTYP", kStarterPack), tdf::I("FVTM", 15)});
    CHECK_EQ(r.error, u32{0});
    CHECK_EQ(tdf::Int(r.fields, "NUM", -1), i64{0});
    CHECK(tdf::Find(r.fields, "VER") != nullptr);
    CHECK_EQ(f.Player().cards.size(), cards);
    f.Seed();
  }
}

TEST(store_new_player_waits_for_a_catalog) {
  Store f;
  const auto catalog = f.ctx.catalog;
  f.ctx.catalog = nullptr;
  f.Seed();
  f.ctx.catalog = std::make_shared<Catalog>();  // a catalog with nobody in it is no better
  f.Seed();
  CHECK_EQ(f.Player().created, i64{0});
  CHECK(f.Player().cards.empty());
  f.Player().squads.push_back({.id = f.Player().next_squad_id++, .name = "made by the game"});
  f.Player().gamer_info = {tdf::S("NAME", ""), tdf::S("LOGU", ""), tdf::I("STKT", 3)};
  f.ctx.catalog = catalog;
  f.Seed();
  CHECK_EQ(f.Player().created, hut_test::kNow);
  CHECK_EQ(f.Player().squads.size(), std::size_t{1});
  CHECK_EQ(tdf::Str(f.Player().gamer_info, "NAME"), std::string("TestPlayer"));
  CHECK_EQ(tdf::Int(f.Player().gamer_info, "STKT"), i64{3});
  f.CheckFullSquad();
}

TEST(store_new_player_starts_with) {
  Store f;
  f.Seed();
  const PlayerSave& p = f.Player();
  CHECK_EQ(p.credits, i64{2000});
  CHECK_EQ(p.roster, std::string("test"));
  CHECK_EQ(p.cards.size(), std::size_t{26});
  for (const Card& c : p.cards) {
    CHECK(c.free);
    CHECK_EQ(c.deck, int{kDeckStickerBook});  // none in the pile: straight to the hub
  }
  f.CheckFullSquad();
  const std::string flags = tdf::Str(p.gamer_info, "LOGU");
  CHECK_EQ(flags.size(), std::size_t{99});
  CHECK_EQ(flags[98], '1');
  CHECK_EQ(tdf::Str(p.gamer_info, "TMAB"), std::string("HUT"));
  const int commits = f.save.commits;
  f.Seed();  // once only
  CHECK_EQ(f.Player().cards.size(), std::size_t{26});
  CHECK_EQ(f.save.commits, commits);
}

TEST(store_new_player_can_be_asked_for_a_name) {
  Store f;
  f.ctx.recipe.Set("store.new_player.ask_name", "true");
  f.Seed();
  CHECK(f.Player().created != 0);
  CHECK(tdf::Str(f.Player().gamer_info, "NAME").empty());
  f.CheckFullSquad();
}

// The first visit in the game's order. login and deckInfo are the replies lane's; here they only do
// what register.h says they do for a new player.
TEST(store_first_session) {
  Store f;
  for (u16 command : {0x65, 0x12D})
    f.d.Add(kHut, command, "stand-in", [&](Session& s, const Fields&) {
      SeedNewPlayer(f.ctx, s);
      return Reply();
    });
  CHECK_EQ(f.Call(kHut, 0x65).error, u32{0});
  CHECK_EQ(f.Call(kHut, 0x12D).error, u32{0});
  CHECK_EQ(f.Call(kHut, 0x191, {tdf::I("PTYP", 1), tdf::I("FVTM", 15)}).error, u32{0});
  f.CheckFullSquad();
  CHECK_EQ(Items(f.Call(kHut, 0x328).fields, "PTPS").size(), std::size_t{4});
  CHECK_EQ(Items(f.Buy(101).fields, "CDAT").size(), std::size_t{6});
  CHECK_EQ(f.Player().credits, i64{1500});
  CHECK_EQ(f.Player().cards.size(), std::size_t{32});
  f.CheckFullSquad();
}

TEST(store_reset_starts_over) {
  Store f;
  f.Seed();
  f.Buy(101);
  f.Player().settings["FirstTimeFlag"] = "0";
  f.Player().sections["matches"] = {tdf::I("WON", 4)};
  f.Player().created = 1;
  const i64 next = f.Player().next_card_id, version = f.Player().version_general;
  const Reply r = f.Call(kHut, 0x6C, {tdf::I("UID", kUserId)});
  CHECK_EQ(r.error, u32{0});
  CHECK_EQ(f.Player().created, hut_test::kNow);
  CHECK_EQ(f.Player().credits, i64{2000});
  CHECK_EQ(f.Player().cards.size(), std::size_t{26});
  CHECK_EQ(f.Player().cards.front().cid, next);
  CHECK(f.Player().version_general > version);
  CHECK(!f.Player().sections.contains("matches"));
  CHECK_EQ(f.Player().settings.size(), std::size_t{1});
  f.CheckFullSquad();

  f.ctx.catalog = nullptr;  // nothing to deal from: empty, saved, and dealt at the next login
  const int commits = f.save.commits;
  CHECK_EQ(f.Call(kHut, 0x6C).error, u32{0});
  CHECK_EQ(f.Player().created, i64{0});
  CHECK(f.save.commits > commits);
}

TEST(store_daily_reward) {
  Store f;
  f.Seed();
  CHECK_EQ(f.State("COND"), i64{1});
  CHECK_EQ(f.State("DLRW"), i64{0});  // the first day is in the starting coins
  f.now += kDay;
  f.Seed();
  f.Seed();  // once a day
  CHECK_EQ(f.Player().credits, i64{2100});
  CHECK_EQ(f.State("COND"), i64{2});
  CHECK_EQ(f.State("DLRW"), i64{1});
  const Reply r = f.Call(kHut, 0x331);
  CHECK_EQ(Items(r.fields, "RWDS").size(), std::size_t{7});
  CHECK_EQ(f.State("DLRW"), i64{0});  // shown

  for (int day = 3; day <= 8; ++day) {
    f.now += kDay;
    f.Seed();
  }
  CHECK_EQ(f.State("COND"), i64{1});  // a new week
  CHECK_EQ(f.Player().credits, i64{2000 + 100 + 150 + 150 + 200 + 200 + 400 + 100});
  f.now += 3 * kDay;  // days missed
  f.Seed();
  CHECK_EQ(f.State("COND"), i64{1});
}

TEST(store_daily_reward_when_the_clock_goes_back) {
  Store f;
  f.Seed();
  f.now += kDay;
  f.Seed();
  const i64 paid = f.Player().credits;
  f.now -= kDay;  // put right by a day, and back again: the day isn't paid twice
  f.Seed();
  f.now += kDay;
  f.Seed();
  CHECK_EQ(f.Player().credits, paid);

  f.now += 3650 * kDay;  // ten years wrong
  f.Seed();
  const i64 wrong = f.Player().credits;
  f.now -= 3650 * kDay;
  f.Seed();
  CHECK_EQ(f.Player().credits, wrong);
  f.now += kDay;  // and paid again from the next day on
  f.Seed();
  CHECK(f.Player().credits > wrong);
  f.now = 0;  // no clock at all
  f.Seed();
  CHECK(f.Player().credits > wrong);
}

TEST(store_daily_reward_can_be_off) {
  Store f;
  f.ctx.recipe.SetList("store.daily.coins", {"0"});
  f.Seed();
  f.now += kDay;
  f.Seed();
  CHECK_EQ(f.Player().credits, i64{2000});
  CHECK_EQ(f.State("DLRW"), i64{0});  // no popup either
}
