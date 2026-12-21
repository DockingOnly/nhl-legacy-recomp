// nhllegacy - the PlayStation and Switch prompts, built on the player's PC.
//
// The game draws Xbox 360 buttons. For a PlayStation or Switch pad, nhllegacy_prompts.cpp swaps
// the textures that show them for redrawn ones, from the boot-art folder's prompts-playstation.bin
// and prompts-switch.bin. Those are the game's own pictures with the buttons drawn again, so no
// release carries them: the game builds them here from the player's disc, the first time it
// starts without them, as scripts/button_prompts.py (with prompt_pictures.py and
// manual_prompts.py) builds them on a developer's PC with Python, numpy, Pillow and OpenCV:
//
// - the help bar's buttons (31 movies in boot.big): a face button's symbol or letter, the
//   shoulder buttons' and sticks' letters, Start, Back and the Guide button's symbol, drawn in
//   each button's own outline and colours (button_prompts.py's strokes);
// - the title's PRESS START in 7 languages: OPTIONS or +, in letters cut from the PS3 build's
//   own picture on the same disc, with the glow drawn again;
// - the controller on Select Teams and two more copies of it: the PS3 build's pad, or the Xbox
//   one drawn dark with light lines (a Pro Controller);
// - the practice rink's stick labels (an LZX-packed RenderWare file): L and R;
// - the Game Manual's controls pages (91 pages in 7 languages): every Xbox button icon, redrawn.
//
// What the game can't work out quickly or exactly on its own comes from scripts/prompt-recipe.py
// as numbers (nhllegacy_prompt_recipe.inc): where each picture is on the disc and its texels'
// hash, and the Game Manual's icons as manual_prompts.py finds them (OpenCV's connected
// components and a correlation against the game's own icons). The drawing is the scripts',
// ported to give the same pixels: Python's float sums and hypot, numpy's float32 arithmetic
// (its gray is OpenBLAS's fused multiply-adds), Pillow's bicubic, Lanczos and blur, OpenCV's
// area resize and erosion (nhllegacy_image.cpp). Each picture is checked by hash before use; one
// that doesn't match is left as the game has it.
//
// The entries are button_prompts.py's: the buttons, the other pictures, then the manual pages,
// each with the original texels' hash and header; a big texture keeps only its changed 16-byte
// chunks with the game's bytes beside them (sparse). Only the 4x4 blocks that change are encoded
// again (nhllegacy_image.cpp's DXT encoder, not Pillow's: the bytes differ from a Python build's,
// the pictures before encoding don't).

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <rex/kernel/title_runtime.h>
#include <rex/logging/log_category.h>

#include "nhllegacy_artbuild.h"
#include "nhllegacy_image.h"

namespace nhllegacy::artbuild {
namespace {

namespace fs = std::filesystem;
using image::Plane;
using image::Rgba;
using image::TexelFormat;
using Clock = std::chrono::steady_clock;

// --- the recipe (scripts/prompt-recipe.py) -----------------------------------------------------

// A texture of an APT movie on the disc: the movie's place in its archive, the file in it, and
// the hash of its texels.
struct PromptMovie {
  const char* name;
  const char* archive;
  const char* movie;
  const char* file;
  u32 offset;
  u32 size;
  u64 hash;
};

struct PromptTitle {
  PromptMovie movie;
  int start0, start1;  // START's upright columns; start1 -1: found on the picture (German)
};

struct PromptFile {
  const char* archive;
  const char* path;
  u32 offset;
  u32 size;
  u64 hash;
};

enum class ManualKind : u8 { kA, kB, kX, kY, kLb, kRb, kLt, kRt, kBack };

struct ManualIcon {
  ManualKind kind;
  int x, y, w, h;
  bool light;
  int seed_x, seed_y;
};

struct ManualPage {
  PromptMovie movie;
  int first, count;  // its icons in kManualIcons
};

struct ManualExemplar {
  ManualKind kind;
  const char* page;
  int x, y, w, h;
};

#include "nhllegacy_prompt_recipe.inc"

// --- checked by scripts/button_prompts.py check_cpp (in nhllegacy_prompts.cpp): keep in sync ----
constexpr char kPromptMagic[] = "NHLPRM01";
constexpr char kRawMagic[] = "RAWTEX01";
constexpr u32 kSparse = 0x80000000u;
constexpr size_t kSparseOver = 0x10000;
constexpr u32 kDxt1 = 0x12;
constexpr int kStyles = 2;
constexpr const char* kStyleNames[kStyles] = {"playstation", "switch"};

// --- Python's numbers ---------------------------------------------------------------------------

// sum() of floats (Python 3.12 on: Neumaier's compensated sum).
class PySum {
 public:
  void Add(double x) {
    const double t = s_ + x;
    c_ += std::fabs(s_) >= std::fabs(x) ? (s_ - t) + x : (x - t) + s_;
    s_ = t;
  }
  double Get() const { return c_ != 0.0 && std::isfinite(c_) ? s_ + c_ : s_; }

