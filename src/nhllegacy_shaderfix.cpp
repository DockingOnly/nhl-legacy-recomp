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

#if __has_include(<rex/gpu/shader_ucode_filter.h>)
#include <rex/gpu/shader_ucode_filter.h>
#endif

#include <cstdint>

#include <rex/logging/log_category.h>

#include "nhllegacy_settings.h"

namespace nhllegacy {

#ifdef REX_GPU_HAS_SHADER_UCODE_FILTER
namespace {

constexpr uint32_t kPixelShader = 1;
constexpr uint64_t kStarShaderHash = 0xB688CC0D61CBAF0Bull;
constexpr uint32_t kStarShaderDwords = 21;
// ALU instruction 3 (dwords 9-11); scalar_opc is the top 6 bits of its first dword.
constexpr uint32_t kStarFloorDword = 9;
constexpr uint32_t kScalarOpcShift = 26;
constexpr uint32_t kFloors = 13;
constexpr uint32_t kSgts = 8;

bool FilterUcode(uint32_t shader_type, uint64_t hash, uint32_t* ucode, uint32_t dword_count) {
  if (shader_type != kPixelShader || hash != kStarShaderHash || dword_count != kStarShaderDwords) {
    return false;
  }
  uint32_t& word = ucode[kStarFloorDword];
  if ((word >> kScalarOpcShift) != kFloors) {
    REXLOG_WARN("nhllegacy: star fill fix: shader {:016X} isn't the one expected ({:08X})", hash,
                word);
    return false;
  }
  word = (word & ((1u << kScalarOpcShift) - 1)) | (kSgts << kScalarOpcShift);
  REXLOG_INFO("nhllegacy: star fill fix: NHL 94 star shader's floor of the vertex alpha is now "
              "a test for above 0");
  return true;
}

}  // namespace
#endif

void InstallShaderFixes() {
#ifdef REX_GPU_HAS_SHADER_UCODE_FILTER
  if (GetSettings().star_fill_fix.Get()) {
    rex::gpu::SetShaderUcodeFilter(&FilterUcode);
  }
#else
  if (GetSettings().star_fill_fix.Get()) {
    REXLOG_INFO("nhllegacy: star fill fix: off, the SDK has no shader ucode filter (patch 0008)");
  }
#endif
}

}  // namespace nhllegacy
