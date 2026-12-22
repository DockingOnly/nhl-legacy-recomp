// nhllegacy - the local HUT server: the redirector (component 0x5), which names Blaze's address.

#include <utility>

#include "register.h"

namespace nhllegacy::hut {

using namespace tdf;

void RegisterRedirector(Dispatcher& d, HutContext& ctx) {
  // Redirector::ServerInstanceInfo: an IpAddress (ServerAddress union member 0), no TLS.
  d.Add(blaze::kRedirector, 0x1, "getServerInstance", [&ctx](Session&, const Fields&) -> Reply {
    return Fields{Union("ADDR", 0,
                        Struct("VALU", {S("HOST", ctx.blaze_host), I("IP", ctx.blaze_ip),
                                        I("PORT", ctx.blaze_port)})),
                  I("SECU", 0), I("XDNS", 0)};
  });
}

}  // namespace nhllegacy::hut
