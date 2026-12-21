// nhllegacy - ReXGlue Recompiled Project
//
// EA's front-end bypass, from the command line (--nhllegacy.fe_bypass): the game goes from boot
// into a match, practice or the tutorial with no menu presses. Plan: docs/DEV-TOOLS-PLAN.md,
// step 3.
//
// The retail executable keeps EA's developer commands in a table at 0x839BDE04
// ({handler, name, 0, 0}). Nothing in the retail game runs them; each handler only writes a few
// globals, which the front end then acts on:
//
//   command                          mode  4A0   4A4   DBC8  DBCC  DBD0  4A8  499
//   EnableFEBypass a b c d           0     a     b     c     d     -1    -    -
//   EnableFEBypass_Path p            0     0     -1    0     0     -1    p    -
//   EnableFEBypass_Generic m         m     -1    -1    -1    -1    -1    -    -
//   EnableFEBypass_Practice d        7     -1    -1    -1    -1    d     -    -
//   EnableFEBypass_PracticeDetailed  7     b     c     d     e     a     -    1
//     a b c d e
//   EnableFEBypass_Tutorial d        6     -1    -1    0     -1    d     -    -
//
// (4A0 is 0x83BCE4A0 and so on; DBxx are 0x839BDBxx.) Every form also sets "bypass on"
// (0x83BCE498 = 1) and "done" (0x839BDBBE) = 0. Handlers sub_8298C1F8, sub_8298C240,
// sub_8298C2D0, sub_8298C358 (callback sub_8297D338), sub_8298C3A0, sub_8298C430; the plain form
// parses four numbers through sub_8297D4D8 into sub_8297D2D8.
//
// What the front end does with them:
// - Front end init (sub_8299B8A0) calls sub_8297CF60, which allocates a small script player
//   ("FeSystemBypass_Hack": a tick counter at -1 and a step) only if the bypass is on. So the
//   globals must be written before that; the hook below writes them first thing in
//   sub_8299B8A0.
// - The boot flow (sub_82AC6CE8), as it reaches Press Start, sets the counter to 0
//   (sub_8297D030), which starts the script.
// - The front end's update (sub_82986660) runs the player (sub_8297D0A8) once per call: it
//   walks a table of {tick, type, arg} steps: type 1 presses front-end input `arg` at `tick` and
//   releases it 3 ticks later (0x839BDBD8), type 2 calls the starter, type 3 stops. EA's
//   FEBypassAdjustTime and FEBypassAdjust commands edit the steps. With 4A8 = 0 the table is
//   0x839BDBF0:
//     1110 press input 0 · 2200 press input 3 · 6000 start · 6001 done
//   With a path (4A8 != 0) it's 0x839BDC60: eight input presses and no start.
// - The starter, by mode: 0 -> sub_829D72E8(4A0, 4A4, DBC8, DBCC); 7 -> sub_829D7318(DBD0) or,
//   with 499, sub_829D7308; 6 -> sub_829D7338(DBD0); others -> sub_829D72D0(mode). All end in
//   sub_829D7078(mode, side0, side1, side0_x, side1_x, extra): the game setup gets the mode and
//   the two sides' teams (below 220, else 0) and one more value per side, then the front end's
//   _level0.FlowSubState is set to 2. Practice (7) and the tutorial (6) also use `extra` (the
//   drill). Generic passes teams 28 and 28, values 0 and -1.
//
// Only the globals are written here; nothing of the game's own code changes. With the setting
// empty, this file does nothing but log the starter if the game ever calls it.

#include "generated/default/nhllegacy_funcs.h"

#include <charconv>
#include <chrono>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include "nhllegacy_settings.h"

