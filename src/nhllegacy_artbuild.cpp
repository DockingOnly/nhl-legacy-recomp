// nhllegacy - the boot art that holds the game's own pixels, built on the player's PC.
//
// Some of the new logo's places are on the game's own pictures: the game manual's covers, the HUT
// tutorial, the world map, a HUT pack card, the end of the intro movie (nhllegacy_bootart.cpp
// says where and how each is shown). What's made for those holds the game's pixels, so no release
// carries it: the game builds it from the player's disc into the boot-art folder beside the game,
// the first time it starts without it. make-boot-art.py --game-art-only builds the same files on
// a developer's PC with Python, OpenCV and ffmpeg; a player has none of those.
//
// What the game can't work out quickly or exactly here comes from scripts/art-recipe.py, made on
// this PC and carried in the exe (nhllegacy_art_recipe.inc, and the layers as resources): where
// each picture is on the disc and the hash of its texels, the old logo's fitted place on each
// (OpenCV's SIFT and RANSAC there, a 2x3 matrix here), the new logo as each picture shows it (the
// user's art alone), and the intro's per-frame model. No game pixels: numbers and the user's logo.
// The disc is checked by hash, so the numbers fit every player's copy, and each texture's hash
// is checked again before it's used.
//
// Per picture, as make-boot-art.py's elsewhere() does it: the old logo's alpha (the main menu's
// old logo, menu.big "118") is warped onto it with the fitted matrix; its texels are cleared
// ('keep': on transparency, as in the HUT tutorial) or painted over from around them ('paint':
// OpenCV's Telea inpainting, ported); the new logo's layer is drawn on top, the transparent
// texels take nearby colours ('keep'), and the picture is encoded in the game's layout again
// (nhllegacy_image.cpp: Pillow's and OpenCV's operations, ported).
//
// The intro is a movie: its model needs the old logo as the movie shows it, which only the
// decoded movie has (the texture is off by up to 238 levels at the logo's edges, 2026-12-20).
// The disc's VP6 decoder is the game's own, so the first time the intro plays, the frames where
// the old logo is at full strength (300-364) are summed as the game decodes them (the VP6
// frame-ready hook, nhllegacy_vp6.cpp, through IntroLogoWants), and at the last one the model is
// finished with the recipe's per-frame numbers and written as intro-logo.bin, in the format
// make-boot-art.py writes. That first intro keeps the old logo; from the next start it's swapped.
//
// It runs on a thread of its own from OnTitleLaunch (main.cpp); the first read of the boot-art
// folder waits for it (BootArtFile in nhllegacy_bootart.cpp), seconds before the game wants any
// of it. Only missing files are built; delete the folder to build it all again.
// --nhllegacy.boot_art_build=false turns it off.

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>

#include "nhllegacy_artbuild.h"
#include "nhllegacy_image.h"
#include "nhllegacy_motion.h"
#include "nhllegacy_settings.h"

namespace nhllegacy {

std::optional<std::vector<u8>> ReadGameFile(rex::kernel::TitleRuntime& title, const char* path,
                                            u64 offset, size_t size);  // nhllegacy_shaders.cpp
// nhllegacy_bootart.cpp
std::filesystem::path BootArtFolderPath();
std::span<const u8> ExeResource(const char* name);
u64 BootArtHash(const u8* data, size_t size);
bool DecodePng(std::span<const u8> png, int& width, int& height, std::vector<u8>& rgba);

namespace artbuild {

namespace fs = std::filesystem;
using image::Rgba;

std::string Utf8(const fs::path& path) {
  const std::u8string s = path.generic_u8string();
  return std::string(s.begin(), s.end());
}

bool WriteFile(const fs::path& path, std::span<const u8> a, std::span<const u8> b) {
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  fs::path temp = path;
  temp += ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(a.data()), std::streamsize(a.size()));
    out.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
    if (!out) return false;
  }
  fs::rename(temp, path, ec);
  if (ec) fs::remove(temp, ec);
  return !ec;
}

// --- the disc: BIGF movies, RefPack ----------------------------------------------------------------

