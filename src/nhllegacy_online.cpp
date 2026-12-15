// nhllegacy - ReXGlue Recompiled Project
//
// Xbox LIVE emulation for the HUT spike (--nhllegacy.online, 2026-12-14).
//
// Hockey Ultimate Team keeps everything on EA's Blaze server (component CardHouse), and the menu
// asks for a LIVE sign-in first. With --nhllegacy.online the overrides below present player 1 as
// signed in to LIVE with a working network, and send every EA lookup to online_server, where
// server/nhl_server.py logs and answers. Nothing reaches EA.
//
// Ported from DockingOnly/nbajam-recomp's src/nbajam_net.cpp (MIT; itself from 3on3NHL-recomp
// and startupandhold's 3on3ArcadeRecomp, MIT), its sign-in, XNet and lookup parts only, to SDK
// 0.13. NBA Jam's game reached EA's redirector through LIVE title servers (LSP,
// XTitleServerCreateEnumerator) and plain TCP; NHL Legacy's service name, nhl-2016-xbl2, is
// the same kind. SDK 0.13 keeps its enumerator objects to itself, so the title server
// enumerator lives here, with its own handles.
//
// Every lookup, enumerator and outgoing connection is logged with "[net]".

#include "generated/default/nhllegacy_funcs.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <atomic>
#include <chrono>
#include <map>
#include <cstring>
#include <format>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

#include <rex/kernel/export.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include "nhllegacy_settings.h"