 private:
  double s_ = 0.0, c_ = 0.0;
};

// math.hypot(x, y) (mathmodule.c vector_norm: scaled, squared and summed losslessly, then one
// correction of the root).
double PyHypot(double x, double y) {
  x = std::fabs(x), y = std::fabs(y);
  const double max = std::max(x, y);
  if (std::isinf(max) || max == 0.0) return max;
  int e = 0;
  std::frexp(max, &e);
  const double scale = std::ldexp(1.0, -e);
  double csum = 1.0, frac1 = 0.0, frac2 = 0.0;
  for (double v : {x, y}) {
    v *= scale;
    const double hi = v * v, lo = std::fma(v, v, -hi);
    const double sum = csum + hi;
    frac2 += (csum - sum) + hi;
    csum = sum;
    frac1 += lo;
  }
  double h = std::sqrt(csum - 1.0 + (frac1 + frac2));
  const double hi = -h * h, lo = std::fma(-h, h, -hi);
  const double sum = csum + hi;
  frac2 += (csum - sum) + hi;
  csum = sum;
  frac1 += lo;
  h += (csum - 1.0 + (frac1 + frac2)) / (2.0 * h);
  return h / scale;
}

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;  // math.radians

// Through a pointer, so the compiler keeps the C runtime's cos and sin (Python's).
double (*const g_cos)(double) = std::cos;
double (*const g_sin)(double) = std::sin;

int FloorDiv(int a, int b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

// --- the game's textures ------------------------------------------------------------------------

u32 Be32At(std::span<const u8> d, size_t at) {
  return u32(d[at]) << 24 | u32(d[at + 1]) << 16 | u32(d[at + 2]) << 8 | d[at + 3];
}

float BeF32At(std::span<const u8> d, size_t at) {
  const u32 w = Be32At(d, at);
  float f;
  std::memcpy(&f, &w, 4);
  return f;
}

// One texture: its 0x60-byte header (XPR2, or RAWTEX01 for a texture outside APT), the game's
// texels, and the picture they make (button_prompts.py Texture, prompt_pictures.py RawTexture).
struct Tex {
  std::string name;
  std::vector<u8> data;  // header, then texels
  int width = 0, height = 0;
  TexelFormat format = TexelFormat::kDxt5;
  Rgba rgba;

  std::span<const u8> Header() const { return {data.data(), kHeaderSize}; }
  std::span<const u8> Texels() const {
    return std::span<const u8>(data).subspan(kHeaderSize);
  }
};

// A tiled DXT5 XPR2 (Texture asserts that much), decoded.
std::optional<Tex> XprTex(std::vector<u8> xpr) {
  const std::span<const u8> d(xpr);
  if (d.size() <= kHeaderSize || std::memcmp(d.data(), "XPR2", 4) != 0) return std::nullopt;
  const u32 header_size = Be32At(d, 4), count = Be32At(d, 12), offset = Be32At(d, 20);
  if (header_size + 12 != kHeaderSize || count != 1 || std::memcmp(d.data() + 16, "TX2D", 4) != 0 ||
      size_t(12) + offset + 0x28 > d.size()) {
    return std::nullopt;
  }
  const u32 d0 = Be32At(d, 12 + offset + 0x1C), d1 = Be32At(d, 12 + offset + 0x20);
  const u32 d2 = Be32At(d, 12 + offset + 0x24);
  if ((d1 & 0x3F) != 0x14 || ((d1 >> 6) & 3) != 1 || (d0 >> 31) != 1) return std::nullopt;
  Tex t;
  t.width = int(d2 & 0x1FFF) + 1;
  t.height = int((d2 >> 13) & 0x1FFF) + 1;
  if (t.width % 4 || t.height % 4) return std::nullopt;
  t.data = std::move(xpr);
  t.rgba = image::DecodeTexels(t.Texels(), t.width, t.height, TexelFormat::kDxt5);
  return t;
}

using Files = std::vector<std::pair<std::string, std::vector<u8>>>;

const std::vector<u8>* FileOf(const Files& files, std::string_view name) {
  for (const auto& [n, data] : files) {
    if (n == name) return &data;
  }
  return nullptr;
}

// The recipe's texture, if the disc has the one it was made from.
std::optional<Tex> RecipeTexture(rex::kernel::TitleRuntime& title, const PromptMovie& m,
                                 Files* files_out = nullptr) {
  const std::optional<std::vector<u8>> movie = ReadMovie(title, m.archive, m.offset, m.size);
  if (!movie) return std::nullopt;
  Files files = BigfFiles(*movie);
  const std::vector<u8>* xpr = FileOf(files, m.file);
  if (!xpr || xpr->size() <= kHeaderSize ||
      TexelHash(xpr->data() + kHeaderSize, xpr->size() - kHeaderSize) != m.hash) {
    return std::nullopt;
  }
  std::optional<Tex> tex = XprTex(*xpr);
  if (tex) tex->name = m.name;
  if (files_out) *files_out = std::move(files);
  return tex;
}

// --- the prompt files ---------------------------------------------------------------------------

void PutLe32(std::vector<u8>& out, u32 v) {
  for (int i = 0; i < 4; ++i) out.push_back(u8(v >> (8 * i)));
}

void PutLe64(std::vector<u8>& out, u64 v) {
  for (int i = 0; i < 8; ++i) out.push_back(u8(v >> (8 * i)));
}

class PromptFiles {
 public:
  explicit PromptFiles(fs::path dump) : dump_(std::move(dump)) {}

  // button_prompts.build's add(): one entry a style that has a picture for the texture.
  void Add(const Tex& tex, const std::optional<Rgba> (&pictures)[kStyles]) {
    const std::span<const u8> original = tex.Texels();
    const u64 hash = TexelHash(original.data(), original.size());
    const std::string key = std::string(tex.Header().begin(), tex.Header().end()) +
                            std::string(reinterpret_cast<const char*>(&hash), 8);
    if (!seen_.insert(key).second) {
      REXLOG_WARN("nhllegacy: prompts: {} is the same texture as another one; left out", tex.name);
      return;
    }
    for (int s = 0; s < kStyles; ++s) {
      if (!pictures[s]) continue;
      if (!dump_.empty()) {
        std::string stem = std::string("prompt-") + kStyleNames[s] + "-" + tex.name;
        std::replace(stem.begin(), stem.end(), ' ', '-');
        Dump(dump_, stem, *pictures[s]);
      }
      const std::vector<u8> texels =
          image::EncodeChangedBlocks(*pictures[s], tex.rgba, tex.format, original);
      std::vector<u8>& out = body_[s];
      if (texels.size() > kSparseOver) {
        std::vector<u32> changed;
        for (size_t i = 0; i + 16 <= texels.size(); i += 16) {
          if (std::memcmp(texels.data() + i, original.data() + i, 16) != 0) changed.push_back(u32(i));
        }
        PutLe32(out, kSparse | u32(texels.size()));
        PutLe64(out, hash);
        out.insert(out.end(), tex.Header().begin(), tex.Header().end());
        PutLe64(out, TexelHash(texels.data(), texels.size()));
        PutLe32(out, u32(changed.size()));
        for (const u32 at : changed) {
          PutLe32(out, at);
          out.insert(out.end(), original.begin() + at, original.begin() + at + 16);
          out.insert(out.end(), texels.begin() + at, texels.begin() + at + 16);
        }
      } else {
        PutLe32(out, u32(texels.size()));
        PutLe64(out, hash);
        out.insert(out.end(), tex.Header().begin(), tex.Header().end());
        out.insert(out.end(), texels.begin(), texels.end());
      }
      ++count_[s];
    }
  }

  bool Write(const fs::path& folder) const {
    bool ok = true;
    for (int s = 0; s < kStyles; ++s) {
      std::vector<u8> head(kPromptMagic, kPromptMagic + sizeof(kPromptMagic) - 1);
      PutLe32(head, count_[s]);
      ok &= WriteFile(folder / (std::string("prompts-") + kStyleNames[s] + ".bin"), head, body_[s]);
    }
    return ok;
  }

  u32 Count(int style) const { return count_[style]; }

 private:
  fs::path dump_;
  std::set<std::string> seen_;
  std::vector<u8> body_[kStyles];
  u32 count_[kStyles] = {};
};

// --- drawing (button_prompts.py: signed distances in movie units, sampled 4x4 a texel) ---------

struct Pt {
  double x, y;
};
using Line = std::vector<Pt>;

double SegDist(double px, double py, double ax, double ay, double bx, double by) {
  const double dx = bx - ax, dy = by - ay;
  double den = dx * dx + dy * dy;
  if (den == 0.0) den = 1.0;
  const double q = ((px - ax) * dx + (py - ay) * dy) / den;
  const double m = q < 1.0 ? q : 1.0;
  const double t = m > 0.0 ? m : 0.0;
  return PyHypot(px - ax - t * dx, py - ay - t * dy);
}

double PolylineDist(double px, double py, const Line& pts) {
  double best = std::numeric_limits<double>::infinity();
  for (size_t i = 0; i + 1 < pts.size(); ++i) {
    best = std::min(best, SegDist(px, py, pts[i].x, pts[i].y, pts[i + 1].x, pts[i + 1].y));
  }
  return best;
}

double StrokesDist(double px, double py, const std::vector<Line>& strokes) {
  double best = std::numeric_limits<double>::infinity();
  for (const Line& s : strokes) best = std::min(best, PolylineDist(px, py, s));
  return best;
}

Line Arc(double cx, double cy, double r, int a0, int a1, int n = 10) {
  Line out;
  for (int k = 0; k <= n; ++k) {
    const double a = (a0 + double((a1 - a0) * k) / n) * kDegToRad;
    out.push_back({cx + r * g_cos(a), cy + r * g_sin(a)});
  }
  return out;
}

void Append(Line& a, const Line& b) { a.insert(a.end(), b.begin(), b.end()); }

// The stroke font, y down, cap height 1: advance and polylines.
struct Glyph {
  double advance;
  std::vector<Line> lines;
};

std::optional<Glyph> FontGlyph(char ch) {
  switch (ch) {
    case 'L':
      return Glyph{0.52, {{{0, 0}, {0, 1}, {0.52, 1}}}};
    case 'R': {
      Line a = {{0, 1}, {0, 0}, {0.32, 0}};
      Append(a, Arc(0.32, 0.25, 0.25, -90, 90));
      a.push_back({0, 0.5});
      return Glyph{0.60, {a, {{0.30, 0.5}, {0.60, 1}}}};
    }
    case 'Z':
      return Glyph{0.56, {{{0, 0}, {0.56, 0}, {0, 1}, {0.56, 1}}}};
    case 'A':
      return Glyph{0.76, {{{0, 1}, {0.38, 0}, {0.76, 1}}, {{0.17, 0.58}, {0.59, 0.58}}}};
    case 'B': {
      Line a = {{0, 1}, {0, 0}, {0.30, 0}};
      Append(a, Arc(0.30, 0.24, 0.24, -90, 90));
      a.push_back({0, 0.48});
      Line b = {{0.30, 0.48}};
      Append(b, Arc(0.32, 0.74, 0.26, -90, 90));
      b.push_back({0, 1});
      return Glyph{0.60, {a, b}};
    }
    case 'X':
      return Glyph{0.62, {{{0, 0}, {0.62, 1}}, {{0.62, 0}, {0, 1}}}};
    case 'Y':
      return Glyph{0.64, {{{0, 0}, {0.32, 0.5}, {0.64, 0}}, {{0.32, 0.5}, {0.32, 1}}}};
    case '1':
      return Glyph{0.36, {{{0, 0.22}, {0.30, 0}, {0.30, 1}}}};
    case '2': {
      Line a = Arc(0.29, 0.28, 0.28, -165, 30);
      a.push_back({0, 1});
      a.push_back({0.58, 1});
      return Glyph{0.58, {a}};
    }
    case '3':
      return Glyph{0.56, {Arc(0.28, 0.26, 0.26, -160, 90), Arc(0.28, 0.75, 0.25, -90, 160)}};
  }
  return std::nullopt;
}

// text_strokes: the strokes of `text` centred on (cx, cy), and the stroke radius.
std::pair<std::vector<Line>, double> TextStrokes(std::string_view text, double height, double cx,
                                                 double cy, double r = 0.12) {
  const double gap = 0.18 + 2 * r;
  PySum advances;
  for (char ch : text) advances.Add(FontGlyph(ch)->advance);
  const double width = advances.Get() + gap * double(int(text.size()) - 1);
  const double s = height / (1 + 2 * r);
  double x = cx - width * s / 2;
  std::vector<Line> out;
  for (char ch : text) {
    const Glyph g = *FontGlyph(ch);
    for (const Line& line : g.lines) {
      Line l;
      for (const Pt& p : line) l.push_back({x + p.x * s, cy + (p.y - 0.5) * s});
      out.push_back(std::move(l));
    }
    x += (g.advance + gap) * s;
  }
  return {std::move(out), r * s};
}

using Sdf = std::function<double(double, double)>;

double Coverage(const Sdf& sdf, double x, double y) {
  int n = 0;
  for (int j = 0; j < 4; ++j) {
    for (int i = 0; i < 4; ++i) {
      if (sdf(x + (i - 1.5) / 4, y + (j - 1.5) / 4) <= 0) ++n;
    }
  }
  return n / 16.0;
}

Sdf SymbolSdf(std::string_view kind, double cx, double cy, double r) {
  const double w = 0.12 * r;
  if (kind == "cross") {
    const double s = 0.40 * r;
    return [=](double x, double y) {
      return std::min(SegDist(x, y, cx - s, cy - s, cx + s, cy + s),
                      SegDist(x, y, cx - s, cy + s, cx + s, cy - s)) -
             w;
    };
  }
  if (kind == "circle") {
    return [=](double x, double y) { return std::fabs(PyHypot(x - cx, y - cy) - 0.42 * r) - w; };
  }
  if (kind == "square") {
    const double s = 0.38 * r;
    const Line pts = {{cx - s, cy - s}, {cx + s, cy - s}, {cx + s, cy + s}, {cx - s, cy + s},
                      {cx - s, cy - s}};
    return [=](double x, double y) { return PolylineDist(x, y, pts) - w; };
  }
  if (kind == "triangle") {
    const double s = 0.50 * r;
    Line pts;
    for (int a : {-90, 30, 150, -90}) {
      pts.push_back({cx + s * g_cos(a * kDegToRad), cy + 0.06 * r + s * g_sin(a * kDegToRad)});
    }
    return [=](double x, double y) { return PolylineDist(x, y, pts) - w; };
  }
  const auto text = TextStrokes(kind, 1.0 * r, cx, cy, 0.13);
  return [text](double x, double y) { return StrokesDist(x, y, text.first) - text.second; };
}

using Color = std::array<int, 3>;

Color Blend(const Color& dst, const Color& color, double alpha) {
  Color out;
  for (int c = 0; c < 3; ++c) out[c] = int(std::nearbyint(dst[c] + (color[c] - dst[c]) * alpha));
  return out;
}

double Lum(const u8* p) { return 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2]; }

double Clamp01(double v) {
  const double m = v < 1.0 ? v : 1.0;
  return m > 0.0 ? m : 0.0;
}

// --- the help bar's buttons (button_prompts.py) ------------------------------------------------

constexpr Color kDisc = {34, 34, 38}, kRim = {205, 205, 210}, kLetterColor = {236, 236, 240};

Color SymbolColor(std::string_view kind) {
  if (kind == "cross") return {124, 178, 232};
  if (kind == "circle") return {255, 102, 102};
  if (kind == "square") return {216, 138, 201};
  if (kind == "triangle") return {64, 226, 160};
  return kLetterColor;
}

// A textured rectangle: texel = M * movie + t, M a signed permutation.
struct Shape {
  double a, b, c, d, tx, ty;
  double x0, x1, y0, y1;

  Pt Texel(double x, double y) const { return {a * x + c * y + tx, b * x + d * y + ty}; }
  Pt Movie(double u, double v) const {
    const double det = a * d - b * c;
    u -= tx, v -= ty;
    return {(d * u - c * v) / det, (a * v - b * u) / det};
  }
};

bool IsShape(const std::vector<u8>& data) {
  return data.size() == 0x120 && data[0] == 0 && data[1] == 0 && data[2] == 1 && data[3] == 0x20;
}

Shape ParseShape(std::span<const u8> d) {
  Shape s{};
  s.a = BeF32At(d, 0x40), s.b = BeF32At(d, 0x44), s.c = BeF32At(d, 0x48), s.d = BeF32At(d, 0x4C);
  s.tx = BeF32At(d, 0x50), s.ty = BeF32At(d, 0x54);
  for (int i = 0; i < 6; ++i) {
    const double x = BeF32At(d, 0x60 + 0x20 * i), y = BeF32At(d, 0x64 + 0x20 * i);
    s.x0 = i ? std::min(s.x0, x) : x, s.x1 = i ? std::max(s.x1, x) : x;
    s.y0 = i ? std::min(s.y0, y) : y, s.y1 = i ? std::max(s.y1, y) : y;
  }
  return s;
}

struct TexelAt {
  int u, v;
  double x, y;  // the texel's centre in the movie
};

std::vector<TexelAt> ShapeTexels(const Shape& shape, int width, int height) {
  double umin = 0, umax = 0, vmin = 0, vmax = 0;
  int n = 0;
  for (double x : {shape.x0, shape.x1}) {
    for (double y : {shape.y0, shape.y1}) {
      const Pt c = shape.Texel(x, y);
      umin = n ? std::min(umin, c.x) : c.x, umax = n ? std::max(umax, c.x) : c.x;
      vmin = n ? std::min(vmin, c.y) : c.y, vmax = n ? std::max(vmax, c.y) : c.y;
      ++n;
    }
  }
  const int u0 = int(umin), u1 = int(std::ceil(umax)), v0 = int(vmin), v1 = int(std::ceil(vmax));
  std::vector<TexelAt> out;
  for (int v = std::max(v0, 0); v < std::min(v1, height); ++v) {
    for (int u = std::max(u0, 0); u < std::min(u1, width); ++u) {
      const Pt m = shape.Movie(u + 0.5, v + 0.5);
      out.push_back({u, v, m.x, m.y});
    }
  }
  return out;
}

void Put(Rgba& rgba, int u, int v, const Color& color, u8 a) {
  u8* p = rgba.At(u, v);
  p[0] = u8(color[0]), p[1] = u8(color[1]), p[2] = u8(color[2]), p[3] = a;
}

// A dark disc in the button's outline, the symbol or letter `kind` on it.
bool RedrawFace(Rgba& rgba, const Shape& shape, std::string_view kind) {
  const std::vector<TexelAt> texels = ShapeTexels(shape, rgba.width, rgba.height);
  std::vector<u8> alpha(texels.size());
  long long area_sum = 0;
  PySum sx, sy;
  for (size_t i = 0; i < texels.size(); ++i) {
    alpha[i] = rgba.At(texels[i].u, texels[i].v)[3];
    if (!alpha[i]) continue;
    area_sum += alpha[i];
    sx.Add(texels[i].x * alpha[i]);
    sy.Add(texels[i].y * alpha[i]);
  }
  if (!area_sum) return false;
  const double area = double(area_sum) / 255;
  const double cx = sx.Get() / (area * 255), cy = sy.Get() / (area * 255);
  const double r = std::sqrt(area / kPi);
  const Sdf sym = SymbolSdf(kind, cx, cy, r);
  const Color mark = SymbolColor(kind);
  for (size_t i = 0; i < texels.size(); ++i) {
    if (!alpha[i]) continue;
    const TexelAt& t = texels[i];
    Color color = Blend(kDisc, kRim, Clamp01(PyHypot(t.x - cx, t.y - cy) - (r - 2.2)));
    color = Blend(color, mark, Coverage(sym, t.x, t.y));
    Put(rgba, t.u, t.v, color, alpha[i]);
  }
  return true;
}

// body_and_mark: the shape's texels keyed by movie cell (a dict: first place, last value).
struct Cell {
  int kx, ky;
  int u, v;
  double x, y;
  u8 alpha;
};

struct BodyAndMark {
  std::vector<Cell> cells;
  std::map<std::pair<int, int>, size_t> index;
  std::set<size_t> interior;
  std::vector<size_t> body, mark;