// EA's RefPack, as exitmenu-check.py refpack() reads it.
std::optional<std::vector<u8>> RefPack(std::span<const u8> src) {
  if (src.size() < 5 || src[1] != 0xFB) return std::nullopt;
  const u8 flags = src[0];
  size_t i = 2 + ((flags & 0x80) ? 4 : 3);
  if (flags & 0x01) i += (flags & 0x80) ? 4 : 3;
  std::vector<u8> out;
  auto literal = [&](size_t n) {
    if (i + n > src.size()) return false;
    out.insert(out.end(), src.begin() + i, src.begin() + i + n);
    i += n;
    return true;
  };
  while (i < src.size()) {
    const u8 b0 = src[i];
    size_t count = 0, dist = 0;
    if (b0 < 0x80) {
      if (i + 2 > src.size()) return std::nullopt;
      const u8 b1 = src[i + 1];
      i += 2;
      if (!literal(b0 & 3)) return std::nullopt;
      count = ((b0 >> 2) & 7) + 3;
      dist = ((b0 & 0x60) << 3) + b1 + 1;
    } else if (b0 < 0xC0) {
      if (i + 3 > src.size()) return std::nullopt;
      const u8 b1 = src[i + 1], b2 = src[i + 2];
      i += 3;
      if (!literal(b1 >> 6)) return std::nullopt;
      count = (b0 & 0x3F) + 4;
      dist = ((b1 & 0x3F) << 8) + b2 + 1;
    } else if (b0 < 0xE0) {
      if (i + 4 > src.size()) return std::nullopt;
      const u8 b1 = src[i + 1], b2 = src[i + 2], b3 = src[i + 3];
      i += 4;
      if (!literal(b0 & 3)) return std::nullopt;
      count = ((b0 & 0x0C) << 6) + b3 + 5;
      dist = ((b0 & 0x10) << 12) + (b1 << 8) + b2 + 1;
    } else if (b0 < 0xFC) {
      ++i;
      if (!literal(((b0 & 0x1F) << 2) + 4)) return std::nullopt;
      continue;
    } else {
      ++i;
      if (!literal(b0 & 3)) return std::nullopt;
      break;
    }
    if (dist > out.size()) return std::nullopt;
    const size_t from = out.size() - dist;
    for (size_t k = 0; k < count; ++k) out.push_back(out[from + k]);
  }
  return out;
}

u32 Be32(std::span<const u8> d, size_t at) {
  return u32(d[at]) << 24 | u32(d[at + 1]) << 16 | u32(d[at + 2]) << 8 | d[at + 3];
}

std::vector<std::pair<std::string, std::vector<u8>>> BigfFiles(std::span<const u8> bigf) {
  std::vector<std::pair<std::string, std::vector<u8>>> files;
  if (bigf.size() < 16 || std::memcmp(bigf.data(), "BIGF", 4) != 0) return files;
  const u32 count = Be32(bigf, 8);
  size_t p = 16;
  for (u32 k = 0; k < count && p + 8 < bigf.size(); ++k) {
    const u32 offset = Be32(bigf, p), size = Be32(bigf, p + 4);
    p += 8;
    const size_t end = std::find(bigf.begin() + p, bigf.end(), u8(0)) - bigf.begin();
    std::string name(reinterpret_cast<const char*>(bigf.data() + p), end - p);
    p = end + 1;
    if (size_t(offset) + size > bigf.size()) continue;
    const std::span<const u8> data = bigf.subspan(offset, size);
    std::vector<u8> unpacked;
    if (data.size() > 2 && data[1] == 0xFB) {
      if (auto u = RefPack(data)) unpacked = std::move(*u);
    } else {
      unpacked.assign(data.begin(), data.end());
    }
    auto it = std::find_if(files.begin(), files.end(), [&](const auto& f) { return f.first == name; });
    if (it != files.end()) {
      it->second = std::move(unpacked);
    } else {
      files.emplace_back(std::move(name), std::move(unpacked));
    }
  }
  return files;
}

std::optional<std::vector<u8>> BigfFile(std::span<const u8> bigf, std::string_view name) {
  for (auto& [n, data] : BigfFiles(bigf)) {
    if (n == name) return std::move(data);
  }
  return std::nullopt;
}

std::optional<std::vector<u8>> ReadMovie(rex::kernel::TitleRuntime& title, const char* archive,
                                         u32 offset, u32 size) {
  const std::string path = std::string("game:\\") + archive;
  return ReadGameFile(title, path.c_str(), offset, size);
}

