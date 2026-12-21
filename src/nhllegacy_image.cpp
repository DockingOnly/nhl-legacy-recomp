// nhllegacy - pictures for the boot art the game builds on the player's PC: see nhllegacy_image.h.

#include "nhllegacy_image.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <queue>
#include <tuple>

namespace nhllegacy::image {

namespace {

using u16 = uint16_t;
using u64 = uint64_t;

int BlockBytes(TexelFormat format) { return format == TexelFormat::kDxt1 ? 8 : 16; }
u32 LogBlockBytes(TexelFormat format) { return format == TexelFormat::kDxt1 ? 3 : 4; }

// --- DXT, as Pillow decodes it (BcnDecode.c) ----------------------------------------------------

struct Colour {
  int r, g, b, a;
};

Colour Unpack565(u16 c) {
  int r = (c & 0xF800) >> 8, g = (c & 0x7E0) >> 3, b = (c & 0x1F) << 3;
  return {r | r >> 5, g | g >> 6, b | b >> 5, 255};
}

// The four colours of a colour block; `four` for DXT5 (always) and DXT1 when c0 > c1.
std::array<Colour, 4> ColourPalette(u16 c0, u16 c1, bool four) {
  const Colour p0 = Unpack565(c0), p1 = Unpack565(c1);
  if (four) {
    return {p0, p1, Colour{(2 * p0.r + p1.r) / 3, (2 * p0.g + p1.g) / 3, (2 * p0.b + p1.b) / 3, 255},
            Colour{(p0.r + 2 * p1.r) / 3, (p0.g + 2 * p1.g) / 3, (p0.b + 2 * p1.b) / 3, 255}};
  }
  return {p0, p1, Colour{(p0.r + p1.r) / 2, (p0.g + p1.g) / 2, (p0.b + p1.b) / 2, 255},
          Colour{0, 0, 0, 0}};
}

std::array<int, 8> AlphaPalette(int a0, int a1) {
  if (a0 > a1) {
    return {a0,
            a1,
            (6 * a0 + 1 * a1) / 7,
            (5 * a0 + 2 * a1) / 7,
            (4 * a0 + 3 * a1) / 7,
            (3 * a0 + 4 * a1) / 7,
            (2 * a0 + 5 * a1) / 7,
            (1 * a0 + 6 * a1) / 7};
  }
  return {a0,
          a1,
          (4 * a0 + 1 * a1) / 5,
          (3 * a0 + 2 * a1) / 5,
          (2 * a0 + 3 * a1) / 5,
          (1 * a0 + 4 * a1) / 5,
          0,
          255};
}

// A block in the standard (little-endian) layout: 16 texels, RGBA, row by row.
void DecodeColourBlock(const u8* b, bool dxt1, u8 out[16][4]) {
  const u16 c0 = u16(b[0] | b[1] << 8), c1 = u16(b[2] | b[3] << 8);
  const u32 lut = u32(b[4]) | u32(b[5]) << 8 | u32(b[6]) << 16 | u32(b[7]) << 24;
  const auto p = ColourPalette(c0, c1, !dxt1 || c0 > c1);
  for (int n = 0; n < 16; ++n) {
    const Colour& c = p[(lut >> (2 * n)) & 3];
    out[n][0] = u8(c.r), out[n][1] = u8(c.g), out[n][2] = u8(c.b), out[n][3] = u8(c.a);
  }
}

void DecodeAlphaBlock(const u8* b, u8 out[16][4]) {
  const auto a = AlphaPalette(b[0], b[1]);
  const u32 lut1 = u32(b[2]) | u32(b[3]) << 8 | u32(b[4]) << 16;
  const u32 lut2 = u32(b[5]) | u32(b[6]) << 8 | u32(b[7]) << 16;
  for (int n = 0; n < 8; ++n) out[n][3] = u8(a[(lut1 >> (3 * n)) & 7]);
  for (int n = 0; n < 8; ++n) out[8 + n][3] = u8(a[(lut2 >> (3 * n)) & 7]);
}

// --- DXT encoding --------------------------------------------------------------------------------

u16 Pack565(int r, int g, int b) {
  auto q = [](int v, int bits) {
    const int max = (1 << bits) - 1;
    return std::clamp((v * max * 2 + 255) / 510, 0, max);
  };
  return u16(q(r, 5) << 11 | q(g, 6) << 5 | q(b, 5));
}

// The best endpoints for one value of a channel through the 2/3 point of four-colour mode:
// (2 * e0 + e1) / 3 as the decoder rounds it, over every pair of `bits`-bit endpoints.
struct SingleFit {
  u8 e0, e1;
};
std::array<SingleFit, 256> SingleTable(int bits) {
  std::array<SingleFit, 256> table{};
  const int max = (1 << bits) - 1;
  auto expand = [&](int v) { return bits == 5 ? (v << 3 | v >> 2) : (v << 2 | v >> 4); };
  for (int target = 0; target < 256; ++target) {
    int best = 1 << 30;
    for (int e0 = 0; e0 <= max; ++e0) {
      for (int e1 = 0; e1 <= max; ++e1) {
        const int v = (2 * expand(e0) + expand(e1)) / 3;
        const int err = std::abs(v - target) * 64 + std::abs(e0 - e1);  // then the nearer pair
        if (err < best) best = err, table[target] = {u8(e0), u8(e1)};
      }
    }
  }
  return table;
}

int ColourError(const Colour& a, const u8* p) {
  const int dr = a.r - p[0], dg = a.g - p[1], db = a.b - p[2];
  return dr * dr + dg * dg + db * db;
}

// Indices for the texels against a palette (the first `count` entries); returns the total error.
int MatchColours(const std::array<Colour, 4>& pal, int count, const u8 px[16][4],
                 const bool use[16], u32& lut) {
  lut = 0;
  int total = 0;
  for (int n = 0; n < 16; ++n) {
    if (!use[n]) {
      lut |= 3u << (2 * n);  // DXT1's transparent entry (three-colour mode only)
      continue;
    }
    int best = 0, best_err = ColourError(pal[0], px[n]);
    for (int k = 1; k < count; ++k) {
      const int e = ColourError(pal[k], px[n]);
      if (e < best_err) best_err = e, best = k;
    }
    lut |= u32(best) << (2 * n);
    total += best_err;
  }
  return total;
}

struct ColourBlock {
  u16 c0 = 0, c1 = 0;
  u32 lut = 0;
  int error = std::numeric_limits<int>::max();
};

// Four-colour mode (c0 > c1, or equal): DXT5's colour, and DXT1 without transparency.
// `three` asks for DXT1's three-colour mode (c0 <= c1) for blocks with transparent texels.
ColourBlock EncodeColours(const u8 px[16][4], const bool use[16], bool three) {
  static const auto table5 = SingleTable(5), table6 = SingleTable(6);
  ColourBlock best;
  int used = 0;
  double mean[3] = {0, 0, 0};
  int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
  for (int n = 0; n < 16; ++n) {
    if (!use[n]) continue;
    ++used;
    for (int c = 0; c < 3; ++c) {
      mean[c] += px[n][c];
      lo[c] = std::min<int>(lo[c], px[n][c]);
      hi[c] = std::max<int>(hi[c], px[n][c]);
    }
  }
  auto consider = [&](u16 c0, u16 c1) {
    // Four-colour needs c0 > c1 (DXT1; DXT5 decodes four colours whatever the order, but keep
    // the order the hardware expects); three-colour needs c0 <= c1.
    if (!three && c0 < c1) std::swap(c0, c1);
    if (three && c0 > c1) std::swap(c0, c1);
    const auto pal = ColourPalette(c0, c1, !three);
    ColourBlock b{c0, c1, 0, 0};
    b.error = MatchColours(pal, three ? 3 : 4, px, use, b.lut);
    if (!three && c0 == c1) {
      // Equal endpoints: every used texel takes entry 0.
      b.lut = 0;
      b.error = 0;
      for (int n = 0; n < 16; ++n) b.error += use[n] ? ColourError(pal[0], px[n]) : 0;
    }
    if (b.error < best.error) best = b;
  };
  if (used == 0) {
    best = {0, 0, three ? 0xFFFFFFFFu : 0u, 0};
    return best;
  }
  for (double& m : mean) m /= used;
  if (lo[0] == hi[0] && lo[1] == hi[1] && lo[2] == hi[2]) {
    // One colour: through the 2/3 point when that's nearer than a plain endpoint.
    consider(Pack565(lo[0], lo[1], lo[2]), Pack565(lo[0], lo[1], lo[2]));
    if (!three) {
      const SingleFit r = table5[lo[0]], g = table6[lo[1]], b = table5[lo[2]];
      u16 c0 = u16(r.e0 << 11 | g.e0 << 5 | b.e0), c1 = u16(r.e1 << 11 | g.e1 << 5 | b.e1);
      // Entry 2 is 2/3 of c0; after a swap it's entry 3, which MatchColours finds.
      consider(c0, c1);
    }
    return best;
  }
  // The colours' main axis (power iteration on the covariance), from the widest channel.
  double cov[6] = {0, 0, 0, 0, 0, 0};
  for (int n = 0; n < 16; ++n) {
    if (!use[n]) continue;
    const double r = px[n][0] - mean[0], g = px[n][1] - mean[1], b = px[n][2] - mean[2];
    cov[0] += r * r, cov[1] += r * g, cov[2] += r * b, cov[3] += g * g, cov[4] += g * b,
        cov[5] += b * b;
  }
  double axis[3] = {double(hi[0] - lo[0]), double(hi[1] - lo[1]), double(hi[2] - lo[2])};
  for (int it = 0; it < 8; ++it) {
    const double x = cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2];
    const double y = cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2];
    const double z = cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2];
    const double len = std::max({std::abs(x), std::abs(y), std::abs(z)});
    if (len < 1e-9) break;
    axis[0] = x / len, axis[1] = y / len, axis[2] = z / len;
  }
  int min_n = -1, max_n = -1;
  double min_d = 1e30, max_d = -1e30;
  for (int n = 0; n < 16; ++n) {
    if (!use[n]) continue;
    const double d = px[n][0] * axis[0] + px[n][1] * axis[1] + px[n][2] * axis[2];
    if (d < min_d) min_d = d, min_n = n;
    if (d > max_d) max_d = d, max_n = n;
  }
  u16 c0 = Pack565(px[max_n][0], px[max_n][1], px[max_n][2]);
  u16 c1 = Pack565(px[min_n][0], px[min_n][1], px[min_n][2]);
  consider(c0, c1);
  consider(Pack565(hi[0], hi[1], hi[2]), Pack565(lo[0], lo[1], lo[2]));
  // Refine: least squares for the endpoints given the current indices, twice.
  for (int it = 0; it < 2; ++it) {
    const ColourBlock cur = best;
    const bool four = !three;
    static constexpr double kFour[4] = {1.0, 0.0, 2.0 / 3.0, 1.0 / 3.0};
    static constexpr double kThree[4] = {1.0, 0.0, 0.5, 0.0};
    double aa = 0, ab = 0, bb = 0, ax[3] = {0, 0, 0}, bx[3] = {0, 0, 0};
    for (int n = 0; n < 16; ++n) {
      if (!use[n]) continue;
      const int k = (cur.lut >> (2 * n)) & 3;
      const double w = four ? kFour[k] : kThree[k], v = 1.0 - w;
      aa += w * w, ab += w * v, bb += v * v;
      for (int c = 0; c < 3; ++c) ax[c] += w * px[n][c], bx[c] += v * px[n][c];
    }
    const double det = aa * bb - ab * ab;
    if (std::abs(det) < 1e-9) break;
    int e0[3], e1[3];
    for (int c = 0; c < 3; ++c) {
      e0[c] = std::clamp(int(std::lround((ax[c] * bb - bx[c] * ab) / det)), 0, 255);
      e1[c] = std::clamp(int(std::lround((bx[c] * aa - ax[c] * ab) / det)), 0, 255);
    }
    consider(Pack565(e0[0], e0[1], e0[2]), Pack565(e1[0], e1[1], e1[2]));
    if (best.c0 == cur.c0 && best.c1 == cur.c1) break;
  }
  return best;
}

