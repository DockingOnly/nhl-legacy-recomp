"""The Game Manual's controls pages, for PlayStation and Switch pads.

The manual (main menu, Back) shows each page as one 1024x1024 DXT5 picture: nocache.big
fe/ion/artassets/ingamemanual/<language>/xenon/igm_NN.big, 28 pages in each of 7 languages. The
controls pages (Offense to User Celebrations, igm_03-igm_15) have the Xbox 360 buttons drawn in:
black icons with white letters in the tables, white ones with blue letters in the blue notes. The
disc has no other set (the PS3 build's manual is a different file), so each icon is found and
redrawn in place, as button_prompts.py does for the help bar's buttons:

- Found: every solid blob of dark (or, in the notes, light) pixels the size of an icon, compared
  with the game's own icons on the English pages (EXEMPLARS below, checked against the picture
  before use). A blob that matches none well enough (the sticks, the D-pad, letters) is left alone.
- A, B, X, Y: the disc stays, the letter becomes the cross, circle, square or triangle (white like
  the letters, as the manual is in black and white), or the Switch letter for the same place (the
  game's A is the bottom button, which a Switch pad calls B), taken from the game's own icon for
  that letter.
- LB, RB, LT, RT: the outline stays, the letters become L1, R1, L2, R2 (Switch: L, R, ZL, ZR).
- Back (one icon, with "BACK" written under it): the Create burst (Switch: -), the word erased.
- The sticks (L, R with their arrows) and the D-pad look alike on every pad and stay.

The letters and symbols are button_prompts.py's own strokes, so the manual reads like the rest of
the prompts. Only the 4x4 blocks that change are stored, with the game's bytes beside them, so a
page costs a few KB in the boot-art files instead of 1 MB (button_prompts.py: a sparse entry).
Like the other prompts, the result holds the game's pixels and stays on the player's PC.

    python scripts/manual_prompts.py --preview <dir>   before/after PNGs of the English pages
"""

import argparse
import math
import mmap
import sys
from dataclasses import dataclass
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from importlib import import_module  # noqa: E402

archives = import_module('exitmenu-check')  # eb_entries, bigf_files

ROOT = Path(__file__).resolve().parent.parent
ARCHIVE = 'nocache.big'
FOLDER = 'fe/ion/artassets/ingamemanual/'   # then <language>/xenon
SKIP = {'igm_01.big'}                        # the covers (the boot art redraws those)

# The game's own icons, on the English pages: page, the top left of the icon's dark pixels, and
# their width and height (scripts/manual_prompts.py --survey lists every blob).
EXEMPLARS = {
    'a': [('igm_03', 513, 425, 22, 22), ('igm_15', 542, 288, 21, 21)],
    'b': [('igm_12', 513, 219, 21, 21), ('igm_15', 598, 288, 21, 21)],
    'x': [('igm_12', 513, 253, 22, 22), ('igm_15', 513, 288, 21, 21)],
    'y': [('igm_03', 513, 460, 21, 21), ('igm_15', 570, 288, 21, 21)],
    'lb': [('igm_03', 514, 353, 28, 19)],
    'rb': [('igm_06', 513, 205, 29, 19)],
    'lt': [('igm_03', 513, 386, 23, 28)],
    'rt': [('igm_06', 514, 121, 23, 27)],
    'back': [('igm_08', 566, 240, 25, 19)],
    # Kept as they are; here so that they win over a lettered disc that looks a little like them.
    'stick': [('igm_03', 514, 124, 21, 21), ('igm_15', 514, 402, 21, 21),
              ('igm_10', 514, 237, 21, 21), ('igm_03', 518, 235, 21, 21)],
}
# The least correlation with an exemplar that counts as that icon. The game's icons score 0.85 and
# up; a bold O in the text reaches 0.85 against A, B, X and Y, and a Cyrillic capital in a title
# 0.89 against Back.
MATCH = {'a': 0.87, 'b': 0.87, 'x': 0.87, 'y': 0.87, 'back': 0.93}
MATCH_OTHERS = 0.83
DARK, LIGHT = 90, 200
NEAR = []         # blobs that nearly matched, for the preview's report

PLAYSTATION = {'a': 'cross', 'b': 'circle', 'x': 'square', 'y': 'triangle',
               'lb': 'L1', 'rb': 'R1', 'lt': 'L2', 'rt': 'R2', 'back': 'create'}