// The texture's XPR2 if it's the one the recipe was made from (size and texel hash), else empty.
std::optional<std::vector<u8>> CheckedTexture(std::optional<std::vector<u8>> xpr, u32 texels,
                                              u64 hash) {
  if (!xpr || xpr->size() != kHeaderSize + texels || std::memcmp(xpr->data(), "XPR2", 4) != 0 ||
      TexelHash(xpr->data() + kHeaderSize, texels) != hash) {
    return std::nullopt;
  }
  return xpr;
}

void Dump(const fs::path& folder, const std::string& stem, const Rgba& picture) {
  if (folder.empty()) return;
  const u32 head[2] = {u32(picture.width), u32(picture.height)};
  WriteFile(folder / (stem + ".rgba"),
            std::span<const u8>(reinterpret_cast<const u8*>(head), sizeof(head)), picture.px);
}

fs::path DumpFolder() {
  const std::string d = GetSettings().boot_art_dump.Get();
  return d.empty() ? fs::path() : fs::path(std::u8string(d.begin(), d.end()));
}

u64 TexelHash(const u8* data, size_t size) { return BootArtHash(data, size); }

}  // namespace artbuild

namespace {

namespace fs = std::filesystem;
using namespace nhllegacy::image;
using namespace nhllegacy::artbuild;
using Clock = std::chrono::steady_clock;

enum class ArtMode : u8 { kKeep, kPaint };

// A texture of an APT movie on the disc: the movie's place in its archive, the file in it.
struct ArtSource {
  const char* archive;
  const char* movie;
  const char* file;
  u32 offset, size;
  int width, height;
  TexelFormat format;
  u32 texels;
  u64 hash;  // BootArtHash of its texels
};

struct ArtTexture {
  const char* resource;  // NHLLEGACY_MANUAL_1: the file is manual-1.xpr
  const char* archive;
  const char* movie;
  const char* file;
  u32 offset, size;
  int width, height;
  TexelFormat format;
  u32 texels;
  u64 hash;
  ArtMode mode;
  double m[6];        // the old logo (kOldLogo's 300x100) onto this texture
  const char* layer;  // NHLLEGACY_LAYER_<LAYER> in the exe: the new logo
  int layer_x, layer_y;
};

struct IntroRecipe {
  u32 offset, size;  // 03_pressstart.big in cacheboot.big
  u64 plate_hash, old_hash;
  u32 width, height;
  u32 x0, y0, box_w, box_h;
  u32 first;
};

struct IntroFrame {
  float g, alpha, ab, print[8];
};

#include "nhllegacy_art_recipe.inc"

constexpr int kMenuQuadW = 300, kMenuQuadH = 100;  // what the menu's old logo quad shows
constexpr int kInpaintRadius = 7;
constexpr float kLogoThreshold = 8.0f;        // the old logo's warped alpha that counts as logo

// --- the intro's model: checked against make-boot-art.py --------------------------------------
constexpr char kIntroMagic[] = "NHLINTR1";
constexpr double kIntroLogoX = 400.75, kIntroLogoY = 116.25;  // INTRO_LOGO_AT
constexpr u32 kIntroQuadW = 476, kIntroQuadH = 365;           // LOGO_QUAD
constexpr u32 kHoldFirst = 300, kHoldEnd = 365;               // INTRO_HOLD
constexpr float kIntroFixed = 16.0f;
constexpr u32 kIntroStep = 4;
// --------------------------------------------------------------------------------------------------


// NHLLEGACY_MANUAL_1 -> manual-1
std::string Stem(std::string_view resource) {
  std::string s(resource.starts_with("NHLLEGACY_") ? resource.substr(10) : resource);
  for (char& c : s) c = c == '_' ? '-' : char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}


std::optional<Rgba> Layer(const char* name) {
  std::string resource = std::string("NHLLEGACY_LAYER_") + name;
  for (char& c : resource) c = c == '-' ? '_' : char(std::toupper(static_cast<unsigned char>(c)));
  const std::span<const u8> png = ExeResource(resource.c_str());
  Rgba layer;
  if (png.empty() || !DecodePng(png, layer.width, layer.height, layer.px)) return std::nullopt;
  return layer;
}



// --- the logo on the game's pictures -----------------------------------------------------------

// The main menu's old logo: its alpha in the 300x100 its quad shows, as floats.
std::optional<Plane<float>> OldLogoAlpha(rex::kernel::TitleRuntime& title) {
  const ArtSource& s = kOldLogo;
  auto movie = ReadMovie(title, s.archive, s.offset, s.size);
  auto xpr = CheckedTexture(movie ? BigfFile(*movie, s.file) : std::nullopt, s.texels, s.hash);
  if (!xpr) return std::nullopt;
  const Rgba logo = DecodeTexels(std::span<const u8>(*xpr).subspan(kHeaderSize), s.width,
                                 s.height, s.format);
  Plane<float> alpha(kMenuQuadW, kMenuQuadH);
  for (int y = 0; y < kMenuQuadH; ++y) {
    for (int x = 0; x < kMenuQuadW; ++x) alpha.At(x, y) = logo.At(x, y)[3];
  }
  return alpha;
}

bool BuildTexture(rex::kernel::TitleRuntime& title, const ArtTexture& r,
                  const Plane<float>& old_alpha, const fs::path& out, const fs::path& dump) {
  auto movie = ReadMovie(title, r.archive, r.offset, r.size);
  auto xpr = CheckedTexture(movie ? BigfFile(*movie, r.file) : std::nullopt, r.texels, r.hash);
  if (!xpr) {
    REXLOG_WARN("nhllegacy: boot art: {} \"{}\" in {} isn't the picture expected; {} stays as the "
                "game has it",
                r.movie, r.file, r.archive, Stem(r.resource));
    return false;
  }
  const std::span<const u8> texels = std::span<const u8>(*xpr).subspan(kHeaderSize);
  Rgba picture = DecodeTexels(texels, r.width, r.height, r.format);
  const Plane<float> warped = WarpAffine(old_alpha, r.m, r.width, r.height);
  Plane<u8> logo(r.width, r.height);
  for (size_t k = 0; k < logo.v.size(); ++k) logo.v[k] = warped.v[k] > kLogoThreshold ? 1 : 0;
  if (r.mode == ArtMode::kKeep) {
    const Plane<u8> gone = Dilate(logo, 1);
    for (size_t k = 0; k < gone.v.size(); ++k) {
      if (gone.v[k]) picture.px[k * 4 + 3] = 0;
    }
  } else {
    InpaintTelea(picture, Dilate(logo, 2), kInpaintRadius);
  }
  const std::optional<Rgba> layer = Layer(r.layer);
  if (!layer) {
    REXLOG_WARN("nhllegacy: boot art: the exe has no layer {}", r.layer);
    return false;
  }
  AlphaComposite(picture, *layer, r.layer_x, r.layer_y);
  if (r.mode == ArtMode::kKeep) Bleed(picture);
  Dump(dump, Stem(r.resource), picture);
  const std::vector<u8> encoded = EncodeTexels(picture, r.format, texels);
  return WriteFile(out, std::span<const u8>(*xpr).first(kHeaderSize), encoded);
}

// --- the intro --------------------------------------------------------------------------------------

// A picture as the movie shows it: its texels 0-476 x 0-365 at (400.75, 116.25) on 1280x720,
// bilinear. make-boot-art.py placed(): Pillow's transform, which for RGBA premultiplies (RGBa),
// samples each band (the integer part from floor, 8 bits truncated) and divides out again.
void Placed(const Rgba& texture, std::vector<double>& alpha, std::vector<double> rgb[3], u32 w,
            u32 h) {
  constexpr int kQw = int(kIntroQuadW), kQh = int(kIntroQuadH);
  Rgba pre(kQw, kQh);
  for (int y = 0; y < kQh; ++y) {
    for (int x = 0; x < kQw; ++x) {
      const u8* s = texture.At(x, y);
      u8* d = pre.At(x, y);
      for (int c = 0; c < 3; ++c) {
        const u32 t = u32(s[c]) * s[3] + 128;
        d[c] = u8(((t >> 8) + t) >> 8);
      }
      d[3] = s[3];
    }
  }
  alpha.assign(size_t(w) * h, 0.0);
  for (int c = 0; c < 3; ++c) rgb[c].assign(size_t(w) * h, 0.0);
  for (u32 y = 0; y < h; ++y) {
    const double yin = y + 0.5 - kIntroLogoY;
    if (yin < 0.0 || yin >= kQh) continue;
    const double ys = yin - 0.5;
    const int y0 = int(std::floor(ys));
    const double dy = ys - y0;
    const int ya = std::clamp(y0, 0, kQh - 1);
    const bool below = y0 + 1 >= 0 && y0 + 1 < kQh;
    for (u32 x = 0; x < w; ++x) {
      const double xin = x + 0.5 - kIntroLogoX;
      if (xin < 0.0 || xin >= kQw) continue;
      const double xs = xin - 0.5;
      const int x0 = int(std::floor(xs));
      const double dx = xs - x0;
      const int xa = std::clamp(x0, 0, kQw - 1), xb = std::clamp(x0 + 1, 0, kQw - 1);
      u8 v[4];
      for (int b = 0; b < 4; ++b) {
        double v1 = pre.At(xa, ya)[b] + (pre.At(xb, ya)[b] - pre.At(xa, ya)[b]) * dx;
        double v2 = v1;
        if (below) {
          v2 = pre.At(xa, y0 + 1)[b] + (pre.At(xb, y0 + 1)[b] - pre.At(xa, y0 + 1)[b]) * dx;
        }
        v[b] = u8(v1 + (v2 - v1) * dy);
      }
      const size_t k = size_t(y) * w + x;
      alpha[k] = v[3] / 255.0;
      for (int c = 0; c < 3; ++c) {
        // RGBa -> RGBA (Convert.c rgbA2rgba)
        rgb[c][k] = v[3] == 0 || v[3] == 255 ? v[c] : std::min(255, 255 * v[c] / v[3]);
      }
    }
  }
}

// RGB (0-255) to centred BT.601 TV-range Y'U'V' (make-boot-art.py bt601).
void Bt601(double r, double g, double b, double out[3]) {
  const double rr = r / 255.0, gg = g / 255.0, bb = b / 255.0;
  out[0] = rr * 65.481 + gg * 128.553 + bb * 24.966;
  out[1] = rr * -37.797 + gg * -74.203 + bb * 112.0;
  out[2] = rr * 112.0 + gg * -93.786 + bb * -18.214;
}

class IntroRecorder {
 public:
  // The fixed layers, from the disc and the exe; then frames are taken.
  bool Prepare(rex::kernel::TitleRuntime& title, const fs::path& out);
  bool Wants(u32 n, u32 width, u32 height) const {
    return ready_.load() && !done_ && width == kIntroRecipe.width &&
           height == kIntroRecipe.height && n >= kHoldFirst && n < kHoldEnd;
  }
  void Add(u32 n, const motion::MutableFrame& image);

