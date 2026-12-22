// nhllegacy - ReXGlue Recompiled Project
//
// A LIVE that is only this PC, for Hockey Ultimate Team (--nhllegacy.hut).
//
// HUT keeps everything on EA's Blaze server (component CardHouse), and the menu asks for a LIVE
// sign-in first. With HUT on the overrides below present player 1 as signed in to LIVE with a
// working network, and send every EA lookup to the local server: the one inside the game
// (src/hut, nhllegacy_hut.cpp), or server/nhl_server.py (--nhllegacy.hut_server). Nothing reaches
// EA. With HUT off every one of them is the SDK's own.
//
// The profile keeps its own XUID: the saves are tied to it, and with an online-style one
// (0x0009...) the game spins forever after Start.
//
// Ported from DockingOnly/nbajam-recomp's src/nbajam_net.cpp (MIT; itself from 3on3NHL-recomp
// and startupandhold's 3on3ArcadeRecomp, MIT), its sign-in, XNet and lookup parts only, to SDK
// 0.13. NBA Jam's game reached EA's redirector through LIVE title servers (LSP,
// XTitleServerCreateEnumerator) and plain TCP; NHL Legacy's service name, nhl-2016-xbl2, is
// the same kind. SDK 0.13 keeps its enumerator objects to itself, so the title server
// enumerator lives here, with its own handles.
//
// --nhllegacy.net_log logs every lookup, enumerator and outgoing connection with "[net]".

#include "generated/default/nhllegacy_funcs.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <format>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <rex/kernel/export.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include "nhllegacy_hut.h"
#include "nhllegacy_settings.h"

