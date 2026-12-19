// nhllegacy - guest vblank locked to the display (--nhllegacy.vblank_lock, 2026-12-12).
//
// The game paces itself on the guest vblank: each swap waits for a later one, 60 a second. The
// SDK raises it from a timer of its own (gpu.vblank_rate, 0 = the title's 60 Hz), which knows
// nothing of the display. On a display at 60 or 120 Hz the two clocks drift apart (a "60 Hz"
// display is often 59.94 or 60.02 Hz), and the moment a game frame is ready slides slowly through
// the display's refresh. While it sits near a refresh, frames land on one side or the other of it
// by chance: some stay up one refresh too long and the next one too short (the "2:283 1:11 3:6"
// spread frame_log shows in live play), and every few seconds of drift one frame is shown twice
// and one skipped. That reads as uneven 60 fps even on a 60 Hz display.
//
// This file times the display's own refreshes (IDXGIOutput::WaitForVBlank on the display the
// window is on) and steers gpu.vblank_rate so the guest vblank comes a set lead before a refresh:
// the rate is the display's (60 Hz: the same; 120 Hz: half of it; 59.94 Hz: 59.94) plus a small
// correction, at most 0.5%, that pulls the phase to the lead over about a second. The frame then
// reaches the screen at the next refresh, every time, with the least wait. The setting is written
// at the title layer, so it isn't saved to the config file and a value from the command line or
// the config file (a benchmark's --gpu.vblank_rate=240) wins and turns the lock off.
//
// --nhllegacy.frame_rate=120 (2026-12-13) runs the guest vblank at 120: live play then makes 120
// different frames a second (checked frame by frame), and the clock still follows real time. The
// lock works the same way against 120 (a 120 Hz display: every refresh; 240 Hz: every second).
// On a display under 110 Hz it stays at 60. Unlocked, it writes 120 itself.
//
// --nhllegacy.frame_rate=144 (2026-12-15) runs it at 144 on a display at a multiple of 144 Hz
// (locked like 120: every refresh at 144 Hz) or one with VRR at 144 Hz or faster (unlocked, its
// own timer at 144). Anywhere else 144 can't show evenly, so it falls back to 120's rules. Live
// play keeps its speed: the HUD clock ran 24-25 game seconds per 4 s at 60 and at 144, and 8-10
// at 60 and 240 in a stretch where the game's clock ran slower (rate-probe route, 1x).
//
// Displays whose rate isn't within 0.6 Hz of a multiple of 60 (144, 165 Hz) are left on the SDK's
// own timer (once locked, it lets go past 1 Hz, so a rate measured near the edge doesn't flap).
// So is a VRR display (G-Sync, FreeSync), even in a 120 Hz mode: it refreshes when each frame
// arrives, so there is no fixed refresh to lock to, and WaitForVBlank's timing follows our own
// presents (at 120 Hz on a G-Sync display the lock turned on and off 600 times in 4 minutes,
// 2026-12-13). It shows in the frame statistics: frames at 60 fps that stay up one refresh each
// where the mode would give them 2. Not always: the tester's G-Sync display at a forced 120 Hz
// showed each 60 fps frame for 2 refreshes (frame doubling) while the measured rate wandered
// between 117.8 and 122 Hz, and the lock let go 203 times in 35 minutes. So the wandering counts
// too: when the lock lets go of a rate 5 times within a minute, the display's refreshes aren't
// steady enough to lock to, and it stays on the SDK's timer until the window moves to another
// display.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi1_4.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <string>
#include <thread>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>

#include "nhllegacy_settings.h"

namespace nhllegacy {
double ShareOfFramesOnOneRefresh();  // nhllegacy_frametime.cpp
bool DisplayFoundVrr();              // nhllegacy_display.cpp
}

#pragma comment(lib, "dxgi.lib")