  u8 AlphaAt(int kx, int ky) const {
    const auto it = index.find({kx, ky});
    return it == index.end() ? 0 : cells[it->second].alpha;
  }
};

std::optional<BodyAndMark> SplitBodyAndMark(const Rgba& rgba, const std::vector<TexelAt>& texels) {
  BodyAndMark bm;
  for (const TexelAt& t : texels) {
    const std::pair<int, int> key = {int(std::floor(t.x)), int(std::floor(t.y))};
    const auto [it, added] = bm.index.emplace(key, bm.cells.size());
    if (added) {
      bm.cells.push_back({key.first, key.second, t.u, t.v, t.x, t.y, 0});
    } else {
      Cell& c = bm.cells[it->second];
      c.u = t.u, c.v = t.v, c.x = t.x, c.y = t.y;
    }
  }
  for (Cell& c : bm.cells) c.alpha = rgba.At(c.u, c.v)[3];
  std::vector<size_t> opaque;
  for (size_t i = 0; i < bm.cells.size(); ++i) {
    if (bm.cells[i].alpha >= 250) opaque.push_back(i);
  }
  if (opaque.empty()) return std::nullopt;
  std::vector<double> lums(bm.cells.size());
  double lo = 0, hi = 0;
  for (size_t n = 0; n < opaque.size(); ++n) {
    const Cell& c = bm.cells[opaque[n]];
    bool inside = true;
    for (int i = -1; i <= 1; ++i) {
      for (int j = -1; j <= 1; ++j) inside &= bm.AlphaAt(c.kx + i, c.ky + j) >= 250;
    }
    if (inside) bm.interior.insert(opaque[n]);
    const double l = lums[opaque[n]] = Lum(rgba.At(c.u, c.v));
    lo = n ? std::min(lo, l) : l, hi = n ? std::max(hi, l) : l;
  }
  const double mid = (lo + hi) / 2;
  std::vector<size_t> light, dark;
  for (size_t i : opaque) (lums[i] >= mid ? light : dark).push_back(i);
  if (light.size() >= dark.size()) {
    bm.body = std::move(light), bm.mark = std::move(dark);
  } else {
    bm.body = std::move(dark), bm.mark = std::move(light);
  }
  return bm;
}

std::optional<Color> MeanColor(const Rgba& rgba, const BodyAndMark& bm,
                               const std::vector<size_t>& keys) {
  if (keys.empty()) return std::nullopt;
  Color out;
  for (int c = 0; c < 3; ++c) {
    long long sum = 0;
    for (size_t k : keys) sum += rgba.At(bm.cells[k].u, bm.cells[k].v)[c];
    out[c] = int(std::nearbyint(double(sum) / double(keys.size())));
  }
  return out;
}

// The shape's letters (LB, RT, LS, ...) replaced with `text`, in the letters' place and colours.
bool RedrawLettered(Rgba& rgba, const Shape& shape, std::string_view text) {
  std::optional<BodyAndMark> bm = SplitBodyAndMark(rgba, ShapeTexels(shape, rgba.width, rgba.height));
  if (!bm) return false;
  std::vector<size_t> letters;
  for (size_t k : bm->mark) {
    if (bm->interior.count(k)) letters.push_back(k);
  }
  const std::optional<Color> body_color = MeanColor(rgba, *bm, bm->body);
  const std::optional<Color> text_color = MeanColor(rgba, *bm, letters);
  if (!body_color || !text_color) return false;
  int tx0 = 0, tx1 = 0, ty0 = 0, ty1 = 0;
  double xmin = 0, xmax = 0, ymin = 0, ymax = 0;
  for (size_t n = 0; n < letters.size(); ++n) {
    const Cell& c = bm->cells[letters[n]];
    tx0 = n ? std::min(tx0, c.kx) : c.kx, tx1 = n ? std::max(tx1, c.kx + 1) : c.kx + 1;
    ty0 = n ? std::min(ty0, c.ky) : c.ky, ty1 = n ? std::max(ty1, c.ky + 1) : c.ky + 1;
    xmin = n ? std::min(xmin, c.x) : c.x, xmax = n ? std::max(xmax, c.x) : c.x;
    ymin = n ? std::min(ymin, c.y) : c.y, ymax = n ? std::max(ymax, c.y) : c.y;
  }
  const auto strokes = TextStrokes(text, ymax - ymin + 1, (xmin + xmax) / 2, (ymin + ymax) / 2);
  const Sdf sdf = [&](double x, double y) { return StrokesDist(x, y, strokes.first) - strokes.second; };
  for (const Cell& c : bm->cells) {
    if (!c.alpha || !(tx0 - 1 <= c.kx && c.kx < tx1 + 1 && ty0 - 1 <= c.ky && c.ky < ty1 + 1)) {
      continue;
    }
    Put(rgba, c.u, c.v, Blend(*body_color, *text_color, Coverage(sdf, c.x, c.y)), c.alpha);
  }
  return true;
}

// symbol_strokes: a round button's symbol, and the stroke radius.
std::pair<std::vector<Line>, double> SymbolStrokes(std::string_view kind, double cx, double cy,
                                                   double r) {
  if (kind == "options") {
    std::vector<Line> out;
    for (double k : {-0.30, 0.0, 0.30}) out.push_back({{cx - 0.42 * r, cy + k * r}, {cx + 0.42 * r, cy + k * r}});
    return {out, 0.08 * r};
  }
  if (kind == "create") {
    const double ox = cx - 0.36 * r, oy = cy + 0.36 * r;
    std::vector<Line> out;
    for (int a : {-90, -45, 0}) {
      const double c = g_cos(a * kDegToRad), s = g_sin(a * kDegToRad);
      out.push_back({{ox + 0.36 * r * c, oy + 0.36 * r * s}, {ox + 0.88 * r * c, oy + 0.88 * r * s}});
    }
    return {out, 0.08 * r};
  }
  if (kind == "plus") {
    return {{{{cx - 0.48 * r, cy}, {cx + 0.48 * r, cy}}, {{cx, cy - 0.48 * r}, {cx, cy + 0.48 * r}}},
            0.11 * r};
  }
  if (kind == "minus") return {{{{cx - 0.48 * r, cy}, {cx + 0.48 * r, cy}}}, 0.11 * r};
  return {{{{cx - 0.52 * r, cy + 0.02 * r}, {cx, cy - 0.50 * r}, {cx + 0.52 * r, cy + 0.02 * r}},
           {{cx - 0.34 * r, cy - 0.12 * r},
            {cx - 0.34 * r, cy + 0.44 * r},
            {cx + 0.34 * r, cy + 0.44 * r},
            {cx + 0.34 * r, cy - 0.12 * r}}},
          0.08 * r};
}

// A round button's symbol redrawn in the colours it had, keeping a rim of `rim` movie units.
bool RedrawSymbol(Rgba& rgba, const Shape& shape, std::string_view kind, double rim) {
  std::optional<BodyAndMark> bm = SplitBodyAndMark(rgba, ShapeTexels(shape, rgba.width, rgba.height));
  if (!bm) return false;
  const std::optional<Color> body_color = MeanColor(rgba, *bm, bm->body);
  const std::optional<Color> mark_color = MeanColor(rgba, *bm, bm->mark);
  if (!body_color || !mark_color) return false;
  double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
  int n = 0;
  for (const Cell& c : bm->cells) {
    if (c.alpha < 128) continue;
    x0 = n ? std::min(x0, c.x) : c.x, x1 = n ? std::max(x1, c.x) : c.x;
    y0 = n ? std::min(y0, c.y) : c.y, y1 = n ? std::max(y1, c.y) : c.y;
    ++n;
  }
  if (!n) return false;
  const double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
  const double r = (x1 - x0 + y1 - y0) / 4 + 0.5;
  const auto strokes = SymbolStrokes(kind, cx, cy, r);
  const Sdf sdf = [&](double x, double y) { return StrokesDist(x, y, strokes.first) - strokes.second; };
  for (const Cell& c : bm->cells) {
    if (!c.alpha || PyHypot(c.x - cx, c.y - cy) > r - rim - 0.5) continue;
    Put(rgba, c.u, c.v, Blend(*body_color, *mark_color, Coverage(sdf, c.x, c.y)), c.alpha);
  }
  return true;
}

// FACE, LETTERED and SYMBOL: what each pad's button shows (nullptr: the Switch keeps the Xbox
// glyph).
struct ButtonStyle {
  enum Kind { kFace, kLettered, kSymbol } kind;
  const char* style[kStyles];
  double rim;
};

std::optional<ButtonStyle> StyleOf(std::string_view button) {
  using B = ButtonStyle;
  if (button == "a") return B{B::kFace, {"cross", "B"}, 0};
  if (button == "b") return B{B::kFace, {"circle", "A"}, 0};
  if (button == "x") return B{B::kFace, {"square", "Y"}, 0};
  if (button == "y") return B{B::kFace, {"triangle", "X"}, 0};
  if (button == "lb") return B{B::kLettered, {"L1", "L"}, 0};
  if (button == "rb") return B{B::kLettered, {"R1", "R"}, 0};
  if (button == "lt") return B{B::kLettered, {"L2", "ZL"}, 0};
  if (button == "rt") return B{B::kLettered, {"R2", "ZR"}, 0};
  if (button == "l3") return B{B::kLettered, {"L3", nullptr}, 0};
  if (button == "r3") return B{B::kLettered, {"R3", nullptr}, 0};
  if (button.starts_with("las")) return B{B::kLettered, {"L", nullptr}, 0};
  if (button.starts_with("ras")) return B{B::kLettered, {"R", nullptr}, 0};
  if (button == "start") return B{B::kSymbol, {"options", "plus"}, 1.5};
  if (button == "select") return B{B::kSymbol, {"create", "minus"}, 2.0};
  if (button == "hud") return B{B::kSymbol, {"home", "home"}, 0.0};
  return std::nullopt;
}

enum class Drawn { kOk, kKeep, kFailed };

// redraw(): the texture's picture with the glyph redrawn for a style.
Drawn RedrawButton(const Tex& tex, const std::vector<Shape>& shapes, const ButtonStyle& b,
                   int style, Rgba& out) {
  out = tex.rgba;
  for (const Shape& shape : shapes) {
    const char* what = b.style[style];
    if (!what) return Drawn::kKeep;
    bool ok = false;
    switch (b.kind) {
      case ButtonStyle::kFace: ok = RedrawFace(out, shape, what); break;
      case ButtonStyle::kSymbol: ok = RedrawSymbol(out, shape, what, b.rim); break;
      case ButtonStyle::kLettered: ok = RedrawLettered(out, shape, what); break;
    }
    if (!ok) return Drawn::kFailed;
  }
  return Drawn::kOk;
}

int AddButtons(rex::kernel::TitleRuntime& title, PromptFiles& files, std::string& failed) {
  int added = 0;
  for (const PromptMovie& m : kButtonMovies) {
    Files movie;
    const std::optional<Tex> tex = RecipeTexture(title, m, &movie);
    const std::optional<ButtonStyle> style = StyleOf(m.name);
    std::vector<Shape> shapes;
    if (tex && style) {
      // Shape file n draws the texture in file n - 1.
      const std::string want = m.file;
      for (const auto& [name, data] : movie) {
        if (name.empty() || !std::all_of(name.begin(), name.end(), [](char c) { return c >= '0' && c <= '9'; }) ||
            !IsShape(data) || std::to_string(std::stoll(name) - 1) != want) {
          continue;
        }
        shapes.push_back(ParseShape(data));
      }
    }
    std::optional<Rgba> pictures[kStyles];
    bool ok = tex && style && !shapes.empty();
    for (int s = 0; ok && s < kStyles; ++s) {
      Rgba out;
      const Drawn d = RedrawButton(*tex, shapes, *style, s, out);
      if (d == Drawn::kFailed) ok = false;
      if (d == Drawn::kOk) pictures[s] = std::move(out);
    }
    if (!ok) {
      failed += std::string(failed.empty() ? "" : ", ") + m.name;
      continue;
    }
    files.Add(*tex, pictures);
    ++added;
  }
  return added;
}

// --- the title's PRESS START (prompt_pictures.py) ----------------------------------------------

constexpr double kSlant = 0.21, kSlantY = 25.0;
constexpr float kFaceAlpha = 64;
constexpr int kGap = 3, kSpace = 10;

struct Span {
  int c0, c1;
};

Span SourceLetter(char ch) {
  switch (ch) {
    case 'P': return {36, 54};
    case 'E': return {78, 95};
    case 'S': return {96, 114};
    case 'T': return {284, 302};
    case 'O': return {322, 339};
    case 'N': return {343, 362};
  }
  return {0, 0};
}

// A picture as numpy's float32 array of it.
struct FImage {
  int w = 0, h = 0;
  std::vector<float> v;

