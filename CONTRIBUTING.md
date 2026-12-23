# Contributing to NHL Legacy Recomp

Reports, tests and code are all welcome. To install and play, see the
[install guide](docs/INSTALL.md); this file is for helping out.

## The one rule

**No game files, no recompiled code and no disassembly** in the repository, in issues or in pull
requests. That covers the disc image and anything unpacked from it, the game's art, sound and
text, save files made by a console, the recompiler's output (`generated/`), and listings or
screens of the game's machine code. Link to nothing that offers them either. This project's own
code and notes are fine, and so are your own screenshots of a problem.

## Report a problem

Open a [new issue](https://github.com/DockingOnly/nhl-legacy-recomp/issues/new/choose) and pick a
form. For a bug, press **Report a problem** in the launcher and attach the zip it makes. Look at
the [known issues](docs/INSTALL.md#known-issues) first.

The zip holds the latest logs, the build log, the newest crash dump, your settings, a list of your
PC's parts and, for Ultimate Team, the sizes of its save files. Issues are public, and logs can
show your Windows user name in folder paths.

## Test

The most useful testing is playing and saying what broke. The README's
[Test me](README.md#test-me) lists what we most want tried. A report is worth making even when
things work: say your graphics card, your display and what you played.

For a change to the code, run these:

- **Smoke tests,** after every build: `.\scripts\smoke.ps1`. They boot the game, play a route and
  compare screenshots with reference images you make once on your own PC (`Get-Help
  .\scripts\smoke.ps1 -Detailed`). The images stay out of Git, since they show the game.
- **Ultimate Team's host tests,** which need neither the SDK nor the game:

  ```powershell
  cmake -S tests/hut -B out/hut-tests -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo
  cmake --build out/hut-tests
  ctest --test-dir out/hut-tests --output-on-failure
  ```

- **The save importer:** `python scripts\save-import-test.py` tests it on packages built from a
  copy of your saves (`scripts\stfs-pack.py`); your saves folder is only read.

Check anything that changes motion at 60 fps as well as 120.

## Send a change

1. Open an issue first for anything big, so the work isn't done twice.
2. Fork the repository and make a branch from `main`.
3. Keep the change small: less code is better. Don't add a fallback that hides a real failure.
4. Commit with plain messages that say what changed.
5. Open a pull request against `main`. Say what you tested, on which hardware, and what you didn't.

This project's own code is under the [MIT licence](LICENSE); send only code you may share that
way.

## Build from source

Requirements:

- Windows 10/11 x64.
- Visual Studio Build Tools 2026 with Clang. The recompiled code needs Clang 20 or newer; 2022
  ships Clang 19.
- CMake 3.25+ and Ninja.
- The ReXGlue SDK 0.13 (the prebuilt `rexglue-sdk-0.13.0-win-amd64.zip`, unpacked).
- [extract-xiso](https://github.com/XboxDev/extract-xiso), to unpack a disc image.
- Your NHL Legacy disc image.
- The submodule: `git submodule update --init`.
- No Python or ffmpeg to build or play. The new logo where it sits on the game's own art (the
  intro, the loading screens, the game manual) and the PlayStation and Switch button prompts are
  built by the game itself from your disc on its first start, into `game\boot-art` (a few
  seconds).

```powershell
# 1. Unpack your disc image into game/extracted, create the ReXGlue project and build it
.\scripts\setup.ps1 -Iso "<your disc>.iso" -SdkDir "<sdk folder>\win-amd64" -ExtractXiso "<path>\extract-xiso.exe"

# 2. Play, with frame-time logging
.\scripts\run-session.ps1

# Or run the build directly; the game sets the defaults it needs itself
.\out\build\win-amd64\RelWithDebInfo\nhllegacy.exe "--game_data_root=$PWD\game\extracted"
```

With no `--game_data_root`, the game looks next to the exe: a `game` folder holding the extracted
disc (`default.xex`), or a disc image (`.iso`).

`Get-Help .\scripts\setup.ps1 -Detailed` (and the same for the other scripts) lists all options.
The `game/` folder and everything the recompiler generates are ignored by Git.

## Release kits and test builds

The release players download holds the launcher and a build kit, and no game files or compiled
game. `scripts\make-release.ps1` makes it (`-Testers` adds a sheet of what to test), and
`scripts\kit-build.ps1` builds the game from it the way the launcher does.

A test build instead carries a game already built on your PC, which holds the recompiled game.
Don't publish one:

```powershell
pwsh -NoProfile -File .\scripts\package.ps1
```

This builds, then writes `out\package\NHLLegacyRecomp-test-<date>-<commit>` as a folder, a zip and
a self-extracting `.exe` (7-Zip), plus a `-symbols.zip` of the PDBs to keep for crash reports. The
package is portable (`portable.txt`: saves, logs and caches stay in its folder), carries the
Visual C++ runtime, and includes `README-TESTERS.txt` and `Share Logs.cmd`, which zips the newest
logs and a system summary for a bug report. Testers bring their own disc image. Every log's first
lines name the build (`build-id.txt`), where the game files were found and the display
settings. The package's `nhllegacy.toml` turns on `--nhllegacy.frame_log`, `audio_log` and
`read_log`, so a shared log also shows the frame rate, late frames, how evenly frames reached the
screen, sound underruns and the game's reads. The package also carries the shader cache built by
this PC's runs (`cache\shaders\shareable`).

## Importing Xbox 360 saves in detail

`nhllegacy-import.exe` (built next to the game) copies your console saves into the folder the game
reads them from. Close the game first, then give it a save package (an STFS `CON` file, as a
console keeps it, copied to a USB drive or off it with a tool such as Horizon or Velocity), or a
folder to search: a USB drive's `Content` folder, or another emulator's content folder (Xenia's
`content`). Dropping the file or folder onto the exe works too.

```powershell
.\out\build\win-amd64\RelWithDebInfo\nhllegacy-import.exe "<your saves folder>" --dry-run
```

- Only NHL Legacy saves (title `454109EC`, saved-game packages) go in; anything else is skipped and
  named. Every block is checked against the package's hash tree; a damaged package is refused
  (`--no-verify` takes it anyway).
- Saves go to the game's save folder: `%APPDATA%\NHLLegacyRecomp`, or the `user` folder when
  `portable.txt` is beside the exe (`--user-root` for another). They go under the local profile,
  whatever console profile made them; a source with saves from several console profiles asks which
  one (`--profile <XUID>`).
- `PROFILE`, `BUILDYOURAI` (Be a Pro) and `HOCKEYCARD` are one save each to the game, written
  under a new name each time, so the imported ones replace every save of those kinds (two of a kind
  in the source: the newest wins); other saves go in beside yours, replacing only one of the same
  name. Anything replaced is moved to `<save folder>\save-backups\<date and time>`, never
  deleted.
- A gamer profile package on the drive (`Content\<XUID>\FFFE07D1\00010000\<XUID>`) brings its NHL
  Legacy achievements: the unlocks are added to the game's own record, with the time they were
  earned.

## Layout

| Path | What |
|---|---|
| `launcher/` | The launcher players use: it builds the game from their disc, starts it, and has the settings, mods and problem report (on Dock UI's launcher core) |
| `scripts/make-release.ps1`, `scripts/kit-build.ps1`, `scripts/release/` | Makes the release (launcher plus build kit), builds the game from it as the launcher does, and the text files that ship with it |
| `scripts/setup.ps1` | Extracts the disc, runs `rexglue init` (first time only), codegen and build |
| `scripts/make-boot-art.py`, `assets/boot/` | The PC splash, the language select's clouds and the new logo: what is our own art goes in `assets/boot/` and the exe; what holds the game's pixels is built from your disc into `game\boot-art`, read by the game at boot, never committed or packaged |
| `scripts/run-session.ps1` | Launches the build with a chosen render-target path and logs per-frame timings |
| `scripts/autoplay.ps1`, `scripts/routes/` | Plays the game unattended: keyboard-as-pad routes from launch to a match, with screenshots; stops at a crash |
| `scripts/run-matrix.ps1`, `scripts/matrix/` | Runs a route under several settings and writes a results table |
| `scripts/smoke.ps1`, `scripts/shot-check.py`, `tests/smoke.json` | Smoke tests to run after every build: boot to the PLAY menu, Play Now to live play, a fixed match with no menu presses (EA's front-end bypass) and Ultimate Team, in the background, shots compared with local reference images (`tests/reference/`, ignored) |
| `scripts/package.ps1`, `scripts/package/` | Makes a portable test build for your own testers (folder, zip and self-extracting exe; see above) |
| `scripts/contact-sheet.ps1`, `scripts/compare-shots.ps1` | Tile a run's screenshots, or the same screenshot across runs |
| `src/nhllegacy_settings.cpp` | The project's settings (`--nhllegacy.*`) and the SDK defaults the game needs |
| `src/nhllegacy_hooks.cpp` | Host replacements for recompiled functions (the free-list lock, the sleeping GPU wait, 60 fps in the game's 30 fps scenes) |
| `src/nhllegacy_frametime.cpp`, `src/nhllegacy_display.cpp`, `src/nhllegacy_vblank.cpp` | Frame timing log (`frame_log`), the fullscreen refresh rate (`refresh_rate`), and the guest vblank locked to the display (`vblank_lock`) |
| `src/nhllegacy_vp6.cpp` | VP6 movie checks against ffmpeg, which movies are playing, and full-screen movies at 60 (`movie_interpolation`: in-between frames, a steady movie clock) |
| `src/nhllegacy_motion.cpp`, `tools/movie-interp-test.cpp` | The in-between frames: block motion search and a per-pixel blend that falls back to a plain blend where unsure; the test tool runs it on a `.y4m` dump (target `movie-interp-test`) |
| `src/nhllegacy_aspect.cpp` | Ultrawide and 16:10 (`widescreen`): the game's 3D cameras widened to the window, the menus and HUD kept 16:9 in the centre (SDK patch 0027) |
| `src/nhllegacy_menu.cpp` | The F1 settings menu (also Back+Start held 1 s): the player's short list of SDK and game settings, saved to the config file, drawn with Dock UI; `menu_script` tests it without a person |
| `src/hut/`, `tests/hut/` | Ultimate Team's server inside the game, and its tests |
| `tools/save-import.cpp`, `src/nhllegacy_saveimport.cpp` | `nhllegacy-import.exe`: Xbox 360 saves (STFS packages, a USB drive's `Content` folder) into the game's save folder, with a backup of what it replaces; `scripts/stfs-pack.py` and `scripts/save-import-test.py` test it |
| `patches/rexglue-sdk-0.13` | SDK patches the game uses when present: the overlay backdrop blur (frosted glass), right fast readback, an audio dump for diagnostics. How to build the patched SDK is in its README |
| `thirdparty/dock-ui` | Dock UI, our recomps' shared liquid-glass look (a submodule: `git submodule update --init`); the menu uses its core |
| `ROADMAP.md` | Milestones to 1.0, with the PC features and how each is tested |
| `docs/roadmap/`, `scripts/roadmap.py` | The live roadmap: `roadmap.json` (where every milestone and item stands), the page that draws it, and the script that checks and updates it |
| `docs/LOG.md` | Development log: findings, fixes and what's open |
| `docs/SPIKE.md` | The M0 spike: checklist, measurements, the go decision and its log |
| `docs/TOOLS.md` | Tooling for Xbox 360 recomp work: what's installed and what's missing |
| `docs/research/` | The research behind picking this project (opportunity list, sports deep-dive, NHL Legacy plan) |
| `nhllegacy_manifest.toml`, `CMakeLists.txt`, `CMakePresets.json`, `src/` | The ReXGlue project, created by `rexglue init` |
| `game/` | Your extracted game (ignored) |
| `generated/` | Recompiler output (ignored) |
