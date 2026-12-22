// nhllegacy - ReXGlue Recompiled Project
//
// Keeps the menus' other online items off EA's servers while Hockey Ultimate Team is on.
//
// With --nhllegacy.hut the player really is signed in (nhllegacy_online.cpp), to a server that
// only knows HUT. Every other online item would go on into matchmaking, clubs and leaderboards
// that nobody answers. Here they get what they get with HUT off: the game's own "You must be
// signed in to Xbox Live and the EA servers..." popup. The sign-in and the connection stay as they
// are. How all this was read: docs/hut/notes-gate.md.
//
// Every online item, HUT too, asks for a login first, through one native: StartLogin. It is only
// told the controller, not the item. But the menu script traces what it does, in the retail game
// too, and the trace's text says which item was picked. So:
//   1. sub_825AEF38 (the trace's print callback) notes a pick, and whether it enters HUT. The game
//      replaces it with an empty function while starting; sub_82486E28 (the trace) puts it back;
//   2. sub_83273F90 (StartLogin) lets HUT's login through, and answers any other with the failure
//      event the game raises itself when nobody is signed in;
//   3. sub_83269A98 (IsAnyPassivelyLoggedIntoEA) says no to Offer Code Entry, once a pick: that
//      item skips StartLogin when the player is signed in already.
// The main menu's own EA login goes through other natives and isn't touched.
//
// --nhllegacy.net_log logs each one with "[net] gate:".

#include "generated/default/nhllegacy_funcs.h"

#include <mutex>
#include <string>
#include <string_view>
#include <utility>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include "nhllegacy_hut.h"
#include "nhllegacy_settings.h"

namespace {

using nhllegacy::HutOn;

constexpr u32 kTraceFormat = 0x8232FA64;        // "AptTrace: %s", the format of a script's trace
constexpr u32 kTracePrinter = 0x83D95460;       // the script engine's print callback for a trace
constexpr u32 kPrintTrace = 0x825AEF38;         // the callback hooked below
constexpr u32 kEventLoginFailure = 0x82181238;  // "EVENT_LOGIN_FAILURE"

// What the game's own failure (sub_832C10B8) sends when nobody is signed in: the reason, '0' for a
// message that is a text id, the message. "PLATFORM" and "CONNECT" would also make the script tell
// the online session that the login failed; "CANCELLED" shows the same popup and tells nobody.
constexpr std::string_view kNotSignedIn = "CANCELLED|0|OSDK_SIGNIN_REQUIRED";

// The main menu's script, on every pick: "...screenName=<item>, menuAction=...".
constexpr std::string_view kMenuPick = "main menu callback: screenName=";
constexpr std::string_view kHutItem = "TXT_HUT";  // PLAY's and FEATURED's
constexpr std::string_view kOfferCodeItem = "TXT_FIRST_PARTY_CODE_REDEMPTION";

// HUT's other ways in. Each traces this right before it asks for the login.
constexpr std::string_view kHutAfterRosterReset = "mainMenuItems::enterCardsModeRosterReset()";
constexpr std::string_view kHutFromRedeemCoins = "[PuckRedemptionScreen] enterHUT()";
constexpr std::string_view kHutFromNews = "::_EnterHutLink screenId = ";

struct Pick {
  std::string item;         // the main menu's last, for the log
  bool enters_hut = false;  // the next login is HUT's
  bool offer_code = false;  // Offer Code Entry hasn't asked about the sign-in yet
};
std::mutex g_mutex;
Pick g_pick;

bool NetLog() {
  static const bool on = nhllegacy::GetSettings().net_log.Get();
  return on;
}

// A "[net]" line, with --nhllegacy.net_log only.
#define NET_LOG(...)                                 \
  do {                                               \
    if (NetLog()) REXLOG_INFO("[net] " __VA_ARGS__); \
  } while (0)

// Long enough for every text above with its class name or item.
struct TraceText {
  char chars[160];
  size_t size = 0;
  std::string_view view() const { return {chars, size}; }
};

TraceText ReadTrace(u8* base, u32 address) {
  TraceText t;
  while (t.size < sizeof t.chars) {
    const char c = static_cast<char>(REX_LOAD_U8(address + static_cast<u32>(t.size)));
    if (!c) break;
    t.chars[t.size++] = c;
  }
  return t;
}

void NoteTrace(std::string_view text) {
  if (text.starts_with(kMenuPick)) {
    text.remove_prefix(kMenuPick.size());
    const std::string_view item = text.substr(0, text.find(','));
    // A new pick forgets the last one: a HUT entry that never got to its login doesn't let the
    // next item through.
    std::lock_guard lock(g_mutex);
    g_pick = {std::string(item), item == kHutItem, item == kOfferCodeItem};
  } else if (text == kHutAfterRosterReset || text == kHutFromRedeemCoins ||
             text.find(kHutFromNews) != std::string_view::npos) {
    std::lock_guard lock(g_mutex);
    g_pick.enters_hut = true;
  }
}

// Queues the login failure for the script, as the game's own does: sub_832972F0(adaptor, event,
// text, -1) copies both texts, and the script gets them later. Its first argument is not the login
// adaptor but the object the adaptor holds at +4 (its vtable's +0x14, sub_82E68648, returns that,
// and sub_832C10B8 passes it on). The text goes on the guest stack, in a frame below the caller's
// (back chain at 0, like a stwu).
void RaiseNotSignedIn(PPCContext& ctx, u8* base, u32 login_adaptor) {
  const u32 adaptor = login_adaptor ? REX_LOAD_U32(login_adaptor + 4) : 0;
  if (!adaptor) return;
  constexpr u32 kFrame = 0x100, kText = 0x80;
  const u32 sp = ctx.r1.u32;
  const u32 frame = sp - kFrame;
  REX_STORE_U32(frame, sp);
  for (u32 i = 0; i < kNotSignedIn.size(); ++i) {
    REX_STORE_U8(frame + kText + i, static_cast<u8>(kNotSignedIn[i]));
  }
  REX_STORE_U8(frame + kText + static_cast<u32>(kNotSignedIn.size()), 0);
  ctx.r1.u32 = frame;
  ctx.r3.u64 = adaptor;
  ctx.r4.u64 = kEventLoginFailure;
  ctx.r5.u64 = frame + kText;
  ctx.r6.s64 = -1;
  sub_832972F0(ctx, base);
  ctx.r1.u32 = sp;
}

}  // namespace

