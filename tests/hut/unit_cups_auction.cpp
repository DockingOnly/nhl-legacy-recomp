// The simulated auction house (hut_auction.cpp), through the dispatcher as the game asks.

#include <fstream>
#include <iterator>
#include <set>

#include "check.h"
#include "fixtures.h"
#include "hut_auction.h"

using namespace nhllegacy::hut;
using hut_test::Fixture;

namespace {

constexpr u16 kHut = 0x864;

std::vector<Fields> ListOf(const Fields& in, tdf::Tag tag) {
  std::vector<Fields> out;
  if (const Field* f = tdf::Find(in, tag))
    if (const auto* list = f->value.Get<tdf::ListValue>())
      for (const tdf::Value& v : list->items) out.push_back(*v.Get<Fields>());
  return out;
}

struct Auction : Fixture {
  Auction() {
    SignIn();
    RegisterHutAuction(d, ctx);
    Player().credits = 10000;
  }
  // As the search screen asks, with some of its filters set.
  Reply Search(Fields filters = {}, i64 first = 0) {
    Fields q = {tdf::I("CAT", -1), tdf::I("CTYP", 1), tdf::I("LEAG", -1), tdf::I("LEV", -1), tdf::I("MYTR", 0),
                tdf::I("NAT", -1), tdf::I("NUMR", 10), tdf::I("PLRT", -1), tdf::I("POS", -1), tdf::I("RTNG", 0),
                tdf::I("STRT", first), tdf::I("STYL", -1), tdf::I("TEAM", -1)};
    for (Field& f : filters) {
      std::erase_if(q, [&](const Field& old) { return old.tag == f.tag; });
      q.push_back(std::move(f));
    }
    return Call(kHut, 0x2BE, std::move(q));
  }
  // Exactly what HUT's menu and the trade pile send, the garbage in STYL too.
  Reply Mine() {
    return Call(kHut, 0x2BE,
                {tdf::I("CAT", -1), tdf::I("CTYP", -1), tdf::I("FORM", -1), tdf::I("IRET", 1), tdf::I("LEAG", -1),
                 tdf::I("LEV", 0), tdf::I("MACR", -1), tdf::I("MAXB", -1), tdf::I("MICR", -1), tdf::I("MINB", -1),
                 tdf::I("MYTR", 2), tdf::I("NAT", -1), tdf::I("NOAC", 1), tdf::I("NUMR", 50), tdf::I("PLRT", -1),
                 tdf::I("POS", -1), tdf::I("RTNG", 0), tdf::I("STRT", 0), tdf::I("STYL", 73), tdf::I("TEAM", -1),
                 tdf::I("UID", kUserId), tdf::I("ZONE", -1)});
  }
  std::vector<Fields> Watched() {
    return ListOf(Call(kHut, 0x324, {tdf::I("NUM", 50), tdf::I("SRT", 0), tdf::I("ST", 0)}).fields, "SRES");
  }
  Fields View(i64 trade, bool remove = false) {
    const Reply r = Call(kHut, 0x2BF, {tdf::I("REM", remove), tdf::I("TID", trade)});
    CHECK_EQ(r.error, 0u);
    CHECK_EQ(tdf::Int(r.fields, "CRED", -1), Player().credits);
    const Field* info = tdf::Find(r.fields, "INFO");
    return info ? *info->value.Get<Fields>() : Fields{};
  }
  Reply Offer(i64 trade, i64 coins) { return Call(kHut, 0x2C0, {tdf::I("CRED", coins), tdf::I("TID", trade)}); }
  Reply Start(i64 cid, i64 start, i64 ask, i64 seconds = 3600) {
    return Call(kHut, 0x2BD, {tdf::I("CID", cid), tdf::I("CRED", ask), tdf::I("PRD", seconds), tdf::I("RESV", start)});
  }
  // A card in the trade pile, as moveCard leaves it.
  i64 Pile(int dbid = 130) {
    Card c = MakeCard(*ctx.catalog->Find(dbid), ctx.recipe, now);
    c.deck = kDeckEscrow;
    return Player().AddCard(std::move(c)).cid;
  }
  std::vector<Fields> All() {
    std::vector<Fields> out;
    for (i64 first = 0;; first += 10) {
      const auto page = ListOf(Search({}, first).fields, "SRES");
      if (page.empty()) return out;
      out.insert(out.end(), page.begin(), page.end());
    }
  }
  i64 CountCards(i64 cid) {
    return std::count_if(Player().cards.begin(), Player().cards.end(), [&](const Card& c) { return c.cid == cid; });
  }
  void Restart() {  // the save, written and read again
    auto& section = Player().sections["auction"];
    auto read = tdf::Decode(tdf::Encode(section));
    CHECK_MSG(read.ok(), read.error());
    section = *read;
  }
};

i64 Get(const Fields& f, tdf::Tag tag) { return tdf::Int(f, tag, -99); }

}  // namespace

