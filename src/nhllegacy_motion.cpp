// nhllegacy - ReXGlue Recompiled Project
//
// Motion-compensated midpoint frames for the movies. See nhllegacy_motion.h.

#include "nhllegacy_motion.h"

#include <emmintrin.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <execution>
#include <numeric>
#include <vector>

namespace nhllegacy::motion {

namespace {

constexpr int kBlock = 16;    // block size at full size; 8 at level 1, 4 at level 2
constexpr int kRange2 = 12;   // full search at level 2: +/-12 there is +/-48 px of d, 96 px of motion
constexpr int kMargin0 = 64;  // edge-replicated border of each level, enough for any vector
constexpr int kMargin1 = 32;
constexpr int kMargin2 = 16;
constexpr int kDoubtClamp = 8;      // a moved value pulled back further than this is doubtful
constexpr int kClampMargin = 8;     // how far a moved value may go past both frames' 3x3 range
constexpr int kStill = 4;           // mean difference per pixel at or under which a pixel stays put
constexpr int kOtherBlock = 48;     // 3x3 difference a farther block's vector must save to be picked

// One plane with an edge-replicated border, so block reads never need a bounds check.
struct Img {
  int w = 0, h = 0, m = 0, stride = 0;
  std::vector<uint8_t> buf;

  void Resize(int width, int height, int margin) {
    if (w == width && h == height && m == margin) return;
    w = width;
    h = height;
    m = margin;
    stride = (w + 2 * m + 15) & ~15;
    buf.assign(static_cast<size_t>(stride) * (h + 2 * m), 0);
  }
  uint8_t* Row(int y) { return buf.data() + static_cast<ptrdiff_t>(y + m) * stride + m; }
  const uint8_t* Row(int y) const {
    return buf.data() + static_cast<ptrdiff_t>(y + m) * stride + m;
  }
  const uint8_t* At(int x, int y) const { return Row(y) + x; }

  void Load(const Plane& p) {
    for (int y = 0; y < h; ++y)
      std::memcpy(Row(y), p.data + static_cast<ptrdiff_t>(y) * p.stride, w);
    PadEdges();
  }

  // Half size, each pixel the rounded mean of a 2x2 square.
  void Downsample(const Img& src) {
    for (int y = 0; y < h; ++y) {
      const uint8_t* r0 = src.Row(2 * y);
      const uint8_t* r1 = src.Row(2 * y + 1);
      uint8_t* out = Row(y);
      for (int x = 0; x < w; ++x)
        out[x] = static_cast<uint8_t>((r0[2 * x] + r0[2 * x + 1] + r1[2 * x] + r1[2 * x + 1] + 2) >> 2);
    }
    PadEdges();
  }

  void PadEdges() {
    for (int y = 0; y < h; ++y) {
      uint8_t* r = Row(y);
      std::memset(r - m, r[0], m);
      std::memset(r + w, r[w - 1], stride - m - w);
    }
    for (int y = 1; y <= m; ++y) {
      std::memcpy(Row(-y) - m, Row(0) - m, stride);
      std::memcpy(Row(h - 1 + y) - m, Row(h - 1) - m, stride);
    }
  }
};

struct Vec {
  int x = 0, y = 0;
};

inline int Sad8x8(const uint8_t* a, const uint8_t* b, int stride) {
  __m128i acc = _mm_setzero_si128();
  for (int r = 0; r < 8; r += 2) {
    const __m128i a2 =
        _mm_unpacklo_epi64(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(a + r * stride)),
                           _mm_loadl_epi64(reinterpret_cast<const __m128i*>(a + (r + 1) * stride)));
    const __m128i b2 =
        _mm_unpacklo_epi64(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(b + r * stride)),
                           _mm_loadl_epi64(reinterpret_cast<const __m128i*>(b + (r + 1) * stride)));
    acc = _mm_add_epi64(acc, _mm_sad_epu8(a2, b2));
  }
  return _mm_cvtsi128_si32(acc) + _mm_cvtsi128_si32(_mm_srli_si128(acc, 8));
}

inline int Sad16x16(const uint8_t* a, const uint8_t* b, int stride) {
  __m128i acc = _mm_setzero_si128();
  for (int r = 0; r < 16; ++r) {
    acc = _mm_add_epi64(
        acc, _mm_sad_epu8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a + r * stride)),
                          _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + r * stride))));
  }
  return _mm_cvtsi128_si32(acc) + _mm_cvtsi128_si32(_mm_srli_si128(acc, 8));
}

