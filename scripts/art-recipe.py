"""The recipe the game builds its boot art from on the player's PC (src/nhllegacy_artbuild.cpp).

make-boot-art.py --game-art-only builds the boot-art folder here, with Python, OpenCV and ffmpeg.
A player has none of those, so the game builds the same files itself at first start, from the
player's disc. What it can't work out quickly or exactly on its own comes from here, made on this
PC and carried in the exe:

- numbers: where each texture is on the disc (the movie's offset and size in its archive) and the
  hash of its texels; the old logo's fitted place on each texture (the SIFT and RANSAC fit, as a
  2x3 matrix); the intro's per-frame model (make-boot-art.py's fits and fingerprints);
- the new logo as each texture shows it, made from the user's art alone (assets/boot/title-logo.png):
  a layer per texture, cropped (assets/boot/layers/*.png), drawn over the game's art at first
  start.

None of it holds the game's pixels: the matrices and the per-frame values are numbers, the layers
are the user's logo. The disc is checked by hash, so the same numbers fit every player's copy; the
game checks each texture's hash before it uses one.

Writes src/nhllegacy_art_recipe.inc and assets/boot/layers/. Rerun it after changing the logo or
make-boot-art.py, then rebuild the game. --check compares instead of writing (exit 1 on a
difference). Needs what make-boot-art.py needs: numpy, Pillow, OpenCV and ffmpeg on PATH.

    python scripts/art-recipe.py [--game game/extracted] [--check]
"""

import argparse
import io
import mmap
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from importlib import import_module  # noqa: E402

art = import_module('make-boot-art')
archives = import_module('exitmenu-check')

ROOT = Path(__file__).resolve().parent.parent
INC = ROOT / 'src' / 'nhllegacy_art_recipe.inc'
LAYERS = ROOT / 'assets' / 'boot' / 'layers'
MODES = {'keep': 0, 'paint': 1}
FORMATS = {0x14: 'kDxt5', 0x06: 'k8888'}


