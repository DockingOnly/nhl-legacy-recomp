// nhllegacy - pictures for the boot art the game builds on the player's PC (nhllegacy_artbuild.cpp):
// the game's texture layouts, DXT, and the few image operations make-boot-art.py and its helpers
// use, written to give what Pillow and OpenCV give there (their algorithms, ported; see each).
#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace nhllegacy::image {

using u8 = uint8_t;
using u32 = uint32_t;

// An RGBA picture, 8 bits a channel, rows top down.
struct Rgba {
  int width = 0, height = 0;
  std::vector<u8> px;  // width * height * 4

  Rgba() = default;
  Rgba(int w, int h) : width(w), height(h), px(size_t(w) * h * 4, 0) {}
  u8* At(int x, int y) { return px.data() + (size_t(y) * width + x) * 4; }
  const u8* At(int x, int y) const { return px.data() + (size_t(y) * width + x) * 4; }
};

// A one-channel picture of floats (an alpha to warp) or bytes (a mask).
template <typename T>
struct Plane {
  int width = 0, height = 0;
  std::vector<T> v;

  Plane() = default;
  Plane(int w, int h, T fill = T{}) : width(w), height(h), v(size_t(w) * h, fill) {}
  T& At(int x, int y) { return v[size_t(y) * width + x]; }
  const T& At(int x, int y) const { return v[size_t(y) * width + x]; }
};

// --- the game's textures ----------------------------------------------------------------------

// How a texture's texels are stored: DXT1 and DXT5 with every 16-bit word byte-swapped (8in16),
// 8888 as big-endian ARGB words (8in32); all tiled the Xenos way.
enum class TexelFormat : u8 { kDxt1, kDxt5, k8888 };

// The tiled position of element (x, y) of a surface `width` elements wide (XGAddress2DTiledOffset;
// make-boot-art.py tiled_index). An element is a texel, or a DXT block; log_bpp is log2 of its
// bytes.
u32 TiledIndex(u32 x, u32 y, u32 width, u32 log_bpp);

size_t TexelBytes(int width, int height, TexelFormat format);

// The game's texels as a picture: Pillow's DXT decoder (BcnDecode.c), so a texture reads the same
// here as in the Python builders.
Rgba DecodeTexels(std::span<const u8> texels, int width, int height, TexelFormat format);

// A picture in the game's layout, in a copy of `original` (the texture's texels: their size, and
// any padding the tiling leaves). DXT blocks are encoded here (endpoints along the colours' main
// axis, then refined); 8888 is exact.
std::vector<u8> EncodeTexels(const Rgba& picture, TexelFormat format,
                             std::span<const u8> original);

// Like EncodeTexels, but only the 4x4 blocks where `picture` differs from `before` are encoded
// again; the others keep `original`'s bytes (button_prompts.py Texture.store).
std::vector<u8> EncodeChangedBlocks(const Rgba& picture, const Rgba& before, TexelFormat format,
                                    std::span<const u8> original);

// --- operations --------------------------------------------------------------------------------

// Pillow's Image.alpha_composite(dst, src) with src placed at (x, y) (AlphaComposite.c).
void AlphaComposite(Rgba& dst, const Rgba& src, int x, int y);

// Pillow's GaussianBlur(radius) on one channel of bytes (three box blurs; BoxBlur.c).
void GaussianBlur(Plane<u8>& plane, float radius);

// make-boot-art.py bleed(): transparent texels take the colour of the opaque ones nearby (a
// wide premultiplied blur, divided out), so filtering at the edge brings in no dark fringe.
void Bleed(Rgba& picture);

// OpenCV's dilate with a square kernel of side 2 * radius + 1 (outside the picture counts as 0).
Plane<u8> Dilate(const Plane<u8>& mask, int radius);

// OpenCV's warpAffine(src, m, size, INTER_LINEAR), border 0: m maps src to the result (OpenCV 5:
// coordinates in double, the blend in float).
Plane<float> WarpAffine(const Plane<float>& src, const double m[6], int width, int height);

// Pillow's picture.resize((width, height), Image.LANCZOS) of an RGBA picture: premultiplied
// (RGBa), two passes of 8-bit fixed point (Resample.c), and back.
Rgba ResizeLanczos(const Rgba& src, int width, int height);

// OpenCV's resize(src, (width, height), interpolation=INTER_AREA) of floats: area weights when
// shrinking (resizeArea_), its linear blend when growing (resizeGeneric_, area mode).
Plane<float> ResizeArea(const Plane<float>& src, int width, int height);

// OpenCV's inpaint(rgb, mask, radius, INPAINT_TELEA) on the colour channels of `picture` (its
// alpha stays): the texels under `mask` are painted from around them (photo/inpaint.cpp).
void InpaintTelea(Rgba& picture, const Plane<u8>& mask, int radius);

}  // namespace nhllegacy::image
