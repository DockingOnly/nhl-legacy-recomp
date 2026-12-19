// nhllegacy - display refresh rate (--nhllegacy.refresh_rate).
//
// The game makes a frame every 1 or 2 guest vblanks of 60 Hz. A display whose refresh rate isn't
// a multiple of 60 can't show that evenly without VRR: at 144 Hz a 60 fps frame stays up for 2 or
// 3 refreshes (13.9 or 20.8 ms), which reads as judder (measured with --nhllegacy.frame_log,
// docs/LOG.md 2026-12-12). In fullscreen, refresh_rate=auto switches such a display to the same
// resolution at the highest multiple of 60 it offers below its current rate (144 Hz -> 120 Hz)
// for as long as the game runs. The change is temporary (CDS_FULLSCREEN): Windows keeps the
// desktop's own mode and puts it back when the game exits, and RestoreRefreshRate does it sooner.
//
// With VRR (G-Sync, FreeSync, HDMI VRR) the display already waits for each frame, so there is
// nothing to fix and no switch is needed. No Windows API says whether VRR is on, and NVIDIA's
// and AMD's each cover one vendor, so auto doesn't ask: it watches. For the first frames it reads
// the frame statistics of the game's presents (the refresh each frame went out on and that
// refresh's time). On a fixed-rate display every frame goes out on the display's own refreshes,
// so the time between two frames divided by the refreshes between them is the refresh period
// (6.94 ms at 144 Hz). With VRR a refresh lasts as long as the game's frame (16.7 ms at 60 fps).
// When the frames show the fixed period, auto switches; when they don't, the display is left
// alone. A number for refresh_rate switches at once, without watching.
//
// With frame_rate=144 (2026-12-15) the frames come 144 a second: auto leaves a display at a
// multiple of 144 Hz alone and switches another to a 144 Hz mode if it has one (165 or 240 Hz ->
// 144), the same way. Without one, a display at a multiple of 60 is left alone and any other
// switches as above; the game then runs at 120 (nhllegacy_vblank.cpp).

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <format>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>

#include <dock/rex13/dock_toasts.h>

#include "nhllegacy_settings.h"

