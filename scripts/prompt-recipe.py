"""The recipe the game builds its PlayStation and Switch prompts from (src/nhllegacy_promptbuild.cpp).

button_prompts.py, prompt_pictures.py and manual_prompts.py draw the prompts over the game's own
pictures, so what they make holds the game's pixels and only the boot-art folder on the player's
PC may have it. make-boot-art.py runs them with Python, numpy, Pillow and OpenCV; the game now
draws the same thing itself (nhllegacy_promptbuild.cpp). What it can't work out quickly or
exactly on its own comes from here, as numbers:

- where each picture is on the disc (its movie's offset and size in its archive, the file in the
  movie) and the hash of its texels, which the game checks before it uses one;
- the Game Manual's icons, as manual_prompts.py finds them (OpenCV's connected components and a
  correlation against the game's own icons): each icon's kind, box and colours (dark or light).

None of it holds the game's pixels. Writes src/nhllegacy_prompt_recipe.inc; --check compares
instead (exit 1 on a difference). Rerun it after changing the three scripts.

    python scripts/prompt-recipe.py [--game game/extracted] [--check]
"""

import argparse
import mmap
import sys
from pathlib import Path

import cv2
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from importlib import import_module  # noqa: E402

art = import_module('make-boot-art')
archives = import_module('exitmenu-check')
bp = import_module('button_prompts')
pics = import_module('prompt_pictures')
manual = import_module('manual_prompts')

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / 'src' / 'nhllegacy_prompt_recipe.inc'
KINDS = ('a', 'b', 'x', 'y', 'lb', 'rb', 'lt', 'rt', 'back')