TEST(auction_menu_visit_is_empty_and_free) {
  Auction f;
  const std::string before = tdf::Dump(f.Player().sections["auction"]);
  const int commits = f.save.commits;
  CHECK(f.Mine().fields.empty());
  CHECK(f.Call(kHut, 0x324, {tdf::I("NUM", 50), tdf::I("SRT", 0), tdf::I("ST", 0)}).fields.empty());
  CHECK_EQ(f.save.commits, commits);
  CHECK_EQ(tdf::Dump(f.Player().sections["auction"]), before);
}

TEST(auction_search_pages) {
  Auction f;
  const Reply first = f.Search();
  const i64 total = tdf::Int(first.fields, "TOTC");
  CHECK(total > 100);
  CHECK_EQ(ListOf(first.fields, "SRES").size(), std::size_t{10});
  std::set<i64> ids;
  i64 last_end = 0;
  for (i64 at = 0; at < total; at += 10) {
    f.now += 1;  // turning pages takes time
    const Reply r = f.Search({}, at);
    CHECK_EQ(tdf::Int(r.fields, "TOTC"), total);
    for (const Fields& t : ListOf(r.fields, "SRES")) {
      CHECK(ids.insert(Get(t, "TID")).second);
      const i64 end = f.now + Get(t, "EXTM");
      if (Get(t, "STAT") == 1) {
        CHECK(end >= last_end);
        last_end = end;
      }
      CHECK(tdf::Str(t, "SELN").size() < 64);
      CHECK(Get(t, "RESV") >= 50 && Get(t, "RESV") % 50 == 0);
      CHECK(Get(t, "CRED") == 0 || Get(t, "CRED") > Get(t, "RESV"));
      CHECK(Get(t, "CRED") == 0 || Get(t, "HBID") < Get(t, "CRED"));
      const Fields card = *tdf::Find(t, "CDAT")->value.Get<Fields>();
      CHECK_EQ(Get(card, "CID"), Get(t, "CID"));
      CHECK_EQ(Get(card, "DBID"), Get(t, "DBID"));
      const CatalogCard* from = f.ctx.catalog->Find(static_cast<i32>(Get(t, "DBID")));
      CHECK(from != nullptr);
      if (from && Get(t, "CRED")) CHECK(Get(t, "CRED") > from->quick_sell);
      if (from) CHECK(Get(t, "RESV") > from->quick_sell);
    }
  }
  CHECK_EQ(static_cast<i64>(ids.size()), total);
  // Past the end: no rows, and still the count.
  const Reply past = f.Search({}, total + 50);
  CHECK(ListOf(past.fields, "SRES").empty());
  CHECK_EQ(tdf::Int(past.fields, "TOTC"), total);
  CHECK(ListOf(f.Search({tdf::I("NUMR", 5000)}).fields, "SRES").size() <= 50);
  CHECK(ListOf(f.Search({}, -20).fields, "SRES").size() == 10);
}

TEST(auction_the_same_market_every_time) {
  Auction f, g;
  CHECK_EQ(tdf::Dump(f.Search().fields), tdf::Dump(g.Search().fields));
  // Another day has other cards; the same moment has the same.
  const std::string today = tdf::Dump(f.Search().fields);
  f.now += 3 * 86400;
  CHECK(tdf::Dump(f.Search().fields) != today);
  f.now -= 3 * 86400;
  CHECK_EQ(tdf::Dump(f.Search().fields), today);
}

