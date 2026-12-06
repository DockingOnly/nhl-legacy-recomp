// nhllegacy - ReXGlue Recompiled Project
//
// VP6 movie frame dumps, for checking the recompiled decoder against ffmpeg
// (scripts/vp6-check.py). Off unless --nhllegacy.vp6_dump_dir is set.
//
// The game has two VP6 players:
//
// - Player A (sub_8278AD30 opens, sub_8278AE10 closes) plays the boot intro. Its decoder hands
//   each finished frame to sub_8278AE90(r3 = frame number, r4 = frame, r5 = width, r6 = height).
//   The frame is On2's bordered YV12 layout, stored bottom-up: a Y plane of (w + 96) x (h + 96)
//   with a 48-pixel border, then U and V planes of (w / 2 + 48) x (h / 2 + 48) with a 24-pixel
//   border, back to back. This decoder does its IDCT in VMX floats, so it isn't bit-exact with
//   ffmpeg's integer IDCT (about +/-1 on a fraction of pixels), on the console too.
//
// - Player B (sub_8278B730 opens, sub_8278BB48 decodes one chunk) uses a decoder with scalar C
//   IDCTs (sub_82899350, sub_82898660). It didn't run during the boot intro; what plays through
//   it is still to be found, so for now it only logs its frame struct once per movie.

#include "generated/default/nhllegacy_funcs.h"

#include <cstdio>
#include <filesystem>
#include <format>
#include <mutex>
#include <string>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

#include "nhllegacy_settings.h"

namespace {

namespace fs = std::filesystem;

const std::string& DumpDir() {
  static const std::string dir = [] {
    std::string d = nhllegacy::GetSettings().vp6_dump_dir.Get();
    if (!d.empty()) {
      std::error_code ec;
      fs::create_directories(d, ec);
      REXLOG_INFO("nhllegacy: dumping VP6 frames to {}", d);
    }
    return d;
  }();
  return dir;
}

const u8* GuestPtr(u8* base, u32 address) {
  return base + address + REX_PHYS_HOST_OFFSET(address);
}

// One movie's .y4m file. Frames are written top-down, visible area only, as yuv420p.
class Y4mWriter {
 public:
  ~Y4mWriter() { Close(); }

  void Open(const std::string& path, u32 width, u32 height) {
    Close();
    file_ = std::fopen(path.c_str(), "wb");
    if (!file_) {
      REXLOG_ERROR("nhllegacy: can't write {}", path);
      return;
    }
    width_ = width;
    height_ = height;
    std::fprintf(file_, "YUV4MPEG2 W%u H%u F30000:1001 Ip A1:1 C420jpeg\n", width, height);
  }

  void Close() {
    if (file_) std::fclose(file_);
    file_ = nullptr;
  }

  bool IsOpenFor(u32 width, u32 height) const {
    return file_ && width == width_ && height == height_;
  }

  // The frame number goes in the frame header (an X parameter, which y4m readers skip), so the
  // checker can line frames up even if the game skips one.
  void WriteBorderedYv12(const u8* frame, u32 number) {
    constexpr u32 kBorder = 48;
    const u32 y_size = (width_ + 2 * kBorder) * (height_ + 2 * kBorder);
    const u32 c_size = y_size / 4;
    std::fprintf(file_, "FRAME Xn=%u\n", number);
    WritePlane(frame, width_, height_, kBorder);
    WritePlane(frame + y_size, width_ / 2, height_ / 2, kBorder / 2);
    WritePlane(frame + y_size + c_size, width_ / 2, height_ / 2, kBorder / 2);
  }

 private:
  // Writes one plane of a bordered, bottom-up frame, top row first.
  void WritePlane(const u8* plane, u32 width, u32 height, u32 border) {
    const u32 stride = width + 2 * border;
    for (u32 y = 0; y < height; ++y) {
      const u8* row = plane + (border + (height - 1 - y)) * stride + border;
      std::fwrite(row, 1, width, file_);
    }
  }

  std::FILE* file_ = nullptr;
  u32 width_ = 0;
  u32 height_ = 0;
};

std::mutex g_dump_mutex;
Y4mWriter g_player_a;
int g_movie_count = 0;

}  // namespace

// Player A's frame-ready call: r3 = frame number, r4 = frame, r5 = width, r6 = height.
REX_HOOK_RAW(sub_8278AE90) {
  if (!DumpDir().empty()) {
    const u32 frame = ctx.r3.u32, buf = ctx.r4.u32, width = ctx.r5.u32, height = ctx.r6.u32;
    std::lock_guard lock(g_dump_mutex);
    if (frame == 0 || !g_player_a.IsOpenFor(width, height)) {
      const std::string path =
          (fs::path(DumpDir()) / std::format("a{:03d}-{}x{}.y4m", g_movie_count++, width, height))
              .string();
      REXLOG_INFO("nhllegacy: VP6 movie {}x{} (player A, starts at frame {}) -> {}", width,
                  height, frame, path);
      g_player_a.Open(path, width, height);
    }
    if (g_player_a.IsOpenFor(width, height) && buf != 0) {
      g_player_a.WriteBorderedYv12(GuestPtr(base, buf), frame);
    }
  }
  __imp__sub_8278AE90(ctx, base);
}

// Player A closes a movie.
REX_HOOK_RAW(sub_8278AE10) {
  if (!DumpDir().empty()) {
    std::lock_guard lock(g_dump_mutex);
    g_player_a.Close();
  }
  __imp__sub_8278AE10(ctx, base);
}

// Player B decodes one chunk: r3 = movie object, r4 = chunk. The object's frame counter is at
// +52, and +64 points at what looks like On2's YV12_BUFFER_CONFIG (width, height, strides, then
// y/u/v pointers at +24/+28/+32). Logged once per movie until the layout is confirmed.
REX_HOOK_RAW(sub_8278BB48) {
  const u32 obj = ctx.r3.u32;
  __imp__sub_8278BB48(ctx, base);
  if (!DumpDir().empty() && REX_LOAD_U32(obj + 52) == 1) {
    const u32 cfg = REX_LOAD_U32(obj + 64);
    if (cfg != 0) {
      u32 w[10];
      for (int i = 0; i < 10; ++i) w[i] = REX_LOAD_U32(cfg + i * 4);
      REXLOG_INFO(
          "nhllegacy: VP6 movie (player B) obj={:08X} cfg={:08X}: {} {} {} {} {} {} "
          "y={:08X} u={:08X} v={:08X} {:08X}",
          obj, cfg, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9]);
    }
  }
}
