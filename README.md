# NHL Legacy Recomp

A native PC port of **NHL Legacy** (Xbox 360, EA Sports), built by statically recompiling the
game's PowerPC code to C++ with the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). No
emulator runs while you play.

> **Status: 0.7.0 is out, with Hockey Ultimate Team.** M1-M7 are done. Full games play correctly on
> D3D12 at 60, 120 or 144 fps with even pacing, up to 3x render resolution, with a PC settings menu
> (F1), achievements (F7), button prompts that follow the pad, ultrawide, save import from the
> Xbox 360, a mods folder and 2026-27 rosters. The 1.0 release is next.
> The plan to 1.0 is in [ROADMAP.md](ROADMAP.md), where things stand is on the
> [live roadmap](https://claude.ai/artifact/HViG4ZSAYKhyfonuhZ47FW), and progress is in
> [docs/LOG.md](docs/LOG.md).
>
> **Testing it?** Start with [Test me](#test-me).

**No game files are included, now or ever.** You need your own disc of NHL Legacy and must dump
it yourself. This project isn't affiliated with or endorsed by Electronic Arts, the NHL, the NHLPA
or Microsoft.

## Goals

What we're aiming to do better than existing ports:

- **Smooth frame pacing:** a flat frame-time graph, not just a high fps number.
- **Runs on most GPUs:** the fast host-render-target path by default, with the per-pixel (FSI)
  path only as an accuracy fallback.
- **Correct movies, text and fonts,** with no external decoders.
- **2026-27 rosters,** ultrawide, and resolution settings in the menu.
- **Windows,** and an in-folder build for RecompLauncher. Native Linux and Steam Deck are M14, on
  hold until further notice.

## Download and play

Get the latest zip from the [Releases page](https://github.com/DockingOnly/nhl-legacy-recomp/releases).

You need:
- Windows 10/11 x64.
- A DirectX 12 GPU.
- Your own NHL Legacy disc image (`.iso`).

1. Unzip it somewhere you can write to (not Program Files).
2. Open `NHL Ultimate Legacy Launcher.exe`.
3. Give it your `.iso`. The game plays from the image where it is: nothing is copied.
4. Press Build game. It installs Microsoft's C++ Build Tools if they're missing, then builds the
   game on your PC. That takes 5-15 minutes, once.
5. Press Play.

The launcher's Check for updates button fetches new releases. The zip holds no game files.

### Hockey Ultimate Team

HUT is in 0.7.0 and later, and it's on from the start. EA's servers are gone, so the game answers
itself: a small server inside it, reachable only from your own PC, and no internet needed.

- **To turn it off,** use the launcher's Settings (Ultimate Team), or F1 in the game and a restart.
- **What's in it:** matches and cups against the computer, packs bought with coins you earn, your
  collection, and an auction house whose other buyers and sellers are simulated.
- **What isn't:** head-to-head, online seasons and friends. The game's other online modes show its own
  "must be signed in" message.
- **Your team is saved on your PC,** in `hut` in the saves folder. "Reset HUT" in the launcher starts
  over and keeps the old save.
- **How it pays** is in data files you can change: [docs/hut/notes-store.md](docs/hut/notes-store.md).

## Test me

For testers, on 0.7.0. The first five have never come up in our own matches, so they matter most.
A few words and a screenshot (F12) are plenty for each.

**Hockey Ultimate Team** (PLAY, then Hockey Ultimate Team)

- [ ] **Win a match.** PLAY GAME, SINGLE PLAYER. Does the reward screen come up, and do your coins go up
      by its total?
- [ ] **Win a cup round, then play the next one.** PLAY GAME, TOURNAMENTS. The Frozen Pond Cup is free.
- [ ] **Win a whole cup.** Do you get the prize?
- [ ] **Bid on a card** in the auction house. If you win it, is it in your cards? If you're outbid, do the
      coins come back?
- [ ] **Sell a card.** List one cheap and look again after an hour or more. Do the coins arrive?
- [ ] **Restart the game.** Are your coins, record, cards and lines as you left them?
- [ ] **Prices and rewards.** They're a first guess. How many matches does a pack take, and does that feel
      too slow, too fast or right? Is anything not worth buying, or too cheap?

**Everything else**

- [ ] **The update.** After Check for updates and the rebuild, are your saves and settings still there?
- [ ] **Windows Firewall.** It shouldn't ask about the game. Tell us if it does.
- [ ] **Training.** Practice Mode, Free Skate: the player list should come up in a few seconds.
- [ ] **Your usual modes.** Anything slower, choppier or odd since 0.6.1?

**When something goes wrong,** press **Report a problem** in the launcher. It packs the logs and crash
reports in one zip and offers to open a GitHub issue to attach it to. Say what you were doing and roughly
when. Issues are public, and the logs can show your Windows user name in folder paths.

## Getting started (developers)

Requirements:
- Windows 10/11 x64.
- Visual Studio Build Tools 2022 or 2026 with Clang.
- CMake 3.25+ and Ninja.
- The ReXGlue SDK 0.13 (the prebuilt `rexglue-sdk-0.13.0-win-amd64.zip`, unpacked).
- Your NHL Legacy dump.
- No Python or ffmpeg. The new logo where it sits on the game's own art (the intro, the loading
  screens, the game manual) and the PlayStation and Switch button prompts are built by the game
  itself from your dump on its first start, into `game\boot-art` (a few seconds).

```powershell
# 1. Unpack your disc image into game/extracted, create the ReXGlue project and build it
.\scripts\setup.ps1 -Iso "<your disc>.iso" -SdkDir "<sdk folder>\win-amd64"

# 2. Play, with frame-time logging
.\scripts\run-session.ps1

# Or run the build directly; the game sets the defaults it needs itself
.\out\build\win-amd64\RelWithDebInfo\nhllegacy.exe "--game_data_root=$PWD\game\extracted"
```

With no `--game_data_root`, the game looks next to the exe: a `game` folder holding the extracted
disc (`default.xex`), or a disc image (`.iso`).

## Test builds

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

`Get-Help .\scripts\setup.ps1 -Detailed` (and the same for the other scripts) lists all options. The `game/` folder and everything
the recompiler generates are ignored by Git.

## Importing Xbox 360 saves

`nhllegacy-import.exe` (built next to the game, and in the test package) copies your console
saves into the folder the game reads them from. Close the game first, then give it a save package
(an STFS `CON` file, as a console keeps it, copied to a USB drive or off it with a tool such as
Horizon or Velocity), or a folder to search: a USB drive's `Content` folder, or another
emulator's content folder (Xenia's `content`). Dropping the file or folder onto the exe works too.

```powershell
.\out\build\win-amd64\RelWithDebInfo\nhllegacy-import.exe "<your saves folder>" --dry-run
```

- Only NHL Legacy saves (title `454109EC`, saved-game packages) go in; anything else is skipped and
  named. Every block is checked against the package's hash tree; a damaged package is refused
  (`--no-verify` takes it anyway).
- Saves go to the game's save folder: `%APPDATA%\NHLLegacyRecomp`, or the package's `user` folder
  when `portable.txt` is beside the exe (`--user-root` for another). They go under the local
  profile, whatever console profile made them; a source with saves from several console profiles
  asks which one (`--profile <XUID>`).
- `PROFILE`, `BUILDYOURAI` (Be a Pro) and `HOCKEYCARD` are one save each to the game, written
  under a new name each time, so the imported ones replace every save of those kinds (two of a kind
  in the source: the newest wins); other saves go in beside yours, replacing only one of the same
  name. Anything replaced is moved to `<save folder>\save-backups\<date and time>`, never
  deleted.
- A gamer profile package on the drive (`Content\<XUID>\FFFE07D1\00010000\<XUID>`) brings its NHL
  Legacy achievements: the unlocks are added to the game's own record, with the time they were
  earned.

`python scripts\save-import-test.py` tests it on packages built from a copy of your saves
(`scripts\stfs-pack.py`); your saves folder is only read.

## Layout

| Path | What |
|---|---|
| `scripts/setup.ps1` | Extracts the disc, builds the logo art from it (`game\boot-art`), runs `rexglue init` (first time only), codegen and build |
| `scripts/make-boot-art.py`, `assets/boot/` | The PC splash, the language select's clouds and the new logo: what is the user's art alone goes in `assets/boot/` and the exe; what holds the game's pixels is built from your dump into `game\boot-art`, read by the game at boot, never committed or packaged |
| `scripts/run-session.ps1` | Launches the build with a chosen render-target path and logs per-frame timings |
| `scripts/autoplay.ps1`, `scripts/routes/` | Plays the game unattended: keyboard-as-pad routes from launch to a match, with screenshots; stops at a crash |
| `scripts/run-matrix.ps1`, `scripts/matrix/` | Runs a route under several settings and writes a results table |
| `scripts/smoke.ps1`, `scripts/shot-check.py`, `tests/smoke.json` | Smoke tests to run after every build: boot to the PLAY menu, Play Now to live play, and a fixed match with no menu presses (EA's front-end bypass), in the background, shots compared with local reference images (`tests/reference/`, ignored) |
| `scripts/package.ps1`, `scripts/package/` | Makes a portable test build for testers (folder, zip and self-extracting exe; see below) |
| `scripts/contact-sheet.ps1`, `scripts/compare-shots.ps1` | Tile a run's screenshots, or the same screenshot across runs |
| `src/nhllegacy_settings.cpp` | The project's settings (`--nhllegacy.*`) and the SDK defaults the game needs |
| `src/nhllegacy_hooks.cpp` | Host replacements for recompiled functions (the free-list lock, the sleeping GPU wait, 60 fps in the game's 30 fps scenes) |
| `src/nhllegacy_frametime.cpp`, `src/nhllegacy_display.cpp`, `src/nhllegacy_vblank.cpp` | Frame timing log (`frame_log`), the fullscreen refresh rate (`refresh_rate`), and the guest vblank locked to the display (`vblank_lock`) |
| `src/nhllegacy_vp6.cpp` | VP6 movie checks against ffmpeg, which movies are playing, and full-screen movies at 60 (`movie_interpolation`: in-between frames, a steady movie clock) |
| `src/nhllegacy_motion.cpp`, `tools/movie-interp-test.cpp` | The in-between frames: block motion search and a per-pixel blend that falls back to a plain blend where unsure; the test tool runs it on a `.y4m` dump (target `movie-interp-test`) |
| `src/nhllegacy_aspect.cpp` | Ultrawide and 16:10 (`widescreen`): the game's 3D cameras widened to the window, the menus and HUD kept 16:9 in the centre (SDK patch 0027) |
| `src/nhllegacy_menu.cpp` | The F1 settings menu (also Back+Start held 1 s): the player's short list of SDK and game settings, saved to the config file, drawn with Dock UI; `menu_script` tests it without a person |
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

## License

MIT for this project's own code (see [LICENSE](LICENSE)). It doesn't cover the game, its code or its
data.
