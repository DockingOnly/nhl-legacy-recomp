// nhllegacy - ReXGlue Recompiled Project
//
// Autoplay inside the game (see nhllegacy_autoplay.h). Three parts:
//
// - The pad: an input driver named "autoplay" with one pad, whose state the route sets. Pads from
//   a driver reach the title whether or not the window has focus (only the keyboard-as-pad mode
//   needs it), so the route's presses work with the window minimized.
//
// - Screenshots: the game's own VdSwap call is overridden here. Its second argument (r4) points at
//   the frontbuffer's texture fetch constant; the override keeps a copy and calls the SDK's
//   VdSwap. A shot reads the frontbuffer from guest memory, where the GPU writes resolves back
//   (gpu.xenos.readback_resolve=full, the game's default). The guest calls VdSwap before the GPU
//   has run that frame, so a shot is a frame or two behind, and is copied until two copies 5 ms
//   apart match (a still screen at once; a moving one is taken after 20 tries).
//
// - The route: steps.txt in autoplay_dir, the same steps as scripts/autoplay.ps1 (wait, press,
//   hold, shot, shots; not record), and `winshot <name>`: the window with its overlays. It starts when the title launches. Each step goes to
//   steps.log with the seconds since launch; the last line is "done" or "failed: <reason>".
//   Shots are written as .bmp, which autoplay.ps1 turns into .png after the run.
//   `follow <seconds>` then takes its steps from live.txt in the same folder, as lines are added to
//   it, until an `end` line or that long: for a match of unknown length, or a screen not seen yet.

#include "generated/default/nhllegacy_pch.h"
#include "nhllegacy_autoplay.h"
#include "nhllegacy_crash.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <span>
#include <sstream>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <rex/driver_context.h>
#include <rex/driver_module.h>
#include <rex/driver_registration.h>
#include <rex/hid/input_driver.h>
#include <rex/kernel/export.h>
#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>
#include <rex/ppc/hook.h>
#include <rex/xenos/fetch.h>
#include <rex/xenos/format.h>
#include <rex/xenos/texture.h>

#include "nhllegacy_settings.h"
#include "thirdparty/renderdoc/renderdoc_app.h"

// The SDK's VdSwap; this file defines the game's symbol at the end.
REX_EXTERN(__imp__VdSwap);

namespace nhllegacy {
void ApplyPromptSetting();  // nhllegacy_prompts.cpp
void WidescreenScale(float& sx, float& sy);  // nhllegacy_aspect.cpp
bool CaptureWindowPng(const std::filesystem::path& path, std::string* error);  // nhllegacy_screenshot.cpp

namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

const std::string& AutoplayDir() {
  static const std::string dir = GetSettings().autoplay_dir.Get();
  return dir;
}

// ---------------------------------------------------------------------------------------------
// The pad
// ---------------------------------------------------------------------------------------------

constexpr rex::hid::PadDeviceID kPadId{1};

std::mutex g_pad_mutex;
rex::hid::PadState g_pad;
u16 g_pad_presses = 0;  // Buttons that went down since the driver last reported them.
std::atomic<bool> g_driver_active{false};

void SetPad(const rex::hid::PadState& state) {
  std::lock_guard lock(g_pad_mutex);
  g_pad_presses |= state.buttons & ~g_pad.buttons;
  g_pad = state;
}

template <typename T>
rex::Result<T> NoSuchPad() {
  return rex::Err<T>(rex::ErrorCategory::kNotFound, "no such autoplay pad");
}

class AutoplayInputDriver final : public rex::hid::IInputDriver {
 public:
  std::string_view GetName() const override { return "autoplay"; }

  rex::Result<void> Initialize(rex::IDriverContext& context) override {
    static_cast<void>(context);
    g_driver_active = true;
    REXLOG_INFO("nhllegacy: autoplay pad connected");
    return rex::Ok();
  }

  void Shutdown() override { g_driver_active = false; }

  u64 GetDeviceRevision() const override { return 1; }

  void EnumerateDevices(std::vector<rex::hid::PadDevice>& out) override {
    out.clear();
    rex::hid::PadDevice device;
    device.id = kPadId;
    device.name = "autoplay";
    device.info.type = rex::hid::PadType::kX360;
    out.push_back(std::move(device));
  }

  rex::Result<rex::hid::PadState> GetDeviceState(rex::hid::PadDeviceID id) override {
    if (!(id == kPadId)) return NoSuchPad<rex::hid::PadState>();
    std::lock_guard lock(g_pad_mutex);
    return g_pad;
  }