int AlphaError(const std::array<int, 8>& pal, const u8 px[16][4], u64& bits) {
  bits = 0;
  int total = 0;
  for (int n = 0; n < 16; ++n) {
    int best = 0, best_err = std::abs(pal[0] - px[n][3]);
    for (int k = 1; k < 8; ++k) {
      const int e = std::abs(pal[k] - px[n][3]);
      if (e < best_err) best_err = e, best = k;
    }
    bits |= u64(best) << (3 * n);
    total += best_err * best_err;
  }
  return total;
}

void EncodeAlpha(const u8 px[16][4], u8* out) {
  int lo = 255, hi = 0, lo6 = 255, hi6 = 0;
  for (int n = 0; n < 16; ++n) {
    const int a = px[n][3];
    lo = std::min(lo, a), hi = std::max(hi, a);
    if (a != 0 && a != 255) lo6 = std::min(lo6, a), hi6 = std::max(hi6, a);
  }
  u64 bits8 = 0, bits6 = 0;
  const int err8 = AlphaError(AlphaPalette(hi, lo), px, bits8);
  if (lo6 > hi6) lo6 = hi6 = 0;
  const int err6 = AlphaError(AlphaPalette(lo6, hi6), px, bits6);
  const bool six = err6 < err8;
  out[0] = u8(six ? lo6 : hi), out[1] = u8(six ? hi6 : lo);
  const u64 bits = six ? bits6 : bits8;
  for (int k = 0; k < 6; ++k) out[2 + k] = u8(bits >> (8 * k));
}