  FImage() = default;
  FImage(int width, int height) : w(width), h(height), v(size_t(width) * height * 4, 0.f) {}
  explicit FImage(const Rgba& r) : FImage(r.width, r.height) {
    for (size_t i = 0; i < r.px.size(); ++i) v[i] = r.px[i];
  }
  float* At(int x, int y) { return v.data() + (size_t(y) * w + x) * 4; }
  const float* At(int x, int y) const { return v.data() + (size_t(y) * w + x) * 4; }
};

int Upright(int x, int y) { return int(std::floor(x + kSlant * (y - kSlantY))); }

float Mean3(const float* p) { return ((p[0] + p[1]) + p[2]) / 3.0f; }

bool Bright(const float* p) { return p[3] > 230 && Mean3(p) > 90; }

// runs(): the bright faces' runs of upright columns, left to right.
std::optional<std::vector<Span>> Runs(const FImage& a) {
  std::vector<int> cols;
  for (int y = 0; y < a.h; ++y) {
    for (int x = 0; x < a.w; ++x) {
      if (Bright(a.At(x, y))) cols.push_back(Upright(x, y));
    }
  }
  if (cols.empty()) return std::nullopt;
  const int n = *std::max_element(cols.begin(), cols.end()) + 2;
  std::vector<bool> present(size_t(n), false);
  for (int c : cols) {
    const int i = c < 0 ? c + n : c;
    if (i < 0) return std::nullopt;
    present[i] = true;
  }
  std::vector<Span> out;
  for (int x = 0; x < n; ++x) {
    if (!present[x]) continue;
    const int s = x;
    while (x < n && present[x]) ++x;
    out.push_back({s, x});
  }
  return out;
}

FImage Faces(const FImage& a, int c0, int c1, int r0 = 0, int r1 = std::numeric_limits<int>::max()) {
  FImage out(a.w, a.h);
  for (int y = std::max(r0, 0); y < std::min(r1, a.h); ++y) {
    for (int x = 0; x < a.w; ++x) {
      const int col = Upright(x, y);
      if (a.At(x, y)[3] >= kFaceAlpha && col >= c0 && col < c1) std::memcpy(out.At(x, y), a.At(x, y), 16);
    }
  }
  return out;
}

FImage Shift(const FImage& a, int dx, int dy = 0) {
  FImage out(a.w, a.h);
  for (int y = 0; y < a.h; ++y) {
    for (int x = 0; x < a.w; ++x) {
      const int nx = x + dx, ny = y + dy;
      if (nx >= 0 && nx < a.w && ny >= 0 && ny < a.h) std::memcpy(out.At(nx, ny), a.At(x, y), 16);
    }
  }
  return out;
}

// src's texels where it has any, dst's elsewhere; where both, the brighter one.
FImage Union(const FImage& dst, const FImage& src) {
  FImage out = dst;
  for (int y = 0; y < dst.h; ++y) {
    for (int x = 0; x < dst.w; ++x) {
      const float* s = src.At(x, y);
      const float* d = dst.At(x, y);
      if (s[3] > 0 && (d[3] == 0 || Mean3(s) * s[3] > Mean3(d) * d[3])) std::memcpy(out.At(x, y), s, 16);
    }
  }
  return out;
}

std::optional<Span> Extent(const FImage& a) {
  std::optional<Span> e;
  for (int y = 0; y < a.h; ++y) {
    for (int x = 0; x < a.w; ++x) {
      if (a.At(x, y)[3] <= 0) continue;
      const int c = Upright(x, y);
      e = e ? Span{std::min(e->c0, c), std::max(e->c1, c + 1)} : Span{c, c + 1};
    }
  }
  return e;
}

// The bright face's top and bottom row in upright columns [c0, c1).
std::optional<Span> Cap(const FImage& a, int c0, int c1) {
  std::optional<Span> rows;
  for (int y = 0; y < a.h; ++y) {
    for (int x = 0; x < a.w; ++x) {
      const int c = Upright(x, y);
      if (Bright(a.At(x, y)) && c >= c0 && c < c1) {
        rows = rows ? Span{rows->c0, y} : Span{y, y};
        break;
      }
    }
  }
  return rows;
}

// A T's stem: the upright columns its bright face covers below the crossbar.
std::optional<Span> Stem(const FImage& a, int c0, int c1) {
  const std::optional<Span> rows = Cap(a, c0, c1);
  if (!rows) return std::nullopt;
  const int from = rows->c0 + (rows->c1 - rows->c0) * 2 / 3;
  std::optional<Span> cols;
  for (int y = from; y < a.h; ++y) {
    for (int x = 0; x < a.w; ++x) {
      const int c = Upright(x, y);
      if (Bright(a.At(x, y)) && c >= c0 && c < c1) {
        cols = cols ? Span{std::min(cols->c0, c), std::max(cols->c1, c + 1)} : Span{c, c + 1};
      }
    }
  }
  return cols;
}

int FirstAtColumn(int y, int col, int w) {
  for (int x = 0; x < w; ++x) {
    if (Upright(x, y) == col) return x;
  }
  return -1;
}

// I: T's stem the whole height; where the crossbar was, the stem's sides get the lower stem's edge.
std::optional<std::pair<FImage, Span>> LetterI(const FImage& src) {
  const Span t = SourceLetter('T');
  const std::optional<Span> s = Stem(src, t.c0, t.c1);
  if (!s) return std::nullopt;
  FImage out = Faces(src, s->c0 - 1, s->c1 + 1);
  std::vector<int> rows;
  for (int y = 0; y < out.h; ++y) {
    for (int x = 0; x < out.w; ++x) {
      if (out.At(x, y)[3] > 0) {
        rows.push_back(y);
        break;
      }
    }
  }
  if (rows.empty()) return std::nullopt;
  const int ref = rows.back() - 3;
  if (ref < 0) return std::nullopt;
  for (int y : rows) {
    for (int side : {s->c0 - 1, s->c1}) {
      const int x = FirstAtColumn(y, side, src.w), xr = FirstAtColumn(ref, side, src.w);
      if (x >= 0 && xr >= 0) std::memcpy(out.At(x, y), src.At(xr, ref), 16);
    }
  }
  return std::pair{std::move(out), *s};
}

// E's middle arm, right of its stem, with its edge: (texels, first and end upright column).
std::optional<std::pair<FImage, Span>> MiddleArm(const FImage& src) {
  const Span e = SourceLetter('E');
  auto f = [&](int x, int y) {
    const int c = Upright(x, y);
    return Bright(src.At(x, y)) && c >= e.c0 && c < e.c1;
  };
  std::vector<int> rows;
  for (int y = 0; y < src.h; ++y) {
    for (int x = 0; x < src.w; ++x) {
      if (f(x, y)) {
        rows.push_back(y);
        break;
      }
    }
  }
  if (rows.empty()) return std::nullopt;
  const double mid = (rows.front() + rows.back()) / 2.0;
  int a0 = std::numeric_limits<int>::min();
  for (int c = e.c0; c < e.c1; ++c) {
    bool all = true;
    for (int y : rows) {
      bool any = false;
      for (int x = 0; x < src.w && !any; ++x) any = f(x, y) && Upright(x, y) == c;
      all &= any;
    }
    if (all) a0 = c + 1;
  }
  if (a0 == std::numeric_limits<int>::min()) return std::nullopt;
  std::vector<int> arm_rows;
  for (int y : rows) {
    bool any = false;
    for (int x = 0; x < src.w && !any; ++x) any = f(x, y) && Upright(x, y) >= a0 + 2;
    if (any && std::fabs(y - mid) < 6) arm_rows.push_back(y);
  }
  if (arm_rows.empty()) return std::nullopt;
  const int r0 = arm_rows.front() - 1, r1 = arm_rows.back() + 2;
  if (r0 < 0) return std::nullopt;
  int arm_end = std::numeric_limits<int>::min();
  for (int y = r0; y < std::min(r1, src.h); ++y) {
    for (int x = 0; x < src.w; ++x) {
      if (f(x, y)) arm_end = std::max(arm_end, Upright(x, y) + 1);
    }
  }
  if (arm_end == std::numeric_limits<int>::min()) return std::nullopt;
  return std::pair{Faces(src, a0 - 2, arm_end + 2, r0, r1), Span{a0, arm_end + 2}};
}

// Mirrored left to right about an upright column, keeping the slant.
FImage Mirror(const FImage& a, double about) {
  FImage out(a.w, a.h);
  for (int y = 0; y < a.h; ++y) {
    const double off = kSlant * (y - kSlantY);
    for (int x = 0; x < a.w; ++x) {
      if (a.At(x, y)[3] == 0) continue;
      const double u = x + off;
      const int nx = int(std::nearbyint(2 * about - u - off));
      if (nx >= 0 && nx < a.w) std::memcpy(out.At(nx, y), a.At(x, y), 16);
    }
  }
  return out;
}

// text in the source's letters (faces only), its first face at upright column 0.
std::optional<FImage> Word(const FImage& src, std::string_view text) {
  FImage out(src.w, src.h);
  int x = 0;
  for (char ch : text) {
    if (ch == ' ') {
      x += kSpace;
      continue;
    }
    FImage g;
    Span c;
    if (ch == 'I') {
      auto i = LetterI(src);
      if (!i) return std::nullopt;
      g = std::move(i->first), c = i->second;
    } else if (ch == '+') {
      auto i = LetterI(src);
      auto arm = MiddleArm(src);
      if (!i || !arm) return std::nullopt;
      const FImage right = Shift(arm->first, i->second.c1 - arm->second.c0);
      const FImage left = Mirror(right, (i->second.c0 + i->second.c1) / 2.0);
      g = Union(Union(left, right), i->first);
      const std::optional<Span> e = Extent(g);
      if (!e) return std::nullopt;
      c = *e;
    } else {
      c = SourceLetter(ch);
      if (c.c1 == 0) return std::nullopt;
      g = Faces(src, c.c0 - 1, c.c1 + 1);
    }
    out = Union(out, Shift(g, x - c.c0));
    x += (c.c1 - c.c0) + kGap;
  }
  return out;
}

// The black glow under the faces, as the game's pictures have it.
FImage Glow(const FImage& face) {
  Plane<u8> m(face.w, face.h);
  for (int y = 0; y < face.h; ++y) {
    for (int x = 0; x < face.w; ++x) m.At(x, y) = face.At(x, y)[3] >= kFaceAlpha ? 255 : 0;
  }
  image::GaussianBlur(m, 2.0f);
  FImage g(face.w, face.h);
  for (int y = 0; y < face.h; ++y) {
    for (int x = 0; x < face.w; ++x) {
      const float b = float(m.At((x - 1 + face.w) % face.w, y)) / 255.0f;
      g.At(x, y)[3] = std::clamp(b * 90.0f, 0.0f, 255.0f);
    }
  }
  return g;
}

FImage Over(const FImage& top, const FImage& under) {
  FImage out(top.w, top.h);
  for (size_t i = 0; i < top.v.size(); i += 4) {
    const float ta = top.v[i + 3] / 255.0f, ua = under.v[i + 3] / 255.0f;
    const float a = ta + ua * (1 - ta);
    const float m = std::max(a, 1e-6f);
    for (int c = 0; c < 3; ++c) out.v[i + c] = (top.v[i + c] * ta + under.v[i + c] * ua * (1 - ta)) / m;
    out.v[i + 3] = a * 255;
  }
  return out;
}

// Pillow's Image.transform(AFFINE, BICUBIC) of an 'F' picture (Geometry.c: the first pass's
// terms in float, as the macro has them on float texels).
double CubicF(float v1, float v2, float v3, float v4, double d) {
  const double p1 = v2;
  const double p2 = float(-v1 + v3);
  const double p3 = float(2 * (v1 - v2) + v3 - v4);
  const double p4 = float(-v1 + v2 - v3 + v4);
  return p1 + d * (p2 + d * (p3 + d * p4));
}

double CubicD(double v1, double v2, double v3, double v4, double d) {
  const double p1 = v2, p2 = -v1 + v3, p3 = 2 * (v1 - v2) + v3 - v4, p4 = -v1 + v2 - v3 + v4;
  return p1 + d * (p2 + d * (p3 + d * p4));
}

Plane<float> TransformBicubic(const Plane<float>& in, const double c[6]) {
  const int w = in.width, h = in.height;
  Plane<float> out(w, h);
  auto xclip = [w](int x) { return x < 0 ? 0 : x < w ? x : w - 1; };
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      double xin = c[0] * (x + 0.5) + c[1] * (y + 0.5) + c[2];
      double yin = c[3] * (x + 0.5) + c[4] * (y + 0.5) + c[5];
      if (xin < 0.0 || xin >= w || yin < 0.0 || yin >= h) continue;
      xin -= 0.5, yin -= 0.5;
      int xi = int(std::floor(xin)), yi = int(std::floor(yin));
      const double dx = xin - xi, dy = yin - yi;
      --xi, --yi;
      const int x0 = xclip(xi), x1 = xclip(xi + 1), x2 = xclip(xi + 2), x3 = xclip(xi + 3);
      auto row = [&](int yy) {
        return CubicF(in.At(x0, yy), in.At(x1, yy), in.At(x2, yy), in.At(x3, yy), dx);
      };
      const double v1 = row(yi < 0 ? 0 : yi < h ? yi : h - 1);
      const double v2 = yi + 1 >= 0 && yi + 1 < h ? row(yi + 1) : v1;
      const double v3 = yi + 2 >= 0 && yi + 2 < h ? row(yi + 2) : v2;
      const double v4 = yi + 3 >= 0 && yi + 3 < h ? row(yi + 3) : v3;
      out.At(x, y) = float(CubicD(v1, v2, v3, v4, dy));
    }
  }
  return out;
}