namespace {

constexpr u32 kSignedInToLive = 2;
constexpr u32 kEthernetLinkActive100Full = 0x01 | 0x02 | 0x08;
constexpr u32 kXnAddrStatusOnline = 0x08 | 0x20 | 0x40 | 0x80;  // DHCP, gateway, DNS, online
constexpr u32 kConnectStatusConnected = 2;
constexpr u64 kMachineId = 0xFA00000000000000ull | 0x4E484C31ull;  // Xbox machine IDs start with FA
constexpr u32 kTitleId = 0x454109EC;
constexpr u16 kVdpPort = 1000;

constexpr u32 kXLiveBaseApp = 0xFC;
constexpr u32 kGetServiceInfo = 0x00058007;   // XOnlineGetServiceInfo
constexpr u32 kTitleServerOpen = 0x00058039;  // XTitleServerCreateEnumerator
constexpr u32 kTitleServerInfoSize = 208;     // XTITLE_SERVER_INFO
constexpr u32 kTitleServerNameOffset = 24;    // the name filter in the enumerator's private data
constexpr u16 kServicePort = 42127;

constexpr u32 kErrorSuccess = 0, kErrorNoMoreFiles = 0x12, kErrorIoPending = 0x3E5;
constexpr u32 kErrorNotLoggedOn = 0x4DD;
constexpr u32 kErrorInsufficientBuffer = 0x7A;

using nhllegacy::HutOn;
using nhllegacy::HutServerIp;

bool NetLog() {
  static const bool on = nhllegacy::GetSettings().net_log.Get();
  return on;
}

std::string FormatIp(u32 ip) {
  return std::format("{}.{}.{}.{}", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
}

// A "[net]" line, with --nhllegacy.net_log only.
#define NET_LOG(...)                                 \
  do {                                               \
    if (NetLog()) REXLOG_INFO("[net] " __VA_ARGS__); \
  } while (0)

void StoreBE16(u8* p, u16 v) {
  p[0] = u8(v >> 8);
  p[1] = u8(v);
}
void StoreBE32(u8* p, u32 v) {
  for (int k = 0; k < 4; ++k) p[k] = u8(v >> (24 - 8 * k));
}
void StoreBE64(u8* p, u64 v) {
  StoreBE32(p, u32(v >> 32));
  StoreBE32(p + 4, u32(v));
}
u32 LoadBE32(const u8* p) {
  return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3];
}

::PPCFunc* Export(rex::kernel::ExportModule module, std::string_view name, ::PPCFunc* self) {
  for (const rex::kernel::ExportEntry& e : rex::kernel::GetExports(module)) {
    if (e.name == name && e.fn && e.fn != self) return e.fn;
  }
  REXLOG_CRITICAL("nhllegacy: the SDK's {} isn't in its export table", name);
  std::abort();
}

::PPCFunc* Xam(std::string_view name, ::PPCFunc* self) {
  return Export(rex::kernel::ExportModule::kXAM, name, self);
}

::PPCFunc* Kernel(std::string_view name) {
  return Export(rex::kernel::ExportModule::kXboxkrnl, name, nullptr);
}

// Calls a guest export with r3.. set to `args`, keeping the caller's argument registers.
u32 CallGuest(::PPCFunc* fn, PPCContext& ctx, u8* base, std::initializer_list<u32> args) {
  std::array<u64, 8> saved = {ctx.r3.u64, ctx.r4.u64, ctx.r5.u64, ctx.r6.u64,
                              ctx.r7.u64, ctx.r8.u64, ctx.r9.u64, ctx.r10.u64};
  PPCRegister* regs[] = {&ctx.r3, &ctx.r4, &ctx.r5, &ctx.r6, &ctx.r7, &ctx.r8, &ctx.r9, &ctx.r10};
  size_t k = 0;
  for (u32 a : args) regs[k++]->u64 = a;
  fn(ctx, base);
  const u32 result = ctx.r3.u32;
  for (k = 0; k < saved.size(); ++k) regs[k]->u64 = saved[k];
  return result;
}

void SignalEvent(PPCContext& ctx, u8* base, u32 handle) {
  if (handle) {
    static ::PPCFunc* const set_event = Kernel("NtSetEvent");
    CallGuest(set_event, ctx, base, {handle, 0});
  }
}

// One guest page, for an enumerator's private data.
u32 GuestPage(PPCContext& ctx, u8* base) {
  static ::PPCFunc* const alloc = Kernel("MmAllocatePhysicalMemoryEx");
  // (flags, size, protect = PAGE_READWRITE, low, high, alignment)
  const u32 address = CallGuest(alloc, ctx, base, {0, 4096, 4, 0, 0xFFFFFFFF, 0});
  if (address) std::memset(base + address, 0, 4096);
  return address;
}

// XNADDR { IN_ADDR ina; IN_ADDR inaOnline; WORD wPortOnline; BYTE abEnet[6]; BYTE abOnline[20]; }
void FillXnAddr(u8* xna, u32 ip) {
  std::memset(xna, 0, 36);
  StoreBE32(xna, ip);
  StoreBE32(xna + 4, ip);
  StoreBE16(xna + 8, kVdpPort);
  xna[10] = 0x00;
  xna[11] = 0x22;
  StoreBE32(xna + 12, ip);
  StoreBE32(xna + 16, ip);
}

// Title server enumerators: our handles, outside the SDK's handle range.
struct TitleServerEnum {
  u32 private_data = 0;  // guest page; the game writes its name filter here
  bool done = false;
};
std::mutex g_enum_mutex;
std::unordered_map<u32, TitleServerEnum> g_enums;
u32 g_next_enum = 0xF7E00000;

std::mutex g_notices_mutex;
std::unordered_map<u32, u32> g_notices_sent;  // listener -> LIVE notices delivered, a bit each

std::string GuestString(u8* base, u32 address, size_t max) {
  if (!address) return {};
  const char* text = reinterpret_cast<const char*>(base + address);
  return std::string(text, strnlen(text, max));
}

}  // namespace

// The next title's handles and guest pages are its own: a listener with an old one's handle must
// get its notices too.
void nhllegacy::ResetLiveSignIn() {
  {
    std::lock_guard lock(g_enum_mutex);
    g_enums.clear();
  }
  std::lock_guard lock(g_notices_mutex);
  g_notices_sent.clear();
}

// ---------------------------------------------------------------------------------------------
// Profile: player 1 signed in to LIVE.
// ---------------------------------------------------------------------------------------------

REX_HOOK_RAW(__imp__XamUserGetSigninState) {
  static ::PPCFunc* const original = Xam("XamUserGetSigninState", &__imp__XamUserGetSigninState);
  if (!HutOn()) return original(ctx, base);
  ctx.r3.u64 = ctx.r3.u32 == 0 ? kSignedInToLive : 0;
}

// (user_index, flags, X_USER_SIGNIN_INFO* info)
REX_HOOK_RAW(__imp__XamUserGetSigninInfo) {
  static ::PPCFunc* const original = Xam("XamUserGetSigninInfo", &__imp__XamUserGetSigninInfo);
  const u32 user = ctx.r3.u32, info = ctx.r5.u32;
  original(ctx, base);
  if (HutOn() && user == 0 && info && ctx.r3.u32 == 0) {
    StoreBE32(base + info + 12, kSignedInToLive);
  }
}