void PutColourBlock(const ColourBlock& b, u8* out) {
  out[0] = u8(b.c0), out[1] = u8(b.c0 >> 8), out[2] = u8(b.c1), out[3] = u8(b.c1 >> 8);
  for (int k = 0; k < 4; ++k) out[4 + k] = u8(b.lut >> (8 * k));
}

// One block, standard layout.
void EncodeBlock(const u8 px[16][4], TexelFormat format, u8* out) {
  bool use[16];
  if (format == TexelFormat::kDxt5) {
    std::fill(std::begin(use), std::end(use), true);
    EncodeAlpha(px, out);
    PutColourBlock(EncodeColours(px, use, false), out + 8);
    return;
  }
  bool transparent = false;
  for (int n = 0; n < 16; ++n) {
    use[n] = px[n][3] >= 128;
    transparent |= !use[n];
  }
  PutColourBlock(EncodeColours(px, use, transparent), out);
}

void Swap16(u8* block, int bytes) {
  for (int k = 0; k < bytes; k += 2) std::swap(block[k], block[k + 1]);
}

std::vector<u8> Encode(const Rgba& picture, const Rgba* before, TexelFormat format,
                       std::span<const u8> original) {
  std::vector<u8> out(original.begin(), original.end());
  const int w = picture.width, h = picture.height;
  if (format == TexelFormat::k8888) {
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        const u8* p = picture.At(x, y);
        if (before && std::memcmp(p, before->At(x, y), 4) == 0) continue;
        const size_t at = size_t(TiledIndex(x, y, w, 2)) * 4;
        if (at + 4 > out.size()) continue;
        out[at] = p[3], out[at + 1] = p[0], out[at + 2] = p[1], out[at + 3] = p[2];
      }
    }
    return out;
  }
  const int bytes = BlockBytes(format);
  for (int by = 0; by < h / 4; ++by) {
    for (int bx = 0; bx < w / 4; ++bx) {
      u8 px[16][4];
      bool changed = before == nullptr;
      for (int n = 0; n < 16; ++n) {
        const u8* p = picture.At(bx * 4 + n % 4, by * 4 + n / 4);
        std::memcpy(px[n], p, 4);
        if (!changed && std::memcmp(p, before->At(bx * 4 + n % 4, by * 4 + n / 4), 4) != 0) {
          changed = true;
        }
      }
      if (!changed) continue;
      const size_t at = size_t(TiledIndex(bx, by, w / 4, LogBlockBytes(format))) * bytes;
      if (at + bytes > out.size()) continue;
      u8 block[16];
      EncodeBlock(px, format, block);
      Swap16(block, bytes);
      std::memcpy(out.data() + at, block, bytes);
    }
  }
  return out;
}

// --- Pillow's box blur (BoxBlur.c), one line of bytes ---------------------------------------------

