// nhllegacy - ReXGlue Recompiled Project
//
// The game's own tweak settings, set by name (--nhllegacy.tweaks) and listed
// (--nhllegacy.tweak_dump). Plan: docs/DEV-TOOLS-PLAN.md, step 1.
//
// The retail executable still registers EA's developer settings at boot: about 12,000 named
// values (AI tuning, HUT, front end, rendering), each with a menu path and a description. Each
// is a small object built by one of ten constructors, all over one shared one:
//
//   sub_8256A180(r3 = object, r4 = type, r5 = path, r6 = name, r7 = description, r8, r9)
//     +0  vtable           +4  path (char*)      +8  name (char*)    +12 description (char*)
//     +16 type             +20 next in the list  +24 r8
//   and pushes the object on a list whose head is kListHead. When the settings manager exists
//   (kManager) it registers the object with it too.
//
// The typed constructors then write their fields (r3 object, r4 path, r5 name, r6 description):
//
//   type  constructor    fields
//    1    sub_8256A580   bool: +28 default, +29 value (r7 default); +32 manager entry
//    2    sub_8256A7D0   int: +28 default, +32 min, +36 max, +40 value (r7, r8, r9); +44 entry
//    4    sub_8256AA58   float: +28 default, +32 min, +36 max, +40 value (f1, f2, f3); +44 entry
//    7    sub_8256AD10   three 16-byte vectors at +32, +48, +64
//    9    sub_8256AE10   +28 a word (r7)
//   10    sub_8256AF38   +28 a word (r7): a string, by the two that use it (gSI_SessionName)
//   11    sub_8256B150   +28..+40 four words
//   12    sub_8256B318   +28, +32 words, +36, +40 floats
//   13    sub_8256B3F8   +28..+40 four words
//   14    sub_8256B518   +28 word, +32, +36 floats, +40 word
//
// Each class has one method of its own besides the shared ones: reset to default
// (sub_8256A620, sub_8256A890, sub_8256AB68). It copies +28 into the manager entry's value, then
// the entry's value back into the object's value field. That's where the value fields above
// come from. The game reads values straight from the objects (small getters such as
// "lbz r3,29(r11)" for gHutDemoMode).
//
// Only types 1, 2 and 4 can be set here. The others are listed in the dump with their raw words.
//
// Setting a value: the hooks on the bool, int and float constructors call the game's
// constructor, then write the value from --nhllegacy.tweaks over the default, the value and the
// manager entry's copy (bool: entry +25; int and float: entry +36), so a reset to default keeps
// it. Two later passes (30 s and 120 s after the first setting registers) check that the values
// held, log and rewrite any the game changed, and write the dump. Only the names in
// --nhllegacy.tweaks are ever written; with it empty, nothing of the game's changes.

#include "generated/default/nhllegacy_funcs.h"

#include <bit>
#include <charconv>
#include <chrono>
#include <cstring>
#include <format>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include "nhllegacy_settings.h"

namespace {

constexpr u32 kListHead = 0x83D93AD0u;  // the newest setting; each links the one before at +20
constexpr u32 kTypeBool = 1, kTypeInt = 2, kTypeFloat = 4;
// After the first registration: check that the values held, and write the dump.
constexpr int kPassSeconds[] = {30, 120};

struct Override {
  std::string name;
  std::string text;  // as given
  bool matched = false;
};

struct Applied {
  u32 object;
  u32 type;
  u32 bits;  // the value written: bool 0/1, int as is, float's bits
};

std::mutex g_mutex;
std::vector<Override> g_overrides;
bool g_parsed = false;
std::vector<Applied> g_applied;
std::unordered_map<u32, u32> g_original_default;  // object -> the game's default, before ours
u8* g_base = nullptr;
bool g_passes_started = false;

std::string_view Trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
  return s;
}

// "name=value,name=value" (spaces around either are ignored).
void ParseOverridesLocked() {
  if (g_parsed) return;
  g_parsed = true;
  const std::string list = nhllegacy::GetSettings().tweaks.Get();
  std::string_view rest = list;
  while (!rest.empty()) {
    const size_t comma = rest.find(',');
    const std::string_view item = Trim(rest.substr(0, comma));
    rest = comma == std::string_view::npos ? std::string_view() : rest.substr(comma + 1);
    if (item.empty()) continue;
    const size_t eq = item.find('=');
    if (eq == std::string_view::npos) {
      REXLOG_WARN("nhllegacy: tweak '{}' has no '=value'; ignored", item);
      continue;
    }
    g_overrides.push_back({std::string(Trim(item.substr(0, eq))),
                           std::string(Trim(item.substr(eq + 1)))});
  }
  if (!g_overrides.empty()) {
    REXLOG_INFO("nhllegacy: {} tweak(s) to set", g_overrides.size());
  }
}

