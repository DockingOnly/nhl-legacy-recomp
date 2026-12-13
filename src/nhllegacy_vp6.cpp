// nhllegacy - ReXGlue Recompiled Project
//
// VP6 movie frame dumps, for checking the recompiled decoder against ffmpeg
// (scripts/vp6-check.py). Off unless --nhllegacy.vp6_dump_dir is set.
//
// The game has two VP6 players:
//
// - Player A (sub_8278AD30 opens, sub_8278AE10 closes) decodes every movie's video. Its decoder hands
//   each finished frame to sub_8278AE90(r3 = frame number, r4 = frame, r5 = width, r6 = height).
//   The frame is On2's bordered YV12 layout, stored bottom-up: a Y plane of (w + 96) x (h + 96)
//   with a 48-pixel border, then U and V planes of (w / 2 + 48) x (h / 2 + 48) with a 24-pixel
//   border, back to back. This decoder does its IDCT in VMX floats, so it isn't bit-exact with
//   ffmpeg's integer IDCT (about +/-1 on a fraction of pixels), on the console too.
//
// - Player C (sub_8278A978 opens, sub_8278AA58 closes, sub_8278AB50 decodes) is the same
//   decoder for a movie's alpha stream (ALhd/AL0K/AL0F chunks): player A gets only the MV chunks.
//   Its frame-ready call is sub_8278AAD8, with player A's arguments and frame layout; the alpha is
//   the Y plane. Dumped as c<n>-<w>x<h>.y4m, checked against the movie's alpha chunks alone
//   (vp6-check.py builds those streams).
//
// - Player B (sub_8278B730 opens, sub_8278BB48 decodes one chunk) uses a decoder with scalar C
//   IDCTs (sub_82899350, sub_82898660). Nothing offline opens it (every movie, all 49, was
//   played with dumps on), so it only logs its frame struct once per movie.

#include "generated/default/nhllegacy_funcs.h"

#include <cstdio>
#include <filesystem>
#include <format>
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <utility>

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

// One player's dumps: a<n>-<w>x<h>.y4m for player A, c<n>-... for player C.
struct PlayerDump {
  char prefix;
  Y4mWriter writer;
  int count = 0;

  // A frame from the player's frame-ready call: r3 = frame number, r4 = frame, r5/r6 = size.
  void Frame(u8* base, u32 frame, u32 buf, u32 width, u32 height) {
    std::lock_guard lock(g_dump_mutex);
    if (frame == 0 || !writer.IsOpenFor(width, height)) {
      const std::string path =
          (fs::path(DumpDir()) / std::format("{}{:03d}-{}x{}.y4m", prefix, count++, width, height))
              .string();
      REXLOG_INFO("nhllegacy: VP6 movie {}x{} (player {}, starts at frame {}) -> {}", width,
                  height, static_cast<char>(prefix - 'a' + 'A'), frame, path);
      writer.Open(path, width, height);
    }
    if (writer.IsOpenFor(width, height) && buf != 0) {
      writer.WriteBorderedYv12(GuestPtr(base, buf), frame);
    }
  }

  void Close() {
    std::lock_guard lock(g_dump_mutex);
    writer.Close();
  }
};

PlayerDump g_player_a{'a'};
PlayerDump g_player_c{'c'};

}  // namespace

// Player A's frame-ready call: r3 = frame number, r4 = frame, r5 = width, r6 = height.
REX_HOOK_RAW(sub_8278AE90) {
  if (!DumpDir().empty()) {
    g_player_a.Frame(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32);
  }
  __imp__sub_8278AE90(ctx, base);
}