// scale(): a scaled by r about the texel (ax, ay), premultiplied, same size.
FImage Scale(const FImage& a, double r, int ax, int ay) {
  if (std::fabs(r - 1) < 1e-3) return a;
  FImage pre = a;
  for (size_t i = 0; i < pre.v.size(); i += 4) {
    const float m = pre.v[i + 3] / 255.0f;
    for (int c = 0; c < 3; ++c) pre.v[i + c] *= m;
  }
  const double coeffs[6] = {1 / r, 0, ax - ax / r, 0, 1 / r, ay - ay / r};
  FImage out(a.w, a.h);
  for (int c = 0; c < 4; ++c) {
    Plane<float> ch(a.w, a.h);
    for (size_t i = 0; i < ch.v.size(); ++i) ch.v[i] = pre.v[i * 4 + c];
    const Plane<float> t = TransformBicubic(ch, coeffs);
    for (size_t i = 0; i < t.v.size(); ++i) out.v[i * 4 + c] = std::clamp(t.v[i], 0.0f, 255.0f);
  }
  for (size_t i = 0; i < out.v.size(); i += 4) {
    const float alpha = out.v[i + 3];
    for (int c = 0; c < 3; ++c) {
      out.v[i + c] = alpha > 0 ? out.v[i + c] * 255 / std::max(alpha, 1e-6f) : 0.0f;
    }
    if (alpha < 8) out.v[i + 3] = 0;
    for (int c = 0; c < 4; ++c) out.v[i + c] = std::clamp(out.v[i + c], 0.0f, 255.0f);
  }
  return out;
}

// start_span(): START's bright faces in the picture, and where the next face starts (-1: none).
std::optional<std::array<int, 3>> StartSpan(const FImage& a, int s0, int s1) {
  const std::optional<std::vector<Span>> r = Runs(a);
  if (!r || std::none_of(r->begin(), r->end(), [&](const Span& c) { return std::abs(c.c0 - s0) <= 1; })) {
    return std::nullopt;
  }
  if (s1 < 0) {
    // German START-TASTE: START ends where the first crossbar after R does (top rows only); the
    // hyphen is the next face below them.
    const std::optional<Span> cap = Cap(a, s0, s0 + 15);
    if (!cap || r->size() < 2) return std::nullopt;
    const int cap_top = cap->c0, r_end = (*r)[1].c1;
    std::set<int> cols;
    for (int y = cap_top; y < std::min(cap_top + 4, a.h); ++y) {
      for (int x = 0; x < a.w; ++x) {
        const int c = Upright(x, y);
        if (Bright(a.At(x, y)) && c >= r_end) cols.insert(c);
      }
    }
    if (cols.empty()) return std::nullopt;
    int end = *cols.rbegin();
    for (auto it = cols.begin(); std::next(it) != cols.end(); ++it) {
      if (*std::next(it) - *it > 1) {
        end = *it;
        break;
      }
    }
    s1 = end + 1;
    std::optional<int> next;
    for (int y = cap_top + 4; y < a.h; ++y) {
      for (int x = 0; x < a.w; ++x) {
        const int c = Upright(x, y);
        if (Bright(a.At(x, y)) && c >= s1) next = next ? std::min(*next, c) : c;
      }
    }
    if (!next) return std::nullopt;
    return std::array<int, 3>{s0, s1, *next};
  }
  if (std::none_of(r->begin(), r->end(), [&](const Span& c) { return std::abs(c.c1 - s1) <= 1; })) {
    return std::nullopt;
  }
  for (const Span& c : *r) {
    if (c.c0 >= s1) return std::array<int, 3>{s0, s1, c.c0};
  }
  return std::array<int, 3>{s0, s1, -1};
}

// title(): the language's picture with START replaced by text (faces moved, glow drawn again).
std::optional<Rgba> Title(const FImage& base, int start0, int start1, const FImage& src,
                          std::string_view text) {
  const std::optional<std::array<int, 3>> span = StartSpan(base, start0, start1);
  const std::optional<std::vector<Span>> runs = Runs(base);
  if (!span || !runs) return std::nullopt;
  const auto [s0, s1, nxt] = *span;
  std::optional<int> before;
  for (const Span& c : *runs) {
    if (c.c1 <= s0) before = c.c1;
  }
  const int cut0 = before ? FloorDiv(*before + s0, 2) : s0 - 3;
  const int cut1 = nxt >= 0 ? FloorDiv(s1 + nxt, 2) : s1 + 3;
  const FImage left = Faces(base, -999, cut0);
  FImage right = Faces(base, cut1, 9999);
  std::optional<FImage> word = Word(src, text);
  const std::optional<Span> cap = Cap(base, s0, s0 + 15);
  const Span ss = SourceLetter('S');
  const std::optional<Span> scap = Cap(src, ss.c0, ss.c1);
  if (!word || !cap || !scap || scap->c1 == scap->c0) return std::nullopt;
  const int top = cap->c0, bottom = cap->c1, stop = scap->c0, sbottom = scap->c1;
  const double r = double(bottom - top) / double(sbottom - stop);
  FImage w = Scale(Shift(*word, 0, bottom - sbottom), r, 0, bottom);
  const std::optional<Span> we = Extent(w);
  if (!we) return std::nullopt;
  w = Shift(w, s0 - we->c0);
  if (nxt >= 0) right = Shift(right, (s0 + (we->c1 - we->c0)) - s1);
  FImage line = Union(Union(left, w), right);
  const std::optional<Span> old = Extent(Faces(base, -999, 9999));
  const std::optional<Span> now = Extent(line);
  if (!old || !now) return std::nullopt;
  line = Shift(line, int(std::nearbyint(((old->c0 + old->c1) - (now->c0 + now->c1)) / 2.0)));
  const std::optional<Span> fit = Extent(line);
  if (!fit || fit->c0 < -kSlant * kSlantY) return std::nullopt;
  for (int y = 0; y < line.h; ++y) {
    for (int x = line.w - 4; x < line.w; ++x) {
      if (line.At(x, y)[3] != 0) return std::nullopt;  // the line no longer fits the picture
    }
  }
  const FImage img = Over(line, Glow(line));
  Rgba out(img.w, img.h);
  for (size_t i = 0; i < img.v.size(); ++i) {
    out.px[i] = u8(std::clamp(std::nearbyint(img.v[i]), 0.0f, 255.0f));
  }
  return out;
}

constexpr const char* kWords[kStyles] = {"OPTIONS", "+"};

int AddTitles(rex::kernel::TitleRuntime& title, PromptFiles& files, std::string& failed) {
  const std::optional<Tex> src_tex = RecipeTexture(title, kTitleSource);
  int added = 0;
  for (const PromptTitle& t : kTitles) {
    const std::optional<Tex> tex = src_tex ? RecipeTexture(title, t.movie) : std::nullopt;
    std::optional<Rgba> pictures[kStyles];
    bool ok = tex.has_value();
    if (ok) {
      const FImage base(tex->rgba), src(src_tex->rgba);
      for (int s = 0; s < kStyles && ok; ++s) {
        pictures[s] = Title(base, t.start0, t.start1, src, kWords[s]);
        ok = pictures[s].has_value();
      }
    }
    if (!ok) {
      failed += std::string(failed.empty() ? "" : ", ") + "title " + t.movie.name;
      continue;
    }
    Tex named = *tex;
    named.name = std::string("title ") + t.movie.name;
    files.Add(named, pictures);
    ++added;
  }
  return added;
}

// --- the controller picture ----------------------------------------------------------------------

constexpr int kPadW = 64, kPadH = 46, kPs3W = 71, kPs3H = 47;

std::optional<Rgba> PlayStationPad(const Tex& tex, const Rgba& ps3) {
  const int nh = int(std::nearbyint(double(kPs3H * kPadW) / kPs3W));
  Rgba pre(tex.width, tex.height);
  image::AlphaComposite(pre, image::ResizeLanczos(ps3, kPadW, nh), 0, FloorDiv(kPadH - nh, 2));
  return pre;
}

// A dark body with light lines: opaque dark texels are the lines and buttons; the rest is body.
Rgba SwitchPad(const Tex& tex) {
  Rgba out = tex.rgba;
  for (size_t i = 0; i < out.px.size(); i += 4) {
    const float r = tex.rgba.px[i], g = tex.rgba.px[i + 1], b = tex.rgba.px[i + 2];
    const float a = tex.rgba.px[i + 3];
    const float lum = ((r + g) + b) / 3.0f;
    const float line = std::clamp((196 - lum) / 50, 0.0f, 1.0f) * (a >= 240 ? 1.0f : 0.0f);
    const float v = (44 * lum / 230) * (1 - line) + (235 - 0.6f * lum) * line;
    const u8 q = u8(std::clamp(std::nearbyint(v), 0.0f, 255.0f));
    out.px[i] = out.px[i + 1] = out.px[i + 2] = q;
  }
  return out;
}