 private:
  using Planes = std::vector<double>;
  bool Matches(u32 n, const motion::MutableFrame& image) const;
  void Finish();

  std::atomic<bool> ready_{false};
  bool done_ = false;
  fs::path out_;
  u32 next_ = kHoldFirst;
  std::array<std::array<u32, 4>, 8> regions_{};
  std::vector<double> ao_[2], aw_[2];  // luma, chroma resolution
  Planes p_[3], lw_[3];               // Y, U, V, centred
  std::vector<u32> sum_[3];
};

bool IntroRecorder::Prepare(rex::kernel::TitleRuntime& title, const fs::path& out) {
  const IntroRecipe& r = kIntroRecipe;
  auto movie = ReadMovie(title, "cacheboot.big", r.offset, r.size);
  auto plate = CheckedTexture(movie ? BigfFile(*movie, "2") : std::nullopt, 2048 * 1024, r.plate_hash);
  auto old = CheckedTexture(movie ? BigfFile(*movie, "4") : std::nullopt, 512 * 512, r.old_hash);
  const std::span<const u8> fresh = ExeResource("NHLLEGACY_TITLE_LOGO");
  if (!plate || !old || fresh.size() != kHeaderSize + 512 * 512) {
    REXLOG_WARN("nhllegacy: boot art: the press start screen's pictures aren't the ones expected; "
                "the intro keeps its logo");
    return false;
  }
  const u32 w = r.width, h = r.height, bw = r.box_w, bh = r.box_h;
  const Rgba arena = DecodeTexels(std::span<const u8>(*plate).subspan(kHeaderSize), 2048, 1024,
                                  TexelFormat::kDxt5);
  const Rgba old_tex = DecodeTexels(std::span<const u8>(*old).subspan(kHeaderSize), 512, 512,
                                    TexelFormat::kDxt5);
  const Rgba new_tex = DecodeTexels(fresh.subspan(kHeaderSize), 512, 512, TexelFormat::kDxt5);
  std::vector<double> a_old, a_new, rgb_old[3], rgb_new[3];
  Placed(old_tex, a_old, rgb_old, w, h);
  Placed(new_tex, a_new, rgb_new, w, h);
  // The box: everything either logo touches, to 4 texels (make-boot-art.py's).
  u32 x0 = w, y0 = h, x1 = 0, y1 = 0;
  for (u32 y = 0; y < h; ++y) {
    for (u32 x = 0; x < w; ++x) {
      const size_t k = size_t(y) * w + x;
      if (a_old[k] > 0 || a_new[k] > 0) {
        x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
      }
    }
  }
  x0 &= ~3u, y0 &= ~3u, x1 = (x1 + 4) & ~3u, y1 = (y1 + 4) & ~3u;
  if (x0 != r.x0 || y0 != r.y0 || x1 - x0 != bw || y1 - y0 != bh) {
    REXLOG_WARN("nhllegacy: boot art: the intro's logo box is {}x{} at ({}, {}), the recipe's "
                "{}x{} at ({}, {}); the intro keeps its logo",
                x1 - x0, y1 - y0, x0, y0, bw, bh, r.x0, r.y0);
    return false;
  }
  const u32 xm = ((x0 + x1) / 2) & ~3u, ym = ((y0 + y1) / 2) & ~3u;
  regions_ = {{{0, 0, w, y0}, {0, y1, w, h}, {0, y0, x0, y1}, {x1, y0, w, y1},
               {x0, y0, xm, ym}, {xm, y0, x1, ym}, {x0, ym, xm, y1}, {xm, ym, x1, y1}}};
  // Full-resolution YUV of the arena and the new logo (premultiplied), cut to the box; chroma
  // from 2x2 means, added as numpy does (make-boot-art.py half(): the pairs in each row, then
  // the two), so the layers come out as the Python builder's to the bit.
  std::vector<double> full_p[3], full_lw[3];
  for (int c = 0; c < 3; ++c) full_p[c].assign(size_t(bw) * bh, 0.0), full_lw[c].assign(size_t(bw) * bh, 0.0);
  ao_[0].assign(size_t(bw) * bh, 0.0);
  aw_[0].assign(size_t(bw) * bh, 0.0);
  for (u32 y = 0; y < bh; ++y) {
    for (u32 x = 0; x < bw; ++x) {
      const u32 sx = x0 + x, sy = y0 + y;
      const size_t k = size_t(sy) * w + sx, kb = size_t(y) * bw + x;
      const u8* a = arena.At(int(sx), int(sy));
      double p[3], l[3];
      Bt601(a[0], a[1], a[2], p);
      Bt601(rgb_new[0][k], rgb_new[1][k], rgb_new[2][k], l);
      ao_[0][kb] = a_old[k];
      aw_[0][kb] = a_new[k];
      for (int c = 0; c < 3; ++c) full_p[c][kb] = p[c], full_lw[c][kb] = l[c] * a_new[k];
    }
  }
  const u32 cw = bw / 2, ch = bh / 2;
  auto half = [&](const std::vector<double>& full) {
    std::vector<double> out(size_t(cw) * ch);
    for (u32 y = 0; y < ch; ++y) {
      const double* r0 = full.data() + size_t(2 * y) * bw;
      const double* r1 = r0 + bw;
      for (u32 x = 0; x < cw; ++x) {
        out[size_t(y) * cw + x] = ((r0[2 * x] + r0[2 * x + 1]) + (r1[2 * x] + r1[2 * x + 1])) / 4;
      }
    }
    return out;
  };
  ao_[1] = half(ao_[0]);
  aw_[1] = half(aw_[0]);
  p_[0] = full_p[0];
  lw_[0] = full_lw[0];
  for (int c = 1; c < 3; ++c) p_[c] = half(full_p[c]), lw_[c] = half(full_lw[c]);
  for (int i = 0; i < 3; ++i) sum_[i].assign(p_[i].size(), 0);
  out_ = out;
  ready_.store(true);
  return true;
}

bool IntroRecorder::Matches(u32 n, const motion::MutableFrame& image) const {
  const IntroFrame& v = kIntroFrames[n - kIntroRecipe.first];
  for (size_t r = 0; r < regions_.size(); ++r) {
    const auto [x0, y0, x1, y1] = regions_[r];
    u64 sum = 0, count = 0;
    for (u32 y = y0; y < y1; y += kIntroStep) {
      const u8* row = image.y.data + ptrdiff_t(y) * image.y.stride;
      for (u32 x = x0; x < x1; x += kIntroStep) sum += row[x], ++count;
    }
    const float mean = count ? float(sum) / float(count) : 0.0f;
    if (std::abs(mean - v.print[r]) > 3.0f + 0.06f * v.print[r]) return false;
  }
  return true;
}

void IntroRecorder::Add(u32 n, const motion::MutableFrame& image) {
  if (n != next_ || !Matches(n, image)) {
    // A frame missed or another movie: start again the next time the intro plays.
    if (next_ != kHoldFirst) {
      REXLOG_INFO("nhllegacy: boot art: the intro's frames {}-{} weren't all seen (frame {}); "
                  "its new logo waits for the next time it plays",
                  kHoldFirst, kHoldEnd - 1, n);
    }
    next_ = kHoldFirst;
    for (auto& s : sum_) std::fill(s.begin(), s.end(), 0u);
    if (n != kHoldFirst || !Matches(n, image)) return;
  }
  const IntroRecipe& r = kIntroRecipe;
  const motion::MutablePlane planes[3] = {image.y, image.u, image.v};
  for (int i = 0; i < 3; ++i) {
    const int res = i ? 1 : 0;
    const u32 x0 = r.x0 >> res, y0 = r.y0 >> res, cw = r.box_w >> res, ch = r.box_h >> res;
    for (u32 y = 0; y < ch; ++y) {
      const u8* row = planes[i].data + ptrdiff_t(y0 + y) * planes[i].stride + x0;
      u32* sum = sum_[i].data() + size_t(y) * cw;
      for (u32 x = 0; x < cw; ++x) sum[x] += row[x];
    }
  }
  if (++next_ == kHoldEnd) Finish();
}

// make-boot-art.py intro_logo(): the old logo from the mean of the full-strength frames, the
// arena's small bias there, then the file.
void IntroRecorder::Finish() {
  done_ = true;
  const IntroRecipe& r = kIntroRecipe;
  const double frames = kHoldEnd - kHoldFirst;
  const double offsets[3] = {16.0, 128.0, 128.0};
  Planes lo[3];
  double bias[3];
  for (int i = 0; i < 3; ++i) {
    const std::vector<double>& ao = ao_[i ? 1 : 0];
    const size_t n = sum_[i].size();
    std::vector<double> mean(n);
    double clear_sum = 0;
    size_t clear = 0;
    for (size_t k = 0; k < n; ++k) {
      mean[k] = sum_[i][k] / frames - offsets[i];
      if (ao[k] == 0.0) clear_sum += mean[k] - p_[i][k], ++clear;
    }
    bias[i] = clear ? clear_sum / double(clear) : 0.0;
    lo[i].resize(n);
    for (size_t k = 0; k < n; ++k) {
      p_[i][k] += bias[i];
      lo[i][k] = mean[k] - p_[i][k] * (1.0 - ao[k]);
    }
  }
  if (std::max({std::abs(bias[0]), std::abs(bias[1]), std::abs(bias[2])}) >= 3.0) {
    REXLOG_WARN("nhllegacy: boot art: the intro's arena is off its picture by {:.2f}, {:.2f}, "
                "{:.2f}; the intro keeps its logo",
                bias[0], bias[1], bias[2]);
    return;
  }
  std::vector<u8> file(kIntroMagic, kIntroMagic + 8);
  auto put = [&](const void* data, size_t size) {
    const u8* p = static_cast<const u8*>(data);
    file.insert(file.end(), p, p + size);
  };
  const u32 count = u32(std::size(kIntroFrames));
  const u32 head[8] = {r.width, r.height, r.x0, r.y0, r.box_w, r.box_h, r.first, count};
  put(head, sizeof(head));
  for (const auto& region : regions_) put(region.data(), sizeof(region));
  put(kIntroFrames, sizeof(kIntroFrames));
  for (int res = 0; res < 2; ++res) {
    for (const std::vector<double>* layer : {&ao_[res], &aw_[res]}) {
      for (double v : *layer) file.push_back(u8(std::nearbyint(std::clamp(v, 0.0, 1.0) * 255.0)));
    }
  }
  for (int i = 0; i < 3; ++i) {
    for (const Planes* layer : {&p_[i], &lo[i], &lw_[i]}) {
      for (double v : *layer) {
        const int16_t q = int16_t(std::clamp(std::nearbyint(v * kIntroFixed), -32768.0, 32767.0));
        put(&q, 2);
      }
    }
  }
  if (WriteFile(out_, file)) {
    REXLOG_INFO("nhllegacy: boot art: the intro's model, from its frames {}-{} as the game decoded "
                "them: arena off by {:.2f} {:.2f} {:.2f}; {} ({} bytes); the new logo shows from "
                "the next start",
                kHoldFirst, kHoldEnd - 1, bias[0], bias[1], bias[2], Utf8(out_), file.size());
  }
}

// --- running it ----------------------------------------------------------------------------------

std::mutex g_mutex;
std::condition_variable g_done;
bool g_running = false;
IntroRecorder g_intro;

void Build(rex::kernel::TitleRuntime& title, fs::path folder, std::vector<const ArtTexture*> todo,
           bool intro, bool prompts) {
  const Clock::time_point start = Clock::now();
  const fs::path dump = DumpFolder();
  int built = 0, failed = 0;
  if (!todo.empty()) {
    if (const std::optional<Plane<float>> old_alpha = OldLogoAlpha(title)) {
      for (const ArtTexture* r : todo) {
        (BuildTexture(title, *r, *old_alpha, folder / (Stem(r->resource) + ".xpr"), dump) ? built
                                                                                          : failed)++;
      }
    } else {
      REXLOG_WARN("nhllegacy: boot art: the main menu's old logo isn't the one expected; the "
                  "pictures it's on stay as the game has them");
      failed += int(todo.size());
    }
  }
  bool intro_ready = intro && g_intro.Prepare(title, folder / "intro-logo.bin");
  const Clock::time_point art_done = Clock::now();
  if (!todo.empty() || intro) {
    REXLOG_INFO("nhllegacy: boot art: {} pictures built from the disc{}{}; {:.0f} ms ({})", built,
                failed ? std::format(", {} not", failed) : std::string(),
                intro ? (intro_ready ? ", the intro's model is made the first time it plays"
                                     : ", the intro's can't be made")
                      : "",
                std::chrono::duration<double, std::milli>(art_done - start).count(),
                Utf8(folder));
  }
  if (prompts) {
    REXLOG_INFO("nhllegacy: boot art: {}", BuildPrompts(title, folder, dump));
  }
  std::lock_guard lock(g_mutex);
  g_running = false;
  g_done.notify_all();
}

}  // namespace

