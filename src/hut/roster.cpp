#include "roster.h"

#include "game_info.h"

namespace nhllegacy::hut {

bool PublishRoster(const u8*, std::string_view, GameInfo&, std::string& why) {
  why = "the roster reader isn't written yet";
  return false;
}

}  // namespace nhllegacy::hut
