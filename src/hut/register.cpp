#include "register.h"

namespace nhllegacy::hut {

void RegisterAll(Dispatcher& d, HutContext& ctx) {
  RegisterRedirector(d, ctx);
  RegisterUtil(d, ctx);
  RegisterAuth(d, ctx);
  RegisterOsdk(d, ctx);
  RegisterHutSession(d, ctx);
  RegisterHutSquads(d, ctx);
  RegisterHutCards(d, ctx);
  RegisterHutRewards(d, ctx);
  RegisterHutPacks(d, ctx);
  RegisterHutNewPlayer(d, ctx);
  RegisterHutTournaments(d, ctx);
  RegisterHutAuction(d, ctx);
  RegisterUnserved(d, ctx);
}

}  // namespace nhllegacy::hut