// (user_index, privilege, BOOL* out)
REX_HOOK_RAW(__imp__XamUserCheckPrivilege) {
  static ::PPCFunc* const original = Xam("XamUserCheckPrivilege", &__imp__XamUserCheckPrivilege);
  if (!HutOn()) return original(ctx, base);
  if (ctx.r5.u32) StoreBE32(base + ctx.r5.u32, 1);
  ctx.r3.u64 = 0;
}

// XAccountGetUserInfo(user, size, XUSER_INFO* info, XOVERLAPPED*). After the sign-in EA asks LIVE
// for the account and waits for its country. With no answer that wait is 20 s, behind the
// "connecting to the EA servers" box, before the main menu opens.
REX_HOOK_RAW(sub_830D84D8) {
  if (!HutOn()) return __imp__sub_830D84D8(ctx, base);
  static ::PPCFunc* const get_config = Kernel("ExGetXConfigSetting");
  constexpr u32 kConfigUser = 3, kConfigCountry = 0x0E;
  constexpr u8 kAge = 21;  // EA makes a birth year of it: an adult's
  const u32 user = ctx.r3.u32, info = ctx.r5.u32, overlapped = ctx.r6.u32;
  const u32 result = user == 0 ? kErrorSuccess : kErrorNotLoggedOn;
  if (user == 0) {
    // { 9 x (u16 length, char16* text): names, address, mail; u16 language; u8 country;
    //   u8 offers from Microsoft, u8 from partners; u8 age }, packed. The texts stay null.
    const u16 language = u16(CallGuest(__imp__sub_82899CF8, ctx, base, {}));  // XGetLanguage
    std::memset(base + info, 0, 60);
    StoreBE16(base + info + 54, language);
    CallGuest(get_config, ctx, base, {kConfigUser, kConfigCountry, info + 56, 1, 0});
    base[info + 59] = kAge;
    NET_LOG("XAccountGetUserInfo -> language {}, country {}", language, base[info + 56]);
  }
  if (overlapped) {
    StoreBE32(base + overlapped, result);
    StoreBE32(base + overlapped + 4, 0);
    StoreBE32(base + overlapped + 24, result);  // dwExtendedError
    SignalEvent(ctx, base, LoadBE32(base + overlapped + 12));
  }
  ctx.r3.u64 = overlapped ? kErrorIoPending : result;
}

// sub_82FB7BB8(check, text) -> 1 when the text may be a name. The game has LIVE check a typed team
// name for profanity (XStringVerify), which nobody answers here. After its 5 s wait it would take the
// name for a bad one and refuse it, and the player couldn't leave HUT's naming screen. 1 is what the
// function itself returns when there is nothing to ask.
REX_HOOK_RAW(sub_82FB7BB8) {
  if (!HutOn()) {
    __imp__sub_82FB7BB8(ctx, base);
    return;
  }
  ctx.r3.u64 = 1;
}

// HUT's store looks each pack up in the game's table of 86 Microsoft offers, by the pack's id (r4). For
// an id that isn't there it uses null as the offer's name, and sub_82F73F18 crashes measuring it.
// Our packs are from 101 up, away from the table's own names. Offer 1 has an empty name, which these
// functions take as "not sold by Microsoft", so the server's texts and the price in coins are used.
static u64 HutOfferId(u64 id) { return HutOn() && (u32(id) < 1 || u32(id) > 86) ? 1 : id; }
REX_HOOK_RAW(sub_82F73F18) { ctx.r4.u64 = HutOfferId(ctx.r4.u64); __imp__sub_82F73F18(ctx, base); }
REX_HOOK_RAW(sub_82F74128) { ctx.r4.u64 = HutOfferId(ctx.r4.u64); __imp__sub_82F74128(ctx, base); }
REX_HOOK_RAW(sub_82F741F8) { ctx.r4.u64 = HutOfferId(ctx.r4.u64); __imp__sub_82F741F8(ctx, base); }

// ---------------------------------------------------------------------------------------------
// XNet: a link, an online address, and every server lookup answered with the local server.
// ---------------------------------------------------------------------------------------------