namespace nhllegacy {

std::string HookPresentsOnce();  // nhllegacy_frametime.cpp

namespace {

std::atomic<bool> g_stop{false};
std::thread g_thread;
std::atomic<HWND> g_window{nullptr};
std::atomic<int64_t> g_guest_vblank_qpc{0};
std::atomic<int64_t> g_present_qpc{0};  // the game's latest present (the SDK's Present call)
std::atomic<int> g_guest_hz{60};           // the frame rate the guest vblank is set up for

double QpcPerSecond() {
  static const double f = [] {
    LARGE_INTEGER q;
    QueryPerformanceFrequency(&q);
    return static_cast<double>(q.QuadPart);
  }();
  return f;
}

int64_t Qpc() {
  LARGE_INTEGER t;
  QueryPerformanceCounter(&t);
  return t.QuadPart;
}

// The DXGI output showing `monitor`, or null.
IDXGIOutput* FindOutput(IDXGIFactory1* factory, HMONITOR monitor) {
  IDXGIAdapter1* adapter = nullptr;
  for (UINT a = 0; factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
    IDXGIOutput* output = nullptr;
    for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
      DXGI_OUTPUT_DESC desc = {};
      if (SUCCEEDED(output->GetDesc(&desc)) && desc.Monitor == monitor) {
        adapter->Release();
        return output;
      }
      output->Release();
    }
    adapter->Release();
  }
  return nullptr;
}

double ModeHz(HMONITOR monitor) {
  MONITORINFOEXW info = {};
  info.cbSize = sizeof(info);
  if (!GetMonitorInfoW(monitor, &info)) return 60.0;
  DEVMODEW mode = {};
  mode.dmSize = sizeof(mode);
  if (!EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) ||
      mode.dmDisplayFrequency < 2) {
    return 60.0;
  }
  // Windows lists 59.94 Hz as 59 and 119.88 as 119: the measured period refines it.
  const double hz = mode.dmDisplayFrequency;
  return (mode.dmDisplayFrequency % 10 == 9) ? (hz + 1.0) * 1000.0 / 1001.0 : hz;
}

rex::SettingBase* VblankRate() {
  auto found = rex::GetSettingsRegistry().Find("gpu.vblank_rate");
  return found ? *found : nullptr;
}

// Writes the rate at the title layer. False when a higher layer holds the setting.
bool SetRate(rex::SettingBase* rate, double hz) {
  if (!rate || rate->GetLayer() > rex::SettingLayer::kTitle) return false;
  return rate->SetText(rex::SettingLayer::kTitle, hz > 0 ? std::format("{:.5f}", hz) : "0")
      .has_value();
}

// The frame rate wanted on a display whose mode is `mode_hz`: 120 with frame_rate=120 on a display
// that can show it, 144 with frame_rate=144 on one at a multiple of 144 Hz or with VRR (`vrr`).
// The mode's rate, not the measured one: on a VRR display WaitForVBlank follows our own presents,
// and a measured rate sitting at the line flipped 60/120 about 30 times in 3 s (tester log 005,
// 2026-12-14, FreeSync at "110 Hz" in a 120 Hz mode).
int TargetHz(double mode_hz, bool vrr) {
  const u32 wanted = GetSettings().frame_rate.Get();
  if (wanted < 120) return 60;
  if (wanted >= 144 && mode_hz >= 143.0) {
    const double k = std::round(mode_hz / 144.0);
    if (vrr || std::abs(mode_hz / k - 144.0) < 1.0) return 144;
  }
  return mode_hz >= 110.0 ? 120 : 60;
}