TEST(auction_filters) {
  Auction f;
  const auto each = [&](Fields filters, auto good) {
    const auto rows = ListOf(f.Search(std::move(filters)).fields, "SRES");
    CHECK(!rows.empty());
    for (const Fields& t : rows) CHECK(good(t, *f.ctx.catalog->Find(static_cast<i32>(Get(t, "DBID")))));
  };
  for (int level : {1, 2, 3})
    each({tdf::I("LEV", level)}, [&](const Fields&, const CatalogCard& c) { return c.level == level; });
  for (int position = 0; position < 6; ++position)
    each({tdf::I("POS", position)}, [&](const Fields&, const CatalogCard& c) { return c.position == position; });
  each({tdf::I("TEAM", 1)}, [](const Fields&, const CatalogCard& c) { return c.team == 1; });
  each({tdf::I("LEAG", 0)}, [](const Fields&, const CatalogCard&) { return true; });
  each({tdf::I("RTNG", 6)}, [](const Fields&, const CatalogCard& c) { return c.rating >= 88; });
  each({tdf::I("MAXB", 700)}, [](const Fields& t, const CatalogCard&) { return Get(t, "CRED") > 0 && Get(t, "CRED") <= 700; });
  each({tdf::I("MINB", 800)}, [](const Fields& t, const CatalogCard&) { return Get(t, "CRED") >= 800; });
  each({tdf::I("MICR", 400), tdf::I("MACR", 500)}, [](const Fields& t, const CatalogCard&) {
    const i64 price = Get(t, "HBID") ? Get(t, "HBID") : Get(t, "RESV");
    return price >= 400 && price <= 500;
  });
  // What the market never has: an empty list, not the wrong cards.
  CHECK(f.Search({tdf::I("CTYP", 4)}).fields.empty());
  CHECK(f.Search({tdf::I("PLRT", 2)}).fields.empty());
  CHECK(f.Search({tdf::I("NAT", 14)}).fields.empty());
  CHECK(f.Search({tdf::I("LEAG", 77)}).fields.empty());
}

TEST(auction_buy_now) {
  Auction f;
  Fields t;
  for (const Fields& row : f.All())
    if (Get(row, "CRED") > 0 && Get(row, "EXTM") > 60) { t = row; break; }
  const i64 id = Get(t, "TID"), price = Get(t, "CRED"), cid = Get(t, "CID");
  const i64 general = f.Player().version_general, unassigned = f.Player().version_unassigned;
  f.Player().credits = price - 1;
  CHECK_EQ(f.Offer(id, price).error, 0x00050000u);
  CHECK_EQ(f.CountCards(cid), i64{0});
  f.Player().credits = price;
  CHECK_EQ(f.Offer(id, price).error, 0u);
  CHECK_EQ(f.Player().credits, i64{0});
  CHECK_EQ(f.CountCards(cid), i64{1});
  const Card* card = f.Player().FindCard(cid);
  CHECK_EQ(card->deck, int{kDeckUnassigned});
  CHECK_EQ(i64{card->dbid}, Get(t, "DBID"));
  CHECK_EQ(card->state, 1);
  CHECK(card->birth_day > 0);
  CHECK(f.Player().version_general > general && f.Player().version_unassigned > unassigned);
  // The screen asks for the trade again; it is sold, and can't be bought twice.
  const Fields after = f.View(id);
  CHECK_EQ(Get(after, "STAT"), i64{4});
  CHECK_EQ(Get(after, "EXTM"), i64{-1});
  CHECK_EQ(Get(after, "HBID"), price);
  CHECK_EQ(Get(after, "CID"), cid);
  f.Player().credits = 100000;
  CHECK_EQ(f.Offer(id, price).error, 0x00120000u);
  f.Restart();
  CHECK_EQ(f.Offer(id, price).error, 0x00120000u);
  CHECK_EQ(f.CountCards(cid), i64{1});
  for (const Fields& row : f.All()) CHECK(Get(row, "TID") != id);
}

TEST(auction_buying_stops_at_a_full_pile) {
  Auction f;
  f.Player().credits = 1000000;
  int bought = 0;
  u32 error = 0;
  for (const Fields& row : f.All()) {
    if (!Get(row, "CRED") || Get(row, "EXTM") < 60) continue;
    error = f.Offer(Get(row, "TID"), Get(row, "CRED")).error;
    if (error) break;
    ++bought;
  }
  CHECK_EQ(bought, 40);
  CHECK_EQ(error, 0x00020000u);
  std::set<i64> ids;
  for (const Card& c : f.Player().cards) ids.insert(c.cid);
  CHECK_EQ(ids.size(), f.Player().cards.size());
}

