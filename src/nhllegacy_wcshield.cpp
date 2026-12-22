// nhllegacy - ReXGlue Recompiled Project
//
// The Winter Classic's NHL shield, on the tunnel arch at the Pittsburgh 2011 venue (the match
// intro shows it close up). The shield is a 3D model in the venue (rendering/stadium/
// stadium_700_container_0.rx2, mesh 2384: 428 vertices, 852 indices, material "adbdambient",
// effect env_adbd.FX) whose face is textured from the venue's ad atlas, a 512 x 1024 picture of
// eight ad panels (EA Sports, Easton, NHL + NHLPA, Bauer, ...). Its UVs frame a bigger NHL logo
// than the one the atlas has: in the "NHL + NHLPA" panel the logo is about 88 x 101 texels, at
// texels 75-163 x 271-372, while the face's UVs span 76-184 x 259-382. So the logo shows about
// 1.2 times too small and up and to the left, its left edge cut off by the face's edge, with the
// panel's white grid in the margin at the right and top. NHL 15 on the console shows the same
// misfit at the same camera, so it is EA's art; this fixes it anyway.
//
// The fix moves the face's UVs (the 72 vertices in the logo panel; the rim's UVs point
// elsewhere in the atlas and stay) onto the logo:
//   u' = 0.83 u + 0.022646      v' = 0.83 v + 0.224185
// that is, 0.83 times about the face's UV centre (texel 129.97, 320.5 with v wrapped), then
// -10.5 texels in u and +1 in v. Measured by rendering the face with the atlas: the smallest
// scale whose footprint holds the whole logo silhouette (99.8% of it), leaving a hairline of
// the panel at the face's edge where the model's outline and the printed logo differ.
//
// The vertex buffer is the venue file's, loaded into physical memory with the venue (twice: the
// file's blocks as read, and the copy the GPU draws from). Once the stadium renderer is set up
// (sub_836AE4A8, which binds the cbuffers of the venue's materials, so the venue is loaded),
// this finds every copy by its first 16 bytes and checks all 11,984 bytes against the file's
// before changing anything; a venue without this shield, or a copy already fixed, is left
// alone.
//
// What it is not, for the next reader: the shield's vertex shader also takes two projector
// matrices (c24..c31, the "Projectors" scope = the stadium's spotlight cookies, which the same
// pixel shader adds as light). In the intro they are zero (checked in a RenderDoc capture: the
// draw's float constants), so those cookies are off; the logo is the base texture alone.

#include "generated/default/nhllegacy_funcs.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/ppc/hook.h>

