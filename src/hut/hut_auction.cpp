// A simulated auction house. The market is made up from the catalog: the day, the player and the
// listing's number decide everything about a listing, so nothing of it is kept until the player
// touches one. What is kept (sections["auction"]) is the player's own listings and the market's
// listings they bid on, bought or watch. docs/hut/notes-cups.md says what each member does.

#include "hut_auction.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <optional>

#include "register.h"

namespace nhllegacy::hut {

namespace {

constexpr u32 Err(u32 code) { return code << 16 | 0x864; }
constexpr u32 kErrUnassignedFull = Err(2);
constexpr u32 kErrNotAllowed = Err(3);
constexpr u32 kErrNoCard = Err(4);
constexpr u32 kErrNotEnoughCredits = Err(5);
constexpr u32 kErrInvalid = Err(7);
constexpr u32 kErrEscrowed = Err(8);
constexpr u32 kErrTradeClosed = Err(18);
constexpr u32 kErrOwnTrade = Err(19);
constexpr u32 kErrNoOffer = Err(27);
constexpr u32 kErrWatchListFull = Err(33);

constexpr i64 kDay = 86400;
constexpr int kUnassignedMost = 40;  // what the game's unassigned pile holds
constexpr i64 kPageMost = 50;        // the game's buffer holds 100 trades
constexpr std::size_t kWatchMost = 50;
constexpr std::size_t kKeptMost = 40;  // finished trades kept for a screen that still shows them
constexpr i64 kPagingSeconds = 120;    // how long a search's pages stay the same
constexpr i64 kFirstMarketId = 0x40000000;  // over every id of the player's own cards and listings
constexpr int kTradeable = 1;  // CDST: the trade pile shows no card with another value

enum TradeState : int { kActive = 1, kExpired = 3, kSold = 4 };  // STAT

// --- the recipe ------------------------------------------------------------------------------

struct Rules {
  bool enabled;
  i64 step, price_most, bid_most;
  i64 listings;
  i64 hours_least, hours_most;
  std::vector<double> tiers, ask, bids, buyers;
  double start_least, start_most, no_ask, buyers_an_hour, other_cards;
  i64 buyers_most;

  explicit Rules(const Recipe& r)
      : enabled(r.Bool("auction.enabled", true)),
        step(std::clamp<i64>(r.Int("auction.price_step", 50), 1, 10000)),
        price_most(std::clamp<i64>(r.Int("auction.price_most", 1000000), step * 2, 100000000)),
        bid_most(std::clamp<i64>(r.Int("auction.bid_most", 10000), step, price_most)),
        listings(std::clamp<i64>(r.Int("auction.market.listings_a_day", 1500), 0, 10000)),
        hours_least(std::clamp<i64>(r.Int("auction.market.hours_least", 1), 1, 24)),
        hours_most(std::clamp<i64>(r.Int("auction.market.hours_most", 24), hours_least, 24)),
        tiers(List(r, "auction.market.tiers", {0.25, 0.35, 0.40})),
        ask(List(r, "auction.market.buy_now", {0.90, 1.60})),
        bids(List(r, "auction.market.bids", {0.70, 1.05})),
        buyers(List(r, "auction.selling.buyer_pays", {0.60, 1.05})),
        start_least(std::clamp(r.Num("auction.market.start_least", 0.50), 0.0, 1.0)),
        start_most(std::clamp(r.Num("auction.market.start_most", 0.90), start_least, 1.0)),
        no_ask(r.Num("auction.market.bids_only", 0.15)),
        buyers_an_hour(std::clamp(r.Num("auction.selling.buyers_an_hour", 0.5), 0.0, 100.0)),
        other_cards(std::clamp(r.Num("auction.selling.other_cards", 8.0), 0.0, 1000.0)),
        buyers_most(std::clamp<i64>(r.Int("auction.selling.buyers_most", 12), 0, 100)) {}

  // Coins as a price the game can show: whole steps, at least one.
  i64 Price(double coins) const {
    const double steps = std::min(coins, static_cast<double>(price_most)) / static_cast<double>(step);
    return std::clamp<i64>(std::llround(steps) * step, step, price_most);
  }