// Bids on many listings: some are outbid at once and cost nothing, some hold their coins to the
// end and win the card.
TEST(auction_bids) {
  Auction f;
  f.Player().credits = 100000;
  std::map<i64, i64> held;
  int outbid = 0;
  for (const Fields& row : f.All()) {
    const i64 id = Get(row, "TID"), current = Get(row, "HBID");
    if (Get(row, "EXTM") < 600 || held.size() >= 5) continue;
    const i64 coins = std::max(current + 50, Get(row, "RESV"));
    if (Get(row, "CRED") && coins >= Get(row, "CRED")) continue;
    const i64 before = f.Player().credits;
    CHECK_EQ(f.Offer(id, coins).error, 0u);
    const Fields t = f.View(id);
    CHECK_EQ(Get(t, "ISW"), i64{1});
    if (Get(t, "YBID") == 2) {
      CHECK_EQ(f.Player().credits, before - coins);
      CHECK_EQ(Get(t, "HBID"), coins);
      held[id] = coins;
      // The same bid again, or a hair more, changes nothing.
      CHECK_EQ(f.Offer(id, coins).error, 0u);
      CHECK_EQ(f.Offer(id, coins + 1).error, 0u);
      CHECK_EQ(f.Player().credits, before - coins);
      CHECK_EQ(Get(f.View(id), "YBID"), i64{2});
      // It can't be taken off the list while the coins are in it.
      f.Call(kHut, 0x326, {tdf::Ints("TIDL", {id})});
      CHECK_EQ(Get(f.View(id), "ISW"), i64{1});
    } else {
      CHECK_EQ(Get(t, "YBID"), i64{1});
      CHECK_EQ(f.Player().credits, before);
      CHECK(Get(t, "HBID") >= coins);
      ++outbid;
    }
  }
  CHECK_EQ(held.size(), std::size_t{5});
  CHECK(outbid > 0);
  f.Restart();
  f.now += 86400;
  const i64 credits = f.Player().credits;
  CHECK(AuctionTick(f.ctx, f.session));
  CHECK_EQ(f.Player().credits, credits);
  int won = 0;
  for (const Fields& t : f.Watched()) {
    CHECK_EQ(Get(t, "EXTM"), i64{-1});
    if (!Get(t, "INBX")) continue;
    ++won;
    CHECK_EQ(Get(t, "STAT"), i64{4});
    CHECK_EQ(Get(t, "HBID"), held.at(Get(t, "TID")));
    CHECK_EQ(f.CountCards(Get(t, "CID")), i64{1});
  }
  CHECK_EQ(won, 5);
  CHECK_EQ(f.Player().cards.size(), std::size_t{5});
  CHECK(!AuctionTick(f.ctx, f.session));
}

TEST(auction_raise_and_buy_after_a_bid) {
  Auction f;
  f.Player().credits = 100000;
  for (const Fields& row : f.All()) {
    const i64 ask = Get(row, "CRED"), id = Get(row, "TID");
    if (ask < 400 || Get(row, "EXTM") < 600) continue;
    f.Offer(id, ask - 50);
    if (Get(f.View(id), "YBID") != 2) continue;
    CHECK_EQ(f.Player().credits, 100000 - (ask - 50));
    CHECK_EQ(f.Offer(id, ask).error, 0u);
    CHECK_EQ(f.Player().credits, 100000 - ask);  // the bid counts towards it
    CHECK_EQ(f.CountCards(Get(row, "CID")), i64{1});
    return;
  }
  CHECK_MSG(false, "no listing to try it on");
}

TEST(auction_bad_offers) {
  Auction f;
  CHECK_EQ(f.Offer(12345, 100).error, 0x00120000u);
  CHECK_EQ(f.Offer(0x4FFFFFFF, 100).error, 0x00120000u);
  Fields row;
  for (const Fields& t : f.All())
    if (Get(t, "EXTM") > 600) { row = t; break; }
  CHECK_EQ(f.Offer(Get(row, "TID"), 0).error, 0x00070000u);
  CHECK_EQ(f.Offer(Get(row, "TID"), -500).error, 0x00070000u);
  const Reply swap = f.Call(kHut, 0x2C0, {tdf::Ints("CARD", {1}), tdf::I("TID", Get(row, "TID"))});
  CHECK_EQ(swap.error, 0x00120000u);
  CHECK_EQ(f.Player().credits, i64{10000});
  CHECK_EQ(Get(f.View(777), "STAT"), i64{3});
  CHECK_EQ(Get(f.View(Get(row, "TID")), "STAT"), i64{1});
}

