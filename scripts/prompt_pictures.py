"""The prompt pictures that aren't button glyphs, for PlayStation and Switch pads.

button_prompts.py redraws the per-button movies. Two more APT pictures name an Xbox pad:

- The title's "PRESS START" (cache.big xenon_<language>.big, one 512x64 DXT5 picture a
  language; the title movie loads artAssets/pressStart/xenon_<language>.swf). START becomes
  OPTIONS, or + on a Switch pad, in the same lettering. The letters come from the PS3 build's
  own picture on the same disc (cacheboot.big ps3_eng.big, "PRESS START BUTTON": O, P, T, N, S,
  and E's middle arm for the +), with I cut from T's stem. Only the faces are moved, by whole
  pixels along the slant; the soft black glow around them is drawn again for the whole line from
  a 2-texel blur of the faces, fitted to the game's (RMS 2.5 on alpha).
- The controller on Select Teams and Select Jerseys (boot.big stdcontroller.big, file 26, an
  Xbox 360 pad in the top 64x46 of a 64x64 texture). PlayStation: the PS3 build's own pad from
  the same movie (file 19, 71x47), scaled to fit. Switch: the Xbox pad drawn dark with light
  lines, as a Pro Controller looks (the same layout). Two more copies of the pad, each with the
  same header and texels a little different, are redrawn the same way: the modes' Starting
  Lineups screen (Season, Playoffs, Tournament, Battle for the Cup, Winter Classic) draws
  cache.big nhlcontrollers.big file 16 (found by its texels as the GPU loaded them), and cache.big
  controllers.big file 6 is a third.

- "LS" and "RS" under the stick dials on the practice rink (cacherender.big
  rendering/controllervis/texlib_0.rx2: an LZX-packed RenderWare 4 file whose two 128x32 DXT1
  rasters are the labels). PlayStation: L and R, the game's own letters moved to the middle
  (Switch keeps LS and RS, as its stick prompts do). These aren't APT textures: the game finds
  them with the SDK's texture load filter (patch 0022), so their entries carry a RAWTEX01 header
  with the size and format instead of an XPR2's (RawTexture below).

Like the button glyphs, the result holds the game's pixels: it goes into the boot-art files on the
player's PC, never into the repository, the exe or a package.
"""

import io
import mmap
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

sys.path.insert(0, str(Path(__file__).resolve().parent))
from importlib import import_module  # noqa: E402

archives = import_module('exitmenu-check')  # eb_entries, bigf_files
art = import_module('make-boot-art')        # tiled_index, HEADER
lzx = import_module('lzx')                  # chunklzx

STYLES = ('playstation', 'switch')
WORDS = {'playstation': 'OPTIONS', 'switch': '+'}

# The lettering's slant: an upright column is x + SLANT * (y - SLANT_Y).
SLANT, SLANT_Y = 0.21, 25.0
FACE_ALPHA = 64          # the faces and their dark edge; under this is the glow
GLOW = (2.0, 1, 90.0)    # blur radius, shift right (texels), strength: fitted to the pictures
GAP = 3                  # between letters' bright faces, in texels (the game's are 2 to 4)
SPACE = 10

# Where START's bright faces are in each language's picture (upright columns), checked against
# the picture before use.
START = {'cze': (247, 345), 'eng': (208, 320), 'fin': (205, 316), 'fre': (264, 356),
         'ger': (43, None), 'rus': (290, 368), 'swe': (229, 316)}
# The PS3 picture's letters (upright columns of their bright faces).
SOURCE = ('cacheboot.big', 'ps3_eng.big')
SOURCE_LETTERS = {'P': (36, 54), 'E': (78, 95), 'S': (96, 114), 'T': (284, 302), 'O': (322, 339),
                  'N': (343, 362)}

STICK_LABELS = ('cacherender.big', 'rendering/controllervis/texlib_0.rx2')
STICK_LETTERS = {'playstation': 1}   # how many letters of "LS" / "RS" each pad keeps
RAW_MAGIC = b'RAWTEX01'   # src/nhllegacy_prompts.cpp: kRawMagic
DXT1 = 0x12

PAD = ('boot.big', 'stdcontroller.big', '26')
PAD_PS3 = '19'
PAD_COPIES = {'controller-lineups': ('cache.big', 'nhlcontrollers.big', '16'),  # Starting Lineups
              'controller-controllers': ('cache.big', 'controllers.big', '6')}