// The cost of vector d for the window at (x, y) of size 8 (level 1 and 2) or 16 (level 0).
inline int Cost(const Img& a, const Img& b, int x, int y, Vec d, int size) {
  const uint8_t* pa = a.At(x - d.x, y - d.y);
  const uint8_t* pb = b.At(x + d.x, y + d.y);
  return size == 8 ? Sad8x8(pa, pb, a.stride) : Sad16x16(pa, pb, a.stride);
}

inline int Median9(int* v) {
  std::nth_element(v, v + 4, v + 9);
  return v[4];
}

void MedianFilter(std::vector<Vec>& field, int bw, int bh, std::vector<Vec>& tmp) {
  tmp = field;
  for (int by = 0; by < bh; ++by) {
    for (int bx = 0; bx < bw; ++bx) {
      int xs[9], ys[9], n = 0;
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          const int cx = std::clamp(bx + dx, 0, bw - 1), cy = std::clamp(by + dy, 0, bh - 1);
          xs[n] = tmp[cy * bw + cx].x;
          ys[n] = tmp[cy * bw + cx].y;
          ++n;
        }
      }
      field[by * bw + bx] = {Median9(xs), Median9(ys)};
    }
  }
}

inline int Sample(const Img& img, int x16, int y16) {
  int ix = x16 >> 4, iy = y16 >> 4;
  int fx = x16 & 15, fy = y16 & 15;
  if (ix < -img.m) ix = -img.m, fx = 0;
  if (ix > img.w + img.m - 2) ix = img.w + img.m - 2, fx = 0;
  if (iy < -img.m) iy = -img.m, fy = 0;
  if (iy > img.h + img.m - 2) iy = img.h + img.m - 2, fy = 0;
  const uint8_t* p = img.At(ix, iy);
  const int top = p[0] * (16 - fx) + p[1] * fx;
  const int bottom = p[img.stride] * (16 - fx) + p[img.stride + 1] * fx;
  return (top * (16 - fy) + bottom * fy + 128) >> 8;
}

// The share (of 64) of the motion-compensated value in a pixel, the rest being the plain average
// of the two frames: all of it while the two compensated samples agree (within 16) and the block
// matched well, none once they're 48 apart, where a wrong vector would tear the picture.
inline int Weight(int diff, int trust) {
  const int agree = std::clamp((48 - diff) * 2, 0, 64);
  return std::min(agree, trust);
}

// lo/hi: the least and most of both frames over the 3x3 around each pixel. A moved value is kept
// within that, give or take a little: a vector that lands in a flat area in both frames can't
// paint that area over something that is there in both (dark lettering under a passing white
// highlight), while a real move stays in range, as what passes over a pixel is in one frame or
// the other nearby.
template <typename F>
void ParallelFor(int n, F&& f) {
  std::vector<int> idx(n);
  std::iota(idx.begin(), idx.end(), 0);
  std::for_each(std::execution::par, idx.begin(), idx.end(), f);
}

// lo/hi: the least and most of both frames over the 3x3 around each pixel. A moved value is kept
// within that, give or take a little: a vector that lands in a flat area in both frames can't
// paint that area over something that is there in both (dark lettering under a passing white
// highlight), while a real move stays in range, as what passes over a pixel is in one frame or
// the other nearby.
void Range3x3(const Img& a, const Img& b, Img& lo, Img& hi, Img& tmp_lo, Img& tmp_hi) {
  lo.Resize(a.w, a.h, 1);
  hi.Resize(a.w, a.h, 1);
  tmp_lo.Resize(a.w, a.h + 2, 1);
  tmp_hi.Resize(a.w, a.h + 2, 1);
  // Rows -1..h: least and most of the two frames over 3 pixels across; then 3 rows down.
  const int bands = 16;
  ParallelFor(bands, [&](int band) {
    for (int y = -1 + band; y <= a.h; y += bands) {
      const uint8_t* ra = a.Row(y);
      const uint8_t* rb = b.Row(y);
      uint8_t* tl = tmp_lo.Row(y + 1);
      uint8_t* th = tmp_hi.Row(y + 1);
      for (int x = 0; x < a.w; ++x) {
        const uint8_t l0 = std::min(ra[x - 1], rb[x - 1]), l1 = std::min(ra[x], rb[x]), l2 = std::min(ra[x + 1], rb[x + 1]);
        const uint8_t h0 = std::max(ra[x - 1], rb[x - 1]), h1 = std::max(ra[x], rb[x]), h2 = std::max(ra[x + 1], rb[x + 1]);
        tl[x] = std::min({l0, l1, l2});
        th[x] = std::max({h0, h1, h2});
      }
    }
  });
  ParallelFor(bands, [&](int band) {
    for (int y = band; y < a.h; y += bands) {
      uint8_t* ol = lo.Row(y);
      uint8_t* oh = hi.Row(y);
      const uint8_t *l0 = tmp_lo.Row(y), *l1 = tmp_lo.Row(y + 1), *l2 = tmp_lo.Row(y + 2);
      const uint8_t *h0 = tmp_hi.Row(y), *h1 = tmp_hi.Row(y + 1), *h2 = tmp_hi.Row(y + 2);
      for (int x = 0; x < a.w; ++x) {
        ol[x] = std::min({l0[x], l1[x], l2[x]});
        oh[x] = std::max({h0[x], h1[x], h2[x]});
      }
    }
  });
}

}  // namespace