int AddPads(rex::kernel::TitleRuntime& title, PromptFiles& files, std::string& failed) {
  const std::optional<Tex> ps3_tex = RecipeTexture(title, kPads[1]);
  std::optional<Rgba> ps3;
  if (ps3_tex && ps3_tex->width >= kPs3W && ps3_tex->height >= kPs3H) {
    ps3.emplace(kPs3W, kPs3H);
    for (int y = 0; y < kPs3H; ++y) std::memcpy(ps3->At(0, y), ps3_tex->rgba.At(0, y), size_t(kPs3W) * 4);
  }
  int added = 0;
  for (size_t i = 0; i < std::size(kPads); ++i) {
    if (i == 1) continue;  // the PS3 pad itself
    const std::optional<Tex> tex = ps3 ? RecipeTexture(title, kPads[i]) : std::nullopt;
    if (!tex) {
      failed += std::string(failed.empty() ? "" : ", ") + kPads[i].name;
      continue;
    }
    std::optional<Rgba> pictures[kStyles] = {PlayStationPad(*tex, *ps3), SwitchPad(*tex)};
    files.Add(*tex, pictures);
    ++added;
  }
  return added;
}

// --- the stick labels (prompt_pictures.py, lzx.py) ----------------------------------------------

// lzx.py decompress: one LZX stream (frames of 32 KB, a 128 KB window) of an XMem chunk.
class LzxBits {
 public:
  explicit LzxBits(std::span<const u8> d) : d_(d) {}
  void Ensure(int n) {
    while (count_ < n) {
      const u32 word = pos_ + 1 < d_.size() ? u32(d_[pos_]) | u32(d_[pos_ + 1]) << 8 : 0;
      pos_ += 2;
      buf_ = (buf_ << 16) | word;
      count_ += 16;
    }
  }
  u32 Peek(int n) {
    Ensure(n);
    return u32((buf_ >> (count_ - n)) & ((u64(1) << n) - 1));
  }
  void Remove(int n) {
    count_ -= n;
    buf_ &= (u64(1) << count_) - 1;
  }
  u32 Read(int n) {
    if (!n) return 0;
    const u32 v = Peek(n);
    Remove(n);
    return v;
  }
  u8 Byte() {
    const u8 b = pos_ < d_.size() ? d_[pos_] : 0;
    ++pos_;
    return b;
  }
  int count() const { return count_; }
  void Clear() { count_ = 0, buf_ = 0; }

 private:
  std::span<const u8> d_;
  size_t pos_ = 0;
  u64 buf_ = 0;
  int count_ = 0;
};

class LzxHuffman {
 public:
  bool Build(const std::vector<int>& lengths, bool allow_empty) {
    empty_ = std::all_of(lengths.begin(), lengths.end(), [](int l) { return l == 0; });
    if (empty_) return allow_empty;
    table_.assign(size_t(1) << kBits, kNone);
    u32 code = 0;
    for (int length = 1; length <= kBits; ++length) {
      for (size_t sym = 0; sym < lengths.size(); ++sym) {
        if (lengths[sym] != length) continue;
        const u32 span = 1u << (kBits - length), start = code * span;
        if (start + span > table_.size()) return false;
        std::fill(table_.begin() + start, table_.begin() + start + span, u32(sym) << 8 | u32(length));
        ++code;
      }
      code <<= 1;
    }
    return true;
  }
  int Decode(LzxBits& bits) const {
    const u32 e = table_[bits.Peek(kBits)];
    if (e == kNone) return -1;
    bits.Remove(int(e & 0xFF));
    return int(e >> 8);
  }
  bool empty() const { return empty_; }

 private:
  static constexpr int kBits = 16;
  static constexpr u32 kNone = 0xFFFFFFFFu;
  std::vector<u32> table_;
  bool empty_ = true;
};

bool LzxReadLengths(LzxBits& bits, std::vector<int>& lens, int first, int last) {
  std::vector<int> pre(20);
  for (int& l : pre) l = int(bits.Read(4));
  LzxHuffman pretree;
  if (!pretree.Build(pre, false)) return false;
  int x = first;
  while (x < last) {
    int z = pretree.Decode(bits);
    if (z < 0) return false;
    int y = 0;
    if (z == 17 || z == 18) {
      y = z == 17 ? int(bits.Read(4)) + 4 : int(bits.Read(5)) + 20;
      if (x + y > last) return false;
      std::fill(lens.begin() + x, lens.begin() + x + y, 0);
    } else if (z == 19) {
      y = int(bits.Read(1)) + 4;
      z = pretree.Decode(bits);
      if (z < 0 || x + y > last) return false;
      const int v = ((lens[x] - z) % 17 + 17) % 17;
      std::fill(lens.begin() + x, lens.begin() + x + y, v);
    } else {
      lens[x] = ((lens[x] - z) % 17 + 17) % 17;
      y = 1;
    }
    x += y;
  }
  return true;
}

std::optional<std::vector<u8>> LzxDecompress(std::span<const u8> data, size_t out_size) {
  constexpr size_t kFrame = 0x8000;
  constexpr int kNumChars = 256, kSlots = 34, kSecondary = 249, kMinMatch = 2;
  constexpr int kVerbatim = 1, kAligned = 2, kUncompressed = 3;
  int extra_bits[36], position_base[51];
  for (int i = 0; i < 36; ++i) extra_bits[i] = i < 4 ? 0 : i / 2 - 1;
  position_base[0] = 0;
  for (int i = 1; i < 51; ++i) position_base[i] = position_base[i - 1] + (1 << (i - 1 < 36 ? extra_bits[i - 1] : 17));
  const int num_main = kNumChars + (kSlots << 3);
  LzxBits bits(data);
  std::vector<u8> out(out_size);
  size_t pos = 0;
  u32 r0 = 1, r1 = 1, r2 = 1;
  std::vector<int> main_lens(size_t(num_main), 0), length_lens(kSecondary, 0);
  int block_type = 0;
  size_t block_remaining = 0, block_length = 0;
  LzxHuffman main, length, aligned;
  if (bits.Read(1)) return std::nullopt;  // E8 translation: XMem never asks for it
  while (pos < out_size) {
    const size_t frame_end = std::min(pos + kFrame, out_size);
    while (pos < frame_end) {
      if (block_remaining == 0) {
        if (block_type == kUncompressed && (block_length & 1)) bits.Byte();
        block_type = int(bits.Read(3));
        const size_t hi = bits.Read(16);  // in this order: | doesn't sequence its operands
        block_remaining = block_length = hi << 8 | bits.Read(8);
        if (block_type == kAligned) {
          std::vector<int> al(8);
          for (int& l : al) l = int(bits.Read(3));
          if (!aligned.Build(al, false)) return std::nullopt;
        }
        if (block_type == kVerbatim || block_type == kAligned) {
          if (!LzxReadLengths(bits, main_lens, 0, 256) ||
              !LzxReadLengths(bits, main_lens, 256, num_main) || !main.Build(main_lens, false) ||
              !LzxReadLengths(bits, length_lens, 0, kSecondary) || !length.Build(length_lens, true)) {
            return std::nullopt;
          }
        } else if (block_type == kUncompressed) {
          if (bits.count() == 0) bits.Ensure(16);
          bits.Clear();
          u8 r[12];
          for (u8& b : r) b = bits.Byte();
          std::memcpy(&r0, r, 4), std::memcpy(&r1, r + 4, 4), std::memcpy(&r2, r + 8, 4);
        } else {
          return std::nullopt;
        }
      }
      const size_t run = std::min(block_remaining, frame_end - pos);
      block_remaining -= run;
      if (block_type == kUncompressed) {
        for (size_t i = 0; i < run; ++i) out[pos++] = bits.Byte();
        continue;
      }
      const size_t target = pos + run;
      while (pos < target) {
        int sym = main.Decode(bits);
        if (sym < 0) return std::nullopt;
        if (sym < kNumChars) {
          out[pos++] = u8(sym);
          continue;
        }
        sym -= kNumChars;
        int match_length = sym & 7;
        if (match_length == 7) {
          if (length.empty()) return std::nullopt;
          const int l = length.Decode(bits);
          if (l < 0) return std::nullopt;
          match_length += l;
        }
        match_length += kMinMatch;
        const int slot = sym >> 3;
        u32 offset;
        if (slot == 0) {
          offset = r0;
        } else if (slot == 1) {
          offset = r1, r1 = r0, r0 = offset;
        } else if (slot == 2) {
          offset = r2, r2 = r0, r0 = offset;
        } else {
          const int extra = slot >= 36 ? 17 : extra_bits[slot];
          offset = u32(position_base[slot] - 2);
          if (extra >= 3 && block_type == kAligned) {
            if (extra > 3) offset += bits.Read(extra - 3) << 3;
            const int a = aligned.Decode(bits);
            if (a < 0) return std::nullopt;
            offset += u32(a);
          } else if (extra) {
            offset += bits.Read(extra);
          }
          r2 = r1, r1 = r0, r0 = offset;
        }
        if (offset > pos || pos + match_length > out_size) return std::nullopt;
        for (int k = 0; k < match_length; ++k) out[pos + k] = out[pos - offset + k];
        pos += size_t(match_length);
      }
      if (pos > target) {
        const size_t over = pos - target;
        if (over > block_remaining) return std::nullopt;
        block_remaining -= over;
      }
    }
    if (pos != frame_end) return std::nullopt;
    if (bits.count() > 0) bits.Ensure(16);
    bits.Remove(bits.count() & 15);
  }
  return out;
}

// xmem_stream: an XMem chunk's LZX bytes, without its blocks' size words.
std::vector<u8> XmemStream(std::span<const u8> p) {
  std::vector<u8> out;
  size_t i = 0;
  while (i + 2 <= p.size()) {
    size_t n;
    if (p[i] == 0xFF) {
      if (i + 5 > p.size()) break;
      n = size_t(p[i + 3]) << 8 | p[i + 4];
      i += 5;
    } else {
      n = size_t(p[i]) << 8 | p[i + 1];
      i += 2;
    }
    if (n == 0) break;
    const size_t end = std::min(i + n, p.size());
    out.insert(out.end(), p.begin() + i, p.begin() + end);
    i += n;
  }
  return out;
}

// unchunk: a 'chunklzx' file unpacked.
std::optional<std::vector<u8>> Unchunk(std::span<const u8> d) {
  if (d.size() < 0x20 || std::memcmp(d.data(), "chunklzx", 8) != 0) return std::nullopt;
  const u32 total = Be32At(d, 12), chunk = Be32At(d, 16), count = Be32At(d, 20), align = Be32At(d, 24);
  size_t pos = 0x20;
  std::vector<u8> out;
  for (u32 k = 0; k < count; ++k) {
    size_t start = pos + 12;
    if (align) start = (start + align - 1) / align * align;
    if (start > d.size()) return std::nullopt;
    const u32 n = Be32At(d, start - 8), method = Be32At(d, start - 4);
    if (method != 3 || n < 4 || start + n - 4 > d.size()) return std::nullopt;
    const std::optional<std::vector<u8>> part =
        LzxDecompress(XmemStream(d.subspan(start, n - 4)), std::min<size_t>(chunk, total - out.size()));
    if (!part) return std::nullopt;
    out.insert(out.end(), part->begin(), part->end());
    pos = start + n - 4;
  }
  if (out.size() != total) return std::nullopt;
  return out;
}

// first_letters(keep=1): the label with only its first letter, where the whole label's middle was.
std::optional<Rgba> FirstLetter(const Rgba& img) {
  std::vector<int> cols;
  for (int x = 0; x < img.width; ++x) {
    for (int y = 0; y < img.height; ++y) {
      if (img.At(x, y)[3]) {
        cols.push_back(x);
        break;
      }
    }
  }
  if (cols.empty()) return std::nullopt;
  size_t end = 1;
  while (end < cols.size() && cols[end] - cols[end - 1] <= 1) ++end;
  if (end == cols.size()) return std::nullopt;  // one letter: nothing to keep apart
  const int x0 = cols.front(), x1 = cols[end - 1] + 1;
  const int dx = int(std::nearbyint((cols.front() + cols.back() + 1) / 2.0 - (x0 + x1) / 2.0));
  Rgba out(img.width, img.height);
  for (int y = 0; y < img.height; ++y) {
    for (int x = x0; x < x1; ++x) {
      if (x + dx >= 0 && x + dx < img.width) std::memcpy(out.At(x + dx, y), img.At(x, y), 4);
    }
  }
  return out;
}