// Listed cheaply: it sells. The coins come once, and the card goes once.
TEST(auction_list_and_sell) {
  Auction f;
  const i64 cid = f.Pile();  // worth rating * 10
  const i64 worth = f.ctx.catalog->Find(130)->market_price;
  f.Player().squads.emplace_back();  // a reserve in a squad that isn't the active one
  f.Player().squads.back().id = 7;
  f.Player().squads.back().players.assign(kSquadPlayers, 0);
  f.Player().squads.back().players[25] = cid;
  const i64 ask = worth * 6 / 10 / 50 * 50;
  CHECK_EQ(f.Start(cid, 100, ask).error, 0u);
  CHECK(AuctionHolds(f.ctx, f.session, cid));
  CHECK_EQ(f.Start(cid, 100, ask).error, 0x00080000u);
  auto mine = ListOf(f.Mine().fields, "SRES");
  CHECK_EQ(mine.size(), std::size_t{1});
  CHECK_EQ(Get(mine[0], "STAT"), i64{1});
  CHECK_EQ(Get(mine[0], "EXTM"), i64{3600});
  CHECK_EQ(Get(mine[0], "CID"), cid);
  CHECK_EQ(f.CountCards(cid), i64{1});
  CHECK_EQ(f.Offer(Get(mine[0], "TID"), ask).error, 0x00130000u);
  f.Restart();
  f.now += 3600;
  const i64 escrow = f.Player().version_escrow;
  CHECK(AuctionTick(f.ctx, f.session));
  CHECK(f.Player().version_escrow > escrow);
  CHECK_EQ(f.Player().credits, 10000 + ask);
  CHECK_EQ(f.CountCards(cid), i64{0});
  CHECK_EQ(f.Player().squads.back().players[25], i64{0});
  CHECK(!AuctionHolds(f.ctx, f.session, cid));
  f.Restart();
  CHECK(!AuctionTick(f.ctx, f.session));
  CHECK_EQ(f.Player().credits, 10000 + ask);
  mine = ListOf(f.Mine().fields, "SRES");
  CHECK_EQ(mine.size(), std::size_t{1});
  CHECK_EQ(Get(mine[0], "STAT"), i64{4});
  CHECK_EQ(Get(mine[0], "HBID"), ask);
  CHECK_EQ(Get(*tdf::Find(mine[0], "CDAT")->value.Get<Fields>(), "DBID"), i64{130});
  // Seen: gone from the pile, still answered for.
  const i64 id = Get(mine[0], "TID");
  CHECK_EQ(Get(f.View(id, true), "STAT"), i64{4});
  CHECK(f.Mine().fields.empty());
  CHECK_EQ(Get(f.View(id), "CID"), cid);
  CHECK_EQ(f.Player().credits, 10000 + ask);
}

TEST(auction_too_dear_comes_back_and_lists_again) {
  Auction f;
  const i64 cid = f.Pile();
  CHECK_EQ(f.Start(cid, 50000, 100000).error, 0u);
  f.now += 3601;
  CHECK(AuctionTick(f.ctx, f.session));
  CHECK_EQ(f.Player().credits, i64{10000});
  CHECK_EQ(f.CountCards(cid), i64{1});
  CHECK_EQ(f.Player().FindCard(cid)->deck, int{kDeckEscrow});
  CHECK(!AuctionHolds(f.ctx, f.session, cid));
  auto mine = ListOf(f.Mine().fields, "SRES");
  CHECK_EQ(mine.size(), std::size_t{1});
  CHECK_EQ(Get(mine[0], "STAT"), i64{3});
  CHECK_EQ(Get(mine[0], "EXTM"), i64{-1});
  CHECK_EQ(f.Start(cid, 50, 0, 259200).error, 0u);
  mine = ListOf(f.Mine().fields, "SRES");
  CHECK_EQ(mine.size(), std::size_t{1});
  CHECK_EQ(Get(mine[0], "STAT"), i64{1});
  f.now += 259200;
  AuctionTick(f.ctx, f.session);
  CHECK_EQ(f.CountCards(cid), i64{0});  // any bidder pays 50
  CHECK(f.Player().credits > 10000);
  // An expired card may be moved away; its row goes with it.
  const i64 other = f.Pile(131);
  f.Start(other, 50000, 0);
  f.now += 3601;
  f.Player().FindCard(other)->deck = kDeckStickerBook;
  for (const Fields& t : ListOf(f.Mine().fields, "SRES")) CHECK(Get(t, "CID") != other);
  CHECK_EQ(f.CountCards(other), i64{1});
}

