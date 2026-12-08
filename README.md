# NHL Legacy Recomp

A native PC port of **NHL Legacy** (Xbox 360, EA Sports), built by statically recompiling the
game's PowerPC code to C++ with the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). No
emulator runs while you play.

> **Status: M1 (Playable) in progress.** The game boots, and a match plays on the fast D3D12
> render path with correct equipment colours and no live-play crashes in testing so far. Full
> games, a remaining render bug (flashing players) and frame pacing are next. The plan to 1.0 is
> in [ROADMAP.md](ROADMAP.md), and progress is in [docs/LOG.md](docs/LOG.md).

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
- **Windows, native Linux and Steam Deck,** and an in-folder build for RecompLauncher.

## Getting started (developers)

Requirements:
- Windows 10/11 x64.
- Visual Studio Build Tools 2022 or 2026 with Clang.
- CMake 3.25+ and Ninja.
- The ReXGlue SDK 0.13 (the prebuilt `rexglue-sdk-0.13.0-win-amd64.zip`, unpacked).
- Your NHL Legacy dump.

```powershell
# 1. Unpack your disc image into game/extracted, create the ReXGlue project and build it
.\scripts\setup.ps1 -Iso "E:\PC Port Game Files\NHL Legacy Edition (USA, Europe) (En,Fr,De,Sv,Fi,Ru,Cs).iso" -SdkDir "E:\Dev\rexglue-sdk-0.13\win-amd64"

# 2. Play, with frame-time logging
.\scripts\run-session.ps1

# Or run the build directly; the game sets the defaults it needs itself
.\out\build\win-amd64\RelWithDebInfo\nhllegacy.exe "--game_data_root=$PWD\game\extracted"
```

`Get-Help .\scripts\setup.ps1 -Detailed` (and the same for the other scripts) lists all options. The `game/` folder and everything
the recompiler generates are ignored by Git.

## Layout

| Path | What |
|---|---|
| `scripts/setup.ps1` | Extracts the disc, runs `rexglue init` (first time only), codegen and build |
| `scripts/run-session.ps1` | Launches the build with a chosen render-target path and logs per-frame timings |
| `scripts/autoplay.ps1`, `scripts/routes/` | Plays the game unattended: keyboard-as-pad routes from launch to a match, with screenshots; stops at a crash |
| `scripts/run-matrix.ps1`, `scripts/matrix/` | Runs a route under several settings and writes a results table |
| `scripts/smoke.ps1`, `scripts/shot-check.py`, `tests/smoke.json` | Smoke tests to run after every build: boot to the PLAY menu and Play Now to live play in the background, shots compared with local reference images (`tests/reference/`, ignored) |
| `scripts/contact-sheet.ps1`, `scripts/compare-shots.ps1` | Tile a run's screenshots, or the same screenshot across runs |
| `src/nhllegacy_settings.cpp` | The project's settings (`--nhllegacy.*`) and the SDK defaults the game needs |
| `src/nhllegacy_hooks.cpp` | Host replacements for recompiled functions (the free-list lock) |
| `ROADMAP.md` | Milestones to 1.0, with the PC features and how each is tested |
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
