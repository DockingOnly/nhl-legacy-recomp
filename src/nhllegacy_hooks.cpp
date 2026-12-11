// nhllegacy - ReXGlue Recompiled Project

#include "generated/default/nhllegacy_funcs.h"

#include <array>
#include <atomic>
#include <cstring>
#include <format>
#include <functional>
#include <string>
#include <mutex>
#include <thread>
#include <unordered_map>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include "nhllegacy_settings.h"

// ---------------------------------------------------------------------------------------------
// The game's lock-free free-list (sub_827009A8 push, sub_827009C8 pop, sub_82700A10 take all).
//
// The list head is a 32-bit pointer; each node holds the next pointer at a caller-given offset.
// The job system recycles job objects through it (sub_826FD068 pushes a finished job).
//
// On the 360, pop is safe without a counter: lwarx reserves the head, and any store to it by
// another thread clears the reservation, so stwcx. fails even if the head holds the same value
// again. The recompiler turns stwcx. into a compare-exchange on the value, which can't see that.
// Thread A reads head X and next Y; thread B pops X and Y and pushes X back; A's
// compare-exchange still succeeds and makes Y, now owned by B, the head. Two owners of one job
// object then run or clear it twice: live-play crashes in sub_827009C8 (a "next" pointer holding
// code) and calls to guest address 0 in sub_826FD068.
//
// The hooks below hold a lock per list head (picked by address from a fixed table) for all three
// operations, so a pop's read of head and next can't interleave with another pop or take-all.
// They still update the head atomically, in case other code touches it directly.
// ---------------------------------------------------------------------------------------------
namespace {

constexpr size_t kFreeListLockCount = 64;
std::array<std::mutex, kFreeListLockCount> g_freelist_locks;

std::mutex& FreeListLock(u32 head) {
  return g_freelist_locks[(head >> 2) % kFreeListLockCount];
}

bool FreeListLockEnabled() {
  // Read once: changing it while lists are in use would mix locked and unlocked pops.
  static const bool enabled = [] {
    const bool on = nhllegacy::GetSettings().freelist_lock.Get();
    REXLOG_INFO("nhllegacy: free-list lock {}", on ? "on" : "off");
    return on;
  }();
  return enabled;
}

std::atomic<u32>& GuestAtomicU32(u8* base, u32 address) {
  return *reinterpret_cast<std::atomic<u32>*>(base + address + REX_PHYS_HOST_OFFSET(address));
}

}  // namespace

// sub_827009A8(r3 = head, r4 = node, r5 = next offset): node->next = head; head = node.
REX_HOOK_RAW(sub_827009A8) {
  if (!FreeListLockEnabled()) {
    __imp__sub_827009A8(ctx, base);
    return;
  }
  const u32 head = ctx.r3.u32;
  const u32 node = ctx.r4.u32;
  const u32 offset = ctx.r5.u32;
  std::lock_guard lock(FreeListLock(head));
  std::atomic<u32>& head_word = GuestAtomicU32(base, head);
  u32 old_raw = head_word.load();
  for (;;) {
    REX_STORE_U32(node + offset, __builtin_bswap32(old_raw));
    if (head_word.compare_exchange_weak(old_raw, __builtin_bswap32(node))) {
      break;
    }
  }
}

// sub_827009C8(r3 = head, r4 = next offset) -> r3 = node or 0. Clears the node's next field.
REX_HOOK_RAW(sub_827009C8) {
  if (!FreeListLockEnabled()) {
    __imp__sub_827009C8(ctx, base);
    return;
  }
  const u32 head = ctx.r3.u32;
  const u32 offset = ctx.r4.u32;
  std::lock_guard lock(FreeListLock(head));
  std::atomic<u32>& head_word = GuestAtomicU32(base, head);
  u32 old_raw = head_word.load();
  for (;;) {
    const u32 node = __builtin_bswap32(old_raw);
    if (node == 0) {
      ctx.r3.u64 = 0;
      return;
    }
    const u32 next = REX_LOAD_U32(node + offset);
    if (head_word.compare_exchange_weak(old_raw, __builtin_bswap32(next))) {
      REX_STORE_U32(node + offset, 0u);
      ctx.r3.u64 = node;
      return;
    }
  }
}

