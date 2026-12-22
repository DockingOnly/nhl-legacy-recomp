// nhllegacy - the local HUT server: the numbers on a card, from the roster's ratings.

#pragma once

#include <array>

#include "recipe.h"
#include "roster.h"

namespace nhllegacy::hut {

// The game's own overall, 36-99, from its tables (sub_82A61210 and its callers).
int GameOverall(const RosterPlayer& player, const OverallTables& tables);

// ATTR in the order the card screens name them: a skater's Skating, Shooting, Hands, Checking and
// Defense; a goalie's High, Low, Quickness, Positioning and Rebound Control. Each is the mean of a
// few ratings, which the recipe names (cards.attributes).
class AttributeRule {
 public:
  explicit AttributeRule(const Recipe& recipe);
  std::array<int, 5> operator()(const RosterPlayer& player) const;

 private:
  std::array<std::array<std::vector<int>, 5>, 2> ratings_;  // skater, goalie: rating ids
};

// The overall when the game's tables can't be read, from the mean of the five: our own fit.
int StandInOverall(const std::array<int, 5>& attributes);

}  // namespace nhllegacy::hut