void StartBootArtBuild(rex::kernel::TitleRuntime& title) {
  if (!GetSettings().boot_art.Get() || !GetSettings().boot_art_build.Get()) return;
  const fs::path folder = BootArtFolderPath();
  if (folder.empty()) return;
  std::vector<const ArtTexture*> todo;
  for (const ArtTexture& r : kArtTextures) {
    std::error_code ec;
    if (!fs::exists(folder / (Stem(r.resource) + ".xpr"), ec)) todo.push_back(&r);
  }
  std::error_code ec;
  const bool intro = !fs::exists(folder / "intro-logo.bin", ec);
  // The two prompt files are built together.
  const bool prompts = !fs::exists(folder / "prompts-playstation.bin", ec) ||
                       !fs::exists(folder / "prompts-switch.bin", ec);
  if (todo.empty() && !intro && !prompts) return;
  {
    std::lock_guard lock(g_mutex);
    g_running = true;
  }
  std::thread([&title, folder, todo = std::move(todo), intro, prompts] {
    Build(title, folder, todo, intro, prompts);
  }).detach();
}

void WaitForBootArtBuild() {
  std::unique_lock lock(g_mutex);
  if (g_running && !g_done.wait_for(lock, std::chrono::seconds(60), [] { return !g_running; })) {
    REXLOG_WARN("nhllegacy: boot art: still building after 60 s; going on without it");
  }
}

bool IntroRecorderWants(u32 n, u32 width, u32 height) { return g_intro.Wants(n, width, height); }

void IntroRecorderAdd(u32 n, const motion::MutableFrame& image) { g_intro.Add(n, image); }

}  // namespace nhllegacy