void LineBoxBlur(u8* out, const u8* in, int lastx, int radius, int edge_a, int edge_b, u32 ww,
                 u32 fw) {
  u32 acc = in[0] * u32(radius + 1);
  for (int x = 0; x < edge_a - 1; ++x) acc += in[x];
  acc += in[lastx] * u32(radius - edge_a + 1);
  auto save = [&](int x, int left, int right) {
    const u32 bulk = acc * ww + (u32(in[left]) + in[right]) * fw;
    out[x] = u8((bulk + (1u << 23)) >> 24);
  };
  if (edge_a <= edge_b) {
    for (int x = 0; x < edge_a; ++x) {
      acc += in[x + radius] - in[0];
      save(x, 0, x + radius + 1);
    }
    for (int x = edge_a; x < edge_b; ++x) {
      acc += in[x + radius] - in[x - radius - 1];
      save(x, x - radius - 1, x + radius + 1);
    }
    for (int x = edge_b; x <= lastx; ++x) {
      acc += in[lastx] - in[x - radius - 1];
      save(x, x - radius - 1, lastx);
    }
  } else {
    for (int x = 0; x < edge_b; ++x) {
      acc += in[x + radius] - in[0];
      save(x, 0, x + radius + 1);
    }
    for (int x = edge_b; x < edge_a; ++x) {
      acc += in[lastx] - in[0];
      save(x, 0, lastx);
    }
    for (int x = edge_a; x <= lastx; ++x) {
      acc += in[lastx] - in[x - radius - 1];
      save(x, x - radius - 1, lastx);
    }
  }
}

// One horizontal pass over rows of `width` bytes (a picture, or its transpose).
void HorizontalBoxBlur(std::vector<u8>& data, int width, int height, float float_radius) {
  const int radius = int(float_radius);
  const u32 ww = u32(float(1u << 24) / (float_radius * 2 + 1));  // in float, as Pillow has it
  const u32 fw = ((1u << 24) - u32(radius * 2 + 1) * ww) / 2;
  const int edge_a = std::min(radius + 1, width);
  const int edge_b = std::max(width - radius - 1, 0);
  std::vector<u8> line(width);
  for (int y = 0; y < height; ++y) {
    u8* row = data.data() + size_t(y) * width;
    LineBoxBlur(line.data(), row, width - 1, radius, edge_a, edge_b, ww, fw);
    std::memcpy(row, line.data(), width);
  }
}

std::vector<u8> Transpose(const std::vector<u8>& data, int width, int height) {
  std::vector<u8> out(data.size());
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) out[size_t(x) * height + y] = data[size_t(y) * width + x];
  }
  return out;
}

// --- OpenCV's Telea inpainting (photo/src/inpaint.cpp) --------------------------------------------

constexpr u8 kKnown = 0, kBand = 1, kInside = 2, kChange = 3;

// OpenCV's CvPriorityQueueFloat: the least T first, equal T in the order they came.
class Heap {
 public:
  void Push(int i, int j, float t) { q_.emplace(t, seq_++, i, j); }
  bool Pop(int& i, int& j) {
    if (q_.empty()) return false;
    std::tie(std::ignore, std::ignore, i, j) = q_.top();
    q_.pop();
    return true;
  }
  void Add(const Plane<u8>& band) {
    for (int i = 0; i < band.height; ++i) {
      for (int j = 0; j < band.width; ++j) {
        if (band.At(j, i) != 0) Push(i, j, 0.0f);
      }
    }
  }

 private:
  using Item = std::tuple<float, u64, int, int>;
  std::priority_queue<Item, std::vector<Item>, std::greater<Item>> q_;
  u64 seq_ = 0;
};

// (i, j) are rows and columns of the padded planes, as OpenCV has them.
float Solve(int i1, int j1, int i2, int j2, const Plane<u8>& f, const Plane<float>& t) {
  const double a11 = t.At(j1, i1), a22 = t.At(j2, i2), m12 = std::min(a11, a22);
  double sol;
  if (f.At(j1, i1) != kInside) {
    if (f.At(j2, i2) != kInside) {
      sol = std::abs(a11 - a22) >= 1.0 ? 1 + m12
                                       : (a11 + a22 + std::sqrt(2 - (a11 - a22) * (a11 - a22))) * 0.5;
    } else {
      sol = 1 + a11;
    }
  } else if (f.At(j2, i2) != kInside) {
    sol = 1 + a22;
  } else {
    sol = 1 + m12;
  }
  return float(sol);
}

float Min4(float a, float b, float c, float d) { return std::min(std::min(a, b), std::min(c, d)); }

void CalcFmm(Plane<u8>& f, Plane<float>& t, Heap& heap, bool negate) {
  int ii = 0, jj = 0;
  while (heap.Pop(ii, jj)) {
    f.At(jj, ii) = negate ? kChange : kKnown;
    for (int q = 0; q < 4; ++q) {
      const int i = q == 0 ? ii - 1 : q == 2 ? ii + 1 : ii;
      const int j = q == 1 ? jj - 1 : q == 3 ? jj + 1 : jj;
      if (i <= 0 || j <= 0 || i > f.height || j > f.width) continue;
      if (i >= f.height || j >= f.width) continue;  // OpenCV reads one past here; nothing is there
      if (f.At(j, i) == kInside) {
        const float dist = Min4(Solve(i - 1, j, i, j - 1, f, t), Solve(i + 1, j, i, j - 1, f, t),
                                Solve(i - 1, j, i, j + 1, f, t), Solve(i + 1, j, i, j + 1, f, t));
        t.At(j, i) = dist;
        f.At(j, i) = kBand;
        heap.Push(i, j, dist);
      }
    }
  }
  if (negate) {
    for (int i = 0; i < f.height; ++i) {
      for (int j = 0; j < f.width; ++j) {
        if (f.At(j, i) == kChange) {
          f.At(j, i) = kKnown;
          t.At(j, i) = -t.At(j, i);
        }
      }
    }
  }
}

}  // namespace

u32 TiledIndex(u32 x, u32 y, u32 width, u32 log_bpp) {
  const u32 aligned = (width + 31) & ~31u;
  const u32 macro = ((x >> 5) + (y >> 5) * (aligned >> 5)) << (log_bpp + 7);
  const u32 micro = ((x & 7) + ((y & 6) << 2)) << log_bpp;
  const u32 off = macro + ((micro & ~15u) << 1) + (micro & 15) + ((y & 8) << (3 + log_bpp)) +
                  ((y & 1) << 4);
  return (((off & ~511u) << 3) + ((off & 448) << 2) + (off & 63) + ((y & 16) << 7) +
          ((((y & 8) >> 2) + (x >> 3)) & 3) * 64) >>
         log_bpp;
}