REX_HOOK_RAW(__imp__NetDll_XNetGetEthernetLinkStatus) {
  static ::PPCFunc* const original =
      Xam("NetDll_XNetGetEthernetLinkStatus", &__imp__NetDll_XNetGetEthernetLinkStatus);
  if (!HutOn()) return original(ctx, base);
  ctx.r3.u64 = kEthernetLinkActive100Full;
}

// (caller, XNADDR* out)
REX_HOOK_RAW(__imp__NetDll_XNetGetTitleXnAddr) {
  static ::PPCFunc* const original =
      Xam("NetDll_XNetGetTitleXnAddr", &__imp__NetDll_XNetGetTitleXnAddr);
  if (!HutOn()) return original(ctx, base);
  if (ctx.r4.u32) FillXnAddr(base + ctx.r4.u32, 0x7F000001u);
  ctx.r3.u64 = kXnAddrStatusOnline;
}

// (caller, IN_ADDR server, DWORD service_id, IN_ADDR* out)
REX_HOOK_RAW(__imp__NetDll_XNetServerToInAddr) {
  static ::PPCFunc* const original =
      Xam("NetDll_XNetServerToInAddr", &__imp__NetDll_XNetServerToInAddr);
  if (!HutOn()) return original(ctx, base);
  NET_LOG("XNetServerToInAddr({}, service {:08X})", FormatIp(ctx.r4.u32), ctx.r5.u32);
  if (ctx.r6.u32) StoreBE32(base + ctx.r6.u32, ctx.r4.u32);
  ctx.r3.u64 = 0;
}

REX_HOOK_RAW(__imp__NetDll_XNetConnect) {
  static ::PPCFunc* const original = Xam("NetDll_XNetConnect", &__imp__NetDll_XNetConnect);
  if (!HutOn()) return original(ctx, base);
  NET_LOG("XNetConnect({})", FormatIp(ctx.r4.u32));
  ctx.r3.u64 = 0;
}

REX_HOOK_RAW(__imp__NetDll_XNetGetConnectStatus) {
  static ::PPCFunc* const original =
      Xam("NetDll_XNetGetConnectStatus", &__imp__NetDll_XNetGetConnectStatus);
  if (!HutOn()) return original(ctx, base);
  ctx.r3.u64 = kConnectStatusConnected;
}

// (caller, XNKID* out, XNKEY* out): random keys; there is no XNet crypto to use them.
REX_HOOK_RAW(__imp__NetDll_XNetCreateKey) {
  static ::PPCFunc* const original = Xam("NetDll_XNetCreateKey", &__imp__NetDll_XNetCreateKey);
  if (!HutOn()) return original(ctx, base);
  static std::mutex mutex;
  static u64 state = 0x9E3779B97F4A7C15ull;
  std::lock_guard lock(mutex);
  auto next = [] { return state = state * 6364136223846793005ull + 1442695040888963407ull; };
  if (ctx.r4.u32) {
    u8* kid = base + ctx.r4.u32;
    StoreBE64(kid, next());
    kid[0] = u8((kid[0] & 0x0F) | 0x80);  // XNET_XNKID_ONLINE_PEER
  }
  if (ctx.r5.u32) {
    StoreBE64(base + ctx.r5.u32, next());
    StoreBE64(base + ctx.r5.u32 + 8, next());
  }
  ctx.r3.u64 = 0;
}

REX_HOOK_RAW(__imp__NetDll_XNetRegisterKey) {
  static ::PPCFunc* const original =
      Xam("NetDll_XNetRegisterKey", &__imp__NetDll_XNetRegisterKey);
  if (!HutOn()) return original(ctx, base);
  ctx.r3.u64 = 0;
}

REX_HOOK_RAW(__imp__NetDll_XNetUnregisterKey) {
  static ::PPCFunc* const original =
      Xam("NetDll_XNetUnregisterKey", &__imp__NetDll_XNetUnregisterKey);
  if (!HutOn()) return original(ctx, base);
  ctx.r3.u64 = 0;
}

REX_HOOK_RAW(__imp__XNetLogonGetTitleID) {
  static ::PPCFunc* const original = Xam("XNetLogonGetTitleID", &__imp__XNetLogonGetTitleID);
  if (!HutOn()) return original(ctx, base);
  ctx.r3.u64 = kTitleId;
}

