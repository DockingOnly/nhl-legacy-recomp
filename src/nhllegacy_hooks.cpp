// nhllegacy - ReXGlue Recompiled Project

#include "generated/default/nhllegacy_funcs.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <synchapi.h>
#include <immintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "Synchronization.lib")  // WaitOnAddress

#include <rex/kernel/export.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include "nhllegacy_settings.h"

namespace nhllegacy {
void WidenViewList(uint8_t* base, uint32_t src_addr);  // nhllegacy_aspect.cpp
void FrameTimeOnSwap();    // nhllegacy_frametime.cpp
void FrameTimeOnSwapDone();
void PerfOnSwap();         // nhllegacy_perf.cpp
void FrameTimeOnVblank();
void VblankLockOnGuestVblank();  // nhllegacy_vblank.cpp
bool FrameTimeEnabled();
int64_t FrameTimeNow();
void FrameTimeOnRingWait(int64_t start);
void FrameTimeOnCut(u32 reason, bool stepped);
}  // namespace nhllegacy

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
//
// 2026-12-11: the cancelled requests are a symptom of GlobalPP running out during loads, which
// the read throttle below (--nhllegacy.read_mbps) prevents; the fix stays on as a safety net.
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

// ---------------------------------------------------------------------------------------------
// Heap tracking (--nhllegacy.heap_log, 2026-12-11).
//
// Winter Classic intermittently stops in the game's own out-of-memory break: the video allocator
// (sub_828A10C8, XenonVideoAllocator) gets null from its category heap and calls DbgBreakPoint
// ("XenonVideoAllocator memory allocation failed, size 176425, type Normal, MEMCAT_VIDEO"). The
// allocation path:
//   sub_828A10C8(r3 = allocator, r4 = size, r5 = name or null, r6 = XALLOC attributes)
//     sub_82E53E80(r3 = size, r4 = category, r5 = name, r6 = flags, r7 = alignment, ...)
//       sub_82714370 -> sub_827136F8(r3 = heap object, r4 = size, ...)
//   sub_82714390(r3 = pointer)                                    free, any heap
// sub_827136F8 tries the heap object's sub-allocators in turn (count at +12, objects at +16).
// Category 30's heap object ("VIDEO") has three: VideoNL (EF4DF000-FD2DF000, sub_828A63B8, which
// only takes requests with flag 0x10, i.e. physical memory), GlobalSBA (small blocks) and
// GlobalPP (A33D0080-ADED0000, 179 MB, the game's general heap). The failing request
// (sub_83069300, the D3D runtime creating a resource, attributes 24830000) is not physical, so
// it is served from GlobalPP: it is GlobalPP that is full, not VideoNL.
//
// sub_827136F8 sees every heap allocation; the hooks above it only leave a per-thread note of
// the name, category and callers. Blocks in each tracked region are kept in a map until freed.
// The live totals are logged every 5 s (every second while they move); at each new 16 MB high,
// and when any allocation fails, the live blocks are logged by category and by name and caller.
// ---------------------------------------------------------------------------------------------
namespace {

bool HeapLogEnabled() {
  static const bool on = nhllegacy::GetSettings().heap_log.Get();
  return on;
}

// The game's category names: a table of string pointers, indexed by category.
constexpr u32 kCategoryNames = 0x83A56F50;
constexpr u32 kCategoryCount = 64;

struct AllocNote {
  u32 name = 0;  // guest string, or 0
  u32 category = 0xFFFFFFFF;
  u32 callers[4] = {};  // guest return addresses, innermost first
  int depth = 0;        // nesting of the hooks below, so inner calls don't overwrite the note
};
thread_local AllocNote t_alloc_note;

struct Block {
  u32 size;
  u32 category;
  u32 callers[4];
  std::string name;  // copied at allocation: the game frees some name strings later
};

struct Region {
  const char* label;
  u32 start, end;
  // Ordered, so a block inside a live block (a pool's own sub-allocation) can be found and left
  // out: the pool's block already counts those bytes.
  std::map<u32, Block> live;
  u64 live_bytes = 0, peak_bytes = 0;
  u64 allocs = 0, frees = 0, nested = 0;
  u64 next_high = 16ull << 20;
  u64 line_alloc_bytes = 0, line_free_bytes = 0, line_live_bytes = 0;
  std::chrono::steady_clock::time_point last_line{};
};

struct HeapState {
  std::mutex mutex;
  // Ranges from the game's compiled memory config (the boot printout and the heap objects).
  std::array<Region, 2> regions{{{"VideoNL", 0xEF4DF000, 0xFD2DF000},
                                 {"GlobalPP", 0xA33D0080, 0xADED0000}}};
  u64 failures = 0;
  Region* Find(u32 ptr) {
    for (Region& r : regions) {
      if (ptr >= r.start && ptr < r.end) return &r;
    }
    return nullptr;
  }
};
HeapState& Heaps() {
  static HeapState state;
  return state;
}

// A guest string for a log line, or "-"; anything that isn't printable ASCII is shown as "?".
std::string LogName(u8* base, u32 address) {
  if (!address) return "-";
  std::string s = GuestString(base, address, 64);
  for (char& c : s) {
    if (c < 0x20 || c > 0x7E) c = '?';
  }
  return s;
}

std::string CategoryName(u8* base, u32 category) {
  if (category >= kCategoryCount) return "?";
  return LogName(base, static_cast<u32>(REX_LOAD_U32(kCategoryNames + category * 4)));
}

// The caller chain from a hooked function's entry: lr, then the saved LR of each frame up the
// back chain (the 360 compilers store it at back_chain - 8).
void GuestCallers(PPCContext& ctx, u8* base, u32 (&out)[4]) {
  out[0] = static_cast<u32>(ctx.lr);
  u32 frame = ctx.r1.u32;
  for (int i = 1; i < 4; ++i) {
    // Only follow frames just above this one: a stack is contiguous, and this never reads
    // outside it.
    const u32 next = frame ? static_cast<u32>(REX_LOAD_U32(frame)) : 0;
    if (next <= frame || next - ctx.r1.u32 > 0x100000 || (next & 3)) {
      out[i] = 0;
      frame = 0;
      continue;
    }
    frame = next;
    out[i] = static_cast<u32>(REX_LOAD_U32(frame - 8));
  }
}

void LogRegion(u8* base, Region& r, const char* why, size_t top) {
  struct Group {
    u64 bytes = 0;
    u32 blocks = 0;
    u32 largest = 0;
  };
  std::unordered_map<u32, Group> by_category;
  std::unordered_map<std::string, Group> groups;
  for (const auto& [ptr, b] : r.live) {
    auto add = [&](Group& g) {
      g.bytes += b.size;
      ++g.blocks;
      g.largest = std::max(g.largest, b.size);
    };
    add(by_category[b.category]);
    add(groups[std::format("{} [{}] {:08X}<{:08X}<{:08X}<{:08X}", b.name,
                           CategoryName(base, b.category), b.callers[0], b.callers[1],
                           b.callers[2], b.callers[3])]);
  }
  REXLOG_WARN("nhllegacy: heap {} {}: live {:.1f} MB of {:.1f} MB in {} blocks (peak {:.1f} MB, "
              "allocs {}, frees {}, nested allocations left out {})",
              r.label, why, r.live_bytes / 1048576.0, (r.end - r.start) / 1048576.0,
              r.live.size(), r.peak_bytes / 1048576.0, r.allocs, r.frees, r.nested);
  auto sorted = [](auto& map) {
    std::vector<std::pair<typename std::decay_t<decltype(map)>::key_type, Group>> v(map.begin(),
                                                                                    map.end());
    std::sort(v.begin(), v.end(),
              [](const auto& a, const auto& b) { return a.second.bytes > b.second.bytes; });
    return v;
  };
  for (const auto& [cat, g] : sorted(by_category)) {
    if (g.bytes < (256u << 10)) break;
    REXLOG_WARN("nhllegacy: heap {}   {:8.2f} MB {:6} blocks  category {} {}", r.label,
                g.bytes / 1048576.0, g.blocks, static_cast<int>(cat), CategoryName(base, cat));
  }
  const auto by_group = sorted(groups);
  for (size_t i = 0; i < std::min(top, by_group.size()); ++i) {
    const auto& [key, g] = by_group[i];
    REXLOG_WARN("nhllegacy: heap {}   {:8.2f} MB {:6} blocks (largest {:9}) {}", r.label,
                g.bytes / 1048576.0, g.blocks, g.largest, key);
  }
}

// Guest memory as hex words, 8 per line.
void LogGuestWords(u8* base, const char* what, u32 address, u32 bytes) {
  for (u32 off = 0; off < bytes; off += 32) {
    std::string line;
    for (u32 i = off; i < std::min(bytes, off + 32); i += 4) {
      line += std::format(" {:08X}", static_cast<u32>(REX_LOAD_U32(address + i)));
    }
    REXLOG_WARN("nhllegacy: heap {} {:08X}+{:03X}:{}", what, address, off, line);
  }
}

// The heap object at a failure: its header, and the start of each sub-allocator.
void LogHeapObject(u8* base, u32 heap) {
  LogGuestWords(base, "object", heap, 0xA0);
  const u32 count = static_cast<u32>(REX_LOAD_U32(heap + 12));
  for (u32 i = 0; i < count && i < 8; ++i) {
    const u32 sub = static_cast<u32>(REX_LOAD_U32(heap + 16 + i * 4));
    if (sub) LogGuestWords(base, "sub-allocator", sub, 0x100);
  }
}

// RAII note for the hooks that only describe an allocation.
struct NoteScope {
  NoteScope(PPCContext& ctx, u8* base, u32 name, u32 category) {
    AllocNote& n = t_alloc_note;
    if (n.depth++ == 0) {
      n.name = name;
      n.category = category;
      GuestCallers(ctx, base, n.callers);
    } else {
      if (n.category == 0xFFFFFFFF) n.category = category;
      if (!n.name) n.name = name;
    }
  }
  ~NoteScope() {
    AllocNote& n = t_alloc_note;
    if (--n.depth == 0) n = AllocNote{};
  }
};

}  // namespace