int AddStickLabels(rex::kernel::TitleRuntime& title, PromptFiles& files, std::string& failed) {
  const std::optional<std::vector<u8>> packed =
      ReadMovie(title, kStickLabels.archive, kStickLabels.offset, kStickLabels.size);
  std::optional<std::vector<u8>> rw4;
  if (packed && TexelHash(packed->data(), packed->size() & ~size_t(7)) == kStickLabels.hash) {
    rw4 = Unchunk(*packed);
  }
  struct Raster {
    u32 fmt;
    int w, h;
    size_t at, size;
  };
  std::vector<Raster> labels;
  bool ok = rw4.has_value() && rw4->size() >= 0x1000;
  if (ok) {
    size_t at = 0x1000;
    for (size_t o = 0; o < 0x1000 - 24 && ok; o += 4) {
      const u32 w0 = Be32At(*rw4, o), w1 = Be32At(*rw4, o + 4), w2 = Be32At(*rw4, o + 8);
      if ((w0 & 3) != 2 || !(w0 >> 31)) continue;
      Raster r{w1 & 0x3F, int(w2 & 0x1FFF) + 1, int((w2 >> 13) & 0x1FFF) + 1, at, 0};
      const size_t bpb = r.fmt == 0x12 ? 8 : r.fmt == 0x13 || r.fmt == 0x14 ? 16 : 0;
      ok = bpb != 0;
      r.size = size_t((r.w / 4 + 31) & ~31) * size_t((r.h / 4 + 31) & ~31) * bpb;
      at += r.size;
      if (r.fmt == kDxt1 && r.w == 128 && r.h == 32) labels.push_back(r);
    }
    ok = ok && at == rw4->size() && labels.size() == 2;
  }
  if (!ok) {
    failed += std::string(failed.empty() ? "" : ", ") + "stick labels";
    return 0;
  }
  int added = 0;
  const char* names[2] = {"stick LS", "stick RS"};
  for (int i = 0; i < 2; ++i) {
    const Raster& r = labels[i];
    Tex tex;
    tex.name = names[i];
    tex.width = r.w, tex.height = r.h, tex.format = TexelFormat::kDxt1;
    tex.data.assign(kHeaderSize, 0);
    std::memcpy(tex.data.data(), kRawMagic, 8);
    const u32 head[4] = {u32(r.w), u32(r.h), kDxt1, 1};
    for (int k = 0; k < 4; ++k) {
      for (int b = 0; b < 4; ++b) tex.data[8 + k * 4 + b] = u8(head[k] >> (8 * b));
    }
    tex.data.insert(tex.data.end(), rw4->begin() + r.at, rw4->begin() + r.at + r.size);
    tex.rgba = image::DecodeTexels(tex.Texels(), r.w, r.h, TexelFormat::kDxt1);
    std::optional<Rgba> pictures[kStyles] = {FirstLetter(tex.rgba), std::nullopt};
    if (!pictures[0]) {
      failed += std::string(failed.empty() ? "" : ", ") + names[i];
      continue;
    }
    files.Add(tex, pictures);
    ++added;
  }
  return added;
}

// --- the Game Manual (manual_prompts.py) --------------------------------------------------------

constexpr float kDark = 90, kLight = 200;

const char* ManualStyle(ManualKind kind, int style) {
  static constexpr const char* kPlayStation[] = {"cross", "circle", "square", "triangle", "L1",
                                                 "R1",    "L2",     "R2",     "create"};
  static constexpr const char* kSwitch[] = {"B", "A", "Y", "X", "L", "R", "ZL", "ZR", "minus"};
  return (style == 0 ? kPlayStation : kSwitch)[int(kind)];
}

bool IsFace(ManualKind kind) { return kind <= ManualKind::kY; }

// gray_of: numpy's (rgb as float32) @ (0.299, 0.587, 0.114), as OpenBLAS computes it for the
// pages' 1024-texel rows (fused multiply-adds).
Plane<float> GrayOf(const Rgba& rgba) {
  Plane<float> g(rgba.width, rgba.height);
  for (size_t i = 0; i < g.v.size(); ++i) {
    const u8* p = rgba.px.data() + i * 4;
    g.v[i] = std::fma(float(p[2]), 0.114f, std::fma(float(p[1]), 0.587f, float(p[0]) * 0.299f));
  }
  return g;
}

// The icon's blob (8-connected, from its seed), its holes filled (4-connected background that
// doesn't reach the box's edge): manual_prompts.py's solid, h x w.
std::optional<Plane<u8>> IconSolid(const Plane<float>& gray, const ManualIcon& icon) {
  auto ink = [&](int x, int y) {
    const float g = gray.At(x, y);
    return icon.light ? g > kLight : g < kDark;
  };
  const int sx = icon.x + icon.seed_x, sy = icon.y + icon.seed_y;
  if (sx < 0 || sy < 0 || sx >= gray.width || sy >= gray.height || !ink(sx, sy)) return std::nullopt;
  Plane<u8> seen(gray.width, gray.height);
  std::vector<std::pair<int, int>> stack = {{sx, sy}};
  seen.At(sx, sy) = 1;
  int x0 = sx, x1 = sx, y0 = sy, y1 = sy;
  while (!stack.empty()) {
    const auto [x, y] = stack.back();
    stack.pop_back();
    x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    for (int j = -1; j <= 1; ++j) {
      for (int i = -1; i <= 1; ++i) {
        const int nx = x + i, ny = y + j;
        if (nx < 0 || ny < 0 || nx >= gray.width || ny >= gray.height || seen.At(nx, ny) || !ink(nx, ny)) continue;
        seen.At(nx, ny) = 1;
        stack.push_back({nx, ny});
      }
    }
  }
  if (x0 != icon.x || y0 != icon.y || x1 - x0 + 1 != icon.w || y1 - y0 + 1 != icon.h) return std::nullopt;
  // The background reachable from outside the box, through what isn't the blob.
  const int pw = icon.w + 2, ph = icon.h + 2;
  Plane<u8> outside(pw, ph);
  auto part = [&](int px, int py) {
    return px >= 1 && py >= 1 && px <= icon.w && py <= icon.h && seen.At(icon.x + px - 1, icon.y + py - 1);
  };
  stack = {{0, 0}};
  outside.At(0, 0) = 1;
  while (!stack.empty()) {
    const auto [x, y] = stack.back();
    stack.pop_back();
    const int nb[4][2] = {{x - 1, y}, {x + 1, y}, {x, y - 1}, {x, y + 1}};
    for (const auto& n : nb) {
      if (n[0] < 0 || n[1] < 0 || n[0] >= pw || n[1] >= ph || outside.At(n[0], n[1]) || part(n[0], n[1])) continue;
      outside.At(n[0], n[1]) = 1;
      stack.push_back({n[0], n[1]});
    }
  }
  Plane<u8> solid(icon.w, icon.h);
  for (int y = 0; y < icon.h; ++y) {
    for (int x = 0; x < icon.w; ++x) solid.At(x, y) = !outside.At(x + 1, y + 1);
  }
  return solid;
}

// cv2.erode(mask, 3x3, iterations=n): outside the mask counts as set.
Plane<u8> Erode(const Plane<u8>& m, int n) {
  Plane<u8> cur = m;
  for (int k = 0; k < n; ++k) {
    Plane<u8> next(cur.width, cur.height);
    for (int y = 0; y < cur.height; ++y) {
      for (int x = 0; x < cur.width; ++x) {
        u8 v = 1;
        for (int j = -1; j <= 1 && v; ++j) {
          for (int i = -1; i <= 1 && v; ++i) {
            const int nx = x + i, ny = y + j;
            if (nx >= 0 && ny >= 0 && nx < cur.width && ny < cur.height) v = cur.At(nx, ny);
          }
        }
        next.At(x, y) = v;
      }
    }
    cur = std::move(next);
  }
  return cur;
}

// np.median of bytes: the middle one, or the mean of the middle two (float64).
double MedianOf(std::vector<u8> v) {
  std::sort(v.begin(), v.end());
  const size_t n = v.size();
  return n % 2 ? v[n / 2] : (double(v[n / 2 - 1]) + double(v[n / 2])) / 2.0;
}

// np.median of float32: in float32.
float MedianOf(std::vector<float> v) {
  std::sort(v.begin(), v.end());
  const size_t n = v.size();
  return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0f;
}

// numpy's float32 sum (pairwise, 8 accumulators).
float PairwiseSum(const float* a, size_t n) {
  if (n < 8) {
    float r = 0.f;
    for (size_t i = 0; i < n; ++i) r += a[i];
    return r;
  }
  if (n <= 128) {
    float r[8];
    for (int j = 0; j < 8; ++j) r[j] = a[j];
    size_t i = 8;
    for (; i < n - (n % 8); i += 8) {
      for (int j = 0; j < 8; ++j) r[j] += a[i + j];
    }
    float res = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
    for (; i < n; ++i) res += a[i];
    return res;
  }
  size_t n2 = n / 2;
  n2 -= n2 % 8;
  return PairwiseSum(a, n2) + PairwiseSum(a + n2, n - n2);
}

// One of the game's face icons' letter, h x w, 0 on the body to 1 on the letter: from the
// exemplar nearest in size, resized if it isn't the size wanted.
std::optional<Plane<float>> GameLetter(const std::vector<Plane<float>>& patches, int w, int h) {
  const Plane<float>* best = nullptr;
  int best_d = 0;
  for (const Plane<float>& p : patches) {
    const int d = std::abs(p.width - 2 - w) + std::abs(p.height - 2 - h);
    if (!best || d < best_d) best = &p, best_d = d;
  }
  if (!best) return std::nullopt;
  Plane<float> patch(best->width - 2, best->height - 2);
  for (int y = 0; y < patch.height; ++y) {
    for (int x = 0; x < patch.width; ++x) patch.At(x, y) = best->At(x + 1, y + 1);
  }
  if (patch.width != w || patch.height != h) patch = image::ResizeArea(patch, w, h);
  std::vector<float> lo, hi;
  for (float v : patch.v) {
    if (v < 30) lo.push_back(v);
    if (v > 170) hi.push_back(v);
  }
  if (lo.empty() || hi.empty()) return std::nullopt;
  const float body = MedianOf(lo), letter = MedianOf(hi);
  for (float& v : patch.v) v = std::clamp((v - body) / (letter - body), 0.0f, 1.0f);
  return patch;
}

struct Segment {
  float ax, ay, bx, by;
};

std::vector<Segment> Segments(const std::vector<Line>& lines) {
  std::vector<Segment> out;
  for (const Line& l : lines) {
    for (size_t i = 0; i + 1 < l.size(); ++i) {
      out.push_back({float(l[i].x), float(l[i].y), float(l[i + 1].x), float(l[i + 1].y)});
    }
  }
  return out;
}

// manual_prompts.py coverage: numpy float32, the radius compared in float32 when it's a Python
// float (weak) and in float64 when it's numpy's.
double ManualCoverage(const std::vector<Segment>& segs, double radius, bool weak, float tx, float ty) {
  const float rf = float(radius);
  int n = 0;
  for (int j = 0; j < 4; ++j) {
    for (int i = 0; i < 4; ++i) {
      const float px = tx + (float(i) + 0.5f) / 4, py = ty + (float(j) + 0.5f) / 4;
      float d = std::numeric_limits<float>::infinity();
      for (const Segment& s : segs) {
        const float dx = s.bx - s.ax, dy = s.by - s.ay;
        const float num = (px - s.ax) * dx + (py - s.ay) * dy;
        const float t = std::clamp(num / std::max(dx * dx + dy * dy, 1e-6f), 0.0f, 1.0f);
        const float ex = px - s.ax - t * dx, ey = py - s.ay - t * dy;
        d = std::min(d, float(std::sqrt(double(ex) * ex + double(ey) * ey)));
      }
      n += weak ? d <= rf : double(d) <= radius;
    }
  }
  return n / 16.0;
}