size_t TexelBytes(int width, int height, TexelFormat format) {
  switch (format) {
    case TexelFormat::kDxt1: return size_t(width) * height / 2;
    case TexelFormat::kDxt5: return size_t(width) * height;
    case TexelFormat::k8888: return size_t(width) * height * 4;
  }
  return 0;
}

Rgba DecodeTexels(std::span<const u8> texels, int width, int height, TexelFormat format) {
  Rgba out(width, height);
  if (format == TexelFormat::k8888) {
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        const size_t at = size_t(TiledIndex(x, y, width, 2)) * 4;
        if (at + 4 > texels.size()) continue;
        u8* p = out.At(x, y);
        p[0] = texels[at + 1], p[1] = texels[at + 2], p[2] = texels[at + 3], p[3] = texels[at];
      }
    }
    return out;
  }
  const int bytes = BlockBytes(format);
  for (int by = 0; by < height / 4; ++by) {
    for (int bx = 0; bx < width / 4; ++bx) {
      const size_t at = size_t(TiledIndex(bx, by, width / 4, LogBlockBytes(format))) * bytes;
      if (at + bytes > texels.size()) continue;
      u8 block[16];
      std::memcpy(block, texels.data() + at, bytes);
      Swap16(block, bytes);
      u8 px[16][4];
      if (format == TexelFormat::kDxt5) {
        DecodeColourBlock(block + 8, false, px);
        DecodeAlphaBlock(block, px);
      } else {
        DecodeColourBlock(block, true, px);
      }
      for (int n = 0; n < 16; ++n) std::memcpy(out.At(bx * 4 + n % 4, by * 4 + n / 4), px[n], 4);
    }
  }
  return out;
}

std::vector<u8> EncodeTexels(const Rgba& picture, TexelFormat format,
                             std::span<const u8> original) {
  return Encode(picture, nullptr, format, original);
}

std::vector<u8> EncodeChangedBlocks(const Rgba& picture, const Rgba& before, TexelFormat format,
                                    std::span<const u8> original) {
  return Encode(picture, &before, format, original);
}

void AlphaComposite(Rgba& dst, const Rgba& src, int x0, int y0) {
  constexpr u32 kPrecision = 7;
  auto div255 = [](u32 a) { return ((a >> 8) + a) >> 8; };
  for (int y = 0; y < src.height; ++y) {
    const int dy = y0 + y;
    if (dy < 0 || dy >= dst.height) continue;
    for (int x = 0; x < src.width; ++x) {
      const int dx = x0 + x;
      if (dx < 0 || dx >= dst.width) continue;
      const u8* s = src.At(x, y);
      u8* d = dst.At(dx, dy);
      if (s[3] == 0) continue;
      const u32 blend = u32(d[3]) * (255 - s[3]);
      const u32 outa255 = u32(s[3]) * 255 + blend;
      const u32 coef1 = u32(s[3]) * 255 * 255 * (1u << kPrecision) / outa255;
      const u32 coef2 = 255 * (1u << kPrecision) - coef1;
      for (int c = 0; c < 3; ++c) {
        const u32 tmp = s[c] * coef1 + d[c] * coef2;
        d[c] = u8(div255(tmp + (0x80u << kPrecision)) >> kPrecision);
      }
      d[3] = u8(div255(outa255 + 0x80));
    }
  }
}

void GaussianBlur(Plane<u8>& plane, float radius) {
  constexpr int kPasses = 3;
  // Pillow's box radius for a Gaussian of this radius (_gaussian_blur_radius).
  const float sigma2 = radius * radius / kPasses;
  const float big_l = float(std::sqrt(12.0 * sigma2 + 1.0));
  const float l = float(std::floor((big_l - 1.0) / 2.0));
  float a = (2 * l + 1) * (l * (l + 1) - 3 * sigma2);
  a /= 6 * (sigma2 - (l + 1) * (l + 1));
  const float box = l + a;
  for (int i = 0; i < kPasses; ++i) HorizontalBoxBlur(plane.v, plane.width, plane.height, box);
  std::vector<u8> t = Transpose(plane.v, plane.width, plane.height);
  for (int i = 0; i < kPasses; ++i) HorizontalBoxBlur(t, plane.height, plane.width, box);
  plane.v = Transpose(t, plane.height, plane.width);
}

namespace {

// Resample.c: each output's first input and its 8-bit fixed-point weights (precompute_coeffs,
// normalize_coeffs_8bpc), for the Lanczos filter.
constexpr int kResampleBits = 32 - 8 - 2;

struct ResampleCoeffs {
  std::vector<int> first;
  std::vector<std::vector<int>> weights;
};

double Sinc(double x) {
  if (x == 0.0) return 1.0;
  x *= 3.14159265358979323846;
  return std::sin(x) / x;
}

double Lanczos(double x) { return -3.0 <= x && x < 3.0 ? Sinc(x) * Sinc(x / 3.0) : 0.0; }

ResampleCoeffs LanczosCoeffs(int in_size, int out_size) {
  const double scale = double(in_size) / out_size;
  const double filter_scale = scale < 1.0 ? 1.0 : scale;
  const double support = 3.0 * filter_scale;
  ResampleCoeffs out;
  for (int xx = 0; xx < out_size; ++xx) {
    const double center = (xx + 0.5) * scale;
    const double ss = 1.0 / filter_scale;
    int xmin = int(center - support + 0.5);
    if (xmin < 0) xmin = 0;
    int xmax = int(center + support + 0.5);
    if (xmax > in_size) xmax = in_size;
    xmax -= xmin;
    std::vector<double> k(size_t(std::max(xmax, 0)));
    double ww = 0.0;
    for (int x = 0; x < xmax; ++x) {
      k[x] = Lanczos((x + xmin - center + 0.5) * ss);
      ww += k[x];
    }
    std::vector<int> ki(k.size());
    for (size_t x = 0; x < k.size(); ++x) {
      const double v = ww != 0.0 ? k[x] / ww : k[x];
      ki[x] = v < 0 ? int(-0.5 + v * (1 << kResampleBits)) : int(0.5 + v * (1 << kResampleBits));
    }
    out.first.push_back(xmin);
    out.weights.push_back(std::move(ki));
  }
  return out;
}

u8 Clip8(int64_t v) {
  if (v >= (int64_t(1) << kResampleBits << 8)) return 255;
  if (v <= 0) return 0;
  return u8(v >> kResampleBits);
}

}  // namespace

