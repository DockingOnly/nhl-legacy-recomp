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

// TMID of a player with no team. No exhibitionteams row has it, so the game shows its own blank
// logo (sub_82F727C0's default) and no team name.
inline constexpr int kNoTeam = 255;

struct CatalogCard {
  i32 dbid = 0;  // the player's game_id
  int position = 0;  // Position (the roster's D split into LD and RD)
  int rating = 0;
  int level = 1;  // CardLevel(rating)
  bool rare = false;
  int team = 0;    // exhibitionteams.index, or kNoTeam
  int league = 0;  // that team's league (0 the NHL), -1 without a team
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
  int jersey_home = 0, jersey_away = 0;  // the team's own pick (roster.h), 0 without one
};

// One of the NHL's 30 clubs. Its All-Star teams are in league 0 too, and aren't.
bool IsNhlClub(int team, int league);

// A CPU opponent: an NHL team's own lines as a squad. `cards` are the 20 dressed, the two goalies
// last (the game goes by the place); the squad's
// `players` are 1-based places in `cards` (hut_squads.cpp gives them real card ids).
struct CatalogOpponent {
  int team = 0;  // exhibitionteams.index
  std::string name, abbreviation;
  std::vector<int> cards;  // indexes into Catalog::cards
  Squad squad;             // id 1-127 (a signed 8 bits in the game), unique in the catalog
  int jersey_home = 0, jersey_away = 0;  // the team's: SquadLoad's JEHA and JEAA
};

struct Catalog {
  std::string roster_version;
  std::vector<CatalogCard> cards;  // by dbid, ascending
  std::vector<CatalogTeam> teams;
  std::vector<CatalogOpponent> opponents;
  bool game_overall = false;  // the ratings are the game's own overall, not our stand-in
  std::vector<int> by_person;  // indexes into cards, in FindPerson's order; empty = not made

  const CatalogCard* Find(i32 dbid) const;
  const CatalogTeam* Team(int index) const;
};

// The catalog for a roster; the same input always makes the same catalog.
std::shared_ptr<const Catalog> BuildCatalog(const RosterSnapshot& roster, const Recipe& recipe);

// The catalog's card for a person: the same name and birth month and day, whatever his game_id is
// in this roster. Capitals, accents and punctuation don't count, and a first name may be written
// another way (Alex, Alexander) when the game_id is the same. Null when he isn't in it, and when
// two people fit equally well: then the card waits rather than turn into someone else.
const CatalogCard* FindPerson(const Catalog& catalog, const Card& card);

// What a card is worth: quick sell and the simulated market, from the recipe.
int QuickSellPrice(int rating, bool rare, const Recipe& recipe);
int MarketPrice(int rating, bool rare, const Recipe& recipe);

// A new card (no cid yet) of a catalog player, with a full contract and career from the recipe.
Card MakeCard(const CatalogCard& from, const Recipe& recipe, i64 issued);

}  // namespace nhllegacy::hut