void Run() {
  rex::SettingBase* rate = VblankRate();
  if (!rate) {
    REXLOG_WARN("nhllegacy: vblank lock: no gpu.vblank_rate setting");
    return;
  }
  if (rate->GetLayer() > rex::SettingLayer::kTitle) {
    REXLOG_INFO("nhllegacy: vblank lock: off, gpu.vblank_rate is set to {}", rate->GetText());
    return;
  }
  IDXGIFactory1* factory = nullptr;
  if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
    REXLOG_WARN("nhllegacy: vblank lock: no DXGI factory");
    return;
  }
  const double qpc_s = QpcPerSecond();
  HMONITOR monitor = nullptr;
  IDXGIOutput* output = nullptr;
  double period = 0;       // the display's refresh period, seconds (measured)
  double mode_hz = 60;      // the display mode's rate, read once a second
  int64_t last_vblank = 0;  // QPC of the last display vblank seen
  int misfits = 0;          // vblank intervals in a row that fit no whole number of periods
  bool locked = false;
  bool vrr = false;         // the display refreshes on each frame: nothing to lock to
  bool unsteady = false;    // the lock kept letting go of a wandering rate: given up
  std::vector<std::chrono::steady_clock::time_point> let_go;  // rate unlocks in the last minute
  double low_hz = 1e9, high_hz = 0;  // the rates it let go at
  int multiple = 0;         // display refreshes per guest vblank
  double written = -1;      // the rate last written
  auto last_write = std::chrono::steady_clock::now();
  auto last_check = std::chrono::steady_clock::time_point{};
  auto last_report = std::chrono::steady_clock::now();
  double sum_abs_error = 0, worst_error = 0;
  int samples = 0;
  double sum_margin = 0, min_margin = 1;
  int presents = 0;
  // WaitForVBlank coming back at once (2026-12-19: the one host-side game hitch of a 3-hour soak
  // came with this thread at 85% of a core): in a row, and in the current 5 s.
  int early_streak = 0, early_count = 0;
  auto last_early_report = std::chrono::steady_clock::now();

  const bool lock_on = GetSettings().vblank_lock.Get();
  int target = 60;
  int reported_target = 0;
  // Unlocked: the SDK's own timer at the target (0 is its 60).
  auto run_free = [&] {
    const double hz = target > 60 ? double(target) : 0.0;
    if (written != hz) {
      if (!SetRate(rate, hz)) return false;
      written = hz;
    }
    return true;
  };
  auto unlock = [&](const char* why) {
    if (locked) {
      REXLOG_INFO("nhllegacy: vblank lock: off ({})", why);
      written = -1;
      locked = false;
    }
    run_free();
  };

  while (!g_stop) {
    // Which display the window is on, every second (it can be moved, or go fullscreen elsewhere).
    const auto now_clock = std::chrono::steady_clock::now();
    if (now_clock - last_check > std::chrono::seconds(1)) {
      last_check = now_clock;
      HWND window = g_window.load();
      HMONITOR m = MonitorFromWindow(window ? window : GetDesktopWindow(),
                                     MONITOR_DEFAULTTOPRIMARY);
      if (m != monitor || !output) {
        if (output) output->Release();
        output = FindOutput(factory, m);
        monitor = m;
        period = 1.0 / ModeHz(m);
        last_vblank = 0;
        misfits = 0;
        vrr = false;
        unsteady = false;
        let_go.clear();
        low_hz = 1e9, high_hz = 0;
      }
      mode_hz = ModeHz(m);
      if (rate->GetLayer() > rex::SettingLayer::kTitle) {
        REXLOG_INFO("nhllegacy: vblank lock: off, gpu.vblank_rate was set to {}",
                    rate->GetText());
        break;
      }
    }
    if (!output) {
      target = TargetHz(mode_hz, vrr || nhllegacy::DisplayFoundVrr());
      g_guest_hz.store(target);
      unlock("no display output");
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      continue;
    }
    if (FAILED(output->WaitForVBlank())) {
      unlock("WaitForVBlank failed");
      if (output) output->Release();
      output = nullptr;
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      continue;
    }
    const int64_t t = Qpc();
    // A wait that ends well before a refresh could have come means the output isn't refreshing
    // (display off or asleep, a mode change, the output lost): don't spin on it, and say so.
    if (last_vblank && (t - last_vblank) / qpc_s < 0.25 * period) {
      ++early_count;
      if (++early_streak >= 8) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } else {
      early_streak = 0;
    }
    if (now_clock - last_early_report > std::chrono::seconds(5)) {
      if (early_count >= 20)
        REXLOG_INFO("nhllegacy: vblank lock: WaitForVBlank came back early {} times in the last "
                    "{:.1f} s (display {:.1f} Hz): the display isn't refreshing (off, asleep or "
                    "changing mode)",
                    early_count,
                    std::chrono::duration<double>(now_clock - last_early_report).count(),
                    1.0 / period);
      early_count = 0;
      last_early_report = now_clock;
    }
    if (last_vblank) {
      const double dt = (t - last_vblank) / qpc_s;
      const double n = std::round(dt / period);
      if (n >= 1 && std::abs(dt - n * period) < 0.2 * period) {
        period += 0.01 * (dt / n - period);
        misfits = 0;
      } else if (++misfits >= 30) {
        // The display's mode changed (refresh_rate switched it): start from its new rate.
        period = 1.0 / ModeHz(monitor);
        misfits = 0;
      }
    }
    last_vblank = t;

    const double display_hz = 1.0 / period;
    target = TargetHz(mode_hz, vrr || nhllegacy::DisplayFoundVrr());
    g_guest_hz.store(target);
    if (target != reported_target) {
      if (reported_target || target != 60) {
        const u32 wanted = GetSettings().frame_rate.Get();
        REXLOG_INFO("nhllegacy: frame rate {} ({})", target,
                    static_cast<u32>(target) == wanted || (wanted < 120 && target == 60)
                        ? std::format("frame_rate={}", wanted)
                        : std::format("frame_rate={}, the display is at {:.0f} Hz{}", wanted,
                                      mode_hz, vrr ? " with VRR" : ""));
      }
      reported_target = target;
      if (locked) {
        locked = false;  // lock again against the new rate
        written = -1;
      }
    }
    if (!lock_on) {
      if (!run_free()) break;
      continue;
    }
    if (unsteady) {
      run_free();
      continue;
    }
    if (!vrr && nhllegacy::DisplayFoundVrr()) {
      // refresh_rate=auto's first frames already showed VRR (nhllegacy_display.cpp).
      REXLOG_INFO("nhllegacy: vblank lock: off, the display uses VRR (G-Sync or FreeSync)");
      unlock("VRR");
      vrr = true;
    }
    const int k = static_cast<int>(std::lround(display_hz / target));
    if (k < 1 || std::abs(display_hz / k - target) > (locked ? 1.0 : 0.6)) {
      if (locked) {
        // A rate that was locked moved away: count it.
        const auto now_t = std::chrono::steady_clock::now();
        std::erase_if(let_go, [&](auto when) { return now_t - when > std::chrono::minutes(1); });
        let_go.push_back(now_t);
        low_hz = std::min(low_hz, display_hz), high_hz = std::max(high_hz, display_hz);
        if (let_go.size() >= 5) {
          unlock(std::format("display at {:.2f} Hz", display_hz).c_str());
          REXLOG_INFO("nhllegacy: vblank lock: off until the window moves to another display: its "
                      "refresh rate isn't steady (it moved between {:.1f} and {:.1f} Hz, {} times in a "
                      "minute; VRR such as G-Sync or FreeSync paces frames itself)",
                      low_hz, high_hz, let_go.size());
          unsteady = true;
          continue;
        }
      }
      unlock(std::format("display at {:.2f} Hz", display_hz).c_str());
      continue;
    }
    if (k >= 2) {
      const double one = nhllegacy::ShareOfFramesOnOneRefresh();
      if (one > 0.9) {
        if (!vrr) {
          REXLOG_INFO("nhllegacy: vblank lock: off, the display shows each frame as it arrives "
                      "({:.0f}% of frames on one refresh at {:.0f} Hz: VRR, G-Sync or FreeSync)",
                      one * 100, display_hz);
          unlock("VRR");
          vrr = true;
        }
        run_free();
        continue;
      }
    }
    if (vrr) {
      run_free();
      continue;
    }
    if (!locked || k != multiple) {
      locked = true;
      multiple = k;
      REXLOG_INFO("nhllegacy: vblank lock: on, display at {:.3f} Hz, guest vblank every {} "
                  "refresh{}",
                  display_hz, k, k > 1 ? "es" : "");
    }

    // Phase of the latest guest vblank after this display vblank's grid, against the lead.
    const int64_t guest = g_guest_vblank_qpc.load();
    if (!guest) continue;
    const double lead = std::clamp(0.3 * period, 0.0025, 0.004);
    double phase = std::fmod((guest - t) / qpc_s, period);
    if (phase < 0) phase += period;
    double error = phase - (period - lead);  // > 0: the guest vblank comes late
    if (error > period / 2) error -= period;
    if (error < -period / 2) error += period;
    // How long before the refresh after it the latest present was made (its margin).
    if (const int64_t present = g_present_qpc.exchange(0); present) {
      double since = std::fmod((present - t) / qpc_s, period);
      if (since < 0) since += period;
      const double margin = period - since;
      sum_margin += margin;
      min_margin = std::min(min_margin, margin);
      ++presents;
    }
    sum_abs_error += std::abs(error);
    worst_error = std::max(worst_error, std::abs(error));
    ++samples;

    // Late: run a little fast until it's back, over about a second.
    const double correction = std::clamp(error / 1.0, -0.005, 0.005);
    const double hz = display_hz / k * (1.0 + correction);
    if (std::abs(hz - written) > 0.0005 &&
        now_clock - last_write > std::chrono::milliseconds(100)) {
      if (!SetRate(rate, hz)) break;
      written = hz;
      last_write = now_clock;
    }
    if (now_clock - last_report > std::chrono::seconds(30) && samples) {
      REXLOG_INFO("nhllegacy: vblank lock: display {:.3f} Hz, guest {:.3f} Hz, phase error mean "
                  "{:.2f} ms, worst {:.2f} ms; presents {:.2f} ms before the refresh on average, "
                  "{:.2f} at least",
                  display_hz, written, sum_abs_error / samples * 1000, worst_error * 1000,
                  presents ? sum_margin / presents * 1000 : 0.0,
                  presents ? min_margin * 1000 : 0.0);
      last_report = now_clock;
      sum_abs_error = worst_error = sum_margin = 0;
      min_margin = 1;
      samples = presents = 0;
    }
  }
  if (locked) SetRate(rate, 0);
  if (output) output->Release();
  factory->Release();
}

}  // namespace

void VblankLockOnPresent(int64_t qpc) { g_present_qpc.store(qpc, std::memory_order_relaxed); }

void VblankLockOnGuestVblank() { g_guest_vblank_qpc.store(Qpc(), std::memory_order_relaxed); }

int GuestFrameRate() { return g_guest_hz.load(std::memory_order_relaxed); }

// Runs with vblank_lock off too: then it only sets the frame rate.
void StartVblankLock(void* window) {
  if (g_thread.joinable()) return;
  if (const std::string hooked = HookPresentsOnce(); !hooked.empty()) {
    REXLOG_INFO("nhllegacy: vblank lock: presents not timed ({})", hooked);
  }
  g_window = static_cast<HWND>(window);
  g_stop = false;
  g_thread = std::thread([] {
    SetThreadDescription(GetCurrentThread(), L"nhllegacy vblank lock");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    Run();
  });
}

void StopVblankLock() {
  g_stop = true;
  if (g_thread.joinable()) g_thread.join();
}

}  // namespace nhllegacy