struct PixelVec {
  int16_t x, y;
};

struct Interpolator::State {
  Img a0, b0, a1, b1, a2, b2;   // luma pyramid
  Img au, bu, av, bv;           // chroma
  Img lo0, hi0, lou, hiu, lov, hiv, range_tmp[2];  // 3x3 range of both frames
  std::vector<Vec> v2, v1, v0, tmp;
  std::vector<int> sad0;
  std::vector<uint8_t> mc, weight, doubt, piece_scale;
  std::vector<PixelVec> pixel_vec;
};

Interpolator::Interpolator() : state_(std::make_unique<State>()) {}
Interpolator::~Interpolator() = default;

Stats Interpolator::Midpoint(int width, int height, const Frame& a, const Frame& b,
                             const MutableFrame& out) {
  const auto start = std::chrono::steady_clock::now();
  State& s = *state_;
  Stats stats;

  s.a0.Resize(width, height, kMargin0);
  s.b0.Resize(width, height, kMargin0);
  s.a1.Resize(width / 2, height / 2, kMargin1);
  s.b1.Resize(width / 2, height / 2, kMargin1);
  s.a2.Resize(width / 4, height / 4, kMargin2);
  s.b2.Resize(width / 4, height / 4, kMargin2);
  s.au.Resize(width / 2, height / 2, kMargin0 / 2);
  s.bu.Resize(width / 2, height / 2, kMargin0 / 2);
  s.av.Resize(width / 2, height / 2, kMargin0 / 2);
  s.bv.Resize(width / 2, height / 2, kMargin0 / 2);

  ParallelFor(6, [&](int i) {
    switch (i) {
      case 0: s.a0.Load(a.y); s.a1.Downsample(s.a0); s.a2.Downsample(s.a1); break;
      case 1: s.b0.Load(b.y); s.b1.Downsample(s.b0); s.b2.Downsample(s.b1); break;
      case 2: s.au.Load(a.u); break;
      case 3: s.bu.Load(b.u); break;
      case 4: s.av.Load(a.v); break;
      case 5: s.bv.Load(b.v); break;
    }
  });

  const int bw = (width + kBlock - 1) / kBlock, bh = (height + kBlock - 1) / kBlock;
  const int n = bw * bh;
  s.v2.assign(n, {});
  s.v1.assign(n, {});
  s.v0.assign(n, {});
  s.sad0.assign(n, 0);

  // Level 2 (quarter size): full search, window 8x8 around each 4x4 block, a small cost for
  // length so flat areas stay still.
  ParallelFor(bh, [&](int by) {
    for (int bx = 0; bx < bw; ++bx) {
      const int x = bx * 4 - 2, y = by * 4 - 2;
      Vec best{};
      int best_cost = Cost(s.a2, s.b2, x, y, best, 8);
      for (int dy = -kRange2; dy <= kRange2; ++dy) {
        for (int dx = -kRange2; dx <= kRange2; ++dx) {
          const int c = Cost(s.a2, s.b2, x, y, {dx, dy}, 8) + 4 * (std::abs(dx) + std::abs(dy));
          if (c < best_cost) best_cost = c, best = {dx, dy};
        }
      }
      s.v2[by * bw + bx] = best;
    }
  });
  MedianFilter(s.v2, bw, bh, s.tmp);

  // Level 1 and 0: refine around the level above's vector (and its neighbours', and zero).
  auto refine = [&](const Img& la, const Img& lb, const std::vector<Vec>& up, std::vector<Vec>& field,
                    int size, int lambda, std::vector<int>* sads) {
    ParallelFor(bh, [&](int by) {
      for (int bx = 0; bx < bw; ++bx) {
        const int x = bx * size, y = by * size;
        const Vec self{up[by * bw + bx].x * 2, up[by * bw + bx].y * 2};
        Vec seeds[6] = {self, {}, self, self, self, self};
        int ns = 2;
        const int nb[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
        for (const auto& o : nb) {
          const int cx = bx + o[0], cy = by + o[1];
          if (cx < 0 || cy < 0 || cx >= bw || cy >= bh) continue;
          seeds[ns++] = {up[cy * bw + cx].x * 2, up[cy * bw + cx].y * 2};
        }
        Vec best = self;
        int best_cost = INT32_MAX, best_sad = 0;
        for (int i = 0; i < ns; ++i) {
          for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
              const Vec d{seeds[i].x + dx, seeds[i].y + dy};
              const int sad = Cost(la, lb, x, y, d, size);
              const int c = sad + lambda * (std::abs(d.x - self.x) + std::abs(d.y - self.y));
              if (c < best_cost) best_cost = c, best = d, best_sad = sad;
            }
          }
        }
        field[by * bw + bx] = best;
        if (sads) (*sads)[by * bw + bx] = best_sad;
      }
    });
  };
  refine(s.a1, s.b1, s.v2, s.v1, 8, 4, nullptr);
  MedianFilter(s.v1, bw, bh, s.tmp);
  refine(s.a0, s.b0, s.v1, s.v0, 16, 8, &s.sad0);

  double err = 0, len = 0;
  int unmatched = 0;
  for (int i = 0; i < n; ++i) {
    err += s.sad0[i];
    len += 2 * std::sqrt(double(s.v0[i].x) * s.v0[i].x + double(s.v0[i].y) * s.v0[i].y);
    unmatched += s.sad0[i] > 256 * 24;
  }
  stats.mean_error = err / (256.0 * n);
  stats.mean_motion = len / n;
  stats.scene_cut = unmatched > n / 2;

  // A cut: the first frame again, which is what 30 fps shows.
  if (stats.scene_cut) {
    stats.repeated = true;
    for (int y = 0; y < height; ++y)
      std::memcpy(out.y.data + static_cast<ptrdiff_t>(y) * out.y.stride,
                  a.y.data + static_cast<ptrdiff_t>(y) * a.y.stride, width);
    for (int y = 0; y < height / 2; ++y) {
      std::memcpy(out.u.data + static_cast<ptrdiff_t>(y) * out.u.stride,
                  a.u.data + static_cast<ptrdiff_t>(y) * a.u.stride, width / 2);
      std::memcpy(out.v.data + static_cast<ptrdiff_t>(y) * out.v.stride,
                  a.v.data + static_cast<ptrdiff_t>(y) * a.v.stride, width / 2);
    }
    stats.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return stats;
  }

  // What either frame has around each pixel (3x3), for the clamp.
  Range3x3(s.a0, s.b0, s.lo0, s.hi0, s.range_tmp[0], s.range_tmp[1]);
  Range3x3(s.au, s.bu, s.lou, s.hiu, s.range_tmp[0], s.range_tmp[1]);
  Range3x3(s.av, s.bv, s.lov, s.hiv, s.range_tmp[0], s.range_tmp[1]);

  // Pass 1, luma. Each pixel takes whichever vector of the four blocks around it matches best
  // over the 3x3 around the pixel (the nearest block's unless another is clearly better), or none
  // if the 3x3 is nearly the same in both frames. Picking per pixel, not averaging vectors, keeps
  // the edge between two things moving differently sharp. The moved value is clamped to what
  // either frame has nearby, and weighed against the plain average of the two frames by how well
  // it matched. Each 4x4 piece counts its doubtful pixels.
  const int sw = width / 4, sh = height / 4;
  s.mc.resize(static_cast<size_t>(width) * height);
  s.weight.resize(static_cast<size_t>(width) * height);
  s.pixel_vec.resize(static_cast<size_t>(width) * height);
  s.doubt.assign(static_cast<size_t>(sw) * sh, 0);
  ParallelFor(sh, [&](int sy) {
    const int by0 = std::clamp((sy * 4 + 2 - 8) >> 4, 0, bh - 1);
    const int by1 = std::min(by0 + 1, bh - 1);
    const bool near_y1 = (sy * 4 + 2) - (by0 * 16 + 8) > 8;
    for (int sx = 0; sx < sw; ++sx) {
      const int bx0 = std::clamp((sx * 4 + 2 - 8) >> 4, 0, bw - 1);
      const int bx1 = std::min(bx0 + 1, bw - 1);
      const bool near_x1 = (sx * 4 + 2) - (bx0 * 16 + 8) > 8;
      const int nx = near_x1 ? bx1 : bx0, fx = near_x1 ? bx0 : bx1;
      const int ny = near_y1 ? by1 : by0, fy = near_y1 ? by0 : by1;
      Vec cands[5] = {{}, s.v0[ny * bw + nx], s.v0[ny * bw + fx], s.v0[fy * bw + nx],
                      s.v0[fy * bw + fx]};
      int nc = 1;
      for (int i = 1; i < 5; ++i) {
        bool dup = false;
        for (int j = 0; j < nc; ++j) dup |= cands[j].x == cands[i].x && cands[j].y == cands[i].y;
        if (!dup) cands[nc++] = cands[i];
      }
      // Each candidate's difference over the piece and a 1-pixel ring, for the 3x3 sums.
      int diff[5][6][6];
      for (int c = 0; c < nc; ++c) {
        for (int y = 0; y < 6; ++y) {
          const int py = sy * 4 - 1 + y;
          const uint8_t* ra = s.a0.Row(py - cands[c].y) - cands[c].x;
          const uint8_t* rb = s.b0.Row(py + cands[c].y) + cands[c].x;
          for (int x = 0; x < 6; ++x) {
            const int px = sx * 4 - 1 + x;
            diff[c][y][x] = std::abs(ra[px] - rb[px]);
          }
        }
      }
      int doubtful = 0;
      for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
          auto cost3x3 = [&](int c) {
            int sum = 0;
            for (int dy = 0; dy < 3; ++dy)
              sum += diff[c][y + dy][x] + diff[c][y + dy][x + 1] + diff[c][y + dy][x + 2];
            return sum;
          };
          int best = cost3x3(0), bi = 0;
          if (best > kStill * 9) {
            best = INT32_MAX;
            for (int c = 0; c < nc; ++c) {
              const int sum = cost3x3(c) + (c > 1 ? kOtherBlock : 0);
              if (sum < best) best = sum, bi = c;
            }
            if (bi > 1) best -= kOtherBlock;
          }
          const int px = sx * 4 + x, py = sy * 4 + y;
          const size_t i = static_cast<size_t>(py) * width + px;
          const Vec d = cands[bi];
          const int pa = s.a0.Row(py - d.y)[px - d.x], pb = s.b0.Row(py + d.y)[px + d.x];
          const int raw = (pa + pb + 1) >> 1;
          const int moved = std::clamp(raw, s.lo0.Row(py)[px] - kClampMargin, s.hi0.Row(py)[px] + kClampMargin);
          // Trust the match fully below 6 per pixel over the 3x3, not at all from 14.
          const int trust = std::clamp((14 * 9 - best) * 64 / (8 * 9), 0, 64);
          const int w = Weight(std::abs(pa - pb), trust);
          doubtful += w < 32 || std::abs(raw - moved) > kDoubtClamp;
          s.mc[i] = static_cast<uint8_t>(moved);
          s.weight[i] = static_cast<uint8_t>(w);
          s.pixel_vec[i] = {static_cast<int16_t>(d.x), static_cast<int16_t>(d.y)};
        }
      }
      s.doubt[static_cast<size_t>(sy) * sw + sx] = static_cast<uint8_t>(doubtful);
    }
  });

  // A piece's doubt is the most of any piece around it: where the motion wasn't understood,
  // nearby pixels that look matched are often wrong too. Past 2 of 16 doubtful the moved values
  // give way to the plain average, all of it from 8.
  s.piece_scale.resize(s.doubt.size());
  double doubt_sum = 0;
  for (int sy = 0; sy < sh; ++sy) {
    for (int sx = 0; sx < sw; ++sx) {
      int m = 0;
      for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
          m = std::max<int>(m, s.doubt[static_cast<size_t>(std::clamp(sy + dy, 0, sh - 1)) * sw +
                                       std::clamp(sx + dx, 0, sw - 1)]);
      s.piece_scale[static_cast<size_t>(sy) * sw + sx] = static_cast<uint8_t>(std::clamp((8 - m) * 64 / 6, 0, 64));
      doubt_sum += m / 16.0;
    }
  }
  stats.doubt = doubt_sum / (sw * sh);

  // Pass 2: compose. The piece scale is interpolated between piece centres so it has no steps:
  // pixel x sits between pieces (x - 2) / 4 and the next, 4 * ((x - 2) mod 4) sixteenths along.
  auto lerp_at = [](int x, int pieces, int& p0, int& p1, int& t) {
    const int f = x - 2;
    p0 = std::clamp(f >> 2, 0, pieces - 1);
    p1 = std::min(p0 + 1, pieces - 1);
    t = f < 0 ? 0 : (f & 3) * 4 + 2;
  };
  ParallelFor(sh, [&](int sy) {
    for (int y = sy * 4; y < sy * 4 + 4; ++y) {
      int p0, p1, ty;
      lerp_at(y, sh, p0, p1, ty);
      uint8_t* row = out.y.data + static_cast<ptrdiff_t>(y) * out.y.stride;
      const uint8_t* sa = s.a0.Row(y);
      const uint8_t* sb = s.b0.Row(y);
      for (int x = 0; x < width; ++x) {
        int q0, q1, tx;
        lerp_at(x, sw, q0, q1, tx);
        const int s00 = s.piece_scale[p0 * sw + q0], s01 = s.piece_scale[p0 * sw + q1];
        const int s10 = s.piece_scale[p1 * sw + q0], s11 = s.piece_scale[p1 * sw + q1];
        const int scale = ((s00 * (16 - tx) + s01 * tx) * (16 - ty) + (s10 * (16 - tx) + s11 * tx) * ty + 128) >> 8;
        const size_t i = static_cast<size_t>(y) * width + x;
        const int w = (s.weight[i] * scale + 32) >> 6;
        s.weight[i] = static_cast<uint8_t>(w);
        const int still = (sa[x] + sb[x] + 1) >> 1;
        row[x] = static_cast<uint8_t>((s.mc[i] * w + still * (64 - w) + 32) >> 6);
      }
    }
    // Chroma: each pixel takes the vector most of its four luma pixels took (half as far, so odd
    // vectors land between chroma pixels) and their mean weight.
    for (int y = sy * 2; y < sy * 2 + 2; ++y) {
      uint8_t* ru = out.u.data + static_cast<ptrdiff_t>(y) * out.u.stride;
      uint8_t* rv = out.v.data + static_cast<ptrdiff_t>(y) * out.v.stride;
      for (int x = 0; x < width / 2; ++x) {
        const size_t l0 = static_cast<size_t>(2 * y) * width + 2 * x, l1 = l0 + width;
        const int w = (s.weight[l0] + s.weight[l0 + 1] + s.weight[l1] + s.weight[l1 + 1] + 2) >> 2;
        const PixelVec vs[4] = {s.pixel_vec[l0], s.pixel_vec[l0 + 1], s.pixel_vec[l1], s.pixel_vec[l1 + 1]};
        int pick = 0, votes = 0;
        for (int i = 0; i < 4; ++i) {
          int v = 0;
          for (int j = 0; j < 4; ++j) v += vs[j].x == vs[i].x && vs[j].y == vs[i].y;
          if (v > votes) votes = v, pick = i;
        }
        const int cdx = vs[pick].x * 8, cdy = vs[pick].y * 8;
        const int mu = std::clamp((Sample(s.au, x * 16 - cdx, y * 16 - cdy) + Sample(s.bu, x * 16 + cdx, y * 16 + cdy) + 1) >> 1,
                                  s.lou.Row(y)[x] - kClampMargin, s.hiu.Row(y)[x] + kClampMargin);
        const int mv = std::clamp((Sample(s.av, x * 16 - cdx, y * 16 - cdy) + Sample(s.bv, x * 16 + cdx, y * 16 + cdy) + 1) >> 1,
                                  s.lov.Row(y)[x] - kClampMargin, s.hiv.Row(y)[x] + kClampMargin);
        const int su = (s.au.Row(y)[x] + s.bu.Row(y)[x] + 1) >> 1;
        const int sv = (s.av.Row(y)[x] + s.bv.Row(y)[x] + 1) >> 1;
        ru[x] = static_cast<uint8_t>((mu * w + su * (64 - w) + 32) >> 6);
        rv[x] = static_cast<uint8_t>((mv * w + sv * (64 - w) + 32) >> 6);
      }
    }
  });

  stats.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  return stats;
}

}  // namespace nhllegacy::motion
