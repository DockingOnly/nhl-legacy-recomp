// nhllegacy - ReXGlue Recompiled Project
//
// The performance overlay (M4, 2026-12-15): Dock UI's frame counter and performance window
// (dock::rex13, thirdparty/dock-ui) on F9, the overlay key ui.bind.performance. Each press goes
// counter -> window -> details -> off; the settings menu has the same choice. The window shows
// the frame rate, a frame-time graph, the frame time range, 1% low and pacing; its details,
// dropped open below, add jitter, input latency (Dock UI's), the host GPU's time per frame from
// the SDK's command processor (patch 0014, rex/gpu/frame_gpu_time.h) and the render size.
//
// Costs nothing while hidden: swaps and pad reads are recorded only while it shows, and the GPU
// is timed only while the details are open. It times each command list's start
// and end, two timestamps a list, far fewer than gpu.xenos.gpu_time_log puts in.
//
// A frame is the game's blocking swap, the one frame_log counts (nhllegacy_hooks.cpp), so the
// two agree. Input latency runs from the first XamInputGetState after a swap to the next swap:
// the part the game adds, not the display's.

#include "generated/default/nhllegacy_funcs.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include <rex/kernel/export.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>
#include <rex/settings_registry.h>
#include <rex/ui/ui_system.h>

#if __has_include(<rex/gpu/frame_gpu_time.h>)
#include <rex/gpu/frame_gpu_time.h>
#endif

#include <dock/dock_perf.h>
#include <dock/rex13/dock_performance.h>

#include "nhllegacy_settings.h"