def movie_place(game: Path, archive: str, movie: str, file: str) -> tuple[int, int]:
    """The archive offset and size of the first copy of the movie that holds the file, as
    make-boot-art.py's read_anywhere takes it."""
    with open(game / archive, 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        for name, off, size in archives.eb_entries(m):
            if name == movie and file in archives.bigf_files(bytes(m[off:off + size])):
                return off, size
    raise SystemExit(f'{archive}: no {movie} with file {file}')


def png(img: Image.Image) -> bytes:
    buf = io.BytesIO()
    img.save(buf, format='PNG', optimize=True)
    return buf.getvalue()


def elsewhere(game: Path):
    """Per game-art texture: its place, hash, the old logo's fit and the new logo's layer."""
    src = art.ASSETS / 'title-logo.png'
    old_wide = art.decode_texture(art.read_anywhere(game, 'boot.big', 'menu.big', '118')).crop(
        (0, 0) + art.MENU_QUAD)
    rows, layers = [], {}
    for resource, archive, movie, file, layout, mode in art.ELSEWHERE:
        if mode == 'clear':
            continue
        original = art.read_anywhere(game, archive, movie, file)
        w, h, fmt = art.texture_info(original)
        img = art.decode_texture(original)
        warped, m, inliers = art.old_logo_alpha(old_wide, img)
        ys, xs = np.nonzero(warped > 8)
        box = (int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1)
        light = False
        if mode == 'paint':
            import cv2
            rgba = np.asarray(img).astype(np.float64)
            mask = cv2.dilate((warped > 8).astype(np.uint8), np.ones((5, 5), np.uint8))
            rgb = cv2.inpaint(np.ascontiguousarray(rgba[..., :3].astype(np.uint8)), mask, 7,
                              cv2.INPAINT_TELEA)
            light = float((rgb[box[1]:box[3], box[0]:box[2]].astype(np.float64)
                           @ [0.299, 0.587, 0.114]).mean()) > art.LIGHT
        layer = (art.stacked_layer(src, not light, (w, h), box) if art.layer_is_stacked(layout)
                 else art.wide_layer(art.wide_bands(src, not light), (w, h), box))
        bbox = layer.getchannel('A').getbbox()
        data = png(layer.crop(bbox))
        # Textures that show the logo the same way share a layer (the manual's covers do).
        name = next((n for n, d in layers.items() if d == data),
                    art.elsewhere_file(resource).removesuffix('.xpr'))
        layers[name] = data
        off, size = movie_place(game, archive, movie, file)
        rows.append(dict(resource=resource, archive=archive, movie=movie, file=file, offset=off,
                         size=size, width=w, height=h, format=FORMATS[fmt],
                         texels=len(original) - art.HEADER,
                         hash=art.fnv1a64(original[art.HEADER:]), mode=mode,
                         m=[float(v) for v in m.reshape(-1)], inliers=inliers,
                         layer=name, at=bbox[:2]))
    off, size = movie_place(game, 'boot.big', 'menu.big', '118')
    menu = art.read_anywhere(game, 'boot.big', 'menu.big', '118')
    old_logo = dict(offset=off, size=size, hash=art.fnv1a64(menu[art.HEADER:]))
    return rows, layers, old_logo


def intro(game: Path):
    """The intro's per-frame model and where its inputs are, from make-boot-art.py's fit."""
    title = art.read_original(game, 'cacheboot.big', '03_pressstart.big', '2')
    old = art.read_original(game, 'cacheboot.big', '03_pressstart.big', '4')
    new_logo = art.from_game((art.ASSETS / 'title-logo.xpr').read_bytes()[art.HEADER:], 512, 512)
    data, report = art.intro_logo(game, title, new_logo, None)
    width, height, x0, y0, bw, bh, first, count = struct.unpack_from('<8I', data, 8)
    at = 8 + 32 + 8 * 16
    frames = [struct.unpack_from('<11f', data, at + 44 * i) for i in range(count)]
    with open(game / 'cacheboot.big', 'rb') as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        place = next((off, size) for name, off, size in archives.eb_entries(m)
                     if name == '03_pressstart.big')
    return dict(width=width, height=height, box=(x0, y0, bw, bh), first=first, frames=frames,
                plate_hash=art.fnv1a64(title[art.HEADER:]), old_hash=art.fnv1a64(old[art.HEADER:]),
                movie=place, report=report)


def f32(v: float) -> str:
    s = f'{float(np.float32(v)):.9g}'
    return (s if any(c in s for c in '.e') else s + '.0') + 'f'


def f64(v: float) -> str:
    s = repr(float(v))
    return s if any(c in s for c in '.e') else s + '.0'


def cpp(rows, old_logo, intro_model) -> str:
    out = ['// Generated by scripts/art-recipe.py from make-boot-art.py: do not edit. The numbers the',
           "// game builds its boot art from (nhllegacy_artbuild.cpp); none of them holds the game's",
           '// pixels.', '']
    out.append('// The textures holding the game\'s art around the new logo (make-boot-art.py ELSEWHERE).')
    out.append('constexpr ArtTexture kArtTextures[] = {')
    for r in rows:
        m = ', '.join(f64(v) for v in r['m'])  # doubles, as OpenCV warps with them
        out.append(f'    {{"{r["resource"]}", "{r["archive"]}", "{r["movie"]}", "{r["file"]}", '
                   f'0x{r["offset"]:X}u, 0x{r["size"]:X}u, {r["width"]}, {r["height"]}, '
                   f'TexelFormat::{r["format"]}, 0x{r["texels"]:X}u, 0x{r["hash"]:016X}ull, '
                   f'ArtMode::k{r["mode"].title()}, {{{m}}}, "{r["layer"]}", {r["at"][0]}, '
                   f'{r["at"][1]}}},  // {r["inliers"]} matches')
    out.append('};')
    out.append('')
    out.append("// The old logo the fits were made against: the main menu's (boot.big menu.big \"118\", 512x128")
    out.append('// DXT5); its alpha, in the 300x100 its quad shows, is warped onto each texture above.')
    out.append(f'constexpr ArtSource kOldLogo = {{"boot.big", "menu.big", "118", 0x{old_logo["offset"]:X}u, '
               f'0x{old_logo["size"]:X}u, 512, 128, TexelFormat::kDxt5, 0x10000u, '
               f'0x{old_logo["hash"]:016X}ull}};')
    out.append('')
    i = intro_model
    out.append("// The intro (make-boot-art.py intro_logo): the press start screen's movie in")
    out.append("// cacheboot.big, its arena (file \"2\") and old logo (\"4\"), the box, and per frame")
    out.append('// g, alpha, ab and the 8 regions\' mean luma, fitted to the movie.')
    out.append(f'// {i["report"]}')
    x0, y0, bw, bh = i['box']
    out.append(f'constexpr IntroRecipe kIntroRecipe = {{0x{i["movie"][0]:X}u, 0x{i["movie"][1]:X}u, '
               f'0x{i["plate_hash"]:016X}ull, 0x{i["old_hash"]:016X}ull, {i["width"]}, {i["height"]}, '
               f'{x0}, {y0}, {bw}, {bh}, {i["first"]}}};')
    out.append('constexpr IntroFrame kIntroFrames[] = {')
    for k, fr in enumerate(i['frames']):
        out.append(f'    {{{", ".join(f32(v) for v in fr)}}},  // {i["first"] + k}')
    out.append('};')
    return '\n'.join(out) + '\n'


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument('--game', type=Path, default=ROOT / 'game' / 'extracted')
    ap.add_argument('--check', action='store_true', help='compare with the files instead of writing')
    args = ap.parse_args()
    rows, layers, old_logo = elsewhere(args.game)
    text = cpp(rows, old_logo, intro(args.game))
    files = {INC: text.encode()} | {LAYERS / f'{n}.png': d for n, d in layers.items()}
    if args.check:
        differ = [p for p, d in files.items() if not p.exists() or p.read_bytes() != d]
        for p in differ:
            print(f'differs: {p.relative_to(ROOT)}')
        print('same recipe' if not differ else f'{len(differ)} files differ: rerun without --check')
        return 1 if differ else 0
    LAYERS.mkdir(parents=True, exist_ok=True)
    for p, d in files.items():
        p.write_bytes(d)
    print(f'{INC.relative_to(ROOT)}: {len(rows)} textures, {len(text.splitlines())} lines; '
          f'{len(layers)} layers in {LAYERS.relative_to(ROOT)} ({sum(map(len, layers.values()))} bytes)')
    return 0


if __name__ == '__main__':
    sys.exit(main())
