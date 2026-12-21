"""PlayStation and Switch button prompts, drawn over the game's Xbox 360 ones.

The game's prompts (the help bar, the menus' A, the pause menu, the loading screens) are small
APT movies in boot.big, one a button: a.big, b.big, x.big, y.big, lb.big ... (cache.big holds the
same texels again, and lbrb.big / ltrt.big repeat lb, rb, lt and rt). Each is one XPR2 texture,
32x32 to 64x64 DXT5, tiled, 8in16, and a shape file that maps the movie's rectangle onto it 1:1.
The game hands every texture's XPR2 to the loader hook (src/nhllegacy_bootart.cpp), and
src/nhllegacy_prompts.cpp swaps the texels for the pad in use; switching pads rewrites them in
guest memory, which the GPU's texture cache notices.

This redraws each glyph in place, keeping its outline (alpha) and rim, so nothing moves:
- A, B, X, Y: a dark disc with the cross, circle, square or triangle (PlayStation), or the Switch
  letter for the same place: the game's A is the bottom button, which a Switch pad calls B.
- LB, RB, LT, RT: the body as it is, with L1, R1, L2, R2 (Switch: L, R, ZL, ZR).
- The sticks (LS, RS, with or without arrows): L and R; clicking them: L3, R3 (Switch: as Xbox).
- Start, Back and Guide: the Options lines, the Create burst and a home icon (Switch: +, - and
  home).
The D-pad looks alike on every pad and stays.

Three prompts are pictures rather than buttons; prompt_pictures.py draws those and they go into
the same files: the title's "PRESS START", the pad on Select Teams / Select Jerseys, and the "LS"
/ "RS" under the practice rink's stick dials (RenderWare textures, matched through the SDK's
texture load filter, patch 0022).

The drawing is the 3 on 3 port's tools/button_prompts.py (DockingOnly, MIT), moved from that
game's RW4 textures to this one's XPR2 and given the Switch set. It is our own drawing on the
game's own outlines, so the result holds the game's pixels: make-boot-art.py writes it into the
boot-art folder beside the game files (prompts-playstation.bin, prompts-switch.bin), never into
the repository, the exe or a package.

File format (read by src/nhllegacy_prompts.cpp, kPromptMagic): 'NHLPRM01', a u32 count, then per
texture a u32 texel size, the u64 FNV-1a of the original texels (fnv1a64 below), the XPR2's 0x60
header bytes (for a texture outside APT: RAWTEX01 and its size and format, prompt_pictures.py's
RawTexture) and the new texels; little-endian. A texture over 64 KB (the manual's pages,
manual_prompts.py) is stored sparse: its size with the top bit set, the hash and header as
above, then the u64 FNV-1a of the new texels, a u32 count, and per 16-byte chunk that changes a
u32 offset, the game's 16 bytes and the new 16 (sparse_entry).

    python scripts/button_prompts.py [--game game/extracted] --preview <dir>   before/after PNG
"""

import argparse
import io
import math
import mmap
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from importlib import import_module  # noqa: E402

archives = import_module('exitmenu-check')  # eb_entries, bigf_files
art = import_module('make-boot-art')        # block_index, dds, fnv1a64, HEADER
pictures = import_module('prompt_pictures')  # PRESS START, the controller, the stick labels
manual = import_module('manual_prompts')     # the Game Manual's controls pages

ROOT = Path(__file__).resolve().parent.parent
CPP = ROOT / 'src' / 'nhllegacy_prompts.cpp'
BUILD_CPP = ROOT / 'src' / 'nhllegacy_promptbuild.cpp'  # the game's own build of these files
MAGIC = b'NHLPRM01'
SPARSE = 0x80000000   # in an entry's size: only the 16-byte chunks that change (the manual pages)
SPARSE_OVER = 0x10000  # textures bigger than this are stored sparse
STYLES = ('playstation', 'switch')