REX_HOOK_RAW(sub_828A10C8) {
  if (!HeapLogEnabled()) {
    __imp__sub_828A10C8(ctx, base);
    return;
  }
  NoteScope note(ctx, base, ctx.r5.u32, 0xFFFFFFFF);
  __imp__sub_828A10C8(ctx, base);
}

REX_HOOK_RAW(sub_82E53E80) {
  if (!HeapLogEnabled()) {
    __imp__sub_82E53E80(ctx, base);
    return;
  }
  NoteScope note(ctx, base, ctx.r5.u32, ctx.r4.u32);
  __imp__sub_82E53E80(ctx, base);
}

REX_HOOK_RAW(sub_827136F8) {
  if (!HeapLogEnabled()) {
    __imp__sub_827136F8(ctx, base);
    return;
  }
  const u32 heap = ctx.r3.u32;
  const u32 size = ctx.r4.u32;
  const AllocNote note = t_alloc_note;
  u32 callers[4];
  if (note.depth) {
    std::copy(std::begin(note.callers), std::end(note.callers), callers);
  } else {
    GuestCallers(ctx, base, callers);
  }
  __imp__sub_827136F8(ctx, base);
  const u32 ptr = ctx.r3.u32;
  HeapState& s = Heaps();
  if (ptr == 0) {
    std::lock_guard lock(s.mutex);
    if (++s.failures > 3) return;
    REXLOG_WARN("nhllegacy: heap allocation failed: size {} category {} {} name {} heap object "
                "{:08X} callers {:08X}<{:08X}<{:08X}<{:08X}",
                size, static_cast<int>(note.category), CategoryName(base, note.category),
                LogName(base, note.name), heap, callers[0], callers[1], callers[2], callers[3]);
    for (Region& r : s.regions) LogRegion(base, r, "at failure", 40);
    if (s.failures == 1) LogHeapObject(base, heap);
    return;
  }
  std::lock_guard lock(s.mutex);
  Region* r = s.Find(ptr);
  if (!r) return;
  if (auto above = r->live.upper_bound(ptr); above != r->live.begin()) {
    const auto& [start, block] = *std::prev(above);
    if (start != ptr && ptr - start < block.size) {
      ++r->nested;
      return;
    }
  }
  auto [it, inserted] = r->live.try_emplace(ptr);
  if (!inserted) r->live_bytes -= it->second.size;  // freed by a path this doesn't see
  it->second = Block{size, note.category, {}, LogName(base, note.name)};
  std::copy(std::begin(callers), std::end(callers), it->second.callers);
  r->live_bytes += size;
  r->peak_bytes = std::max(r->peak_bytes, r->live_bytes);
  r->line_alloc_bytes += size;
  ++r->allocs;
  // A timeline line every 5 s, or every second while the total moves by 1 MB or more.
  const auto now = std::chrono::steady_clock::now();
  const u64 moved = r->live_bytes > r->line_live_bytes ? r->live_bytes - r->line_live_bytes
                                                       : r->line_live_bytes - r->live_bytes;
  if (now - r->last_line >= std::chrono::seconds(5) ||
      (now - r->last_line >= std::chrono::seconds(1) && moved >= (1u << 20))) {
    REXLOG_INFO("nhllegacy: heap {} live {:.1f} MB in {} blocks (+{:.1f} MB -{:.1f} MB; allocs "
                "{}, frees {})",
                r->label, r->live_bytes / 1048576.0, r->live.size(),
                r->line_alloc_bytes / 1048576.0, r->line_free_bytes / 1048576.0, r->allocs,
                r->frees);
    r->last_line = now;
    r->line_alloc_bytes = r->line_free_bytes = 0;
    r->line_live_bytes = r->live_bytes;
  }
  if (r->live_bytes >= r->next_high) {
    while (r->next_high <= r->live_bytes) r->next_high += 16ull << 20;
    LogRegion(base, *r, "new high", 25);
  }
}

REX_HOOK_RAW(sub_82714390) {
  if (HeapLogEnabled()) {
    const u32 ptr = ctx.r3.u32;
    HeapState& s = Heaps();
    std::lock_guard lock(s.mutex);
    if (Region* r = ptr ? s.Find(ptr) : nullptr) {
      if (auto it = r->live.find(ptr); it != r->live.end()) {
        r->live_bytes -= it->second.size;
        r->line_free_bytes += it->second.size;
        r->live.erase(it);
        ++r->frees;
      }
    }
  }
  __imp__sub_82714390(ctx, base);
}

// ---------------------------------------------------------------------------------------------
// Read throttle (--nhllegacy.read_mbps, default 60, 2026-12-11).
//
// GlobalPP fills during the Winter Classic load with file images (rendering/*.rx2 and the
// loader's read buffers) that wait to be turned into textures: the loader reads faster than the
// workers consume. On the console a read takes real time; here it is a memory copy. Without a
// limit, 7 of 13 Winter Classic match loads crashed (the D3D resource above failing in
// GlobalPP) and nearly every load had cancelled requests (the load poll fix); with 30, 60 or
// 120 MB/s, 17 of 17 loaded with neither. 60 keeps a margin and costs about a second per load
// (a match load reads about 67 MB). Each read is charged against one shared bandwidth budget
// (a single device) before it runs; reads keep their order, only their start is delayed.
//
// The budget may run ahead by read_burst_mb (default 16, 2026-12-13): a device idle long enough
// takes that much at once, as a drive's cache would, so a menu screen's few MB come without
// delay and a 28 MB screen (the jersey screen) or a match load wait about a quarter second less.
// The crashing loads had 56 MB of unconverted files in GlobalPP against 12 MB in a passing one,
// so 16 MB of head start stays inside the margin.
// ---------------------------------------------------------------------------------------------
namespace {

::PPCFunc* KernelExport(const char* name, ::PPCFunc* self) {
  ::PPCFunc* found = nullptr;
  for (const rex::kernel::ExportEntry& e :
       rex::kernel::GetExports(rex::kernel::ExportModule::kXboxkrnl)) {
    if (e.name == name) found = e.fn;
  }
  if (!found || found == self) {
    REXLOG_CRITICAL("nhllegacy: the SDK's {} isn't in the kernel export table", name);
    std::abort();
  }
  return found;
}

// --nhllegacy.read_log: reads by thread, every 5 s.
struct ReadStats {
  u64 count = 0, bytes = 0, largest = 0, waited_us = 0, longest_wait_us = 0;
};

std::string ThreadName() {
  thread_local std::string name = [] {
    PWSTR desc = nullptr;
    std::string out;
    if (SUCCEEDED(GetThreadDescription(GetCurrentThread(), &desc)) && desc) {
      for (PWSTR c = desc; *c; ++c) out.push_back(*c < 128 ? static_cast<char>(*c) : '?');
      LocalFree(desc);
    }
    return out.empty() ? std::format("t{}", GetCurrentThreadId()) : out;
  }();
  return name;
}

void LogRead(u32 bytes, u64 waited_us) {
  static const bool on = nhllegacy::GetSettings().read_log.Get();
  if (!on) return;
  using clock = std::chrono::steady_clock;
  static std::mutex mutex;
  static std::map<std::string, ReadStats> stats;
  static clock::time_point window_start = clock::now();
  std::lock_guard lock(mutex);
  ReadStats& s = stats[ThreadName()];
  ++s.count;
  s.bytes += bytes;
  s.largest = std::max<u64>(s.largest, bytes);
  s.waited_us += waited_us;
  s.longest_wait_us = std::max(s.longest_wait_us, waited_us);
  const auto now = clock::now();
  if (now - window_start < std::chrono::seconds(5)) return;
  for (const auto& [name, t] : stats) {
    REXLOG_INFO("nhllegacy: reads: {}: {} reads, {:.2f} MB, largest {} KB, held {:.1f} ms "
                "(longest {:.1f} ms)",
                name, t.count, t.bytes / 1048576.0, t.largest / 1024, t.waited_us / 1000.0,
                t.longest_wait_us / 1000.0);
  }
  stats.clear();
  window_start = now;
}

// Waits until the device would have delivered `bytes` more at read_mbps.
void ThrottleRead(u32 bytes) {
  static const u32 mbps = nhllegacy::GetSettings().read_mbps.Get();
  static const auto burst = std::chrono::nanoseconds(
      static_cast<u64>(nhllegacy::GetSettings().read_burst_mb.Get()) * 1048576 * 1000 /
      std::max<u32>(mbps, 1));
  if (!mbps || !bytes) {
    LogRead(bytes, 0);
    return;
  }
  using clock = std::chrono::steady_clock;
  static std::mutex mutex;
  static clock::time_point device_free{};
  static u64 window_bytes = 0;
  static clock::time_point window_start = clock::now();
  const auto cost = std::chrono::nanoseconds(static_cast<u64>(bytes) * 1000 / mbps);
  clock::time_point done;
  {
    std::lock_guard lock(mutex);
    const auto now = clock::now();
    // An idle device banks up to `burst` of credit: its clock may sit that far in the past.
    device_free = std::max(device_free, now - burst) + cost;
    done = device_free;
    window_bytes += bytes;
    if (now - window_start >= std::chrono::seconds(5)) {
      REXLOG_INFO("nhllegacy: read throttle: {:.1f} MB read in the last {:.1f} s (limit {} MB/s)",
                  window_bytes / 1048576.0,
                  std::chrono::duration<double>(now - window_start).count(), mbps);
      window_bytes = 0;
      window_start = now;
    }
  }
  const auto before = clock::now();
  std::this_thread::sleep_until(done);
  LogRead(bytes, done > before ? std::chrono::duration_cast<std::chrono::microseconds>(
                                     done - before).count()
                               : 0);
}

}  // namespace