// How often a price sells: the dearer, the less.
TEST(auction_price_decides_the_chance) {
  int sold[4] = {};
  for (int k = 0; k < 4; ++k) {
    Auction f;
    f.Player().credits = 0;
    const i64 worth = f.ctx.catalog->Find(101)->market_price;
    for (int n = 0; n < 200; ++n) {
      const i64 cid = f.Pile(101);
      const i64 price = worth * (6 + 2 * k) / 10;
      f.Start(cid, price, price, 21600);
      f.now += 21600;
      AuctionTick(f.ctx, f.session);
      if (!f.CountCards(cid)) ++sold[k];
      else std::erase_if(f.Player().cards, [&](const Card& c) { return c.cid == cid; });
    }
  }
  CHECK_EQ(sold[0], 200);  // 0.6
  CHECK(sold[1] > 120 && sold[1] < 200);
  CHECK(sold[2] > 5 && sold[2] < sold[1]);
  CHECK_EQ(sold[3], 0);  // 1.2
}

TEST(auction_refuses_to_list) {
  Auction f;
  CHECK_EQ(f.Start(999, 100, 200).error, 0x00040000u);
  const i64 cid = f.Pile();
  f.Player().FindCard(cid)->deck = kDeckStickerBook;
  CHECK_EQ(f.Start(cid, 100, 200).error, 0x00040000u);
  f.Player().FindCard(cid)->deck = kDeckEscrow;
  f.Player().FindCard(cid)->free = true;
  CHECK_EQ(f.Start(cid, 100, 200).error, 0x00030000u);
  f.Player().FindCard(cid)->free = false;
  CHECK_EQ(f.Start(cid, 300, 200).error, 0x00070000u);
  CHECK_EQ(f.Start(cid, 300, i64{1} << 40).error, 0x00070000u);
  f.Player().squads.emplace_back();
  f.Player().squads[0].id = f.Player().active_squad = 1;
  f.Player().squads[0].players.assign(kSquadPlayers, 0);
  f.Player().squads[0].players[3] = cid;
  CHECK_EQ(f.Start(cid, 100, 200).error, 0x00030000u);
  CHECK(f.Mine().fields.empty());
  CHECK_EQ(f.CountCards(cid), i64{1});
}

TEST(auction_clock_moved_back) {
  Auction f;
  const i64 cid = f.Pile();
  f.Start(cid, 50000, 0, 7200);
  f.now += 3600;
  f.Mine();
  f.now -= 400 * 86400;
  auto mine = ListOf(f.Mine().fields, "SRES");
  CHECK_EQ(mine.size(), std::size_t{1});
  CHECK_EQ(Get(mine[0], "EXTM"), i64{3600});  // what it had left
  CHECK(tdf::Int(f.Search().fields, "TOTC") > 100);
  f.now += 3600;
  AuctionTick(f.ctx, f.session);
  CHECK_EQ(Get(ListOf(f.Mine().fields, "SRES")[0], "STAT"), i64{3});
  f.now = 0;  // no clock at all
  CHECK_EQ(f.Search().error, 0u);
  CHECK_EQ(f.CountCards(cid), i64{1});
}

TEST(auction_watch_list) {
  Auction f;
  std::vector<i64> ids;
  for (const Fields& t : f.All())
    if (Get(t, "EXTM") > 7200) ids.push_back(Get(t, "TID"));
  for (int k = 0; k < 50; ++k) CHECK_EQ(f.Call(kHut, 0x325, {tdf::I("TID", ids[k])}).error, 0u);
  CHECK_EQ(f.Call(kHut, 0x325, {tdf::I("TID", ids[0])}).error, 0u);  // twice
  CHECK_EQ(f.Call(kHut, 0x325, {tdf::I("TID", ids[50])}).error, 0x00210000u);
  CHECK_EQ(f.Watched().size(), std::size_t{50});
  const Reply page = f.Call(kHut, 0x324, {tdf::I("NUM", 8), tdf::I("ST", 48)});
  CHECK_EQ(ListOf(page.fields, "SRES").size(), std::size_t{2});
  CHECK_EQ(tdf::Int(page.fields, "TOTC"), i64{50});
  f.Restart();
  CHECK_EQ(f.Watched().size(), std::size_t{50});
  f.Call(kHut, 0x326, {tdf::Ints("TIDL", {ids[0], ids[1]})});
  CHECK_EQ(f.Watched().size(), std::size_t{48});
  // Gone, or never there: no error, which would throw the player out of HUT.
  CHECK_EQ(f.Call(kHut, 0x325, {tdf::I("TID", 5)}).error, 0u);
  CHECK_EQ(f.Watched().size(), std::size_t{48});
  f.now += 2 * 86400;
  for (const Fields& t : f.Watched()) CHECK_EQ(Get(t, "EXTM"), i64{-1});
  CHECK(f.Player().cards.empty());
  CHECK_EQ(f.Player().credits, i64{10000});
}