namespace nhllegacy {

std::string SaveSettingsFile();  // nhllegacy_menu.cpp
int GuestFrameRate();            // nhllegacy_vblank.cpp
void FrameTimeOnInput();         // nhllegacy_frametime.cpp

namespace {

// Recording swaps and pad reads: while the counter or the window shows.
std::atomic<bool> g_recording{false};

// --- GPU time ------------------------------------------------------------------------------------

struct GpuFrame {
  int64_t at_ns = 0;  // when it arrived (a frame or two after it was drawn)
  float busy_ms = 0;
};

std::mutex g_gpu_mutex;
std::array<GpuFrame, 512> g_gpu;  // a ring: 1 s at up to 500 frames a second
size_t g_gpu_next = 0, g_gpu_count = 0;
std::atomic<bool> g_gpu_timing{false};

int64_t NowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

// The command processor's thread, once per frame the GPU has finished.
[[maybe_unused]] void OnFrameGpuTime(float busy_ms) {
  const int64_t now = NowNs();
  std::lock_guard lock(g_gpu_mutex);
  g_gpu[g_gpu_next] = {now, busy_ms};
  g_gpu_next = (g_gpu_next + 1) % g_gpu.size();
  g_gpu_count = std::min(g_gpu_count + 1, g_gpu.size());
}

void SetGpuTiming(bool on) {
  if (g_gpu_timing.exchange(on) == on) return;
  {
    std::lock_guard lock(g_gpu_mutex);
    g_gpu_next = g_gpu_count = 0;
  }
#if defined(REX_GPU_HAS_FRAME_GPU_TIME)
  rex::gpu::SetFrameGpuTimeCallback(on ? &OnFrameGpuTime : nullptr);
#endif
}

std::string SettingText(std::string_view name) {
  auto found = rex::GetSettingsRegistry().Find(name);
  return found ? (*found)->GetText() : std::string();
}

// The details' own lines, each time the figures change (4 times a second, while open).
void ExtraRows(std::vector<dock::DebugRow>& rows) {
  // The rate the game runs at: frame_rate=144 on a 120 Hz display runs at 120.
  dock::perf::SetTargetFps(double(GuestFrameRate()));

  // The frames the GPU finished in the last second.
  const int64_t now = NowNs();
  double sum = 0, worst = 0;
  size_t frames = 0;
  int64_t oldest = now;
  {
    std::lock_guard lock(g_gpu_mutex);
    for (size_t i = 0; i < g_gpu_count; ++i) {
      const GpuFrame& f = g_gpu[(g_gpu_next + g_gpu.size() - 1 - i) % g_gpu.size()];
      if (now - f.at_ns > 1'000'000'000) break;
      sum += f.busy_ms;
      worst = std::max<double>(worst, f.busy_ms);
      oldest = f.at_ns;
      ++frames;
    }
  }
#if defined(REX_GPU_HAS_FRAME_GPU_TIME)
  if (frames == 0) {
    // Vulkan doesn't time frames; D3D12 has none yet in the first moments, or while paused.
    rows.push_back({"GPU time", "waiting"});
  } else {
    rows.push_back({"GPU time", std::format("{:.1f} ms  \xC2\xB7  worst {:.1f}", sum / double(frames), worst)});
    // Busy share of the time those frames covered: the headroom left.
    const double span_ms = std::max(1000.0 / 240.0, double(now - oldest) / 1e6) +
                           sum / double(frames);
    rows.push_back({"GPU busy", std::format("{:.0f}%", std::min(100.0, 100.0 * sum / span_ms))});
  }
#else
  (void)sum;
  (void)worst;
  (void)oldest;
  rows.push_back({"GPU time", "needs SDK patch 0014"});
#endif
  const std::string sx = SettingText("gpu.resolution_scale_x");
  const std::string sy = SettingText("gpu.resolution_scale_y");
  const int x = sx.empty() ? 1 : std::max(1, std::atoi(sx.c_str()));
  const int y = sy.empty() ? 1 : std::max(1, std::atoi(sy.c_str()));
  rows.push_back({"Render", x == y ? std::format("{} x {} ({}x)", 1280 * x, 720 * y, x)
                                   : std::format("{} x {}", 1280 * x, 720 * y)});
}

void OnModeChange(dock::DebugMode mode) {
  const bool shown = mode != dock::DebugMode::kHidden;
  if (shown && !g_recording.load()) dock::perf::Reset();  // fresh figures each time it opens
  g_recording.store(shown);
  SetGpuTiming(mode == dock::DebugMode::kDetails);
  // Keep the choice for the next start (F9 and the menu both come through here).
  auto& setting = GetSettings().performance_overlay;
  if (setting.Get() != static_cast<u32>(mode)) {
    if (auto found = rex::GetSettingsRegistry().Find("nhllegacy.performance_overlay"); found) {
      (void)(*found)->SetText(rex::SettingLayer::kRuntime, std::to_string(static_cast<int>(mode)));
      (void)SaveSettingsFile();
    }
  }
}

}  // namespace

void InstallPerformanceOverlay(rex::ui::IUISystem& ui) {
  const u32 saved = std::min<u32>(GetSettings().performance_overlay.Get(), 3);
  dock::perf::SetTargetFps(double(GetSettings().frame_rate.Get()));
  dock::rex13::InstallPerformanceOverlay(
      ui, {
              .window = {.corner = dock::Corner::kTopRight, .extra_rows = &ExtraRows},
              .initial = static_cast<dock::DebugMode>(saved),
              .on_change = &OnModeChange,
          });
}

void UninstallPerformanceOverlay() {
  SetGpuTiming(false);
  g_recording.store(false);
  dock::rex13::UninstallPerformanceOverlay();
}

// The menu's row: shows what F9 would.
void SetPerformanceOverlay(u32 mode) {
  dock::rex13::SetPerformanceOverlay(static_cast<dock::DebugMode>(std::min<u32>(mode, 3)));
}

// After nhllegacy.frame_rate changes (the F1 menu): the graph's target line follows it.
void UpdatePerformanceTarget() { dock::perf::SetTargetFps(double(GetSettings().frame_rate.Get())); }

// The game's blocking swap (nhllegacy_hooks.cpp), where frame_log counts its frames.
void PerfOnSwap() {
  if (g_recording.load(std::memory_order_relaxed)) dock::perf::FrameSwapped();
}

}  // namespace nhllegacy

namespace {

// The SDK's XamInputGetState, from XAM's export table (this file overrides the game's import).
::PPCFunc* OriginalXamInputGetState() {
  static ::PPCFunc* const fn = [] {
    for (const rex::kernel::ExportEntry& e :
         rex::kernel::GetExports(rex::kernel::ExportModule::kXAM)) {
      if (e.name == "XamInputGetState" && e.fn && e.fn != &__imp__XamInputGetState) return e.fn;
    }
    REXLOG_CRITICAL("nhllegacy: the SDK's XamInputGetState isn't in its export table");
    std::abort();
    return static_cast<::PPCFunc*>(nullptr);
  }();
  return fn;
}

}  // namespace

// XamInputGetState(user_index, flags, X_INPUT_STATE*): where the game reads its pads, for the
// window's input latency.
REX_HOOK_RAW(__imp__XamInputGetState) {
  if (nhllegacy::g_recording.load(std::memory_order_relaxed)) dock::perf::InputRead();
  nhllegacy::FrameTimeOnInput();
  OriginalXamInputGetState()(ctx, base);
}