namespace {

constexpr u32 kOn = 0x83BCE498u;          // u8: bypass on
constexpr u32 kDetailed = 0x83BCE499u;    // u8: practice with teams (PracticeDetailed)
constexpr u32 kMode = 0x83BCE49Cu;        // the game mode the starter sets up
constexpr u32 kSide0 = 0x83BCE4A0u;       // team, side 0
constexpr u32 kSide1 = 0x83BCE4A4u;       // team, side 1
constexpr u32 kPath = 0x83BCE4A8u;        // nonzero: the input-only script
constexpr u32 kDone = 0x839BDBBEu;        // u8: the script finished
constexpr u32 kSide0Extra = 0x839BDBC8u;  // one more value per side
constexpr u32 kSide1Extra = 0x839BDBCCu;
constexpr u32 kDrill = 0x839BDBD0u;       // practice drill / tutorial lesson
constexpr u32 kScript = 0x839BDBF0u;      // the default script: {tick, type, arg} x 9

using Clock = std::chrono::steady_clock;
Clock::time_point g_script_started{};
bool g_script_started_set = false;

struct Values {
  int mode = 0, side0 = -1, side1 = -1, side0_extra = -1, side1_extra = -1, drill = -1, path = 0;
  bool detailed = false;
};

bool ParseInts(std::string_view text, std::vector<int>& out) {
  out.clear();
  while (!text.empty()) {
    const size_t comma = text.find(',');
    std::string_view item = text.substr(0, comma);
    while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
    while (!item.empty() && item.back() == ' ') item.remove_suffix(1);
    int v = 0;
    auto [p, ec] = std::from_chars(item.data(), item.data() + item.size(), v);
    if (ec != std::errc() || p != item.data() + item.size()) return false;
    out.push_back(v);
    if (comma == std::string_view::npos) break;
    text.remove_prefix(comma + 1);
  }
  return true;
}

// "<kind>[:n,n,...][@tick]" -> the values one of EA's commands would have written.
bool Parse(std::string_view spec, Values& v, int& start_tick, std::string& why) {
  start_tick = -1;
  if (const size_t at = spec.rfind('@'); at != std::string_view::npos) {
    std::vector<int> t;
    if (!ParseInts(spec.substr(at + 1), t) || t.size() != 1 || t[0] < 1) {
      why = "the start tick after '@' isn't a positive number";
      return false;
    }
    start_tick = t[0];
    spec = spec.substr(0, at);
  }
  const size_t colon = spec.find(':');
  const std::string_view kind = spec.substr(0, colon);
  std::vector<int> a;
  if (colon != std::string_view::npos && !ParseInts(spec.substr(colon + 1), a)) {
    why = "the numbers after ':' must be integers, comma separated";
    return false;
  }
  if (kind == "match") {  // EnableFEBypass a b c d
    if (a.size() != 2 && a.size() != 4) {
      why = "match takes two teams, or two teams and a value per side";
      return false;
    }
    v.mode = 0;
    v.side0 = a[0];
    v.side1 = a[1];
    v.side0_extra = a.size() == 4 ? a[2] : 0;
    v.side1_extra = a.size() == 4 ? a[3] : -1;
  } else if (kind == "path") {  // EnableFEBypass_Path p
    if (a.size() != 1) {
      why = "path takes one number";
      return false;
    }
    v.mode = 0;
    v.side0 = 0;
    v.side0_extra = 0;
    v.side1_extra = 0;
    v.path = a[0];
  } else if (kind == "mode") {  // EnableFEBypass_Generic m
    if (a.size() != 1) {
      why = "mode takes one number";
      return false;
    }
    v.mode = a[0];
  } else if (kind == "practice") {  // _Practice d, or _PracticeDetailed d a b c e
    if (a.size() != 1 && a.size() != 5) {
      why = "practice takes a drill, or a drill, two teams and a value per side";
      return false;
    }
    v.mode = 7;
    v.drill = a[0];
    if (a.size() == 5) {
      v.detailed = true;
      v.side0 = a[1];
      v.side1 = a[2];
      v.side0_extra = a[3];
      v.side1_extra = a[4];
    }
  } else if (kind == "tutorial") {  // _Tutorial d
    if (a.size() != 1) {
      why = "tutorial takes one number";
      return false;
    }
    v.mode = 6;
    v.drill = a[0];
    v.side0_extra = 0;
  } else {
    why = "the kind must be match, path, mode, practice or tutorial";
    return false;
  }
  return true;
}

void Apply(u8* base) {
  const std::string spec = nhllegacy::GetSettings().fe_bypass.Get();
  if (spec.empty()) return;
  Values v;
  int start_tick = -1;
  std::string why;
  if (!Parse(spec, v, start_tick, why)) {
    REXLOG_WARN("nhllegacy: fe_bypass '{}' ignored: {}", spec, why);
    return;
  }
  REX_STORE_U8(kOn, 1);
  REX_STORE_U8(kDone, 0);
  REX_STORE_U8(kDetailed, v.detailed ? 1 : 0);
  REX_STORE_U32(kMode, static_cast<u32>(v.mode));
  REX_STORE_U32(kSide0, static_cast<u32>(v.side0));
  REX_STORE_U32(kSide1, static_cast<u32>(v.side1));
  REX_STORE_U32(kSide0Extra, static_cast<u32>(v.side0_extra));
  REX_STORE_U32(kSide1Extra, static_cast<u32>(v.side1_extra));
  REX_STORE_U32(kDrill, static_cast<u32>(v.drill));
  REX_STORE_U32(kPath, static_cast<u32>(v.path));
  if (start_tick > 0 && v.path == 0) {
    // As FEBypassAdjustTime would: move the start step (2) and the stop after it (3).
    REX_STORE_U32(kScript + 2 * 12, static_cast<u32>(start_tick));
    REX_STORE_U32(kScript + 3 * 12, static_cast<u32>(start_tick + 1));
  }
  std::string script;
  const int steps = v.path == 0 ? 4 : 0;
  for (int i = 0; i < steps; ++i) {
    const u32 e = kScript + 12 * i;
    script += std::format("{}{} {} {}", i ? " · " : "", static_cast<int>(REX_LOAD_U32(e)),
                          static_cast<int>(REX_LOAD_U32(e + 4)), static_cast<int>(REX_LOAD_U32(e + 8)));
  }
  REXLOG_INFO("nhllegacy: fe_bypass '{}': mode {}, sides {} and {} ({}, {}), drill {}, path {}{}{}",
              spec, v.mode, v.side0, v.side1, v.side0_extra, v.side1_extra, v.drill, v.path,
              script.empty() ? "" : "; script (tick type arg) ", script);
}

}  // namespace

