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

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

#include <rex/kernel/heap.h>
#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>
#include <rex/settings_registry.h>

#include "nhllegacy_motion.h"
#include "nhllegacy_settings.h"
#include "thirdparty/renderdoc/renderdoc_app.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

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


// The movies player A has open, by player, with their width. A full-screen movie (the boot
// logos, the team-logo clip before a match) is 30 fps footage: with --nhllegacy.force_60fps it
// plays at 60 only with --nhllegacy.movie_interpolation (below), as its 30 frames forced to 60
// come out uneven.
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
    REXLOG_INFO("nhllegacy: movie {}x{} opens ({} open, player {:08X})", ctx.r5.u32, ctx.r6.u32,
                g_movies.size(), ctx.r3.u32);
  }
  if (!DumpDir().empty()) {
    REXLOG_INFO("nhllegacy: VP6 player A open obj={:08X} r4={:08X} {}x{} flag36={}", ctx.r3.u32,
                ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, static_cast<u32>(REX_LOAD_U8(ctx.r3.u32 + 36)));
  }
  __imp__sub_8278AD30(ctx, base);
}

namespace {
void EndMovies(u32 width, u32 height);  // below
void ReleaseLogoCopy();                  // below
}

// Player A closes a movie.
REX_HOOK_RAW(sub_8278AE10) {
  u32 width = 0, height = 0;
  {
    std::lock_guard lock(g_movies_mutex);
    if (const auto it = g_movies.find(ctx.r3.u32); it != g_movies.end()) {
      REXLOG_INFO("nhllegacy: movie {}x{} closes", it->second.first, it->second.second);
      width = it->second.first, height = it->second.second;
      g_movies.erase(it);
      CountMovies();
    }
  }
  if (!DumpDir().empty()) g_player_a.Close();
  if (width >= kFullscreenMovieWidth) EndMovies(width, height);
  ReleaseLogoCopy();
  __imp__sub_8278AE10(ctx, base);
}

// ---- 60 fps movies ----
//
// Player A keeps decoded frames in slots, each with its frame number at +84. The frame-ready call
// sub_8278AE90(r3 = frame number, r4 = frame, r5/r6 = size, r7 = slot getter, r8, r9 = player)
// takes a slot from sub_82778A38, which waits until one is free, and copies the frame in. Once a
// game frame the player's update sub_8277C658(r3 = player) works out the due frame,
// trunc((time + offset at +644) * fps at +712 / 1000) from the movie's clock, stores it at +716
// and shows the newest ready slot at or before it, freeing the older ones. +648 is the movie's
// frame count.
//
// At 60 the due frame came from a clock read at a slightly different point of each game frame, so
// one movie frame in five stayed up 3 refreshes or 1 instead of 2 (trace, 2026-12-13). So:
// - A steady clock (all player A movies at 60): the due frame moves on by the movie's fps over the
//   guest vblanks since the last update, locked to the game's clock: nudged while within two
//   frames of it, reset to it past that (a seek, a stall, the start).
// - Smoothing (--nhllegacy.movie_interpolation, full-screen movies without an alpha stream): from
//   frame 1 on, decoded frame n goes to the player as 2n, after a motion-compensated frame
//   between n - 1 and n (nhllegacy_motion.cpp) as 2n - 1; the due frame doubles to match, and
//   the frame count becomes 2 * count - 1 (the end comes when frame count - 1 is queued). One decoded frame takes two slots, so the player has 1.5 frames decoded ahead
//   instead of 3.
namespace {

std::atomic<rex::kernel::ISystemHeap*> g_heap{nullptr};
std::atomic<u64> g_vblanks{0};      // guest vblanks the game's swaps have asked for
std::atomic<int> g_alpha_movies{0};  // player C movies open
thread_local bool t_keep_packet = false;  // see sub_8276ADB0 below

constexpr u32 kBorder = 48;  // the decoder's frame border, luma (chroma: half)

struct Bordered {
  u32 height, y_stride, y_size, c_stride, c_size;
  explicit Bordered(u32 w, u32 h)
      : height(h),
        y_stride(w + 2 * kBorder),
        y_size((w + 2 * kBorder) * (h + 2 * kBorder)),
        c_stride(w / 2 + kBorder),
        c_size((w / 2 + kBorder) * (h / 2 + kBorder)) {}
  u32 Size() const { return y_size + 2 * c_size; }
  u32 YAt() const { return kBorder * y_stride + kBorder; }
  u32 UAt() const { return y_size + kBorder / 2 * c_stride + kBorder / 2; }
  u32 VAt() const { return y_size + c_size + kBorder / 2 * c_stride + kBorder / 2; }
  nhllegacy::motion::Frame View(const u8* f) const {
    return {{f + YAt(), int(y_stride)}, {f + UAt(), int(c_stride)}, {f + VAt(), int(c_stride)}};
  }
  nhllegacy::motion::MutableFrame View(u8* f) const {
    return {{f + YAt(), int(y_stride)}, {f + UAt(), int(c_stride)}, {f + VAt(), int(c_stride)}};
  }
  // The frame the right way up (the decoder stores it bottom-up): row 0 is the top.
  nhllegacy::motion::MutableFrame TopDown(u8* f) const {
    const u32 last = height - 1, c_last = height / 2 - 1;
    return {{f + YAt() + last * y_stride, -int(y_stride)},
            {f + UAt() + c_last * c_stride, -int(c_stride)},
            {f + VAt() + c_last * c_stride, -int(c_stride)}};
  }
};

struct MovieState {
  // The decoder's thread.
  u32 width = 0, height = 0;
  std::vector<u8> prev;  // the last decoded frame, bordered layout
  bool have_prev = false;
  nhllegacy::motion::Interpolator interp;
  u32 scratch = 0, scratch_size = 0;  // guest memory for the in-between frame
  int decoded = 0, midpoints = 0, repeated = 0;
  double ms_total = 0, ms_max = 0, doubt_total = 0;
  // Both.
  std::atomic<bool> doubled{false};
  // The update's thread.
  bool clock_started = false;
  double due = 0;  // in movie frames
  u64 vblanks = 0;
  u32 count = 0;   // the movie's frame count before doubling
  u32 last_target = ~0u;
  int hold = 0;
  std::array<int, 5> holds{};  // updates each shown frame stayed up: 1, 2, 3, 4, more