  rex::Result<rex::hid::PadCapabilities> GetDeviceCapabilities(rex::hid::PadDeviceID id) override {
    if (!(id == kPadId)) return NoSuchPad<rex::hid::PadCapabilities>();
    rex::hid::PadCapabilities caps;
    caps.supported.buttons = 0xF7FF;  // Every button but the guide.
    caps.supported.left_trigger = caps.supported.right_trigger = 0xFF;
    caps.supported.thumb_lx = caps.supported.thumb_ly = static_cast<i16>(0xFFC0);
    caps.supported.thumb_rx = caps.supported.thumb_ry = static_cast<i16>(0xFFC0);
    return caps;
  }

  rex::Result<void> SetDeviceVibration(rex::hid::PadDeviceID id,
                                       const rex::hid::PadVibration& vibration) override {
    static_cast<void>(vibration);
    if (!(id == kPadId)) return NoSuchPad<void>();
    return rex::Ok();
  }

  u16 TakeDevicePresses(rex::hid::PadDeviceID id) override {
    if (!(id == kPadId)) return 0;
    std::lock_guard lock(g_pad_mutex);
    return std::exchange(g_pad_presses, u16{0});
  }
};

std::unique_ptr<rex::IDriver> CreateInputDriver() {
  return std::make_unique<AutoplayInputDriver>();
}

constexpr rex::DriverRegistration kDrivers[] = {
    {rex::DriverType::kInput, "autoplay", rex::GraphicsFamily::kNone, &CreateInputDriver},
};

class AutoplayModule final : public rex::IModule, public rex::IDriverModule {
 public:
  REX_MODULE_SERVES(rex::IDriverModule)