// NtReadFile(r3 = handle, r4 = event, r5 = APC, r6 = APC context, r7 = IO status, r8 = buffer,
// r9 = length, r10 = offset). NtReadFileScatter has the same layout with a segment list in r8.
REX_HOOK_RAW(__imp__NtReadFile) {
  static ::PPCFunc* const original = KernelExport("NtReadFile", &__imp__NtReadFile);
  ThrottleRead(ctx.r9.u32);
  original(ctx, base);
}

REX_HOOK_RAW(__imp__NtReadFileScatter) {
  static ::PPCFunc* const original =
      KernelExport("NtReadFileScatter", &__imp__NtReadFileScatter);
  ThrottleRead(ctx.r9.u32);
  original(ctx, base);
}

// ---------------------------------------------------------------------------------------------
// Swap tracking (--nhllegacy.swap_log, 2026-12-11). Live the Life's Create Pro stalls after
// "Apply Changes and Continue": the GPU sits in a WAIT_REG_MEM for the word at
// device[+11028]+4 to read 0, and the render thread spins waiting for ring-buffer space.
//
// The game's D3D swap (sub_827F0F38, r3 = device, r4 = front buffer) with no front buffer is a
// blocking swap: the GPU sets SCRATCH_REG1 (that word) to 1, raises an interrupt whose callback
// is sub_827F0D88 (r3 = front buffer | interval << 8 | flags), then waits for the word to read 0.
// The callback clears it at once, or queues the swap (device +16980, head +17108, tail +17112)
// for a later vblank; the vblank handler sub_827F0C58 (r3 = device) counts vblanks (+16952) and
// clears the word for each queued swap whose target vblank has come.
// ---------------------------------------------------------------------------------------------
namespace {

bool SwapLogEnabled() {
  static const bool on = nhllegacy::GetSettings().swap_log.Get();
  return on;
}

std::atomic<u32> g_swap_device{0};

std::string SwapState(u8* base, u32 device) {
  if (!device) return "device unknown";
  const u32 block = static_cast<u32>(REX_LOAD_U32(device + 11028));
  return std::format("vblank={} last_target={} mode={} queue {}..{} word={:08X}",
                     static_cast<u32>(REX_LOAD_U32(device + 16952)),
                     static_cast<u32>(REX_LOAD_U32(device + 16960)),
                     static_cast<u32>(REX_LOAD_U32(device + 16972)),
                     static_cast<u32>(REX_LOAD_U32(device + 17108)),
                     static_cast<u32>(REX_LOAD_U32(device + 17112)),
                     block ? static_cast<u32>(REX_LOAD_U32(block + 4)) : 0u);
}

}  // namespace

namespace nhllegacy {
bool FullscreenMoviePlaying();  // nhllegacy_vp6.cpp
}