// manual_prompts.py symbol(): a PlayStation face symbol, or Back's symbol, and the stroke radius.
std::pair<std::vector<Line>, double> ManualSymbol(std::string_view kind, double cx, double cy, double r) {
  const double w = 0.13 * r;
  if (kind == "cross") {
    const double s = 0.40 * r;
    return {{{{cx - s, cy - s}, {cx + s, cy + s}}, {{cx - s, cy + s}, {cx + s, cy - s}}}, w};
  }
  if (kind == "circle") return {{Arc(cx, cy, 0.42 * r, 0, 360, 40)}, w};
  if (kind == "square") {
    const double s = 0.38 * r;
    return {{{{cx - s, cy - s}, {cx + s, cy - s}, {cx + s, cy + s}, {cx - s, cy + s}, {cx - s, cy - s}}}, w};
  }
  if (kind == "triangle") {
    const double s = 0.50 * r;
    Line pts;
    for (int a : {-90, 30, 150, -90}) {
      pts.push_back({cx + s * g_cos(a * kDegToRad), cy + 0.06 * r + s * g_sin(a * kDegToRad)});
    }
    return {{pts}, w};
  }
  if (kind == "create" || kind == "minus") {
    const auto strokes = SymbolStrokes(kind, cx, cy, r);
    return {strokes.first, 0.12 * r > strokes.second ? 0.12 * r : strokes.second};
  }
  return TextStrokes(kind, 1.0 * r, cx, cy, 0.13);
}

void PutRounded(Rgba& rgba, int x, int y, const double body[3], const double mark[3], double t) {
  u8* p = rgba.At(x, y);
  for (int c = 0; c < 3; ++c) {
    const float v = float(body[c] + (mark[c] - body[c]) * t);
    p[c] = u8(std::clamp(std::nearbyint(v), 0.0f, 255.0f));
  }
}

// redraw_icon: `what` over the icon's letter, in the icon's colours.
bool RedrawIcon(Rgba& rgba, const Plane<float>& gray, const ManualIcon& icon, const Plane<u8>& solid,
                std::string_view what, const std::map<ManualKind, std::vector<Plane<float>>>& known) {
  const int x = icon.x, y = icon.y, w = icon.w, h = icon.h;
  std::vector<u8> body[3], mark[3];
  Plane<u8> strong(w, h);
  int sx0 = w, sx1 = -1, sy0 = h, sy1 = -1;
  for (int j = 0; j < h; ++j) {
    for (int i = 0; i < w; ++i) {
      const float g = gray.At(x + i, y + j);
      const bool ink = icon.light ? g > kLight : g < kDark;
      const bool in = solid.At(i, j);
      const u8* p = rgba.At(x + i, y + j);
      if (in && ink && (icon.light ? g > 235 : g < 30)) {
        for (int c = 0; c < 3; ++c) body[c].push_back(p[c]);
      }
      if (in && !ink && (icon.light ? g < 120 : g > 170)) {
        strong.At(i, j) = 1;
        for (int c = 0; c < 3; ++c) mark[c].push_back(p[c]);
        sx0 = std::min(sx0, i), sx1 = std::max(sx1, i), sy0 = std::min(sy0, j), sy1 = std::max(sy1, j);
      }
    }
  }
  if (body[0].empty() || mark[0].empty()) return false;
  double body_c[3], mark_c[3];
  for (int c = 0; c < 3; ++c) body_c[c] = MedianOf(body[c]), mark_c[c] = MedianOf(mark[c]);
  const Plane<u8> inside = Erode(solid, 2);
  const bool switch_face = what == "B" || what == "A" || what == "Y" || what == "X";
  if (switch_face) {
    const ManualKind letter = what == "A" ? ManualKind::kA : what == "B" ? ManualKind::kB
                              : what == "X" ? ManualKind::kX : ManualKind::kY;
    const auto it = known.find(letter);
    const std::optional<Plane<float>> t = it == known.end() ? std::nullopt : GameLetter(it->second, w, h);
    if (!t) return false;
    for (int j = 0; j < h; ++j) {
      for (int i = 0; i < w; ++i) {
        if (inside.At(i, j)) PutRounded(rgba, x + i, y + j, body_c, mark_c, double(t->At(i, j)));
      }
    }
    return true;
  }
  std::vector<Line> lines;
  double radius = 0;
  bool weak = true;
  Plane<u8> paint = inside;
  if (IsFace(icon.kind) || icon.kind == ManualKind::kBack) {
    long long sum_x = 0, sum_y = 0, count = 0;
    for (int j = 0; j < h; ++j) {
      for (int i = 0; i < w; ++i) {
        if (solid.At(i, j)) sum_x += i, sum_y += j, ++count;
      }
    }
    if (!count) return false;
    const double cx = x + double(sum_x) / double(count) + 0.5;
    const double cy = y + double(sum_y) / double(count) + 0.5;
    const double r = icon.kind == ManualKind::kBack ? std::min(w, h) / 2.0
                                                    : std::sqrt(double(count) / kPi);
    std::tie(lines, radius) = ManualSymbol(what, cx, cy, r);
  } else {
    // The letters' place: as tall as the game's, centred where they were.
    const int x0 = sx0, x1 = sx1 + 1, y0 = sy0, y1 = sy1 + 1;
    std::tie(lines, radius) = TextStrokes(what, double(y1 - y0), x + (x0 + x1) / 2.0, y + (y0 + y1) / 2.0);
    weak = false;
    for (int j = 0; j < h; ++j) {
      for (int i = 0; i < w; ++i) {
        const bool around = j >= std::max(y0 - 1, 0) && j < y1 + 1 && i >= std::max(x0 - 1, 0) && i < x1 + 1;
        paint.At(i, j) = paint.At(i, j) && around;
      }
    }
  }
  const std::vector<Segment> segs = Segments(lines);
  for (int j = 0; j < h; ++j) {
    for (int i = 0; i < w; ++i) {
      if (!paint.At(i, j)) continue;
      const double cov = ManualCoverage(segs, radius, weak, float(x + i), float(y + j));
      PutRounded(rgba, x + i, y + j, body_c, mark_c, cov);
    }
  }
  return true;
}

// erase_caption: the word under the Back icon takes the colour around it.
void EraseCaption(Rgba& rgba, const Plane<float>& gray, const ManualIcon& icon) {
  const int x0 = icon.x - 8, x1 = icon.x + icon.w + 8, y0 = icon.y + icon.h, y1 = icon.y + icon.h + 12;
  if (x0 < 0 || y0 < 0 || x1 > gray.width || y1 > gray.height) return;
  const int gw = x1 - x0, gh = y1 - y0;
  std::vector<float> edge;
  for (int i = 0; i < gw; ++i) edge.push_back(gray.At(x0 + i, y0));
  for (int i = 0; i < gw; ++i) edge.push_back(gray.At(x0 + i, y1 - 1));
  for (int j = 0; j < gh; ++j) edge.push_back(gray.At(x0, y0 + j));
  for (int j = 0; j < gh; ++j) edge.push_back(gray.At(x1 - 1, y0 + j));
  const float mean = PairwiseSum(edge.data(), edge.size()) / float(edge.size());
  int wx0 = gw, wx1 = -1, wy0 = gh, wy1 = -1;
  for (int j = 0; j < gh; ++j) {
    for (int i = 0; i < gw; ++i) {
      const float g = gray.At(x0 + i, y0 + j);
      if (icon.light ? g > mean + 25 : g < mean - 25) {
        wx0 = std::min(wx0, i), wx1 = std::max(wx1, i), wy0 = std::min(wy0, j), wy1 = std::max(wy1, j);
      }
    }
  }
  if (wx1 < 0) return;
  const int bx0 = x0 + std::max(wx0 - 1, 0), bx1 = std::min(x0 + wx1 + 2, rgba.width);
  const int by0 = y0 + std::max(wy0 - 1, 0), by1 = std::min(y0 + wy1 + 2, rgba.height);
  std::vector<u8> border[4];
  auto take = [&](int x, int y) {
    for (int c = 0; c < 4; ++c) border[c].push_back(rgba.At(x, y)[c]);
  };
  for (int x = bx0; x < bx1; ++x) take(x, by0);
  for (int x = bx0; x < bx1; ++x) take(x, by1 - 1);
  for (int y = by0; y < by1; ++y) take(bx0, y);
  for (int y = by0; y < by1; ++y) take(bx1 - 1, y);
  u8 fill[4];
  for (int c = 0; c < 4; ++c) fill[c] = u8(MedianOf(border[c]));
  for (int y = by0; y < by1; ++y) {
    for (int x = bx0; x < bx1; ++x) std::memcpy(rgba.At(x, y), fill, 4);
  }
}

int AddManual(rex::kernel::TitleRuntime& title, PromptFiles& files, std::string& failed) {
  // The game's own face icons, from the English pages.
  std::map<ManualKind, std::vector<Plane<float>>> known;
  std::map<std::string, Plane<float>> english;
  for (const ManualExemplar& e : kExemplars) {
    auto it = english.find(e.page);
    if (it == english.end()) {
      for (const ManualPage& p : kManualPages) {
        if (std::string_view(p.movie.name) != e.page) continue;
        if (const std::optional<Tex> tex = RecipeTexture(title, p.movie)) {
          it = english.emplace(e.page, GrayOf(tex->rgba)).first;
        }
        break;
      }
    }
    if (it == english.end() || e.x < 1 || e.y < 1 || e.x + e.w + 1 > it->second.width ||
        e.y + e.h + 1 > it->second.height) {
      failed += std::string(failed.empty() ? "" : ", ") + "the manual (" + e.page + " missing)";
      return 0;
    }
    Plane<float> patch(e.w + 2, e.h + 2);
    for (int y = 0; y < patch.height; ++y) {
      for (int x = 0; x < patch.width; ++x) patch.At(x, y) = it->second.At(e.x - 1 + x, e.y - 1 + y);
    }
    known[e.kind].push_back(std::move(patch));
  }
  int added = 0;
  for (const ManualPage& page : kManualPages) {
    const std::optional<Tex> tex = RecipeTexture(title, page.movie);
    bool ok = tex.has_value();
    std::optional<Rgba> pictures[kStyles];
    if (ok) {
      const Plane<float> gray = GrayOf(tex->rgba);
      std::vector<Plane<u8>> solids;
      for (int i = 0; i < page.count && ok; ++i) {
        std::optional<Plane<u8>> s = IconSolid(gray, kManualIcons[page.first + i]);
        ok = s.has_value();
        if (ok) solids.push_back(std::move(*s));
      }
      for (int s = 0; s < kStyles && ok; ++s) {
        Rgba out = tex->rgba;
        for (int i = 0; i < page.count && ok; ++i) {
          const ManualIcon& icon = kManualIcons[page.first + i];
          ok = RedrawIcon(out, gray, icon, solids[i], ManualStyle(icon.kind, s), known);
          if (ok && icon.kind == ManualKind::kBack) EraseCaption(out, gray, icon);
        }
        if (ok) pictures[s] = std::move(out);
      }
    }
    if (!ok) {
      failed += std::string(failed.empty() ? "" : ", ") + "manual " + page.movie.name;
      continue;
    }
    Tex named = *tex;
    named.name = std::string("manual ") + page.movie.name;
    files.Add(named, pictures);
    ++added;
  }
  return added;
}

}  // namespace

std::string BuildPrompts(rex::kernel::TitleRuntime& title, const fs::path& folder, const fs::path& dump) {
  const Clock::time_point start = Clock::now();
  PromptFiles files(dump);
  std::string failed;
  const int buttons = AddButtons(title, files, failed);
  const int titles = AddTitles(title, files, failed);
  const int pads = AddPads(title, files, failed);
  const int labels = AddStickLabels(title, files, failed);
  const int pages = AddManual(title, files, failed);
  if (!failed.empty()) {
    REXLOG_WARN("nhllegacy: prompts: not the pictures expected, left as the game has them: {}", failed);
  }
  if (!files.Write(folder)) return "the prompts couldn't be written";
  return std::format("the prompts ({} buttons, {} titles, {} pads, {} stick labels, {} manual pages; "
                     "{} and {} textures) in {:.0f} ms",
                     buttons, titles, pads, labels, pages, files.Count(0), files.Count(1),
                     std::chrono::duration<double, std::milli>(Clock::now() - start).count());
}

}  // namespace nhllegacy::artbuild
