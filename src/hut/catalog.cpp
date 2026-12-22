#include "catalog.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <tuple>
#include <unordered_map>

#include "catalog_person.h"
#include "catalog_rating.h"
#include "roster.h"

namespace nhllegacy::hut {

namespace {

constexpr int kNhlClubs = 30;  // exhibitionteams rows 0-29; 30 and 31 are the All-Star teams

// A price that grows by a factor for each point of rating, tier by tier.
struct PriceRule {
  const char* start;   // the price at the tier's first rating
  const char* growth;  // the factor for each point over it
  const char* rare;    // the factor for a rare card
  const char* step;    // prices are multiples of it
  std::array<double, 3> starts, growths;
  double rare_factor;
  int step_size;
};
const PriceRule kQuickSell = {"cards.quick_sell.start",       "cards.quick_sell.growth",
                              "cards.quick_sell.rare",        "cards.quick_sell.step",
                              {20, 50, 140},                  {1.01, 1.03, 1.10},
                              1.5,                            1};
const PriceRule kMarket = {"cards.market.start", "cards.market.growth", "cards.market.rare",
                           "cards.market.step",  {45, 110, 330},        {1.01, 1.04, 1.15},
                           1.25,                 10};

int Price(const PriceRule& rule, int rating, bool rare, const Recipe& recipe, int most) {
  static constexpr int kFirstRating[] = {50, 65, 75};  // bronze under 50 is worth what 50 is
  const int tier = CardLevel(rating) - 1;
  const auto three = [&](const char* key, const std::array<double, 3>& fallback) {
    const auto v = recipe.Nums(key, {});
    return v.size() == 3 ? v[tier] : fallback[tier];
  };
  double price = three(rule.start, rule.starts) *
                 std::pow(three(rule.growth, rule.growths), std::max(0, rating - kFirstRating[tier]));
  if (rare) price *= recipe.Num(rule.rare, rule.rare_factor);
  const double step = static_cast<double>(std::max<i64>(1, recipe.Int(rule.step, rule.step_size)));
  price = std::round(price / step) * step;
  if (!(price > 0)) return 0;  // not a number, too
  return static_cast<int>(std::min(price, static_cast<double>(most)));
}

// The best of each tier are rare: the shares come from the recipe.
void MarkRare(std::vector<CatalogCard>& cards, const Recipe& recipe) {
  const std::vector<double> shares = recipe.Nums("cards.rare_share", {0.10, 0.15, 0.20});
  std::array<std::vector<CatalogCard*>, 3> tiers;
  for (CatalogCard& c : cards) tiers[c.level - 1].push_back(&c);
  for (std::size_t t = 0; t < tiers.size() && t < shares.size(); ++t) {
    const auto rank = [](const CatalogCard* c) {
      return std::tuple(-c->rating, -std::accumulate(c->attributes.begin(), c->attributes.end(), 0),
                        c->dbid);
    };
    std::sort(tiers[t].begin(), tiers[t].end(),
              [&](const CatalogCard* a, const CatalogCard* b) { return rank(a) < rank(b); });
    const double share = shares[t] > 0 ? std::min(shares[t], 1.0) : 0.0;
    const auto count = static_cast<std::size_t>(std::llround(share * static_cast<double>(tiers[t].size())));
    for (std::size_t k = 0; k < count; ++k) tiers[t][k]->rare = true;
  }
}

// The club's dressed players in the lines the roster has them in, or lines of our own when its
// roster isn't a full one. False when it can't make a squad at all.
bool FillOpponent(CatalogOpponent& o, const std::vector<const RosterSpot*>& spots,
                  const Catalog& catalog, const Recipe& recipe) {
  const auto place = [&](i32 game_id) {
    const CatalogCard* c = catalog.Find(game_id);
    return c ? static_cast<int>(c - catalog.cards.data()) : -1;
  };
  // The game takes the first 18 for skaters and the last two for goalies, and turns the team down
  // when they aren't (docs/hut/slice.md, run b2). BuildSquad's order is the same.
  std::vector<const RosterSpot*> order;
  for (const bool goalies : {false, true}) {
    const std::size_t most = goalies ? kSquadDressed : kSquadDressed - 2;
    for (const RosterSpot* s : spots) {
      const int at = place(s->game_id);
      if (s->dressed && at >= 0 && order.size() < most &&
          (catalog.cards[at].position == kGoalie) == goalies)
        order.push_back(s);
    }
    if (order.size() != most) order.clear();
  }
  std::vector<Card> cards;
  Squad squad;
  for (const RosterSpot* s : order) {
    const int at = place(s->game_id);
    o.cards.push_back(at);
    cards.push_back(MakeCard(catalog.cards[at], recipe, 0));
    for (int slot = 0; slot < kSquadLines; ++slot)
      if (s->lines >> slot & 1 && squad.lines[slot] == kNoCard)
        squad.lines[slot] = static_cast<i64>(cards.size()) - 1;
  }
  const auto full = [](const Squad& s) {
    return std::find(s.lines.begin(), s.lines.end(), kNoCard) == s.lines.end();
  };
  if (cards.size() == kSquadDressed && full(squad)) {
    std::vector<const Card*> dressed;
    for (const Card& c : cards) dressed.push_back(&c);
    RateSquad(squad, dressed);
  } else {
    // Everyone the club has, by position; cids are places in the catalog.
    cards.clear();
    o.cards.clear();
    for (const RosterSpot* s : spots) {
      const int at = place(s->game_id);
      if (at < 0) continue;
      cards.push_back(MakeCard(catalog.cards[at], recipe, 0));
      cards.back().cid = at + 1;
    }
    squad = BuildSquad(cards);
    if (!full(squad)) return false;
    for (int k = 0; k < kSquadDressed; ++k) o.cards.push_back(static_cast<int>(squad.players[k] - 1));
  }
  for (int k = 0; k < kSquadPlayers; ++k) squad.players[k] = k < kSquadDressed ? k + 1 : 0;
  squad.id = o.team + 1;
  squad.name = o.name;
  o.squad = std::move(squad);
  return true;
}

}  // namespace

const CatalogCard* Catalog::Find(i32 dbid) const {
  const auto it = std::lower_bound(cards.begin(), cards.end(), dbid,
                                   [](const CatalogCard& c, i32 id) { return c.dbid < id; });
  return it != cards.end() && it->dbid == dbid ? &*it : nullptr;
}

bool IsNhlClub(int team, int league) { return team >= 0 && team < kNhlClubs && league == 0; }

const CatalogTeam* Catalog::Team(int index) const {
  for (const CatalogTeam& t : teams)
    if (t.index == index) return &t;
  return nullptr;
}

int QuickSellPrice(int rating, bool rare, const Recipe& recipe) {
  return Price(kQuickSell, rating, rare, recipe, 0xFFFF);  // PRIC has 16 bits
}

int MarketPrice(int rating, bool rare, const Recipe& recipe) {
  return Price(kMarket, rating, rare, recipe, 100'000'000);
}

std::shared_ptr<const Catalog> BuildCatalog(const RosterSnapshot& roster, const Recipe& recipe) {
  auto catalog = std::make_shared<Catalog>();
  catalog->roster_version = roster.version;
  catalog->game_overall = roster.overall.has_value();

  std::unordered_map<int, const RosterTeam*> teams;
  for (const RosterTeam& t : roster.teams) {
    if (!t.active || !teams.try_emplace(t.index, &t).second) continue;
    catalog->teams.push_back(
        {t.index, t.name, t.abbreviation, t.league, t.jersey_home, t.jersey_away});
  }

  // Where each player plays: his NHL club when he has one, else the team his own row names. The
  // roster also has him on national and All-Star teams, which aren't his team.
  std::unordered_map<i32, const RosterSpot*> club;
  std::unordered_map<int, std::vector<const RosterSpot*>> spots;
  for (const RosterSpot& s : roster.spots) {
    const auto team = teams.find(s.team);
    if (team == teams.end() || !IsNhlClub(team->second->index, team->second->league)) continue;
    club.try_emplace(s.game_id, &s);
    spots[s.team].push_back(&s);
  }
  std::unordered_map<i32, const RosterSpot*> elsewhere;
  std::unordered_map<i32, int> own_team;
  for (const RosterPlayer& p : roster.players) own_team.emplace(p.game_id, p.team);
  for (const RosterSpot& s : roster.spots)
    if (const auto own = own_team.find(s.game_id); own != own_team.end() && own->second == s.team)
      elsewhere.try_emplace(s.game_id, &s);

  const AttributeRule attributes(recipe);
  catalog->cards.reserve(roster.players.size());
  for (const RosterPlayer& p : roster.players) {
    CatalogCard c;
    c.dbid = p.game_id;
    c.position = p.Goalie()        ? kGoalie
                 : p.position == 3 ? (p.right_handed ? kRightDefense : kLeftDefense)
                                   : p.position;
    c.attributes = attributes(p);
    c.rating = roster.overall ? GameOverall(p, *roster.overall) : StandInOverall(c.attributes);
    c.level = CardLevel(c.rating);
    const RosterSpot* spot = nullptr;
    if (const auto it = club.find(p.game_id); it != club.end()) spot = it->second;
    else if (const auto at = elsewhere.find(p.game_id); at != elsewhere.end()) spot = at->second;
    const auto team = teams.find(spot ? spot->team : p.team);
    c.team = team == teams.end() ? kNoTeam : team->second->index;
    c.league = team == teams.end() ? -1 : team->second->league;
    c.jersey = spot ? spot->jersey : p.jersey;
    c.captaincy = spot ? spot->captaincy : 0;
    c.first_name = p.first_name;
    c.last_name = p.last_name;
    c.birth_month = p.birth_month;
    c.birth_day = p.birth_day;
    catalog->cards.push_back(std::move(c));
  }
  MarkRare(catalog->cards, recipe);
  for (CatalogCard& c : catalog->cards) {
    c.quick_sell = QuickSellPrice(c.rating, c.rare, recipe);
    c.market_price = MarketPrice(c.rating, c.rare, recipe);
  }
  IndexPeople(*catalog);

  for (const CatalogTeam& t : catalog->teams) {
    const auto its = spots.find(t.index);
    if (its == spots.end()) continue;
    CatalogOpponent o;
    o.team = t.index;
    o.name = t.name;
    o.abbreviation = t.abbreviation;
    o.jersey_home = t.jersey_home;
    o.jersey_away = t.jersey_away;
    if (FillOpponent(o, its->second, *catalog, recipe)) catalog->opponents.push_back(std::move(o));
  }
  return catalog;
}

Card MakeCard(const CatalogCard& from, const Recipe& recipe, i64 issued) {
  Card c;
  c.dbid = from.dbid;
  c.sub = c.position = c.roster_position = from.position;
  c.rating = from.rating;
  c.level = from.level;
  c.rare = from.rare;
  c.team = c.original_team = from.team;
  c.jersey = c.roster_jersey = from.jersey;
  c.captaincy = c.roster_captaincy = from.captaincy;
  c.contract = static_cast<int>(recipe.Int("cards.contract_games", 20));
  c.career = static_cast<int>(recipe.Int("cards.career_games", 500));
  c.price = from.quick_sell;
  c.issued = issued;
  c.attributes = from.attributes;
  c.strings = {from.first_name, from.last_name};
  c.birth_month = from.birth_month;
  c.birth_day = from.birth_day;
  return c;
}

}  // namespace nhllegacy::hut