PAD_RECT = (64, 46)       # what the movie's shape shows of file 26
PAD_PS3_RECT = (71, 47)   # and of file 19


def movie_files(game: Path, archive: str, movie: str) -> dict[str, bytes]:
    with open(game / archive, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        for name, off, size in archives.eb_entries(m):
            if name == movie:
                return archives.bigf_files(bytes(m[off:off + size]))
    raise SystemExit(f'{archive}: no {movie}')


def only_texture(files: dict[str, bytes]) -> bytes:
    textures = [v for v in files.values() if v[:4] == b'XPR2']
    assert len(textures) == 1, f'{len(textures)} textures'
    return textures[0]


# --- The title's lettering -------------------------------------------------------------------

def upright(h: int, w: int) -> np.ndarray:
    y, x = np.mgrid[0:h, 0:w]
    return np.floor(x + SLANT * (y - SLANT_Y)).astype(int)


def bright(a: np.ndarray) -> np.ndarray:
    return (a[..., 3] > 230) & (a[..., :3].mean(-1) > 90)


def runs(a: np.ndarray) -> list[tuple[int, int]]:
    """The bright faces' runs of upright columns, left to right."""
    cols = upright(*a.shape[:2])[bright(a)]
    present = np.zeros(cols.max() + 2, bool)
    present[cols] = True
    out, x = [], 0
    while x < len(present):
        if present[x]:
            s = x
            while x < len(present) and present[x]:
                x += 1
            out.append((s, x))
        x += 1
    return out


def faces(a: np.ndarray, c0: float, c1: float, rows=None) -> np.ndarray:
    """The face texels of a (alpha >= FACE_ALPHA) in upright columns [c0, c1), optionally only
    in rows [r0, r1)."""
    col = upright(*a.shape[:2])
    keep = (a[..., 3] >= FACE_ALPHA) & (col >= c0) & (col < c1)
    if rows is not None:
        keep[:rows[0]] = False
        keep[rows[1]:] = False
    out = np.zeros_like(a)
    out[keep] = a[keep]
    return out


def shift(a: np.ndarray, dx: int, dy: int = 0) -> np.ndarray:
    out = np.zeros_like(a)
    h, w = a.shape[:2]
    out[max(0, dy):min(h, h + dy), max(0, dx):min(w, w + dx)] = \
        a[max(0, -dy):min(h, h - dy), max(0, -dx):min(w, w - dx)]
    return out


def union(dst: np.ndarray, src: np.ndarray) -> np.ndarray:
    """src's texels where it has any, dst's elsewhere (faces don't overlap but for their edges;
    where they do, the brighter one wins, so an edge never crosses a face)."""
    take = (src[..., 3] > 0) & ((dst[..., 3] == 0) |
                                (src[..., :3].mean(-1) * src[..., 3] > dst[..., :3].mean(-1) * dst[..., 3]))
    out = dst.copy()
    out[take] = src[take]
    return out


def extent(a: np.ndarray) -> tuple[int, int]:
    cols = upright(*a.shape[:2])[a[..., 3] > 0]
    return int(cols.min()), int(cols.max()) + 1


def stem(a: np.ndarray, c0: int, c1: int) -> tuple[int, int]:
    """A T's stem: the upright columns its bright face covers below the crossbar."""
    col = upright(*a.shape[:2])
    f = bright(a) & (col >= c0) & (col < c1)
    rows = np.nonzero(f.any(1))[0]
    f[:rows.min() + (rows.max() - rows.min()) * 2 // 3] = False
    cols = col[f]
    return int(cols.min()), int(cols.max()) + 1


def letter_i(src: np.ndarray) -> tuple[np.ndarray, int, int]:
    """I: T's stem the whole height. Where the crossbar was, the stem's sides get the edge the
    lower stem has at the same place."""
    s0, s1 = stem(src, *SOURCE_LETTERS['T'])
    out = faces(src, s0 - 1, s1 + 1)
    col = upright(*src.shape[:2])
    f = out[..., 3] > 0
    rows = np.nonzero(f.any(1))[0]
    ref = rows.max() - 3   # a row of the lower stem
    for y in rows:
        for side in (s0 - 1, s1):
            x = np.nonzero(col[y] == side)[0]
            xr = np.nonzero(col[ref] == side)[0]
            if len(x) and len(xr):
                out[y, x[0]] = src[ref, xr[0]]
    return out, s0, s1


def middle_arm(src: np.ndarray) -> tuple[np.ndarray, int, int]:
    """E's middle arm, right of its stem, with its edge: (texels, first and end upright column)."""
    e0, e1 = SOURCE_LETTERS['E']
    col = upright(*src.shape[:2])
    f = bright(src) & (col >= e0) & (col < e1)
    rows = np.nonzero(f.any(1))[0]
    mid = (rows.min() + rows.max()) / 2
    # the stem: columns bright on every face row
    full = [c for c in range(e0, e1) if all((f[y] & (col[y] == c)).any() for y in rows)]
    a0 = max(full) + 1
    arm_rows = [y for y in rows if (f[y] & (col[y] >= a0 + 2)).any() and abs(y - mid) < 6]
    r0, r1 = min(arm_rows) - 1, max(arm_rows) + 2
    arm_end = int(col[r0:r1][f[r0:r1]].max()) + 1
    # from 2 columns inside E's stem, so that against the + stem no edge shows between them
    return faces(src, a0 - 2, arm_end + 2, (r0, r1)), a0, arm_end + 2


def mirror(a: np.ndarray, about: float) -> np.ndarray:
    """a mirrored left to right about an upright column, keeping the slant (each row moves by
    its own amount; the few texels this touches are resampled to the nearest)."""
    out = np.zeros_like(a)
    h, w = a.shape[:2]
    for y in range(h):
        off = SLANT * (y - SLANT_Y)
        for x in np.nonzero(a[y, :, 3])[0]:
            u = x + off
            nx = int(round(2 * about - u - off))
            if 0 <= nx < w:
                out[y, nx] = a[y, x]
    return out


def word(src: np.ndarray, text: str) -> np.ndarray:
    """text in the source's letters (faces only), its first face at upright column 0."""
    out, x = np.zeros_like(src), 0
    for ch in text:
        if ch == ' ':
            x += SPACE
            continue
        if ch == 'I':
            g, c0, c1 = letter_i(src)
        elif ch == '+':
            i, s0, s1 = letter_i(src)
            arm, a0, a1 = middle_arm(src)
            # the arm against each side of the stem (it was against E's stem)
            right = shift(arm, s1 - a0)
            left = mirror(right, (s0 + s1) / 2)
            g = union(union(left, right), i)
            c0, c1 = extent(g)
        else:
            c0, c1 = SOURCE_LETTERS[ch]
            g = faces(src, c0 - 1, c1 + 1)
        out = union(out, shift(g, x - c0))
        x += (c1 - c0) + GAP
    return out


def glow(face: np.ndarray) -> np.ndarray:
    """The black glow under the faces, as the game's pictures have it."""
    radius, dx, strength = GLOW
    m = Image.fromarray(((face[..., 3] >= FACE_ALPHA) * 255).astype(np.uint8))
    b = np.asarray(m.filter(ImageFilter.GaussianBlur(radius)), np.float32) / 255
    g = np.zeros_like(face)
    g[..., 3] = np.clip(np.roll(b, dx, 1) * strength, 0, 255)
    return g


def over(top: np.ndarray, under: np.ndarray) -> np.ndarray:
    ta, ua = top[..., 3:] / 255, under[..., 3:] / 255
    a = ta + ua * (1 - ta)
    rgb = (top[..., :3] * ta + under[..., :3] * ua * (1 - ta)) / np.maximum(a, 1e-6)
    return np.concatenate([rgb, a * 255], -1)


def scale(a: np.ndarray, r: float, anchor: tuple[int, int]) -> np.ndarray:
    """a scaled by r about the texel `anchor` (x, y), premultiplied, same size."""
    if abs(r - 1) < 1e-3:
        return a
    h, w = a.shape[:2]
    pre = a.copy()
    pre[..., :3] *= pre[..., 3:] / 255
    ax, ay = anchor
    # output (x, y) samples input (ax + (x - ax) / r, ay + (y - ay) / r)
    coeffs = (1 / r, 0, ax - ax / r, 0, 1 / r, ay - ay / r)
    chans = [np.asarray(Image.fromarray(pre[..., c].astype(np.float32), 'F')
                        .transform((w, h), Image.AFFINE, coeffs, resample=Image.BICUBIC))
             for c in range(4)]
    out = np.clip(np.stack(chans, -1), 0, 255)
    out[..., :3] = np.where(out[..., 3:] > 0, out[..., :3] * 255 / np.maximum(out[..., 3:], 1e-6), 0)
    out[..., 3] = np.where(out[..., 3] < 8, 0, out[..., 3])
    return np.clip(out, 0, 255)


def start_span(a: np.ndarray, lang: str) -> tuple[int, int, int | None]:
    """START's bright faces in the picture (upright columns), checked against its runs, and
    where the next face starts (None: START ends the line)."""
    r = runs(a)
    s0, s1 = START[lang]
    assert any(abs(c - s0) <= 1 for c, _ in r), f'{lang}: no face run starts at {s0}: {r}'
    col = upright(*a.shape[:2])
    f = bright(a)
    if s1 is None:
        # German START-TASTE: T's crossbar and the hyphen touch. START ends where the first
        # crossbar after R does (top rows only); the hyphen is the next face below them.
        cap_top = cap(a, s0, s0 + 15)[0]   # START's S (the umlauts reach higher)
        top = f.copy()
        top[:cap_top] = False
        top[cap_top + 4:] = False
        r_end = r[1][1]   # S+TA, then R
        cols = np.unique(col[top & (col >= r_end)])
        breaks = np.nonzero(np.diff(cols) > 1)[0]
        s1 = int(cols[breaks[0]] if len(breaks) else cols[-1]) + 1
        below = f.copy()
        below[:cap_top + 4] = False
        return s0, s1, int(col[below & (col >= s1)].min())
    assert any(abs(c - s1) <= 1 for _, c in r), f'{lang}: no face run ends at {s1}: {r}'
    after = [c0 for c0, _ in r if c0 >= s1]
    return s0, s1, (after[0] if after else None)


def cap(a: np.ndarray, c0: int, c1: int) -> tuple[int, int]:
    """The bright face's top and bottom row in upright columns [c0, c1)."""
    col = upright(*a.shape[:2])
    rows = np.nonzero((bright(a) & (col >= c0) & (col < c1)).any(1))[0]
    return int(rows.min()), int(rows.max())


def title(base: np.ndarray, lang: str, src: np.ndarray, text: str) -> np.ndarray:
    """The language's picture with START replaced by text (faces moved, glow drawn again)."""
    s0, s1, nxt = start_span(base, lang)
    before = [c for c in runs(base) if c[1] <= s0]
    cut0 = (before[-1][1] + s0) // 2 if before else s0 - 3
    cut1 = (s1 + nxt) // 2 if nxt is not None else s1 + 3
    left, right = faces(base, -999, cut0), faces(base, cut1, 9999)

    new = word(src, text)
    # the source's S against this picture's (START's first letter): size and baseline
    top, bottom = cap(base, s0, s0 + 15)
    stop, sbottom = cap(src, *SOURCE_LETTERS['S'])
    r = (bottom - top) / (sbottom - stop)
    new = scale(shift(new, 0, bottom - sbottom), r, (0, bottom))
    w0, w1 = extent(new)
    new = shift(new, s0 - w0)
    if nxt is not None:
        right = shift(right, (s0 + (w1 - w0)) - s1)   # the same gap after the word as after START
    line = union(union(left, new), right)

    # centred where the old line was
    old0, old1 = extent(faces(base, -999, 9999))
    new0, new1 = extent(line)
    line = shift(line, int(round(((old0 + old1) - (new0 + new1)) / 2)))
    assert extent(line)[0] >= -SLANT * SLANT_Y and line[..., 3].any(0)[-4:].sum() == 0, \
        f'{lang} {text}: the line no longer fits the picture'
    return over(line, glow(line))


def titles(game: Path, Texture):
    """(name, Texture, {style: rgba bytes}) for each language's PRESS START picture."""
    src_tex = Texture(only_texture(movie_files(game, *SOURCE)))
    src = np.asarray(src_tex.image(), np.float32).copy()
    for lang in START:
        tex = Texture(only_texture(movie_files(game, 'cache.big', f'xenon_{lang}.big')))
        base = np.asarray(tex.image(), np.float32).copy()
        new = {}
        for style in STYLES:
            img = title(base, lang, src, WORDS[style])
            new[style] = bytearray(np.clip(np.round(img), 0, 255).astype(np.uint8).tobytes())
        yield f'title {lang}', tex, new


# --- The controller picture ------------------------------------------------------------------

def pads(game: Path, Texture):
    """(name, Texture, {style: rgba bytes}) for the controller on Select Teams and on the modes'
    Starting Lineups."""
    files = movie_files(game, *PAD[:2])
    ps3 = Texture(files[PAD_PS3]).image().crop((0, 0, *PAD_PS3_RECT))
    yield pad('controller', Texture(files[PAD[2]]), ps3)
    for name, (archive, movie, file) in PAD_COPIES.items():
        yield pad(name, Texture(movie_files(game, archive, movie)[file]), ps3)


def pad(name: str, tex, ps3: Image.Image):
    xbox = tex.image()

    # PlayStation: the PS3 pad, as wide as the Xbox one, centred in its rectangle
    w, h = PAD_RECT
    nh = round(PAD_PS3_RECT[1] * w / PAD_PS3_RECT[0])
    pre = Image.new('RGBA', xbox.size, (0, 0, 0, 0))
    pre.alpha_composite(ps3.resize((w, nh), Image.LANCZOS), (0, (h - nh) // 2))
    ps = np.asarray(pre, np.float32).copy()

    # Switch: a dark body with light lines. Opaque dark texels are the lines and buttons; the
    # rest is body, and its see-through edge (white blended into the black rim) goes darker with it.
    a = np.asarray(xbox, np.float32).copy()
    lum = a[..., :3].mean(-1, keepdims=True)
    line = np.clip((196 - lum) / 50, 0, 1) * (a[..., 3:] >= 240)
    sw = a.copy()
    sw[..., :3] = (44 * lum / 230) * (1 - line) + (235 - 0.6 * lum) * line
    out = {'playstation': ps, 'switch': sw}
    return name, tex, {k: bytearray(np.clip(np.round(v), 0, 255).astype(np.uint8).tobytes())
                       for k, v in out.items()}


# --- The stick labels (RenderWare 4 textures) ---------------------------------------------------

def archive_file(game: Path, archive: str, path: str) -> bytes:
    """A file of an EB archive by its folder and name (the name table gives each name's folder
    as a u16 before it; the folder names follow the names, 16-byte aligned, a fixed length
    each)."""
    folder, name = path.rsplit('/', 1)
    with open(game / archive, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        count = int.from_bytes(m[4:8], 'big')
        names_at, name_len, folder_len = int.from_bytes(m[12:16], 'big'), m[20], m[21]
        folders_at = (names_at + count * name_len + 15) & ~15
        folder_count = int.from_bytes(m[22:24], 'big')
        folders = [bytes(m[folders_at + i * folder_len:folders_at + (i + 1) * folder_len])
                   .split(b'\0')[0].decode() for i in range(folder_count)]
        for k, (n, off, size) in enumerate(archives.eb_entries(m)):
            at = names_at + k * name_len
            if n == name and folders[int.from_bytes(m[at:at + 2], 'big')] == folder:
                return bytes(m[off:off + size])
    raise SystemExit(f'{archive}: no {path}')


def rasters(rw4: bytes) -> list[dict]:
    """The rasters of an RW4 file: their fetch constants in its 4 KB header, their texels after
    it one after another, each 32x32 blocks aligned (no mips in these)."""
    out, at = [], 0x1000
    for o in range(0, 0x1000 - 24, 4):
        w = struct.unpack_from('>6I', rw4, o)
        if (w[0] & 3) != 2 or not w[0] >> 31:
            continue
        r = {'fmt': w[1] & 0x3F, 'w': (w[2] & 0x1FFF) + 1, 'h': ((w[2] >> 13) & 0x1FFF) + 1}
        bpb = {0x12: 8, 0x13: 16, 0x14: 16}[r['fmt']]
        r['size'] = ((r['w'] // 4 + 31) & ~31) * ((r['h'] // 4 + 31) & ~31) * bpb
        r['at'] = at
        at += r['size']
        out.append(r)
    assert at == len(rw4), f'rasters end at {at:#x}, the file at {len(rw4):#x}'
    return out


def dxt1_dds(w: int, h: int, blocks: bytes) -> bytes:
    return (b'DDS ' + struct.pack('<7I', 124, 0x81007, h, w, len(blocks), 0, 1) + b'\0' * 44
            + struct.pack('<2I4s5I', 32, 4, b'DXT1', 0, 0, 0, 0, 0)
            + struct.pack('<5I', 0x1000, 0, 0, 0, 0) + blocks)


class RawTexture:
    """A DXT1 texture as it sits in guest memory (tiled, 8in16), for the texture load filter:
    what button_prompts.build needs of a Texture. Its 'header' is RAWTEX01 and the width,
    height, format and tiling (u32 little-endian each), padded to the XPR2 header's size."""

    def __init__(self, texels: bytes, w: int, h: int):
        self.width, self.height = w, h
        header = RAW_MAGIC + struct.pack('<4I', w, h, DXT1, 1)
        self.xpr = header.ljust(art.HEADER, b'\0') + texels
        self.index = art.tiled_index(w // 4, h // 4, 3).reshape(-1)
        self.rgba = bytearray(self.decode(texels).tobytes())

    def decode(self, texels: bytes) -> Image.Image:
        tiled = np.frombuffer(texels, np.uint8).reshape(-1, 8)
        linear = tiled[self.index].reshape(-1, 2)[:, ::-1].reshape(-1)
        return Image.open(io.BytesIO(dxt1_dds(self.width, self.height, linear.tobytes()))) \
            .convert('RGBA')

    def image(self) -> Image.Image:
        return Image.frombytes('RGBA', (self.width, self.height), bytes(self.rgba))

    def store(self, rgba: bytearray) -> bytes:
        """DXT1 again for the blocks that changed (Pillow's encoder); the others as they were."""
        w, h = self.width, self.height
        buf = io.BytesIO()
        Image.frombytes('RGBA', (w, h), bytes(rgba)).save(buf, format='DDS', pixel_format='DXT1')
        data = buf.getvalue()
        assert data[84:88] == b'DXT1', 'Pillow did not write DXT1'
        linear = np.frombuffer(data[128:128 + w * h // 2], np.uint8).reshape(-1, 2)[:, ::-1] \
            .reshape(-1, 8)
        old = np.frombuffer(bytes(self.rgba), np.uint8).reshape(h // 4, 4, w // 4, 4, 4)
        new = np.frombuffer(bytes(rgba), np.uint8).reshape(h // 4, 4, w // 4, 4, 4)
        changed = (old != new).any(axis=(1, 3, 4)).reshape(-1)
        tiled = np.frombuffer(self.xpr[art.HEADER:], np.uint8).reshape(-1, 8).copy()
        tiled[self.index[changed]] = linear[changed]
        return tiled.tobytes()


def first_letters(img: Image.Image, keep: int) -> np.ndarray:
    """The label with only its first `keep` letters, moved so they sit where the whole label's
    middle was."""
    a = np.asarray(img, np.uint8).copy()
    cols = np.nonzero(a[..., 3].max(0))[0]
    letters = np.split(cols, np.nonzero(np.diff(cols) > 1)[0] + 1)
    assert len(letters) > keep, f'{len(letters)} letters'
    x0, x1 = letters[0][0], letters[keep - 1][-1] + 1
    dx = int(round((cols[0] + cols[-1] + 1) / 2 - (x0 + x1) / 2))
    out = np.zeros_like(a)
    out[:, x0 + dx:x1 + dx] = a[:, x0:x1]
    return out


def stick_labels(game: Path):
    """(name, RawTexture, {style: rgba bytes}) for LS and RS."""
    rw4 = lzx.unchunk(archive_file(game, *STICK_LABELS))
    labels = [r for r in rasters(rw4) if (r['fmt'], r['w'], r['h']) == (DXT1, 128, 32)]
    assert len(labels) == 2, f'{len(labels)} 128x32 DXT1 rasters'
    for name, r in zip(('LS', 'RS'), labels):
        tex = RawTexture(rw4[r['at']:r['at'] + r['size']], r['w'], r['h'])
        new = {style: bytearray(first_letters(tex.image(), keep).tobytes())
               for style, keep in STICK_LETTERS.items()}
        yield f'stick {name}', tex, new


def pictures(game: Path, Texture):
    yield from titles(game, Texture)
    yield from pads(game, Texture)
    yield from stick_labels(game)