// The movies player A has open, by player, with their width. A full-screen movie (the boot
// logos, the team-logo clip before a match) is 30 fps footage: --nhllegacy.force_60fps leaves
// the game's interval alone while one plays, as frames forced to 60 there come out uneven.
namespace {
std::mutex g_movies_mutex;
std::map<u32, std::pair<u32, u32>> g_movies;  // player -> width, height
std::atomic<int> g_fullscreen_movies{0};
constexpr u32 kFullscreenMovieWidth = 1280;  // the arena screens' clips in the intro are 1024x512

void CountMovies() {
  int n = 0;
  for (const auto& [player, size] : g_movies) n += size.first >= kFullscreenMovieWidth;
  g_fullscreen_movies.store(n, std::memory_order_relaxed);
}

}  // namespace

namespace nhllegacy {
bool FullscreenMoviePlaying() {
  return g_fullscreen_movies.load(std::memory_order_relaxed) > 0;
}
}  // namespace nhllegacy

// Player A opens a movie: r3 = player, r5 = width, r6 = height. The byte at +36 picks which
// decoder setup it uses (sub_827BEB80 if set, sub_827BDF90 if not).
REX_HOOK_RAW(sub_8278AD30) {
  {
    std::lock_guard lock(g_movies_mutex);
    g_movies[ctx.r3.u32] = {ctx.r5.u32, ctx.r6.u32};
    CountMovies();
    REXLOG_INFO("nhllegacy: movie {}x{} opens ({} open)", ctx.r5.u32, ctx.r6.u32,
                g_movies.size());
  }
  if (!DumpDir().empty()) {
    REXLOG_INFO("nhllegacy: VP6 player A open obj={:08X} r4={:08X} {}x{} flag36={}", ctx.r3.u32,
                ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, static_cast<u32>(REX_LOAD_U8(ctx.r3.u32 + 36)));
  }
  __imp__sub_8278AD30(ctx, base);
}

// Player A closes a movie.
REX_HOOK_RAW(sub_8278AE10) {
  {
    std::lock_guard lock(g_movies_mutex);
    if (const auto it = g_movies.find(ctx.r3.u32); it != g_movies.end()) {
      REXLOG_INFO("nhllegacy: movie {}x{} closes", it->second.first, it->second.second);
      g_movies.erase(it);
      CountMovies();
    }
  }
  if (!DumpDir().empty()) g_player_a.Close();
  __imp__sub_8278AE10(ctx, base);
}

// Player C (alpha): open logged while dumping, frames dumped, close ends the file.
REX_HOOK_RAW(sub_8278A978) {
  if (!DumpDir().empty()) {
    REXLOG_INFO("nhllegacy: VP6 player C (alpha) open obj={:08X} {}x{}", ctx.r3.u32, ctx.r5.u32,
                ctx.r6.u32);
  }
  __imp__sub_8278A978(ctx, base);
}

REX_HOOK_RAW(sub_8278AAD8) {
  if (!DumpDir().empty()) {
    g_player_c.Frame(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32);
  }
  __imp__sub_8278AAD8(ctx, base);
}

REX_HOOK_RAW(sub_8278AA58) {
  if (!DumpDir().empty()) g_player_c.Close();
  __imp__sub_8278AA58(ctx, base);
}

// The pre-game asks for an arena clip with sub_83625348(r3 = player, r4 = message). The message's
// first halfword is 0x8000 (play) | id << 1 | half, and the clip is
// rendering/movies/environment_<id>_<half or full>.vp6 (nocache.big). Most ids are the home
// team's place in alphabetical order (Anaheim 0, Montreal 15); 31, 32, 514 and the _full clips
// aren't any team's. --nhllegacy.vp6_environment rewrites the message so a Play Now pre-game
// plays one of those through the normal path, for the VP6 check.
REX_HOOK_RAW(sub_83625348) {
  static const int override_value = [] {
    const std::string s = nhllegacy::GetSettings().vp6_environment.Get();
    if (s.empty()) return -1;
    unsigned id = 0;
    char kind[8] = {};
    if (std::sscanf(s.c_str(), "%u_%7s", &id, kind) != 2 || id > 0x3FFF ||
        (std::string(kind) != "half" && std::string(kind) != "full")) {
      REXLOG_ERROR("nhllegacy: vp6_environment '{}' isn't <id>_half or <id>_full; ignored", s);
      return -1;
    }
    return static_cast<int>(0x8000 | id << 1 | (std::string(kind) == "half" ? 1 : 0));
  }();
  const u32 message = ctx.r4.u32;
  const u16 value = static_cast<u16>(REX_LOAD_U16(message));
  if (override_value >= 0 && (value & 0x8000)) {
    REXLOG_INFO("nhllegacy: arena clip {:04X} replaced with {:04X} (vp6_environment)", value,
                override_value);
    REX_STORE_U16(message, static_cast<u16>(override_value));
  }
  __imp__sub_83625348(ctx, base);
}