  ~MovieState() {
    if (scratch)
      if (auto* heap = g_heap.load()) heap->SystemHeapFree(scratch);
  }
};

// The intro movie's frames with the new logo (nhllegacy_bootart.cpp) go into a copy, since the
// decoder's own frame is the reference for its next one. Shared like the states below: a close
// drops it, and the decoder thread's frame-ready call keeps it until the player has its frame.
struct LogoCopy {
  u32 address = 0, size = 0;
  explicit LogoCopy(u32 bytes) {
    if (auto* heap = g_heap.load()) address = heap->SystemHeapAlloc(bytes, 0x1000);
    if (address) size = bytes;
  }
  ~LogoCopy() {
    if (address)
      if (auto* heap = g_heap.load()) heap->SystemHeapFree(address);
  }
};
std::mutex g_logo_mutex;
std::shared_ptr<LogoCopy> g_logo_copy;

std::shared_ptr<LogoCopy> LogoCopyFor(u32 bytes) {
  std::lock_guard lock(g_logo_mutex);
  if (!g_logo_copy || g_logo_copy->size < bytes) {
    g_logo_copy.reset();
    auto copy = std::make_shared<LogoCopy>(bytes);
    if (copy->size) g_logo_copy = std::move(copy);
  }
  return g_logo_copy;
}

void ReleaseLogoCopy() {
  std::shared_ptr<LogoCopy> dropped;
  {
    std::lock_guard lock(g_logo_mutex);
    dropped = std::move(g_logo_copy);
  }
}

std::mutex g_states_mutex;
// By movie object. Shared: a close (movie thread) can end a state while the decoder thread is
// still making its in-between frame (a crash in the match smoke test, 2026-12-13).
std::map<u32, std::shared_ptr<MovieState>> g_states;

std::shared_ptr<MovieState> StateFor(u32 player) {
  std::lock_guard lock(g_states_mutex);
  auto& state = g_states[player];
  if (!state) state = std::make_shared<MovieState>();
  return state;
}

void LogMovie(const MovieState& m) {
  // Nothing shown (a frame or two decoded after the close, say).
  if (m.last_target == ~0u) return;
  const auto& h = m.holds;
  if (m.decoded == 0) {
    REXLOG_INFO("nhllegacy: movie played at 30 (no smoothing); shown frames stayed up "
                "1/2/3/4/more game frames: {}/{}/{}/{}/{}",
                h[0], h[1], h[2], h[3], h[4]);
    return;
  }
  REXLOG_INFO(
      "nhllegacy: movie {}x{} played: {} frames smoothed, {} in-between ({} repeats, {:.1f} ms "
      "mean, {:.1f} max, doubt {:.2f}); shown frames stayed up 1/2/3/4/more game frames: "
      "{}/{}/{}/{}/{}",
      m.width, m.height, m.decoded, m.midpoints, m.repeated,
      m.midpoints ? m.ms_total / m.midpoints : 0.0, m.ms_max,
      m.midpoints ? m.doubt_total / m.midpoints : 0.0, h[0], h[1], h[2], h[3], h[4]);
}

// The state is kept by the movie object the frame-ready call and the update get (not the player
// the open and close calls get), so a closing movie ends the states of its size.
void EndMovies(u32 width, u32 height) {
  std::vector<std::shared_ptr<MovieState>> done;
  {
    std::lock_guard lock(g_states_mutex);
    for (auto it = g_states.begin(); it != g_states.end();) {
      // Width 0: only the clock ran (smoothing off), so the size isn't known.
      if ((it->second->width == width && it->second->height == height) || it->second->width == 0) {
        done.push_back(std::move(it->second));
        it = g_states.erase(it);
      } else {
        ++it;
      }
    }
  }
  for (const auto& m : done) LogMovie(*m);
}

double GuestVblankHz() {
  static rex::SettingBase* const rate = [] {
    auto found = rex::GetSettingsRegistry().Find("gpu.vblank_rate");
    return found ? *found : nullptr;
  }();
  const double hz = rate ? std::atof(rate->GetText().c_str()) : 0.0;
  return hz > 1.0 ? hz : 60.0;
}

bool SmoothingOn() {
  const auto& settings = nhllegacy::GetSettings();
  return settings.force_60fps.Get() && settings.movie_interpolation.Get();
}

struct SavedRegs {
  PPCRegister r[13];
  u64 lr;
  PPCRegister ctr;
};

SavedRegs Save(const PPCContext& ctx) {
  return {{ctx.r0, ctx.r1, ctx.r2, ctx.r3, ctx.r4, ctx.r5, ctx.r6, ctx.r7, ctx.r8, ctx.r9, ctx.r10,
           ctx.r11, ctx.r12},
          ctx.lr,
          ctx.ctr};
}

void Restore(PPCContext& ctx, const SavedRegs& s) {
  ctx.r0 = s.r[0], ctx.r1 = s.r[1], ctx.r2 = s.r[2], ctx.r3 = s.r[3], ctx.r4 = s.r[4];
  ctx.r5 = s.r[5], ctx.r6 = s.r[6], ctx.r7 = s.r[7], ctx.r8 = s.r[8], ctx.r9 = s.r[9];
  ctx.r10 = s.r[10], ctx.r11 = s.r[11], ctx.r12 = s.r[12];
  ctx.lr = s.lr;
  ctx.ctr = s.ctr;
}

}  // namespace