  std::string_view GetName() const override { return "nhllegacy-autoplay"; }
  rex::Result<void> Connect(rex::IInterfaceFactory& factory) override {
    static_cast<void>(factory);
    return rex::Ok();
  }
  void Disconnect() override {}
  rex::Result<void> Init() override { return rex::Ok(); }
  void Shutdown() override {}
  rex::IInterface* QueryInterface(std::string_view name, u32 version) override {
    return rex::FindModuleInterface<rex::IDriverModule>(*this, name, version);
  }
  std::span<const rex::DriverRegistration> GetDrivers() const override { return kDrivers; }
};

// Sets or clears one route button name in a pad state. False for an unknown name.
bool ApplyButton(std::string_view name, bool down, rex::hid::PadState& s) {
  using namespace rex::hid;
  struct Bit {
    std::string_view name;
    u16 bit;
  };
  static constexpr Bit kBits[] = {
      {"a", kPadA},        {"b", kPadB},          {"x", kPadX},
      {"y", kPadY},        {"start", kPadStart},  {"back", kPadBack},
      {"guide", kPadGuide}, {"up", kPadDPadUp},    {"down", kPadDPadDown},
      {"left", kPadDPadLeft}, {"right", kPadDPadRight}, {"lb", kPadLeftShoulder},
      {"rb", kPadRightShoulder}, {"ls", kPadLeftThumb}, {"rs", kPadRightThumb},
  };
  for (const Bit& b : kBits) {
    if (b.name == name) {
      s.buttons = static_cast<u16>(down ? (s.buttons | b.bit) : (s.buttons & ~b.bit));
      return true;
    }
  }
  constexpr i16 kMax = 32767, kMin = -32768;
  struct Axis {
    std::string_view name;
    i16 PadState::*axis;
    i16 value;
  };
  static constexpr Axis kAxes[] = {
      {"lup", &PadState::thumb_ly, kMax},   {"ldown", &PadState::thumb_ly, kMin},
      {"lleft", &PadState::thumb_lx, kMin}, {"lright", &PadState::thumb_lx, kMax},
      {"rup", &PadState::thumb_ry, kMax},   {"rdown", &PadState::thumb_ry, kMin},
      {"rleft", &PadState::thumb_rx, kMin}, {"rright", &PadState::thumb_rx, kMax},
  };
  for (const Axis& a : kAxes) {
    if (a.name == name) {
      s.*a.axis = down ? a.value : i16{0};
      return true;
    }
  }
  if (name == "lt") {
    s.left_trigger = down ? 255 : 0;
    return true;
  }
  if (name == "rt") {
    s.right_trigger = down ? 255 : 0;
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------------------------
// The frontbuffer
// ---------------------------------------------------------------------------------------------

struct SwapRecord {
  std::array<u32, 6> fetch{};  // The frontbuffer's texture fetch constant.
  u64 swaps = 0;
};

std::mutex g_swap_mutex;
SwapRecord g_swap;
std::atomic<u8*> g_guest_base{nullptr};

// `burst`: the frontbuffer's bytes copied at each of the next few swaps, to see whether frames in
// a row differ (at 120 frames a second: does the game make 120 different pictures, or 60 twice?).
struct Burst {
  std::mutex mutex;
  int wanted = 0;  // swaps still to copy
  std::vector<SwapRecord> records;
  std::vector<std::vector<u8>> frames;
  std::vector<double> times;  // seconds, steady clock
};
Burst g_burst;

u32 SwapEndian(u32 v, rex::xenos::Endian endian) {
  switch (endian) {
    case rex::xenos::Endian::k8in16:
      return ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
    case rex::xenos::Endian::k8in32:
      return __builtin_bswap32(v);
    case rex::xenos::Endian::k16in32:
      return (v << 16) | (v >> 16);
    default:
      return v;
  }
}

constexpr u32 Align(u32 v, u32 a) { return (v + a - 1) / a * a; }

struct Image {
  u32 width = 0;
  u32 height = 0;
  std::vector<u8> rgb;
  bool stable = false;
};

struct Layout {
  rex::xenos::TextureFetch fetch;
  u32 width = 0, height = 0, pitch = 0, address = 0;
  size_t bytes = 0;
  bool tiled = false, ten_bit = false;
};

rex::Result<Layout> LayoutOf(const SwapRecord& record) {
  Layout l;
  static_assert(sizeof(l.fetch) == sizeof(record.fetch));
  std::memcpy(&l.fetch, record.fetch.data(), sizeof(l.fetch));
  using rex::xenos::TextureFormat;
  const TextureFormat format = l.fetch.format;
  l.ten_bit =
      format == TextureFormat::k_2_10_10_10 || format == TextureFormat::k_2_10_10_10_AS_16_16_16_16;
  if (!l.ten_bit && format != TextureFormat::k_8_8_8_8 &&
      format != TextureFormat::k_8_8_8_8_AS_16_16_16_16) {
    return rex::Err<Layout>(rex::ErrorCategory::kNotImplemented,
                            std::format("frontbuffer format {}", static_cast<u32>(format)));
  }
  l.width = l.fetch.size_2d.width + 1;
  l.height = l.fetch.size_2d.height + 1;
  l.tiled = l.fetch.tiled;
  l.pitch = std::max(u32(l.fetch.pitch) << 5, Align(l.width, 32));
  const u32 rows = l.tiled ? Align(l.height, 32) : l.height;
  l.bytes = size_t(l.pitch) * rows * 4;
  l.address = u32(l.fetch.base_address) << 12;
  if (l.address < 0xA0000000u) l.address += 0xA0000000u;
  if (u64(l.address) + l.bytes > 0x100000000ull) {
    return rex::Err<Layout>(rex::ErrorCategory::kValidation, "frontbuffer past the end of memory");
  }
  return l;
}

Image Decode(const Layout& l, const u8* data) {
  Image image;
  image.width = l.width;
  image.height = l.height;
  const u32 swizzle = l.fetch.swizzle;
  image.rgb.resize(size_t(image.width) * image.height * 3);
  u8* out = image.rgb.data();
  for (u32 y = 0; y < image.height; ++y) {
    for (u32 x = 0; x < image.width; ++x) {
      const size_t offset =
          l.tiled ? size_t(rex::xenos::GetTiledOffset2D(i32(x), i32(y), l.pitch, 2))
                  : (size_t(y) * l.pitch + x) * 4;
      u32 v;
      std::memcpy(&v, data + offset, 4);
      v = SwapEndian(v, l.fetch.endianness);
      u8 c[4];
      if (l.ten_bit) {
        c[0] = u8((v & 0x3FF) >> 2);
        c[1] = u8(((v >> 10) & 0x3FF) >> 2);
        c[2] = u8(((v >> 20) & 0x3FF) >> 2);
        c[3] = u8((v >> 30) * 85);
      } else {
        c[0] = u8(v);
        c[1] = u8(v >> 8);
        c[2] = u8(v >> 16);
        c[3] = u8(v >> 24);
      }
      for (u32 ch = 0; ch < 3; ++ch) {
        const u32 s = (swizzle >> (3 * ch)) & 7;
        *out++ = s < 4 ? c[s] : (s == 5 ? 255 : 0);
      }
    }
  }
  return image;
}

// Reads the frontbuffer of the latest VdSwap from guest memory as RGB.
rex::Result<Image> GrabFrontbuffer() {
  SwapRecord record;
  {
    std::lock_guard lock(g_swap_mutex);
    record = g_swap;
  }
  u8* base = g_guest_base.load();
  if (record.swaps == 0 || !base) {
    return rex::Err<Image>(rex::ErrorCategory::kNotFound, "no frame yet");
  }
  rex::xenos::TextureFetch fetch;
  static_assert(sizeof(fetch) == sizeof(record.fetch));
  std::memcpy(&fetch, record.fetch.data(), sizeof(fetch));

  using rex::xenos::TextureFormat;
  const TextureFormat format = fetch.format;
  const bool ten_bit =
      format == TextureFormat::k_2_10_10_10 || format == TextureFormat::k_2_10_10_10_AS_16_16_16_16;
  if (!ten_bit && format != TextureFormat::k_8_8_8_8 &&
      format != TextureFormat::k_8_8_8_8_AS_16_16_16_16) {
    return rex::Err<Image>(rex::ErrorCategory::kNotImplemented,
                           std::format("frontbuffer format {}", static_cast<u32>(format)));
  }
  Image image;
  image.width = fetch.size_2d.width + 1;
  image.height = fetch.size_2d.height + 1;
  const bool tiled = fetch.tiled;
  const u32 pitch = std::max(u32(fetch.pitch) << 5, Align(image.width, 32));  // texels
  const u32 rows = tiled ? Align(image.height, 32) : image.height;
  const size_t bytes = size_t(pitch) * rows * 4;
  // The fetch constant VdSwap gets is the one in the D3D texture, so its address is virtual (the
  // kernel turns it into a physical one for the GPU); seen: 0xFCF31000. Read it the way the
  // game's own loads do. A physical address is read through its 0xA0000000 mirror.
  u32 address = u32(fetch.base_address) << 12;
  if (address < 0xA0000000u) address += 0xA0000000u;
  if (u64(address) + bytes > 0x100000000ull) {
    return rex::Err<Image>(rex::ErrorCategory::kValidation,
                           std::format("frontbuffer {:08X} + {} is past the end of memory",
                                       address, bytes));
  }
  const u8* src = base + address + REX_PHYS_HOST_OFFSET(address);
  static std::once_flag described;
  std::call_once(described, [&] {
    // Swizzle in octal, one digit per channel from W down to X.
    REXLOG_INFO(
        "nhllegacy: frontbuffer {}x{} format {} endian {} swizzle {:04o}{} pitch {} at {:08X}",
        image.width, image.height, static_cast<u32>(format), static_cast<u32>(fetch.endianness),
        u32(fetch.swizzle), tiled ? " tiled" : "", pitch, address);
  });

  std::vector<u8> a(bytes), b(bytes);
  std::memcpy(a.data(), src, bytes);
  for (int i = 0; i < 20 && !image.stable; ++i) {
    std::this_thread::sleep_for(5ms);
    std::memcpy(b.data(), src, bytes);
    image.stable = a == b;
    a.swap(b);
  }

  // Swizzle: 3 bits per output channel, 0-3 picks a component, 4 is 0 and 5 is 1.
  const u32 swizzle = fetch.swizzle;
  image.rgb.resize(size_t(image.width) * image.height * 3);
  u8* out = image.rgb.data();
  for (u32 y = 0; y < image.height; ++y) {
    for (u32 x = 0; x < image.width; ++x) {
      const size_t offset =
          tiled ? size_t(rex::xenos::GetTiledOffset2D(i32(x), i32(y), pitch, 2))
                : (size_t(y) * pitch + x) * 4;
      u32 v;
      std::memcpy(&v, a.data() + offset, 4);
      v = SwapEndian(v, fetch.endianness);
      u8 c[4];
      if (ten_bit) {
        c[0] = u8((v & 0x3FF) >> 2);
        c[1] = u8(((v >> 10) & 0x3FF) >> 2);
        c[2] = u8(((v >> 20) & 0x3FF) >> 2);
        c[3] = u8((v >> 30) * 85);
      } else {
        c[0] = u8(v);
        c[1] = u8(v >> 8);
        c[2] = u8(v >> 16);
        c[3] = u8(v >> 24);
      }
      for (u32 ch = 0; ch < 3; ++ch) {
        const u32 s = (swizzle >> (3 * ch)) & 7;
        *out++ = s < 4 ? c[s] : (s == 5 ? 255 : 0);
      }
    }
  }
  return image;
}

// With --nhllegacy.widescreen on a window that isn't 16:9, the frame is squeezed to fit 16:9 and
// the presenter stretches it to the window: shots get the same stretch (bilinear), so they show
// what the screen shows, at 720 lines (or 1280 columns on a taller window).
Image ToScreenShape(Image image) {
  float sx, sy;
  WidescreenScale(sx, sy);
  if ((sx == 1.f && sy == 1.f) || !image.width || !image.height) return image;
  Image out;
  out.width = u32(std::lround(image.width / sx));
  out.height = u32(std::lround(image.height / sy));
  out.stable = image.stable;
  out.rgb.resize(size_t(out.width) * out.height * 3);
  for (u32 y = 0; y < out.height; ++y) {
    const float fy = std::clamp((y + 0.5f) * image.height / out.height - 0.5f, 0.f, image.height - 1.f);
    const u32 y0 = u32(fy), y1 = std::min(y0 + 1, image.height - 1);
    const float ty = fy - y0;
    for (u32 x = 0; x < out.width; ++x) {
      const float fx = std::clamp((x + 0.5f) * image.width / out.width - 0.5f, 0.f, image.width - 1.f);
      const u32 x0 = u32(fx), x1 = std::min(x0 + 1, image.width - 1);
      const float tx = fx - x0;
      for (u32 c = 0; c < 3; ++c) {
        auto at = [&](u32 xx, u32 yy) { return float(image.rgb[(size_t(yy) * image.width + xx) * 3 + c]); };
        const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * tx;
        const float bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * tx;
        out.rgb[(size_t(y) * out.width + x) * 3 + c] = u8(std::lround(top + (bottom - top) * ty));
      }
    }
  }
  return out;
}

bool WriteBmp(const fs::path& path, const Image& image) {
  const u32 row = (image.width * 3 + 3) & ~3u;
  const u32 data_size = row * image.height;
  u8 header[54] = {'B', 'M'};
  auto put32 = [&](size_t at, u32 v) {
    for (int i = 0; i < 4; ++i) header[at + i] = u8(v >> (8 * i));
  };
  put32(2, 54 + data_size);
  put32(10, 54);
  put32(14, 40);
  put32(18, image.width);
  put32(22, image.height);  // Positive: bottom-up rows.
  header[26] = 1;           // Planes.
  header[28] = 24;          // Bits per pixel.
  put32(34, data_size);
  std::ofstream f(path, std::ios::binary);
  if (!f) return false;
  f.write(reinterpret_cast<const char*>(header), sizeof(header));
  std::vector<u8> line(row, 0);
  for (u32 y = image.height; y-- > 0;) {
    const u8* src = image.rgb.data() + size_t(y) * image.width * 3;
    for (u32 x = 0; x < image.width; ++x) {
      line[x * 3 + 0] = src[x * 3 + 2];
      line[x * 3 + 1] = src[x * 3 + 1];
      line[x * 3 + 2] = src[x * 3 + 0];
    }
    f.write(reinterpret_cast<const char*>(line.data()), row);
  }
  f.close();
  return bool(f);
}

// ---------------------------------------------------------------------------------------------
// The route
// ---------------------------------------------------------------------------------------------

class Route {
 public:
  explicit Route(fs::path dir) : dir_(std::move(dir)), start_(std::chrono::steady_clock::now()) {
    log_.open(dir_ / "steps.log", std::ios::app);
  }

  void Run(std::stop_token stop) {
    const auto steps = Load();
    if (!steps) {
      Log("failed: " + steps.error().message);
      return;
    }
    for (const std::string& step : *steps) {
      if (stop.stop_requested()) return;
      Log(step);
      if (auto done = RunStep(stop, step); !done) {
        Log("failed: " + done.error().message);
        return;
      }
    }
    Log("done");
  }

 private:
  using Words = std::vector<std::string>;

  static Words Split(const std::string& line) {
    Words words;
    std::istringstream in(line);
    for (std::string w; in >> w;) words.push_back(w);
    return words;
  }

  static rex::Result<void> Bad(std::string message) {
    return rex::Err(rex::ErrorCategory::kConfig, std::move(message));
  }

  // Reads and checks every step before the route starts.
  rex::Result<std::vector<std::string>> Load() {
    std::ifstream in(dir_ / "steps.txt");
    if (!in) return rex::Err<std::vector<std::string>>(rex::ErrorCategory::kIO, "no steps.txt");
    std::vector<std::string> steps;
    for (std::string line; std::getline(in, line);) {
      if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
      const Words w = Split(line);
      if (w.empty() || w[0].starts_with("#")) continue;
      if (auto ok = Check(w); !ok) {
        return rex::Err<std::vector<std::string>>(rex::ErrorCategory::kConfig,
                                                  std::format("'{}': {}", line, ok.error().message));
      }
      steps.push_back(line);
    }
    if (steps.empty()) return rex::Err<std::vector<std::string>>(rex::ErrorCategory::kConfig, "no steps");
    return steps;
  }

  static bool Number(const std::string& s, double& out) {
    try {
      size_t used = 0;
      out = std::stod(s, &used);
      return used == s.size() && out >= 0;
    } catch (...) {
      return false;
    }
  }

  static rex::Result<void> Check(const Words& w) {
    rex::hid::PadState scratch;
    double n;
    const std::string& op = w[0];
    if (op == "wait") {
      if (w.size() == 2 && Number(w[1], n)) return rex::Ok();
    } else if (op == "press") {
      if ((w.size() == 2 || (w.size() == 3 && Number(w[2], n))) && ApplyButton(w[1], true, scratch))
        return rex::Ok();
    } else if (op == "hold") {
      if (w.size() == 3 && Number(w[2], n) && ApplyButton(w[1], true, scratch)) return rex::Ok();
    } else if (op == "follow") {
      if (w.size() == 2 && Number(w[1], n)) return rex::Ok();
    } else if (op == "shot" || op == "winshot") {
      if (w.size() == 2) return rex::Ok();
    } else if (op == "shots") {
      if (w.size() == 4 && Number(w[2], n) && Number(w[3], n)) return rex::Ok();
    } else if (op == "burst") {
      if ((w.size() == 3 || (w.size() == 4 && Number(w[3], n) && n >= 1)) && Number(w[2], n) &&
          n >= 2 && n <= 240)
        return rex::Ok();
    } else if (op == "rdcapture" || op == "pixcapture") {
      if (w.size() == 2) return rex::Ok();
    } else if (op == "set") {
      if (w.size() >= 3 && rex::GetSettingsRegistry().Find(w[1])) return rex::Ok();
      return Bad("set needs a known setting and a value");
    } else if (op == "record") {
      return Bad("record needs the screen (autoplay.ps1 without -Background)");
    }
    return Bad("unknown step or bad arguments");
  }

  static bool Sleep(std::stop_token& stop, double seconds) {
    using Clock = std::chrono::steady_clock;
    const Clock::time_point end =
        Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
    while (!stop.stop_requested()) {
      const Clock::duration left = end - Clock::now();
      if (left <= Clock::duration::zero()) return true;
      std::this_thread::sleep_for(std::min<Clock::duration>(left, 50ms));
    }
    return false;
  }

  // Taps a button the way autoplay.ps1 does: down 250 ms, up, then 350 ms before the next step.
  static bool Press(std::stop_token& stop, const std::string& name, double hold, double after) {
    rex::hid::PadState s;
    ApplyButton(name, true, s);
    SetPad(s);
    const bool held = Sleep(stop, hold);
    SetPad({});
    return held && Sleep(stop, after);
  }

  rex::Result<void> Shot(const std::string& name) {
    auto image = GrabFrontbuffer();
    if (!image) {
      Log(std::format("warning: no shot {}: {}", name, image.error().message));
      return rex::Ok();
    }
    if (!image->stable) Log(std::format("note: {} was still changing", name));
    const fs::path path = dir_ / (name + ".bmp");
    if (!WriteBmp(path, ToScreenShape(std::move(*image))))
      return Bad(std::format("can't write {}", path.string()));
    return rex::Ok();
  }

  // `burst <name> <count> [every]`: the frontbuffer at each of the next <count> swaps. Logs how
  // much each differs from the one before (mean absolute difference over RGB, 0-255) and writes
  // every <every>th one (default 4), so frames the game drew twice show as a 0. <name>-times.txt
  // gets each swap's time in ms from the first, for measuring motion frame by frame.
  rex::Result<void> BurstShots(std::stop_token& stop, const std::string& name, int count,
                               int every) {
    {
      std::lock_guard lock(g_burst.mutex);
      g_burst.records.clear();
      g_burst.frames.clear();
      g_burst.times.clear();
      g_burst.wanted = count;
    }
    for (int i = 0; i < 400; ++i) {  // up to 20 s
      {
        std::lock_guard lock(g_burst.mutex);
        if (g_burst.wanted == 0) break;
      }
      if (!Sleep(stop, 0.05)) return rex::Ok();
    }
    std::vector<SwapRecord> records;
    std::vector<std::vector<u8>> frames;
    std::vector<double> times;
    {
      std::lock_guard lock(g_burst.mutex);
      g_burst.wanted = 0;
      records.swap(g_burst.records);
      frames.swap(g_burst.frames);
      times.swap(g_burst.times);
    }
    std::string diffs;
    Image prev;
    int same = 0;
    for (size_t i = 0; i < frames.size(); ++i) {
      auto l = LayoutOf(records[i]);
      if (!l) continue;
      Image img = Decode(*l, frames[i].data());
      if (i > 0 && prev.rgb.size() == img.rgb.size()) {
        u64 sum = 0;
        for (size_t k = 0; k < img.rgb.size(); ++k) sum += u64(std::abs(int(img.rgb[k]) - int(prev.rgb[k])));
        const double mad = double(sum) / double(img.rgb.size());
        if (mad == 0.0) ++same;
        diffs += std::format(" {:.2f}@{:.1f}", mad, (times[i] - times[i - 1]) * 1000.0);
      }
      if (i % every == 0) WriteBmp(dir_ / std::format("{}-{:03d}.bmp", name, i), img);
      prev = std::move(img);
    }
    if (std::ofstream t(dir_ / std::format("{}-times.txt", name)); t && !times.empty()) {
      for (size_t i = 0; i < times.size(); ++i)
        t << std::format("{} {:.3f}\n", i, (times[i] - times.front()) * 1000.0);
    }
    Log(std::format("burst {}: {} swaps over {:.0f} ms, {} identical to the one before; "
                    "difference@ms:{}",
                    name, frames.size(),
                    times.size() > 1 ? (times.back() - times.front()) * 1000.0 : 0.0, same, diffs));
    return rex::Ok();
  }

  // Runs the lines of live.txt as they are written. A line counts once its newline is there. A bad
  // one is logged and skipped, so a typing mistake doesn't end the run.
  rex::Result<void> Follow(std::stop_token& stop, double seconds) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    std::streamoff at = 0;
    while (!stop.stop_requested() && std::chrono::steady_clock::now() < end) {
      std::string line;
      if (std::ifstream in(dir_ / "live.txt", std::ios::binary); in && in.seekg(at)) {
        if (!std::getline(in, line) || in.eof()) {
          line.clear();
        } else {
          at = in.tellg();
        }
      }
      const Words w = Split(line);
      if (w.empty()) {
        Sleep(stop, 0.1);
        continue;
      }
      if (w[0].starts_with("#")) continue;
      if (w[0] == "end") return rex::Ok();
      if (auto ok = w[0] == "follow" ? Bad("follow inside follow") : Check(w); !ok) {
        Log(std::format("warning: skipped '{}': {}", line, ok.error().message));
        continue;
      }
      Log(line);
      if (auto done = RunStep(stop, line); !done) {
        Log(std::format("warning: '{}': {}", line, done.error().message));
      }
    }
    return rex::Ok();
  }

  rex::Result<void> RunStep(std::stop_token& stop, const std::string& line) {
    const Words w = Split(line);
    const std::string& op = w[0];
    double n = 0;
    if (op == "wait") {
      Number(w[1], n);
      Sleep(stop, n);
    } else if (op == "press") {
      int count = 1;
      if (w.size() == 3 && Number(w[2], n)) count = int(n);
      for (int i = 0; i < count && Press(stop, w[1], 0.25, 0.35); ++i) {
      }
    } else if (op == "hold") {
      Number(w[2], n);
      Press(stop, w[1], n, 0);
    } else if (op == "follow") {
      Number(w[1], n);
      return Follow(stop, n);
    } else if (op == "shot") {
      return Shot(w[1]);
    } else if (op == "winshot") {
      // The window as the player sees it, the PC overlays (toasts, menus) included
      // (nhllegacy_screenshot.cpp). Needs the window on screen, not minimized.
      std::string error;
      if (!CaptureWindowPng(dir_ / (w[1] + ".png"), &error)) {
        Log(std::format("warning: no winshot {}: {}", w[1], error));
      }
      return rex::Ok();
    } else if (op == "shots") {
      double count = 0, every = 0;
      Number(w[2], count);
      Number(w[3], every);
      for (int i = 1; i <= int(count) && !stop.stop_requested(); ++i) {
        if (auto done = Shot(std::format("{}-{:02d}", w[1], i)); !done) return done;
        Sleep(stop, every);
      }
    } else if (op == "burst") {
      return BurstShots(stop, w[1], int(std::stod(w[2])), w.size() > 3 ? int(std::stod(w[3])) : 4);
    } else if (op == "rdcapture") {
      RenderDocCapture(w[1]);
    } else if (op == "pixcapture") {
      PixCapture(w[1]);
    } else if (op == "set") {
      // At the title layer: not saved, and a value from the command line still wins.
      // The value is the rest of the line (a device name has spaces); "" sets it empty.
      std::string value = w[2];
      for (size_t i = 3; i < w.size(); ++i) value += " " + w[i];
      if (value == "\"\"") value.clear();
      auto found = rex::GetSettingsRegistry().Find(w[1]);
      if (found && *found) {
        if (auto done = (*found)->SetText(rex::SettingLayer::kTitle, value); !done) {
          Log(std::format("warning: set {} {}: {}", w[1], value, done.error().GetDescription()));
        }
        // As the F1 menu does: the prompts switch at once, rewriting the loaded textures.
        if (w[1] == "nhllegacy.button_prompts") ApplyPromptSetting();
      }
    }
    return rex::Ok();
  }

  // rdcapture <name>: when the game runs under RenderDoc (renderdoc-cli capture, or the MCP),
  // capture the next frame to <autoplay dir>/<name>_*.rdc. Logs and does nothing otherwise.
  void RenderDocCapture(const std::string& name) {
    HMODULE module = GetModuleHandleA("renderdoc.dll");
    auto get = module ? reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(module, "RENDERDOC_GetAPI"))
                      : nullptr;
    RENDERDOC_API_1_0_0* api = nullptr;
    if (!get || !get(eRENDERDOC_API_Version_1_0_0, reinterpret_cast<void**>(&api)) || !api) {
      Log(std::format("rdcapture {}: RenderDoc isn't attached", name));
      return;
    }
    const std::string path = (fs::path(AutoplayDir()) / name).string();
    api->SetLogFilePathTemplate(path.c_str());  // the capture path, in the 1.0 API
    api->TriggerCapture();
    Log(std::format("rdcapture {}: capturing the next frame to {}_*.rdc", name, path));
  }

  // pixcapture <name>: when PIX's GPU capturer is loaded (NHLLEGACY_PIX_CAPTURER), capture the
  // next frame to <autoplay dir>/<name>.wpix. Logs and does nothing otherwise.
  void PixCapture(const std::string& name) {
    HMODULE module = GetModuleHandleA("WinPixGpuCapturer.dll");
    using CaptureNextFrames = HRESULT(WINAPI*)(PCWSTR, UINT32);
    auto capture = module ? reinterpret_cast<CaptureNextFrames>(
                                GetProcAddress(module, "CaptureNextFrame"))
                          : nullptr;
    if (!capture) {
      Log(std::format("pixcapture {}: PIX's GPU capturer isn't loaded", name));
      return;
    }
    const fs::path path = fs::path(AutoplayDir()) / (name + ".wpix");
    const HRESULT hr = capture(path.wstring().c_str(), 1);
    Log(std::format("pixcapture {}: capturing the next frame to {} (0x{:08X})", name,
                    path.string(), u32(hr)));
  }

  void Log(const std::string& text) {
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count();
    std::lock_guard lock(log_mutex_);
    log_ << std::format("{:7.1f}s {}", t, text) << std::endl;
    REXLOG_INFO("nhllegacy: autoplay {:.1f}s {}", t, text);
  }

  fs::path dir_;
  std::chrono::steady_clock::time_point start_;
  std::mutex log_mutex_;
  std::ofstream log_;
};

std::jthread g_runner;

}  // namespace