// Every movie play goes through sub_8277B600(r3 = manager, r4 = request): the pre-game and
// replays through sub_83678578, the front end and boot through sub_825B3278. The request's path is
// at +0, and sub_82777A00 copies it before the call returns. Logged while dumping, and
// --nhllegacy.vp6_replace=<text>=<path> plays <path> instead of the first movie whose path contains
// <text>, so the VP6 check can run movies the offline game never plays (attract, sizzle, ...).
REX_HOOK_RAW(sub_8277B600) {
  static const auto replace = []() -> std::pair<std::string, std::string> {
    const std::string s = nhllegacy::GetSettings().vp6_replace.Get();
    const auto eq = s.find('=');
    if (s.empty()) return {};
    if (eq == 0 || eq == std::string::npos || eq + 1 == s.size() || s.size() - eq > 200) {
      REXLOG_ERROR("nhllegacy: vp6_replace '{}' isn't <text>=<path>; ignored", s);
      return {};
    }
    return {s.substr(0, eq), s.substr(eq + 1)};
  }();
  static bool replaced = false;
  const u32 request = ctx.r4.u32;
  const u32 path_addr = REX_LOAD_U32(request);
  std::string path;
  for (u32 a = path_addr; a != 0 && path.size() < 260; ++a) {
    const char c = static_cast<char>(REX_LOAD_U8(a));
    if (c == 0) break;
    path += c;
  }
  if (!DumpDir().empty()) REXLOG_INFO("nhllegacy: VP6 play '{}'", path);
  if (replaced || replace.first.empty() || path.find(replace.first) == std::string::npos) {
    __imp__sub_8277B600(ctx, base);
    return;
  }
  replaced = true;
  REXLOG_INFO("nhllegacy: VP6 play '{}' replaced with '{}' (vp6_replace)", path, replace.second);
  // The new path goes on the guest stack below the caller's frame; the callee's frame starts
  // below it and the request copies the string before returning.
  const u32 old_sp = ctx.r1.u32;
  const u32 str = (old_sp - 256) & ~15u;
  for (size_t i = 0; i < replace.second.size(); ++i)
    REX_STORE_U8(str + static_cast<u32>(i), static_cast<u8>(replace.second[i]));
  REX_STORE_U8(str + static_cast<u32>(replace.second.size()), 0);
  REX_STORE_U32(request, str);
  ctx.r1.u64 = str - 16;
  __imp__sub_8277B600(ctx, base);
  ctx.r1.u64 = old_sp;
  REX_STORE_U32(request, path_addr);
}

// Player B opens: r3 = player, r4 = the movie's setup (or 0 to reset). Logged while dumping;
// nothing offline opens it.
REX_HOOK_RAW(sub_8278B730) {
  if (!DumpDir().empty()) {
    REXLOG_INFO("nhllegacy: VP6 player B open obj={:08X} r4={:08X} w={} h={}", ctx.r3.u32,
                ctx.r4.u32, static_cast<u32>(REX_LOAD_U32(ctx.r3.u32 + 28)),
                static_cast<u32>(REX_LOAD_U32(ctx.r3.u32 + 32)));
  }
  __imp__sub_8278B730(ctx, base);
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
