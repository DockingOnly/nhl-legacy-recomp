#include "roster.h"

#include "game_info.h"
#include "roster_tdb.h"

namespace nhllegacy::hut {

bool PublishRoster(const u8* guest_base, std::string_view version, GameInfo& info,
                   std::string& why) {
  why.clear();
  if (!guest_base || version.empty()) {
    why = "the game has no roster version yet";
    return false;
  }
  const LiveGuestMemory memory(guest_base);
  const auto held = info.Roster();
  const bool same = held && held->version == version;
  if (same && held->overall) return true;
  // The overall tables load with the game's other resources, so a roster read before them is read
  // again once they are there.
  auto overall = ReadGuestOverall(memory);
  if (same && !overall) return true;
  auto roster = ReadGuestRoster(memory, version, why);
  if (!roster) return false;
  roster->overall = std::move(overall);
  info.SetRoster(std::move(roster));
  return true;
}

}  // namespace nhllegacy::hut