// Front end init: the bypass globals go in before it decides whether to make the script player.
REX_HOOK_RAW(sub_8299B8A0) {
  Apply(base);
  __imp__sub_8299B8A0(ctx, base);
}

// The boot flow starts the script (counter = 0) as it reaches Press Start.
REX_HOOK_RAW(sub_8297D030) {
  if (ctx.r4.u32 == 0 && !g_script_started_set) {
    g_script_started = Clock::now();
    g_script_started_set = true;
    REXLOG_INFO("nhllegacy: fe_bypass: the script starts (Press Start reached)");
  }
  __imp__sub_8297D030(ctx, base);
}

// Every bypass ends here: log what it starts, and when.
REX_HOOK_RAW(sub_829D7078) {
  const double since = g_script_started_set
                           ? std::chrono::duration<double>(Clock::now() - g_script_started).count()
                           : -1.0;
  REXLOG_INFO("nhllegacy: fe_bypass: start mode {}, sides {} and {} ({}, {}), drill {}, {:.1f} s "
              "after the script started",
              static_cast<int>(ctx.r3.u32), static_cast<int>(ctx.r4.u32),
              static_cast<int>(ctx.r5.u32), static_cast<int>(ctx.r6.u32),
              static_cast<int>(ctx.r7.u32), static_cast<int>(ctx.r8.u32), since);
  __imp__sub_829D7078(ctx, base);
}
