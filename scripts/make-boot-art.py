"""Build the boot art the game embeds (src/nhllegacy_bootart.cpp) from the images in assets/boot/.

  assets/boot/splash.webp           -> assets/boot/splash.jpg
      The splash the PC version shows from launch until the language select is on screen.
  assets/boot/language-clouds.webp  -> assets/boot/bootflow-clouds.xpr
      The language select's background, in the game's own texture format, to replace
      nhlbootflowbackground.big's texture (in cacheboot.big) as the game loads it.

The language select draws nhlbootflowbackground.big: an APT movie whose image (file "2") is an
XPR2 resource holding one 2048x1024 DXT5 texture, tiled, with every 16-bit word byte-swapped
(endian 8in16). The picture is the top-left 1280x720; the rest repeats its last row and column, so
filtering at the edge never reaches black. The movie's quad is 1280x720, centred.

This script reads the original from game/extracted (read-only), checks the layout above, builds
the replacement in the same layout (same XPR2 header, so only the texels change), decodes it back
to check it, and checks the C++ constants (the original texels' hash, the sizes) match the game.
Rerun it after changing either image, then rebuild the game.

Usage:
  python scripts/make-boot-art.py [--game game/extracted] [--preview <dir>]

--preview writes PNGs of the original and the new language background (decoded from the game
format) to <dir>: use the scratchpad. Needs numpy and Pillow (DDS DXT5 saving: Pillow 11.2+).
"""

import argparse
import io
import mmap
import re
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
ASSETS = ROOT / 'assets' / 'boot'
CPP = ROOT / 'src' / 'nhllegacy_bootart.cpp'

sys.path.insert(0, str(Path(__file__).resolve().parent))
from importlib import import_module  # noqa: E402

archives = import_module('exitmenu-check')  # eb_entries, bigf_files

TEX_W, TEX_H = 2048, 1024     # the texture
PIC_W, PIC_H = 1280, 720      # the picture in its top-left corner
HEADER = 0x60                 # XPR2 header + the texture's resource header; texels follow
TEXELS = TEX_W * TEX_H        # DXT5: one byte per texel


def tiled_index(w: int, h: int, log_bpp: int) -> np.ndarray:
    """Element index of every (y, x) in a Xenos tiled 2D surface (XGAddress2DTiledOffset)."""
    y, x = np.mgrid[0:h, 0:w].astype(np.int64)
    aligned = (w + 31) & ~31
    macro = ((x >> 5) + (y >> 5) * (aligned >> 5)) << (log_bpp + 7)
    micro = ((x & 7) + ((y & 6) << 2)) << log_bpp
    off = (macro + ((micro & ~15) << 1) + (micro & 15) + ((y & 8) << (3 + log_bpp))
           + ((y & 1) << 4))
    return (((off & ~511) << 3) + ((off & 448) << 2) + (off & 63) + ((y & 16) << 7)
            + (((((y & 8) >> 2) + (x >> 3)) & 3) << 6)) >> log_bpp