Rgba ResizeLanczos(const Rgba& src, int width, int height) {
  Rgba pre = src;  // RGBA -> RGBa (MULDIV255)
  for (size_t i = 0; i < pre.px.size(); i += 4) {
    for (int c = 0; c < 3; ++c) {
      const u32 t = u32(pre.px[i + c]) * pre.px[i + 3] + 128;
      pre.px[i + c] = u8(((t >> 8) + t) >> 8);
    }
  }
  const ResampleCoeffs h = LanczosCoeffs(src.width, width), v = LanczosCoeffs(src.height, height);
  const int first_row = v.first.front();
  const int last_row = v.first.back() + int(v.weights.back().size());
  Rgba mid(width, last_row - first_row);
  for (int y = 0; y < mid.height; ++y) {
    for (int x = 0; x < width; ++x) {
      for (int c = 0; c < 4; ++c) {
        int64_t ss = int64_t(1) << (kResampleBits - 1);
        for (size_t k = 0; k < h.weights[x].size(); ++k) {
          ss += int64_t(pre.At(h.first[x] + int(k), y + first_row)[c]) * h.weights[x][k];
        }
        mid.At(x, y)[c] = Clip8(ss);
      }
    }
  }
  Rgba out(width, height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      for (int c = 0; c < 4; ++c) {
        int64_t ss = int64_t(1) << (kResampleBits - 1);
        for (size_t k = 0; k < v.weights[y].size(); ++k) {
          ss += int64_t(mid.At(x, v.first[y] - first_row + int(k))[c]) * v.weights[y][k];
        }
        out.At(x, y)[c] = Clip8(ss);
      }
    }
  }
  for (size_t i = 0; i < out.px.size(); i += 4) {  // RGBa -> RGBA (rgbA2rgba)
    const u32 a = out.px[i + 3];
    if (a == 0 || a == 255) continue;
    for (int c = 0; c < 3; ++c) out.px[i + c] = u8(std::min(255u, 255u * out.px[i + c] / a));
  }
  return out;
}

namespace {

// OpenCV's computeResizeAreaTab: (output, input, weight) along one axis.
struct AreaWeight {
  int out, in;
  float weight;
};

std::vector<AreaWeight> AreaTable(int in_size, int out_size, double scale) {
  std::vector<AreaWeight> tab;
  for (int dx = 0; dx < out_size; ++dx) {
    const double fsx1 = dx * scale, fsx2 = fsx1 + scale;
    const double cell = std::min(scale, in_size - fsx1);
    int sx1 = int(std::ceil(fsx1)), sx2 = int(std::floor(fsx2));
    sx2 = std::min(sx2, in_size - 1);
    sx1 = std::min(sx1, sx2);
    if (sx1 - fsx1 > 1e-3) tab.push_back({dx, sx1 - 1, float((sx1 - fsx1) / cell)});
    for (int sx = sx1; sx < sx2; ++sx) tab.push_back({dx, sx, float(1.0 / cell)});
    if (fsx2 - sx2 > 1e-3) {
      tab.push_back({dx, sx2, float(std::min(std::min(fsx2 - sx2, 1.0), cell) / cell)});
    }
  }
  return tab;
}

// resizeGeneric_'s linear coefficients in area mode (growing): input and weights per output.
struct LinearWeight {
  int in;
  float w0, w1;
};

std::vector<LinearWeight> AreaLinear(int in_size, int out_size, double inv_scale, double scale) {
  std::vector<LinearWeight> out;
  for (int d = 0; d < out_size; ++d) {
    int s = int(std::floor(d * scale));
    float f = float((d + 1) - (s + 1) * inv_scale);
    f = f <= 0 ? 0.f : f - std::floor(f);
    if (s >= in_size - 1) f = 0.f, s = in_size - 1;
    out.push_back({s, 1.f - f, f});
  }
  return out;
}

}  // namespace