namespace nhllegacy {
void SetMovieHeap(rex::kernel::ISystemHeap* heap) { g_heap.store(heap); }
void MovieOnSwap(u32 interval) { g_vblanks.fetch_add(interval ? interval : 1, std::memory_order_relaxed); }
}  // namespace nhllegacy

namespace nhllegacy {
bool IntroLogoWants(u32 n, u32 width, u32 height);                  // nhllegacy_bootart.cpp
bool IntroLogoApply(u32 n, const motion::MutableFrame& top_down);  // nhllegacy_bootart.cpp
}  // namespace nhllegacy

namespace {
// --nhllegacy.vp6_rdcapture: a RenderDoc capture of the next frame at chosen movie frames.
void MaybeRenderDocCapture(u32 n, u32 w, u32 h) {
  static const auto wanted = [] {
    struct Wanted {
      u32 w = 0, h = 0;
      std::vector<u32> frames;
    } r;
    const std::string v = nhllegacy::GetSettings().vp6_rdcapture.Get();
    unsigned ww = 0, hh = 0;
    int used = 0;
    if (v.empty() || std::sscanf(v.c_str(), "%ux%u:%n", &ww, &hh, &used) != 2 || !used) return r;
    r.w = ww;
    r.h = hh;
    for (const char* p = v.c_str() + used; *p;) {
      char* end = nullptr;
      const unsigned long f = std::strtoul(p, &end, 10);
      if (end == p) break;
      r.frames.push_back(static_cast<u32>(f));
      p = *end == ',' ? end + 1 : end;
    }
    return r;
  }();
  static std::atomic<int> taken{0};
  if (!wanted.w || w != wanted.w || h != wanted.h) return;
  if (std::find(wanted.frames.begin(), wanted.frames.end(), n) == wanted.frames.end()) return;
  if (taken.load() >= 6) return;
  HMODULE module = GetModuleHandleA("renderdoc.dll");
  auto get = module ? reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(module, "RENDERDOC_GetAPI"))
                    : nullptr;
  RENDERDOC_API_1_0_0* api = nullptr;
  if (!get || !get(eRENDERDOC_API_Version_1_0_0, reinterpret_cast<void**>(&api)) || !api) {
    REXLOG_INFO("nhllegacy: vp6_rdcapture: movie frame {} of {}x{}, RenderDoc isn't attached", n, w, h);
    return;
  }
  const int k = ++taken;
  std::string dir = nhllegacy::GetSettings().autoplay_dir.Get();
  if (dir.empty()) dir = ".";
  const std::string path = (std::filesystem::path(dir) / std::format("wipe{}_f{}", k, n)).string();
  api->SetLogFilePathTemplate(path.c_str());
  api->TriggerCapture();
  REXLOG_INFO("nhllegacy: vp6_rdcapture: movie frame {} of {}x{}, capturing the next frame to {}_*.rdc",
              n, w, h, path);
}
}  // namespace