std::string GuestText(u8* base, u32 address, size_t limit = 256) {
  std::string s;
  if (!address) return s;
  for (size_t i = 0; i < limit; ++i) {
    const char c = static_cast<char>(REX_LOAD_U8(address + static_cast<u32>(i)));
    if (!c) break;
    s += c;
  }
  return s;
}

bool ParseBool(std::string_view t, u32& out) {
  if (t == "1" || t == "true" || t == "on" || t == "yes") { out = 1; return true; }
  if (t == "0" || t == "false" || t == "off" || t == "no") { out = 0; return true; }
  return false;
}

bool ParseInt(std::string_view t, u32& out) {
  bool negative = false;
  if (!t.empty() && (t.front() == '-' || t.front() == '+')) {
    negative = t.front() == '-';
    t.remove_prefix(1);
  }
  int radix = 10;
  if (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) {
    radix = 16;
    t.remove_prefix(2);
  }
  u32 v = 0;
  const auto [end, ec] = std::from_chars(t.data(), t.data() + t.size(), v, radix);
  if (ec != std::errc() || end != t.data() + t.size()) return false;
  out = negative ? static_cast<u32>(-static_cast<int64_t>(v)) : v;
  return true;
}

bool ParseFloat(std::string_view t, u32& out) {
  float v = 0;
  const auto [end, ec] = std::from_chars(t.data(), t.data() + t.size(), v);
  if (ec != std::errc() || end != t.data() + t.size()) return false;
  out = std::bit_cast<u32>(v);
  return true;
}

std::string ValueText(u32 type, u32 bits) {
  if (type == kTypeBool) return bits ? "1" : "0";
  if (type == kTypeInt) return std::to_string(static_cast<int32_t>(bits));
  if (type == kTypeFloat) return std::format("{}", std::bit_cast<float>(bits));
  return std::format("0x{:08X}", bits);
}

u32 ReadValue(u8* base, u32 object, u32 type) {
  return type == kTypeBool ? REX_LOAD_U8(object + 29) : static_cast<u32>(REX_LOAD_U32(object + 40));
}

// The value, the default and the manager entry's copy, so a reset to default keeps ours.
void WriteValue(u8* base, u32 object, u32 type, u32 bits) {
  if (type == kTypeBool) {
    REX_STORE_U8(object + 28, static_cast<u8>(bits));
    REX_STORE_U8(object + 29, static_cast<u8>(bits));
    const u32 entry = REX_LOAD_U32(object + 32);
    if (entry) REX_STORE_U8(entry + 25, static_cast<u8>(bits));
  } else {
    REX_STORE_U32(object + 28, bits);
    REX_STORE_U32(object + 40, bits);
    const u32 entry = REX_LOAD_U32(object + 44);
    if (entry) REX_STORE_U32(entry + 36, bits);
  }
}

void RunPasses();

// After a typed constructor: record the default, and set the value if --nhllegacy.tweaks names it.
void OnConstructed(u8* base, u32 object, u32 type) {
  std::lock_guard lock(g_mutex);
  ParseOverridesLocked();
  if (!g_base) g_base = base;
  const u32 original = type == kTypeBool ? REX_LOAD_U8(object + 28)
                                         : static_cast<u32>(REX_LOAD_U32(object + 28));
  g_original_default.emplace(object, original);
  if (!g_passes_started && (!g_overrides.empty() ||
                            !nhllegacy::GetSettings().tweak_dump.Get().empty())) {
    g_passes_started = true;
    std::thread(RunPasses).detach();
  }
  if (g_overrides.empty()) return;
  const std::string name = GuestText(base, REX_LOAD_U32(object + 8));
  for (Override& o : g_overrides) {
    if (o.name != name) continue;
    o.matched = true;
    u32 bits = 0;
    const bool ok = type == kTypeBool  ? ParseBool(o.text, bits)
                    : type == kTypeInt ? ParseInt(o.text, bits)
                                       : ParseFloat(o.text, bits);
    if (!ok) {
      REXLOG_WARN("nhllegacy: tweak {}: '{}' isn't a {} value; left at {}", name, o.text,
                  type == kTypeBool ? "bool" : type == kTypeInt ? "int" : "float",
                  ValueText(type, ReadValue(base, object, type)));
      continue;
    }
    if (type == kTypeInt) {
      const int32_t v = static_cast<int32_t>(bits);
      const int32_t lo = static_cast<int32_t>(REX_LOAD_U32(object + 32));
      const int32_t hi = static_cast<int32_t>(REX_LOAD_U32(object + 36));
      if (lo < hi && (v < lo || v > hi)) {
        REXLOG_WARN("nhllegacy: tweak {} = {} is outside the game's range {}..{}; set anyway",
                    name, v, lo, hi);
      }
    }
    REXLOG_INFO("nhllegacy: tweak {} ({}) = {}, was {}", name,
                GuestText(base, REX_LOAD_U32(object + 4)), ValueText(type, bits),
                ValueText(type, ReadValue(base, object, type)));
    WriteValue(base, object, type, bits);
    g_applied.push_back({object, type, bits});
  }
}

