#include "catalog_rating.h"

#include <algorithm>
#include <initializer_list>

namespace nhllegacy::hut {

namespace {

constexpr int kLowest = 36, kHighest = 99;  // the client clamps ATTR to these too

int RoundedMean(int sum, int count) { return (2 * sum + count) / (2 * count); }

}  // namespace

int GameOverall(const RosterPlayer& player, const OverallTables& tables) {
  const OverallTable& table = player.Goalie()        ? tables.goalie
                              : player.position == 3 ? tables.defense
                                                     : tables.forward;
  i64 sum = 0;
  for (const OverallTable::Part& part : table.parts) {
    i64 weights = 0, total = 0;
    for (const auto& [id, weight] : part.weights) {
      weights += weight;
      total += i64{weight} * player.ratings[id];
    }
    const i64 low = part.low * weights, high = part.high * weights;
    const i64 range = high > low ? high - low : 1;
    sum += part.share *
           std::clamp<i64>((std::clamp(total, low, high) - low) * 1000 / range, 0, 999);
  }
  return static_cast<int>(std::clamp<i64>(sum / 100 / 10, kLowest, kHighest));
}

AttributeRule::AttributeRule(const Recipe& recipe) {
  struct Default {
    const char* key;
    std::initializer_list<const char*> ratings;
  };
  static const Default kDefaults[2][5] = {
      {{"cards.attributes.skating", {"speed", "acceleration", "agility", "balance"}},
       {"cards.attributes.shooting",
        {"wristaccuracy", "wristshotpower", "slapaccuracy", "slapshotpower"}},
       {"cards.attributes.hands", {"passing", "puckcontrol", "deking", "handeye"}},
       {"cards.attributes.checking", {"bodychecking", "strength"}},
       {"cards.attributes.defense", {"defawareness", "stickchecking", "shotblocking"}}},
      {{"cards.attributes.high", {"gsh", "ssh"}},
       {"cards.attributes.low", {"gsl", "ssl", "5hole"}},
       {"cards.attributes.quickness", {"agility", "speed", "shotrecover"}},
       {"cards.attributes.positioning", {"positioning", "breakaway", "vision"}},
       {"cards.attributes.rebound_control", {"reboundcontrol"}}}};
  for (int goalie = 0; goalie < 2; ++goalie) {
    for (int k = 0; k < 5; ++k) {
      const Default& d = kDefaults[goalie][k];
      std::vector<int>& ids = ratings_[goalie][k];
      const auto add = [&](std::string_view name) {
        if (const int id = RatingId(goalie, name); id >= 0) ids.push_back(id);
      };
      for (const std::string& name : recipe.Strs(d.key, {})) add(name);
      if (ids.empty())
        for (const char* name : d.ratings) add(name);
    }
  }
}

std::array<int, 5> AttributeRule::operator()(const RosterPlayer& player) const {
  std::array<int, 5> out{};
  for (int k = 0; k < 5; ++k) {
    int sum = 0;
    const std::vector<int>& ids = ratings_[player.Goalie()][k];
    for (const int id : ids) sum += player.ratings[id];
    out[k] = std::clamp(RoundedMean(sum, static_cast<int>(ids.size())), kLowest, kHighest);
  }
  return out;
}

int StandInOverall(const std::array<int, 5>& attributes) {
  int sum = 0;
  for (const int a : attributes) sum += a;
  // 1.75 times the mean, less 66: the mean itself spreads far less than the game's overall does.
  // Within 1.4 of it on average over the disc's players, and in the same tier for 9 in 10.
  return std::clamp((7 * sum - 20 * 66 + 10) / 20, kLowest, kHighest);
}

}  // namespace nhllegacy::hut