 private:
  // A list of the same length as the fallback, nothing under 0; else the fallback.
  static std::vector<double> List(const Recipe& r, std::string_view key, std::vector<double> fallback) {
    auto v = r.Nums(key, fallback);
    const bool good = v.size() == fallback.size() &&
                      std::all_of(v.begin(), v.end(), [](double n) { return n >= 0 && n < 1000; });
    return good ? v : fallback;
  }
};

// --- trades ----------------------------------------------------------------------------------

struct Trade {
  i64 id = 0;
  bool mine = false;
  int state = kActive;
  i64 listed = 0, end = 0;
  i64 start = 0, ask = 0;  // the first bid, and buy now (0: none)
  i64 bid = 0;             // the highest bid, then what it sold for
  Card card;               // its cid is the trade's for good
  // The player's own: what will happen to it, settled when it is listed.
  i64 sale = 0, sale_at = 0;  // coins (0: nobody buys it), and when
  bool seen = false;          // the player has looked at the sale
  // The market's.
  i64 rival = 0;     // as high as the others go
  i64 held = 0;      // the player's coins in the highest bid
  int my_bid = 0;    // YBID: 1 outbid, 2 highest
  bool watched = false, won = false;
  bool glow = false;
};

// The same everywhere for a seed; std's distributions aren't.
struct Dice {
  u64 state;
  u64 Next() {  // splitmix64
    u64 z = state += 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
  }
  double Between(double low, double high) {
    return low + (high - low) * (static_cast<double>(Next() >> 11) / 9007199254740992.0);
  }
  i64 Whole(i64 low, i64 high) {  // both ends included
    return low + static_cast<i64>(Next() % static_cast<u64>(high - low + 1));
  }
};

// --- the market ------------------------------------------------------------------------------

class Market {
 public:
  Market(const HutContext& ctx, i64 player) : ctx_(ctx), rules_(ctx.recipe), player_(player) {
    if (!ctx.catalog || !rules_.enabled) return;
    for (const CatalogCard& c : ctx.catalog->cards)
      if (c.market_price > 0) tiers_[static_cast<std::size_t>(std::clamp(c.level, 1, 3) - 1)].push_back(&c);
    for (std::size_t k = 0; k < 3; ++k) weight_ += Weight(k);
  }

  // Everything up for sale at a time, the first to end first.
  std::vector<Trade> Open(i64 at) const {
    std::vector<Trade> out;
    if (weight_ <= 0) return out;
    const i64 today = Day(at);
    for (i64 day = today - 1; day <= today; ++day)  // nothing is up for more than 24 hours
      for (i64 n = 0; n < rules_.listings; ++n)
        if (Trade t = Make(day, n); t.listed <= at && at < t.end) out.push_back(std::move(t));
    std::sort(out.begin(), out.end(),
              [](const Trade& a, const Trade& b) { return std::pair(a.end, a.id) < std::pair(b.end, b.id); });
    return out;
  }

  // The listing with an id, up for sale or lately over.
  std::optional<Trade> Find(i64 id, i64 now) const {
    if (id < kFirstMarketId || weight_ <= 0) return std::nullopt;
    const i64 n = id & 0x3FFF;
    const i64 day = (id - kFirstMarketId) >> 14;
    for (i64 d = Day(now); d >= Day(now) - 2; --d)
      if ((d & 0x3FFF) == day && n < rules_.listings) return Make(d, n);
    return std::nullopt;
  }

  // The others' highest bid at a time.
  i64 Bid(const Trade& t, i64 now) const {
    if (t.rival < t.start || t.end <= t.listed) return 0;
    const double gone = std::clamp(
        static_cast<double>(now - t.listed) / static_cast<double>(t.end - t.listed), 0.0, 1.0);
    if (gone < 0.15) return 0;
    if (gone >= 1) return t.rival;
    const double steps = static_cast<double>(t.rival - t.start) * gone * gone / static_cast<double>(rules_.step);
    return t.start + static_cast<i64>(steps) * rules_.step;
  }

 private:
  static i64 Day(i64 t) { return std::max<i64>(t, 0) / kDay; }
  double Weight(std::size_t k) const { return tiers_[k].empty() ? 0 : rules_.tiers[k]; }

  Trade Make(i64 day, i64 n) const {
    Dice dice{static_cast<u64>(player_) * 0x9E3779B97F4A7C15ull ^ static_cast<u64>(day) << 20 ^
              static_cast<u64>(n)};
    dice.Next();
    double pick = dice.Between(0, weight_);
    std::size_t tier = 0;
    while (tier < 2 && pick >= Weight(tier)) pick -= Weight(tier++);
    while (tiers_[tier].empty()) --tier;  // the weights' last rounding error
    const auto& from =
        *tiers_[tier][static_cast<std::size_t>(dice.Whole(0, static_cast<i64>(tiers_[tier].size()) - 1))];
    Trade t;
    t.id = kFirstMarketId | (day & 0x3FFF) << 14 | n;
    t.listed = day * kDay + dice.Whole(0, kDay - 1);
    t.end = t.listed + dice.Whole(rules_.hours_least * 3600, rules_.hours_most * 3600);
    const double worth = from.market_price;
    // Always over the quick-sell value, so buying to discard makes nothing.
    const i64 ask = std::max({rules_.Price(worth * dice.Between(rules_.ask[0], rules_.ask[1])),
                              rules_.step * 2, (from.quick_sell / rules_.step + 2) * rules_.step});
    const i64 floor = (from.quick_sell / rules_.step + 1) * rules_.step;
    t.start = std::clamp(
        rules_.Price(static_cast<double>(ask) * dice.Between(rules_.start_least, rules_.start_most)), floor,
        ask - rules_.step);
    t.rival = std::min(rules_.Price(worth * dice.Between(rules_.bids[0], rules_.bids[1])), ask - rules_.step);
    t.ask = dice.Between(0, 1) < rules_.no_ask ? 0 : ask;
    t.card = MakeCard(from, ctx_.recipe, t.listed);
    t.card.cid = t.id;
    t.card.deck = kDeckEscrow;
    t.card.state = kTradeable;
    t.card.owners = 1;
    return t;
  }