// A script's trace: makes the text, then calls the print callback. sub_825AE8C8 sets the callback to
// sub_825AEF38, but sub_829862B0 replaces it with an empty function (833FBEA0) during startup.
REX_HOOK_RAW(sub_82486E28) {
  if (HutOn()) REX_STORE_U32(kTracePrinter, kPrintTrace);
  __imp__sub_82486E28(ctx, base);
}

// The print callback (format, text). A trace is only read here: like the empty function, it prints
// nothing.
REX_HOOK_RAW(sub_825AEF38) {
  if (HutOn() && ctx.r3.u32 == kTraceFormat && ctx.r4.u32) {
    NoteTrace(ReadTrace(base, ctx.r4.u32).view());
    return;
  }
  __imp__sub_825AEF38(ctx, base);
}

// StartLogin(adaptor, controller): the script's login, on the way into any online item.
REX_HOOK_RAW(sub_83273F90) {
  if (!HutOn()) return __imp__sub_83273F90(ctx, base);
  std::string item;
  bool hut;
  {
    std::lock_guard lock(g_mutex);
    hut = std::exchange(g_pick.enters_hut, false);
    item = g_pick.item;
  }
  if (hut) {
    NET_LOG("gate: HUT's login goes on (last main menu item {})", item);
    return __imp__sub_83273F90(ctx, base);
  }
  NET_LOG("gate: login refused, \"must be signed in\" (last main menu item {})", item);
  RaiseNotSignedIn(ctx, base, ctx.r3.u32);
}

// IsAnyPassivelyLoggedIntoEA(), a script native: returns the script's true or false object.
REX_HOOK_RAW(sub_83269A98) {
  if (!HutOn()) return __imp__sub_83269A98(ctx, base);
  bool offer_code;
  {
    std::lock_guard lock(g_mutex);
    offer_code = std::exchange(g_pick.offer_code, false);
  }
  if (!offer_code) return __imp__sub_83269A98(ctx, base);
  NET_LOG("gate: Offer Code Entry told that nobody is signed in");
  ctx.r3.u64 = 0;
  sub_82464AA0(ctx, base);  // the native's own last step: a bool to the script's object
}