FACE = {'a': ('cross', 'B'), 'b': ('circle', 'A'), 'x': ('square', 'Y'), 'y': ('triangle', 'X')}
STICK_ARROWS = ('', '_all', '_d', '_l', '_lr', '_none', '_r', '_u', '_ud')
# Lettered buttons: (PlayStation text, Switch text or None to leave it as the Xbox one).
LETTERED = {'lb': ('L1', 'L'), 'rb': ('R1', 'R'), 'lt': ('L2', 'ZL'), 'rt': ('R2', 'ZR'),
            'l3': ('L3', None), 'r3': ('R3', None),
            **{f'las{a}': ('L', None) for a in STICK_ARROWS},
            **{f'ras{a}': ('R', None) for a in STICK_ARROWS}}
# Round buttons with a symbol: (PlayStation symbol, Switch symbol, rim kept in movie units).
SYMBOL = {'start': ('options', 'plus', 1.5), 'select': ('create', 'minus', 2.0),
          'hud': ('home', 'home', 0.0)}
TARGETS = [*FACE, *LETTERED, *SYMBOL]

# The usual colours of the PlayStation face symbols; the Switch letters are light grey.
SYMBOL_COLOR = {'cross': (124, 178, 232), 'circle': (255, 102, 102),
                'square': (216, 138, 201), 'triangle': (64, 226, 160)}
LETTER_COLOR = (236, 236, 240)
DISC = (34, 34, 38)
RIM = (205, 205, 210)


# --- The game's textures ------------------------------------------------------------------------

class Texture:
    """One XPR2 of a button movie: a tiled DXT5 texture, 32 to 64 texels a side."""

    def __init__(self, xpr: bytes):
        assert xpr[:4] == b'XPR2' and len(xpr) > art.HEADER
        header_size, _, count = struct.unpack('>III', xpr[4:16])
        kind, offset = struct.unpack('>4sI', xpr[16:24])
        assert (header_size + 12, count, kind) == (art.HEADER, 1, b'TX2D'), xpr[:24]
        d0, d1, d2 = struct.unpack('>3I', xpr[12 + offset + 0x1C:12 + offset + 0x28])
        assert d1 & 0x3F == 0x14 and (d1 >> 6) & 3 == 1 and d0 >> 31 == 1, hex(d1)  # DXT5 8in16 tiled
        self.width, self.height = (d2 & 0x1FFF) + 1, ((d2 >> 13) & 0x1FFF) + 1
        self.xpr = xpr
        tiled = np.frombuffer(xpr[art.HEADER:], np.uint8).reshape(-1, 16)
        linear = tiled[art.block_index(self.width, self.height).reshape(-1)].reshape(-1, 2)[:, ::-1]
        dds = art.dds(self.width, self.height, linear.reshape(-1).tobytes())
        self.rgba = bytearray(Image.open(io.BytesIO(dds)).convert('RGBA').tobytes())

    def store(self, rgba: bytearray) -> bytes:
        """The texels with the 4x4 blocks that changed encoded again (DXT5, Pillow's encoder);
        the others keep the game's bytes."""
        w, h = self.width, self.height
        buf = io.BytesIO()
        Image.frombytes('RGBA', (w, h), bytes(rgba)).save(buf, format='DDS', pixel_format='DXT5')
        data = buf.getvalue()
        assert data[:4] == b'DDS ' and data[84:88] == b'DXT5', 'Pillow did not write DXT5'
        linear = np.frombuffer(data[128:128 + w * h], np.uint8).reshape(-1, 2)[:, ::-1].reshape(-1, 16)
        old = np.frombuffer(bytes(self.rgba), np.uint8).reshape(h // 4, 4, w // 4, 4, 4)
        new = np.frombuffer(bytes(rgba), np.uint8).reshape(h // 4, 4, w // 4, 4, 4)
        changed = (old != new).any(axis=(1, 3, 4)).reshape(-1)
        tiled = np.frombuffer(self.xpr[art.HEADER:], np.uint8).reshape(-1, 16).copy()
        tiled[art.block_index(w, h).reshape(-1)[changed]] = linear[changed]
        return tiled.tobytes()

    def decode(self, texels: bytes) -> Image.Image:
        return Texture(self.xpr[:art.HEADER] + texels).image()

    def image(self) -> Image.Image:
        return Image.frombytes('RGBA', (self.width, self.height), bytes(self.rgba))


class Shape:
    """A textured rectangle: texel = M * movie + t, M a signed permutation."""

    def __init__(self, data: bytes):
        a, b, c, d, tx, ty = struct.unpack('>6f', data[0x40:0x58])
        self.m, self.t = (a, b, c, d), (tx, ty)
        xs = [struct.unpack('>f', data[o:o + 4])[0] for o in range(0x60, 0x120, 0x20)]
        ys = [struct.unpack('>f', data[o + 4:o + 8])[0] for o in range(0x60, 0x120, 0x20)]
        self.x0, self.x1, self.y0, self.y1 = min(xs), max(xs), min(ys), max(ys)

    def texel(self, x, y):
        a, b, c, d = self.m
        return a * x + c * y + self.t[0], b * x + d * y + self.t[1]

    def movie(self, u, v):
        a, b, c, d = self.m
        det = a * d - b * c
        u, v = u - self.t[0], v - self.t[1]
        return (d * u - c * v) / det, (a * v - b * u) / det


def is_shape(data: bytes) -> bool:
    return len(data) == 0x120 and data[:4] == b'\0\0\x01\x20'


# --- Drawing (signed distances in movie units, sampled 4x4 per texel) ---------------------------

def seg_dist(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy or 1)))
    return math.hypot(px - ax - t * dx, py - ay - t * dy)