// sub_82700A10(r3 = head) -> r3 = the whole list; head = 0.
REX_HOOK_RAW(sub_82700A10) {
  if (!FreeListLockEnabled()) {
    __imp__sub_82700A10(ctx, base);
    return;
  }
  const u32 head = ctx.r3.u32;
  std::lock_guard lock(FreeListLock(head));
  ctx.r3.u64 = __builtin_bswap32(GuestAtomicU32(base, head).exchange(0u));
}

// ---------------------------------------------------------------------------------------------
// Load crash diagnostics (2026-12-10).
//
// Pressing A on the Play Now loading screen about 5.5 s into the load crashes MTL at NYR every
// time: sub_8366D088 reads field 56 of a null handle. Its caller passes &handle (object + 116),
// and sub_83697368(r5 = owner, r6 = request, r7 = &handle) polls the request through its vtable
// (+28 = status):
//   status 0      -> +12 is called, returns 0 (pending)
//   status 4      -> handle = +40(), then +16(); returns 1 (done)
//   status 6      -> returns 1 (done) without touching the handle
//   status 7      -> frees *handle (sub_836961a0), returns 2 (failed)
// So a poller that first sees a request at status 6 returns "done" with a null handle. Every
// crash logged so far had status 6, no result (+88 = 0) and no poll that ever took one: the
// request was closed without a result. The caller (sub_82E5D148) handles 2 as a failed item
// (state -1, sub_82E5CEA8, request released), the same path sub_8366D088 takes when it can't
// wrap a result, so with --nhllegacy.load_poll_fix (on by default) "done with a null handle" is
// reported as failed instead of crashing. The hook also logs this poll's results per request
// and handle as they change (--nhllegacy.load_poll_log), and always warns on the null case.
// ---------------------------------------------------------------------------------------------
namespace {

std::mutex g_poll_mutex;
std::unordered_map<u64, u32> g_poll_last;  // (request << 32 | &handle) -> last result
// request -> (&handle, owner, caller) of the poll that took its result (status 4). Always kept:
// it costs a lookup only when a handle goes from null to set.
struct PollTaker {
  u32 handle_addr, owner, caller;
};
std::unordered_map<u32, PollTaker> g_poll_taker;

}  // namespace

REX_HOOK_RAW(sub_83697368) {
  static const bool log_all = nhllegacy::GetSettings().load_poll_log.Get();
  static const bool fix = nhllegacy::GetSettings().load_poll_fix.Get();
  const u32 owner = ctx.r5.u32, request = ctx.r6.u32, handle_addr = ctx.r7.u32;
  const u32 caller = static_cast<u32>(ctx.lr);
  const u32 before = handle_addr ? static_cast<u32>(REX_LOAD_U32(handle_addr)) : 0;
  __imp__sub_83697368(ctx, base);
  const u32 result = ctx.r3.u32;
  const u32 after = handle_addr ? static_cast<u32>(REX_LOAD_U32(handle_addr)) : 0;
  const bool null_done = result == 1 && after == 0;
  if (before == 0 && after != 0) {
    std::lock_guard lock(g_poll_mutex);
    g_poll_taker[request] = {handle_addr, owner, caller};
  }
  if (!log_all && !null_done) return;
  const u32 vtable = request ? static_cast<u32>(REX_LOAD_U32(request)) : 0;
  const auto thread = std::hash<std::thread::id>{}(std::this_thread::get_id()) & 0xFFFF;
  std::lock_guard lock(g_poll_mutex);
  if (null_done) {
    // Status (+72) and result (+88) of the request; who took the result, if anyone did.
    const auto taker = g_poll_taker.find(request);
    REXLOG_WARN("nhllegacy: load poll done with a null handle: request={:08X} vtable={:08X} "
                "status={} result={:08X} owner={:08X} &handle={:08X} caller={:08X} thread={:04X}; "
                "taken by {}",
                request, vtable, static_cast<u32>(REX_LOAD_U32(request + 72)),
                static_cast<u32>(REX_LOAD_U32(request + 88)), owner, handle_addr, caller, thread,
                taker == g_poll_taker.end()
                    ? std::string("nobody seen")
                    : std::format("&handle={:08X} owner={:08X} caller={:08X} (now {:08X})",
                                  taker->second.handle_addr, taker->second.owner,
                                  taker->second.caller,
                                  static_cast<u32>(REX_LOAD_U32(taker->second.handle_addr))));
    if (fix) {
      REXLOG_WARN("nhllegacy: load poll fix: reporting the request as failed (2)");
      ctx.r3.u64 = 2;
    }
    return;
  }
  const u64 key = static_cast<u64>(request) << 32 | handle_addr;
  auto [it, inserted] = g_poll_last.try_emplace(key, result);
  if (inserted || it->second != result || before != after) {
    it->second = result;
    REXLOG_INFO("nhllegacy: load poll request={:08X} vtable={:08X} owner={:08X} &handle={:08X} "
                "handle {:08X}->{:08X} result={} caller={:08X} thread={:04X}",
                request, vtable, owner, handle_addr, before, after, result, caller, thread);
  }
}