Plane<float> ResizeArea(const Plane<float>& src, int width, int height) {
  const double inv_x = double(width) / src.width, inv_y = double(height) / src.height;
  const double scale_x = 1.0 / inv_x, scale_y = 1.0 / inv_y;
  Plane<float> out(width, height);
  if (scale_x >= 1 && scale_y >= 1) {
    const std::vector<AreaWeight> xt = AreaTable(src.width, width, scale_x);
    const std::vector<AreaWeight> yt = AreaTable(src.height, height, scale_y);
    std::vector<float> sum(width, 0.f), buf(width);
    int prev = yt.front().out;
    for (const AreaWeight& row : yt) {
      std::fill(buf.begin(), buf.end(), 0.f);
      for (const AreaWeight& col : xt) buf[col.out] += src.At(col.in, row.in) * col.weight;
      if (row.out != prev) {
        for (int x = 0; x < width; ++x) {
          out.At(x, prev) = sum[x];
          sum[x] = row.weight * buf[x];
        }
        prev = row.out;
      } else {
        for (int x = 0; x < width; ++x) sum[x] += row.weight * buf[x];
      }
    }
    for (int x = 0; x < width; ++x) out.At(x, prev) = sum[x];
    return out;
  }
  const std::vector<LinearWeight> xw = AreaLinear(src.width, width, inv_x, scale_x);
  const std::vector<LinearWeight> yw = AreaLinear(src.height, height, inv_y, scale_y);
  auto row = [&](int y, std::vector<float>& r) {
    for (int x = 0; x < width; ++x) {
      const LinearWeight& w = xw[x];
      r[x] = src.At(w.in, y) * w.w0 + src.At(std::min(w.in + 1, src.width - 1), y) * w.w1;
    }
  };
  std::vector<float> r0(width), r1(width);
  for (int y = 0; y < height; ++y) {
    row(yw[y].in, r0);
    row(std::min(yw[y].in + 1, src.height - 1), r1);
    for (int x = 0; x < width; ++x) out.At(x, y) = r0[x] * yw[y].w0 + r1[x] * yw[y].w1;
  }
  return out;
}

void Bleed(Rgba& picture) {
  const int w = picture.width, h = picture.height;
  Plane<u8> pre[3] = {{w, h}, {w, h}, {w, h}}, alpha(w, h);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const u8* p = picture.At(x, y);
      const double a = double(p[3]) / 255;
      for (int c = 0; c < 3; ++c) pre[c].At(x, y) = u8(std::clamp(double(p[c]) * a, 0.0, 255.0));
      alpha.At(x, y) = u8(a * 255);
    }
  }
  for (auto& plane : pre) GaussianBlur(plane, 6.0f);
  GaussianBlur(alpha, 6.0f);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      u8* p = picture.At(x, y);
      if (p[3] > 0) continue;
      const double blur_a = double(alpha.At(x, y)) / 255;
      for (int c = 0; c < 3; ++c) {
        const double fill = blur_a > 1e-3 ? double(pre[c].At(x, y)) / std::max(blur_a, 1e-3) : 0;
        p[c] = u8(std::clamp(fill, 0.0, 255.0));
      }
    }
  }
}

Plane<u8> Dilate(const Plane<u8>& mask, int radius) {
  const int w = mask.width, h = mask.height;
  Plane<u8> rows(w, h), out(w, h);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      u8 m = 0;
      for (int k = std::max(0, x - radius); k <= std::min(w - 1, x + radius); ++k) {
        m = std::max(m, mask.At(k, y));
      }
      rows.At(x, y) = m;
    }
  }
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      u8 m = 0;
      for (int k = std::max(0, y - radius); k <= std::min(h - 1, y + radius); ++k) {
        m = std::max(m, rows.At(x, k));
      }
      out.At(x, y) = m;
    }
  }
  return out;
}

Plane<float> WarpAffine(const Plane<float>& src, const double m[6], int width, int height) {
  // OpenCV 5's warpAffine (INTER_LINEAR, a constant 0 border): the matrix inverted as
  // invertAffineTransform does, each texel's source in doubles, then a float blend. Checked against
  // cv2 5.1 on the art's own matrices: 97% exact, at most 3e-5 off (2026-12-20). OpenCV 4 rounded
  // the source to 1/32 of a texel instead.
  double d = m[0] * m[4] - m[1] * m[3];
  d = d != 0 ? 1.0 / d : 0.0;
  const double a11 = m[4] * d, a22 = m[0] * d, a12 = -m[1] * d, a21 = -m[3] * d;
  const double b1 = -a11 * m[2] - a12 * m[5], b2 = -a21 * m[2] - a22 * m[5];
  auto sample = [&](int x, int y) {
    return x >= 0 && y >= 0 && x < src.width && y < src.height ? src.At(x, y) : 0.0f;
  };
  Plane<float> out(width, height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const double fx = a11 * x + a12 * y + b1, fy = a21 * x + a22 * y + b2;
      const double flx = std::floor(fx), fly = std::floor(fy);
      if (flx > src.width || fly > src.height || flx < -2.0 || fly < -2.0) continue;
      const int sx = int(flx), sy = int(fly);
      const float tx = float(fx - flx), ty = float(fy - fly);
      const float p00 = sample(sx, sy), p01 = sample(sx + 1, sy);
      const float p10 = sample(sx, sy + 1), p11 = sample(sx + 1, sy + 1);
      const float v0 = p00 + tx * (p01 - p00), v1 = p10 + tx * (p11 - p10);
      out.At(x, y) = v0 + ty * (v1 - v0);
    }
  }
  return out;
}