namespace nhllegacy {
namespace {

std::mutex g_mutex;
std::wstring g_device;  // the display whose mode was changed, empty when none
bool g_restored = false;  // the game is closing: switch no more

// refresh_rate=auto watching the first frames reach the screen. The fields after `probing` are
// set before it turns on and then used only by the thread that presents.
std::atomic<bool> g_probing{false};
std::atomic<bool> g_vrr{false};  // the probe found VRR: the vblank lock has nothing to lock to
struct Probe {
  std::wstring device;
  DEVMODEW mode = {};  // the mode to switch to
  DWORD hz = 0;
  std::string where, want;
  double period_ms = 0;  // the display's refresh period
  double qpc_per_ms = 1;
  bool have = false;
  int64_t last_qpc = 0;
  u32 last_refresh = 0, last_count = 0;
  int fixed = 0, other = 0;  // frames whose time per refresh was, or wasn't, the refresh period
} g_probe;

// Enough frames to tell (2 s at 60 fps), and when to stop trying (30 s).
constexpr int kProbeFrames = 120;
constexpr int kProbeGiveUp = 1800;

std::string SettingText(std::string_view name) {
  auto found = rex::GetSettingsRegistry().Find(name);
  return found ? (*found)->GetText() : std::string();
}

std::string Narrow(const wchar_t* text) {
  std::string out;
  for (; *text; ++text) out.push_back(*text < 128 ? static_cast<char>(*text) : '?');
  return out;
}

// The display ui.monitor names, in SDL's order: the primary display, then the others as
// EnumDisplayDevices lists them.
std::wstring MonitorDevice(int index) {
  std::vector<std::wstring> devices;
  for (int pass = 0; pass < 2; ++pass) {
    DISPLAY_DEVICEW dd = {sizeof(dd)};
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dd, 0); ++i, dd = {sizeof(dd)}) {
      if (!(dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
      const bool primary = dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE;
      if (primary == (pass == 0)) devices.push_back(dd.DeviceName);
    }
  }
  if (index < 0 || index >= static_cast<int>(devices.size())) return {};
  return devices[index];
}

// 59 and 119 are how Windows names 59.94 and 119.88 Hz.
bool MultipleOf60(DWORD hz) { return hz >= 59 && (hz % 60 <= 1 || hz % 60 == 59); }

// 143 is how Windows names 143.86 Hz.
bool MultipleOf144(DWORD hz) { return hz >= 143 && (hz % 144 <= 1 || hz % 144 == 143); }

bool Switch(const std::wstring& device, DEVMODEW mode, const std::string& where,
            const std::string& want, DWORD hz, const std::string& why) {
  std::lock_guard lock(g_mutex);
  if (g_restored) return false;
  mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
  const LONG result =
      ChangeDisplaySettingsExW(device.c_str(), &mode, nullptr, CDS_FULLSCREEN, nullptr);
  if (result != DISP_CHANGE_SUCCESSFUL) {
    REXLOG_WARN("nhllegacy: display {}: switching to {} Hz failed ({})", where,
                mode.dmDisplayFrequency, result);
    dock::rex13::ShowNotice(
        {.caption = "Display",
         .text = std::format("Couldn't switch to {} Hz; it stays at {} Hz", mode.dmDisplayFrequency, hz)});
    return false;
  }
  g_device = device;
  REXLOG_INFO("nhllegacy: display {}: {}switched to {} Hz while the game runs, so each frame "
              "stays up for the same number of refreshes (refresh_rate={}; off keeps {} Hz)",
              where, why, mode.dmDisplayFrequency, want, hz);
  dock::rex13::ShowNotice(
      {.caption = std::format("Display at {} Hz", mode.dmDisplayFrequency),
       .text = std::format("For even frames while the game runs. Back to {} Hz when it closes.", hz)});
  return true;
}

}  // namespace

bool DisplayProbing() { return g_probing.load(std::memory_order_relaxed); }

bool DisplayFoundVrr() { return g_vrr.load(std::memory_order_relaxed); }

// Called by the present hook (nhllegacy_frametime.cpp) with each new frame statistic.
void DisplayOnShown(int64_t qpc, u32 refresh, u32 present_count) {
  if (!g_probing) return;
  Probe& p = g_probe;
  // Only consecutive presents at a game's pace: at most 3 refreshes and 25 ms apart. Slower
  // frames (the boot's first seconds, a load) say nothing: under a VRR display's lowest rate it
  // repeats each frame on refreshes of its own, at the mode's period, so they look fixed (tester
  // log 005, 2026-12-14: a 3070's FreeSync display at 144 Hz saw 9 boot frames a second, 90% of
  // them "fixed", and was switched to 120 Hz; at 120 fps that ceiling then showed 10% of frames
  // twice).
  const u32 refreshes = refresh - p.last_refresh;
  if (p.have && present_count == p.last_count + 1 && refresh > p.last_refresh && refreshes <= 3) {
    const double ms = (qpc - p.last_qpc) / p.qpc_per_ms;
    if (ms > 0 && ms < 25) {
      const double per_refresh = ms / refreshes;
      if (std::abs(per_refresh - p.period_ms) < 0.3) {
        ++p.fixed;
      } else {
        ++p.other;
      }
    }
  }
  p.have = true;
  p.last_qpc = qpc;
  p.last_refresh = refresh;
  p.last_count = present_count;
  const int seen = p.fixed + p.other;
  if (seen < kProbeFrames) return;
  const int fixed_pct = p.fixed * 100 / seen;
  if (fixed_pct >= 90) {
    g_probing = false;
    const std::string why = std::format(
        "{}% of {} frames went out on its fixed {:.2f} ms refreshes (no VRR), so ", fixed_pct,
        seen, p.period_ms);
    // Not on this thread: a mode change sends messages that the window's thread answers, and
    // that thread may be waiting on this one.
    std::thread([device = p.device, mode = p.mode, where = p.where, want = p.want, hz = p.hz,
                 why] { Switch(device, mode, where, want, hz, why); })
        .detach();
  } else if (fixed_pct <= 20) {
    g_probing = false;
    g_vrr = true;
    REXLOG_INFO("nhllegacy: display {}: frames already reach it evenly ({}% of {} on its fixed "
                "{:.2f} ms refreshes; VRR such as G-Sync or FreeSync), so it stays at {} Hz",
                p.where, fixed_pct, seen, p.period_ms, p.hz);
  } else if (seen >= kProbeGiveUp) {
    g_probing = false;
    REXLOG_INFO("nhllegacy: display {}: couldn't tell whether it uses VRR ({}% of {} frames on "
                "its fixed {:.2f} ms refreshes), so it stays at {} Hz; refresh_rate=120 forces "
                "the switch",
                p.where, fixed_pct, seen, p.period_ms, p.hz);
  }
}

std::string HookPresentsOnce();  // nhllegacy_frametime.cpp

void ApplyRefreshRate() {
  const std::string want = GetSettings().refresh_rate.Get();
  if (want == "off" || want.empty()) return;
  if (SettingText("ui.fullscreen") != "true") return;
  int monitor = std::atoi(SettingText("ui.monitor").c_str());
  const std::wstring device = MonitorDevice(monitor);
  if (device.empty()) return;
  DEVMODEW current = {};
  current.dmSize = sizeof(current);
  if (!EnumDisplaySettingsW(device.c_str(), ENUM_CURRENT_SETTINGS, &current)) return;
  const DWORD hz = current.dmDisplayFrequency;
  const std::string where = std::format("{} {}x{} at {} Hz", Narrow(device.c_str()),
                                        current.dmPelsWidth, current.dmPelsHeight, hz);
  DWORD target = 0;
  const bool at144 = GetSettings().frame_rate.Get() >= 144;
  if (want == "auto") {
    if (at144 ? MultipleOf144(hz) : MultipleOf60(hz)) {
      REXLOG_INFO("nhllegacy: display {}: a multiple of {}, left as it is", where,
                  at144 ? 144 : 60);
      return;
    }
  } else {
    target = static_cast<DWORD>(std::atoi(want.c_str()));
    if (target == 0 || target == hz) return;
  }
  // The mode to use: the same size and colour depth, at the asked rate or, for auto, the
  // highest multiple of 60 below the current rate, whole rates (120) before 119.88 (119). With
  // frame_rate=144, a multiple of 144 first (144 before 143), at any rate.
  DEVMODEW best = {};
  DWORD best_score = 0;
  bool best_144 = false;
  DEVMODEW mode = {};
  mode.dmSize = sizeof(mode);
  for (DWORD i = 0; EnumDisplaySettingsW(device.c_str(), i, &mode); ++i) {
    if (mode.dmPelsWidth != current.dmPelsWidth || mode.dmPelsHeight != current.dmPelsHeight ||
        mode.dmBitsPerPel != current.dmBitsPerPel) {
      continue;
    }
    const DWORD f = mode.dmDisplayFrequency;
    DWORD score = 0;
    if (target) {
      score = f == target ? 2 : 0;
    } else if (at144 && MultipleOf144(f)) {
      score = 100000 - f * 2 + (f % 144 == 0 ? 1 : 0);
    } else if (MultipleOf60(f) && f < hz) {
      score = f * 2 + (f % 60 == 0 ? 1 : 0);
    }
    if (score > best_score) {
      best_score = score;
      best = mode;
      best_144 = !target && at144 && MultipleOf144(f);
    }
  }
  if (!target && at144 && !best_144 && MultipleOf60(hz)) {
    REXLOG_INFO("nhllegacy: display {}: no 144 Hz mode at this size, and a multiple of 60, left "
                "as it is",
                where);
    return;
  }
  if (!best_score) {
    REXLOG_INFO("nhllegacy: display {}: no {} Hz mode at this size; left as it is", where,
                target ? std::to_string(target)
                       : std::string(at144 ? "144, 60 or 120" : "60/120"));
    return;
  }
  if (target) {
    Switch(device, best, where, want, hz, "");
    return;
  }
  const std::string hooked = HookPresentsOnce();
  if (!hooked.empty()) {
    REXLOG_WARN("nhllegacy: display {}: can't watch frames reach it ({}), so it stays at {} Hz; "
                "refresh_rate=120 forces the switch",
                where, hooked, hz);
    return;
  }
  LARGE_INTEGER f;
  QueryPerformanceFrequency(&f);
  g_probe.device = device;
  g_probe.mode = best;
  g_probe.hz = hz;
  g_probe.where = where;
  g_probe.want = want;
  g_probe.period_ms = 1000.0 / hz;
  g_probe.qpc_per_ms = f.QuadPart / 1000.0;
  g_probing = true;
  REXLOG_INFO("nhllegacy: display {}: watching the first frames for VRR before choosing "
              "between {} Hz and {} Hz",
              where, hz, best.dmDisplayFrequency);
}

void RestoreRefreshRate() {
  g_probing = false;
  std::lock_guard lock(g_mutex);
  g_restored = true;
  if (g_device.empty()) return;
  ChangeDisplaySettingsExW(g_device.c_str(), nullptr, nullptr, 0, nullptr);
  g_device.clear();
}

}  // namespace nhllegacy
