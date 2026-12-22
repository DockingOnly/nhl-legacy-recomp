// nhllegacy - the local HUT server: Authentication (component 0x1): signing in with the console's
// profile. The XUID and gamertag are taken on trust; the XUID is the save's key.

#include <string>

#include "register.h"

namespace nhllegacy::hut {

using namespace tdf;

namespace {

constexpr i64 kLocale = 0x656E5553;  // "enUS"
constexpr const char* kSessionKey = "local-session";
// Blaze's UserSessions notifications.
constexpr u16 kUserExtendedDataUpdate = 0x1, kUserAdded = 0x2, kUserUpdated = 0x5, kUserAuthenticated = 0x8;

// Blaze::UserIdentification (3.19 adds ORIG, the originating persona's XUID).
Fields UserIdentification(const Session& session) {
  return {I("AID", kUserId),      I("ALOC", kLocale), B("EXBB", {}), I("EXID", session.xuid), I("ID", kUserId),
          S("NAME", session.gamertag), I("ORIG", session.xuid)};
}

Fields ExtendedData() {
  return {UnionUnset("ADDR"),
          S("BPS", "nhl-legacy"),
          Map("CMAP", Type::Int, Type::Int, {}),
          S("CTY", ""),
          IntList("CVAR", {}),
          Map("DMAP", Type::Int, Type::Int, {}),
          I("HWFG", 0),
          Ints("PSLM", {10}),
          Struct("QDAT", {I("DBPS", 0), I("NATT", 0), I("UBPS", 0)}),
          I("UATT", 0),
          List("ULST", Type::ObjectId, {})};
}

Reply XboxLogin(HutContext& ctx, Session& session, const Fields& request) {
  session.xuid = Int(request, "XUID");
  session.gamertag = Str(request, "GTAG");
  if (session.gamertag.empty()) session.gamertag = "Player";
  const i64 now = ctx.now();
  // Blaze::UserSessionLoginInfo: the SDK takes the local user from this notice.
  session.Notify(blaze::kUserSessions, kUserAuthenticated,
                 {I("ALOC", kLocale), I("BUID", kUserId), S("DSNM", session.gamertag), I("FRST", 0),
                  S("KEY", kSessionKey), I("LAST", now), I("LLOG", now), S("MAIL", ""), I("PID", kUserId),
                  I("UID", kUserId), I("XREF", session.xuid)});
  // Blaze::UserData.
  session.Notify(blaze::kUserSessions, kUserAdded,
                 {Struct("EDAT", ExtendedData()), I("FLGS", 3), Struct("USER", UserIdentification(session))});
  session.Notify(blaze::kUserSessions, kUserUpdated, {I("FLGS", 3), I("ID", kUserId)});
  session.Notify(blaze::kUserSessions, kUserExtendedDataUpdate,
                 {Struct("DATA", ExtendedData()), I("USID", kUserId)});
  // Blaze::Authentication::ConsoleLoginResponse. STAS 1: an active persona.
  return Fields{I("AGUP", 0),
                I("ANON", 0),
                I("NTOS", 0),
                Struct("SESS", {I("BUID", kUserId), I("FRST", 0), S("KEY", kSessionKey), I("LLOG", now),
                                S("MAIL", ""),
                                Struct("PDTL", {S("DSNM", session.gamertag), I("LAST", now), I("PID", kUserId),
                                                I("STAS", 1), I("XREF", session.xuid)}),
                                I("UID", kUserId)}),
                I("SPAM", 0),
                I("UNDR", 0)};
}

}  // namespace

void RegisterAuth(Dispatcher& d, HutContext& ctx) {
  d.Add(blaze::kAuthentication, 0xAA, "xboxLogin",
        [&ctx](Session& session, const Fields& request) { return XboxLogin(ctx, session, request); });
}

}  // namespace nhllegacy::hut
