#include "register.h"

namespace nhllegacy::hut {

void RegisterHutTournaments(Dispatcher& d, HutContext&) {
  // Comes on every visit to HUT's menu, and an empty reply is enough there (commands.md).
  d.Add(0x864, 0x394, "trnmntsUpcoming", [](Session&, const Fields&) { return Reply(); });
}

}  // namespace nhllegacy::hut