def polyline_dist(px, py, pts):
    return min(seg_dist(px, py, *pts[i], *pts[i + 1]) for i in range(len(pts) - 1))


def arc(cx, cy, r, a0, a1, n=10):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * k / n)),
             cy + r * math.sin(math.radians(a0 + (a1 - a0) * k / n))) for k in range(n + 1)]


# Stroke font, y down, cap height 1: (advance, polylines).
FONT = {
    'L': (0.52, [[(0, 0), (0, 1), (0.52, 1)]]),
    'R': (0.60, [[(0, 1), (0, 0), (0.32, 0)] + arc(0.32, 0.25, 0.25, -90, 90) + [(0, 0.5)],
                 [(0.30, 0.5), (0.60, 1)]]),
    'Z': (0.56, [[(0, 0), (0.56, 0), (0, 1), (0.56, 1)]]),
    'A': (0.76, [[(0, 1), (0.38, 0), (0.76, 1)], [(0.17, 0.58), (0.59, 0.58)]]),
    'B': (0.60, [[(0, 1), (0, 0), (0.30, 0)] + arc(0.30, 0.24, 0.24, -90, 90) + [(0, 0.48)],
                 [(0.30, 0.48)] + arc(0.32, 0.74, 0.26, -90, 90) + [(0, 1)]]),
    'X': (0.62, [[(0, 0), (0.62, 1)], [(0.62, 0), (0, 1)]]),
    'Y': (0.64, [[(0, 0), (0.32, 0.5), (0.64, 0)], [(0.32, 0.5), (0.32, 1)]]),
    '1': (0.36, [[(0, 0.22), (0.30, 0), (0.30, 1)]]),
    '2': (0.58, [arc(0.29, 0.28, 0.28, -165, 30) + [(0, 1), (0.58, 1)]]),
    '3': (0.56, [arc(0.28, 0.26, 0.26, -160, 90), arc(0.28, 0.75, 0.25, -90, 160)]),
}


def text_strokes(text, height, cx, cy, r=0.12):
    """Strokes of `text` centred on (cx, cy), and the stroke radius."""
    gap = 0.18 + 2 * r
    width = sum(FONT[ch][0] for ch in text) + gap * (len(text) - 1)
    # Scale so the strokes' outer edges span `height`.
    s = height / (1 + 2 * r)
    x = cx - width * s / 2
    out = []
    for ch in text:
        adv, lines = FONT[ch]
        out += [[(x + px * s, cy + (py - 0.5) * s) for px, py in line] for line in lines]
        x += (adv + gap) * s
    return out, r * s


def coverage(sdf, x, y):
    """Fraction of a 1x1 texel centred at (x, y) where sdf <= 0."""
    n = 0
    for j in range(4):
        for i in range(4):
            if sdf(x + (i - 1.5) / 4, y + (j - 1.5) / 4) <= 0:
                n += 1
    return n / 16


