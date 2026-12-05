# Spike: can NHL Legacy run well on a current ReXGlue SDK?

**Time box:** 2–4 days. **Question:** does the game boot, render a full match correctly on a
*fast* render-target path, and hold smooth frame pacing? If yes, we build the full port. If we hit
the EDRAM wall the existing port hit, we stop.

## Before starting

- [ ] Dump of **NHL Legacy (Xbox 360, USA)** from your own disc, e.g. in `E:\PC Port Game Files\`.
      Note whether you have a title update; the spike uses the vanilla `default.xex`.
- [ ] ReXGlue SDK **0.13.0** installed (see [TOOLS.md](TOOLS.md)). The 0.10.0 SDK in
      `E:\Dev\rexglue-sdk` (patched for 3 on 3 NHL) works as a fallback comparison.
- [ ] PresentMon, to confirm the frame pacing from outside the game.

## Steps

1. `.\scripts\setup.ps1 -Iso <image> -SdkDir <sdk>`: unpack, `rexglue init`, recompile, build.
   - Record recompiler warnings and any functions the analysis missed. Add them to
     `nhllegacy_functions.toml` the way the 3 on 3 port does.
2. **Boot:** EA logos, VP6 intro movie, title screen, front-end menus.
3. **Match:** play a full exhibition game, then the tutorial past step 1 (the existing port
   crashes there).
4. **Render paths.** Run each and note correctness and speed:
   - `.\scripts\run-spike.ps1 -RtPath rtv` (D3D12 host render targets: **the one that matters**)
   - `.\scripts\run-spike.ps1 -RtPath rov` (D3D12 accurate)
   - Vulkan `fbo` / `fsi` too, if 0.13 lets us pick the backend.
5. **Frame pacing:** for each path, a 2-minute stretch of play, with and without `-NoVsync`.
   Cross-check with PresentMon.

## Measurements

| Check | rtv | rov | fbo | fsi | Notes |
|---|---|---|---|---|---|
| Boots to menus | title screen | title screen | | | Language select, EA Sports intro, title screen, 60 s from launch. Menus past Press Start need a controller |
| Intro / arena VP6 videos correct | looks clean | | | | EA Sports intro frame captured at 45 s had no block corruption. One frame isn't proof: watch the whole video. Existing port: corrupt (decoder arithmetic bug) |
| Menu fonts correct, every launch | 1 of 1 | 1 of 1 | | | Title screen text correct on both boots checked so far. Existing port: random glyph garbage |
| In-match 3D scene renders | | | | | Existing port: black on fbo/rtv |
| Net transparency, jersey numbers, equipment colours | | | | | Existing port needed fixes for each |
| Avg fps / median ms / p99 ms | | | | | From `summary.txt` |
| Hitches >1.5x median (%) | | | | | Target: under 1% |
| In-game frame counter vs PresentMon | | | | | Existing port: 30 internal vs about 90 presented |
| Tutorial past step 1 | | | | | |

GPU and driver used: NVIDIA GeForce RTX 4080, D3D12 (4K window). Driver version: ________

## Go / no-go

- **Go** if a full match is playable on `rtv` (or `fbo`) with render bugs that look fixable
  (missing effects, wrong formats), *and* the frame pacing problem has a visible cause (for
  example, the presented frame rate isn't tied to the game's frame cadence).
- **Rethink** if the match scene only renders on `rov`/`fsi`. That's the trap the existing port
  fell into, and it needs a plan for the 720p 2×MSAA scene the game draws as two 640-wide tiles
  before going further.
- **No-go** if it doesn't reach a match after the time box.

## Known from the existing port (facts, not code)

The existing port has no license, so none of its code may be reused. Its public docs and issues
describe the problems to expect:

- The in-match scene is 1280×720 with 2× MSAA, drawn in two 640-wide halves, with depth/stencil
  cleared between each half's draws and its resolve.
- The rink net needs alpha-to-coverage handling or it renders opaque.
- Jersey numbers, equipment colours and text use GPU readback (`readback_resolve`).
- The VP6 video decoder produces corrupt blocks when recompiled: a translation bug to find and
  report upstream.
- Signed BC5/DXN normal maps needed an SDK fix (check whether 0.13 has it).

## Log

### 2026-12-04: setup and recompile

- **Dump:** NHL Legacy Edition (USA, Europe), 8.7 GB disc image, unpacked to `game\extracted`
  (5.9 GB, 17 files; the `$SystemUpdate` folder is skipped). Title ID `454109EC`, Media ID
  `3CF2A23F`, XEX version 0.0.0.4, built 2015-07-17. `default.xex` SHA-256
  `D818EB15775C1FEE34B057B0FC494B211535D07123230EE45BD7D40991C55624`.
- **Recompile (SDK 0.13.0):** clean on the first try. 728 generated files in 20 s, no
  warnings about missed functions. The only note: function `0x8301F830` is 2.2 MB of C++, larger
  than the 1 MB file limit, so it gets a file of its own. Worth knowing because one function that
  big will be slow to compile and may be a script interpreter or a giant state machine.
- **SDK 0.13 differences found on the way** (scripts updated):
  - One multi-config configure preset (`win-amd64`) with build presets per configuration
    (`win-amd64-relwithdebinfo`); the exe is in `outuild\win-amd64\RelWithDebInfo\`.
  - Settings are namespaced and set as `--scope.name=value`, e.g.
    `--gpu.d3d12.render_target_path=rtv`, `--gpu.vulkan.render_target_path=fbo`. Old names
    still work through an alias table.
  - New and relevant to us: `gpu.xenos.native_2x_msaa` (the match scene is 2x MSAA), a settings
    overlay, an achievements screen, keyboard/mouse mode and key rebinding (`hid.*`),
    monitor/fullscreen/resolution settings (`ui.*`).
  - The prebuilt SDK zip unpacks with file dates in the future, which sends Ninja into an endless
    CMake re-run loop. `setup.ps1` now resets those dates.
- **extract-xiso:** options must come before the image path (`-s -x -d <dir> <iso>`).
- **First build error, fixed:** the analysis split function `0x82A8BEF8` with a false function
  start at `0x82A8CC38` (nothing calls it), so seven branches pointed at labels in the other
  function and clang stopped. `nhllegacy_functions.toml` declares the real size (0x10F8); the
  whole game then compiled and linked (115 MB exe).

### 2026-12-04: first boot

- The exe needs `--game_data_root=<game\extracted>`.
- **Memory:** with the SDK's default 480 MB title budget
  (`runtime.title_memory_mb`), an allocation goes over budget about one second in, a guest
  thread fails to start (`C0000017`) and the game hangs on a black screen.
  `--runtime.title_memory_mb=0` (uncapped) fixes it; `run-spike.ps1` passes it. To do: find
  out what the game allocates past 480 MB (a real 360 has 512 MB in total), and whether 512 is
  enough, rather than leaving it uncapped.
- **Reaches the title screen** on both `rtv` and `rov`: language select, EA Sports intro video,
  "Press Start", rendered at 4K with correct text.
- Log noise that looks harmless so far: the `cache:` and `update:` drives aren't mounted (the game
  copes), loose-file probes before the BIG archives, `D:\(null)\...` probes, 8 "invalid" texture
  fetch constant warnings, `XLiveBaseUnk58046` unimplemented. Watch these if loading breaks
  later; mounting a `cache:` drive may speed up loading.
- SDK 0.13 removed `perf_log_csv`, so `run-spike.ps1` now records frame times with PresentMon
  (needs an elevated shell).

**Next, needs someone at a controller:** Press Start, reach the main menu, play an exhibition
match on `rtv`, then the tutorial, and fill in the table above.