// ---------------------------------------------------------------------------------------------
// The game's printf (sub_83076D88, the C runtime's, writing to stdout). The retail game still
// calls it on fatal errors, e.g. the video allocator's (sub_828A10C8) "XenonVideoAllocator memory
// allocation failed, size %d, type %s" before it breaks, but the output goes nowhere. This copies
// each message to the log. Only integer and string conversions are formatted; arguments are the
// varargs in r4-r10 (one register each, doubles included).
// ---------------------------------------------------------------------------------------------
namespace {

std::string GuestString(u8* base, u32 address, size_t limit = 512) {
  std::string s;
  if (!address) return "(null)";
  for (size_t i = 0; i < limit; ++i) {
    const char c = static_cast<char>(REX_LOAD_U8(address + static_cast<u32>(i)));
    if (!c) break;
    s += c;
  }
  return s;
}

std::string FormatGuestPrintf(PPCContext& ctx, u8* base, const std::string& fmt) {
  const u64 args[] = {ctx.r4.u64, ctx.r5.u64, ctx.r6.u64, ctx.r7.u64,
                      ctx.r8.u64, ctx.r9.u64, ctx.r10.u64};
  size_t next = 0;
  auto arg = [&]() -> u64 { return next < std::size(args) ? args[next++] : 0; };
  std::string out;
  for (size_t i = 0; i < fmt.size(); ++i) {
    if (fmt[i] != '%') { out += fmt[i]; continue; }
    size_t j = i + 1;
    while (j < fmt.size() && std::strchr("-+ #0123456789.*", fmt[j])) {
      if (fmt[j] == '*') arg();
      ++j;
    }
    while (j < fmt.size() && std::strchr("hlLqjzt", fmt[j])) ++j;
    if (j >= fmt.size()) break;
    switch (fmt[j]) {
      case '%': out += '%'; break;
      case 'd': case 'i': out += std::to_string(static_cast<int32_t>(arg())); break;
      case 'u': out += std::to_string(static_cast<u32>(arg())); break;
      case 'x': out += std::format("{:x}", static_cast<u32>(arg())); break;
      case 'X': out += std::format("{:X}", static_cast<u32>(arg())); break;
      case 'p': out += std::format("{:08X}", static_cast<u32>(arg())); break;
      case 'c': out += static_cast<char>(arg()); break;
      case 's': out += GuestString(base, static_cast<u32>(arg())); break;
      default: arg(); out += "(?)"; break;  // floats and the rest
    }
    i = j;
  }
  while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
  return out;
}

}  // namespace

REX_HOOK_RAW(sub_83076D88) {
  static const bool on = nhllegacy::GetSettings().game_print_log.Get();
  // The boot prints one "Pre-allocator memory allocation (using malloc() instead)" line per
  // early allocation (about a thousand), so each format string is logged 5 times at most.
  constexpr int kMaxCopies = 5;
  static std::mutex mutex;
  static std::unordered_map<u32, int> copies;
  const u32 fmt = ctx.r3.u32;
  if (on && fmt) {
    int n;
    {
      std::lock_guard lock(mutex);
      n = ++copies[fmt];
    }
    if (n <= kMaxCopies) {
      REXLOG_WARN("game: {}{}", FormatGuestPrintf(ctx, base, GuestString(base, fmt)),
                  n == kMaxCopies ? " (later copies of this message aren't logged)" : "");
    }
  }
  __imp__sub_83076D88(ctx, base);
}
