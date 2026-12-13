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
// Displays whose rate isn't within 0.6 Hz of a multiple of 60 (144, 165 Hz) are left on the SDK's
// own timer (once locked, it lets go past 1 Hz, so a rate measured near the edge doesn't flap).
// So is a VRR display (G-Sync, FreeSync), even in a 120 Hz mode: it refreshes when each frame
// arrives, so there is no fixed refresh to lock to, and WaitForVBlank's timing follows our own
// presents (at 120 Hz on a G-Sync display the lock turned on and off 600 times in 4 minutes,
// 2026-12-13). It shows in the frame statistics: frames at 60 fps that stay up one refresh each
// where the mode would give them 2.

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

#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>

#include "nhllegacy_settings.h"

namespace nhllegacy {
double ShareOfFramesOnOneRefresh();  // nhllegacy_frametime.cpp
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
  int64_t last_vblank = 0;  // QPC of the last display vblank seen
  int misfits = 0;          // vblank intervals in a row that fit no whole number of periods
  bool locked = false;
  bool vrr = false;         // the display refreshes on each frame: nothing to lock to
  int multiple = 0;         // display refreshes per guest vblank
  double written = -1;      // the rate last written
  auto last_write = std::chrono::steady_clock::now();
  auto last_check = std::chrono::steady_clock::time_point{};
  auto last_report = std::chrono::steady_clock::now();
  double sum_abs_error = 0, worst_error = 0;
  int samples = 0;
  double sum_margin = 0, min_margin = 1;
  int presents = 0;

  auto unlock = [&](const char* why) {
    if (locked) {
      REXLOG_INFO("nhllegacy: vblank lock: off ({})", why);
      SetRate(rate, 0);
      written = -1;
      locked = false;
    }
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
      }
      if (rate->GetLayer() > rex::SettingLayer::kTitle) {
        REXLOG_INFO("nhllegacy: vblank lock: off, gpu.vblank_rate was set to {}",
                    rate->GetText());
        break;
      }
    }
    if (!output) {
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
    const int k = static_cast<int>(std::lround(display_hz / 60.0));
    if (k < 1 || std::abs(display_hz / k - 60.0) > (locked ? 1.0 : 0.6)) {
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
        continue;
      }
    }
    if (vrr) continue;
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

void StartVblankLock(void* window) {
  if (!GetSettings().vblank_lock.Get() || g_thread.joinable()) return;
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