namespace {

// While a full-screen movie plays at 60 the game draws a frame in about a millisecond, so it
// issues two swaps back to back, then waits on the GPU: the host shows whichever frame is newest
// at each refresh and drops the first of the pair (31 new frames a second on screen,
// 2026-12-13). On the console the next frame couldn't start until the display let go of a
// buffer. So while one plays, a blocking swap goes out only once a guest vblank has passed since
// the last one.
bool PaceMovieSwaps() {
  const auto& settings = nhllegacy::GetSettings();
  return settings.force_60fps.Get() && settings.movie_interpolation.Get() &&
         nhllegacy::FullscreenMoviePlaying();
}

std::atomic<u32> g_paced_vblank{0};

void WaitForNextVblank(u8* base, u32 device) {
  const auto start = std::chrono::steady_clock::now();
  const u32 last = g_paced_vblank.load();
  u32 vblank = static_cast<u32>(REX_LOAD_U32(device + 16952));
  while (vblank == last &&
         std::chrono::steady_clock::now() - start < std::chrono::milliseconds(20)) {
    std::this_thread::sleep_for(std::chrono::microseconds(200));
    vblank = static_cast<u32>(REX_LOAD_U32(device + 16952));
  }
  g_paced_vblank.store(vblank);
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// The flip queue (--nhllegacy.flip_queue, 2026-12-13). A blocking swap (sub_827F0F38) puts this in
// the device's command buffer: SCRATCH_REG1 = 1 (written back to a word in memory, the "flip
// pending" flag), a wait for that word to read 1, the swap itself (sub_827EDBA8: its interrupt
// runs the swap callback sub_827F0D88, which queues the flip for a vblank), then a WAIT_REG_MEM
// for the word to read 0. The vblank handler clears the word when it flips. So the GPU stops after
// every swap until the frame is on screen, and the whole next frame has to go through the SDK's
// command processor within one refresh after that: on the console the stall kept the GPU off the
// buffer being scanned out, here it only takes away the overlap. Profiled on a 9800X3D with the
// guest vblank at 240: the command processor spent ~30% of the time in that wait and was never
// short of commands; any frame that took it over a refresh missed its vblank, which at 120 fps on
// a slower CPU dropped a frame.
//
// With the queue the trailing wait becomes a NOP and the same wait goes in front of the NEXT swap's
// "flip pending" write instead: the command processor works on frame N+1 while frame N waits for
// its flip, and only N+1's own swap waits for N's flip, so a swap's target vblank is still
// counted from the flip before it. The SDK copies the front buffer when it handles the swap, so
// nothing on the host reads the buffer the next frame resolves into. Commands are only rewritten
// before the game hands them to the GPU (no ring submission, sub_827ED650, since the swap packet).
// ---------------------------------------------------------------------------------------------
namespace {

constexpr u32 kPm4WaitRegMem = 0xC0043C00;  // type 3, WAIT_REG_MEM, 5 dwords
constexpr u32 kPm4Nop5 = 0xC0041000;        // type 3, NOP, 5 dwords
constexpr u32 kWaitMemoryEqual = 0x13;

thread_local u32 t_ring_submits = 0;          // sub_827ED650 calls on this thread
thread_local u32 t_ring_submits_at_swap = 0;  // ... when the last swap packet was written
std::atomic<u32> g_flip_wait_owed{0};  // the flip word's address (with its endian bits), or 0
std::atomic<u64> g_flip_queue_frames{0}, g_flip_queue_skipped{0};

// Writes WAIT_REG_MEM (memory word `word` == 0) at the device's command cursor, after making room
// the way the game does (sub_827ED9A8 submits the segment when the cursor is past its limit).
void EmitFlipWait(PPCContext& ctx, u8* base, u32 device, u32 word) {
  if (static_cast<u32>(REX_LOAD_U32(device + 48)) > static_cast<u32>(REX_LOAD_U32(device + 56))) {
    const PPCContext saved = ctx;
    ctx.r3.u64 = device;
    sub_827ED9A8(ctx, base);
    ctx = saved;
  }
  u32 cursor = static_cast<u32>(REX_LOAD_U32(device + 48));
  for (u32 dword : {kPm4WaitRegMem, kWaitMemoryEqual, word, 0u, 0xFFFFFFFFu, 0x100u}) {
    cursor += 4;
    REX_STORE_U32(cursor, dword);
  }
  REX_STORE_U32(device + 48, cursor);
}

// After a blocking swap: turns its trailing flip wait into a NOP and owes it to the next swap.
void QueueFlipWait(u8* base, u32 device) {
  const u32 end = static_cast<u32>(REX_LOAD_U32(device + 48));
  const u32 word = static_cast<u32>(REX_LOAD_U32(end - 12));
  const bool found = static_cast<u32>(REX_LOAD_U32(end - 20)) == kPm4WaitRegMem &&
                     static_cast<u32>(REX_LOAD_U32(end - 16)) == kWaitMemoryEqual &&
                     static_cast<u32>(REX_LOAD_U32(end - 8)) == 0 &&
                     static_cast<u32>(REX_LOAD_U32(end - 4)) == 0xFFFFFFFFu &&
                     static_cast<u32>(REX_LOAD_U32(end)) == 0x100u;
  if (!found || t_ring_submits != t_ring_submits_at_swap) {
    // Not the expected tail, or the commands may already be with the GPU: leave them as they are.
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true)) {
      REXLOG_WARN("nhllegacy: flip queue: swap left as it was ({})",
                  found ? "the commands were already submitted" : "no flip wait at its end");
    }
    ++g_flip_queue_skipped;
    return;
  }
  REX_STORE_U32(end - 20, kPm4Nop5);
  for (u32 at = end - 16; at <= end; at += 4) REX_STORE_U32(at, 0u);
  g_flip_wait_owed.store(word);
  if (g_flip_queue_frames++ == 0) {
    REXLOG_INFO("nhllegacy: flip queue: on (flip word {:08X})", word);
  }
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// Low latency (--nhllegacy.low_latency, M4 input latency, 2026-12-15). The game's main thread
// reads the pads and simulates a frame; the render thread draws it and swaps, then spends most
// of its time (84% at 120 fps) waiting for room in the command buffers while the GPU works
// through the frame before. So a swap reached the GPU about 15 ms after it was made, a frame and
// a half, and the pads had been read 8 ms before that: 34.7 ms from pad read to screen at 120 fps
// in a window, 59.3 at 60 (frame_log's latency line). Now the render thread waits after its swap
// until the GPU has reached it (the swap callback); the main thread, which waits for the render
// thread to take each frame, reads the pads that much later: 26.9 and 43.5 ms, with fewer late
// frames and every frame reaching the screen. The swap's segment is handed to the GPU first
// (sub_827ED9A8, as the game does when a segment fills), or the GPU could never reach it.
// Tried and dropped: waiting for the swap before (no change), and waiting on until the frame
// before has flipped (1.4 ms less, but the present then waits for the host GPU to draw the
// frame, and frames came late).
// ---------------------------------------------------------------------------------------------
namespace {

std::atomic<u32> g_blocking_swaps{0};       // blocking swaps the game made
std::atomic<u32> g_blocking_swaps_done{0};  // ... whose swap callback ran
static_assert(sizeof(g_blocking_swaps_done) == sizeof(u32));  // WaitOnAddress reads it as a u32

void HoldForGpu(PPCContext& ctx, u8* base, u32 device, u32 swap) {
  u32 done = g_blocking_swaps_done.load();
  // Until the GPU has reached a first swap (boot), there is nothing to keep up with.
  if (done == 0) return;
  const PPCContext saved = ctx;
  ctx.r3.u64 = device;
  sub_827ED9A8(ctx, base);
  ctx = saved;
  const auto start = std::chrono::steady_clock::now();
  while (static_cast<i32>(done - swap) < 0) {
    // The callback notifies; the timeout only guards against a swap the GPU never reaches.
    if (std::chrono::steady_clock::now() - start > std::chrono::milliseconds(100)) {
      static std::atomic<u32> timeouts{0};
      if (timeouts++ < 3) {
        REXLOG_WARN("nhllegacy: low latency: the GPU didn't reach swap {} within 100 ms "
                    "(it's at {})",
                    swap, done);
      }
      return;
    }
    WaitOnAddress(&g_blocking_swaps_done, &done, sizeof(done), 2);
    done = g_blocking_swaps_done.load();
  }
}

}  // namespace

REX_HOOK_RAW(sub_827ED650) {
  ++t_ring_submits;
  __imp__sub_827ED650(ctx, base);
}

REX_HOOK_RAW(sub_827EDBA8) {
  __imp__sub_827EDBA8(ctx, base);
  t_ring_submits_at_swap = t_ring_submits;
}

REX_HOOK_RAW(sub_827F0F38) {
  const u32 device = ctx.r3.u32;
  const bool blocking = ctx.r4.u32 == 0;
  if (blocking) {
    nhllegacy::FrameTimeOnSwap();
    nhllegacy::PerfOnSwap();
  }
  if (blocking && PaceMovieSwaps()) WaitForNextVblank(base, device);
  if (blocking && SwapLogEnabled()) {
    g_swap_device = device;
    REXLOG_INFO("nhllegacy: swap (blocking) caller={:08X} {}", static_cast<u32>(ctx.lr),
                SwapState(base, device));
  }
  // Any swap first waits for the flip the last one still owes (whatever the setting is now).
  if (const u32 word = g_flip_wait_owed.exchange(0)) EmitFlipWait(ctx, base, device, word);
  const bool queue = blocking && REX_LOAD_U32(device + 24584) == 0 &&
                     nhllegacy::GetSettings().flip_queue.Get();
  const u32 swap = blocking ? ++g_blocking_swaps : 0;
  __imp__sub_827F0F38(ctx, base);
  if (queue) QueueFlipWait(base, device);
  if (blocking && nhllegacy::GetSettings().low_latency.Get()) HoldForGpu(ctx, base, device, swap);
}

// The callback's argument: front buffer (bits 12-31) | interval (vblanks, bits 8-11) | a lateness
// threshold (percent of a vblank, bits 0-7). It queues the swap for vblank last_target +
// interval (the current one if that has passed, the next if this one is over the threshold
// gone). --nhllegacy.force_60fps turns an interval of 2 into 1.
//
// The game asks for 30 in menus, cutscenes and replays. At 60 those hold 60 frames a second at
// normal speed: animation follows the clock (cutscenes, menu slides and the match intro line up
// shot for shot with the game's 30; 2026-12-13). Full-screen movies are 30 fps footage: at 60
// they get a motion-compensated frame between each two (--nhllegacy.movie_interpolation,
// nhllegacy_vp6.cpp); with that off, the game's interval stays while one plays.
namespace nhllegacy {
bool FullscreenMoviePlaying();      // nhllegacy_vp6.cpp
void MovieOnSwap(u32 interval);     // nhllegacy_vp6.cpp
}

namespace {

bool Force60Now(u32 interval) {
  const auto& settings = nhllegacy::GetSettings();
  if (!settings.force_60fps.Get()) return false;
  const bool movie = nhllegacy::FullscreenMoviePlaying();
  return interval == 2 && (settings.movie_interpolation.Get() || !movie);
}
}  // namespace

REX_HOOK_RAW(sub_827F0D88) {
  if ((ctx.r3.u32 & 0xFFFFF000) == 0) {
    nhllegacy::FrameTimeOnSwapDone();
    ++g_blocking_swaps_done;
    WakeByAddressAll(&g_blocking_swaps_done);
  }
  const u32 asked = (ctx.r3.u32 >> 8) & 0xF;
  if (Force60Now(asked)) {
    ctx.r3.u64 = (ctx.r3.u32 & ~0xF00u) | 0x100u;
  }
  nhllegacy::MovieOnSwap((ctx.r3.u32 >> 8) & 0xF);
  if (!SwapLogEnabled()) {
    __imp__sub_827F0D88(ctx, base);
    return;
  }
  const u32 arg = ctx.r3.u32, device = g_swap_device.load();
  static std::atomic<u32> flips{0};
  const bool blocking = (arg & 0xFFFFF000) == 0;
  const std::string before = blocking ? SwapState(base, device) : std::string();
  __imp__sub_827F0D88(ctx, base);
  if (blocking) {
    REXLOG_INFO("nhllegacy: swap callback arg={:08X} before: {}; after: {}", arg, before,
                SwapState(base, device));
  } else if (flips++ < 3) {
    REXLOG_INFO("nhllegacy: swap callback (flip) arg={:08X}", arg);
  }
}

// ---------------------------------------------------------------------------------------------
// GPU waits (--nhllegacy.gpu_wait_sleep, 2026-12-12). The game's D3D runtime waits for the GPU
// (ring-buffer space, fences, idle) by calling sub_827E2BC8 in a loop: 32 db16cyc no-ops, then a
// hang check; 1 means keep waiting. On the console that's a hardware thread idling. Here it is a
// host thread at 100% of a core for the whole frame, since the render thread mostly waits for the
// GPU, which waits for vblank. The wait now spins for 50 us, then yields, then sleeps 250 us at a
// time on a high-resolution timer. A gap of over 1 ms between calls starts a new wait.
// ---------------------------------------------------------------------------------------------
namespace {

bool GpuWaitSleepEnabled() {
  static const bool on = nhllegacy::GetSettings().gpu_wait_sleep.Get();
  return on;
}

int64_t QpcNow() {
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return t.QuadPart;
}

int64_t QpcPerUs() {
  static const int64_t per_us = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return std::max<int64_t>(1, f.QuadPart / 1000000);
  }();
  return per_us;
}

void SleepUs(int64_t us) {
  thread_local HANDLE timer = CreateWaitableTimerExW(
      nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  if (!timer) {
    Sleep(0);
    return;
  }
  LARGE_INTEGER due;
  due.QuadPart = -us * 10;  // relative, 100 ns units
  if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) {
    WaitForSingleObject(timer, INFINITE);
  }
}

}  // namespace

REX_HOOK_RAW(sub_827E2BC8) {
  __imp__sub_827E2BC8(ctx, base);
  if (ctx.r3.u32 == 0 || !GpuWaitSleepEnabled()) return;
  thread_local int64_t wait_start = 0, last_call = 0;
  const int64_t now = QpcNow(), per_us = QpcPerUs();
  if (now - last_call > 1000 * per_us) wait_start = now;
  const int64_t waited_us = (now - wait_start) / per_us;
  if (waited_us < 50) {
    _mm_pause();
  } else if (waited_us < 300) {
    SwitchToThread();
  } else {
    SleepUs(250);
  }
  last_call = QpcNow();
}

// The D3D ring-buffer wait (r3 = device, r4 = space needed): spins until the GPU's read pointer
// (device +11024 points at it) leaves room before the write pointer (+11036).
REX_HOOK_RAW(sub_827EDAB0) {
  if (!nhllegacy::FrameTimeEnabled()) {
    __imp__sub_827EDAB0(ctx, base);
    return;
  }
  const int64_t start = nhllegacy::FrameTimeNow();
  __imp__sub_827EDAB0(ctx, base);
  nhllegacy::FrameTimeOnRingWait(start);
}

// The vblank interrupt, on the SDK's vsync thread. That thread is the game's 120-a-second clock and
// starts at normal priority, so with every core busy it waited its turn like any other: vblanks up
// to 67 ms apart, then several at once (2026-12-22). An interrupt comes before any thread.
REX_HOOK_RAW(sub_827F0C58) {
  thread_local const bool raised =
      SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
  (void)raised;
  nhllegacy::FrameTimeOnVblank();
  nhllegacy::VblankLockOnGuestVblank();
  g_swap_device.store(ctx.r3.u32, std::memory_order_relaxed);
  if (!SwapLogEnabled()) {
    __imp__sub_827F0C58(ctx, base);
    return;
  }
  const u32 device = ctx.r3.u32;
  g_swap_device = device;
  const u32 head = static_cast<u32>(REX_LOAD_U32(device + 17108));
  const u32 tail = static_cast<u32>(REX_LOAD_U32(device + 17112));
  // The queue holds 16 entries of {front buffer, target vblank} at +16980.
  const u32 entry = device + 16980 + (head & 15) * 8;
  const u32 entry_buffer = static_cast<u32>(REX_LOAD_U32(entry));
  const u32 entry_target = static_cast<u32>(REX_LOAD_U32(entry + 4));
  __imp__sub_827F0C58(ctx, base);
  static std::atomic<u32> calls{0};
  static std::atomic<int64_t> last_log{0};
  ++calls;
  const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                      std::chrono::steady_clock::now().time_since_epoch())
                      .count();
  // A queued blocking swap (no front buffer) is what releases the GPU's wait: log those always.
  const bool blocking_queued = head != tail && entry_buffer == 0;
  if (blocking_queued || now - last_log.load() >= 5) {
    if (!blocking_queued) last_log = now;
    REXLOG_INFO("nhllegacy: vblank #{}{} {}", calls.load(),
                head != tail ? std::format(" (queue was {}..{}, head {:08X} for vblank {})", head,
                                           tail, entry_buffer, entry_target)
                             : std::string(),
                SwapState(base, device));
  }
}