// (ULONGLONG* machine_id)
REX_HOOK_RAW(__imp__XNetLogonGetMachineID) {
  static ::PPCFunc* const original = Xam("XNetLogonGetMachineID", &__imp__XNetLogonGetMachineID);
  if (!HutOn()) return original(ctx, base);
  if (ctx.r3.u32) StoreBE64(base + ctx.r3.u32, kMachineId);
  ctx.r3.u64 = 0;
}

// (caller, const char* host, WSAEVENT, XNDNS** out). The SDK's allocates an XNDNS that failed;
// this fills it with the local server, then signals the event.
REX_HOOK_RAW(__imp__NetDll_XNetDnsLookup) {
  static ::PPCFunc* const original = Xam("NetDll_XNetDnsLookup", &__imp__NetDll_XNetDnsLookup);
  if (!HutOn()) {
    NET_LOG("XNetDnsLookup('{}')", GuestString(base, ctx.r4.u32, 256));
    return original(ctx, base);
  }
  const std::string host = GuestString(base, ctx.r4.u32, 256);
  const u32 event = ctx.r5.u32, out = ctx.r6.u32;
  ctx.r5.u64 = 0;
  original(ctx, base);
  if (out) {
    const u32 dns = LoadBE32(base + out);
    if (dns) {
      // XNDNS { INT iStatus; UINT cina; IN_ADDR aina[8]; }
      StoreBE32(base + dns, 0);
      StoreBE32(base + dns + 4, 1);
      StoreBE32(base + dns + 8, HutServerIp());
    }
  }
  NET_LOG("XNetDnsLookup('{}') -> {}", host, FormatIp(HutServerIp()));
  SignalEvent(ctx, base, event);
  ctx.r3.u64 = 0;
}

// (caller, socket, const sockaddr* name, namelen). The game's own ports are the local server's
// free ones for the length of the call; the caller gets its address back as it was.
REX_HOOK_RAW(__imp__NetDll_connect) {
  static ::PPCFunc* const original = Xam("NetDll_connect", &__imp__NetDll_connect);
  const u32 socket = ctx.r4.u32, name = ctx.r5.u32;
  u8* const sa = name ? base + name : nullptr;  // sockaddr_in: family, port, address
  const u16 port = sa ? u16((sa[2] << 8) | sa[3]) : u16(0);
  const u32 ip = sa ? LoadBE32(sa + 4) : 0;
  const u16 moved = HutOn() && ip == HutServerIp() ? nhllegacy::HutPort(port) : u16(0);
  if (moved) StoreBE16(sa + 2, moved);
  original(ctx, base);
  if (moved) StoreBE16(sa + 2, port);
  if (sa) {
    NET_LOG("connect(socket {:X}, {}:{}{}) = {:X}", socket, FormatIp(ip), port,
            moved ? std::format(" -> {}", moved) : "", ctx.r3.u32);
  }
}

// ---------------------------------------------------------------------------------------------
// XOnlineGetServiceInfo and XTitleServerCreateEnumerator (app FC). DirtySDK fails NetConn with
// '-svc' without the first; the second is how the game finds EA's redirector.
// ---------------------------------------------------------------------------------------------

// (app, message, arg1, arg2)
REX_HOOK_RAW(__imp__XMsgInProcessCall) {
  static ::PPCFunc* const original = Xam("XMsgInProcessCall", &__imp__XMsgInProcessCall);
  const u32 app = ctx.r3.u32, message = ctx.r4.u32;
  // App F4, which the runtime doesn't have, after the HUT sign-in (message 50001F with a
  // 40-byte request). The runtime answers 0x80070490 (not found) and the game reads a null
  // result; one of its callers takes E_NOTIMPL as an answer, so that is what it gets.
  // To go after one live run without it: in the spike it changed nothing, but every run since had
  // it. NHLLEGACY_HUT_NO_F4=1 in the environment makes that run (docs/hut/notes-core.md).
  static const bool answer_f4 = [] {
    size_t size = 0;  // 0: not set
    return getenv_s(&size, nullptr, 0, "NHLLEGACY_HUT_NO_F4") != 0 || size == 0;
  }();
  if (HutOn() && app == 0xF4 && answer_f4) {
    NET_LOG("XMsgInProcessCall(app F4, message {:X}, {:X}, {:X}) -> E_NOTIMPL", message,
            ctx.r5.u32, ctx.r6.u32);
    ctx.r3.u64 = 0x80004001;
    return;
  }
  if (!HutOn() || app != kXLiveBaseApp || message != kGetServiceInfo) {
    original(ctx, base);
    if (NetLog()) {
      static std::mutex mutex;
      static std::unordered_set<u64> seen;
      std::lock_guard lock(mutex);
      if (seen.insert((u64(app) << 32) | message).second) {
        NET_LOG("XMsgInProcessCall(app {:X}, message {:X}) = {:X} (first call)", app, message,
                ctx.r3.u32);
      }
    }
    return;
  }
  const u32 service = ctx.r5.u32, info = ctx.r6.u32;
  NET_LOG("XOnlineGetServiceInfo(service {:08X}) -> {}:{}", service, FormatIp(HutServerIp()),
          kServicePort);
  if (info) {
    // XONLINE_SERVICE_INFO { DWORD dwServiceID; IN_ADDR serviceIP; WORD wServicePort; WORD r; }
    StoreBE32(base + info, service);
    StoreBE32(base + info + 4, HutServerIp());
    StoreBE16(base + info + 8, kServicePort);
    StoreBE16(base + info + 10, 0);
  }
  ctx.r3.u64 = 0;
}