// One line per setting in the list: type, name, path, value, default, range, description.
void WriteDump(u8* base, const std::string& path) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    REXLOG_WARN("nhllegacy: tweak dump: can't write {}", path);
    return;
  }
  out << "type\tname\tpath\tvalue\tdefault\tmin\tmax\tdescription\n";
  size_t count = 0;
  u32 object = REX_LOAD_U32(kListHead);
  // The list only grows at its head, so walking it from a snapshot of the head is safe. The cap
  // and the range check stop a damaged list from running away.
  while (object && count < 100000) {
    if (object < 0x80000000u || object >= 0xC0000000u) break;
    const u32 type = REX_LOAD_U32(object + 16);
    std::string value, dflt, lo, hi;
    if (type == kTypeBool || type == kTypeInt || type == kTypeFloat) {
      value = ValueText(type, ReadValue(base, object, type));
      const auto it = g_original_default.find(object);
      const u32 d = it != g_original_default.end() ? it->second
                    : type == kTypeBool            ? REX_LOAD_U8(object + 28)
                                                   : static_cast<u32>(REX_LOAD_U32(object + 28));
      dflt = ValueText(type, d);
      if (type != kTypeBool) {
        lo = ValueText(type, REX_LOAD_U32(object + 32));
        hi = ValueText(type, REX_LOAD_U32(object + 36));
      }
    } else {
      for (u32 off = 28; off <= 44; off += 4) {
        value += std::format("{}{:08X}", off == 28 ? "" : " ", static_cast<u32>(REX_LOAD_U32(object + off)));
      }
    }
    std::string desc = GuestText(base, REX_LOAD_U32(object + 12), 1024);
    for (char& c : desc) {
      if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    }
    const char* type_name = type == kTypeBool ? "bool" : type == kTypeInt ? "int"
                            : type == kTypeFloat ? "float" : nullptr;
    out << (type_name ? std::string(type_name) : std::format("type{}", type)) << '\t'
        << GuestText(base, REX_LOAD_U32(object + 8)) << '\t'
        << GuestText(base, REX_LOAD_U32(object + 4)) << '\t' << value << '\t' << dflt << '\t'
        << lo << '\t' << hi << '\t' << desc << '\n';
    ++count;
    object = REX_LOAD_U32(object + 20);
  }
  REXLOG_INFO("nhllegacy: tweak dump: {} settings written to {}", count, path);
}

void RunPasses() {
  const auto start = std::chrono::steady_clock::now();
  for (size_t pass = 0; pass < std::size(kPassSeconds); ++pass) {
    std::this_thread::sleep_until(start + std::chrono::seconds(kPassSeconds[pass]));
    std::lock_guard lock(g_mutex);
    u8* base = g_base;
    if (pass == 0) {
      for (const Override& o : g_overrides) {
        if (!o.matched) {
          REXLOG_WARN("nhllegacy: tweak {}: no bool, int or float setting has that name (yet)",
                      o.name);
        }
      }
    }
    size_t changed = 0;
    for (const Applied& a : g_applied) {
      const u32 now = ReadValue(base, a.object, a.type);
      if (now == a.bits) continue;
      ++changed;
      REXLOG_WARN("nhllegacy: tweak {}: the game changed it to {} after it was set; set to {} "
                  "again ({} s)",
                  GuestText(base, REX_LOAD_U32(a.object + 8)), ValueText(a.type, now),
                  ValueText(a.type, a.bits), kPassSeconds[pass]);
      WriteValue(base, a.object, a.type, a.bits);
    }
    if (!g_applied.empty()) {
      REXLOG_INFO("nhllegacy: tweak check at {} s: {} of {} held", kPassSeconds[pass],
                  g_applied.size() - changed, g_applied.size());
    }
    const std::string dump = nhllegacy::GetSettings().tweak_dump.Get();
    if (!dump.empty()) WriteDump(base, dump);
  }
}

}  // namespace

// The three constructors whose values can be set (see the table above). Each returns the object.
REX_HOOK_RAW(sub_8256A580) {
  const u32 object = ctx.r3.u32;
  __imp__sub_8256A580(ctx, base);
  OnConstructed(base, object, kTypeBool);
}

REX_HOOK_RAW(sub_8256A7D0) {
  const u32 object = ctx.r3.u32;
  __imp__sub_8256A7D0(ctx, base);
  OnConstructed(base, object, kTypeInt);
}

REX_HOOK_RAW(sub_8256AA58) {
  const u32 object = ctx.r3.u32;
  __imp__sub_8256AA58(ctx, base);
  OnConstructed(base, object, kTypeFloat);
}