// Player A's frame-ready call: r3 = frame number, r4 = frame, r5 = width, r6 = height, r9 = player.
REX_HOOK_RAW(sub_8278AE90) {
  MaybeRenderDocCapture(ctx.r3.u32, ctx.r5.u32, ctx.r6.u32);
  if (!DumpDir().empty()) {
    g_player_a.Frame(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32);
  }
  // The intro's new logo goes into a copy, which the player (and the smoothing below) then gets.
  std::shared_ptr<LogoCopy> logo_copy;  // held until this call returns
  if (ctx.r4.u32 != 0 && nhllegacy::IntroLogoWants(ctx.r3.u32, ctx.r5.u32, ctx.r6.u32)) {
    const Bordered layout(ctx.r5.u32, ctx.r6.u32);
    if ((logo_copy = LogoCopyFor(layout.Size()))) {
      u8* copy = const_cast<u8*>(GuestPtr(base, logo_copy->address));
      std::memcpy(copy, GuestPtr(base, ctx.r4.u32), layout.Size());
      if (nhllegacy::IntroLogoApply(ctx.r3.u32, layout.TopDown(copy))) {
        ctx.r4.u64 = logo_copy->address;
      }
    }
  }
  const u32 n = ctx.r3.u32, buf = ctx.r4.u32, w = ctx.r5.u32, h = ctx.r6.u32, player = ctx.r9.u32;
  if (!SmoothingOn() || w < kFullscreenMovieWidth || buf == 0 || (w | h) & 1 || w > 4096 || h > 4096) {
    __imp__sub_8278AE90(ctx, base);
    return;
  }
  const auto state = StateFor(player);
  MovieState& m = *state;
  const Bordered layout(w, h);
  const u8* cur = GuestPtr(base, buf);
  if (n == 0 || w != m.width || h != m.height) {
    // A new movie on this player (or a new size): start over.
    if (m.decoded) LogMovie(m);
    m.width = w, m.height = h;
    m.have_prev = false;
    m.doubled = false;
    m.decoded = m.midpoints = m.repeated = 0;
    m.ms_total = m.ms_max = m.doubt_total = 0;
  }
  ++m.decoded;
  // Doubling starts at frame 1, the first with a frame before it, unless the movie has alpha:
  // player C attaches alpha to the slot with the same number, and its numbers aren't doubled.
  if (n == 1 && m.have_prev && !m.doubled && g_alpha_movies.load() == 0) {
    m.doubled = true;
    REXLOG_INFO("nhllegacy: movie {}x{}: smoothing to 60", w, h);
  }
  if (m.doubled && m.have_prev && n > 0) {
    rex::kernel::ISystemHeap* heap = g_heap.load();
    if (heap && m.scratch_size < layout.Size()) {
      if (m.scratch) heap->SystemHeapFree(m.scratch);
      m.scratch = heap->SystemHeapAlloc(layout.Size(), 0x1000);
      m.scratch_size = m.scratch ? layout.Size() : 0;
    }
    if (m.scratch) {
      u8* mid = const_cast<u8*>(GuestPtr(base, m.scratch));
      std::memcpy(mid, cur, layout.Size());
      const auto st = m.interp.Midpoint(int(w), int(h), layout.View(static_cast<const u8*>(m.prev.data())),
                                        layout.View(cur), layout.View(mid));
      ++m.midpoints;
      m.repeated += st.repeated;
      m.ms_total += st.ms;
      m.ms_max = std::max(m.ms_max, st.ms);
      m.doubt_total += st.doubt;
      std::memcpy(m.prev.data(), cur, layout.Size());
      const SavedRegs saved = Save(ctx);
      ctx.r3.u64 = 2 * n - 1;
      ctx.r4.u64 = m.scratch;
      t_keep_packet = true;
      __imp__sub_8278AE90(ctx, base);
      t_keep_packet = false;
      Restore(ctx, saved);
    } else {
      std::memcpy(m.prev.data(), cur, layout.Size());
    }
    ctx.r3.u64 = 2 * n;
    __imp__sub_8278AE90(ctx, base);
    return;
  }
  m.prev.resize(layout.Size());
  std::memcpy(m.prev.data(), cur, layout.Size());
  m.have_prev = true;
  if (m.doubled) ctx.r3.u64 = 2 * n;
  __imp__sub_8278AE90(ctx, base);
}