TEST(auction_glow) {
  Auction f;
  const i64 cid = f.Pile();
  f.Start(cid, 100, 100);
  f.now += 3600;
  const Fields t = ListOf(f.Mine().fields, "SRES")[0];
  CHECK_EQ(Get(t, "GLOW"), i64{1});
  CHECK_EQ(f.Call(kHut, 0x32C, {tdf::Ints("PTIL", {Get(t, "TID")})}).error, 0u);
  CHECK_EQ(Get(ListOf(f.Mine().fields, "SRES")[0], "GLOW"), i64{0});
}

TEST(auction_offers_of_cards) {
  Auction f;
  const Reply r = f.Call(kHut, 0x2C1, {tdf::I("TID", 1)});
  CHECK_EQ(r.error, 0u);
  CHECK_EQ(tdf::Int(r.fields, "TOTC", -1), i64{0});
  CHECK_EQ(f.Call(kHut, 0x2C2, {tdf::I("OID", 1), tdf::I("STAT", 2)}).error, 0x001B0000u);
}

TEST(auction_a_player_who_left_the_roster) {
  Auction f;
  f.Player().credits = 100000;
  i64 id = 0, cid = 0;
  for (const Fields& row : f.All()) {
    if (Get(row, "CRED") < 400 || Get(row, "EXTM") < 600) continue;
    f.Offer(Get(row, "TID"), Get(row, "CRED") - 50);
    if (Get(f.View(Get(row, "TID")), "YBID") == 2) { id = Get(row, "TID"), cid = Get(row, "CID"); break; }
  }
  CHECK(id != 0);
  auto other = std::make_shared<Catalog>(*f.ctx.catalog);
  std::erase_if(other->cards, [&](const CatalogCard& c) { return c.dbid == Get(f.View(id), "DBID"); });
  other->roster_version = "another";
  f.ctx.catalog = other;
  f.now += 86400;
  AuctionTick(f.ctx, f.session);
  CHECK_EQ(f.Player().credits, i64{100000});  // no card, no price
  CHECK_EQ(f.CountCards(cid), i64{0});
}

TEST(auction_switched_off) {
  Auction f;
  f.Player().credits = 100000;
  const i64 cid = f.Pile();
  f.Start(cid, 50000, 0);
  for (const Fields& row : f.All())
    if (Get(row, "CRED") >= 400 && Get(row, "EXTM") > 600) {
      f.Offer(Get(row, "TID"), Get(row, "CRED") - 50);
      if (f.Player().credits < 100000) break;
    }
  CHECK(f.Player().credits < 100000);
  f.ctx.recipe.Set("auction.enabled", "false");
  CHECK(f.Search().fields.empty());
  CHECK(f.Mine().fields.empty());
  CHECK(f.Watched().empty());
  CHECK_EQ(f.Player().credits, i64{100000});  // the bid came back
  CHECK_EQ(f.CountCards(cid), i64{1});
  CHECK_EQ(f.Player().cards.size(), std::size_t{1});
  CHECK(!AuctionHolds(f.ctx, f.session, cid));
  CHECK_EQ(Get(f.View(1), "EXTM"), i64{-1});
  CHECK_EQ(f.Call(kHut, 0x325, {tdf::I("TID", 1)}).error, 0u);
  CHECK_EQ(f.Start(cid, 100, 200).error, 0x00030000u);
  CHECK_EQ(f.Offer(1, 100).error, 0x00120000u);
}