namespace {

bool AutoplayOn() { return !AutoplayDir().empty(); }

std::atomic<bool> g_guest_swapped{false};

void RecordSwap(u32 fetch_address, u8* base) {
  SwapRecord record;
  for (u32 i = 0; i < 6; ++i) record.fetch[i] = REX_LOAD_U32(fetch_address + i * 4);
  g_guest_base.store(base);
  {
    std::lock_guard lock(g_swap_mutex);
    record.swaps = g_swap.swaps + 1;
    g_swap = record;
  }
  std::lock_guard lock(g_burst.mutex);
  if (g_burst.wanted > 0) {
    if (auto l = LayoutOf(record)) {
      const u8* src = base + l->address + REX_PHYS_HOST_OFFSET(l->address);
      g_burst.records.push_back(record);
      g_burst.frames.emplace_back(src, src + l->bytes);
      g_burst.times.push_back(
          std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
    }
    --g_burst.wanted;
  }
}

// The SDK's VdSwap, from the kernel's export table (this file overrides the symbol the game calls).
::PPCFunc* OriginalVdSwap() {
  static ::PPCFunc* const fn = [] {
    ::PPCFunc* found = nullptr;
    for (const rex::kernel::ExportEntry& e :
         rex::kernel::GetExports(rex::kernel::ExportModule::kXboxkrnl)) {
      if (e.name == "VdSwap") found = e.fn;
    }
    if (!found || found == &__imp__VdSwap) {
      REXLOG_CRITICAL("nhllegacy: the SDK's VdSwap isn't in the kernel export table");
      std::abort();
    }
    return found;
  }();
  return fn;
}

}  // namespace

rex::IModule& GetAutoplayModule() {
  static AutoplayModule module;
  return module;
}

void StartAutoplay() {
  if (!AutoplayOn()) return;
  const fs::path dir = AutoplayDir();
  if (!g_driver_active) {
    std::ofstream(dir / "steps.log", std::ios::app)
        << "failed: the autoplay pad isn't active; add --hid.drivers=autoplay" << std::endl;
    REXLOG_ERROR("nhllegacy: autoplay_dir is set but --hid.drivers doesn't include autoplay");
    return;
  }
  REXLOG_INFO("nhllegacy: autoplay route {}", (dir / "steps.txt").string());
  g_runner = std::jthread([dir](std::stop_token stop) { Route(dir).Run(stop); });
}

void StopAutoplay() {
  if (g_runner.joinable()) {
    g_runner.request_stop();
    g_runner.join();
  }
  SetPad({});
}

void NoteGuestSwap() { g_guest_swapped.store(true, std::memory_order_relaxed); }
bool GuestHasSwapped() { return g_guest_swapped.load(std::memory_order_relaxed); }
bool AutoplayRunning() { return AutoplayOn(); }

}  // namespace nhllegacy

// VdSwap(r3 = ring buffer, r4 = frontbuffer fetch constant, ...). Keeps the fetch constant for
// screenshots, then runs the SDK's VdSwap. --nhllegacy.test_crash=guest crashes here, on the
// game's render thread.
REX_HOOK_RAW(__imp__VdSwap) {
  nhllegacy::TestCrashOnGuestSwap();
  nhllegacy::NoteGuestSwap();
  if (nhllegacy::AutoplayOn()) nhllegacy::RecordSwap(ctx.r4.u32, base);
  nhllegacy::OriginalVdSwap()(ctx, base);
}
