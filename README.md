# NHL Legacy Recomp

A native PC port of **NHL Legacy** (Xbox 360, EA Sports), built by statically recompiling the
game's PowerPC code to C++ with the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). No
emulator runs while you play.

> **Status: spike.** We're checking whether the game boots, renders a full match and holds a
> smooth frame rate on a current ReXGlue SDK before committing to the full port. See
> [docs/SPIKE.md](docs/SPIKE.md). The plan from there to 1.0 is in [ROADMAP.md](ROADMAP.md).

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

# 2. Run a spike session with frame-time logging
.\scripts\run-spike.ps1 -RtPath rtv
```

`Get-Help .\scripts\setup.ps1 -Detailed` (and the same for `run-spike.ps1`) lists all options. The `game/` folder and everything
the recompiler generates are ignored by Git.

## Layout

| Path | What |
|---|---|
| `scripts/setup.ps1` | Extracts the disc, runs `rexglue init` (first time only), codegen and build |
| `scripts/run-spike.ps1` | Launches the build with a chosen render-target path and logs per-frame timings |
| `ROADMAP.md` | Milestones from the spike to 1.0, with the PC features and how each is tested |
| `docs/SPIKE.md` | Spike checklist, measurements and the go/no-go criteria |
| `docs/TOOLS.md` | Tooling for Xbox 360 recomp work: what's installed and what's missing |
| `docs/research/` | The research behind picking this project (opportunity list, sports deep-dive, NHL Legacy plan) |
| `nhllegacy_manifest.toml`, `CMakeLists.txt`, `CMakePresets.json`, `src/` | The ReXGlue project, created by `rexglue init` |
| `game/` | Your extracted game (ignored) |
| `generated/` | Recompiler output (ignored) |

## License

MIT for this project's own code (see [LICENSE](LICENSE)). It doesn't cover the game, its code or its
data.
