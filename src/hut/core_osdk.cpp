// nhllegacy - the local HUT server: EA's OSDK layer: its settings (0x8C9), the dynamic messages
// (0x8CA) the online screens show and the news ticker (0x8D6).

#include <string>
#include <utility>
#include <vector>

#include "register.h"

namespace nhllegacy::hut {

using namespace tdf;

namespace {

// Only the settings the game looks up through a group and uses unchecked: the ticker's
// (sub_82F298E0 calls through a missing O_TKfilter) and the account screen's email opt-ins
// (sub_82EC4C58). It defines others itself (O_GM, O_SD, O_MAX, sub_831ED048), and a server integer
// of the same name crashes it; all the ticker's feeds (O_TF_*) run a small pool out. EA's values
// aren't in the game: all 0.
Reply FetchSettings() {
  std::vector<Fields> integers;
  for (const char* id : {"O_TKfilter", "O_TKfriend", "O_TKsport", "O_SPAMEA", "O_SPAMPART"}) {
    integers.push_back({I("DEF", 0), S("HLAB", ""), S("ID", id), S("LABL", ""), I("LOCF", 0),
                        Map("MPVL", Type::Int, Type::String, {}), I("TOGG", 0)});
  }
  return Fields{Structs("LSIN", std::move(integers)), Structs("LSST", {})};
}

// SettingGroup {ID, LSET the settings' ids, LVWS its views}.
Fields Group(const char* id, std::vector<std::string> settings = {}, std::vector<Fields> views = {}) {
  return {S("ID", id), Strings("LSET", settings), Structs("LVWS", std::move(views))};
}

Reply FetchSettingsGroups() {
  std::vector<Fields> account;  // SettingViewData
  for (const char* id : {"O_SPAMEA", "O_SPAMPART"}) {
    account.push_back({S("DEFS", "0"), S("HLAB", ""), S("ID", id), I("TOGG", 0), S("VAL", "0")});
  }
  return Fields{Structs(
      "LGRP", {Group("O_SG_TCKR", {"O_TKfilter", "O_TKfriend", "O_TKsport"}),
               Group("O_SG_USER", {"O_SPAMEA", "O_SPAMPART"},
                     {{S("ID", "UACCT"), Structs("LVDS", std::move(account))}}),
               Group("O_SG_LCKR"), Group("O_SG_NRAD"), Group("O_SG_QMSG"), Group("O_SG_SYSS")})};
}

// OsdkDynamicMessaging::MessageResponse. The game shows the first message without checking there
// is one (sub_82F00388), so there always is.
Reply GetMessages() {
  Fields message{S("DATA", ""),
                 I("FMAT", 0),
                 S("HINT", ""),
                 Strings("IMGS", {}),
                 I("MUID", 1),
                 Structs("TEXT", {{S("DATA", "Playing on a local server."), I("DURN", 10)}}),
                 S("TITL", "NHL Legacy"),
                 I("TYPE", 0)};
  return Fields{I("ENUM", 0), Structs("MSGS", {std::move(message)})};
}

}  // namespace

void RegisterOsdk(Dispatcher& d, HutContext&) {
  d.Add(blaze::kOsdkSettings, 0x1, "fetchSettings", [](Session&, const Fields&) { return FetchSettings(); });
  d.Add(blaze::kOsdkSettings, 0x2, "fetchSettingsGroups",
        [](Session&, const Fields&) { return FetchSettingsGroups(); });
  d.Add(blaze::kDynamicMessaging, 0x1, "getMessages", [](Session&, const Fields&) { return GetMessages(); });
  // ConfigResponse; EA's values aren't in the game.
  d.Add(blaze::kDynamicMessaging, 0x2, "getConfig", [](Session&, const Fields&) -> Reply {
    return Fields{I("CDRD", 10), I("CERD", 60), I("CMDI", 10), I("CMMC", 1), I("CMRI", 600)};
  });
  // The ticker asks on a timer. An empty reply is no news (run b2); after an error the game would
  // register again every 5 seconds.
  for (const auto& [command, name] : {std::pair<u16, const char*>{2, "ticker register"},
                                      {3, "ticker getMessages"}, {4, "ticker updateFilters"}}) {
    d.Add(blaze::kTicker, command, name, [](Session&, const Fields&) { return Reply(); });
  }
}

}  // namespace nhllegacy::hut