// ---------------------------------------------------------------------------------------------
// Create Pro (2026-12-11, docs/LOG.md). After "Apply Changes and Continue" the editor saves the
// pro and takes its hockey card pictures. The picture procedure (sub_8363D750, render thread)
// starts each stage only while the screenshot manager's ready byte is set. When stage 2
// finishes, the Be a Pro handler (main thread) posts "ready" and "take stage 8", and the Create
// Player camera's handler (sub_8336EF90, render thread) posts "not ready". The render thread
// reads its messages a frame later, so "not ready" lands last and stage 8 waits forever: the
// editor stalls with no player model. --nhllegacy.createpro_fix (on by default) drops the idle
// camera's "not ready"; --nhllegacy.createpro_log logs the UI's native calls, ION_CreatePlayer,
// the picture stages, the manager's commands and the camera's messages.
// ---------------------------------------------------------------------------------------------
namespace {

bool CreateProFixEnabled() {
  static const bool on = nhllegacy::GetSettings().createpro_fix.Get();
  return on;
}

bool CreateProLogEnabled() {
  static const bool on = nhllegacy::GetSettings().createpro_log.Get();
  return on;
}

// ION_CreatePlayer's handlers (registered by sub_826EF760): the first 20 calls of each, then
// every 100th, with the caller, the first arguments and the result.
void CreateProLog(const char* name, std::atomic<u32>& calls, PPCContext& ctx, u8* base,
                  void (*original)(PPCContext&, u8*)) {
  if (!CreateProLogEnabled()) {
    original(ctx, base);
    return;
  }
  const u32 n = ++calls;
  const u32 caller = static_cast<u32>(ctx.lr);
  const u32 r3 = ctx.r3.u32, r4 = ctx.r4.u32, r5 = ctx.r5.u32;
  original(ctx, base);
  if (n <= 20 || n % 100 == 0)
    REXLOG_INFO("nhllegacy: createpro: {} #{} caller={:08X} r3={:08X} r4={:08X} r5={:08X} -> {:08X}",
                name, n, caller, r3, r4, r5, ctx.r3.u32);
}

}  // namespace

