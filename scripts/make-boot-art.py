"""Build the boot art the game embeds (src/nhllegacy_bootart.cpp) from the images in assets/boot/.

  assets/boot/splash.webp           -> assets/boot/splash.jpg
      The splash the PC version shows from launch until the language select is on screen.
  assets/boot/language-clouds.webp  -> assets/boot/bootflow-clouds.xpr
      The language select's background (nhlbootflowbackground.big in cacheboot.big, file "2").
  assets/boot/title-logo.png        -> assets/boot/title-logo.xpr
      The press start screen's logo (03_pressstart.big in cacheboot.big, file "4").
  assets/boot/title-logo.png        -> assets/boot/menu-logo.xpr
      The main menu's logo over the Stanley Cup (menu.big in boot.big, file "118"), laid out
      wide like the old one (see menu_logo()), with the scale and position the hook gives its
      quad.
  assets/boot/title-logo.png        -> game/boot-art/intro-logo.bin
      The same logo for the end of the intro movie (ealogo.vp6 in cacheboot.big), where the
      arena comes up with the old logo fading in and the last frame cuts to the press start
      screen. See intro_logo() for what the file holds.
  assets/boot/title-logo.png        -> assets/boot/*.xpr and game/boot-art/*.xpr
      The old logo everywhere else the game shows it (ELSEWHERE: 16 textures in other movies):
      the user's art alone where the old logo was alone (assets/boot/), else the game's art with
      the new logo in the old one's place (game/boot-art/).
  boot.big's button movies          -> game/boot-art/prompts-playstation.bin, prompts-switch.bin
      The game's button prompts redrawn for PlayStation and Switch pads (scripts/button_prompts.py),
      with the pictures that name a button (prompt_pictures.py) and the Game Manual's controls
      pages (manual_prompts.py).

What is in assets/boot/ is the user's art alone: it is committed and goes into the exe. What
holds pixels of the game's own goes to a boot-art folder beside the game files (game/boot-art/
for the default --game): it is built from your copy of the game, never committed and never in
the exe or a package (no game files go in either); the game reads it from there at boot, and a
missing file leaves that place as the game has it. scripts/setup.ps1 runs this with
--game-art-only, which builds only that folder. The intro needs ffmpeg on PATH (it decodes the
movie); without it the intro is skipped.

Each game image is an APT movie's XPR2 resource holding one DXT5 texture, tiled, with every
16-bit word byte-swapped (endian 8in16); a few elsewhere are 8888, each 32-bit word swapped.
The hook replaces the texels as the game loads the XPR2, so each replacement keeps the
original's header and size; only the texels change.

- The language select's background is 2048x1024 with the picture in the top-left 1280x720; the
  rest repeats its last row and column, so filtering at the edge never reaches black. Its quad
  is 1280x720 and shows those texels 1:1. (The press start screen's arena, file "2", has the
  same layout; it stays as the game has it, and the intro uses it as the clean background.)
- The logo is 512x512 with alpha (straight, not premultiplied). Its quad (03_pressstart.big's
  geometry "5") shows texels 0-476 x 0-365 at 1:1; the old logo filled 476x327 of that. The new
  one is scaled to fit LOGO_BOX, centred where the old one was, with LOGO_MARGIN clear at the
  sides; transparent texels take the colour of the nearest logo edge, so filtering leaves no
  dark fringe. Its RECOMP line (everything under the banner) is navy, made for white: over the
  dark arena it would vanish, so it is drawn in RECOMP_COLOUR (the user chose light silver).

This script reads the originals from game/extracted (read-only), checks the layout above, builds
the replacements in the same layout, decodes them back to check them, and checks the C++ table
(resource names, sizes, the originals' texel hashes) and intro format match. Rerun it after
changing any image, then rebuild the game. The intro needs ffmpeg on PATH (it decodes the movie).

Usage:
  python scripts/make-boot-art.py [--game game/extracted] [--out <dir>] [--game-art-only]
                                  [--preview <dir>]

--preview writes PNGs of the originals and the replacements (decoded from the game format) to
<dir>: use the scratchpad. Needs numpy, Pillow (DDS DXT5 saving: Pillow 11.2+) and OpenCV
(opencv-python: SIFT and inpainting, for ELSEWHERE).
"""

import argparse
import io
import mmap
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
ASSETS = ROOT / 'assets' / 'boot'
CPP = ROOT / 'src' / 'nhllegacy_bootart.cpp'

sys.path.insert(0, str(Path(__file__).resolve().parent))
from importlib import import_module  # noqa: E402

archives = import_module('exitmenu-check')  # eb_entries, bigf_files

HEADER = 0x60                 # XPR2 header + the texture's resource header; texels follow
PIC_W, PIC_H = 1280, 720      # a background's picture, in its texture's top-left corner
LOGO_QUAD = (476, 365)        # the texels the title logo's quad shows
LOGO_BOX = (0, 0, 476, 327)   # where the old logo was (x0, y0, x1, y1)
LOGO_MARGIN = 4               # kept clear at the quad's sides
RECOMP_COLOUR = (222, 228, 236)  # the logo's RECOMP line, light silver for the dark arena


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