namespace {

constexpr size_t kVertices = 428;
constexpr size_t kStride = 28;  // float3 position, packed normal, half2 UV (+16), colour (+24)
constexpr size_t kBytes = kVertices * kStride;
constexpr size_t kUv = 16;

// The first vertex's position and normal (big-endian, as in the file and in memory).
constexpr std::array<uint8_t, 16> kSignature = {0x45, 0xD3, 0xAA, 0x25, 0x43, 0xA5, 0xF3, 0x12,
                                                0x45, 0x27, 0x7D, 0x4C, 0x3D, 0xD3, 0xF0, 0x05};
constexpr uint64_t kOriginalHash = 0x38EABB842CEF02B9;  // FNV-1a of the file's 11,984 bytes

constexpr float kScale = 0.83f;
constexpr float kOffsetU = 0.022646f;
constexpr float kOffsetV = 0.224185f;
constexpr float kFaceMaxU = 0.6f;  // the face's u is 0.15-0.36; the rim's is 0.94-0.98

uint64_t Fnv1a(const uint8_t* p, size_t n) {
  uint64_t h = 0xCBF29CE484222325ull;
  for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
  return h;
}

float HalfToFloat(uint16_t h) {
  const uint32_t sign = uint32_t(h & 0x8000) << 16;
  const uint32_t exp = (h >> 10) & 0x1F, mant = h & 0x3FF;
  if (exp == 0) {
    const float f = std::ldexp(float(mant), -24);
    return sign ? -f : f;
  }
  if (exp == 31) return std::bit_cast<float>(sign | 0x7F800000u | (mant << 13));
  return std::bit_cast<float>(sign | ((exp + 112) << 23) | (mant << 13));
}

// Round to nearest even; the UVs here are normal numbers well inside the half range.
uint16_t FloatToHalf(float f) {
  const uint32_t x = std::bit_cast<uint32_t>(f);
  const uint32_t sign = (x >> 16) & 0x8000;
  const int32_t exp = int32_t((x >> 23) & 0xFF) - 127 + 15;
  uint32_t mant = x & 0x7FFFFF;
  if (exp <= 0 || exp >= 31) return uint16_t(sign);  // not reached for these values
  uint32_t h = (uint32_t(exp) << 10) | (mant >> 13);
  const uint32_t rest = mant & 0x1FFF;
  if (rest > 0x1000 || (rest == 0x1000 && (h & 1))) ++h;
  return uint16_t(sign | h);
}

uint16_t LoadU16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
void StoreU16(uint8_t* p, uint16_t v) {
  p[0] = uint8_t(v >> 8);
  p[1] = uint8_t(v);
}

// Searches one committed, readable stretch of physical memory for copies of the shield's
// vertex buffer as the venue file has it (a fixed copy no longer matches, so nothing is moved
// twice); a page the SDK takes away meanwhile ends the search of it.
void SearchRegion(uint8_t* begin, uint8_t* end, std::vector<uint8_t*>& found) {
#ifdef _WIN32
  __try {
#endif
    const std::boyer_moore_horspool_searcher searcher(kSignature.begin(), kSignature.end());
    for (uint8_t* at = begin;;) {
      at = std::search(at, end, searcher);
      if (at == end) return;
      if (size_t(end - at) >= kBytes) {
        const uint64_t h = Fnv1a(at, kBytes);
        if (h == kOriginalHash) {
          found.push_back(at);
          at += kBytes;
          continue;
        }
      }
      ++at;
    }
#ifdef _WIN32
  } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                               : EXCEPTION_CONTINUE_SEARCH) {
  }
#endif
}

// Every copy of the shield's vertex buffer in the 0xA0000000 view of physical memory. The venue
// load leaves two: the file's blocks as read, and the copy the GPU draws from.
std::vector<uint8_t*> FindShield(uint8_t* base) {
  std::vector<uint8_t*> found;
  uint8_t* const lo = base + 0xA0000000u + REX_PHYS_HOST_OFFSET(0xA0000000u);
  uint8_t* const hi = lo + 0x20000000u;
#ifdef _WIN32
  for (uint8_t* p = lo; p < hi;) {
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(p, &info, sizeof(info))) break;
    uint8_t* const region_end =
        std::min(static_cast<uint8_t*>(info.BaseAddress) + info.RegionSize, hi);
    const bool readable = info.State == MEM_COMMIT && info.Protect != 0 &&
                          !(info.Protect & (PAGE_NOACCESS | PAGE_GUARD));
    if (readable) SearchRegion(p, region_end, found);
    p = region_end;
  }
#else
  SearchRegion(lo, hi, found);
#endif
  return found;
}

int FixCopy(uint8_t* vb) {
  int moved = 0;
  for (size_t i = 0; i < kVertices; ++i) {
    uint8_t* uv = vb + i * kStride + kUv;
    const float u = HalfToFloat(LoadU16(uv)), v = HalfToFloat(LoadU16(uv + 2));
    if (u >= kFaceMaxU) continue;
    StoreU16(uv, FloatToHalf(kScale * u + kOffsetU));
    StoreU16(uv + 2, FloatToHalf(kScale * v + kOffsetV));
    ++moved;
  }
  return moved;
}

void FixShield(uint8_t* base) {
  for (uint8_t* vb : FindShield(base)) {
    const int moved = FixCopy(vb);
    REXLOG_INFO("nhllegacy: Winter Classic arch shield at {:08X}: {} face UVs moved onto the logo",
                uint32_t(vb - base), moved);
  }
}

}  // namespace

// sub_836AE4A8: the stadium renderer's setup, after the venue's models are loaded.
REX_HOOK_RAW(sub_836AE4A8) {
  __imp__sub_836AE4A8(ctx, base);
  FixShield(base);
}