#define NHLLEGACY_CREATEPRO_HOOK(fn, name)              \
  REX_HOOK_RAW(fn) {                                    \
    static std::atomic<u32> calls{0};                   \
    CreateProLog(name, calls, ctx, base, &__imp__##fn); \
  }

NHLLEGACY_CREATEPRO_HOOK(sub_826EF918, "CreatePlayer")
NHLLEGACY_CREATEPRO_HOOK(sub_826EF950, "GetSettingValue")
NHLLEGACY_CREATEPRO_HOOK(sub_826EF9F8, "SetCurrentSettingValue")
NHLLEGACY_CREATEPRO_HOOK(sub_826EFA98, "GetAttribute")
NHLLEGACY_CREATEPRO_HOOK(sub_826EFB40, "SetAttribute")
NHLLEGACY_CREATEPRO_HOOK(sub_826EFBE0, "ConfirmCategoryChanges")
NHLLEGACY_CREATEPRO_HOOK(sub_826EFC40, "DiscardCategoryChanges")
NHLLEGACY_CREATEPRO_HOOK(sub_826EFCA0, "IsRosterFull")
NHLLEGACY_CREATEPRO_HOOK(sub_826EFD18, "IsPlayerSubmittable")
NHLLEGACY_CREATEPRO_HOOK(sub_826EFD70, "SubmitPlayer")

// The UI's native calls by name: sub_8247DDF8 registers a native function object (r5) under a
// name (r4); the APT dispatcher sub_82483F48 runs one (r5, type 9). Logs the first three calls
// of each name, and every 5 s the names called in that span with their counts.
namespace {

std::mutex g_native_mutex;
std::unordered_map<u32, std::string> g_native_names;  // function object -> name
std::map<std::string, u32> g_native_window;           // name -> calls in this span
std::unordered_map<std::string, u32> g_native_total;  // name -> calls in all
int64_t g_native_window_start = 0;

}  // namespace

REX_HOOK_RAW(sub_8247DDF8) {
  if (CreateProLogEnabled() && ctx.r4.u32 && ctx.r5.u32) {
    const char* name = reinterpret_cast<const char*>(base + ctx.r4.u32);
    std::lock_guard lock(g_native_mutex);
    g_native_names[ctx.r5.u32] = std::string(name, strnlen(name, 96));
  }
  __imp__sub_8247DDF8(ctx, base);
}

REX_HOOK_RAW(sub_82483F48) {
  if (CreateProLogEnabled() && ctx.r5.u32) {
    const u32 object = ctx.r5.u32;
    const u32 type_word = static_cast<u32>(REX_LOAD_U32(object + 4));
    if ((static_cast<int32_t>(type_word << 25) >> 25) == 9) {
      std::string name;
      std::string summary;
      u32 total = 0;
      {
        std::lock_guard lock(g_native_mutex);
        auto it = g_native_names.find(object);
        name = it != g_native_names.end()
                   ? it->second
                   : std::format("?{:08X}", static_cast<u32>(REX_LOAD_U32(object + 32)));
        total = ++g_native_total[name];
        ++g_native_window[name];
        const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count();
        if (g_native_window_start == 0) g_native_window_start = now;
        if (now - g_native_window_start >= 5000) {
          for (const auto& [n, c] : g_native_window) summary += std::format(" {}={}", n, c);
          g_native_window.clear();
          g_native_window_start = now;
        }
      }
      if (total <= 3) REXLOG_INFO("nhllegacy: ui call: {} (#{})", name, total);
      if (!summary.empty()) REXLOG_INFO("nhllegacy: ui calls in 5 s:{}", summary);
    }
  }
  __imp__sub_82483F48(ctx, base);
}

// The hockey card picture procedure ("HockeyCardScreenshotProcedure"): a per-frame state
// machine, stage at +12 and step at +1472, that starts a stage while the manager's ready byte
// (+10) is set. Logs each change of stage or step, and every 300th call.
REX_HOOK_RAW(sub_8363D750) {
  if (CreateProLogEnabled() && ctx.r3.u32) {
    static std::atomic<u64> last{~0ull};
    static std::atomic<u32> calls{0};
    const u32 self = ctx.r3.u32;
    const u32 stage = static_cast<u32>(REX_LOAD_U32(self + 12));
    const u32 step = static_cast<u32>(REX_LOAD_U32(self + 1472));
    const u64 key = (u64{stage} << 32) | step;
    const u32 n = ++calls;
    if (last.exchange(key) != key || n % 300 == 0) {
      REXLOG_INFO("nhllegacy: createpro: screenshot procedure stage={} step={} ready={} call #{}",
                  stage, step, static_cast<u32>(REX_LOAD_U8(self + 10)), n);
    }
  }
  __imp__sub_8363D750(ctx, base);
}

// The screenshot manager's commands, from the ScreenshotMsg channel: 0 starts a stage (the
// argument), 5 sets the ready byte, 6 clears it.
REX_HOOK_RAW(sub_8363E548) {
  if (CreateProLogEnabled() && ctx.r3.u32) {
    REXLOG_INFO("nhllegacy: createpro: screenshot command {} args={:08X},{:08X}",
                static_cast<u32>(REX_LOAD_U32(ctx.r3.u32)),
                static_cast<u32>(REX_LOAD_U32(ctx.r3.u32 + 4)),
                static_cast<u32>(REX_LOAD_U32(ctx.r3.u32 + 8)));
  }
  __imp__sub_8363E548(ctx, base);
}

// The Create Player camera's ScreenshotMsg handler (vtable 82415D00 +8; the camera is
// [0x83C31EAC]). It answers any "stage 2-7 done" (8/2..7) with "not ready" (6/14). The camera
// only takes part in a picture in states 4-7 (+304); while it is idle (0) its update never runs
// to post "ready" again, so its "not ready" is dropped.
REX_HOOK_RAW(sub_8336EF90) {
  const u32 type = ctx.r3.u32 ? static_cast<u32>(REX_LOAD_U32(ctx.r3.u32)) : 0;
  const u32 sub = ctx.r3.u32 ? static_cast<u32>(REX_LOAD_U32(ctx.r3.u32 + 4)) : 0;
  const u32 camera = static_cast<u32>(REX_LOAD_U32(0x83C31EAC));
  const u32 state = camera ? static_cast<u32>(REX_LOAD_U32(camera + 304)) : ~0u;
  if (CreateProLogEnabled())
    REXLOG_INFO("nhllegacy: createpro: camera message type={} sub={} state={}", type, sub,
                static_cast<int32_t>(state));
  if (CreateProFixEnabled() && type == 8 && sub >= 2 && sub <= 7 && state == 0) {
    static std::atomic<u32> skipped{0};
    REXLOG_INFO("nhllegacy: createpro: idle camera's \"not ready\" after picture stage {} dropped (#{})",
                sub, ++skipped);
    return;
  }
  __imp__sub_8336EF90(ctx, base);
}

// Cutscene smoothing (--nhllegacy.smooth_cutscene_camera). Game logic steps about 30 times a
// second. In live play the camera and the players are worked out on the render thread for every
// drawn frame, but in cutscenes both are set by logic, so at 120 fps a pan or a skater moved on
// every 4th drawn frame only. Here the drawn camera views (sub_8267F778) and the players' skeletons
// (sub_833676B8) are blended between logic values on one shared clock; a camera cut is shown as a
// cut, and anything that changes on every drawn frame (live play) is passed through untouched.
namespace {

float LoadF(const uint8_t* p) {
  u32 v;
  std::memcpy(&v, p, 4);
  v = _byteswap_ulong(v);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

void StoreF(uint8_t* p, float f) {
  u32 v;
  std::memcpy(&v, &f, 4);
  v = _byteswap_ulong(v);
  std::memcpy(p, &v, 4);
}

bool RigidRows(const float* m) {
  for (int r = 0; r < 3; ++r) {
    const float n = m[r * 4] * m[r * 4] + m[r * 4 + 1] * m[r * 4 + 1] + m[r * 4 + 2] * m[r * 4 + 2];
    if (!(std::fabs(n - 1.f) < 0.02f)) return false;
  }
  for (int a = 0; a < 3; ++a)
    for (int b = a + 1; b < 3; ++b)
      if (!(std::fabs(m[a * 4] * m[b * 4] + m[a * 4 + 1] * m[b * 4 + 1] + m[a * 4 + 2] * m[b * 4 + 2]) < 0.02f))
        return false;
  return true;
}

// Quaternion (x, y, z, w) of the 3x3 in rows 0-2, columns 0-2 (r[i][j] = m[i * 4 + j]).
void RowsToQuat(const float* m, float q[4]) {
  const float r00 = m[0], r01 = m[1], r02 = m[2], r10 = m[4], r11 = m[5], r12 = m[6], r20 = m[8], r21 = m[9],
              r22 = m[10];
  const float tr = r00 + r11 + r22;
  if (tr > 0) {
    const float s = std::sqrt(tr + 1.f) * 2;
    q[3] = 0.25f * s;
    q[0] = (r21 - r12) / s;
    q[1] = (r02 - r20) / s;
    q[2] = (r10 - r01) / s;
  } else if (r00 > r11 && r00 > r22) {
    const float s = std::sqrt(1.f + r00 - r11 - r22) * 2;
    q[3] = (r21 - r12) / s;
    q[0] = 0.25f * s;
    q[1] = (r01 + r10) / s;
    q[2] = (r02 + r20) / s;
  } else if (r11 > r22) {
    const float s = std::sqrt(1.f + r11 - r00 - r22) * 2;
    q[3] = (r02 - r20) / s;
    q[0] = (r01 + r10) / s;
    q[1] = 0.25f * s;
    q[2] = (r12 + r21) / s;
  } else {
    const float s = std::sqrt(1.f + r22 - r00 - r11) * 2;
    q[3] = (r10 - r01) / s;
    q[0] = (r02 + r20) / s;
    q[1] = (r12 + r21) / s;
    q[2] = 0.25f * s;
  }
}

void QuatToRows(const float q[4], float* m) {
  const float x = q[0], y = q[1], z = q[2], w = q[3];
  m[0] = 1 - 2 * (y * y + z * z);
  m[1] = 2 * (x * y - z * w);
  m[2] = 2 * (x * z + y * w);
  m[4] = 2 * (x * y + z * w);
  m[5] = 1 - 2 * (x * x + z * z);
  m[6] = 2 * (y * z - x * w);
  m[8] = 2 * (x * z - y * w);
  m[9] = 2 * (y * z + x * w);
  m[10] = 1 - 2 * (x * x + y * y);
}

// Degrees between two rigid 3x3s.
float RotationStepDeg(const float* a, const float* b) {
  float qa[4], qb[4];
  RowsToQuat(a, qa);
  RowsToQuat(b, qb);
  const float d = std::fabs(qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3]);
  return 2.f * std::acos(std::min(1.f, d)) * 57.29578f;
}

void BlendMatrix(const float* a, const float* b, float t, float* out) {
  if (RigidRows(a) && RigidRows(b)) {
    float qa[4], qb[4];
    RowsToQuat(a, qa);
    RowsToQuat(b, qb);
    float d = qa[0] * qb[0] + qa[1] * qb[1] + qa[2] * qb[2] + qa[3] * qb[3];
    if (d < 0) {
      for (float& v : qb) v = -v;
      d = -d;
    }
    float q[4];
    float n = 0;
    for (int i = 0; i < 4; ++i) {
      q[i] = qa[i] + (qb[i] - qa[i]) * t;
      n += q[i] * q[i];
    }
    n = 1.f / std::sqrt(n);
    for (float& v : q) v *= n;
    for (int i = 0; i < 16; ++i) out[i] = a[i] + (b[i] - a[i]) * t;
    QuatToRows(q, out);
    return;
  }
  for (int i = 0; i < 16; ++i) out[i] = a[i] + (b[i] - a[i]) * t;
}

double NowSeconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The view list sub_8267F778 copies into the renderer (r3 + 336) from a temporary that
// sub_83669BA0 has just built (r4): 13 entries of 176 bytes from +144, each two 4x4 matrices
// (+16: camera, rigid; +80: projection) and four floats (+144: field of view, 0, near, far). In the
// pre-game entry 0 is the main camera, 1-3 mirrored reflection views, 8 the 2D screen view.
constexpr u32 kViewEntries = 13;
constexpr u32 kViewFirst = 144;
constexpr u32 kViewStride = 176;

// Logic steps come about 30.5 times a second, so at 120 fps most last 4 drawn frames and some 3 (at
// 144 fps: 4 or 5; at 60 fps 2, and about once a second 1). Blending each step over the frames it
// happened to get moves the picture unevenly, so the camera and the players share one clock fitted to the steps, and each drawn frame
// shows the game as it was a fixed delay ago (a step and a bit): every frame then moves the same
// share of a step, and the camera and the players stay in step with each other.
struct FrameClock {
  double now = 0, dt = 1.0 / 120;
};
FrameClock g_frame;

double FrameNow() {
  const double t = NowSeconds();
  return (g_frame.now > 0 && t - g_frame.now < 0.05) ? g_frame.now : t;
}

struct StepClock {
  double t = 0;             // fitted time of the newest logic step
  double period = 1.0 / 30;
  double last_seen = -1;
  u32 seq = 0;              // count of logic steps seen
  bool have = false;
  // A stream that changes once per logic step reports it (seen: the last step that stream
  // reported). Another stream seeing the same step up to a frame later gets the same time. A
  // stream's own next change is always a new step, however soon it comes: at 60 fps a step
  // sometimes follows the one before after a single frame (16.7 ms), which is more than half a step
  // (16.4 ms) only by frame-time noise, and merging the two showed one step late and held the next.
  double OnStep(double now, u32& seen) {
    if (have && seen != seq && now - last_seen < std::max(0.5 * period, 1.5 * g_frame.dt)) {
      seen = seq;
      return t;
    }
    if (have) {
      const double n = std::max(1.0, std::round((now - t) / period));
      const double pred = t + n * period;
      const double err = now - pred;
      if (n <= 8 && std::fabs(err) < 0.45 * period) {
        t = pred + 0.1 * err;
        period = std::clamp(period + 0.01 * err / n, 1.0 / 45, 1.0 / 20);
      } else {
        t = now;
      }
    } else {
      t = now;
      have = true;
    }
    last_seen = now;
    seen = ++seq;
    return t;
  }
  double Delay() const { return period + 1.25 * g_frame.dt; }
};
StepClock g_steps;

// Whether a stream changes on every drawn frame (live play: passed through) or once per logic step
// (cutscenes: blended). A change within 1.5 frames of the one before is quick. At 60 fps logic
// steps are 2 frames apart, and about once a second only 1 (they come 30.5 times a second), so one
// quick change alone isn't live play: taking it for that threw the history away, and the picture
// jumped ahead a step and a bit, then held for 3 frames, about once a second. A stream turns live
// after 3 quick changes in a row and back after 2 slow ones in a row.
struct ChangeRate {
  bool per_frame = true;
  int against = 0;  // changes in a row that disagree with per_frame
  void OnChange(double gap) {
    const bool quick = gap < g_frame.dt * 1.5;
    if (quick == per_frame) {
      against = 0;
    } else if (++against >= (per_frame ? 2 : 3)) {
      per_frame = quick;
      against = 0;
    }
  }
};

// The last three logic values of one stream. cut: the value starts a new shot, so nothing is
// blended into it from the value before.
template <class V>
struct StepHistory {
  V v[3];
  double t[3] = {0, 0, 0};
  bool cut[3] = {false, false, false};
  int n = 0;
  void Reset(const V& x, double when) {
    v[0] = x;
    t[0] = when;
    cut[0] = false;
    n = 1;
  }
  void Push(const V& x, double when, bool c) {
    if (n == 3) {
      std::swap(v[0], v[1]);
      std::swap(v[1], v[2]);
      t[0] = t[1], t[1] = t[2];
      cut[0] = cut[1], cut[1] = cut[2];
      n = 2;
    }
    v[n] = x;
    t[n] = when;
    cut[n] = c;
    ++n;
  }
  // A value that stopped changing held until the step before this one.
  void PushStep(const V& x, double when, bool c, double period) {
    if (n > 0 && t[n - 1] < when - 1.5 * period) {
      V held = v[n - 1];
      Push(held, when - period, false);
    }
    Push(x, when, c);
  }
  const V& Newest() const { return v[n - 1]; }
  // The two values to show at time r and how far between them.
  void Pick(double r, int& a, int& b, float& f) const {
    a = b = n - 1;
    f = 0.f;
    if (r <= t[0]) {
      a = b = 0;
      return;
    }
    for (int i = 1; i < n; ++i) {
      if (r < t[i]) {
        a = i - 1;
        b = cut[i] ? i - 1 : i;
        const double span = t[i] - t[i - 1];
        f = (b == a || span <= 1e-6) ? 0.f : static_cast<float>((r - t[i - 1]) / span);
        return;
      }
    }
  }
};

struct ViewSnap {
  float m[kViewEntries][2][16];
  float f[kViewEntries][4];
};

struct ViewSmoothState {
  StepHistory<ViewSnap> hist;
  ChangeRate rate;
  double t_change = 0;
  u32 seen = 0;
};
ViewSmoothState g_view;

void ReadViewSnap(const uint8_t* src, ViewSnap& v) {
  for (u32 e = 0; e < kViewEntries; ++e) {
    const uint8_t* p = src + kViewFirst + e * kViewStride;
    for (int k = 0; k < 2; ++k)
      for (int i = 0; i < 16; ++i) v.m[e][k][i] = LoadF(p + 16 + k * 64 + i * 4);
    for (int i = 0; i < 4; ++i) v.f[e][i] = LoadF(p + 144 + i * 4);
  }
}

// A camera cut: the main camera (entry 0) turns more than 12 degrees, moves more than 4 units or
// changes its field of view or clip planes by more than a quarter in one logic step.
const char* ViewCutReason(const ViewSnap& a, const ViewSnap& b) {
  const float* ma = a.m[0][0];
  const float* mb = b.m[0][0];
  for (int i = 0; i < 16; ++i)
    if (!std::isfinite(ma[i]) || !std::isfinite(mb[i])) return "not finite";
  if (!RigidRows(ma) || !RigidRows(mb)) return "not rigid";
  if (RotationStepDeg(ma, mb) > 12.f) return "turn";
  const float dx = mb[12] - ma[12], dy = mb[13] - ma[13], dz = mb[14] - ma[14];
  if (dx * dx + dy * dy + dz * dz > 16.f) return "move";
  for (int i = 0; i < 4; ++i) {
    const float fa = a.f[0][i], fb = b.f[0][i];
    if (!std::isfinite(fa) || !std::isfinite(fb)) return "not finite";
    if (std::fabs(fb - fa) > 0.25f * std::max(std::fabs(fa), std::fabs(fb)) + 1e-6f) return "lens";
  }
  return nullptr;
}

void SmoothViewList(uint8_t* base, u32 src_addr) {
  auto& s = g_view;
  if (src_addr < 0x40000000u) return;
  uint8_t* src = base + src_addr;
  const double now = FrameNow();
  ViewSnap raw;
  ReadViewSnap(src, raw);
  if (s.hist.n == 0) {
    s.hist.Reset(raw, now);
    s.t_change = now;
    return;
  }
  if (std::memcmp(&raw, &s.hist.Newest(), sizeof(raw)) != 0) {
    s.rate.OnChange(now - s.t_change);
    s.t_change = now;
    const char* cut = ViewCutReason(s.hist.Newest(), raw);
    if (cut) {
      // For frame_log / frame_csv: late frames lined up with camera cuts.
      const u32 code = cut[0] == 't' ? 1 : cut[0] == 'm' ? 2 : cut[0] == 'l' ? 3 : 4;
      nhllegacy::FrameTimeOnCut(code, !s.rate.per_frame);
    }
    if (s.rate.per_frame)
      s.hist.Reset(raw, now);
    else
      s.hist.PushStep(raw, g_steps.OnStep(now, s.seen), cut != nullptr, g_steps.period);
  }
  if (!nhllegacy::GetSettings().smooth_cutscene_camera.Get() || s.rate.per_frame) return;
  int ia, ib;
  float tf;
  s.hist.Pick(now - g_steps.Delay(), ia, ib, tf);
  if (ia == ib && ia == s.hist.n - 1) return;
  const ViewSnap& va = s.hist.v[ia];
  const ViewSnap& vb = s.hist.v[ib];
  float out[16];
  for (u32 e = 0; e < kViewEntries; ++e) {
    uint8_t* p = src + kViewFirst + e * kViewStride;
    for (int k = 0; k < 2; ++k) {
      const float* ma = va.m[e][k];
      const float* mb = vb.m[e][k];
      bool finite = true;
      for (int i = 0; i < 16; ++i) finite = finite && std::isfinite(ma[i]) && std::isfinite(mb[i]);
      if (!finite) continue;
      if (ia == ib || std::memcmp(ma, mb, sizeof(out)) == 0)
        std::memcpy(out, ma, sizeof(out));
      else
        BlendMatrix(ma, mb, tf, out);
      if (std::memcmp(out, raw.m[e][k], sizeof(out)) == 0) continue;
      for (int i = 0; i < 16; ++i) StoreF(p + 16 + k * 64 + i * 4, out[i]);
    }
    for (int i = 0; i < 4; ++i) {
      const float f = va.f[e][i] + (vb.f[e][i] - va.f[e][i]) * tf;
      if (f != raw.f[e][i]) StoreF(p + 144 + i * 4, f);
    }
  }
}

// Player skeletons in cutscenes. Logic poses each player 30 times a second, into one of two
// buffers that take turns; once per drawn frame sub_833676B8 copies each of 44 entries' newest pose
// (type 2 at +12: 174 world-space 4x4 bone matrices, 11136 bytes, from the pointer at +112) into
// the render thread's own buffer at [obj+17332] + i * 11136. With the camera blended (above) and
// the players still stepping, a player the camera follows wobbles on screen, so each render copy
// is blended the same way as the camera, one logic step behind. In live play the poses change every
// drawn frame and pass through untouched.
constexpr u32 kPoseEntries = 44;
constexpr u32 kPoseDescFirst = 10256;
constexpr u32 kPoseDescStride = 144;
constexpr u32 kPoseBufPtr = 17332;
constexpr u32 kBones = 174;
constexpr u32 kPoseBytes = kBones * 64;

struct PoseSlot {
  std::vector<uint8_t> raw;
  StepHistory<std::vector<float>> hist;
  ChangeRate rate;
  double t_change = 0;
  u32 seen = 0;
  bool have = false;
};

struct PoseState {
  std::array<PoseSlot, kPoseEntries> slots;
};
PoseState g_pose;

u32 LoadU32(const uint8_t* p) {
  return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | u32(p[3]);
}

void ReadPose(const uint8_t* p, std::vector<float>& out) {
  out.resize(kBones * 16);
  for (u32 i = 0; i < kBones * 16; ++i) out[i] = LoadF(p + i * 4);
}

bool PoseCut(const std::vector<float>& a, const std::vector<float>& b) {
  for (u32 i = 0; i < kBones * 16; ++i)
    if (!std::isfinite(a[i]) || !std::isfinite(b[i])) return true;
  const float dx = b[12] - a[12], dy = b[13] - a[13], dz = b[14] - a[14];
  return dx * dx + dy * dy + dz * dz > 16.f;
}

void SmoothPoses(uint8_t* base, u32 obj) {
  auto& s = g_pose;
  const double now = FrameNow();
  const bool on = nhllegacy::GetSettings().smooth_cutscene_camera.Get();
  const u32 buf = LoadU32(base + obj + kPoseBufPtr);
  std::vector<float> pose;
  for (u32 i = 0; i < kPoseEntries; ++i) {
    PoseSlot& sl = s.slots[i];
    const uint8_t* desc = base + obj + kPoseDescFirst + i * kPoseDescStride;
    const u32 dst = buf + i * kPoseBytes;
    if (!buf || LoadU32(desc + 12) != 2 || LoadU32(desc + 128) != dst || dst < 0x40000000u || dst >= 0xE0000000u) {
      sl.have = false;
      continue;
    }
    uint8_t* p = base + dst;
    if (!sl.have) {
      sl.raw.assign(p, p + kPoseBytes);
      ReadPose(p, pose);
      sl.hist.Reset(pose, now);
      sl.t_change = now;
      sl.have = true;
      sl.rate = ChangeRate{};
      continue;
    }
    if (std::memcmp(sl.raw.data(), p, kPoseBytes) != 0) {
      sl.rate.OnChange(now - sl.t_change);
      sl.t_change = now;
      sl.raw.assign(p, p + kPoseBytes);
      ReadPose(p, pose);
      if (sl.rate.per_frame)
        sl.hist.Reset(pose, now);
      else
        sl.hist.PushStep(pose, g_steps.OnStep(now, sl.seen), PoseCut(sl.hist.Newest(), pose),
                         g_steps.period);
    }
    if (!on || sl.rate.per_frame) continue;
    int ia, ib;
    float tf;
    sl.hist.Pick(now - g_steps.Delay(), ia, ib, tf);
    if (ia == ib && ia == sl.hist.n - 1) continue;
    const std::vector<float>& va = sl.hist.v[ia];
    const std::vector<float>& vb = sl.hist.v[ib];
    float m[16];
    for (u32 k = 0; k < kBones; ++k) {
      if (ia == ib)
        std::memcpy(m, &va[k * 16], sizeof(m));
      else
        BlendMatrix(&va[k * 16], &vb[k * 16], tf, m);
      for (int e = 0; e < 16; ++e) StoreF(p + k * 64 + e * 4, m[e]);
    }
  }
}

}  // namespace

REX_HOOK_RAW(sub_833676B8) {
  const u32 obj = ctx.r3.u32;
  __imp__sub_833676B8(ctx, base);
  SmoothPoses(base, obj);
}

REX_HOOK_RAW(sub_8267F778) {
  SmoothViewList(base, ctx.r4.u32);
  nhllegacy::WidenViewList(base, ctx.r4.u32);
  __imp__sub_8267F778(ctx, base);
}

// The start of each drawn frame: the time the cutscene smoothing shows the game at.
REX_HOOK_RAW(sub_8361D068) {
  {
    const double t = NowSeconds();
    const double dt = t - g_frame.now;
    if (g_frame.now > 0 && dt > 0.001 && dt < 0.1) g_frame.dt += (dt - g_frame.dt) * 0.1;
    g_frame.now = t;
  }
  // The arena's LED signs scroll by this much each drawn frame in cutscenes (sub_836AF618, the only
  // reader): 1.0 on the console, at 30 fps. In live play they follow the game's steps.
  StoreF(base + 0x83B1F194, static_cast<float>(30 * g_frame.dt));
  __imp__sub_8361D068(ctx, base);
}

// "Is this a HUT match?", for the arena alone (its LED signs, scoreboard and spotlight). HUT had
// HONDA's signs and a scoreboard of its own; now it has the home team's.
REX_HOOK_RAW(sub_836112B8) {
  ctx.r3.u64 = 0;
}

// The LED ribbons' art, powerring_<set>_<slot>: the arena's set, and an NHL club's arena has the
// club's. HUT plays in an arena that's nobody's, with a red and blue set (999), so there it's the
// home club's. Only the 30 NHL clubs have one.
REX_HOOK_RAW(sub_836A95F8) {
  __imp__sub_836A95F8(ctx, base);
  const u32 set = ctx.r3.u32;
  __imp__sub_836112B8(ctx, base);  // a HUT match?
  const bool hut = ctx.r3.u32 != 0;
  sub_836110E8(ctx, base);  // the home club, as on the scoreboard
  if (set != 999 || !hut || ctx.r3.u32 >= 30) ctx.r3.u64 = set;
}

// ---------------------------------------------------------------------------------------------
// The render loop's lock (sub_82FEC178 enter, sub_82FEC188 leave; 2026-12-22, docs/LOG.md). The
// loop holds it for a whole drawn frame, our frame pacing wait included, and takes it back right
// after leaving. The console hands a lock to the thread waiting for it. The SDK only marks it free
// (signal_state = 1) and wakes that thread, so the loop took it back first, frame after frame:
// Training's player list hung for up to 36 s with the main thread waiting in sub_82FECBB8. The loop
// now yields until the waiting thread has taken the lock. A leave marks it free only when a thread
// waits, and that thread always takes it, so this ends.
// ---------------------------------------------------------------------------------------------
REX_HOOK_RAW(sub_82FEC188) {
  constexpr u32 kSignalState = 0x83BFEAA0 + 4;
  __imp__sub_82FEC188(ctx, base);
  while (REX_LOAD_U32(kSignalState) == 1) {
    ctx.r3.u64 = 0;  // SleepEx(0, FALSE), which also lets the thread stop when the game quits
    ctx.r4.u64 = 0;
    sub_83067720(ctx, base);
  }
}

// ---------------------------------------------------------------------------------------------
// The calendar's events (sub_82BB70F8): a franchise could stay on "Simulating" for good. EA's own
// fault.
//
// The events are 950 places of 56 bytes in a list ordered by date. sub_82BB70F8(r3 = event,
// r4 = the places) takes one out by joining the two beside it. The events of a day that is over
// are freed without that, so the first one of a day still points back at the last one of the day
// before. Every Sunday the game cancels the week's event after it has run. If a new event (a club
// signs a player) had that freed place by then, it was joined to the start of the day, and the
// list went round in a circle: the next event to be added looked for its place forever. So join
// only events that point back at this one.
// ---------------------------------------------------------------------------------------------
REX_HOOK_RAW(sub_82BB70F8) {
  constexpr u32 kEventBytes = 56;
  constexpr u32 kNext = 52, kPrev = 54;  // s16: the places beside it in the list, -1 for none
  const u32 event = ctx.r3.u32, events = ctx.r4.u32;
  const int32_t place = int32_t((event - events) / kEventBytes);
  const auto drop_stale = [&](u32 link, u32 back) {
    const int32_t other = int16_t(REX_LOAD_U16(event + link));
    if (other >= 0 && int16_t(REX_LOAD_U16(events + u32(other) * kEventBytes + back)) != place) {
      REX_STORE_U16(event + link, 0xFFFF);
    }
  };
  drop_stale(kNext, kPrev);
  drop_stale(kPrev, kNext);
  __imp__sub_82BB70F8(ctx, base);
}