// (user, app, open message, close message, private size, items, flags, HANDLE* out)
REX_HOOK_RAW(__imp__XamCreateEnumeratorHandle) {
  static ::PPCFunc* const original =
      Xam("XamCreateEnumeratorHandle", &__imp__XamCreateEnumeratorHandle);
  const u32 app = ctx.r4.u32, open = ctx.r5.u32, extra = ctx.r7.u32, out = ctx.r10.u32;
  if (!HutOn() || app != kXLiveBaseApp || open != kTitleServerOpen || !out || extra > 4096) {
    original(ctx, base);
    NET_LOG("XamCreateEnumeratorHandle(app {:X}, message {:X}) = {:X}", app, open, ctx.r3.u32);
    return;
  }
  const u32 page = GuestPage(ctx, base);
  if (!page) {
    ctx.r3.u64 = 0x8007000E;  // E_OUTOFMEMORY
    return;
  }
  u32 handle;
  {
    std::lock_guard lock(g_enum_mutex);
    handle = g_next_enum++;
    g_enums[handle] = {page, false};
  }
  StoreBE32(base + out, handle);
  NET_LOG("title server enumerator {:X} (private data {} bytes, {} items)", handle, extra,
          ctx.r8.u32);
  ctx.r3.u64 = 0;
}

// (handle, void** out)
REX_HOOK_RAW(__imp__XamGetPrivateEnumStructureFromHandle) {
  static ::PPCFunc* const original = Xam("XamGetPrivateEnumStructureFromHandle",
                                         &__imp__XamGetPrivateEnumStructureFromHandle);
  {
    std::lock_guard lock(g_enum_mutex);
    const auto it = g_enums.find(ctx.r3.u32);
    if (it != g_enums.end()) {
      if (ctx.r4.u32) StoreBE32(base + ctx.r4.u32, it->second.private_data);
      NET_LOG("enumerator {:X}: private data at {:08X}", ctx.r3.u32, it->second.private_data);
      ctx.r3.u64 = 0;
      return;
    }
  }
  original(ctx, base);
}

// (handle, flags, buffer, buffer size, DWORD* items out, XOVERLAPPED*)
REX_HOOK_RAW(__imp__XamEnumerate) {
  static ::PPCFunc* const original = Xam("XamEnumerate", &__imp__XamEnumerate);
  u32 private_data = 0;
  bool first = false;
  {
    std::lock_guard lock(g_enum_mutex);
    const auto it = g_enums.find(ctx.r3.u32);
    if (it == g_enums.end()) return original(ctx, base);
    private_data = it->second.private_data;
    first = !it->second.done;
    it->second.done = true;
  }
  const u32 buffer = ctx.r5.u32, size = ctx.r6.u32, items_out = ctx.r7.u32;
  const u32 overlapped = ctx.r8.u32;
  u32 result = kErrorNoMoreFiles, count = 0;
  if (first && (!buffer || size < kTitleServerInfoSize)) {
    result = kErrorInsufficientBuffer;
  } else if (first) {
    // XTITLE_SERVER_INFO { IN_ADDR inaServer; DWORD dwFlags; CHAR szServerInfo[200]; }: one
    // server, ours, under the name the game asked for.
    u8* item = base + buffer;
    std::memset(item, 0, kTitleServerInfoSize);
    StoreBE32(item, HutServerIp());
    // NHL Legacy's private data has the name 24 bytes in (gos-core, digaprod); NBA Jam's at 0.
    const std::string filter = GuestString(base, private_data + kTitleServerNameOffset, 199);
    std::memcpy(item + 8, filter.data(), filter.size());
    result = kErrorSuccess;
    count = 1;
    NET_LOG("title servers '{}' -> {}", filter, FormatIp(HutServerIp()));
  }
  if (items_out) StoreBE32(base + items_out, count);
  if (overlapped) {
    // XOVERLAPPED { InternalLow; InternalHigh; InternalContext; hEvent; ... }
    StoreBE32(base + overlapped, result);
    StoreBE32(base + overlapped + 4, count);
    SignalEvent(ctx, base, LoadBE32(base + overlapped + 12));
    ctx.r3.u64 = kErrorIoPending;
    return;
  }
  ctx.r3.u64 = result;
}