def block_index(w: int, h: int) -> np.ndarray:
    """Tiled position of every DXT block (16 bytes) of a w x h texture."""
    return tiled_index(w // 4, h // 4, 4)


def dds(w: int, h: int, blocks: bytes) -> bytes:
    """A DXT5 .dds file around linear blocks, for Pillow to decode."""
    return (b'DDS ' + struct.pack('<7I', 124, 0x81007, h, w, len(blocks), 0, 1) + b'\0' * 44
            + struct.pack('<2I4s5I', 32, 4, b'DXT5', 0, 0, 0, 0, 0)
            + struct.pack('<5I', 0x1000, 0, 0, 0, 0) + blocks)


def from_game(texels: bytes, w: int, h: int) -> Image.Image:
    """Game layout (tiled, 8in16) -> image."""
    tiled = np.frombuffer(texels, np.uint8).reshape(-1, 16)
    linear = tiled[block_index(w, h)].reshape(-1, 2)[:, ::-1].reshape(-1)
    return Image.open(io.BytesIO(dds(w, h, linear.tobytes()))).convert('RGBA')


def to_game(img: Image.Image) -> bytes:
    """Image -> game layout: DXT5 (Pillow's encoder), 8in16, tiled."""
    w, h = img.size
    buf = io.BytesIO()
    img.convert('RGBA').save(buf, format='DDS', pixel_format='DXT5')
    data = buf.getvalue()
    assert data[:4] == b'DDS ' and data[84:88] == b'DXT5', 'Pillow did not write DXT5'
    linear = np.frombuffer(data[128:128 + w * h], np.uint8).reshape(-1, 2)[:, ::-1]
    tiled = np.empty((w * h // 16, 16), np.uint8)
    tiled[block_index(w, h).reshape(-1)] = linear.reshape(-1, 16)
    return tiled.tobytes()


def fnv1a64(data: bytes) -> int:
    """FNV-1a 64 over 8-byte words (big-endian), as the C++ hook computes it."""
    h = 0xCBF29CE484222325
    for w in np.frombuffer(data, '>u8').tolist():
        h = ((h ^ w) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return h


def read_original(game: Path, archive: str, movie: str, file: str) -> bytes:
    with open(game / archive, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        for name, off, size in archives.eb_entries(m):
            if name == movie:
                return archives.bigf_files(bytes(m[off:off + size]))[file]
    raise SystemExit(f'{movie} not found in {archive}')


def check_header(xpr: bytes, w: int, h: int) -> None:
    """The layout the hook and this script assume: one TX2D, DXT5 w x h, tiled, 8in16."""
    assert xpr[:4] == b'XPR2' and len(xpr) == HEADER + w * h, (xpr[:4], len(xpr))
    header_size, data_size, count = struct.unpack('>III', xpr[4:16])
    assert (header_size + 12, data_size, count) == (HEADER, w * h, 1)
    kind, offset = struct.unpack('>4sI', xpr[16:24])
    assert kind == b'TX2D'
    d0, d1, d2 = struct.unpack('>3I', xpr[12 + offset + 0x1C:12 + offset + 0x28])
    assert d1 & 0x3F == 0x14 and (d1 >> 6) & 3 == 1 and d1 >> 12 == 0, hex(d1)  # DXT5, 8in16
    assert d0 >> 31 == 1 and ((d0 >> 22) & 0x1FF) * 32 == w, hex(d0)  # tiled, pitch
    assert ((d2 & 0x1FFF) + 1, ((d2 >> 13) & 0x1FFF) + 1) == (w, h), hex(d2)


def background(src: Path) -> Image.Image:
    """The picture scaled to 1280x720 in the top-left of 2048x1024, its last row and column repeated."""
    pic = np.asarray(Image.open(src).convert('RGB').resize((PIC_W, PIC_H), Image.LANCZOS))
    tex = np.empty((1024, 2048, 3), np.uint8)
    tex[:PIC_H, :PIC_W] = pic
    tex[:PIC_H, PIC_W:] = pic[:, -1:]
    tex[PIC_H:] = tex[PIC_H - 1]
    return Image.fromarray(tex)


def recomp_in_colour(img: Image.Image) -> Image.Image:
    """The logo with its RECOMP line (the rows under the widest gap below the banner) in RECOMP_COLOUR."""
    rgba = np.asarray(img.convert('RGBA')).copy()
    rows = np.flatnonzero((rgba[..., 3] > 8).any(1))
    gaps = np.diff(rows)
    lower = rows[:-1] > (rows[0] + rows[-1]) // 2
    assert (gaps[lower] > 1).any(), 'no gap between the banner and the RECOMP line'
    cut = rows[1:][lower][np.argmax(gaps[lower])]
    assert rows[-1] - cut < (rows[-1] - rows[0]) // 6, 'the RECOMP line is taller than expected'
    rgba[cut:, :, :3] = RECOMP_COLOUR
    return Image.fromarray(rgba, 'RGBA')


def logo(src: Path) -> Image.Image:
    """The logo cropped to its alpha, fitted to LOGO_BOX, on a transparent 512x512."""
    img = recomp_in_colour(Image.open(src))
    img = img.crop(img.getchannel('A').point(lambda a: 255 if a > 2 else 0).getbbox())
    x0, y0, x1, y1 = LOGO_BOX
    box_w, box_h = (x1 - x0) - 2 * LOGO_MARGIN, y1 - y0
    scale = min(box_w / img.width, box_h / img.height)
    size = (round(img.width * scale), round(img.height * scale))
    # Resize premultiplied, so transparent texels don't darken the edges.
    img = img.convert('RGBa').resize(size, Image.LANCZOS).convert('RGBA')
    tex = Image.new('RGBA', (512, 512), (0, 0, 0, 0))
    tex.paste(img, ((x0 + x1 - size[0]) // 2, (y0 + y1 - size[1]) // 2))
    out = bleed(tex)
    assert not np.asarray(out)[LOGO_QUAD[1]:, :, 3].any() and not np.asarray(out)[:, LOGO_QUAD[0]:, 3].any()
    return out


def bleed(tex: Image.Image) -> Image.Image:
    """Transparent texels take the nearby logo colour (a wide premultiplied blur, divided out)."""
    rgba = np.asarray(tex).astype(np.float64)
    alpha = rgba[..., 3:] / 255
    pre = Image.fromarray(np.clip(rgba[..., :3] * alpha, 0, 255).astype(np.uint8))
    blur_rgb = np.asarray(pre.filter(ImageFilter.GaussianBlur(6))).astype(np.float64)
    blur_a = np.asarray(Image.fromarray((alpha[..., 0] * 255).astype(np.uint8))
                        .filter(ImageFilter.GaussianBlur(6))).astype(np.float64)[..., None] / 255
    fill = np.where(blur_a > 1e-3, blur_rgb / np.maximum(blur_a, 1e-3), 0)
    rgb = np.where(alpha > 0, rgba[..., :3], fill)
    out = np.dstack([np.clip(rgb, 0, 255), rgba[..., 3]]).astype(np.uint8)
    return Image.fromarray(out, 'RGBA')


def psnr(a: Image.Image, b: Image.Image, box: tuple[int, int], mode: str) -> float:
    x = np.asarray(a.convert(mode), np.float64)[:box[1], :box[0]]
    y = np.asarray(b.convert(mode), np.float64)[:box[1], :box[0]]
    if mode == 'RGBA':  # colour only where it shows, weighted by alpha; alpha everywhere
        w = x[..., 3:] / 255
        err = np.concatenate([((x[..., :3] - y[..., :3]) * w) ** 2, (x[..., 3:] - y[..., 3:]) ** 2], -1)
    else:
        err = (x - y) ** 2
    return 10 * np.log10(255 ** 2 / max(err.mean(), 1e-9))


# ---- The main menu's logo ---------------------------------------------------------------------
#
# The main menu (menu.big in boot.big, the frame every front-end menu uses) draws the old logo
# over the Stanley Cup in the left panel: the image file "118" (512x128 DXT5, alpha), on shape
# character 119, whose geometry shows texels 0-300 x 0-100 at 1:1. One place record in the
# movie's Apt data (file "0", MENU_RECORD_AT) puts character 119 at depth 4 with the matrix
# [1 0 0 1 | 17 149.35]; on screen texel (0, 0) lands at MENU_TEXEL0 (1280x720). The old logo is
# wide (the EA circle beside NHL, the banner under both). The user's logo is stacked, so it is
# laid out the old way from its own four bands (circle, NHL with the shield, banner, RECOMP),
# each at the user's proportions; the user chose that ("option B") and asked for it a little
# bigger than the 300x100 quad allows, so the hook also scales the record's matrix (a and d).
# Only the scale: the game keeps the instance at its own position whatever the record's
# translation says (a moved translation had no effect in game, 2026-12-15), so the quad grows
# about the shape's origin, texel MENU_SHAPE_TEXEL, at MENU_TEXEL0 + MENU_SHAPE_TEXEL on screen.
# The logo is drawn into the texels so that on screen it is MENU_WIDTH wide and centred on
# MENU_CENTRE (the old logo's centre, on the cup's axis), as near as the quad's texels allow.
# (It overlaps the loading circles left of the old EA circle; those go soon after the menu
# opens, and the user is fine with it.)

MENU_ARCHIVE, MENU_MOVIE, MENU_IMAGE = 'boot.big', 'menu.big', '118'
MENU_QUAD = (300, 100)                # the texels the quad shows
MENU_TEXEL0 = (86.0, 210.0)           # screen position of texel (0, 0) as the game has it
MENU_RECORD_AT = 0x3FC0               # two place records: depth 1 (char 116), depth 4 (char 119)
MENU_MATRIX_AT = 0x401C               # the second one's matrix: a b c d tx ty (floats)
MENU_MATRIX = (1.0, 0.0, 0.0, 1.0, 17.0, 149.35)
MENU_SHAPE_TEXEL = (17, 24)           # the texel at geometry 119's origin (vertex 0, 0)
MENU_WIDTH = 292                      # the new logo's width on screen
MENU_CENTRE = (231.5, 259.5)          # the old logo's centre on screen, on the cup's axis
MENU_GAPS = (4, 3, 3)                 # circle-NHL, NHL-banner, banner-RECOMP, screen pixels


def logo_bands(img: Image.Image) -> list[Image.Image]:
    """The logo's four bands (EA circle, NHL with the shield, banner, RECOMP), each cropped."""
    a = np.asarray(img)[..., 3] > 8
    rows = np.flatnonzero(a.any(1))
    runs = np.split(rows, np.flatnonzero(np.diff(rows) > 1) + 1)
    assert len(runs) == 4, f'expected 4 bands in the logo, found {len(runs)}'
    def crop(r):
        band = img.crop((0, int(r[0]), img.width, int(r[-1]) + 1))
        return band.crop(band.getchannel('A').point(lambda v: 255 if v > 8 else 0).getbbox())
    return [crop(r) for r in runs]


def menu_layout(src: Path):
    """The wide layout on screen: each band's box (x, y, w, h), the scale, texel (0, 0) on screen."""
    circle, nhl, banner, recomp = logo_bands(recomp_in_colour(Image.open(src)))
    g1, g2, g3 = MENU_GAPS
    nhl_ratio = nhl.height / circle.height      # NHL row height against the circle, as drawn
    per_c = circle.width / circle.height + nhl_ratio * nhl.width / nhl.height
    c = (MENU_WIDTH - g1) / per_c
    cw, nh = circle.width * c / circle.height, nhl_ratio * c
    nw = nhl.width * nh / nhl.height
    bh = banner.height * MENU_WIDTH / banner.width
    rw = MENU_WIDTH * recomp.width / banner.width   # RECOMP as wide against the banner as drawn
    rh = recomp.height * rw / recomp.width
    height = c + g2 + bh + g3 + rh
    # Scaled so the logo fits the quad's texels with a texel to spare each side.
    scale = max(1.0, MENU_WIDTH / (MENU_QUAD[0] - 2), height / (MENU_QUAD[1] - 2))
    # Texel t lands at shape + scale * (t - MENU_SHAPE_TEXEL); keep the logo inside texels 1..n-1.
    shape = (MENU_TEXEL0[0] + MENU_SHAPE_TEXEL[0], MENU_TEXEL0[1] + MENU_SHAPE_TEXEL[1])
    centre = []
    for axis, size in ((0, MENU_WIDTH), (1, height)):
        lo = shape[axis] + scale * (1 - MENU_SHAPE_TEXEL[axis]) + size / 2
        hi = shape[axis] + scale * (MENU_QUAD[axis] - 1 - MENU_SHAPE_TEXEL[axis]) - size / 2
        assert lo <= hi, ('width', 'height')[axis]
        centre.append(float(np.clip(MENU_CENTRE[axis], lo, hi)))
    cx, cy = centre
    x0, y0 = cx - MENU_WIDTH / 2, cy - height / 2
    boxes = [(x0, y0, cw, c), (x0 + cw + g1, y0 + (c - nh) / 2, nw, nh),
             (x0, y0 + c + g2, MENU_WIDTH, bh), (cx - rw / 2, y0 + c + g2 + bh + g3, rw, rh)]
    origin = (shape[0] - scale * MENU_SHAPE_TEXEL[0], shape[1] - scale * MENU_SHAPE_TEXEL[1])
    return [circle, nhl, banner, recomp], boxes, scale, origin


def menu_records(game: Path) -> bytes:
    """The two place records the hook checks, from the movie's Apt data, checked."""
    apt = read_original(game, MENU_ARCHIVE, MENU_MOVIE, '0')
    assert apt.startswith(b'Apt Data:1:7:4\x1a\0'), apt[:16]
    records = apt[MENU_RECORD_AT:MENU_RECORD_AT + 0x80]
    words = struct.unpack('>32I', records)
    assert words[3:7] == (3, 0x26, 1, 0x74) and words[19:23] == (3, 0x26, 4, 0x77), words
    matrix = struct.unpack('>6f', apt[MENU_MATRIX_AT:MENU_MATRIX_AT + 24])
    assert MENU_MATRIX_AT == MENU_RECORD_AT + 0x40 + 0x1C
    assert np.allclose(matrix, MENU_MATRIX, atol=1e-4), matrix
    # Only this record places character 119.
    places = [i for i in range(0, len(apt) - 28, 4) if apt[i + 24:i + 28] == struct.pack('>I', 0x77)
              and apt[i + 12:i + 16] == struct.pack('>I', 3)]
    assert places == [MENU_RECORD_AT + 0x40], [hex(i) for i in places]
    return records


def menu_logo(src: Path) -> Image.Image:
    """The wide logo drawn into the texels the quad shows (at 1 / scale), on a transparent 512x128."""
    bands, boxes, scale, origin = menu_layout(src)
    tex = Image.new('RGBA', (512, 128), (0, 0, 0, 0))
    for band, (x, y, w, h) in zip(bands, boxes):
        tx, ty = (x - origin[0]) / scale, (y - origin[1]) / scale
        size = (round(w / scale), round(h / scale))
        img = band.convert('RGBa').resize(size, Image.LANCZOS).convert('RGBA')
        tex.alpha_composite(img, (round(tx), round(ty)))
    out = np.asarray(tex).copy()
    assert not out[MENU_QUAD[1]:, :, 3].any() and not out[:, MENU_QUAD[0]:, 3].any()
    return bleed(Image.fromarray(out, 'RGBA'))


# ---- The intro movie's logo -------------------------------------------------------------------
#
# ealogo.vp6 (cacheboot.big) is 365 frames at 1280x720. After the EA logo it fades to black, then
# the arena comes up in steps with the old logo over it: a black silhouette first, brightening,
# then at frame 290 a cut to the full arena, which is exactly the press start screen's arena
# texture (03_pressstart.big file "2", the "plate") with the old logo at full strength, until the
# last frame cuts to the press start screen itself. The logo is the title logo texture, placed at
# INTRO_LOGO_AT (sub-pixel; fitted to the movie). So inside the logo's box every logo frame is
#
#     F = B * (1 - alpha * a_old) + ab * L_old     (L premultiplied by its alpha)
#
# with B the background, alpha the logo's opacity and ab its opacity times brightness, both per
# frame. Fitting B ~ g * plate there makes it linear: F = g P - (g alpha) P a_old + ab L_old.
# The game swaps the logo with the same model: B comes back from F where the old logo lets
# enough through (1 - alpha a_old > INTRO_MIN_SEEN), from g * plate where it doesn't, and
#
#     out = B * (1 - alpha * a_new) + ab * L_new.
#
# It works in the decoder's YUV (BT.601, TV range: the plate converts to within 1.5 levels of
# the movie), centred (Y - 16, U - 128, V - 128), where all of this is linear. L_old comes from the
# movie itself, from the average of the full-strength frames, so the old logo leaves nothing
# behind. Each frame also has a fingerprint, the mean luma of 8 regions, which the game checks
# before it touches a frame: another movie, or a different version of this one, is left alone.

INTRO_ARCHIVE, INTRO_MOVIE = 'cacheboot.big', 'ealogo.vp6'
INTRO_W, INTRO_H = 1280, 720
INTRO_LOGO_AT = (400.75, 116.25)   # screen position of the logo texture's texel (0, 0)
INTRO_HOLD = (300, 365)            # frames at full strength over the plate (end exclusive)
INTRO_SEARCH_FROM = 150            # the EA logo is over by here
INTRO_MIN_SEEN = 0.15              # least background share to recover B from a frame
INTRO_MAGIC = b'NHLINTR1'
INTRO_FIX = 16                     # premultiplied colours are stored as int16 x 16
INTRO_STEP = 4                     # fingerprint: every 4th pixel each way


def bt601(rgb: np.ndarray) -> np.ndarray:
    """RGB (0-255) -> centred BT.601 TV-range Y'U'V' (Y - 16, U - 128, V - 128), per pixel."""
    m = np.array([[65.481, 128.553, 24.966], [-37.797, -74.203, 112.0], [112.0, -93.786, -18.214]])
    return rgb.astype(np.float64) / 255 @ m.T


def placed(tex: Image.Image) -> tuple[np.ndarray, np.ndarray]:
    """A logo texture as the movie shows it: alpha (0-1) and RGB, 1280x720, bilinear."""
    x, y = INTRO_LOGO_AT
    t = tex.crop((0, 0) + LOGO_QUAD).transform((INTRO_W, INTRO_H), Image.AFFINE,
                                                (1, 0, -x, 0, 1, -y), resample=Image.BILINEAR)
    a = np.asarray(t).astype(np.float64)
    return a[..., 3] / 255, a[..., :3]


def half(x: np.ndarray) -> np.ndarray:
    """2x2 average: luma resolution -> chroma resolution."""
    return x.reshape(x.shape[0] // 2, 2, x.shape[1] // 2, 2, *x.shape[2:]).mean((1, 3))


def decode_movie(game: Path):
    """Yields (frame number, Y, U, V) of the intro, decoded by ffmpeg, as uint8 planes."""
    with open(game / INTRO_ARCHIVE, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        movie = next((bytes(m[o:o + n]) for name, o, n in archives.eb_entries(m)
                      if name == INTRO_MOVIE), None)
    if movie is None:
        raise SystemExit(f'{INTRO_MOVIE} not found in {INTRO_ARCHIVE}')
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / INTRO_MOVIE
        path.write_bytes(movie)
        try:
            proc = subprocess.Popen(['ffmpeg', '-v', 'error', '-i', str(path), '-f', 'rawvideo',
                                     '-pix_fmt', 'yuv420p', '-'], stdout=subprocess.PIPE)
        except FileNotFoundError:
            raise SystemExit('the intro needs ffmpeg on PATH')
        size = INTRO_W * INTRO_H
        n = 0
        while (buf := proc.stdout.read(size * 3 // 2)) and len(buf) == size * 3 // 2:
            planes = np.frombuffer(buf, np.uint8)
            yield (n, planes[:size].reshape(INTRO_H, INTRO_W),
                   planes[size:size * 5 // 4].reshape(INTRO_H // 2, INTRO_W // 2),
                   planes[size * 5 // 4:].reshape(INTRO_H // 2, INTRO_W // 2))
            n += 1
        if proc.wait() != 0:
            raise SystemExit('ffmpeg could not decode the intro')


def fingerprint_regions(box: tuple[int, int, int, int]) -> list[tuple[int, int, int, int]]:
    """Four regions around the logo's box and its four quarters (x0, y0, x1, y1), multiples of 4."""
    x0, y0, x1, y1 = box
    xm, ym = (x0 + x1) // 2 & ~3, (y0 + y1) // 2 & ~3
    return [(0, 0, INTRO_W, y0), (0, y1, INTRO_W, INTRO_H), (0, y0, x0, y1), (x1, y0, INTRO_W, y1),
            (x0, y0, xm, ym), (xm, y0, x1, ym), (x0, ym, xm, y1), (xm, ym, x1, y1)]


def fingerprint(y: np.ndarray, regions) -> list[float]:
    return [float(y[y0:y1:INTRO_STEP, x0:x1:INTRO_STEP].mean()) for x0, y0, x1, y1 in regions]


def swap_plane(f, p, lo, lw, ao, aw, g, alpha, ab, offset):
    """The game's per-pixel swap (src/nhllegacy_bootart.cpp, IntroLogo::Apply), on one plane."""
    v = f.astype(np.float64) - offset
    seen = 1 - alpha * ao
    b = np.where(seen > INTRO_MIN_SEEN, (v - ab * lo) / np.maximum(seen, INTRO_MIN_SEEN), g * p)
    out = np.clip(np.round(b * (1 - alpha * aw) + ab * lw + offset), 0, 255)
    return np.where((ao > 0) | (aw > 0), out, f)


def intro_logo(game: Path, title: bytes, new_logo: Image.Image, preview: Path | None) -> tuple[bytes, str]:
    """Builds intro-logo.bin; returns it and a one-line report."""
    plate = from_game(title[HEADER:], 2048, 1024).convert('RGB').crop((0, 0, INTRO_W, INTRO_H))
    old_tex = from_game(read_original(game, 'cacheboot.big', '03_pressstart.big', '4')[HEADER:], 512, 512)
    a_old, _ = placed(old_tex)
    a_new, rgb_new = placed(new_logo)
    # The box: everything either logo touches, on even lines and columns (chroma pixels).
    ys, xs = np.nonzero((a_old > 0) | (a_new > 0))
    box = (int(xs.min()) & ~3, int(ys.min()) & ~3, int(xs.max()) + 4 & ~3, int(ys.max()) + 4 & ~3)
    x0, y0, x1, y1 = box
    regions = fingerprint_regions(box)
    luma = (slice(y0, y1), slice(x0, x1))
    chroma = (slice(y0 // 2, y1 // 2), slice(x0 // 2, x1 // 2))

    # Layers, centred YUV, cut to the box: plate, alphas, new logo premultiplied.
    p_yuv = bt601(np.asarray(plate))
    lw_yuv = bt601(rgb_new) * a_new[..., None]
    layers = {
        'p': [p_yuv[..., 0][luma], half(p_yuv[..., 1])[chroma], half(p_yuv[..., 2])[chroma]],
        'lw': [lw_yuv[..., 0][luma], half(lw_yuv[..., 1])[chroma], half(lw_yuv[..., 2])[chroma]],
        'ao': [a_old[luma], half(a_old)[chroma]],
        'aw': [a_new[luma], half(a_new)[chroma]],
    }
    offsets = (16.0, 128.0, 128.0)

    # The movie: box crops and fingerprints of the frames after the EA logo.
    frames, prints = {}, {}
    for n, y, u, v in decode_movie(game):
        if n < INTRO_SEARCH_FROM:
            continue
        frames[n] = (y[luma].copy(), u[chroma].copy(), v[chroma].copy())
        prints[n] = fingerprint(y, regions)
    last = max(frames)
    assert last + 1 == INTRO_HOLD[1], f'the intro has {last + 1} frames, expected {INTRO_HOLD[1]}'

    # The old logo, premultiplied, from the full-strength frames; the plate's small bias there.
    hold = range(*INTRO_HOLD)
    lo, bias = [], []
    for i in range(3):
        mean = np.mean([frames[n][i].astype(np.float64) for n in hold], 0) - offsets[i]
        ao = layers['ao'][min(i, 1)]
        clear = ao == 0
        bias.append(float((mean - layers['p'][i])[clear].mean()))
        layers['p'][i] = layers['p'][i] + bias[-1]
        lo.append(mean - layers['p'][i] * (1 - ao))
    layers['lo'] = lo
    assert max(abs(b) for b in bias) < 3, f'the plate is off the movie by {bias}'

    # Each frame's g, alpha, ab: least squares on the luma inside the old logo.
    ao, p, lo_y = layers['ao'][0], layers['p'][0], layers['lo'][0]
    sel = ao > 0.02
    fits = {}
    for n in sorted(frames):
        f = frames[n][0].astype(np.float64)[sel] - offsets[0]
        a = np.stack([p[sel], -(p * ao)[sel], lo_y[sel]], 1)
        (g, galpha, ab), *_ = np.linalg.lstsq(a, f, rcond=None)
        alpha = galpha / g if g > 0.002 else 1.0
        fits[n] = (g, float(np.clip(alpha, 0, 1)), ab, float(np.abs(a @ (g, galpha, ab) - f).mean()))
    # The logo frames: the run, up to the last frame, in which the logo is there (silhouette or lit).
    present = lambda n: fits[n][2] > 0.0005 or (fits[n][1] > 0.5 and fits[n][0] > 0.005)
    first = last
    while first - 1 in fits and present(first - 1):
        first -= 1
    assert last - first > 100, f'the logo is only in frames {first}-{last}'
    worst = max(fits[n][3] for n in range(first, last + 1))
    assert worst < 3, f'the logo model misses frame by {worst:.2f} levels'

    # Check: the swap on the full-strength frames against the plate with the new logo.
    errors = []
    for n in hold:
        g, alpha, ab, _ = fits[n]
        out = swap_plane(frames[n][0], layers['p'][0], layers['lo'][0], layers['lw'][0],
                         layers['ao'][0], layers['aw'][0], g, alpha, ab, offsets[0])
        ideal = layers['p'][0] * (1 - layers['aw'][0]) + layers['lw'][0] + offsets[0]
        touched = (layers['ao'][0] > 0) | (layers['aw'][0] > 0)
        errors.append(np.abs(out - ideal)[touched].mean())
    swap_error = float(np.mean(errors))
    assert swap_error < 3, f'the swapped logo is off by {swap_error:.2f} levels'

    if preview:
        for n in (first + 20, 262, 285, 300, last):
            g, alpha, ab, _ = fits[n]
            planes = [swap_plane(frames[n][i], layers['p'][i], layers['lo'][i], layers['lw'][i],
                                 layers['ao'][min(i, 1)], layers['aw'][min(i, 1)], g, alpha, ab,
                                 offsets[i]) for i in range(3)]
            for name, img in (('old', frames[n]), ('new', planes)):
                yy = np.asarray(img[0], np.float64) - 16
                uu = np.repeat(np.repeat(np.asarray(img[1], np.float64) - 128, 2, 0), 2, 1)
                vv = np.repeat(np.repeat(np.asarray(img[2], np.float64) - 128, 2, 0), 2, 1)
                rgb = np.stack([1.164 * yy + 1.596 * vv, 1.164 * yy - 0.392 * uu - 0.813 * vv,
                                1.164 * yy + 2.017 * uu], -1)
                Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8)).save(
                    preview / f'intro-{n}-{name}.png')

    # The file: header, regions, per-frame values, then the layers.
    out = bytearray(INTRO_MAGIC)
    out += struct.pack('<8I', INTRO_W, INTRO_H, x0, y0, x1 - x0, y1 - y0, first, last + 1 - first)
    out += b''.join(struct.pack('<4I', *r) for r in regions)
    for n in range(first, last + 1):
        g, alpha, ab, _ = fits[n]
        out += struct.pack('<11f', g, alpha, ab, *prints[n])
    fixed = lambda x: np.clip(np.round(x * INTRO_FIX), -32768, 32767).astype('<i2').tobytes()
    unit = lambda x: np.round(np.clip(x, 0, 1) * 255).astype(np.uint8).tobytes()
    for res in range(2):
        out += unit(layers['ao'][res]) + unit(layers['aw'][res])
    for i in range(3):
        out += fixed(layers['p'][i]) + fixed(layers['lo'][i]) + fixed(layers['lw'][i])
    report = (f'frames {first}-{last}, box {x1 - x0}x{y1 - y0} at ({x0}, {y0}), model within '
              f'{worst:.2f} levels, swap off the ideal by {swap_error:.2f} (decoder noise ~1.5)')
    return bytes(out), report


def check_cpp(table: dict[str, tuple[int, int]], partial: bool = False) -> None:
    """The C++ table matches: all of it, or (partial) the entries in table."""
    text = CPP.read_text(encoding='utf-8')
    m = re.search(r'constexpr \w+ kHeaderSize = (\w+);', text)
    if not m or m.group(1) != f'0x{HEADER:X}u':
        raise SystemExit(f'{CPP.name}: kHeaderSize is {m and m.group(1)}, the game needs 0x{HEADER:X}u')
    found = {name: (size, hash_) for name, size, hash_ in
             re.findall(r'\{"(NHLLEGACY_\w+)", (0x\w+u), (0x\w+ull)', text)}
    want = {name: (f'0x{size:X}u', f'0x{hash_:016X}ull') for name, (size, hash_) in table.items()}
    if partial:
        found = {name: found.get(name) for name in want}
    if found != want:
        raise SystemExit(f'{CPP.name}: kReplacements is\n  {found}\nthe game needs\n  {want}')
    m = re.search(r'constexpr char kIntroMagic\[\] = "(\w+)";', text)
    if not m or m.group(1).encode() != INTRO_MAGIC:
        raise SystemExit(f'{CPP.name}: kIntroMagic is {m and m.group(1)}, the file has {INTRO_MAGIC}')
    for name, value in (('kIntroFixed', INTRO_FIX), ('kIntroMinSeen', INTRO_MIN_SEEN),
                        ('kIntroStep', INTRO_STEP)):
        m = re.search(rf'constexpr \w+ {name} = ([\d.]+)f?;', text)
        if not m or float(m.group(1)) != value:
            raise SystemExit(f'{CPP.name}: {name} is {m and m.group(1)}, the script uses {value}')


# ---- Elsewhere in the game ---------------------------------------------------------------------
#
# The old logo is in more of the game's menus than the press start screen and the main menu. A
# sweep of every APT texture in the game data (all 29600, decoded and matched against the old
# logo with SIFT, 2026-12-15) found the ones in ELSEWHERE; the movies have it only in the intro,
# and the Games on Demand splash (ddpsplash.big) only shows on the DDP edition (gIsDDP), so it
# stays. The new logo goes where the old one was: stacked where the old one is stacked, else in
# the main menu's wide layout, fitted inside the old logo's box. How the old one goes:
#   'clear'  the texture is the old logo alone on transparency: the new texture is the new logo
#            alone, built from the user's art only, so it is committed (assets/boot/).
#   'keep'   on transparency beside other art (the HUT tutorial's shield): the old logo's texels
#            are made transparent, then the new logo is drawn.
#   'paint'  on a picture (the manual's covers, a world map, a pack card): the old logo's texels
#            are painted over from around them (OpenCV's inpaint), then the new logo is drawn.
# 'keep' and 'paint' textures hold the game's own art, so they are built from your copy of the
# game into the boot-art folder (see the top), never committed, and read by the game at boot.
# Each file is named after its resource (NHLLEGACY_SCENARIO_LOGO -> scenario-logo.xpr);
# CMakeLists.txt embeds the 'clear' ones (NHLLEGACY_BOOT_ART_NAMES).
# The old logo's texels are found by fitting the main menu's old logo (menu.big "118", the same
# art) to the texture: SIFT matches, a similarity transform (RANSAC), and its alpha warped over.
# RECOMP is light silver over a dark background, and the user's navy over a light one.

ELSEWHERE = [
    # resource, archive, movie, file, layout, mode
    # (subscreenscenariomodedescription.big's file "20" is the same texture as "17": one entry.)
    ('NHLLEGACY_SCENARIO_LOGO',  'boot.big',    'subscreenscenariomodedescription.big', '17', 'stacked', 'clear'),
    ('NHLLEGACY_MESSAGE_LOGO',   'boot.big',    'subscreendynamicmsg.big',              '15', 'stacked', 'clear'),
    ('NHLLEGACY_COACH_LOGO',     'cache.big',   'coachgraphic4.big',                    '2',  'wide',    'clear'),
    ('NHLLEGACY_REEBOK_LOGO',    'cache.big',   'reebok02.big',                         '2',  'wide',    'clear'),
    ('NHLLEGACY_SIM_LOGO',       'cache.big',   'simintervention.big',                  '65', 'wide',    'clear'),
    ('NHLLEGACY_HUT_TUTORIAL',   'cache.big',   'tutorial_0.big',                       '4',  'wide',    'keep'),
    ('NHLLEGACY_HUT_TUTORIAL_FR', 'cache.big',  'tutorial_0.big',                       '6',  'wide',    'keep'),
    ('NHLLEGACY_MANUAL_1',       'nocache.big', 'igm_01.big',                           '2',  'wide',    'paint'),
    ('NHLLEGACY_MANUAL_2',       'nocache.big', 'igm_01.big',                           '4',  'wide',    'paint'),
    ('NHLLEGACY_MANUAL_3',       'nocache.big', 'igm_01.big',                           '6',  'wide',    'paint'),
    ('NHLLEGACY_MANUAL_4',       'nocache.big', 'igm_01.big',                           '8',  'wide',    'paint'),
    ('NHLLEGACY_MANUAL_5',       'nocache.big', 'igm_01.big',                           '10', 'wide',    'paint'),
    ('NHLLEGACY_MANUAL_6',       'nocache.big', 'igm_01.big',                           '12', 'wide',    'paint'),
    ('NHLLEGACY_MANUAL_7',       'nocache.big', 'igm_01.big',                           '14', 'wide',    'paint'),
    ('NHLLEGACY_WORLD_MAP',      'cache.big',   '1_4.big',                              '2',  'wide',    'paint'),
    ('NHLLEGACY_PACK_CARD',      'cache.big',   'packs_category_0_en.big',              '2',  'wide',    'paint'),
]
LIGHT = 140          # mean luma under the logo above which RECOMP stays the user's navy
FORMATS = {0x14: ('DXT5', 1, 4), 0x06: ('8888', 4, 2)}   # bytes a texel, log2 of the tiled element


def read_anywhere(game: Path, archive: str, movie: str, file: str) -> bytes:
    """The file from the first copy of the movie that has it (some archives hold a movie twice)."""
    with open(game / archive, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        for name, off, size in archives.eb_entries(m):
            if name == movie:
                files = archives.bigf_files(bytes(m[off:off + size]))
                if file in files:
                    return files[file]
    raise SystemExit(f'{movie} file {file} not found in {archive}')


def texture_info(xpr: bytes) -> tuple[int, int, int]:
    """(w, h, format) of an XPR2 holding one tiled DXT5 or 8888 texture, texels right after HEADER."""
    header_size, data_size, count = struct.unpack('>III', xpr[4:16])
    kind, offset = struct.unpack('>4sI', xpr[16:24])
    assert xpr[:4] == b'XPR2' and count == 1 and kind == b'TX2D' and header_size + 12 == HEADER
    d0, d1, d2 = struct.unpack('>3I', xpr[12 + offset + 0x1C:12 + offset + 0x28])
    w, h, fmt = (d2 & 0x1FFF) + 1, ((d2 >> 13) & 0x1FFF) + 1, d1 & 0x3F
    assert fmt in FORMATS and d1 >> 12 == 0 and d0 >> 31 == 1, (hex(d0), hex(d1))
    assert (d1 >> 6) & 3 == (1 if fmt == 0x14 else 2), 'endian: 8in16 for DXT5, 8in32 for 8888'
    assert data_size == w * h * FORMATS[fmt][1] == len(xpr) - HEADER, 'one level, no mips'
    return w, h, fmt


def decode_texture(xpr: bytes) -> Image.Image:
    w, h, fmt = texture_info(xpr)
    if fmt == 0x14:
        return from_game(xpr[HEADER:], w, h)
    texels = np.frombuffer(xpr[HEADER:], np.uint8).reshape(-1, 4)[:, ::-1]     # 8in32: B G R A
    return Image.fromarray(texels[tiled_index(w, h, 2).reshape(-1)].reshape(h, w, 4)[..., [2, 1, 0, 3]].copy(), 'RGBA')


def encode_texture(img: Image.Image, fmt: int) -> bytes:
    if fmt == 0x14:
        return to_game(img)
    w, h = img.size
    linear = np.asarray(img.convert('RGBA'))[..., [2, 1, 0, 3]].reshape(-1, 4)
    tiled = np.empty_like(linear)
    tiled[tiled_index(w, h, 2).reshape(-1)] = linear
    return tiled[:, ::-1].tobytes()


def grey(img: Image.Image) -> np.ndarray:
    a = np.asarray(img.convert('RGBA')).astype(np.float64)
    rgb = a[..., :3] * a[..., 3:] / 255 + 128 * (1 - a[..., 3:] / 255)
    return np.clip(rgb @ [0.299, 0.587, 0.114], 0, 255).astype(np.uint8)


def old_logo_alpha(old_wide: Image.Image, img: Image.Image) -> np.ndarray:
    """The old logo's alpha over the texture: the menu's old logo fitted by SIFT and RANSAC."""
    import cv2
    sift = cv2.SIFT_create()
    tk, td = sift.detectAndCompute(grey(old_wide), None)
    ik, idesc = sift.detectAndCompute(grey(img), None)
    matches = cv2.BFMatcher(cv2.NORM_L2).knnMatch(td, idesc, k=2)
    good = [a for a, *b in matches if b and a.distance < 0.75 * b[0].distance]
    src = np.float32([tk[a.queryIdx].pt for a in good]); dst = np.float32([ik[a.trainIdx].pt for a in good])
    m, inliers = cv2.estimateAffinePartial2D(src, dst, method=cv2.RANSAC, ransacReprojThreshold=2.0)
    assert m is not None and inliers.sum() >= 20, f'old logo not found ({0 if m is None else inliers.sum()} matches)'
    alpha = np.asarray(old_wide.convert('RGBA'))[..., 3].astype(np.float32)
    # The texels' centres: warp in pixel-centre coordinates (cv2 maps pixel centres to centres).
    return cv2.warpAffine(alpha, m, img.size, flags=cv2.INTER_LINEAR), m, int(inliers.sum())


def wide_bands(src: Path, recomp: bool):
    img = Image.open(src).convert('RGBA')
    return logo_bands(recomp_in_colour(img) if recomp else img)


def wide_layer(bands, size: tuple[int, int], box: tuple[float, float, float, float]) -> Image.Image:
    """The new logo in the main menu's wide layout, fitted inside box, on a transparent layer."""
    circle, nhl, banner, recomp = bands
    g1, g2, g3 = (v / MENU_WIDTH for v in MENU_GAPS)          # gaps against the logo's width
    nhl_ratio = nhl.height / circle.height
    c = (1 - g1) / (circle.width / circle.height + nhl_ratio * nhl.width / nhl.height)
    cw, nh = circle.width * c / circle.height, nhl_ratio * c
    nw, bh = nhl.width * nh / nhl.height, banner.height / banner.width
    rw = recomp.width / banner.width; rh = recomp.height * rw / recomp.width
    height = c + g2 + bh + g3 + rh                             # at width 1
    x0, y0, x1, y1 = box
    width = min(x1 - x0, (y1 - y0) / height)
    ox, oy = (x0 + x1 - width) / 2, (y0 + y1 - width * height) / 2
    parts = [(circle, 0, 0, cw, c), (nhl, cw + g1, (c - nh) / 2, nw, nh), (banner, 0, c + g2, 1, bh),
             ((recomp), (1 - rw) / 2, c + g2 + bh + g3, rw, rh)]
    return paste_parts(parts, size, ox, oy, width)


def stacked_layer(src: Path, recomp: bool, size: tuple[int, int], box) -> Image.Image:
    img = Image.open(src).convert('RGBA')
    img = recomp_in_colour(img) if recomp else img
    img = img.crop(img.getchannel('A').point(lambda a: 255 if a > 2 else 0).getbbox())
    x0, y0, x1, y1 = box
    width = min(x1 - x0, (y1 - y0) * img.width / img.height)
    return paste_parts([(img, 0, 0, 1, img.height / img.width)], size,
                       (x0 + x1 - width) / 2, (y0 + y1 - width * img.height / img.width) / 2, width)


def paste_parts(parts, size, ox, oy, scale) -> Image.Image:
    layer = Image.new('RGBA', size, (0, 0, 0, 0))
    for im, x, y, w, h in parts:
        tw, th = max(1, round(w * scale)), max(1, round(h * scale))
        part = im.convert('RGBa').resize((tw, th), Image.LANCZOS).convert('RGBA')
        layer.alpha_composite(part, (round(ox + x * scale), round(oy + y * scale)))
    return layer


def elsewhere(game: Path, out_dir: Path, game_art_only: bool,
              preview: Path | None) -> dict[str, tuple[int, int]]:
    """Builds the ELSEWHERE textures (only those holding the game's art with game_art_only);
    returns their table entries (texel bytes, original hash)."""
    import cv2
    src = ASSETS / 'title-logo.png'
    old_wide = decode_texture(read_anywhere(game, 'boot.big', 'menu.big', '118')).crop((0, 0) + MENU_QUAD)
    table, seen, sheet = {}, {}, []
    for resource, archive, movie, file, layout, mode in ELSEWHERE:
        if game_art_only and mode == 'clear':
            continue
        original = read_anywhere(game, archive, movie, file)
        w, h, fmt = texture_info(original)
        key = (original[:HEADER], fnv1a64(original[HEADER:]))
        assert key not in seen, f'{resource}: the same texture as {seen[key]}: list it once'
        seen[key] = resource
        img = decode_texture(original)
        rgba = np.asarray(img).astype(np.float64)
        if mode == 'clear':
            a = rgba[..., 3] > 8
            ys, xs = np.nonzero(a)
            box = (int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1)
            base = np.zeros_like(rgba)
            light = False
            how = 'the old logo alone'
        else:
            warped, m, n = old_logo_alpha(old_wide, img)
            ys, xs = np.nonzero(warped > 8)
            box = (int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1)
            if mode == 'keep':
                base = rgba.copy()                                       # the old logo's texels go
                base[cv2.dilate((warped > 8).astype(np.uint8), np.ones((3, 3), np.uint8)) > 0, 3] = 0
                light = False
            else:
                mask = cv2.dilate((warped > 8).astype(np.uint8), np.ones((5, 5), np.uint8))
                rgb = cv2.inpaint(np.ascontiguousarray(rgba[..., :3].astype(np.uint8)), mask, 7, cv2.INPAINT_TELEA)
                base = np.dstack([rgb.astype(np.float64), rgba[..., 3]])
                light = float((base[box[1]:box[3], box[0]:box[2], :3] @ [0.299, 0.587, 0.114]).mean()) > LIGHT
            how = f'old logo fitted by {n} matches, scale {np.hypot(m[0, 0], m[0, 1]):.3f}'
        layer = (stacked_layer(src, not light, (w, h), box) if layer_is_stacked(layout)
                 else wide_layer(wide_bands(src, not light), (w, h), box))
        out = Image.fromarray(np.clip(base, 0, 255).astype(np.uint8), 'RGBA')
        out.alpha_composite(layer)
        out = bleed(out) if mode != 'paint' else out
        texels = encode_texture(out, fmt)
        xpr = original[:HEADER] + texels
        decoded = decode_texture(xpr)
        quality = psnr(out, decoded, (w, h), 'RGBA')
        assert quality > 27, f'{resource}: round trip too lossy: {quality:.1f} dB'
        folder = ASSETS if mode == 'clear' else out_dir
        folder.mkdir(parents=True, exist_ok=True)
        (folder / elsewhere_file(resource)).write_bytes(xpr)
        table[resource] = (len(texels), key[1])
        print(f'{resource}: {movie} "{file}" {w}x{h} {FORMATS[fmt][0]}, {mode}, {how}, logo box {box}, '
              f'RECOMP {"navy" if light else "silver"}, round trip {quality:.1f} dB, -> {folder}')
        if preview:
            pad = 12
            crop = (max(0, box[0] - pad), max(0, box[1] - pad), min(w, box[2] + pad), min(h, box[3] + pad))
            sheet.append((resource, img.crop(crop), decoded.crop(crop)))
    if preview and sheet:
        elsewhere_sheet(sheet, preview / 'elsewhere.png')
    return table


def elsewhere_file(resource: str) -> str:
    return resource.removeprefix('NHLLEGACY_').lower().replace('_', '-') + '.xpr'


def check_cmake() -> None:
    """CMakeLists.txt embeds every 'clear' ELSEWHERE texture, and nothing holding the game's art."""
    text = (ROOT / 'CMakeLists.txt').read_text(encoding='utf-8')
    m = re.search(r'set\(NHLLEGACY_BOOT_ART_NAMES([^)]*)\)', text)
    found = set(m.group(1).split()) if m else set()
    clear = {resource for resource, *_, mode in ELSEWHERE if mode == 'clear'}
    game_art = {resource for resource, *_, mode in ELSEWHERE if mode != 'clear'}
    if not clear <= found or found & game_art:
        raise SystemExit(f'CMakeLists.txt: NHLLEGACY_BOOT_ART_NAMES lacks {sorted(clear - found)} '
                         f'or holds game art {sorted(found & game_art)}')


def layer_is_stacked(layout: str) -> bool:
    assert layout in ('stacked', 'wide'), layout
    return layout == 'stacked'


def elsewhere_sheet(rows, path: Path) -> None:
    """Old and new side by side, each scaled to 300 px tall at most, on grey (alpha shows)."""
    tiles = []
    for name, a, b in rows:
        z = min(3.0, 300 / a.height, 420 / a.width)
        pair = []
        for im in (a, b):
            bg = Image.new('RGBA', im.size, (70, 74, 86, 255)); bg.alpha_composite(im)
            pair.append(bg.convert('RGB').resize((round(im.width * z), round(im.height * z)), Image.LANCZOS))
        t = Image.new('RGB', (pair[0].width * 2 + 30, pair[0].height + 24), 'white')
        t.paste(pair[0], (0, 24)); t.paste(pair[1], (pair[0].width + 30, 24))
        from PIL import ImageDraw
        ImageDraw.Draw(t).text((4, 4), name, fill=(0, 0, 0))
        tiles.append(t)
    W = max(t.width for t in tiles); H = sum(t.height + 8 for t in tiles)
    s = Image.new('RGB', (W, H), (235, 235, 235)); y = 0
    for t in tiles:
        s.paste(t, (0, y)); y += t.height + 8
    s.save(path)


# Every texture the hook replaces: the C++ table (kReplacements) lists the same resources.
REPLACEMENTS = [
    # resource,               archive,         movie,                       file, size,        source,                 build,      out
    ('NHLLEGACY_LANGUAGE_BG', 'cacheboot.big', 'nhlbootflowbackground.big', '2', (2048, 1024), 'language-clouds.webp', background, 'bootflow-clouds.xpr'),
    ('NHLLEGACY_TITLE_LOGO',  'cacheboot.big', '03_pressstart.big',         '4', (512, 512),   'title-logo.png',       logo,       'title-logo.xpr'),
    ('NHLLEGACY_MENU_LOGO',   'boot.big',      'menu.big',                  '118', (512, 128), 'title-logo.png',       menu_logo,  'menu-logo.xpr'),
]


def menu_preview(game: Path, out: Path, scale: float, origin: tuple[float, float]) -> None:
    """The menu logo texture as the quad will show it, over a transparent 1280x720 (for checking)."""
    tex = from_game((ASSETS / 'menu-logo.xpr').read_bytes()[HEADER:], 512, 128).crop((0, 0) + MENU_QUAD)
    big = tex.transform((1280, 720), Image.AFFINE, (1 / scale, 0, -origin[0] / scale, 0, 1 / scale,
                                                    -origin[1] / scale), resample=Image.BILINEAR)
    big.save(out / 'menu-logo-screen.png')


def check_menu_cpp(records: bytes, scale: float) -> None:
    """The C++ copy of the records (all of it; the hook skips word 0 of each) and the scale."""
    text = CPP.read_text(encoding='utf-8')
    m = re.search(r'constexpr u8 kMenuRecords\[\] = \{([^}]*)\};', text)
    found = bytes(int(x, 16) for x in re.findall(r'0x([0-9A-Fa-f]{2})', m.group(1))) if m else b''
    if found != records:
        raise SystemExit(f'{CPP.name}: kMenuRecords differs from the game; it should be\n'
                         + ', '.join(f'0x{b:02X}' for b in records))
    m = re.search(r'constexpr float kMenuScale = ([\d.]+)f;', text)
    if not m or abs(float(m.group(1)) - scale) > 5e-5:
        raise SystemExit(f'{CPP.name}: kMenuScale is {m and m.group(1)}, the layout needs {scale:.4f}f')
    for name, value in (('kMenuRecordAt', MENU_RECORD_AT), ('kMenuMatrixAt', MENU_MATRIX_AT)):
        m = re.search(rf'constexpr u32 {name} = 0x([0-9A-F]+)u;', text)
        if not m or int(m.group(1), 16) != value:
            raise SystemExit(f'{CPP.name}: {name} is {m and m.group(0)}, the movie has 0x{value:X}')


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('--game', type=Path, default=ROOT / 'game' / 'extracted')
    ap.add_argument('--out', type=Path, help="where the art holding the game's pixels goes "
                    '(default: boot-art beside --game, where the game looks)')
    ap.add_argument('--game-art-only', action='store_true',
                    help='build only that art, leaving assets/boot alone (what setup.ps1 runs)')
    ap.add_argument('--preview', type=Path)
    args = ap.parse_args()
    # Beside --game as given (a junction stays a junction): the game takes the folder the same way.
    out_dir = args.out or Path(os.path.abspath(args.game)).parent / 'boot-art'
    if args.preview:
        args.preview.mkdir(parents=True, exist_ok=True)

    table = {}
    if not args.game_art_only:
        for resource, archive, movie, file, (w, h), source, build, out in REPLACEMENTS:
            original = read_original(args.game, archive, movie, file)
            check_header(original, w, h)
            image = build(ASSETS / source)
            texels = to_game(image)
            xpr = original[:HEADER] + texels
            check_header(xpr, w, h)
            decoded = from_game(texels, w, h)
            if build is background:
                box, mode, floor = (PIC_W, PIC_H), 'RGB', 35
            elif build is menu_logo:
                box, mode, floor = MENU_QUAD, 'RGBA', 27  # small text: DXT5 costs it more
            else:
                box, mode, floor = LOGO_QUAD, 'RGBA', 30
            quality = psnr(image, decoded, box, mode)
            assert quality > floor, f'{out}: DXT5 round trip too lossy: {quality:.1f} dB'
            (ASSETS / out).write_bytes(xpr)
            table[resource] = (w * h, fnv1a64(original[HEADER:]))
            print(f'{out}: {len(xpr)} bytes, DXT5 round trip {quality:.1f} dB, '
                  f'original texels hash 0x{table[resource][1]:016X}')
            if args.preview:
                stem = out.removesuffix('.xpr')
                from_game(original[HEADER:], w, h).crop((0, 0) + box).save(args.preview / f'{stem}-original.png')
                decoded.crop((0, 0) + box).save(args.preview / f'{stem}-new.png')

    if shutil.which('ffmpeg'):
        title = read_original(args.game, 'cacheboot.big', '03_pressstart.big', '2')
        check_header(title, 2048, 1024)
        new_logo = from_game((ASSETS / 'title-logo.xpr').read_bytes()[HEADER:], 512, 512)
        intro, report = intro_logo(args.game, title, new_logo, args.preview)
        out_dir.mkdir(parents=True, exist_ok=True)
        (out_dir / 'intro-logo.bin').write_bytes(intro)
        print(f'intro-logo.bin: {len(intro)} bytes, {report}')
    else:
        print('intro-logo.bin: skipped, no ffmpeg on PATH (the intro keeps its old logo)')

    if not args.game_art_only:
        records = menu_records(args.game)
        _, boxes, menu_scale, menu_origin = menu_layout(ASSETS / 'title-logo.png')
        top, bottom = boxes[0][1], boxes[3][1] + boxes[3][3]
        print(f'menu logo: quad scaled {menu_scale:.4f}, logo {boxes[2][2]:.0f}x{bottom - top:.1f} centred at '
              f'({boxes[2][0] + boxes[2][2] / 2:.1f}, {(top + bottom) / 2:.1f}), wanted {MENU_CENTRE}')
        if args.preview:
            menu_preview(args.game, args.preview, menu_scale, menu_origin)

        splash = Image.open(ASSETS / 'splash.webp').convert('RGB')
        splash.save(ASSETS / 'splash.jpg', quality=95, subsampling=0)
        print(f'splash.jpg: {(ASSETS / "splash.jpg").stat().st_size} bytes, {splash.size[0]}x{splash.size[1]}')

    table.update(elsewhere(args.game, out_dir, args.game_art_only, args.preview))
    # The game's button prompts for PlayStation and Switch pads (scripts/button_prompts.py): our
    # drawing on the game's own outlines, so they go with the game's art.
    import_module('button_prompts').write(args.game, out_dir, args.preview)
    check_cpp(table, partial=args.game_art_only)
    check_cmake()
    if args.game_art_only:
        print(f'{CPP.name}: table and intro format match; the art is in {out_dir}')
    else:
        check_menu_cpp(records, menu_scale)
        print(f"{CPP.name}: table, intro format and menu record match; CMakeLists.txt embeds the "
              f"user's art; the game's art is in {out_dir}")

if __name__ == '__main__':
    main()
