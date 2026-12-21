// nhllegacy - fixes to the game's own shaders (2026-12-15).
//
// NHL 94 Anniversary Mode draws a star under the player the pad controls: one quad on the ice,
// one texture (red outline in .x, fill in .y), the colour from the vertices. Its pixel shader
// (ucode hash B688CC0D61CBAF0B, 21 dwords):
//
//   tfetch2D r0.xy__, r0.xy, tf0
//   floors   r0.__z_, r1.w                ; the vertex colour's alpha: 1 with the puck, else 0
//   mad      oC0.___w, r0.zzzz, r0.yyyy, r0.xxxx   ; alpha = outline + floor(a) * fill
//   max      oC0.xyz_, r1.xyzz, r1.xyzz
//
// Every vertex has alpha 1.0 while the player has the puck, but the host GPU interpolates that
// constant across the quad to 0.99999994 (one step under 1.0) on some rows, floor makes those 0,
// and the fill shows as horizontal stripes of ice (a tester's screenshot, 2026-12-15; RenderDoc:
// 0x3F7FFFFF where the fill is missing, 0x3F800000 where it shows). The console interpolates a
// constant exactly. Not depth: ROV and float24 depth conversion showed the same stripes, and
// outline and fill are one draw.
//
// The fix turns that floor into "set if greater than 0" (scalar opcode 13 -> 8, same operand):
// the same for the 0 and 1 the game writes, and blind to the rounding. SDK patch 0008
// (rex/gpu/shader_ucode_filter.h) lets the title change a shader's microcode before it is
// translated; without it this file does nothing.
//
// The game's shadows: 62 ice, board and skater pixel shaders filter the 768x768 shadow map
// (tf15, point sampled) with 16 point fetches at +-0.5 and +-1.5 texels on each axis, each a
// lit/unlit test, weighted by f = frac(coord * 768 + 0.5) (corners (1-fu)(1-fv) and so on, edges
// 1-f or f, the middle 1): a 3x3 bilinear PCF, smooth on the console. The 768 is a float literal
// (c253.x in 074E9B385595E074; others keep it in another constant). At 2x render resolution the
// map is 1536x1536 and the fetches read host texels while the weights still follow console
// texels, so a tap changed texel halfway through its weight's cycle: bands and stripes along
// every shadow edge, and a stick's shadow drawn 3 or 4 times (docs/LOG.md 2026-12-15).
// shadow_detail marks each such shader (SDK patch 0012) so the GPU multiplies its constants equal
// to the map's size by the draw resolution scale: the weights then follow the host texels the
// taps read, the console's filter on the bigger map, smooth and twice as detailed. Found by its
// fetches, not by hash, so shaders not seen yet are covered too.

#if __has_include(<rex/gpu/shader_ucode_filter.h>)
#include <rex/gpu/shader_ucode_filter.h>
#endif

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>

#include <rex/hash.h>
#include <rex/xenos/ucode.h>

#include <rex/logging/log_category.h>

#include "nhllegacy_settings.h"

namespace nhllegacy {

namespace {

constexpr uint32_t kPixelShader = 1;
constexpr uint64_t kStarShaderHash = 0xB688CC0D61CBAF0Bull;
constexpr uint32_t kStarShaderDwords = 21;
// ALU instruction 3 (dwords 9-11); scalar_opc is the top 6 bits of its first dword.
constexpr uint32_t kStarFloorDword = 9;
constexpr uint32_t kScalarOpcShift = 26;
constexpr uint32_t kFloors = 13;
constexpr uint32_t kSgts = 8;

// The star's floor turned into "set if greater than 0", when the shader has it.
bool FixStar(uint32_t* ucode) {
  uint32_t& word = ucode[kStarFloorDword];
  if ((word >> kScalarOpcShift) != kFloors) {
    return false;
  }
  word = (word & ((1u << kScalarOpcShift) - 1)) | (kSgts << kScalarOpcShift);
  return true;
}

}  // namespace

// The title's fixes on a shader read from the disc, for the shader cache (nhllegacy_shaders.cpp):
// the cache holds the star shader as the filter below leaves it, whatever the settings say.
// `ucode` is in the console's byte order, as the cache and the hashes have it; the filter gets it
// in the host's.
bool FixShaderFromDisc(uint32_t shader_type, uint32_t* ucode, uint32_t dword_count) {
  if (shader_type != kPixelShader || dword_count != kStarShaderDwords ||
      rex::HashXXH3(std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(ucode),
                                             size_t{dword_count} * 4)) != kStarShaderHash) {
    return false;
  }
  uint32_t host[kStarShaderDwords];
  for (uint32_t i = 0; i < kStarShaderDwords; ++i) host[i] = std::byteswap(ucode[i]);
  if (!FixStar(host)) {
    return false;
  }
  for (uint32_t i = 0; i < kStarShaderDwords; ++i) ucode[i] = std::byteswap(host[i]);
  return true;
}

