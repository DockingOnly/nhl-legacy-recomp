// nhllegacy - ReXGlue Recompiled Project
//
// Wide and tall screens (--nhllegacy.widescreen). The game draws a 1280x720 frame for a 16:9
// screen, and the presenter stretches it to the window when gpu.xenos.present_letterbox is off.
// Widening undoes that stretch inside the game's own views: the drawn camera views
// (sub_8267F778's view list, the same one the cutscene smoothing blends) get their clip-space x
// scaled by 16:9 / the window's aspect, so the 3D picture shows more at the sides (Hor+, same
// vertical field of view) and comes out unstretched. The 2D screen view, which the HUD and menus
// are drawn with, gets the same scale, so they stay 16:9 in the centre. A screen narrower than
// 16:9 (16:10) scales y instead: the full 16:9 width with more above and below.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <unordered_set>
#include <vector>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>

#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>

#if __has_include(<rex/gpu/draw_squeeze.h>)
#include <rex/gpu/draw_squeeze.h>
#endif

#include "nhllegacy_settings.h"

namespace nhllegacy {

namespace {

using u32 = uint32_t;

std::atomic<HWND> g_window{nullptr};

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

bool Letterboxed() {
  static rex::SettingBase* setting = [] {
    auto found = rex::GetSettingsRegistry().Find("gpu.xenos.present_letterbox");
    return found ? *found : nullptr;
  }();
  return setting && setting->GetText() == "true";
}

// The view list (see SmoothViewList in nhllegacy_hooks.cpp): 13 entries of 176 bytes from +144,
// each a camera 4x4 at +16, a projection 4x4 at +80 and four floats at +144 (field of view, 0,
// near, far). The matrices are row-major for row vectors: clip = v * P, so clip x is column 0
// (P[0], P[4], P[8], P[12]) and clip y column 1.
constexpr u32 kViewEntries = 13;
constexpr u32 kViewFirst = 144;
constexpr u32 kViewStride = 176;

double NowSeconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void LogViewList(const uint8_t* src, float sx, float sy) {
  static double last = 0;
  const double now = NowSeconds();
  if (now - last < 3.0) return;
  last = now;
  std::string text = std::format("nhllegacy: aspect: view list sx {:.4f} sy {:.4f}", sx, sy);
  for (u32 e = 0; e < kViewEntries; ++e) {
    const uint8_t* p = src + kViewFirst + e * kViewStride;
    float m[16], f[4];
    for (int i = 0; i < 16; ++i) m[i] = LoadF(p + 80 + i * 4);
    for (int i = 0; i < 4; ++i) f[i] = LoadF(p + 144 + i * 4);
    bool zero = true;
    for (float v : m) zero = zero && v == 0.f;
    if (zero) continue;
    text += std::format("\n  [{:2}] f {:.4f} {:.4f} {:.3f} {:.1f} | P", e, f[0], f[1], f[2], f[3]);
    for (int i = 0; i < 16; ++i) text += std::format(" {:.5g}", m[i]);
  }
  REXLOG_INFO("{}", text);
}

}  // namespace

void SetAspectWindow(void* window) { g_window = static_cast<HWND>(window); }

// How much the 16:9 frame is squeezed on each axis to fit the window unstretched: (1, 1) on a
// 16:9 window, with widening off, or with the picture letterboxed.
void WidescreenScale(float& sx, float& sy) {
  sx = sy = 1.f;
  if (!GetSettings().widescreen.Get() || Letterboxed()) return;
  HWND window = g_window.load(std::memory_order_relaxed);
  RECT r;
  if (!window || !GetClientRect(window, &r)) return;
  const int w = r.right - r.left, h = r.bottom - r.top;
  if (w < 16 || h < 16) return;  // minimized
  const double aspect = double(w) / h, base = 16.0 / 9.0;
  if (std::fabs(aspect / base - 1.0) < 0.002) return;
  if (aspect > base)
    sx = float(base / aspect);
  else
    sy = float(aspect / base);
}

void WidenViewList(uint8_t* base, u32 src_addr) {
  if (src_addr < 0x40000000u) return;
  uint8_t* src = base + src_addr;
  float sx, sy;
  WidescreenScale(sx, sy);
  if (GetSettings().aspect_log.Get()) LogViewList(src, sx, sy);
  if (sx == 1.f && sy == 1.f) return;
  // The game writes the list afresh for every drawn frame. A projection that still holds what was
  // written here last time wasn't rewritten, and is left alone rather than squeezed twice.
  static float written[kViewEntries][16];
  for (u32 e = 0; e < kViewEntries; ++e) {
    uint8_t* p = src + kViewFirst + e * kViewStride + 80;
    float m[16];
    for (int i = 0; i < 16; ++i) m[i] = LoadF(p + i * 4);
    const bool perspective = m[15] == 0.f && std::fabs(std::fabs(m[11]) - 1.f) < 1e-3f;
    if (!perspective || std::memcmp(m, written[e], sizeof(m)) == 0) continue;
    for (int r = 0; r < 4; ++r) {
      m[r * 4 + 0] *= sx;
      m[r * 4 + 1] *= sy;
    }
    for (int i = 0; i < 16; ++i) StoreF(p + i * 4, m[i]);
    std::memcpy(written[e], m, sizeof(m));
  }
}

// The HUD and menus. The game's 2D (EA's APT movies: the front end, the pause menu, the
// scoreboard, the in-game panels) draws with a few vertex shaders of its own, which put the stage
// on the 1280x720 frame with float constants the view list doesn't reach. SDK patch 0027
// (rex/gpu/draw_squeeze.h) lets their draws be squeezed towards the frame's centre by the same
// scale as the cameras, so they keep 16:9 there. Found with --nhllegacy.aspect_log (each new pair
// of shaders) and RenderDoc captures of the title, play and pause.
#if defined(REX_GPU_HAS_DRAW_SQUEEZE)
namespace {

// APT's vertex shaders: the stage's world, view and projection matrices in c0-c11 and its depth
// in c12, a 48-byte vertex (position, texture coordinates, colour, colour transform) and two
// smaller ones (text and solid shapes). Nothing else in the game uses that layout: its 3D shaders
// take the view list's matrices from c36 up.
constexpr uint64_t kHudVertexShaders[] = {
    0xA007DD41D71B71C9ull,
    0x47424EB9196C8D65ull,
    0xEFE585CA950F88F9ull,
};

struct SqueezeState {
  std::atomic<float> sx{1.f}, sy{1.f};
  std::atomic<double> checked{0};
  std::vector<uint64_t> hud;  // sorted; set before the filter is installed
  std::string extra_text;
  std::mutex log_mutex;
  std::unordered_set<uint64_t> seen;
};
SqueezeState g_squeeze;

void RefreshScale() {
  const double now = NowSeconds();
  if (now - g_squeeze.checked.load(std::memory_order_relaxed) < 0.1) return;
  g_squeeze.checked.store(now, std::memory_order_relaxed);
  float sx, sy;
  WidescreenScale(sx, sy);
  g_squeeze.sx.store(sx, std::memory_order_relaxed);
  g_squeeze.sy.store(sy, std::memory_order_relaxed);
}

bool SqueezeFilter(uint64_t vs, uint64_t ps, rex::gpu::DrawSqueeze* squeeze) {
  const bool hud = std::binary_search(g_squeeze.hud.begin(), g_squeeze.hud.end(), vs);
  if (GetSettings().aspect_log.Get()) {
    std::lock_guard lock(g_squeeze.log_mutex);
    if (g_squeeze.seen.insert(vs * 31 + ps).second)
      REXLOG_INFO("nhllegacy: aspect: new shaders vs {:016X} ps {:016X}{}", vs, ps, hud ? " (HUD)" : "");
  }
  if (!hud) return false;
  RefreshScale();
  const float sx = g_squeeze.sx.load(std::memory_order_relaxed);
  const float sy = g_squeeze.sy.load(std::memory_order_relaxed);
  if (sx == 1.f && sy == 1.f) return false;
  squeeze->scale_x = sx;
  squeeze->scale_y = sy;
  squeeze->centre_x = 640.f;
  squeeze->centre_y = 360.f;
  return true;
}

}  // namespace

void InstallHudSqueeze() {
  auto& hud = g_squeeze.hud;
  for (uint64_t h : kHudVertexShaders)
    if (h) hud.push_back(h);
  // --nhllegacy.hud_shaders: more vertex shader hashes (hex, comma separated), for testing.
  const std::string extra = GetSettings().hud_shaders.Get();
  for (size_t at = 0; at < extra.size();) {
    size_t end = extra.find_first_of(", ", at);
    if (end == std::string::npos) end = extra.size();
    if (end > at) hud.push_back(std::stoull(extra.substr(at, end - at), nullptr, 16));
    at = end + 1;
  }
  std::sort(hud.begin(), hud.end());
  rex::gpu::SetDrawSqueezeFilter(&SqueezeFilter);
  REXLOG_INFO("nhllegacy: widescreen: {} HUD vertex shaders squeezed to 16:9", hud.size());
}
#else
void InstallHudSqueeze() {
  REXLOG_INFO("nhllegacy: widescreen: the HUD can't be kept 16:9 without SDK patch 0027");
}
#endif

}  // namespace nhllegacy
