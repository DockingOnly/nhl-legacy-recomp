// nhllegacy - the local HUT server: the card catalog, built on the player's PC from the roster the
// game has loaded (roster.h) and the recipe. Nothing of it ships.

#pragma once

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "cards.h"
#include "common.h"
#include "recipe.h"
#include "squad.h"

namespace nhllegacy::hut {

struct RosterSnapshot;  // roster.h

struct CatalogCard {
  i32 dbid = 0;  // the player's game_id
  int position = 0;  // Position (the roster's D split into LD and RD)
  int rating = 0;
  int level = 1;  // CardLevel(rating)
  bool rare = false;
  int team = 0;    // exhibitionteams.index
  int league = 0;  // that team's league (0 the NHL)
  int jersey = 0;
  int captaincy = 0;
  std::string first_name, last_name;
  int birth_month = 0, birth_day = 0;  // 1-based; the person check
  std::array<int, 5> attributes{};
  int quick_sell = 0;    // coins for discarding it
  int market_price = 0;  // coins on a simulated market
};

struct CatalogTeam {
  int index = 0;  // exhibitionteams.index
  std::string name, abbreviation;
  int league = 0;
};

// A CPU opponent: an NHL team's own lines as a squad. `cards` are the 20 dressed; the squad's
// `players` are 1-based places in `cards` (hut_squads.cpp gives them real card ids).
struct CatalogOpponent {
  int team = 0;  // exhibitionteams.index
  std::string name, abbreviation;
  std::vector<int> cards;  // indexes into Catalog::cards
  Squad squad;             // id 1-255, unique in the catalog
};

struct Catalog {
  std::string roster_version;
  std::vector<CatalogCard> cards;  // by dbid, ascending
  std::vector<CatalogTeam> teams;
  std::vector<CatalogOpponent> opponents;

  const CatalogCard* Find(i32 dbid) const;
  const CatalogTeam* Team(int index) const;
};

// The catalog for a roster; the same input always makes the same catalog.
std::shared_ptr<const Catalog> BuildCatalog(const RosterSnapshot& roster, const Recipe& recipe);

// The catalog's card for a person: the same name and birth month and day, whatever his game_id is
// in this roster. Null when he isn't in it.
const CatalogCard* FindPerson(const Catalog& catalog, const Card& card);

// A new card (no cid yet) of a catalog player, with a full contract and career from the recipe.
Card MakeCard(const CatalogCard& from, const Recipe& recipe, i64 issued);

}  // namespace nhllegacy::hut