REX_HOOK_RAW(__imp__NtClose) {
  static ::PPCFunc* const original =
      Export(rex::kernel::ExportModule::kXboxkrnl, "NtClose", &__imp__NtClose);
  if ((ctx.r3.u32 & 0xFFF00000u) == 0xF7E00000u) {
    bool ours = false;
    u32 page = 0;
    {
      std::lock_guard lock(g_enum_mutex);
      if (const auto it = g_enums.find(ctx.r3.u32); it != g_enums.end()) {
        ours = true;
        page = it->second.private_data;
        g_enums.erase(it);
      }
    }
    if (ours) {
      static ::PPCFunc* const free = Kernel("MmFreePhysicalMemory");
      if (page) CallGuest(free, ctx, base, {0, page});  // (type, address)
      ctx.r3.u64 = 0;
      return;
    }
  }
  if (HutOn()) {
    // The handle may be a notification listener's, and another one's next.
    std::lock_guard lock(g_notices_mutex);
    g_notices_sent.erase(ctx.r3.u32);
  }
  original(ctx, base);
}

// ---------------------------------------------------------------------------------------------
// The notices and the connection's quality.
// ---------------------------------------------------------------------------------------------

// (listener, match id, DWORD* id out, ULONG_PTR* param out). With HUT on, each listener also gets
// the two notices a console sends on a LIVE sign-in, once, when its queue is empty: the link is
// up (XN_LIVE_LINK_STATE_CHANGED, 1) and the connection is made (XN_LIVE_CONNECTIONCHANGED,
// XONLINE_S_LOGON_CONNECTION_ESTABLISHED), which the SDK never sends. The game polls this ~50,000
// times a second while it waits.
REX_HOOK_RAW(__imp__XNotifyGetNext) {
  static ::PPCFunc* const original = Xam("XNotifyGetNext", &__imp__XNotifyGetNext);
  const u32 listener = ctx.r3.u32, match = ctx.r4.u32;
  const u32 id_ptr = ctx.r5.u32, param_ptr = ctx.r6.u32;
  original(ctx, base);
  if (!HutOn() || !id_ptr) return;
  if (ctx.r3.u32) {
    NET_LOG("XNotifyGetNext({:X}) delivered {:08X} param {:08X}", listener, LoadBE32(base + id_ptr),
            param_ptr ? LoadBE32(base + param_ptr) : 0);
    return;
  }
  static constexpr std::array<std::pair<u32, u32>, 2> kLive = {
      {{0x02000003, 1}, {0x02000001, 0x001510F0}}};
  std::lock_guard lock(g_notices_mutex);
  u32& sent = g_notices_sent[listener];
  size_t next = 0;
  while (next < kLive.size() &&
         ((sent >> next & 1) || (match && match != kLive[next].first))) {
    ++next;
  }
  if (next == kLive.size()) return;
  sent |= 1u << next;
  const auto [id, param] = kLive[next];
  StoreBE32(base + id_ptr, id);
  if (param_ptr) StoreBE32(base + param_ptr, param);
  ctx.r3.u64 = 1;
  NET_LOG("XNotifyGetNext({:X}, match {:X}): sent LIVE notice {:08X} param {:08X}",
          listener, match, id, param);
}

