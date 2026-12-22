#include "catalog.h"

#include <algorithm>

#include "roster.h"

namespace nhllegacy::hut {

const CatalogCard* Catalog::Find(i32 dbid) const {
  const auto it = std::lower_bound(cards.begin(), cards.end(), dbid,
                                   [](const CatalogCard& c, i32 id) { return c.dbid < id; });
  return it != cards.end() && it->dbid == dbid ? &*it : nullptr;
}

const CatalogTeam* Catalog::Team(int index) const {
  for (const CatalogTeam& t : teams)
    if (t.index == index) return &t;
  return nullptr;
}

std::shared_ptr<const Catalog> BuildCatalog(const RosterSnapshot& roster, const Recipe&) {
  auto catalog = std::make_shared<Catalog>();
  catalog->roster_version = roster.version;
  return catalog;
}

const CatalogCard* FindPerson(const Catalog& catalog, const Card& card) {
  for (const CatalogCard& c : catalog.cards)
    if (card.strings.size() >= 2 && c.first_name == card.strings[0] && c.last_name == card.strings[1] &&
        c.birth_month == card.birth_month && c.birth_day == card.birth_day)
      return &c;
  return nullptr;
}

Card MakeCard(const CatalogCard& from, const Recipe& recipe, i64 issued) {
  Card c;
  c.dbid = from.dbid;
  c.sub = c.position = from.position;
  c.rating = from.rating;
  c.level = from.level;
  c.rare = from.rare;
  c.team = c.original_team = from.team;
  c.jersey = from.jersey;
  c.captaincy = from.captaincy;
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
