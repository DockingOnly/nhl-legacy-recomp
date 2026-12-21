# Modding NHL Legacy

Files in the `mods` folder take the place of the game's own. Your copy of the game is never
changed: take a mod out of the folder and the game is as it was.

## Where the mods folder is

- **In a package:** `mods` beside `nhllegacy.exe` (next to the `game` folder or disc image).
- **In a source checkout:** `game\mods`.
- **Elsewhere:** start the game with `--nhllegacy.mods_folder=<folder>`.
- **All mods off:** `--nhllegacy.mods=false`, or `mods = false` under `[nhllegacy]` in
  `nhllegacy.toml`.

The log says what it found when the game starts (`nhllegacy: mods: ...`): each mod, in order,
how many files it has, and each archive entry it replaced.

## How a mod is laid out

A mod is a folder in `mods`. The files in it mirror the game's own files:

| To replace | Put your file at |
|---|---|
| A whole game file | its path in the game: `mods\MyMod\options.viv` |
| A file inside an archive (`.big`) | a folder named after the archive, then the file's name in it, which has folders: `mods\MyMod\cacherender.big\rendering\icesurface\centerlogo_27_cm.rx2` |
| A file inside an archive that's inside an archive | the inner archive is a folder too: `mods\MyMod\cache.big\fe\ion\artassets\teamlogoswide\w27.big\42` |

`scripts/nhl-assets.py extract` writes files at exactly these paths, so the easy way is: extract,
change the files you want, and copy only those into your mod.

Names aren't case-sensitive. A mod can only replace files the game already has; a name the game
doesn't have is logged and left out.

## Load order

`mods\load-order.txt` lists the mods, one folder name a line. Where two mods replace the same
file, the one lower in the list wins (the log names both). A mod the list doesn't name is added at
the end, so a new mod works as soon as you drop it in. To turn a mod off, put `#` before its line.
The game writes the file when it's missing.

The launcher's **Mods** page does the same without the text file: each mod with a switch and
arrows to move it, and a switch for all of them (`mods` under `[nhllegacy]`). It writes
`load-order.txt` as the game reads it and keeps your own `#` notes in it.

Two folders have fixed places after every listed mod, and aren't added to the list:

| Folder | What goes in it | Order |
|---|---|---|
| `mods\imported` | What the importers bring from your other EA games (faces, kits, portraits). "Remove imported content" deletes this folder and nothing else. | After the listed mods |
| `mods\my` | Your own edits. | Last: it wins over everything |

A line `# imported` (or `# my`) in `load-order.txt` turns one off; naming it on a line puts it
there instead, like any other mod.

A mod can hold thousands of files: each is opened only while the game reads it, and the log lists
the first 40 replaced in each archive, then counts the rest.

## The asset tool

`scripts/nhl-assets.py` needs Python 3 with Pillow and NumPy (`pip install pillow numpy`).

```
python scripts/nhl-assets.py list cacherender.big "*centerlogo_27*"
python scripts/nhl-assets.py extract cacherender.big "rendering/icesurface/centerlogo_27_cm.rx2" -o work
python scripts/nhl-assets.py topng work/cacherender.big/rendering/icesurface/centerlogo_27_cm.rx2
python scripts/nhl-assets.py frompng my-ice.png work/cacherender.big/rendering/icesurface/centerlogo_27_cm.rx2 -o game/mods/MyMod/cacherender.big/rendering/icesurface/centerlogo_27_cm.rx2
```

That puts `my-ice.png` (1024x1024, transparent where the ice shows through) at centre ice in
Toronto's arena. Team 27 is Toronto; `topng` on the others shows whose each is. The same steps
work for menu pictures: Toronto's logo behind its starting lineup is
`cache.big/fe/ion/artassets/teamlogoswide/w27.big/42`.

### A jersey

