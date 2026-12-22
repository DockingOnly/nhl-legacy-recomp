#include "register.h"

namespace nhllegacy::hut {

void RegisterHutAuction(Dispatcher& d, HutContext&) {
  // Both come on every visit to HUT's menu, and an empty reply is enough there (commands.md).
  d.Add(0x864, 0x2BE, "isSearch", [](Session&, const Fields&) { return Reply(); });
  d.Add(0x864, 0x324, "isWatchList", [](Session&, const Fields&) { return Reply(); });
}

}  // namespace nhllegacy::hut