TEST(auction_every_command_answers) {
  Auction f;
  for (int round = 0; round < 2; ++round) {
    for (u16 command : {0x2BD, 0x2BE, 0x2BF, 0x2C0, 0x2C1, 0x2C2, 0x324, 0x325, 0x326, 0x32C}) {
      CHECK(f.d.Has(kHut, command));
      const u32 error = f.Call(kHut, command).error;
      if (command != 0x2BD && command != 0x2C0 && command != 0x2C2) CHECK_EQ(error, 0u);
    }
    f.ctx.catalog = nullptr;  // and before the roster is known
  }
}

// A long, random session: coins never go negative, no card is doubled, and what comes in and goes
// out adds up.
TEST(auction_books_balance) {
  Auction f;
  f.Player().credits = 3000;
  std::mt19937 dice(7);
  int bought = 0, sold = 0;
  std::set<i64> had;
  for (int step = 0; step < 1500; ++step) {
    if (f.Player().credits < 1000) f.Player().credits += 500;  // a match
    const auto rows = ListOf(f.Search({}, dice() % 300).fields, "SRES");
    const Fields* row = rows.empty() ? nullptr : &rows[dice() % rows.size()];
    PlayerSave& p = f.Player();
    switch (dice() % 6) {
      case 0: if (row) f.Offer(Get(*row, "TID"), Get(*row, "CRED")); break;
      case 1: if (row) f.Offer(Get(*row, "TID"), std::max(Get(*row, "HBID") + 50, Get(*row, "RESV"))); break;
      case 2:  // a card into the trade pile
      case 3:  // and up for sale
        if (!p.cards.empty()) {
          const i64 cid = p.cards[dice() % p.cards.size()].cid;
          if (AuctionHolds(f.ctx, f.session, cid)) break;
          if (Card* c = p.FindCard(cid)) {
            c->deck = kDeckEscrow;
            CHECK_EQ(f.Start(cid, 50 * (1 + dice() % 15), 0, 3600 * (1 + dice() % 12)).error, 0u);
          }
        }
        break;
      case 4: f.now += static_cast<i64>(dice() % 20000) - 4000; break;
      case 5: f.Restart(); break;
    }
    CHECK(f.Player().credits >= 0);
    std::set<i64> ids;
    for (const Card& c : f.Player().cards) CHECK(ids.insert(c.cid).second);
    for (i64 cid : ids) bought += !had.contains(cid);
    for (i64 cid : had) sold += !ids.contains(cid);
    had = std::move(ids);
  }
  CHECK_MSG(bought > 50 && sold > 50, std::to_string(bought) + " bought, " + std::to_string(sold) + " sold");
}

TEST(auction_config) {
  std::vector<i64> cfgl(10, 5);
  Auction f;
  AddAuctionConfig(f.ctx.recipe, cfgl);
  CHECK_EQ(cfgl.size(), std::size_t{144});
  CHECK_EQ(cfgl[9], i64{5});
  CHECK_EQ(cfgl[51], i64{0});
  CHECK_EQ(cfgl[52], i64{50});
  CHECK_EQ(cfgl[55], i64{1000000});
  CHECK_EQ(cfgl[74], i64{1000000});
  CHECK_EQ(cfgl[75], i64{10000});
  CHECK_EQ(cfgl[76], i64{50});
  CHECK_EQ(cfgl[80], i64{0});
}

// The recipe file and the numbers in the code say the same.
TEST(auction_recipe_file) {
  std::ifstream file(HUT_REPO_ROOT "/assets/hut/recipe/auction.toml", std::ios::binary);
  const std::string text{std::istreambuf_iterator<char>(file), {}};
  CHECK(!text.empty());
  Auction with, without;
  const std::string error = AddRecipeToml(with.ctx.recipe, "auction", text);
  if (error.ends_with("isn't written yet")) return;  // the catalog lane's stand-in
  CHECK_EQ(error, std::string());
  CHECK_EQ(with.ctx.recipe.Int("auction.market.listings_a_day", 0), i64{1500});
  CHECK_EQ(tdf::Dump(with.Search().fields), tdf::Dump(without.Search().fields));
  std::vector<i64> a, b;
  AddAuctionConfig(with.ctx.recipe, a);
  AddAuctionConfig(without.ctx.recipe, b);
  CHECK(a == b);
  for (auto* f : {&with, &without}) f->Start(f->Pile(), 100, 450, 86400);
  CHECK_EQ(tdf::Dump(with.Player().sections["auction"]), tdf::Dump(without.Player().sections["auction"]));
}
