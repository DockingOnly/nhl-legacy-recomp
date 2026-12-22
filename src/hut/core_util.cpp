// nhllegacy - the local HUT server: Util (component 0x9): the login's first questions, the config
// sections, and the player's user settings.

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "register.h"

namespace nhllegacy::hut {

using namespace tdf;

namespace {

constexpr i64 kLocale = 0x656E5553;  // "enUS"
constexpr i64 kTitleId = 0x45410805;

// What the disc's files have, for a game that asks before its own checks have published theirs.
constexpr const char* kDiscRosterVersion = "34MbVi3Cn22f0H2Y7K2fSUql4BtuKH2v7P3A2uNP5t48SYOI1S1Tv3";
constexpr std::pair<int, u64> kDiscTunerCrcs[] = {{1, 16906773452154923379u}, {4, 2011949121255525806u}};

// What a user setting reads as until the game saves one: "never show the first-time screens again"
// is off, as in the Python server.
const std::map<std::string, std::string>& DefaultUserSettings() {
  static const std::map<std::string, std::string> defaults{{"FirstTimeFlag", "0"}};
  return defaults;
}

// The player's user settings over the defaults.
std::map<std::string, std::string> UserSettings(HutContext& ctx, const Session& session) {
  std::map<std::string, std::string> settings = ctx.Player(session).settings;
  settings.insert(DefaultUserSettings().begin(), DefaultUserSettings().end());
  return settings;
}

Field TextMap(Tag tag, const std::map<std::string, std::string>& values) {
  std::vector<std::pair<Value, Value>> entries;
  for (const auto& [key, value] : values) entries.emplace_back(key, value);
  return Map(tag, Type::String, Type::String, std::move(entries));
}

// The config section the game names in CFID. OSDK compares the roster's version and the tuner
// files' CRCs with its own and offers a download on a mismatch, so it gets back its own.
std::map<std::string, std::string> ConfigSection(const HutContext& ctx, const std::string& name) {
  if (name == "OSDK_ROSTER") {
    const std::string version = ctx.game.RosterVersion();
    return {{"CRC", version.empty() ? kDiscRosterVersion : version}};
  }
  if (name == "OSDK_CUSTOM_DATA") {
    std::map<int, u64> crcs(std::begin(kDiscTunerCrcs), std::end(kDiscTunerCrcs));
    // 0 is a slot without a file (2 and 3 on the disc): nothing to compare.
    for (const auto& [slot, crc] : ctx.game.TunerCrcs()) {
      if (crc) crcs[slot] = crc;
    }
    std::map<std::string, std::string> values;
    for (const auto& [slot, crc] : crcs) {
      values["OSDK_CUSTOMDATAFILE_CRC_" + std::to_string(slot)] = std::to_string(crc);
    }
    return values;
  }
  return {};
}

Reply PreAuth() {
  std::vector<i64> components;
  for (u32 c = 0; c <= 0xFFFF; ++c) {
    if (blaze::IsKnownComponent(static_cast<u16>(c))) components.push_back(c);
  }
  // No QoS sites (LTPS): one makes the login wait 30 s.
  return Fields{S("ASRC", "303107"),
                Ints("CIDS", components),
                Struct("CONF", {TextMap("CONF", {})}),
                S("INST", "nhl-2016-xbl2"),
                S("NASP", "cem_ea_id"),
                S("PILD", ""),
                S("PLAT", "xbl2"),
                Struct("QOSS", {Struct("BWPS", {S("PSA", ""), I("PSP", 0), S("SNA", "")}), I("LNP", 10),
                                Map("LTPS", Type::String, Type::Struct, {}), I("SVID", kTitleId)}),
                S("RSRC", "303107"),
                S("SVER", "Blaze 3.19.09 (NHL Legacy local)")};
}

Reply PostAuth() {
  return Fields{Struct("PSS", {S("ADRS", ""), B("CSIG", {}), Strings("OIDS", {}), S("PJID", ""), I("PORT", 0),
                               I("RPRT", 0), I("TIID", 0)}),
                Struct("TELE", {S("ADRS", ""), I("ANON", 0), S("DISA", ""), S("FILT", ""), I("LOC", kLocale),
                                S("NOOK", ""), I("PORT", 0), I("SDLY", 0), S("SESS", ""), S("SKEY", ""),
                                I("SPCT", 0)}),
                Struct("TICK", {S("ADRS", ""), I("PORT", 0), S("SKEY", "")}),
                Struct("UROP", {I("TMOP", 0)})};
}

}  // namespace

void RegisterUtil(Dispatcher& d, HutContext& ctx) {
  d.Add(blaze::kUtil, 0x1, "fetchClientConfig", [&ctx](Session&, const Fields& request) -> Reply {
    return Fields{TextMap("CONF", ConfigSection(ctx, Str(request, "CFID")))};
  });
  d.Add(blaze::kUtil, 0x2, "ping",
        [&ctx](Session&, const Fields&) -> Reply { return Fields{I("STIM", ctx.now())}; });
  d.Add(blaze::kUtil, 0x7, "preAuth", [](Session&, const Fields&) { return PreAuth(); });
  d.Add(blaze::kUtil, 0x8, "postAuth", [](Session&, const Fields&) { return PostAuth(); });
  d.Add(blaze::kUtil, 0xA, "userSettingsLoad", [&ctx](Session& session, const Fields& request) -> Reply {
    const std::string key = Str(request, "KEY");
    const auto settings = UserSettings(ctx, session);
    const auto it = settings.find(key);
    return Fields{S("DATA", it == settings.end() ? "" : it->second), S("KEY", key)};
  });
  d.Add(blaze::kUtil, 0xB, "userSettingsSave", [&ctx](Session& session, const Fields& request) -> Reply {
    ctx.Player(session).settings[Str(request, "KEY")] = Str(request, "DATA");
    ctx.Commit(session);
    return Fields{};
  });
  d.Add(blaze::kUtil, 0xC, "userSettingsLoadAll", [&ctx](Session& session, const Fields&) -> Reply {
    return Fields{TextMap("SMAP", UserSettings(ctx, session))};
  });
}

}  // namespace nhllegacy::hut