BLOCK_INDEX = tiled_index(TEX_W // 4, TEX_H // 4, 4)  # DXT blocks are 16 bytes


def dds(w: int, h: int, blocks: bytes) -> bytes:
    """A DXT5 .dds file around linear blocks, for Pillow to decode."""
    return (b'DDS ' + struct.pack('<7I', 124, 0x81007, h, w, len(blocks), 0, 1) + b'\0' * 44
            + struct.pack('<2I4s5I', 32, 4, b'DXT5', 0, 0, 0, 0, 0)
            + struct.pack('<5I', 0x1000, 0, 0, 0, 0) + blocks)


def from_game(texels: bytes) -> Image.Image:
    """Game layout (tiled, 8in16) -> image."""
    tiled = np.frombuffer(texels, np.uint8).reshape(-1, 16)
    linear = tiled[BLOCK_INDEX].reshape(-1, 2)[:, ::-1].reshape(-1)
    return Image.open(io.BytesIO(dds(TEX_W, TEX_H, linear.tobytes()))).convert('RGBA')


def to_game(img: Image.Image) -> bytes:
    """Image (TEX_W x TEX_H) -> game layout: DXT5 (Pillow's encoder), 8in16, tiled."""
    buf = io.BytesIO()
    img.convert('RGBA').save(buf, format='DDS', pixel_format='DXT5')
    data = buf.getvalue()
    assert data[:4] == b'DDS ' and data[84:88] == b'DXT5', 'Pillow did not write DXT5'
    linear = np.frombuffer(data[128:128 + TEXELS], np.uint8).reshape(-1, 2)[:, ::-1]
    tiled = np.empty((TEXELS // 16, 16), np.uint8)
    tiled[BLOCK_INDEX.reshape(-1)] = linear.reshape(-1, 16)
    return tiled.tobytes()


def fnv1a64(data: bytes) -> int:
    """FNV-1a 64 over 8-byte words (big-endian), as the C++ hook computes it."""
    h = 0xCBF29CE484222325
    for w in np.frombuffer(data, '>u8').tolist():
        h = ((h ^ w) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def read_original(game: Path) -> bytes:
    with open(game / 'cacheboot.big', 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        for name, off, size in archives.eb_entries(m):
            if name == 'nhlbootflowbackground.big':
                return archives.bigf_files(bytes(m[off:off + size]))['2']
    raise SystemExit('nhlbootflowbackground.big not found in cacheboot.big')


def check_header(xpr: bytes) -> None:
    """The layout the hook and this script assume: one TX2D, DXT5 2048x1024, tiled, 8in16."""
    assert xpr[:4] == b'XPR2' and len(xpr) == HEADER + TEXELS, (xpr[:4], len(xpr))
    header_size, data_size, count = struct.unpack('>III', xpr[4:16])
    assert (header_size + 12, data_size, count) == (HEADER, TEXELS, 1)
    kind, offset = struct.unpack('>4sI', xpr[16:24])
    assert kind == b'TX2D'
    d0, d1, d2 = struct.unpack('>3I', xpr[12 + offset + 0x1C:12 + offset + 0x28])
    assert d1 & 0x3F == 0x14 and (d1 >> 6) & 3 == 1 and d1 >> 12 == 0, hex(d1)  # DXT5, 8in16
    assert d0 >> 31 == 1 and ((d0 >> 22) & 0x1FF) * 32 == TEX_W, hex(d0)  # tiled, pitch
    assert ((d2 & 0x1FFF) + 1, ((d2 >> 13) & 0x1FFF) + 1) == (TEX_W, TEX_H), hex(d2)


def language_background(src: Path) -> Image.Image:
    """The picture scaled to 1280x720 in the top-left, its last row and column repeated."""
    pic = np.asarray(Image.open(src).convert('RGB').resize((PIC_W, PIC_H), Image.LANCZOS))
    tex = np.empty((TEX_H, TEX_W, 3), np.uint8)
    tex[:PIC_H, :PIC_W] = pic
    tex[:PIC_H, PIC_W:] = pic[:, -1:]
    tex[PIC_H:] = tex[PIC_H - 1]
    return Image.fromarray(tex)


def psnr(a: Image.Image, b: Image.Image) -> float:
    x = np.asarray(a.convert('RGB'), np.float64)[:PIC_H, :PIC_W]
    y = np.asarray(b.convert('RGB'), np.float64)[:PIC_H, :PIC_W]
    return 10 * np.log10(255 ** 2 / max(((x - y) ** 2).mean(), 1e-9))


def check_cpp(original_hash: int) -> None:
    text = CPP.read_text(encoding='utf-8')
    want = {'kTexelsHash': f'0x{original_hash:016X}ull', 'kHeaderSize': f'0x{HEADER:X}u',
            'kTexelsSize': f'0x{TEXELS:X}u'}
    for name, value in want.items():
        m = re.search(rf'constexpr \w+ {name} = (\w+);', text)
        found = m.group(1) if m else None
        if found != value:
            raise SystemExit(f'{CPP.name}: {name} is {found}, the game needs {value}')


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('--game', type=Path, default=ROOT / 'game' / 'extracted')
    ap.add_argument('--preview', type=Path)
    args = ap.parse_args()

    original = read_original(args.game)
    check_header(original)
    original_hash = fnv1a64(original[HEADER:])

    new_bg = language_background(ASSETS / 'language-clouds.webp')
    texels = to_game(new_bg)
    xpr = original[:HEADER] + texels
    check_header(xpr)
    decoded = from_game(texels)
    quality = psnr(new_bg, decoded)
    assert quality > 35, f'DXT5 round trip too lossy: {quality:.1f} dB'
    (ASSETS / 'bootflow-clouds.xpr').write_bytes(xpr)

    splash = Image.open(ASSETS / 'splash.webp').convert('RGB')
    splash.save(ASSETS / 'splash.jpg', quality=95, subsampling=0)

    if args.preview:
        args.preview.mkdir(parents=True, exist_ok=True)
        from_game(original[HEADER:]).crop((0, 0, PIC_W, PIC_H)).save(args.preview / 'language-bg-original.png')
        decoded.crop((0, 0, PIC_W, PIC_H)).save(args.preview / 'language-bg-new.png')

    print(f'bootflow-clouds.xpr: {len(xpr)} bytes, DXT5 round trip {quality:.1f} dB')
    print(f'splash.jpg: {(ASSETS / "splash.jpg").stat().st_size} bytes, {splash.size[0]}x{splash.size[1]}')
    print(f'original texels hash: 0x{original_hash:016X}')
    check_cpp(original_hash)
    print(f'{CPP.name}: constants match')


if __name__ == '__main__':
    main()