// (caller, flags, WSAEVENT, XNQOS** out). The SDK's reports no services; this reports one,
// reached with a good connection, as NBA Jam's does (DirtySDK reads the bandwidth from it).
REX_HOOK_RAW(__imp__NetDll_XNetQosServiceLookup) {
  static ::PPCFunc* const original =
      Xam("NetDll_XNetQosServiceLookup", &__imp__NetDll_XNetQosServiceLookup);
  if (!HutOn()) return original(ctx, base);
  const u32 event = ctx.r5.u32, out = ctx.r6.u32;
  ctx.r5.u64 = 0;
  original(ctx, base);
  const u32 qos = out ? LoadBE32(base + out) : 0;
  if (qos) {
    // XNQOS { DWORD cxnqos; DWORD cxnqosPending; XNQOSINFO axnqosinfo[1]; } (32 bytes), and
    // XNQOSINFO { BYTE flags, reserved; WORD xmit, recv, data_len; BYTE* data; WORD rtt_min,
    // rtt_med; DWORD up_bps, down_bps; }
    u8* q = base + qos;
    std::memset(q, 0, 32);
    StoreBE32(q, 1);
    q[8] = 0x01 | 0x02;  // complete, target contacted
    StoreBE16(q + 10, 4);
    StoreBE16(q + 12, 4);
    StoreBE16(q + 20, 20);
    StoreBE16(q + 22, 25);
    StoreBE32(q + 24, 10'000'000);
    StoreBE32(q + 28, 50'000'000);
  }
  NET_LOG("XNetQosServiceLookup(flags {:X}) -> one service", ctx.r4.u32);
  SignalEvent(ctx, base, event);
  ctx.r3.u64 = 0;
}

// ---------------------------------------------------------------------------------------------
// The two "is there something newer" checks OSDK makes when HUT opens. They compare the game's own
// files with what the server named before it could know them (docs/hut/inside-design.md, point 5),
// so with HUT on both say "current", and what they found goes to the server.
// ---------------------------------------------------------------------------------------------

namespace {

// Where sub_82A08100 leaves the version while the roster check below runs on this thread.
thread_local std::string* t_roster_version = nullptr;

}  // namespace

// sub_82A08100(r3 = unused, r4 = buffer, r5 = size): the loaded roster's version string, made from
// its tables. Roster Management makes one too, of a roster it only looks at, so the one that
// counts is the check's.
REX_HOOK_RAW(sub_82A08100) {
  const u32 buffer = ctx.r4.u32;
  __imp__sub_82A08100(ctx, base);
  if (!HutOn() || !buffer) return;
  std::string version = GuestString(base, buffer, 64);
  NET_LOG("local roster version '{}'", version);
  if (t_roster_version) *t_roster_version = std::move(version);
}

// sub_831E74F8(this, url, version, checksum) -> 1 if the roster is current. HUT calls it on the
// main thread each time it opens, which is where the roster can be read
// (docs/hut/roster-source.md).
REX_HOOK_RAW(sub_831E74F8) {
  if (!HutOn()) return __imp__sub_831E74F8(ctx, base);
  std::string version;
  t_roster_version = &version;
  __imp__sub_831E74F8(ctx, base);
  t_roster_version = nullptr;
  NET_LOG("roster check: the game says {}, answered 1 (current)", ctx.r3.u32);
  nhllegacy::PublishHutRoster(base, version);
  ctx.r3.u64 = 1;
}

// sub_831443E8(r3, config, file) -> 1 if OSDK_CUSTOMDATAFILE_CRC_<slot> isn't the tuner file's own
// CRC (the file's vtable +8, 64-bit; +36 is its slot), which offers a new tuner set.
REX_HOOK_RAW(sub_831443E8) {
  if (!HutOn()) return __imp__sub_831443E8(ctx, base);
  const u32 file = ctx.r5.u32;
  const PPCContext saved = ctx;
  __imp__sub_831443E8(ctx, base);
  const u32 result = ctx.r3.u32;
  ctx.r3.u64 = 0;
  if (!file) return;
  PPCContext call = saved;
  const u32 vtable = LoadBE32(base + file);
  const auto ask = [&](u32 method) {
    PPCContext& ctx = call;
    ctx.r3.u64 = file;
    REX_CALL_INDIRECT_FUNC(LoadBE32(base + vtable + method));
    return ctx.r3.u64;
  };
  const u32 slot = u32(ask(36));
  const u64 crc = ask(8);
  nhllegacy::HutGameInfo().SetTunerCrc(int(slot), crc);
  NET_LOG("tuner file slot {}: CRC {}, the game says {}, answered 0 (current)", slot, crc, result);
}
