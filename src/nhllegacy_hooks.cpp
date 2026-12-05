// nhllegacy - ReXGlue Recompiled Project

#include "generated/default/nhllegacy_funcs.h"

#include <array>
#include <atomic>
#include <mutex>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>
#include <rex/setting.h>
#include <rex/settings_registry.h>

// Game settings, passed as --nhllegacy.<name>=<value>.
namespace {

class NhlLegacySettings final : public rex::SettingOwner {
 public:
  NhlLegacySettings() : SettingOwner("nhllegacy") {}
  REX_SETTING(bool, freelist_lock, true,
              "Lock the game's lock-free free-lists so a pop can't take a node twice (ABA)");
};

// An owner's settings are known only once it registers; values given earlier (the command line)
// wait in the registry and apply then. Registered after construction, so the members exist.
NhlLegacySettings& RegisteredSettings() {
  static NhlLegacySettings settings;
  static const bool registered = [] {
    auto result = REX_SETTINGS().Register(settings);
    return static_cast<bool>(result);
  }();
  (void)registered;
  return settings;
}

// Registers at startup, before the command line is applied.
[[maybe_unused]] NhlLegacySettings& g_settings = RegisteredSettings();

}  // namespace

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
    const bool on = g_settings.freelist_lock.Get();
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