// The slot getter sub_82778A38 (r3 = packet, r4 = player) first hands the decoded packet back to
// the stream, sub_8276ADB0(r3 = stream at player +456, r4 = packet), then takes a free slot. The
// in-between frame borrows the same packet, so its call must not hand it back: a second hand-back
// leaves the stream counting data it has no packet for, and the next read spins forever looking
// for one (2026-12-13).
REX_HOOK_RAW(sub_8276ADB0) {
  if (t_keep_packet) return;
  __imp__sub_8276ADB0(ctx, base);
}

// The player's update computes the due frame, stores it at +716, then calls sub_827768D0 (lr
// 0x8277C6D4, r31 = player, f12 = movie time in ms, f13 = fps). Here the steady clock replaces
// the due frame before the update acts on it.
REX_HOOK_RAW(sub_827768D0) {
  if (ctx.lr == 0x8277C6D4 && nhllegacy::GetSettings().force_60fps.Get()) {
    const u32 player = ctx.r31.u32;
    const double fps = ctx.f13.f64;
    const double game_due = ctx.f12.f64 * fps * 0.001;
    const auto state = StateFor(player);
    MovieState& m = *state;
    const u64 vb = g_vblanks.load(std::memory_order_relaxed);
    if (!m.clock_started || !(fps > 1 && fps < 1000)) {
      m.due = game_due;
      m.clock_started = true;
    } else {
      double due = m.due + double(vb - m.vblanks) * fps / GuestVblankHz();
      const double error = game_due - due;
      if (std::abs(error) > 2.0) {
        due = game_due;
      } else {
        due += std::clamp(error * 0.02, -0.01, 0.01);
      }
      m.due = std::min(due, game_due + 1.0);  // no further ahead (a paused movie)
    }
    m.vblanks = vb;
    const bool doubled = m.doubled.load();
    if (!doubled) m.count = 0;  // a new movie on this player
    const u32 target = static_cast<u32>(std::max(0.0, std::floor(doubled ? 2 * m.due : m.due)));
    REX_STORE_U32(player + 716, target);
    if (doubled) {
      const u32 count = REX_LOAD_U32(player + 648);
      if (m.count == 0 && count != 0) m.count = count;
      // The update marks the end when it queues frame count - 1: doubled, that is 2 * count - 2.
      if (m.count != 0 && count == m.count) REX_STORE_U32(player + 648, 2 * m.count - 1);
    }
    if (target == m.last_target) {
      ++m.hold;
    } else {
      if (m.last_target != ~0u) ++m.holds[std::min(m.hold, 5) - 1];
      m.hold = 1;
      m.last_target = target;
    }
  }
  __imp__sub_827768D0(ctx, base);
}

// Player C (alpha): open logged while dumping, frames dumped, close ends the file.
REX_HOOK_RAW(sub_8278A978) {
  g_alpha_movies.fetch_add(1);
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
  if (g_alpha_movies.load() > 0) g_alpha_movies.fetch_sub(1);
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
