"""A sample jersey mod, built from your own copy of the game: one club's jerseys recoloured.

One colour of all a club's jerseys turns to another, the crest's too, on the ice and in Select
Jerseys' pictures of them; whites, blacks and the shading stay. The default is Utah (the game's
Arizona, team 22), the Coyotes' red to Utah's mountain blue. It's the mods folder's worked example, and M5's check that a
fresh install loads a jersey mod; it holds EA's art, so it's built on the player's PC and never
shared (docs/MODDING.md, "Sharing a mod").

    python scripts/sample-jersey.py                       # game/mods/Sample jersey: Utah, red to blue
    python scripts/sample-jersey.py --team 27 --from-hue 220 --hue 120   # Toronto, blue to green

Team numbers are the game's: its 2014-15 clubs in alphabetical order from 0 (Anaheim), with
Winnipeg at 1 (Atlanta's place), 22 Arizona/Utah, 27 Toronto. Each of a club's jerseys is a
rendering/jersey/texlib_<set>_<team>_<n>.rx2 in nocacherender.big: Utah's 2014-15 home and away
are texlib_1_22_3 and _4, the others older sets and throwbacks. --jerseys picks some by <n>.
"""
from __future__ import annotations

import argparse
import importlib.util
import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
_spec = importlib.util.spec_from_file_location("nhl_assets", ROOT / "scripts" / "nhl-assets.py")
assets = importlib.util.module_from_spec(_spec)
sys.modules["nhl_assets"] = assets
_spec.loader.exec_module(assets)

ARCHIVE = "nocacherender.big"  # the jerseys the players wear
MENU_ARCHIVE = "cache.big"     # the pictures of them on Select Jerseys
DXN = assets.DXN  # normal maps: never recoloured


def recolour(img: Image.Image, from_hue: float, to_hue: float, width: float) -> tuple[Image.Image, int]:
    """img with every pixel whose hue is within width degrees of from_hue moved to to_hue, keeping
    its saturation, brightness and alpha; and how many pixels moved."""
    rgba = img.convert("RGBA")
    hsv = np.array(rgba.convert("RGB").convert("HSV"), dtype=np.int16)
    h, s = hsv[..., 0], hsv[..., 1]
    deg = h * 360.0 / 256.0
    dist = np.abs((deg - from_hue + 180.0) % 360.0 - 180.0)
    mask = (dist <= width) & (s >= 25)  # 25/255: leaves greys and near-whites alone
    hsv[..., 0] = np.where(mask, int(round(to_hue * 256.0 / 360.0)) % 256, h)
    rgb = Image.fromarray(hsv.astype(np.uint8), "HSV").convert("RGB")
    out = Image.merge("RGBA", (*rgb.split(), rgba.getchannel("A")))
    return out, int(mask.sum())


def recolour_menu(args, mod: Path) -> int:
    """The same recolour on Select Jerseys' pictures of those jerseys (cache.big,
    fe/ion/artassets/jerseys/jersey_<k>_<team>_<uniform>.big, an XPR2 picture in each)."""
    _, archive = assets.open_archive(args.game, MENU_ARCHIVE)
    pattern = re.compile(rf"fe/ion/artassets/jerseys/jersey_(\d+)_{args.team}_(\d+)\.big")
    written = 0
    for name, off, size in assets.eb_files(archive):
        m = pattern.fullmatch(name)
        if not m or (args.jerseys and int(m[2]) not in args.jerseys):
            continue
        for member, data in assets.bigf_files(bytes(archive[off:off + size])):
            xpr = assets.unrefpack(data)
            if xpr[:4] != b"XPR2":
                continue
            img = assets.art.decode_texture(xpr)
            new, moved = recolour(img, args.from_hue, args.hue, args.width)
            if moved < img.width * img.height // 200:
                continue
            fmt = assets.art.texture_info(xpr)[2]
            target = mod / MENU_ARCHIVE / Path(name) / member
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(xpr[:assets.art.HEADER] + assets.art.encode_texture(new, fmt))
            written += 1
            print(f"{target.relative_to(args.mods)} ({moved:,} pixels recoloured)")
    return written


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game", type=Path, default=ROOT / "game" / "extracted")
    ap.add_argument("--mods", type=Path, default=ROOT / "game" / "mods")
    ap.add_argument("--name", default="Sample jersey", help="the mod's folder name")
    ap.add_argument("--team", type=int, default=22)
    ap.add_argument("--jerseys", type=int, nargs="+", help="only these <n> (default: all)")
    ap.add_argument("--from-hue", type=float, default=0.0, help="the hue to move, degrees (0 red)")
    ap.add_argument("--hue", type=float, default=205.0, help="where it goes, degrees (205 blue)")
    ap.add_argument("--width", type=float, default=25.0, help="how far from --from-hue counts")
    args = ap.parse_args()

    _, archive = assets.open_archive(args.game, ARCHIVE)
    pattern = re.compile(rf"rendering/jersey/texlib_(\d+)_{args.team}_(\d+)\.rx2")
    mod = args.mods / args.name
    written = 0
    for name, off, size in assets.eb_files(archive):
        m = pattern.fullmatch(name)
        if not m or (args.jerseys and int(m[2]) not in args.jerseys):
            continue
        original = bytes(archive[off:off + size])
        rw4 = bytearray(assets.unchunk(original))
        moved_total = 0
        for t in assets.rw4_textures(bytes(rw4)):
            if t["unsupported"] or t["fmt"] == DXN:
                continue
            img = assets.decode_level(bytes(rw4), t, t["levels"][0])
            new, moved = recolour(img, args.from_hue, args.hue, args.width)
            if moved < img.width * img.height // 200:  # under 0.5%: nothing of that colour
                continue
            assets.store_texture(rw4, t, new)
            moved_total += moved
        if not moved_total:
            print(f"{name}: no {args.from_hue:g}° in it, skipped")
            continue
        target = mod / ARCHIVE / Path(name)
        target.parent.mkdir(parents=True, exist_ok=True)
        data = bytes(rw4)
        target.write_bytes(assets.chunk(data) if original[:8] == b"chunklzx" else data)
        written += 1
        print(f"{target.relative_to(args.mods)} ({moved_total:,} pixels recoloured)")
    written += recolour_menu(args, mod)
    if not written:
        raise SystemExit("nothing written: no such team or jerseys, or nothing of that colour")
    print(f"{written} jersey files in {mod}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
