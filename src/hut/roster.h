// nhllegacy - the local HUT server: the roster, copied out of the game (docs/hut/roster-source.md).

#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "common.h"

namespace nhllegacy::hut {

class GameInfo;

// The tables a card needs, in host memory. (W3-A1 fills this in.)
struct RosterSnapshot {
  std::string version;  // the game's own roster version string
};

// Copies the loaded roster out of guest memory and publishes it in `info`, unless `info` already
// has this version. Called on the game's main thread, from the roster check's hook, after the
// game's own check. `guest_base` is the host address of guest address 0. False when there is no
// roster to read now (none loaded, a load is running, or a table is missing); `why` says which.
bool PublishRoster(const u8* guest_base, std::string_view version, GameInfo& info,
                   std::string& why);

}  // namespace nhllegacy::hut