void InpaintTelea(Rgba& picture, const Plane<u8>& inpaint_mask, int radius) {
  const int rows = picture.height, cols = picture.width;
  const int range = std::clamp(radius, 1, 100);
  const int erows = rows + 2, ecols = cols + 2;
  // The planes are a texel bigger all round; OpenCV's (row, column) is (y, x) here.
  Plane<u8> mask(ecols, erows, kKnown);
  Plane<float> t(ecols, erows, 1.0e6f);
  for (int i = 0; i < rows; ++i) {
    for (int j = 0; j < cols; ++j) {
      if (inpaint_mask.At(j, i) != 0) mask.At(j + 1, i + 1) = kInside;
    }
  }
  auto clear_border = [](Plane<u8>& p) {
    for (int j = 0; j < p.width; ++j) p.At(j, 0) = p.At(j, p.height - 1) = 0;
    for (int i = 0; i < p.height; ++i) p.At(0, i) = p.At(p.width - 1, i) = 0;
  };
  clear_border(mask);
  // The narrow band: the mask dilated by a cross, less the mask.
  Plane<u8> band(ecols, erows, 0);
  for (int i = 0; i < erows; ++i) {
    for (int j = 0; j < ecols; ++j) {
      u8 v = mask.At(j, i);
      if (i > 0) v = std::max(v, mask.At(j, i - 1));
      if (i + 1 < erows) v = std::max(v, mask.At(j, i + 1));
      if (j > 0) v = std::max(v, mask.At(j - 1, i));
      if (j + 1 < ecols) v = std::max(v, mask.At(j + 1, i));
      band.At(j, i) = u8(std::max(0, int(v) - int(mask.At(j, i))));
    }
  }
  clear_border(band);
  Heap heap;
  heap.Add(band);
  for (size_t k = 0; k < t.v.size(); ++k) {
    if (band.v[k]) t.v[k] = 0.0f;
  }
  // Distances outside the mask, up to `range` texels away, negative (OpenCV's "out" pass).
  Plane<u8> out = Dilate(mask, range);
  for (size_t k = 0; k < out.v.size(); ++k) {
    const int o = std::max(0, int(out.v[k]) - int(mask.v[k]));
    out.v[k] = u8(std::max(0, o - int(band.v[k])));
  }
  clear_border(out);
  Heap out_heap;
  out_heap.Add(band);
  CalcFmm(out, t, out_heap, true);

  // Telea's march into the mask (icvTeleaInpaintFMM), colour by colour.
  auto px = [&](int i, int j, int c) -> u8& { return picture.At(j, i)[c]; };
  int ii = 0, jj = 0;
  while (heap.Pop(ii, jj)) {
    mask.At(jj, ii) = kKnown;
    for (int q = 0; q < 4; ++q) {
      const int i = q == 0 ? ii - 1 : q == 2 ? ii + 1 : ii;
      const int j = q == 1 ? jj - 1 : q == 3 ? jj + 1 : jj;
      if (i <= 0 || j <= 0 || i > erows - 1 || j > ecols - 1) continue;
      if (mask.At(j, i) != kInside) continue;
      const float dist = Min4(Solve(i - 1, j, i, j - 1, mask, t), Solve(i + 1, j, i, j - 1, mask, t),
                              Solve(i - 1, j, i, j + 1, mask, t), Solve(i + 1, j, i, j + 1, mask, t));
      t.At(j, i) = dist;
      float grad_tx, grad_ty;
      if (mask.At(j + 1, i) != kInside) {
        grad_tx = mask.At(j - 1, i) != kInside ? (t.At(j + 1, i) - t.At(j - 1, i)) * 0.5f
                                                : t.At(j + 1, i) - t.At(j, i);
      } else {
        grad_tx = mask.At(j - 1, i) != kInside ? t.At(j, i) - t.At(j - 1, i) : 0.0f;
      }
      if (mask.At(j, i + 1) != kInside) {
        grad_ty = mask.At(j, i - 1) != kInside ? (t.At(j, i + 1) - t.At(j, i - 1)) * 0.5f
                                                : t.At(j, i + 1) - t.At(j, i);
      } else {
        grad_ty = mask.At(j, i - 1) != kInside ? t.At(j, i) - t.At(j, i - 1) : 0.0f;
      }
      for (int color = 0; color <= 2; ++color) {
        float ia = 0, jx = 0, jy = 0, s = 1.0e-20f;
        for (int k = i - range; k <= i + range; ++k) {
          const int km = k - 1 + (k == 1), kp = k - 1 - (k == erows - 2);
          for (int l = j - range; l <= j + range; ++l) {
            const int lm = l - 1 + (l == 1), lp = l - 1 - (l == ecols - 2);
            if (!(k > 0 && l > 0 && k < erows - 1 && l < ecols - 1)) continue;
            if (mask.At(l, k) == kInside || (l - j) * (l - j) + (k - i) * (k - i) > range * range) {
              continue;
            }
            const float ry = float(i - k), rx = float(j - l);
            const float len2 = rx * rx + ry * ry;
            const float dst = float(1.0 / (len2 * std::sqrt(double(len2))));
            const float lev = float(1.0 / (1 + std::fabs(t.At(l, k) - t.At(j, i))));
            float dir = rx * grad_tx + ry * grad_ty;
            if (std::fabs(dir) <= 0.01) dir = 0.000001f;
            const float w = float(std::fabs(dst * lev * dir));
            float gix, giy;
            if (mask.At(l + 1, k) != kInside) {
              gix = mask.At(l - 1, k) != kInside
                        ? float(px(km, lp + 1, color) - px(km, lm - 1, color)) * 2.0f
                        : float(px(km, lp + 1, color) - px(km, lm, color));
            } else {
              gix = mask.At(l - 1, k) != kInside ? float(px(km, lp, color) - px(km, lm - 1, color))
                                                  : 0.0f;
            }
            if (mask.At(l, k + 1) != kInside) {
              giy = mask.At(l, k - 1) != kInside
                        ? float(px(kp + 1, lm, color) - px(km - 1, lm, color)) * 2.0f
                        : float(px(kp + 1, lm, color) - px(km, lm, color));
            } else {
              giy = mask.At(l, k - 1) != kInside ? float(px(kp, lm, color) - px(km - 1, lm, color))
                                                  : 0.0f;
            }
            ia += w * float(px(km, lm, color));
            jx -= w * (gix * rx);
            jy -= w * (giy * ry);
            s += w;
          }
        }
        const float sat =
            float(ia / s + (jx + jy) / (std::sqrt(jx * jx + jy * jy) + 1.0e-20f) + 0.5f);
        px(i - 1, j - 1, color) = u8(std::clamp(int(std::nearbyint(sat)), 0, 255));
      }
      mask.At(j, i) = kBand;
      heap.Push(i, j, dist);
    }
  }
}

}  // namespace nhllegacy::image