namespace {

constexpr u32 kSignedInToLive = 2;
constexpr u32 kEthernetLinkActive100Full = 0x01 | 0x02 | 0x08;
constexpr u32 kXnAddrStatusOnline = 0x08 | 0x20 | 0x40 | 0x80;  // DHCP, gateway, DNS, online
constexpr u32 kConnectStatusConnected = 2;
constexpr u64 kOnlineXuid = 0x0009000000000000ull | 0x4E484C31ull;  // online XUIDs: 0x0009...
constexpr u32 kTitleId = 0x454109EC;
constexpr u16 kVdpPort = 1000;

constexpr u32 kXLiveBaseApp = 0xFC;
constexpr u32 kGetServiceInfo = 0x00058007;   // XOnlineGetServiceInfo
constexpr u32 kTitleServerOpen = 0x00058039;  // XTitleServerCreateEnumerator
constexpr u32 kTitleServerInfoSize = 208;     // XTITLE_SERVER_INFO
constexpr u32 kTitleServerNameOffset = 24;    // the name filter in the enumerator's private data
constexpr u16 kServicePort = 42127;

constexpr u32 kErrorSuccess = 0, kErrorNoMoreFiles = 0x12, kErrorIoPending = 0x3E5;
constexpr u32 kErrorInsufficientBuffer = 0x7A;

bool Online() {
  static const bool on = nhllegacy::GetSettings().online.Get();
  return on;
}

bool KeepXuid() {
  static const bool on = nhllegacy::GetSettings().online_keep_xuid.Get();
  return on;
}

bool NetLog() {
  static const bool on = Online() || nhllegacy::GetSettings().net_log.Get();
  return on;
}

// Calls per hooked import, logged every 5 s while online (what the game polls while it waits).
void CountCall(const char* name) {
  if (!Online()) return;
  static std::mutex mutex;
  static std::map<std::string, u64> counts;
  static auto last = std::chrono::steady_clock::now();
  std::lock_guard lock(mutex);
  ++counts[name];
  const auto now = std::chrono::steady_clock::now();
  if (now - last < std::chrono::seconds(5)) return;
  last = now;
  std::string line;
  for (const auto& [n, c] : counts) line += std::format(" {}={}", n, c);
  REXLOG_INFO("[net] calls in 5 s:{}", line);
  counts.clear();
}

// online_server as a host-order IPv4 address (127.0.0.1 when it doesn't parse).
u32 ServerIp() {
  static const u32 ip = [] {
    const std::string text = nhllegacy::GetSettings().online_server.Get();
    u32 value = 0;
    int parts = 0;
    const char* p = text.data();
    const char* end = text.data() + text.size();
    while (parts < 4 && p < end) {
      u32 octet = 0;
      auto [next, ec] = std::from_chars(p, end, octet);
      if (ec != std::errc() || octet > 255) break;
      value = (value << 8) | octet;
      ++parts;
      p = next;
      if (p < end && *p == '.') ++p;
    }
    if (parts != 4 || p != end) {
      REXLOG_WARN("[net] online_server '{}' isn't an IPv4 address; using 127.0.0.1", text);
      return 0x7F000001u;
    }
    return value;
  }();
  return ip;
}

std::string FormatIp(u32 ip) {
  return std::format("{}.{}.{}.{}", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);
}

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

std::string GuestString(u8* base, u32 address, size_t max) {
  if (!address) return {};
  const char* text = reinterpret_cast<const char*>(base + address);
  return std::string(text, strnlen(text, max));
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// Profile: player 1 signed in to LIVE with an online XUID.
// ---------------------------------------------------------------------------------------------

REX_HOOK_RAW(__imp__XamUserGetSigninState) {
  CountCall("XamUserGetSigninState");
  static ::PPCFunc* const original = Xam("XamUserGetSigninState", &__imp__XamUserGetSigninState);
  if (!Online()) return original(ctx, base);
  ctx.r3.u64 = ctx.r3.u32 == 0 ? kSignedInToLive : 0;
}

// (user_index, flags, X_USER_SIGNIN_INFO* info)
REX_HOOK_RAW(__imp__XamUserGetSigninInfo) {
  CountCall("XamUserGetSigninInfo");
  static ::PPCFunc* const original = Xam("XamUserGetSigninInfo", &__imp__XamUserGetSigninInfo);
  const u32 user = ctx.r3.u32, info = ctx.r5.u32;
  original(ctx, base);
  if (Online() && user == 0 && info && ctx.r3.u32 == 0) {
    if (!KeepXuid()) StoreBE64(base + info, kOnlineXuid);
    StoreBE32(base + info + 12, kSignedInToLive);
  }
}

// (user_index, type_mask, XUID* out)
REX_HOOK_RAW(__imp__XamUserGetXUID) {
  CountCall("XamUserGetXUID");
  static ::PPCFunc* const original = Xam("XamUserGetXUID", &__imp__XamUserGetXUID);
  if (!Online() || KeepXuid() || ctx.r3.u32 != 0 || !ctx.r5.u32) return original(ctx, base);
  StoreBE64(base + ctx.r5.u32, kOnlineXuid);
  ctx.r3.u64 = 0;
}

// (user_index, privilege, BOOL* out)
REX_HOOK_RAW(__imp__XamUserCheckPrivilege) {
  CountCall("XamUserCheckPrivilege");
  static ::PPCFunc* const original = Xam("XamUserCheckPrivilege", &__imp__XamUserCheckPrivilege);
  if (!Online()) return original(ctx, base);
  if (ctx.r5.u32) StoreBE32(base + ctx.r5.u32, 1);
  ctx.r3.u64 = 0;
}

// ---------------------------------------------------------------------------------------------
// XNet: a link, an online address, and every server lookup answered with online_server.
// ---------------------------------------------------------------------------------------------

REX_HOOK_RAW(__imp__NetDll_XNetGetEthernetLinkStatus) {
  CountCall("NetDll_XNetGetEthernetLinkStatus");
  static ::PPCFunc* const original =
      Xam("NetDll_XNetGetEthernetLinkStatus", &__imp__NetDll_XNetGetEthernetLinkStatus);
  if (!Online()) return original(ctx, base);
  ctx.r3.u64 = kEthernetLinkActive100Full;
}

// (caller, XNADDR* out)
REX_HOOK_RAW(__imp__NetDll_XNetGetTitleXnAddr) {
  CountCall("NetDll_XNetGetTitleXnAddr");
  static ::PPCFunc* const original =
      Xam("NetDll_XNetGetTitleXnAddr", &__imp__NetDll_XNetGetTitleXnAddr);
  if (!Online()) return original(ctx, base);
  if (ctx.r4.u32) FillXnAddr(base + ctx.r4.u32, 0x7F000001u);
  ctx.r3.u64 = kXnAddrStatusOnline;
}

// (caller, IN_ADDR server, DWORD service_id, IN_ADDR* out)
REX_HOOK_RAW(__imp__NetDll_XNetServerToInAddr) {
  CountCall("NetDll_XNetServerToInAddr");
  static ::PPCFunc* const original =
      Xam("NetDll_XNetServerToInAddr", &__imp__NetDll_XNetServerToInAddr);
  if (!Online()) return original(ctx, base);
  REXLOG_INFO("[net] XNetServerToInAddr({}, service {:08X})", FormatIp(ctx.r4.u32), ctx.r5.u32);
  if (ctx.r6.u32) StoreBE32(base + ctx.r6.u32, ctx.r4.u32);
  ctx.r3.u64 = 0;
}

REX_HOOK_RAW(__imp__NetDll_XNetConnect) {
  CountCall("NetDll_XNetConnect");
  static ::PPCFunc* const original = Xam("NetDll_XNetConnect", &__imp__NetDll_XNetConnect);
  if (!Online()) return original(ctx, base);
  REXLOG_INFO("[net] XNetConnect({})", FormatIp(ctx.r4.u32));
  ctx.r3.u64 = 0;
}

REX_HOOK_RAW(__imp__NetDll_XNetGetConnectStatus) {
  CountCall("NetDll_XNetGetConnectStatus");
  static ::PPCFunc* const original =
      Xam("NetDll_XNetGetConnectStatus", &__imp__NetDll_XNetGetConnectStatus);
  if (!Online()) return original(ctx, base);
  ctx.r3.u64 = kConnectStatusConnected;
}

// (caller, XNKID* out, XNKEY* out): random keys; there is no XNet crypto to use them.
REX_HOOK_RAW(__imp__NetDll_XNetCreateKey) {
  CountCall("NetDll_XNetCreateKey");
  static ::PPCFunc* const original = Xam("NetDll_XNetCreateKey", &__imp__NetDll_XNetCreateKey);
  if (!Online()) return original(ctx, base);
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
  CountCall("NetDll_XNetRegisterKey");
  static ::PPCFunc* const original =
      Xam("NetDll_XNetRegisterKey", &__imp__NetDll_XNetRegisterKey);
  if (!Online()) return original(ctx, base);
  ctx.r3.u64 = 0;
}

REX_HOOK_RAW(__imp__NetDll_XNetUnregisterKey) {
  CountCall("NetDll_XNetUnregisterKey");
  static ::PPCFunc* const original =
      Xam("NetDll_XNetUnregisterKey", &__imp__NetDll_XNetUnregisterKey);
  if (!Online()) return original(ctx, base);
  ctx.r3.u64 = 0;
}

REX_HOOK_RAW(__imp__XNetLogonGetTitleID) {
  CountCall("XNetLogonGetTitleID");
  static ::PPCFunc* const original = Xam("XNetLogonGetTitleID", &__imp__XNetLogonGetTitleID);
  if (!Online()) return original(ctx, base);
  ctx.r3.u64 = kTitleId;
}

// (ULONGLONG* machine_id): Xbox machine IDs start with FA.
REX_HOOK_RAW(__imp__XNetLogonGetMachineID) {
  CountCall("XNetLogonGetMachineID");
  static ::PPCFunc* const original = Xam("XNetLogonGetMachineID", &__imp__XNetLogonGetMachineID);
  if (!Online()) return original(ctx, base);
  if (ctx.r3.u32) StoreBE64(base + ctx.r3.u32, 0xFA00000000000000ull | (kOnlineXuid & 0xFFFFFFFF));
  ctx.r3.u64 = 0;
}

// (caller, const char* host, WSAEVENT, XNDNS** out). The SDK's allocates an XNDNS that failed;
// this fills it with online_server, then signals the event.
REX_HOOK_RAW(__imp__NetDll_XNetDnsLookup) {
  CountCall("NetDll_XNetDnsLookup");
  static ::PPCFunc* const original = Xam("NetDll_XNetDnsLookup", &__imp__NetDll_XNetDnsLookup);
  if (!Online()) {
    if (NetLog()) REXLOG_INFO("[net] XNetDnsLookup('{}')", GuestString(base, ctx.r4.u32, 256));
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
      StoreBE32(base + dns + 8, ServerIp());
    }
  }
  REXLOG_INFO("[net] XNetDnsLookup('{}') -> {}", host, FormatIp(ServerIp()));
  SignalEvent(ctx, base, event);
  ctx.r3.u64 = 0;
}

// (caller, socket, const sockaddr* name, namelen): logged, then the SDK's.
REX_HOOK_RAW(__imp__NetDll_connect) {
  CountCall("NetDll_connect");
  static ::PPCFunc* const original = Xam("NetDll_connect", &__imp__NetDll_connect);
  const u32 socket = ctx.r4.u32, name = ctx.r5.u32;
  original(ctx, base);
  if (NetLog() && name) {
    const u8* sa = base + name;
    REXLOG_INFO("[net] connect(socket {:X}, {}:{}) = {:X}", socket, FormatIp(LoadBE32(sa + 4)),
                (sa[2] << 8) | sa[3], ctx.r3.u32);
  }
}

// ---------------------------------------------------------------------------------------------
// XOnlineGetServiceInfo and XTitleServerCreateEnumerator (app FC). DirtySDK fails NetConn with
// '-svc' without the first; the second is how the game finds EA's redirector.
// ---------------------------------------------------------------------------------------------

// (app, message, arg1, arg2)
REX_HOOK_RAW(__imp__XMsgInProcessCall) {
  CountCall("XMsgInProcessCall");
  static ::PPCFunc* const original = Xam("XMsgInProcessCall", &__imp__XMsgInProcessCall);
  const u32 app = ctx.r3.u32, message = ctx.r4.u32;
  // App F4, which the runtime doesn't have, after the HUT sign-in (message 50001F with a
  // 40-byte request). The runtime answers 0x80070490 (not found) and the game reads a null
  // result; one of its callers takes E_NOTIMPL as an answer, so that is what it gets.
  if (Online() && app == 0xF4) {
    static std::atomic<int> logged{0};
    if (logged++ < 5) {
      REXLOG_INFO("[net] XMsgInProcessCall(app F4, message {:X}, {:X}, {:X}) -> E_NOTIMPL",
                  message, ctx.r5.u32, ctx.r6.u32);
    }
    ctx.r3.u64 = 0x80004001;
    return;
  }
  if (!Online() || app != kXLiveBaseApp || message != kGetServiceInfo) {
    original(ctx, base);
    if (Online()) {
      static std::mutex mutex;
      static std::unordered_map<u64, bool> seen;
      std::lock_guard lock(mutex);
      if (!seen[(u64(app) << 32) | message]) {
        seen[(u64(app) << 32) | message] = true;
        REXLOG_INFO("[net] XMsgInProcessCall(app {:X}, message {:X}) = {:X} (first call)", app,
                    message, ctx.r3.u32);
      }
    }
    return;
  }
  const u32 service = ctx.r5.u32, info = ctx.r6.u32;
  REXLOG_INFO("[net] XOnlineGetServiceInfo(service {:08X}) -> {}:{}", service,
              FormatIp(ServerIp()), kServicePort);
  if (info) {
    // XONLINE_SERVICE_INFO { DWORD dwServiceID; IN_ADDR serviceIP; WORD wServicePort; WORD r; }
    StoreBE32(base + info, service);
    StoreBE32(base + info + 4, ServerIp());
    StoreBE16(base + info + 8, kServicePort);
    StoreBE16(base + info + 10, 0);
  }
  ctx.r3.u64 = 0;
}

// (user, app, open message, close message, private size, items, flags, HANDLE* out)
REX_HOOK_RAW(__imp__XamCreateEnumeratorHandle) {
  CountCall("XamCreateEnumeratorHandle");
  static ::PPCFunc* const original =
      Xam("XamCreateEnumeratorHandle", &__imp__XamCreateEnumeratorHandle);
  const u32 app = ctx.r4.u32, open = ctx.r5.u32, extra = ctx.r7.u32, out = ctx.r10.u32;
  if (!Online() || app != kXLiveBaseApp || open != kTitleServerOpen || !out || extra > 4096) {
    original(ctx, base);
    if (Online()) {
      REXLOG_INFO("[net] XamCreateEnumeratorHandle(app {:X}, message {:X}) = {:X}", app, open,
                  ctx.r3.u32);
    }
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
  REXLOG_INFO("[net] title server enumerator {:X} (private data {} bytes, {} items)", handle,
              extra, ctx.r8.u32);
  ctx.r3.u64 = 0;
}

// (handle, void** out)
REX_HOOK_RAW(__imp__XamGetPrivateEnumStructureFromHandle) {
  CountCall("XamGetPrivateEnumStructureFromHandle");
  static ::PPCFunc* const original = Xam("XamGetPrivateEnumStructureFromHandle",
                                         &__imp__XamGetPrivateEnumStructureFromHandle);
  {
    std::lock_guard lock(g_enum_mutex);
    const auto it = g_enums.find(ctx.r3.u32);
    if (it != g_enums.end()) {
      if (ctx.r4.u32) StoreBE32(base + ctx.r4.u32, it->second.private_data);
      REXLOG_INFO("[net] enumerator {:X}: private data at {:08X}", ctx.r3.u32,
                  it->second.private_data);
      ctx.r3.u64 = 0;
      return;
    }
  }
  original(ctx, base);
}

// (handle, flags, buffer, buffer size, DWORD* items out, XOVERLAPPED*)
REX_HOOK_RAW(__imp__XamEnumerate) {
  CountCall("XamEnumerate");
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
  if (first) {
    std::string hex;
    for (u32 k = 0; k < 48; ++k) hex += std::format("{:02X}", base[private_data + k]);
    REXLOG_INFO("[net] XamEnumerate({:X}, buffer size {}): private data {}", ctx.r3.u32, size,
                hex);
  }
  u32 result = kErrorNoMoreFiles, count = 0;
  if (first && (!buffer || size < kTitleServerInfoSize)) {
    result = kErrorInsufficientBuffer;
  } else if (first) {
    // XTITLE_SERVER_INFO { IN_ADDR inaServer; DWORD dwFlags; CHAR szServerInfo[200]; }: one
    // server, ours, under the name the game asked for.
    u8* item = base + buffer;
    std::memset(item, 0, kTitleServerInfoSize);
    StoreBE32(item, ServerIp());
    // NHL Legacy's private data has the name 24 bytes in (gos-core, digaprod); NBA Jam's at 0.
    const std::string filter = GuestString(base, private_data + kTitleServerNameOffset, 199);
    std::memcpy(item + 8, filter.data(), filter.size());
    result = kErrorSuccess;
    count = 1;
    REXLOG_INFO("[net] title servers '{}' -> {}", filter, FormatIp(ServerIp()));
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
  CountCall("NtClose");
  static ::PPCFunc* const original = [] {
    for (const rex::kernel::ExportEntry& e :
         rex::kernel::GetExports(rex::kernel::ExportModule::kXboxkrnl)) {
      if (e.name == "NtClose" && e.fn != &__imp__NtClose) return e.fn;
    }
    REXLOG_CRITICAL("nhllegacy: the SDK's NtClose isn't in the kernel export table");
    std::abort();
  }();
  if ((ctx.r3.u32 & 0xFFF00000u) == 0xF7E00000u) {
    std::lock_guard lock(g_enum_mutex);
    if (g_enums.erase(ctx.r3.u32)) {
      ctx.r3.u64 = 0;
      return;
    }
  }
  original(ctx, base);
}

// ---------------------------------------------------------------------------------------------
// Tracing: the first calls of the LIVE imports the game uses, with arguments and result, to
// find what the game waits on once signed in (it shows a spinner after Start).
// ---------------------------------------------------------------------------------------------

namespace {

bool TraceThis(const char* name, u32 a, u32 b) {
  static std::mutex mutex;
  static std::unordered_map<std::string, int> seen;
  std::lock_guard lock(mutex);
  return seen[std::format("{} {:X} {:X}", name, a, b)]++ < 3;
}

}  // namespace

// Logs the first three calls per (first two arguments), then runs the SDK's.
#define NHL_TRACE(name)                                                                       \
  REX_HOOK_RAW(__imp__##name) {                                                               \
    CountCall(#name);                                                                         \
    static ::PPCFunc* const original = Xam(#name, &__imp__##name);                            \
    const u32 a[6] = {ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32}; \
    original(ctx, base);                                                                      \
    if (Online() && TraceThis(#name, a[0], a[1])) {                                           \
      REXLOG_INFO("[net] " #name "({:X}, {:X}, {:X}, {:X}, {:X}, {:X}) = {:X}", a[0], a[1],    \
                  a[2], a[3], a[4], a[5], ctx.r3.u32);                                        \
    }                                                                                         \
  }

NHL_TRACE(XMsgStartIORequest)
NHL_TRACE(XMsgStartIORequestEx)
NHL_TRACE(XMsgCancelIORequest)
NHL_TRACE(XamShowSigninUI)
NHL_TRACE(XamShowMessageBoxUIEx)
NHL_TRACE(XamUserReadProfileSettings)
NHL_TRACE(XamUserGetMembershipTierFromXUID)
NHL_TRACE(XamUserGetOnlineCountryFromXUID)
NHL_TRACE(XamUserAreUsersFriends)
NHL_TRACE(XamSessionCreateHandle)
NHL_TRACE(XamContentGetLicenseMask)
NHL_TRACE(NetDll_XnpLogonGetStatus)
NHL_TRACE(NetDll_XNetQosLookup)
NHL_TRACE(NetDll_XNetQosListen)
NHL_TRACE(NetDll_XNetGetOpt)
NHL_TRACE(NetDll_WSARecv)
NHL_TRACE(NetDll_recv)
NHL_TRACE(NetDll_send)
NHL_TRACE(NetDll_select)
NHL_TRACE(NetDll_socket)
NHL_TRACE(NetDll_bind)
NHL_TRACE(NetDll_sendto)
NHL_TRACE(NetDll_recvfrom)
NHL_TRACE(NetDll_WSARecvFrom)
NHL_TRACE(NetDll_ioctlsocket)
NHL_TRACE(NetDll_setsockopt)
NHL_TRACE(NetDll_XNetStartup)
NHL_TRACE(NetDll_WSAStartup)
NHL_TRACE(XamSessionRefObjByHandle)
NHL_TRACE(XamUserGetName)
NHL_TRACE(XamUserGetDeviceContext)

// (listener, match id, DWORD* id out, ULONG_PTR* param out). Online, each listener also gets
// the two notices a console sends on a LIVE sign-in, once, when its queue is empty: the link is
// up (XN_LIVE_LINK_STATE_CHANGED, 1) and the connection is made (XN_LIVE_CONNECTIONCHANGED,
// XONLINE_S_LOGON_CONNECTION_ESTABLISHED). After Start the game polls notifications ~50,000
// times a second, waiting for something the SDK never sends.
REX_HOOK_RAW(__imp__XNotifyGetNext) {
  CountCall("XNotifyGetNext");
  static ::PPCFunc* const original = Xam("XNotifyGetNext", &__imp__XNotifyGetNext);
  const u32 listener = ctx.r3.u32, match = ctx.r4.u32;
  const u32 id_ptr = ctx.r5.u32, param_ptr = ctx.r6.u32;
  original(ctx, base);
  if (!Online() || !id_ptr) return;
  if (ctx.r3.u32) {
    REXLOG_INFO("[net] XNotifyGetNext({:X}) delivered {:08X} param {:08X}", listener,
                LoadBE32(base + id_ptr), param_ptr ? LoadBE32(base + param_ptr) : 0);
    return;
  }
  static constexpr std::array<std::pair<u32, u32>, 2> kLive = {
      {{0x02000003, 1}, {0x02000001, 0x001510F0}}};
  static std::mutex mutex;
  static std::unordered_map<u32, size_t> sent;  // listener -> notices delivered
  std::lock_guard lock(mutex);
  size_t& next = sent[listener];
  while (next < kLive.size() && match && match != kLive[next].first) ++next;
  if (next >= kLive.size()) return;
  const auto [id, param] = kLive[next++];
  StoreBE32(base + id_ptr, id);
  if (param_ptr) StoreBE32(base + param_ptr, param);
  ctx.r3.u64 = 1;
  REXLOG_INFO("[net] XNotifyGetNext({:X}, match {:X}): sent LIVE notice {:08X} param {:08X}",
              listener, match, id, param);
}

// (caller, flags, WSAEVENT, XNQOS** out). The SDK's reports no services; this reports one,
// reached with a good connection, as NBA Jam's does (DirtySDK reads the bandwidth from it).
REX_HOOK_RAW(__imp__NetDll_XNetQosServiceLookup) {
  CountCall("NetDll_XNetQosServiceLookup");
  static ::PPCFunc* const original =
      Xam("NetDll_XNetQosServiceLookup", &__imp__NetDll_XNetQosServiceLookup);
  if (!Online()) return original(ctx, base);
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
  REXLOG_INFO("[net] XNetQosServiceLookup(flags {:X}) -> one service", ctx.r4.u32);
  SignalEvent(ctx, base, event);
  ctx.r3.u64 = 0;
}

// Spike diagnostics: the online front end's rule objects (sub_82EEF4E0) are allocated through
// sub_82E621E0(r3 = size, r8 = heap) and the heap's slot 24; online, after the HUT sign-in, that
// write lands at a null-based address. Logs the heap and its vtable for the first calls.
REX_HOOK_RAW(sub_82E621E0) {
  if (Online()) {
    static std::atomic<int> logged{0};
    const u32 heap = ctx.r8.u32;
    const u32 vtable = heap >= 0x10000 ? LoadBE32(base + heap) : 0;
    if (vtable != 0x8216754C && logged++ < 40) {
      REXLOG_INFO("[net] alloc size {} heap {:08X} vtable {:08X} slot24 {:08X} lr {:08X}",
                  ctx.r3.u32, heap, vtable, vtable ? LoadBE32(base + vtable + 24) : 0,
                  ctx.lr);
    }
  }
  __imp__sub_82E621E0(ctx, base);
}

// Spike diagnostics: OSDK_ROSTER's ROSTER_URL / ROSTER_VER / ROSTER_CSUM go to the roster
// manager (*0x83BFB968, its slot 16) after this reads them; log that function.
REX_HOOK_RAW(sub_82F23D80) {
  if (Online()) {
    const u32 manager = LoadBE32(base + 0x83BFB968);
    const u32 vtable = manager ? LoadBE32(base + manager) : 0;
    REXLOG_INFO("[net] roster check: manager {:08X} vtable {:08X} slot0 {:08X} slot16 {:08X}",
                manager, vtable, vtable ? LoadBE32(base + vtable) : 0,
                vtable ? LoadBE32(base + vtable + 16) : 0);
    // Slot 0 returns manager + 636, whose slot 16 gets (url, version, checksum).
    const u32 sub = manager ? manager + 636 : 0;
    const u32 sub_vtable = sub ? LoadBE32(base + sub) : 0;
    REXLOG_INFO("[net] roster check: sub {:08X} vtable {:08X} slot16 {:08X}", sub, sub_vtable,
                sub_vtable ? LoadBE32(base + sub_vtable + 16) : 0);
  }
  __imp__sub_82F23D80(ctx, base);
}

// sub_82A08100(r3 = roster database, r4 = buffer, r5 = size): the local roster's version
// string, which sub_831E74F8 compares with OSDK_ROSTER's ROSTER_VER.
REX_HOOK_RAW(sub_82A08100) {
  const u32 buffer = ctx.r4.u32;
  __imp__sub_82A08100(ctx, base);
  if (Online() && buffer) {
    REXLOG_INFO("[net] local roster version '{}'", GuestString(base, buffer, 64));
  }
}

// sub_831E74F8(this, url, version, checksum) -> 1 if the roster is current: the version equals
// the local one, the byte at 0x83BEF7B0 + 29 is set, or this's slot 28 says so.
REX_HOOK_RAW(sub_831E74F8) {
  const u32 url = ctx.r4.u32, version = ctx.r5.u32, checksum = ctx.r6.u32;
  __imp__sub_831E74F8(ctx, base);
  if (Online()) {
    REXLOG_INFO("[net] roster current = {} (url '{}', version '{}', checksum '{}', "
                "flag {})",
                ctx.r3.u32, url ? GuestString(base, url, 80) : "", 
                version ? GuestString(base, version, 80) : "",
                checksum ? GuestString(base, checksum, 80) : "",
                base[0x83BEF7B0 + 29]);
  }
}

// sub_831443E8(r3, config, file) -> 1 if OSDK_CUSTOMDATAFILE_CRC_<file slot> differs from the
// file's own CRC (file's slot 8, 64-bit; its slot 36 is the slot number). Logs both.
REX_HOOK_RAW(sub_831443E8) {
  const u32 file = ctx.r5.u32;
  const PPCContext saved = ctx;
  __imp__sub_831443E8(ctx, base);
  if (Online() && file) {
    const u32 result = ctx.r3.u32;
    PPCContext call = saved;
    const u32 vtable = LoadBE32(base + file);
    call.r3.u64 = file;
    {
      PPCContext& ctx = call;
      REX_CALL_INDIRECT_FUNC(LoadBE32(base + vtable + 36));
    }
    const u32 slot = call.r3.u32;
    call.r3.u64 = file;
    {
      PPCContext& ctx = call;
      REX_CALL_INDIRECT_FUNC(LoadBE32(base + vtable + 8));
    }
    REXLOG_INFO("[net] tuner file slot {}: local CRC {} (update needed = {})", slot,
                call.r3.u64, result);
  }
}