SWITCH = {'a': 'B', 'b': 'A', 'x': 'Y', 'y': 'X',
          'lb': 'L', 'rb': 'R', 'lt': 'ZL', 'rt': 'ZR', 'back': 'minus'}
STYLES = {'playstation': PLAYSTATION, 'switch': SWITCH}
FACES = ('a', 'b', 'x', 'y')


@dataclass
class Icon:
    kind: str
    x: int
    y: int
    w: int
    h: int
    light: bool          # white on blue (the notes)
    solid: np.ndarray    # the icon's outline filled, h x w bool
    score: float


# --- The pages -----------------------------------------------------------------------------------

def manual_pages(game: Path):
    """(language, page name, XPR2) of every manual page."""
    with open(game / ARCHIVE, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        count = int.from_bytes(m[4:8], 'big')
        names_at, name_len, folder_len = int.from_bytes(m[12:16], 'big'), m[20], m[21]
        folders_at = (names_at + count * name_len + 15) & ~15
        folder_count = int.from_bytes(m[22:24], 'big')
        folders = [bytes(m[folders_at + i * folder_len:folders_at + (i + 1) * folder_len])
                   .split(b'\0')[0].decode() for i in range(folder_count)]
        for k, (name, off, size) in enumerate(archives.eb_entries(m)):
            at = names_at + k * name_len
            folder = folders[int.from_bytes(m[at:at + 2], 'big')]
            if not folder.startswith(FOLDER) or not name.startswith('igm_') or name in SKIP:
                continue
            files = archives.bigf_files(bytes(m[off:off + size]))
            textures = [v for v in files.values() if v[:4] == b'XPR2']
            assert len(textures) == 1, f'{folder}/{name}: {len(textures)} textures'
            yield folder[len(FOLDER):].split('/')[0], name[:-4], textures[0]


def gray_of(rgba: np.ndarray) -> np.ndarray:
    return rgba[..., :3].astype(np.float32) @ np.array([0.299, 0.587, 0.114], np.float32)


# --- Finding the icons ---------------------------------------------------------------------------

def blobs(gray: np.ndarray, light: bool):
    """(x, y, w, h, solid) of every blob of icon size: dark (light) pixels, holes filled."""
    mask = (gray > LIGHT if light else gray < DARK).astype(np.uint8)
    n, labels, stats, _ = cv2.connectedComponentsWithStats(mask, connectivity=8)
    for i in range(1, n):
        x, y, w, h, _ = stats[i]
        if not (16 <= h <= 32 and 16 <= w <= 34):
            continue
        part = (labels[y:y + h, x:x + w] == i).astype(np.uint8)
        contours, _ = cv2.findContours(part, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
        solid = np.zeros_like(part)
        cv2.drawContours(solid, contours, -1, 1, -1)
        if solid.sum() < 150 or solid.sum() < 0.5 * w * h or (solid & ~part).sum() < 6:
            continue
        yield int(x), int(y), int(w), int(h), solid.astype(bool)


def corr(a: np.ndarray, b: np.ndarray) -> float:
    a, b = a - a.mean(), b - b.mean()
    d = math.sqrt(float((a * a).sum() * (b * b).sum()))
    return float((a * b).sum() / d) if d else 0.0


def exemplars(pages: dict) -> dict:
    """{kind: [gray patch with a 1-texel margin]} from the English pages, each checked to be an
    icon blob of the size given."""
    out = {}
    for kind, places in EXEMPLARS.items():
        for page, x, y, w, h in places:
            gray = pages[page]
            found = [b for b in blobs(gray[y - 4:y + h + 4, x - 4:x + w + 4], False)
                     if b[:4] == (4, 4, w, h)]
            assert found, f'{page}: no {w}x{h} icon at ({x}, {y}): the exemplar {kind} moved'
            out.setdefault(kind, []).append(gray[y - 1:y + h + 1, x - 1:x + w + 1])
    return out


def classify(gray: np.ndarray, x: int, y: int, w: int, h: int, light: bool, known: dict):
    """The best (kind, score) for the blob at (x, y), shifted up to a texel either way."""
    best = ('', 0.0)
    for kind, patches in known.items():
        for p in patches:
            ph, pw = p.shape
            if abs(pw - 2 - w) > 4 or abs(ph - 2 - h) > 4:
                continue
            if (pw, ph) != (w + 2, h + 2):  # drawn a little larger or smaller
                p = cv2.resize(p, (w + 2, h + 2), interpolation=cv2.INTER_AREA)
                ph, pw = p.shape
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    y0, x0 = y - 1 + dy, x - 1 + dx
                    if y0 < 0 or x0 < 0 or y0 + ph > gray.shape[0] or x0 + pw > gray.shape[1]:
                        continue
                    c = gray[y0:y0 + ph, x0:x0 + pw]
                    s = corr(255 - c if light else c, p)
                    if s > best[1]:
                        best = (kind, s)
    return best


def find_icons(gray: np.ndarray, known: dict) -> list[Icon]:
    icons = []
    for light in (False, True):
        for x, y, w, h, solid in blobs(gray, light):
            kind, score = classify(gray, x, y, w, h, light, known)
            if kind != 'stick' and score >= MATCH.get(kind, MATCH_OTHERS):
                icons.append(Icon(kind, x, y, w, h, light, solid, score))
            elif kind and kind != 'stick' and score >= MATCH_OTHERS - 0.1:
                NEAR.append((score, kind, x, y, w, h, light))
    return icons


# --- Drawing -------------------------------------------------------------------------------------

def segments(polylines) -> np.ndarray:
    return np.array([(*a, *b) for line in polylines for a, b in zip(line, line[1:])], np.float32)


def coverage(segs: np.ndarray, radius: float, ys: np.ndarray, xs: np.ndarray) -> np.ndarray:
    """Fraction of each texel (xs, ys: their top-left corners) within `radius` of a segment,
    sampled 4x4."""
    sub = (np.arange(4, dtype=np.float32) + 0.5) / 4
    px = (xs[:, None, None] + sub[None, None, :]).repeat(4, 1).reshape(-1)
    py = (ys[:, None, None] + sub[None, :, None]).repeat(4, 2).reshape(-1)
    ax, ay, bx, by = (segs[:, i][None, :] for i in range(4))
    dx, dy = bx - ax, by - ay
    t = np.clip(((px[:, None] - ax) * dx + (py[:, None] - ay) * dy)
                / np.maximum(dx * dx + dy * dy, 1e-6), 0, 1)
    d = np.hypot(px[:, None] - ax - t * dx, py[:, None] - ay - t * dy).min(1)
    return (d <= radius).reshape(-1, 16).mean(1)


def symbol(kind: str, cx: float, cy: float, r: float):
    """A PlayStation face symbol's polylines and stroke radius (button_prompts.symbol_sdf's
    shapes), else a round button's symbol or a Switch letter."""
    bp = import_module('button_prompts')
    w = 0.13 * r
    if kind == 'cross':
        s = 0.40 * r
        return [[(cx - s, cy - s), (cx + s, cy + s)], [(cx - s, cy + s), (cx + s, cy - s)]], w
    if kind == 'circle':
        return [bp.arc(cx, cy, 0.42 * r, 0, 360, 40)], w
    if kind == 'square':
        s = 0.38 * r
        return [[(cx - s, cy - s), (cx + s, cy - s), (cx + s, cy + s), (cx - s, cy + s),
                 (cx - s, cy - s)]], w
    if kind == 'triangle':
        s = 0.50 * r
        return [[(cx + s * math.cos(math.radians(a)), cy + 0.06 * r + s * math.sin(math.radians(a)))
                 for a in (-90, 30, 150, -90)]], w
    if kind in ('create', 'minus'):
        lines, radius = bp.symbol_strokes(kind, cx, cy, r)
        return lines, max(radius, 0.12 * r)  # as bold as the manual's other marks
    return bp.text_strokes(kind, 1.0 * r, cx, cy, r=0.13)


def erode(mask: np.ndarray, n: int) -> np.ndarray:
    return cv2.erode(mask.astype(np.uint8), np.ones((3, 3), np.uint8), iterations=n).astype(bool)


def game_letter(patches: list, w: int, h: int) -> np.ndarray:
    """The letter of one of the game's face icons, h x w, 0 on the body to 1 on the letter: from
    the exemplar of that size, else the nearest one resized."""
    patch = min(patches, key=lambda p: abs(p.shape[1] - 2 - w) + abs(p.shape[0] - 2 - h))[1:-1, 1:-1]
    if patch.shape != (h, w):
        patch = cv2.resize(patch, (w, h), interpolation=cv2.INTER_AREA)
    body, letter = np.median(patch[patch < 30]), np.median(patch[patch > 170])
    return np.clip((patch - body) / (letter - body), 0, 1)


def redraw_icon(rgba: np.ndarray, gray: np.ndarray, icon: Icon, new: str, known: dict) -> None:
    """Draws `new` (a symbol or letters) over the icon's letter, in the icon's colours. A Switch
    face letter is the game's own: the letter of its icon for that button, from `known`."""
    x, y, w, h = icon.x, icon.y, icon.w, icon.h
    box = (slice(y, y + h), slice(x, x + w))
    g = gray[box]
    ink = (g > LIGHT) if icon.light else (g < DARK)        # the icon's body
    marks = icon.solid & ~ink                                # its letter (and their soft edges)
    strong = marks & ((g < 120) if icon.light else (g > 170))
    body = rgba[box][..., :3][icon.solid & ink & ((g > 235) if icon.light else (g < 30))]
    mark = rgba[box][..., :3][strong]
    if not len(body) or not len(mark):
        raise SystemExit(f'icon {icon.kind} at ({x}, {y}): no body or letter colour')
    body_c, mark_c = np.median(body, 0), np.median(mark, 0)
    inside = erode(icon.solid, 2)
    ys, xs = np.nonzero(strong)
    if new.lower() in FACES:
        paint = inside
        py, px = np.nonzero(paint)
        t = game_letter(known[new.lower()], w, h)[py, px]
        out = rgba[box].astype(np.float32)
        out[py, px, :3] = body_c + (mark_c - body_c) * t[:, None]
        rgba[box] = np.clip(np.round(out), 0, 255).astype(np.uint8)
        return
    if icon.kind in FACES or icon.kind == 'back':
        sy, sx = np.nonzero(icon.solid)
        cx, cy = x + sx.mean() + 0.5, y + sy.mean() + 0.5
        r = min(w, h) / 2 if icon.kind == 'back' else math.sqrt(icon.solid.sum() / math.pi)
        lines, radius = symbol(new, cx, cy, r)
        paint = inside
    else:
        # The letters' place: as tall as the game's, centred where they were.
        x0, x1, y0, y1 = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
        bp = import_module('button_prompts')
        lines, radius = bp.text_strokes(new, y1 - y0, x + (x0 + x1) / 2, y + (y0 + y1) / 2)
        paint = inside.copy()
        around = np.zeros_like(paint)
        around[max(y0 - 1, 0):y1 + 1, max(x0 - 1, 0):x1 + 1] = True
        paint &= around
    py, px = np.nonzero(paint)
    cov = coverage(segments(lines), radius, (py + y).astype(np.float32), (px + x).astype(np.float32))
    out = rgba[box].astype(np.float32)
    out[py, px, :3] = body_c + (mark_c - body_c) * cov[:, None]
    rgba[box] = np.clip(np.round(out), 0, 255).astype(np.uint8)


def erase_caption(rgba: np.ndarray, gray: np.ndarray, icon: Icon) -> None:
    """The word under the Back icon: its texels take the colour around them."""
    x0, x1 = icon.x - 8, icon.x + icon.w + 8
    y0, y1 = icon.y + icon.h, icon.y + icon.h + 12
    g = gray[y0:y1, x0:x1]
    edge = np.concatenate([g[0], g[-1], g[:, 0], g[:, -1]])
    words = (g < edge.mean() - 25) if not icon.light else (g > edge.mean() + 25)
    if not words.any():
        return
    ys, xs = np.nonzero(words)
    box = (slice(y0 + max(ys.min() - 1, 0), y0 + ys.max() + 2),
           slice(x0 + max(xs.min() - 1, 0), x0 + xs.max() + 2))
    region = rgba[box]
    border = np.concatenate([region[0], region[-1], region[:, 0], region[:, -1]])
    region[...] = np.median(border, 0).astype(np.uint8)


def redraw(rgba: np.ndarray, icons: list[Icon], style: str, known: dict) -> np.ndarray:
    out = rgba.copy()
    gray = gray_of(rgba)
    for icon in icons:
        redraw_icon(out, gray, icon, STYLES[style][icon.kind], known)
        if icon.kind == 'back':
            erase_caption(out, gray, icon)
    return out


# --- For button_prompts.build --------------------------------------------------------------------

def pictures(game: Path, Texture, report=None):
    """(name, Texture, {style: RGBA bytes}) for every manual page with icons on it."""
    pages = list(manual_pages(game))
    english = {name: gray_of(np.frombuffer(bytes(Texture(xpr).rgba), np.uint8)
                             .reshape(1024, 1024, 4))
               for lang, name, xpr in pages if lang == 'eng'}
    known = exemplars(english)
    for lang, name, xpr in pages:
        tex = Texture(xpr)
        rgba = np.frombuffer(bytes(tex.rgba), np.uint8).reshape(tex.height, tex.width, 4)
        icons = find_icons(gray_of(rgba), known)
        if report is not None:
            report.append((lang, name, icons))
        if not icons:
            continue
        new = {style: bytearray(redraw(rgba, icons, style, known).tobytes()) for style in STYLES}
        yield f'manual {lang} {name}', tex, new


def preview(game: Path, out: Path) -> None:
    """For each English page with icons: Xbox, PlayStation, Switch, cropped to the icons; and a
    list of what was found in every language."""
    bp = import_module('button_prompts')
    report = []
    for name, tex, new in pictures(game, bp.Texture, report):
        lang, page = name.split()[1:]
        if lang != 'eng':
            continue
        icons = next(i for l, n, i in report if (l, n) == (lang, page))
        x0 = max(min(i.x for i in icons) - 40, 0)
        x1 = min(max(i.x + i.w for i in icons) + 200, 1024)
        y0 = max(min(i.y for i in icons) - 10, 0)
        y1 = min(max(i.y + i.h for i in icons) + 16, 1024)
        imgs = [tex.image()] + [Image.frombytes('RGBA', (1024, 1024), bytes(new[s])) for s in STYLES]
        sheet = Image.new('RGBA', (3 * (x1 - x0) + 16, y1 - y0), (70, 74, 86, 255))
        for k, img in enumerate(imgs):
            sheet.paste(img.crop((x0, y0, x1, y1)), (k * (x1 - x0 + 8), 0))
        sheet = sheet.resize((sheet.width * 2, sheet.height * 2), Image.NEAREST)
        sheet.save(out / f'manual-{page}.png')
    counts = {}
    for lang, page, icons in report:
        for i in icons:
            counts.setdefault((page, i.kind), {})[lang] = counts.get((page, i.kind), {}).get(lang, 0) + 1
    lines = []
    for (page, kind), by_lang in sorted(counts.items()):
        lines.append(f'{page} {kind:5} ' + ' '.join(f'{l}:{n}' for l, n in sorted(by_lang.items())))
    low = sorted((i.score, l, p, i.kind, i.x, i.y) for l, p, icons in report for i in icons)[:12]
    lines.append('lowest scores: ' + ', '.join(f'{s:.3f} {l} {p} {k} ({x},{y})'
                                               for s, l, p, k, x, y in low))
    near = sorted(NEAR, reverse=True)[:16]
    lines.append('nearest misses: ' + ', '.join(f'{s:.3f} {k} ({x},{y} {w}x{h}{" light" if l else ""})'
                                                for s, k, x, y, w, h, l in near))
    (out / 'manual-icons.txt').write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print('\n'.join(lines))


def survey(game: Path, out: Path) -> None:
    """Every icon-sized blob on the English pages, with its place, scaled up on a sheet."""
    bp = import_module('button_prompts')
    crops = []
    for lang, name, xpr in manual_pages(game):
        if lang != 'eng':
            continue
        gray = gray_of(np.frombuffer(bytes(bp.Texture(xpr).rgba), np.uint8).reshape(1024, 1024, 4))
        for light in (False, True):
            for x, y, w, h, _ in blobs(gray, light):
                print(len(crops), name, x, y, w, h, 'light' if light else '')
                crops.append(gray[y - 2:y + h + 2, x - 2:x + w + 2])
    cols, cell = 16, 40
    sheet = np.full(((len(crops) + cols - 1) // cols * cell, cols * cell), 255, np.uint8)
    for k, c in enumerate(crops):
        r, q = divmod(k, cols)
        sheet[r * cell:r * cell + c.shape[0], q * cell:q * cell + c.shape[1]] = c[:cell, :cell]
    Image.fromarray(sheet).resize((sheet.shape[1] * 2, sheet.shape[0] * 2), Image.NEAREST) \
        .save(out / 'manual-survey.png')


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('--game', type=Path, default=ROOT / 'game' / 'extracted')
    ap.add_argument('--preview', type=Path, required=True)
    ap.add_argument('--survey', action='store_true', help='list every icon-sized blob instead')
    args = ap.parse_args()
    args.preview.mkdir(parents=True, exist_ok=True)
    (survey if args.survey else preview)(args.game, args.preview)


if __name__ == '__main__':
    main()