#ifdef REX_GPU_HAS_SHADER_UCODE_FILTER
namespace {

// The fetch constant of the shadow filter's 16 taps, or UINT32_MAX when the shader has none: 2D
// texture fetches of one fetch constant at every pair of offsets from -1.5, -0.5, 0.5 and 1.5.
uint32_t FindShadowFilter(const uint32_t* ucode, uint32_t dword_count) {
  namespace uc = rex::xenos::ucode;
  uint32_t taps[32] = {};
  uint32_t tap_count[32] = {};
  uint32_t cf_bound = dword_count / 3;
  for (uint32_t i = 0; i < cf_bound; ++i) {
    uc::ControlFlowInstruction cf[2];
    uc::UnpackControlFlowInstructions(ucode + size_t{i} * 3, cf);
    for (const uc::ControlFlowInstruction& c : cf) {
      uint32_t address, count, sequence;
      switch (c.GetOpcode()) {
        case uc::ControlFlowOpcode::kExec:
        case uc::ControlFlowOpcode::kExecEnd:
          address = c.exec.GetAddress(), count = c.exec.GetCount(), sequence = c.exec.GetSequence();
          break;
        case uc::ControlFlowOpcode::kCondExec:
        case uc::ControlFlowOpcode::kCondExecEnd:
        case uc::ControlFlowOpcode::kCondExecPredClean:
        case uc::ControlFlowOpcode::kCondExecPredCleanEnd:
          address = c.cond_exec.GetAddress(), count = c.cond_exec.GetCount(),
          sequence = c.cond_exec.GetSequence();
          break;
        case uc::ControlFlowOpcode::kCondExecPred:
        case uc::ControlFlowOpcode::kCondExecPredEnd:
          address = c.cond_exec_pred.GetAddress(), count = c.cond_exec_pred.GetCount(),
          sequence = c.cond_exec_pred.GetSequence();
          break;
        default:
          continue;
      }
      cf_bound = std::min(cf_bound, address);
      for (uint32_t k = 0; k < count; ++k) {
        if (!((sequence >> (k * 2)) & 1)) {
          continue;  // ALU
        }
        const size_t at = size_t{address + k} * 3;
        if (at + 3 > dword_count) {
          return UINT32_MAX;
        }
        uc::FetchInstruction fetch;
        std::memcpy(&fetch, ucode + at, sizeof(fetch));
        if (fetch.GetOpcode() != uc::FetchOpcode::kTextureFetch) {
          continue;
        }
        const uc::TextureFetchInstruction& tfetch = fetch.GetTextureFetch();
        if (tfetch.GetDimension() != rex::xenos::FetchOpDimension::k2D) {
          continue;
        }
        auto step = [](float offset) {
          return offset == -1.5f ? 0 : offset == -0.5f ? 1 : offset == 0.5f ? 2 : offset == 1.5f ? 3 : -1;
        };
        const int x = step(tfetch.GetOffsetX()), y = step(tfetch.GetOffsetY());
        if (x < 0 || y < 0) {
          continue;
        }
        const uint32_t constant = tfetch.GetFetchConstantIndex();
        taps[constant] |= 1u << (x * 4 + y);
        ++tap_count[constant];
      }
    }
  }
  for (uint32_t constant = 0; constant < 32; ++constant) {
    if (taps[constant] == 0xFFFF && tap_count[constant] == 16) {
      return constant;
    }
  }
  return UINT32_MAX;
}

bool g_star_fill_fix = false;
bool g_shadow_detail = false;
uint32_t g_shadow_shaders = 0;

bool FilterUcode(uint32_t shader_type, uint64_t hash, uint32_t* ucode, uint32_t dword_count) {
  if (shader_type != kPixelShader) {
    return false;
  }
#ifdef REX_GPU_HAS_TEXTURE_SIZE_CONSTANTS
  if (g_shadow_detail) {
    const uint32_t constant = FindShadowFilter(ucode, dword_count);
    if (constant != UINT32_MAX) {
      rex::gpu::SetShaderTextureSizeConstants(hash, constant);
      ++g_shadow_shaders;
      REXLOG_INFO("nhllegacy: shadow detail: shader {:016X} filters tf{} with 16 taps ({} so far)",
                  hash, constant, g_shadow_shaders);
    }
  }
#endif
  if (!g_star_fill_fix || hash != kStarShaderHash || dword_count != kStarShaderDwords) {
    return false;
  }
  if (!FixStar(ucode)) {
    REXLOG_WARN("nhllegacy: star fill fix: shader {:016X} isn't the one expected ({:08X})", hash,
                ucode[kStarFloorDword]);
    return false;
  }
  REXLOG_INFO("nhllegacy: star fill fix: NHL 94 star shader's floor of the vertex alpha is now "
              "a test for above 0");
  return true;
}

}  // namespace
#endif

void InstallShaderFixes() {
#ifdef REX_GPU_HAS_SHADER_UCODE_FILTER
  g_star_fill_fix = GetSettings().star_fill_fix.Get();
#ifdef REX_GPU_HAS_TEXTURE_SIZE_CONSTANTS
  g_shadow_detail = GetSettings().shadow_detail.Get();
#else
  if (GetSettings().shadow_detail.Get()) {
    REXLOG_INFO("nhllegacy: shadow detail: off, the SDK has no texture size constants (patch "
                "0012)");
  }
#endif
  if (g_star_fill_fix || g_shadow_detail) {
    rex::gpu::SetShaderUcodeFilter(&FilterUcode);
  }
#else
  if (GetSettings().star_fill_fix.Get() || GetSettings().shadow_detail.Get()) {
    REXLOG_INFO("nhllegacy: star fill fix and shadow detail: off, the SDK has no shader ucode "
                "filter (patch 0008)");
  }
#endif
}

}  // namespace nhllegacy