def entries(game: Path, archive: str):
    with open(game / archive, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        return list(archives.eb_entries(m)), bytes(m[:0])


def read(game: Path, archive: str, off: int, size: int) -> bytes:
    with open(game / archive, 'rb') as f:
        f.seek(off)
        return f.read(size)


def first(game: Path, archive: str, movie: str) -> tuple[int, int]:
    """The first entry of that name, as prompt_pictures.movie_files takes it."""
    for name, off, size in entries(game, archive)[0]:
        if name == movie:
            return off, size
    raise SystemExit(f'{archive}: no {movie}')


def last(game: Path, archive: str, movie: str) -> tuple[int, int]:
    """The last entry of that name, as button_prompts.button_movies takes it (a dict)."""
    found = [(off, size) for name, off, size in entries(game, archive)[0] if name == movie]
    if not found:
        raise SystemExit(f'{archive}: no {movie}')
    return found[-1]


def texture_of(files: dict, file: str | None = None) -> tuple[str, int]:
    """The movie's texture file (the only XPR2, or `file`) and the hash of its texels."""
    if file is None:
        names = [k for k, v in files.items() if v[:4] == b'XPR2']
        assert len(names) == 1, names
        file = names[0]
    return file, art.fnv1a64(files[file][art.HEADER:])


def movie(name, archive, mv, place, file=None, game=None):
    off, size = place
    files = archives.bigf_files(read(game, archive, off, size))
    tex, h = texture_of(files, file)
    return dict(name=name, archive=archive, movie=mv, file=tex, offset=off, size=size, hash=h)


def manual_icons(game: Path):
    """(language, page, offset, size, hash, [icons]) of every page with icons, in the order
    manual_prompts.pictures goes through them, and the exemplars' pages."""
    with open(game / manual.ARCHIVE, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        count = int.from_bytes(m[4:8], 'big')
        names_at, name_len, folder_len = int.from_bytes(m[12:16], 'big'), m[20], m[21]
        folders_at = (names_at + count * name_len + 15) & ~15
        folder_count = int.from_bytes(m[22:24], 'big')
        folders = [bytes(m[folders_at + i * folder_len:folders_at + (i + 1) * folder_len])
                   .split(b'\0')[0].decode() for i in range(folder_count)]
        pages = []
        for k, (name, off, size) in enumerate(archives.eb_entries(m)):
            at = names_at + k * name_len
            folder = folders[int.from_bytes(m[at:at + 2], 'big')]
            if not folder.startswith(manual.FOLDER) or not name.startswith('igm_') or name in manual.SKIP:
                continue
            files = archives.bigf_files(bytes(m[off:off + size]))
            tex, h = texture_of(files)
            pages.append((folder[len(manual.FOLDER):].split('/')[0], name[:-4], off, size, tex, h,
                          files[tex]))
    english = {name: manual.gray_of(np.frombuffer(bytes(bp.Texture(xpr).rgba), np.uint8)
                                    .reshape(1024, 1024, 4))
               for lang, name, _, _, _, _, xpr in pages if lang == 'eng'}
    known = manual.exemplars(english)
    out = []
    for lang, name, off, size, tex, h, xpr in pages:
        rgba = np.frombuffer(bytes(bp.Texture(xpr).rgba), np.uint8).reshape(1024, 1024, 4)
        gray = manual.gray_of(rgba)
        icons = manual.find_icons(gray, known)
        out.append((lang, name, off, size, tex, h, [(i, seed(gray, i)) for i in icons]))
    return out


def seed(gray: np.ndarray, icon) -> tuple[int, int]:
    """The icon's first dark (light) pixel in its box, row by row, from which the game finds its
    blob again (8-connected); checked that the blob with its holes filled (4-connected background
    not reaching the box's edge) is manual_prompts.py's solid (its outer contour, filled)."""
    mask = (gray > manual.LIGHT if icon.light else gray < manual.DARK).astype(np.uint8)
    n, labels, stats, _ = cv2.connectedComponentsWithStats(mask, connectivity=8)
    box = (slice(icon.y, icon.y + icon.h), slice(icon.x, icon.x + icon.w))
    for i in range(1, n):
        if tuple(int(v) for v in stats[i][:4]) != (icon.x, icon.y, icon.w, icon.h):
            continue
        part = (labels[box] == i).astype(np.uint8)
        pad = np.pad(part, 1)
        cv2.floodFill(pad, None, (0, 0), 2, flags=4)
        filled = (pad[1:-1, 1:-1] != 2)
        if not (filled == icon.solid).all():
            continue
        ys, xs = np.nonzero(part)
        return int(xs[0]), int(ys[0])
    raise SystemExit(f'icon {icon.kind} at ({icon.x}, {icon.y}): its blob, holes filled, '
                     "isn't manual_prompts.py's")


def text(game: Path) -> str:
    o = ['// Generated by scripts/prompt-recipe.py from button_prompts.py, prompt_pictures.py and',
         "// manual_prompts.py: do not edit. Where the prompts' pictures are on the disc, and the Game",
         "// Manual's icons; no pixels of the game's.", '']

    def row(mv):
        return (f'{{"{mv["name"]}", "{mv["archive"]}", "{mv["movie"]}", "{mv["file"]}", '
                f'0x{mv["offset"]:X}u, 0x{mv["size"]:X}u, 0x{mv["hash"]:016X}ull}}')

    o.append("// The button movies in boot.big (the last copy of each), button_prompts.py's TARGETS.")
    o.append('constexpr PromptMovie kButtonMovies[] = {')
    for b in bp.TARGETS:
        o.append('    ' + row(movie(b, 'boot.big', f'{b}.big', last(game, 'boot.big', f'{b}.big'),
                                    game=game)) + ',')
    o.append('};')
    o.append('')
    o.append("// The title's PRESS START, a picture a language (cache.big), and START's upright columns in")
    o.append('// it (prompt_pictures.py START; end -1: START-TASTE, found on the picture).')
    o.append('constexpr PromptTitle kTitles[] = {')
    for lang, (s0, s1) in pics.START.items():
        mv = movie(lang, 'cache.big', f'xenon_{lang}.big', first(game, 'cache.big', f'xenon_{lang}.big'),
                   game=game)
        o.append(f'    {{{row(mv)}, {s0}, {-1 if s1 is None else s1}}},')
    o.append('};')
    archive, name = pics.SOURCE
    o.append("// The PS3 build's PRESS START BUTTON, whose letters make OPTIONS and +.")
    o.append('constexpr PromptMovie kTitleSource = '
             + row(movie('ps3', archive, name, first(game, archive, name), game=game)) + ';')
    o.append('')
    archive, name, file = pics.PAD
    place = first(game, archive, name)
    o.append('// The controller on Select Teams (Xbox 360, file 26) and the PS3 one in the same movie')
    o.append('// (file 19); then the two other copies of the Xbox one.')
    o.append('constexpr PromptMovie kPads[] = {')
    o.append('    ' + row(movie('controller', archive, name, place, file, game)) + ',')
    o.append('    ' + row(movie('ps3', archive, name, place, pics.PAD_PS3, game)) + ',')
    for n, (archive, name, file) in pics.PAD_COPIES.items():
        o.append('    ' + row(movie(n, archive, name, first(game, archive, name), file, game)) + ',')
    o.append('};')
    o.append('')
    archive, path = pics.STICK_LABELS
    data, off, size = None, None, None
    folder, leaf = path.rsplit('/', 1)
    with open(game / archive, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        count = int.from_bytes(m[4:8], 'big')
        names_at, name_len, folder_len = int.from_bytes(m[12:16], 'big'), m[20], m[21]
        folders_at = (names_at + count * name_len + 15) & ~15
        folder_count = int.from_bytes(m[22:24], 'big')
        folders = [bytes(m[folders_at + i * folder_len:folders_at + (i + 1) * folder_len])
                   .split(b'\0')[0].decode() for i in range(folder_count)]
        for k, (n, o2, s2) in enumerate(archives.eb_entries(m)):
            at = names_at + k * name_len
            if n == leaf and folders[int.from_bytes(m[at:at + 2], 'big')] == folder:
                off, size, data = o2, s2, bytes(m[o2:o2 + s2])
                break
    assert data == pics.archive_file(game, *pics.STICK_LABELS)
    o.append("// The practice rink's stick labels: an LZX-packed RenderWare 4 file (the hash of its whole")
    o.append('// 8-byte words as packed).')
    o.append(f'constexpr PromptFile kStickLabels = {{"{archive}", "{path}", 0x{off:X}u, 0x{size:X}u, '
             f'0x{art.fnv1a64(data[:len(data) & ~7]):016X}ull}};')
    o.append('')
    pages = manual_icons(game)
    icons = [i for p in pages for i in p[6]]
    o.append("// The Game Manual's pages with icons (nocache.big), and the icons manual_prompts.py finds")
    o.append('// on them: kind, the box of its dark (light: on blue, white) pixels, whether light, and')
    o.append("// the first of them in the box (row by row), from which its blob is found again.")
    o.append('constexpr ManualIcon kManualIcons[] = {')
    for icon, (sx, sy) in icons:
        o.append(f'    {{ManualKind::k{icon.kind.capitalize()}, {icon.x}, {icon.y}, {icon.w}, {icon.h}, '
                 f'{"true" if icon.light else "false"}, {sx}, {sy}}},')
    o.append('};')
    o.append('constexpr ManualPage kManualPages[] = {')
    at = 0
    for lang, name, off, size, tex, h, found in pages:
        if not found:
            continue
        o.append(f'    {{{{"{lang} {name}", "nocache.big", "{name}.big", "{tex}", 0x{off:X}u, '
                 f'0x{size:X}u, 0x{h:016X}ull}}, {at}, {len(found)}}},')
        at += len(found)
    o.append('};')
    o.append('')
    o.append("// The game's own face icons (English pages), whose letters a Switch pad's face icons take:")
    o.append("// page, and the box of the icon's dark pixels (manual_prompts.py EXEMPLARS).")
    o.append('constexpr ManualExemplar kExemplars[] = {')
    for kind in ('a', 'b', 'x', 'y'):
        for page, x, y, w, h in manual.EXEMPLARS[kind]:
            o.append(f'    {{ManualKind::k{kind.capitalize()}, "eng {page}", {x}, {y}, {w}, {h}}},')
    o.append('};')
    return '\n'.join(o) + '\n'


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('--game', type=Path, default=ROOT / 'game' / 'extracted')
    ap.add_argument('--check', action='store_true', help='compare with the file instead of writing')
    args = ap.parse_args()
    new = text(args.game)
    if args.check:
        old = OUT.read_text(encoding='utf-8') if OUT.exists() else ''
        print('same recipe' if old == new else f'{OUT.name} differs: run scripts/prompt-recipe.py')
        return 0 if old == new else 1
    OUT.write_text(new, encoding='utf-8', newline='\n')
    print(f'{OUT.relative_to(ROOT)}: {new.count(chr(10))} lines')
    return 0


if __name__ == '__main__':
    sys.exit(main())