Each of a club's jerseys is a file in `nocacherender.big`,
`rendering/jersey/texlib_<set>_<team>_<n>.rx2`; texture 3 of it is the jersey's colours
(1024x1024), with the crest and stripes painted on, and texture 0 the letters and numbers. Teams
are the game's 2014-15 clubs in alphabetical order from 0 (Anaheim), with Winnipeg at 1 (Atlanta's
place): Utah is 22 (Arizona's), Toronto 27. Utah's 2014-15 home and away are `texlib_1_22_3` and
`texlib_1_22_4`; its other six are older Coyotes sets and Winnipeg Jets throwbacks. Select
Jerseys shows a picture of each instead, in `cache.big`:
`fe/ion/artassets/jerseys/jersey_<set>_<team>_<n>.big`.

`scripts/sample-jersey.py` makes a whole jersey mod in one go: it turns one colour of all a club's
jerseys and their pictures into another, keeping the shading, and writes `mods\Sample jersey`.

```
python scripts/sample-jersey.py                       # Utah: the Coyotes' red to blue
python scripts/sample-jersey.py --team 27 --from-hue 220 --hue 120   # Toronto: blue to green
```

| Command | What it does |
|---|---|
| `list ARCHIVE [PATTERN]` | The files of a game archive, with sizes and kinds. Files of an archive inside it are listed under it. |
| `extract ARCHIVE [PATTERN ...] [-o DIR]` | Writes the files at the mods folder's paths (default `extracted-assets`). An inner archive becomes a folder of its files, unpacked; `--raw` keeps it as one file. |
| `topng FILE [-o PNG]` | A texture to PNG: a menu picture (`XPR2`), or each texture of an `.rx2` (`-0`, `-1`, ... when there are several). |
| `frompng PNG ORIGINAL [-o FILE] [--texture N]` | Your PNG in the original's place, at the original's size and format, with new mip levels made from it. Everything else in the file is kept. `--texture N` picks a texture of an `.rx2`. |
| `unpack FILE` / `pack FILE` | An `.rx2` to its RenderWare 4 bytes and back. |

`--game` names the game folder if it isn't `game\extracted` in this checkout.

### What it can and can't do yet

- **Textures:** every `.rx2` texture in the game and every menu picture: DXT1, DXT3, DXT5, DXN
  (normal maps) and 8888 (the name bars on the back of jerseys, `rendering/jersey/name_*_cm.rx2`,
  and some effects). A cube map, such as the arena reflections on helmets
  (`cacherender.big`, `rendering/enviro/helmet_<team>.rx2`), is a PNG of its six faces side by
  side: +X, -X, +Y (the roof), -Y (the ice), +Z, -Z.
- **A PNG must be the original's size.** The game sets aside room for each texture by its size.
- **Your files are a little bigger than the game's.** The tool packs `.rx2` files with its own
  LZX packer, which is simpler than EA's: a 1024x1024 logo comes out at about 130 KB where the
  game's is 110 KB. Packed menu files are stored without compressing them, which the game reads
  the same.
- **Models, sounds, movies and game data** can be replaced whole, but the tool has no editor for
  them.

## Sharing a mod

Share only what you made. A mod made from the game's own files (a recoloured logo, say) holds EA's
art: keep it for yourself. Mods of your own art are yours to share.

## How it works

SDK patch 0029 (`patches/rexglue-sdk-0.13/0029-file-overlay.patch`) lets the game's files be
served by NHL Legacy itself. For an archive with replaced files, the game reads the original with
each replaced entry's bytes swapped for the new file's, in the same place: the entries after it
move by the difference in size, and its table is patched to match. Everything else is read from
the original as it is, so nothing is copied. (Some of the game's readers go through an archive
from front to back and can't jump far ahead, so a new file can't simply go at the end.) An inner
archive with replaced files is rebuilt in memory, in the same order. Details are in `src/nhllegacy_mods.cpp`; the file formats
are in `scripts/nhl-assets.py`.