def symbol_sdf(kind, cx, cy, r):
    w = 0.12 * r  # half the stroke width
    if kind == 'cross':
        s = 0.40 * r
        return lambda x, y: min(seg_dist(x, y, cx - s, cy - s, cx + s, cy + s),
                                seg_dist(x, y, cx - s, cy + s, cx + s, cy - s)) - w
    if kind == 'circle':
        return lambda x, y: abs(math.hypot(x - cx, y - cy) - 0.42 * r) - w
    if kind == 'square':
        s = 0.38 * r
        pts = [(cx - s, cy - s), (cx + s, cy - s), (cx + s, cy + s), (cx - s, cy + s), (cx - s, cy - s)]
        return lambda x, y: polyline_dist(x, y, pts) - w
    if kind == 'triangle':
        s = 0.50 * r  # centred on its centroid
        pts = [(cx + s * math.cos(math.radians(a)), cy + 0.06 * r + s * math.sin(math.radians(a)))
               for a in (-90, 30, 150, -90)]
        return lambda x, y: polyline_dist(x, y, pts) - w
    # A Switch letter, as tall as the symbols.
    strokes, radius = text_strokes(kind, 1.0 * r, cx, cy, r=0.13)
    return lambda x, y: min(polyline_dist(x, y, s) for s in strokes) - radius


def blend(dst, color, alpha):
    return tuple(round(d + (c - d) * alpha) for d, c in zip(dst, color))


def lum(p):
    return 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2]


# --- Redrawing one shape ------------------------------------------------------------------------

def shape_texels(shape, tex):
    """[(u, v, x, y)]: the texels the shape covers, with their movie position."""
    corners = [shape.texel(x, y) for x in (shape.x0, shape.x1) for y in (shape.y0, shape.y1)]
    u0, u1 = int(min(c[0] for c in corners)), math.ceil(max(c[0] for c in corners))
    v0, v1 = int(min(c[1] for c in corners)), math.ceil(max(c[1] for c in corners))
    out = []
    for v in range(max(v0, 0), min(v1, tex.height)):
        for u in range(max(u0, 0), min(u1, tex.width)):
            out.append((u, v, *shape.movie(u + 0.5, v + 0.5)))
    return out


def redraw_face(rgba, tex, shape, kind):
    """A dark disc in the button's outline, the symbol or letter `kind` on it."""
    texels = shape_texels(shape, tex)
    px = {(u, v): tuple(rgba[(v * tex.width + u) * 4:(v * tex.width + u) * 4 + 4])
          for u, v, _, _ in texels}
    solid = [(x, y, px[u, v][3]) for u, v, x, y in texels if px[u, v][3] > 0]
    area = sum(a for _, _, a in solid) / 255
    cx = sum(x * a for x, _, a in solid) / (area * 255)
    cy = sum(y * a for _, y, a in solid) / (area * 255)
    r = math.sqrt(area / math.pi)
    sym = symbol_sdf(kind, cx, cy, r)
    mark = SYMBOL_COLOR.get(kind, LETTER_COLOR)
    for u, v, x, y in texels:
        a = px[u, v][3]
        if not a:
            continue
        color = blend(DISC, RIM, max(0.0, min(1.0, math.hypot(x - cx, y - cy) - (r - 2.2))))
        color = blend(color, mark, coverage(sym, x, y))
        o = (v * tex.width + u) * 4
        rgba[o:o + 4] = bytes((*color, a))


def body_and_mark(rgba, tex, texels):
    """Splits the shape's opaque texels by brightness: the body is the larger part, the mark
    (letters, symbol) the rest. Returns (at, center, interior, alpha, body, mark), keyed by movie
    cell."""
    # Keyed by movie cell (whole units), for neighbours; texels are 1x1 in movie space.
    at = {(math.floor(x), math.floor(y)): (u, v) for u, v, x, y in texels}
    center = {(math.floor(x), math.floor(y)): (x, y) for u, v, x, y in texels}
    alpha = {k: rgba[(v * tex.width + u) * 4 + 3] for k, (u, v) in at.items()}
    # Interior: opaque, with opaque neighbours (skips the antialiased rim).
    opaque = [k for k, a in alpha.items() if a >= 250]
    interior = {k for k in opaque if all(
        alpha.get((k[0] + i, k[1] + j), 0) >= 250 for i in (-1, 0, 1) for j in (-1, 0, 1))}
    lums = {k: lum(rgba[(at[k][1] * tex.width + at[k][0]) * 4:][:3]) for k in opaque}
    mid = (min(lums.values()) + max(lums.values())) / 2
    light = [k for k in opaque if lums[k] >= mid]
    dark = [k for k in opaque if lums[k] < mid]
    body, mark = (light, dark) if len(light) >= len(dark) else (dark, light)
    return at, center, interior, alpha, body, mark