  const HutContext& ctx_;
  Rules rules_;
  i64 player_;
  std::array<std::vector<const CatalogCard*>, 3> tiers_;
  double weight_ = 0;
};

// --- what is kept ----------------------------------------------------------------------------

struct State {
  i64 next_id = 1;
  i64 seen = 0;  // the clock at the last look
  std::string roster;
  std::vector<Trade> trades;  // the oldest first

  Trade* Find(i64 id) {
    for (Trade& t : trades)
      if (t.id == id) return &t;
    return nullptr;
  }
  Trade* Listing(i64 cid) {
    for (Trade& t : trades)
      if (t.mine && t.state == kActive && t.card.cid == cid) return &t;
    return nullptr;
  }
};

State Load(PlayerSave& player) {
  State s;
  const auto it = player.sections.find("auction");
  if (it == player.sections.end()) return s;
  const Fields& in = it->second;
  s.next_id = std::max<i64>(tdf::Int(in, "NEXT", 1), 1);
  s.seen = tdf::Int(in, "SEEN");
  s.roster = tdf::Str(in, "RSTR");
  const Field* list = tdf::Find(in, "TRDS");
  const auto* items = list ? list->value.Get<tdf::ListValue>() : nullptr;
  if (!items) return s;
  for (const tdf::Value& item : items->items) {
    const Fields* f = item.Get<Fields>();
    if (!f) continue;
    Trade t;
    t.id = tdf::Int(*f, "TID");
    t.mine = tdf::Int(*f, "MINE") != 0;
    t.state = static_cast<int>(tdf::Int(*f, "STAT", kActive));
    t.listed = tdf::Int(*f, "LIST");
    t.end = tdf::Int(*f, "END");
    t.start = tdf::Int(*f, "STRT");
    t.ask = tdf::Int(*f, "ASK");
    t.bid = tdf::Int(*f, "BID");
    t.sale = tdf::Int(*f, "SALE");
    t.sale_at = tdf::Int(*f, "SLAT");
    t.seen = tdf::Int(*f, "SEEN") != 0;
    t.rival = tdf::Int(*f, "RIVL");
    t.held = tdf::Int(*f, "HELD");
    t.my_bid = static_cast<int>(tdf::Int(*f, "YBID"));
    t.watched = tdf::Int(*f, "WTCH") != 0;
    t.won = tdf::Int(*f, "WON") != 0;
    t.glow = tdf::Int(*f, "GLOW") != 0;
    if (const Field* card = tdf::Find(*f, "CARD"))
      if (const Fields* data = card->value.Get<Fields>()) {
        UpdateCard(t.card, *data);
        t.card.cid = tdf::Int(*data, "CID");
      }
    // What CardData doesn't carry.
    t.card.birth_month = static_cast<int>(tdf::Int(*f, "BMON"));
    t.card.birth_day = static_cast<int>(tdf::Int(*f, "BDAY"));
    t.card.available = tdf::Int(*f, "AVAL", 1) != 0;
    s.trades.push_back(std::move(t));
  }
  return s;
}

void Store(PlayerSave& player, const State& s) {
  std::vector<Fields> trades;
  for (const Trade& t : s.trades)
    trades.push_back({tdf::I("ASK", t.ask), tdf::I("AVAL", t.card.available), tdf::I("BDAY", t.card.birth_day),
                      tdf::I("BID", t.bid), tdf::I("BMON", t.card.birth_month),
                      tdf::Struct("CARD", CardFields(t.card, kUserId)), tdf::I("END", t.end),
                      tdf::I("GLOW", t.glow), tdf::I("HELD", t.held), tdf::I("LIST", t.listed),
                      tdf::I("MINE", t.mine), tdf::I("RIVL", t.rival), tdf::I("SALE", t.sale),
                      tdf::I("SEEN", t.seen), tdf::I("SLAT", t.sale_at), tdf::I("STAT", t.state),
                      tdf::I("STRT", t.start), tdf::I("TID", t.id), tdf::I("WON", t.won),
                      tdf::I("WTCH", t.watched), tdf::I("YBID", t.my_bid)});
  player.sections["auction"] = {tdf::I("NEXT", s.next_id), tdf::S("RSTR", s.roster), tdf::I("SEEN", s.seen),
                                tdf::Structs("TRDS", std::move(trades))};
}

// --- settling --------------------------------------------------------------------------------

void Pay(PlayerSave& player, i64 coins) {
  if (!coins) return;
  player.credits += coins;
  ++player.version_general;
}

// A trade's card becomes the player's, unassigned. It keeps the id the trade showed: the game asks
// to move it by that.
void Give(PlayerSave& player, const Trade& t, i64 now) {
  Card card = t.card;
  card.deck = kDeckUnassigned;
  card.issued = now;
  ++card.owners;
  if (player.FindCard(card.cid)) player.AddCard(std::move(card));
  else player.cards.push_back(std::move(card));
  ++player.version_unassigned;
}

void Take(PlayerSave& player, i64 cid) {
  std::erase_if(player.cards, [&](const Card& c) { return c.cid == cid; });
  for (Squad& squad : player.squads)
    for (std::size_t k = 0; k < squad.players.size(); ++k) {
      if (squad.players[k] != cid) continue;
      squad.players[k] = 0;
      std::replace(squad.lines.begin(), squad.lines.end(), static_cast<i64>(k), static_cast<i64>(kNoCard));
    }
  ++player.version_escrow;
}

// The cards kept with trades, after another roster was loaded.
void MatchRoster(const Catalog& catalog, State& s) {
  for (Trade& t : s.trades) {
    if (!t.card.IsPlayer()) continue;
    const CatalogCard* from = FindPerson(catalog, t.card);
    t.card.available = from != nullptr;
    if (from) t.card.dbid = from->dbid;
  }
  s.roster = catalog.roster_version;
}

// False: the trade is to be forgotten.
bool SettleMine(PlayerSave& player, Trade& t, i64 now, bool open, bool& changed) {
  if (t.state == kSold) return open;
  const Card* card = player.FindCard(t.card.cid);
  // Moved away or thrown out (as an expired one may be), or the auction house was switched off:
  // the card is wherever it is, and the listing is over.
  if (!card || card->deck != kDeckEscrow || !open) return false;
  if (t.state != kActive || !card->available) return true;
  if (t.sale && now >= t.sale_at) {
    t.card = *card;
    t.state = kSold;
    t.bid = t.sale;
    t.glow = changed = true;
    Take(player, t.card.cid);
    Pay(player, t.sale);
  } else if (now >= t.end) {
    t.state = kExpired;
    t.glow = changed = true;
    ++player.version_escrow;
  }
  return true;
}

bool SettleMarket(PlayerSave& player, Trade& t, const Market& market, i64 now, bool open, bool& changed) {
  if (!open) {
    Pay(player, t.held);
    return false;
  }
  if (t.state != kActive) return true;
  if (!t.held) t.bid = std::max(t.bid, market.Bid(t, now));
  if (now < t.end) return true;
  changed = true;
  if (t.held && !t.card.available) {  // the player left the roster: no deal
    Pay(player, t.held);
    t.bid = 0;
  } else if (t.held) {
    Give(player, t, now);
    t.won = true;
  }
  if (t.held) t.held = t.my_bid = 0;
  t.state = t.bid ? kSold : kExpired;
  t.glow = t.won || t.my_bid;
  return true;
}

// Loads the state with everything up to now settled. `changed`: there is something to commit.
State Settle(HutContext& ctx, const Session& session, bool& changed) {
  PlayerSave& player = ctx.Player(session);
  State s = Load(player);
  const i64 now = ctx.now();
  if (s.trades.empty()) return s;
  const bool open = ctx.recipe.Bool("auction.enabled", true);

  // The PC's clock moved back: what is running keeps the time it had left.
  if (now < s.seen - 60)
    for (Trade& t : s.trades)
      if (t.state == kActive) {
        t.listed += now - s.seen;
        t.end += now - s.seen;
        t.sale_at += now - s.seen;
        changed = true;
      }
  s.seen = now;
  if (ctx.catalog && s.roster != ctx.catalog->roster_version) {
    MatchRoster(*ctx.catalog, s);
    changed = true;
  }

  const Market market(ctx, session.xuid);
  const std::size_t before = s.trades.size();
  std::erase_if(s.trades, [&](Trade& t) {
    return !(t.mine ? SettleMine(player, t, now, open, changed)
                    : SettleMarket(player, t, market, now, open, changed));
  });

  // Finished trades nothing lists any more, the oldest first.
  for (const bool mine : {true, false}) {
    const auto done = [&](const Trade& t) {
      return t.mine == mine && t.state != kActive && (mine ? t.state == kSold : !t.watched);
    };
    auto extra = std::count_if(s.trades.begin(), s.trades.end(), done) - static_cast<std::ptrdiff_t>(kKeptMost);
    std::erase_if(s.trades, [&](const Trade& t) { return done(t) && extra-- > 0; });
  }
  if (s.trades.size() != before) changed = true;
  Store(player, s);
  return s;
}

// --- a sale ----------------------------------------------------------------------------------

i64 Worth(const HutContext& ctx, const Rules& rules, const Card& card) {
  if (card.IsPlayer() && ctx.catalog)
    if (const CatalogCard* c = ctx.catalog->Find(card.dbid); c && c->market_price > 0) return c->market_price;
  return std::max<i64>(std::llround(card.price * rules.other_cards), rules.step);
}

// Who comes by while a card is up, and what the best of them does. The first who will pay the
// buy-now price takes it; else the highest bidder gets it at the end for what the second would pay.
void DecideSale(HutContext& ctx, const Rules& rules, Trade& t) {
  Dice dice{ctx.random()};
  const double worth = static_cast<double>(Worth(ctx, rules, t.card));
  const i64 length = t.end - t.listed;
  const i64 buyers = std::min<i64>(
      std::max<i64>(std::llround(static_cast<double>(length) / 3600.0 * rules.buyers_an_hour), 1), rules.buyers_most);
  double best = 0, second = 0;
  for (i64 k = 0; k < buyers; ++k) {
    const double pays = worth * dice.Between(rules.buyers[0], rules.buyers[1]);
    const i64 at = t.listed + dice.Whole(length / 20, length - 1);
    if (t.ask && pays >= static_cast<double>(t.ask) && (!t.sale || at < t.sale_at)) {
      t.sale = t.ask;
      t.sale_at = at;
    }
    if (pays > best) second = best, best = pays;
    else second = std::max(second, pays);
  }
  if (t.sale || best < static_cast<double>(t.start)) return;
  t.sale = std::max(t.start, static_cast<i64>(second) / rules.step * rules.step);
  t.sale_at = t.end;
}

// --- replies ---------------------------------------------------------------------------------

Fields TradeInfo(const Trade& t, const Session& session, i64 now) {
  const bool over = t.state != kActive || now >= t.end;
  const int state = t.state == kActive && over ? (t.bid ? kSold : kExpired) : t.state;
  // The game copies the name into 64 bytes without looking.
  const std::string seller = t.mine ? session.gamertag.substr(0, 63) : "GM " + std::to_string(1000 + t.id % 8999);
  return {tdf::I("BUID", t.won || t.held ? kUserId : 0),
          tdf::Struct("CDAT", CardFields(t.card, t.mine ? kUserId : 0)),
          tdf::I("CID", t.card.cid),
          tdf::I("CRED", t.ask),
          tdf::I("DBID", t.card.dbid),
          tdf::I("EST", 0),  // when the seller started; 0 has a text of its own
          tdf::I("EXTM", over ? -1 : std::min(t.end - now, t.end - t.listed)),
          tdf::I("GLOW", t.glow),
          tdf::I("HBID", t.bid),
          tdf::I("INBX", t.won),
          tdf::I("ISW", t.watched),
          tdf::I("OFPE", 0),
          tdf::I("RESV", t.start),
          tdf::S("SELN", seller),
          tdf::I("STAT", state),
          tdf::I("TID", t.id),
          tdf::I("UID", t.mine ? kUserId : 2000000 + t.id % 8999),
          tdf::I("YBID", t.my_bid)};
}

Reply TradeList(const std::vector<Trade>& trades, i64 first, i64 count, const Session& session, i64 now) {
  if (trades.empty()) return Reply();  // known to be safe on HUT's menu
  const i64 total = static_cast<i64>(trades.size());
  const i64 from = std::clamp<i64>(first, 0, total);
  const i64 to = std::min(from + std::clamp<i64>(count, 0, kPageMost), total);
  std::vector<Fields> out;
  for (i64 k = from; k < to; ++k) out.push_back(TradeInfo(trades[static_cast<std::size_t>(k)], session, now));
  return Reply({tdf::Structs("SRES", std::move(out)), tdf::I("TOTC", total)});
}

std::vector<i64> IntsOf(const Fields& in, tdf::Tag tag) {
  std::vector<i64> out;
  if (const Field* f = tdf::Find(in, tag))
    if (const auto* list = f->value.Get<tdf::ListValue>())
      for (const tdf::Value& v : list->items)
        if (const i64* n = v.Get<i64>()) out.push_back(*n);
  return out;
}

// A search of the market. Prices of 0 or less and -1 elsewhere are "any".
bool Matches(const Fields& q, const Trade& t, const Catalog& catalog) {
  const Card& c = t.card;
  const auto any = [&](tdf::Tag tag, i64 value) {
    const i64 want = tdf::Int(q, tag, -1);
    return want < 0 || want == value;
  };
  if (const i64 level = tdf::Int(q, "LEV"); level > 0 && level != c.level) return false;
  if (!any("POS", c.position) || !any("TEAM", c.team)) return false;
  if (tdf::Int(q, "LEAG", -1) >= 0) {
    const CatalogTeam* team = catalog.Team(c.team);
    if (!team || !any("LEAG", team->league)) return false;
  }
  static constexpr int kRatings[][2] = {{0, 70}, {71, 75}, {76, 79}, {80, 83}, {84, 87}, {88, 99}};
  if (const i64 band = tdf::Int(q, "RTNG"); band >= 1 && band <= 6)
    if (c.rating < kRatings[band - 1][0] || c.rating > kRatings[band - 1][1]) return false;
  const auto price = [&](i64 low, i64 high, i64 value) {
    return (low <= 0 || value >= low) && (high <= 0 || (value && value <= high));
  };
  return price(tdf::Int(q, "MICR"), tdf::Int(q, "MACR"), t.bid ? t.bid : t.start) &&
         price(tdf::Int(q, "MINB"), tdf::Int(q, "MAXB"), t.ask);
}

// Whether the market can have anything a search asks for. It sells ordinary player cards, and the
// catalog doesn't say where a player is from or how he plays, so those filters find nothing rather
// than the wrong cards.
bool Answerable(const Fields& q) {
  const i64 type = tdf::Int(q, "CTYP", -1), kind = tdf::Int(q, "CAT", -1);
  return (type <= 0 || type == 1) && kind <= 0 && tdf::Int(q, "PLRT", -1) <= 0 && tdf::Int(q, "NAT", -1) < 0 &&
         tdf::Int(q, "STYL", -1) < 0;
}

// Cards waiting for a place, and those that will when the bids are won.
i64 Unplaced(const PlayerSave& player, const State& s, const Trade* but) {
  return std::count_if(player.cards.begin(), player.cards.end(),
                       [](const Card& c) {
                         return c.available && (c.deck == kDeckUnassigned || c.deck == kDeckNone);
                       }) +
         std::count_if(s.trades.begin(), s.trades.end(), [&](const Trade& t) { return t.held && &t != but; });
}

}  // namespace

// --- for the other files ---------------------------------------------------------------------

bool AuctionTick(HutContext& ctx, const Session& session) {
  bool changed = false;
  Settle(ctx, session, changed);
  return changed;
}

bool AuctionHolds(HutContext& ctx, const Session& session, i64 cid) {
  bool changed = false;
  State s = Settle(ctx, session, changed);
  if (changed) ctx.Commit(session);
  return s.Listing(cid) != nullptr;
}

void AddAuctionConfig(const Recipe& recipe, std::vector<i64>& cfgl) {
  const Rules r(recipe);
  if (cfgl.size() < 144) cfgl.resize(144);
  const auto put = [&](std::size_t at, std::initializer_list<i64> values) {
    std::copy(values.begin(), values.end(), cfgl.begin() + static_cast<std::ptrdiff_t>(at));
  };
  put(52, {r.step, r.step * 3, r.step, r.price_most});  // the first bid: step, default, least, most
  put(56, {0, r.price_most, r.step, 0});                // buy now: least, most, step, default
  put(60, {3600, 259200, 3600});                        // how long: least, most, step
  put(63, {r.step, r.step, r.step, r.step});            // the search's four prices: steps
  for (std::size_t at : {67, 69, 71, 73}) put(at, {r.step, r.price_most});  // and least, most
  put(75, {r.bid_most, r.step});                        // a bid: the most over the last, the step
  put(77, {0, 0, r.step});                              // coins with offered cards: none
}

// --- the commands ----------------------------------------------------------------------------

void RegisterHutAuction(Dispatcher& d, HutContext& ctx) {
  constexpr u16 kCardHouse = 0x864;

  // Every command settles first and keeps what that changed.
  using Body = std::function<Reply(Session&, const Fields&, State&, bool& changed)>;
  const auto add = [&d, &ctx](u16 command, const char* name, Body body) {
    d.Add(kCardHouse, command, name, [&ctx, body](Session& session, const Fields& request) {
      bool settled = false, changed = false;
      State s = Settle(ctx, session, settled);
      Reply reply = body(session, request, s, changed);
      if (changed) Store(ctx.Player(session), s);
      if (settled || changed) ctx.Commit(session);
      return reply;
    });
  };
  const auto open = [&ctx] { return ctx.recipe.Bool("auction.enabled", true); };
  // A trade the player starts to have a part in.
  const auto keep = [&ctx](State& s, Trade t) -> Trade* {
    if (s.trades.empty()) {
      s.seen = ctx.now();
      if (ctx.catalog) s.roster = ctx.catalog->roster_version;
    }
    s.trades.push_back(std::move(t));
    return &s.trades.back();
  };
  // The trade with an id, taken into the state when it is the market's and still up for sale.
  const auto touch = [&ctx, keep](Session& session, State& s, i64 id) -> Trade* {
    if (Trade* t = s.Find(id)) return t;
    const Market market(ctx, session.xuid);
    auto t = market.Find(id, ctx.now());
    if (!t || ctx.now() < t->listed || ctx.now() >= t->end || ctx.Player(session).FindCard(t->card.cid))
      return nullptr;
    t->bid = market.Bid(*t, ctx.now());
    return keep(s, std::move(*t));
  };

  struct Paging {
    std::string query;
    i64 at = 0;
  };
  auto paging = std::make_shared<std::map<i64, Paging>>();
  add(0x2BE, "isSearch", [&ctx, open, paging](Session& session, const Fields& request, State& s, bool&) {
    const i64 now = ctx.now();
    PlayerSave& player = ctx.Player(session);
    std::vector<Trade> found;
    if (tdf::Int(request, "MYTR") == 2) {  // the player's own: HUT's menu, and the trade pile
      for (const Trade& t : s.trades) {
        if (!t.mine || t.seen) continue;
        const Card* card = t.state == kSold ? &t.card : player.FindCard(t.card.cid);
        if (!card || !card->available) continue;
        found.push_back(t);
        found.back().card = *card;
      }
      // The sales on top, then the newest: the reply stops at 50.
      std::stable_sort(found.begin(), found.end(), [](const Trade& a, const Trade& b) {
        return std::pair(a.state != kSold, -a.id) < std::pair(b.state != kSold, -b.id);
      });
      return TradeList(found, tdf::Int(request, "STRT"), tdf::Int(request, "NUMR", kPageMost), session, now);
    }
    if (!open() || !ctx.catalog || !Answerable(request)) return Reply();

    // Listings come and go all the time; the pages of one search are of one moment.
    Fields query = request;
    std::erase_if(query, [](const Field& f) { return f.tag == tdf::Tag("STRT"); });
    Paging& last = (*paging)[session.xuid];
    std::string text = tdf::Dump(query);
    if (text != last.query || tdf::Int(request, "STRT") <= 0 || now < last.at || now >= last.at + kPagingSeconds)
      last = {std::move(text), now};
    const Market market(ctx, session.xuid);
    for (Trade& t : market.Open(last.at)) {
      const Trade* kept = s.Find(t.id);
      if (kept ? kept->state != kActive || !kept->card.available : player.FindCard(t.card.cid) != nullptr) continue;
      if (kept) t = *kept;
      else t.bid = market.Bid(t, last.at);
      if (Matches(request, t, *ctx.catalog)) found.push_back(std::move(t));
    }
    return TradeList(found, tdf::Int(request, "STRT"), tdf::Int(request, "NUMR", 10), session, now);
  });

  // The screens ask this over and over for the trade they show. An error throws the player out of
  // HUT, and a card id that isn't the trade's leaves the row as it was.
  add(0x2BF, "isViewTrade", [&ctx](Session& session, const Fields& request, State& s, bool& changed) {
    const i64 id = tdf::Int(request, "TID"), now = ctx.now();
    PlayerSave& player = ctx.Player(session);
    Fields info;
    const Market market(ctx, session.xuid);
    if (Trade* t = s.Find(id)) {
      if (t->mine && t->state != kSold)
        if (const Card* card = player.FindCard(t->card.cid)) t->card = *card;
      info = TradeInfo(*t, session, now);
      if (tdf::Int(request, "REM") && t->mine && t->state == kSold) t->seen = changed = true;
    } else if (auto found = market.Find(id, now)) {
      found->bid = market.Bid(*found, now);
      info = TradeInfo(*found, session, now);
    } else {
      info = {tdf::I("CID", id >= kFirstMarketId ? id : 0), tdf::I("EXTM", -1), tdf::I("STAT", kExpired),
              tdf::I("TID", id)};
    }
    // CRED is the player's balance: the game shows it at once.
    return Reply({tdf::I("CRED", player.credits), tdf::Struct("INFO", std::move(info))});
  });

  // A bid, or buy now when it is the asking price. An offer of cards has them in CARD.
  add(0x2C0, "isOfferTrade", [&ctx, open, touch](Session& session, const Fields& request, State& s, bool& changed) {
    if (!open() || !IntsOf(request, "CARD").empty()) return Reply::Error(kErrTradeClosed);
    const Rules rules(ctx.recipe);
    PlayerSave& player = ctx.Player(session);
    const i64 id = tdf::Int(request, "TID"), coins = tdf::Int(request, "CRED");
    Trade* t = touch(session, s, id);
    if (t && t->mine) return Reply::Error(kErrOwnTrade);
    if (!t || t->state != kActive || !t->card.available) return Reply::Error(kErrTradeClosed);
    if (coins <= 0) return Reply::Error(kErrInvalid);
    const Reply done({tdf::I("OID", id)});

    if (t->ask && coins >= t->ask) {
      if (player.credits + t->held < t->ask) return Reply::Error(kErrNotEnoughCredits);
      if (Unplaced(player, s, t) >= kUnassignedMost) return Reply::Error(kErrUnassignedFull);
      Pay(player, t->held - t->ask);
      Give(player, *t, ctx.now());
      t->held = t->my_bid = 0;
      t->bid = t->ask;
      t->state = kSold;
      t->watched = false;
      changed = true;
      return done;
    }
    if (coins > player.credits + t->held) return Reply::Error(kErrNotEnoughCredits);
    if (t->held && coins < t->held + rules.step) return done;  // already theirs, for as much
    if (Unplaced(player, s, t) >= kUnassignedMost) return Reply::Error(kErrUnassignedFull);
    changed = t->watched = true;
    if (coins < (t->bid ? t->bid + rules.step : t->start) || coins <= t->rival) {
      // Too low, or someone goes over it at once. No coins are taken.
      t->my_bid = 1;
      if (coins >= t->start) t->bid = std::max(t->bid, std::min(t->rival, coins + rules.step));
    } else {
      Pay(player, t->held - coins);
      t->held = t->bid = coins;
      t->my_bid = 2;
    }
    return done;
  });

  add(0x2BD, "isStart", [&ctx, open, keep](Session& session, const Fields& request, State& s, bool& changed) {
    if (!open()) return Reply::Error(kErrNotAllowed);
    const Rules rules(ctx.recipe);
    PlayerSave& player = ctx.Player(session);
    const i64 cid = tdf::Int(request, "CID"), now = ctx.now();
    const Card* card = player.FindCard(cid);
    if (!card || !card->available || card->deck != kDeckEscrow) return Reply::Error(kErrNoCard);
    if (card->free) return Reply::Error(kErrNotAllowed);
    if (s.Listing(cid)) return Reply::Error(kErrEscrowed);
    if (const Squad* squad = player.FindSquad(player.active_squad);
        squad && std::find(squad->players.begin(), squad->players.end(), cid) != squad->players.end())
      return Reply::Error(kErrNotAllowed);
    Trade t;
    t.mine = true;
    t.start = std::max(tdf::Int(request, "RESV"), rules.step);
    t.ask = std::max<i64>(tdf::Int(request, "CRED"), 0);
    if (t.start > rules.price_most || t.ask > rules.price_most || (t.ask && t.ask < t.start))
      return Reply::Error(kErrInvalid);
    t.id = s.next_id++;
    t.listed = now;
    t.end = now + std::clamp<i64>(tdf::Int(request, "PRD"), 3600, 259200);
    t.card = *card;
    DecideSale(ctx, rules, t);
    // Listed again: the expired listing goes.
    std::erase_if(s.trades, [&](const Trade& old) { return old.mine && old.state == kExpired && old.card.cid == cid; });
    keep(s, std::move(t));
    ++player.version_escrow;
    changed = true;
    return Reply({tdf::I("TID", s.trades.back().id)});
  });

  // Nobody on this market offers cards for cards.
  add(0x2C1, "isGetOffers", [](Session&, const Fields&, State&, bool&) {
    return Reply({tdf::Structs("LIST", {}), tdf::I("TOTC", 0)});
  });
  add(0x2C2, "isAdminOffer", [](Session&, const Fields&, State&, bool&) { return Reply::Error(kErrNoOffer); });

  add(0x324, "isWatchList", [&ctx](Session& session, const Fields& request, State& s, bool&) {
    std::vector<Trade> watched;
    for (const Trade& t : s.trades)
      if (!t.mine && t.watched && t.card.available) watched.push_back(t);
    std::stable_sort(watched.begin(), watched.end(), [](const Trade& a, const Trade& b) {
      return std::pair(a.state != kActive, a.end) < std::pair(b.state != kActive, b.end);
    });
    return TradeList(watched, tdf::Int(request, "ST"), tdf::Int(request, "NUM", kPageMost), session, ctx.now());
  });

  // An error other than "full" throws the player out of HUT, so a trade that is gone is no error.
  add(0x325, "isWatchTrade", [open, touch](Session& session, const Fields& request, State& s, bool& changed) {
    const Reply ok({tdf::I("VAL", 1)});
    if (!open()) return ok;
    Trade* t = s.Find(tdf::Int(request, "TID"));
    if (t && (t->mine || t->watched)) return ok;
    if (std::count_if(s.trades.begin(), s.trades.end(), [](const Trade& w) { return w.watched; }) >=
        static_cast<std::ptrdiff_t>(kWatchMost))
      return Reply::Error(kErrWatchListFull);
    if (!t) t = touch(session, s, tdf::Int(request, "TID"));
    if (t) t->watched = changed = true;
    return ok;
  });

  add(0x326, "isRemoveWatch", [](Session&, const Fields& request, State& s, bool& changed) {
    auto ids = IntsOf(request, "TIDL");
    if (ids.empty()) ids.push_back(tdf::Int(request, "TID"));
    for (i64 id : ids)
      if (Trade* t = s.Find(id); t && t->watched && !t->held) {
        t->watched = t->won = t->glow = false;
        t->my_bid = 0;
        changed = true;
      }
    return Reply({tdf::I("VAL", 1)});
  });

  add(0x32C, "isWatchRemoveGlow", [](Session&, const Fields& request, State& s, bool& changed) {
    for (i64 id : IntsOf(request, "PTIL"))
      if (Trade* t = s.Find(id); t && t->glow) {
        t->glow = false;
        changed = true;
      }
    return Reply({tdf::I("VAL", 1)});
  });
}

}  // namespace nhllegacy::hut
