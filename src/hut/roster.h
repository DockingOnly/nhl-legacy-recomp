// nhllegacy - the local HUT server: the roster, copied out of the game (docs/hut/roster-source.md).

#pragma once

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "common.h"

namespace nhllegacy::hut {

class GameInfo;

// The most ratings a player has: a skater's 26 (a goalie has 20), by the game's own rating ids
// (docs/hut/notes-catalog.md).
inline constexpr int kRatings = 26;
// A rating's id by its name ("speed", "gsh"), -1 when there's none.
int RatingId(bool goalie, std::string_view name);

struct RosterPlayer {
  i32 game_id = 0;
  std::string first_name, last_name;
  int position = 0;  // the roster's: 0 C, 1 LW, 2 RW, 3 D, 4 G
  bool right_handed = false;
  int jersey = 0;
  int team = -1;                       // exhibitionteams.index, -1 without one
  int birth_month = 0, birth_day = 0;  // 1-based
  std::array<int, kRatings> ratings{};  // 36-99, by rating id; [0], the stored overall, is stale

  bool Goalie() const { return position == 4; }
  bool operator==(const RosterPlayer&) const = default;
};

// A player's place on a team.
struct RosterSpot {
  int team = 0;  // exhibitionteams.index
  i32 game_id = 0;
  int jersey = 0;
  int captaincy = 0;  // 1 captain, 2 alternate
  bool dressed = false;
  u64 lines = 0;  // bit n: he plays in LINE's slot n (squad.h)

  bool operator==(const RosterSpot&) const = default;
};

struct RosterTeam {
  int index = 0;
  std::string name, abbreviation;
  int league = 0;
  bool active = false;
  // Its own home and away jersey, as stockteamjerseys.jerseyindex: a number within the team. 0 when
  // the roster has none.
  int jersey_home = 0, jersey_away = 0;

  bool operator==(const RosterTeam&) const = default;
};

// How the game makes one kind of player's overall (its worth2 tables, read from its memory: the
// numbers are EA's and never ship). Each part is a group of ratings with their weights.
struct OverallTable {
  struct Part {
    int low = 0, high = 0;  // the weighted mean that counts as nothing, and as everything
    int share = 0;          // of the overall, in percent
    std::vector<std::pair<int, int>> weights;  // rating id, weight
    bool operator==(const Part&) const = default;
  };
  std::vector<Part> parts;
  bool operator==(const OverallTable&) const = default;
};
struct OverallTables {
  OverallTable forward, defense, goalie;
  bool operator==(const OverallTables&) const = default;
};

// The tables a card needs, in host memory.
struct RosterSnapshot {
  std::string version;                // the game's own roster version string
  std::vector<RosterPlayer> players;  // by game_id, ascending: everyone a card can point at
  std::vector<RosterSpot> spots;      // team by team, in the roster's order
  std::vector<RosterTeam> teams;      // by index, ascending
  std::optional<OverallTables> overall;  // empty when the game's tables weren't there to read

  bool operator==(const RosterSnapshot&) const = default;
};

// Copies the loaded roster out of guest memory and publishes it in `info`, unless `info` already
// has this version. Called on the game's main thread, from the roster check's hook, after the
// game's own check. `guest_base` is the host address of guest address 0. False when there is no
// roster to read now (none loaded, a load is running, or a table is missing); `why` says which.
bool PublishRoster(const u8* guest_base, std::string_view version, GameInfo& info,
                   std::string& why);

}  // namespace nhllegacy::hut