def mean_color(rgba, tex, at, keys):
    return tuple(round(sum(rgba[(at[k][1] * tex.width + at[k][0]) * 4 + c] for k in keys)
                       / len(keys)) for c in range(3))


def redraw_lettered(rgba, tex, shape, text):
    """Replaces the shape's letters (LB, RT, LS, ...) with `text`, in the letters' place and
    colours."""
    at, center, interior, alpha, body, letters = body_and_mark(rgba, tex, shape_texels(shape, tex))
    letters = [k for k in letters if k in interior]  # the letters are inside the body
    body_color, text_color = mean_color(rgba, tex, at, body), mean_color(rgba, tex, at, letters)
    tx0, tx1 = min(k[0] for k in letters), max(k[0] for k in letters) + 1
    ty0, ty1 = min(k[1] for k in letters), max(k[1] for k in letters) + 1
    # The letters' extent in movie units (texel centres +- half a texel).
    xs = [center[k][0] for k in letters]
    ys = [center[k][1] for k in letters]
    strokes, radius = text_strokes(text, max(ys) - min(ys) + 1,
                                   (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2)

    def sdf(x, y):
        return min(polyline_dist(x, y, s) for s in strokes) - radius

    # Everything visible around the letters is repainted, so letter texels on the body's edge
    # (the stick's notches) go too.
    for (kx, ky), (u, v) in at.items():
        if not alpha[kx, ky] or not (tx0 - 1 <= kx < tx1 + 1 and ty0 - 1 <= ky < ty1 + 1):
            continue
        color = blend(body_color, text_color, coverage(sdf, *center[kx, ky]))
        o = (v * tex.width + u) * 4
        rgba[o:o + 4] = bytes((*color, alpha[kx, ky]))


def symbol_strokes(kind, cx, cy, r):
    """Polylines of a round button's symbol, and the stroke radius."""
    if kind == 'options':  # three lines
        return [[(cx - 0.42 * r, cy + k * r), (cx + 0.42 * r, cy + k * r)]
                for k in (-0.30, 0, 0.30)], 0.08 * r
    if kind == 'create':  # three rays from the lower left corner
        ox, oy = cx - 0.36 * r, cy + 0.36 * r
        return [[(ox + 0.36 * r * math.cos(math.radians(a)), oy + 0.36 * r * math.sin(math.radians(a))),
                 (ox + 0.88 * r * math.cos(math.radians(a)), oy + 0.88 * r * math.sin(math.radians(a)))]
                for a in (-90, -45, 0)], 0.08 * r
    if kind == 'plus':
        return [[(cx - 0.48 * r, cy), (cx + 0.48 * r, cy)],
                [(cx, cy - 0.48 * r), (cx, cy + 0.48 * r)]], 0.11 * r
    if kind == 'minus':
        return [[(cx - 0.48 * r, cy), (cx + 0.48 * r, cy)]], 0.11 * r
    # home: a house
    return [[(cx - 0.52 * r, cy + 0.02 * r), (cx, cy - 0.50 * r), (cx + 0.52 * r, cy + 0.02 * r)],
            [(cx - 0.34 * r, cy - 0.12 * r), (cx - 0.34 * r, cy + 0.44 * r),
             (cx + 0.34 * r, cy + 0.44 * r), (cx + 0.34 * r, cy - 0.12 * r)]], 0.08 * r


def redraw_symbol(rgba, tex, shape, kind, rim):
    """Redraws a round button's symbol, in the colours it had, keeping a rim of `rim` movie
    units."""
    at, center, interior, alpha, body, mark = body_and_mark(rgba, tex, shape_texels(shape, tex))
    body_color, mark_color = mean_color(rgba, tex, at, body), mean_color(rgba, tex, at, mark)
    solid = [k for k, a in alpha.items() if a >= 128]
    x0, x1 = min(center[k][0] for k in solid), max(center[k][0] for k in solid)
    y0, y1 = min(center[k][1] for k in solid), max(center[k][1] for k in solid)
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    r = (x1 - x0 + y1 - y0) / 4 + 0.5
    strokes, radius = symbol_strokes(kind, cx, cy, r)

    def sdf(x, y):
        return min(polyline_dist(x, y, s) for s in strokes) - radius

    for k, (u, v) in at.items():
        x, y = center[k]
        if not alpha[k] or math.hypot(x - cx, y - cy) > r - rim - 0.5:
            continue
        color = blend(body_color, mark_color, coverage(sdf, x, y))
        o = (v * tex.width + u) * 4
        rgba[o:o + 4] = bytes((*color, alpha[k]))


def redraw(tex: Texture, shapes: list[Shape], button: str, style: str) -> bytearray | None:
    """The texture's RGBA with the glyph redrawn for `style`, or None where that pad keeps the
    Xbox glyph."""
    switch = style == 'switch'
    rgba = bytearray(tex.rgba)
    for shape in shapes:
        if button in FACE:
            redraw_face(rgba, tex, shape, FACE[button][switch])
        elif button in SYMBOL:
            redraw_symbol(rgba, tex, shape, SYMBOL[button][switch], SYMBOL[button][2])
        else:
            text = LETTERED[button][switch]
            if text is None:
                return None
            redraw_lettered(rgba, tex, shape, text)
    return rgba


# --- The game's button movies -------------------------------------------------------------------

def button_movies(game: Path):
    """(button, Texture, [Shape]) for every TARGETS movie in boot.big. Shape file n draws the
    texture in file n - 1."""
    with open(game / 'boot.big', 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        entries = {name: (off, size) for name, off, size in archives.eb_entries(m)}
        for button in TARGETS:
            off, size = entries[f'{button}.big']
            files = archives.bigf_files(bytes(m[off:off + size]))
            textures = [k for k, v in files.items() if v[:4] == b'XPR2']
            assert len(textures) == 1, f'{button}.big: {len(textures)} textures'
            shapes = [Shape(v) for k, v in files.items()
                      if is_shape(v) and k.isdigit() and str(int(k) - 1) == textures[0]]
            assert shapes, f'{button}.big: no shape for texture {textures[0]}'
            yield button, Texture(files[textures[0]]), shapes


def build(game: Path) -> tuple[dict[str, bytes], list, list]:
    """The boot-art file for each style, and (name, original, {style: new}) for the previews:
    the buttons, then the other pictures (prompt_pictures.py)."""
    entries = {style: [] for style in STYLES}
    seen = set()

    def add(name: str, tex: Texture, rgba_for) -> tuple:
        original = tex.xpr[art.HEADER:]
        key = (tex.xpr[:art.HEADER], art.fnv1a64(original))
        assert key not in seen, f'{name}: the same texture as another one'
        seen.add(key)
        new = {}
        for style in STYLES:
            rgba = rgba_for(style)
            if rgba is None:
                continue
            texels = tex.store(rgba)
            assert len(texels) == len(original)
            if len(texels) > SPARSE_OVER:
                entries[style].append(sparse_entry(key, original, texels))
            else:
                entries[style].append(struct.pack('<IQ', len(texels), key[1]) + key[0] + texels)
            new[style] = tex.decode(texels)
        return name, tex.image(), new

    rows = [add(button, tex, lambda style: redraw(tex, shapes, button, style))
            for button, tex, shapes in button_movies(game)]
    others = [add(name, tex, new.get) for name, tex, new in pictures.pictures(game, Texture)]
    pages = [add(name, tex, new.get) for name, tex, new in manual.pictures(game, Texture)]
    files = {style: MAGIC + struct.pack('<I', len(e)) + b''.join(e) for style, e in entries.items()}
    return files, rows, others, pages


def sparse_entry(key: tuple, original: bytes, texels: bytes) -> bytes:
    """A big texture's entry: its size with SPARSE set, the u64 hash of the original texels, the
    header, the u64 hash of the new ones, a u32 count, and per 16-byte chunk that changes its u32
    offset, the game's 16 bytes and ours."""
    old = np.frombuffer(original, np.uint8).reshape(-1, 16)
    new = np.frombuffer(texels, np.uint8).reshape(-1, 16)
    changed = np.nonzero((old != new).any(1))[0]
    chunks = b''.join(struct.pack('<I', int(i) * 16) + old[i].tobytes() + new[i].tobytes()
                      for i in changed)
    return (struct.pack('<IQ', SPARSE | len(texels), key[1]) + key[0]
            + struct.pack('<QI', art.fnv1a64(texels), len(changed)) + chunks)


def check_cpp() -> None:
    """The C++ reader's and the game's builder's magics and sparse flag match this file's."""
    import re
    for cpp in (CPP, BUILD_CPP):
        text = cpp.read_text(encoding='utf-8')
        m = re.search(r'constexpr char kPromptMagic\[\] = "([^"]*)";', text)
        if not m or m.group(1).encode() != MAGIC:
            raise SystemExit(f'{cpp.name}: kPromptMagic is {m and m.group(1)}, the files have {MAGIC}')
        m = re.search(r'constexpr char kRawMagic\[\] = "([^"]*)";', text)
        if not m or m.group(1).encode() != pictures.RAW_MAGIC:
            raise SystemExit(f'{cpp.name}: kRawMagic is {m and m.group(1)}, prompt_pictures.py has '
                             f'{pictures.RAW_MAGIC}')
        m = re.search(r'constexpr u32 kSparse = (0x[0-9A-Fa-f]+)u;', text)
        if not m or int(m.group(1), 16) != SPARSE:
            raise SystemExit(f'{cpp.name}: kSparse is {m and m.group(1)}, this file has {SPARSE:#x}')
    m = re.search(r'constexpr size_t kSparseOver = (0x[0-9A-Fa-f]+);', BUILD_CPP.read_text(encoding='utf-8'))
    if not m or int(m.group(1), 16) != SPARSE_OVER:
        raise SystemExit(f'{BUILD_CPP.name}: kSparseOver is {m and m.group(1)}, this file has '
                         f'{SPARSE_OVER:#x}')


def write(game: Path, out_dir: Path, preview: Path | None = None) -> None:
    """Builds the prompts into out_dir (the boot-art folder); called by make-boot-art.py."""
    check_cpp()
    files, rows, others, pages = build(game)
    out_dir.mkdir(parents=True, exist_ok=True)
    for style, data in files.items():
        (out_dir / f'prompts-{style}.bin').write_bytes(data)
        count = struct.unpack('<I', data[8:12])[0]
        print(f'prompts-{style}.bin: {count} button textures, {len(data)} bytes')
    if preview:
        sheet(rows, preview / 'button-prompts.png')
        sheet(others, preview / 'prompt-pictures.png', scale=2, size=512)
        print(f'manual pages: {len(pages)} (scripts/manual_prompts.py --preview draws them)')


def sheet(rows, path: Path, scale: int = 4, size: int = 64) -> None:
    """Xbox, PlayStation and Switch side by side, scaled up, on grey (size: the widest)."""
    cell_w = size * scale + 8
    heights = [max(64, xbox.height) * scale + 8 for _, xbox, _ in rows]
    out = Image.new('RGBA', (cell_w * 3, sum(heights)), (70, 74, 86, 255))
    y = 0
    for (_, xbox, new), h in zip(rows, heights):
        for j, img in enumerate((xbox, new.get('playstation'), new.get('switch'))):
            if img is not None:
                big = img.resize((img.width * scale, img.height * scale), Image.NEAREST)
                out.alpha_composite(big, (j * cell_w + 4, y + 4))
        y += h
    out.save(path)
    print(f'preview: {path}')


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('--game', type=Path, default=ROOT / 'game' / 'extracted')
    ap.add_argument('--out', type=Path, help='write the boot-art files here too')
    ap.add_argument('--preview', type=Path, required=True)
    args = ap.parse_args()
    args.preview.mkdir(parents=True, exist_ok=True)
    if args.out:
        write(args.game, args.out, args.preview)
    else:
        _, rows, others, _ = build(args.game)
        sheet(rows, args.preview / 'button-prompts.png')
        sheet(others, args.preview / 'prompt-pictures.png', scale=2, size=512)


if __name__ == '__main__':
    main()
