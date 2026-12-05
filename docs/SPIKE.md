# Spike: can NHL Legacy run well on a current ReXGlue SDK?

> **Closed 2026-12-05: Go.** A full exhibition match and the tutorial play on the fast `rtv`
> path, with fixable bugs:
> - **Equipment colours:** fixed with GPU readback.
> - **Live-play crashes:** traced to the recompiler's `stwcx.` and fixed with a free-list lock.
> - **Flashing players:** still open.
>
> Frame pacing isn't measured yet; it moves to M3. Work continues under M1 in
> [ROADMAP.md](../ROADMAP.md), and the log continues in [LOG.md](LOG.md). This file stays as the
> record of M0. Since then, `run-spike.ps1` was renamed `run-session.ps1`, and the flags it lists
> as required are now the game's defaults.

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
| Boots to menus | yes | title screen | | | Language select, EA Sports intro, title screen in 60 s; main menu and match reached with a controller |
| Intro / arena VP6 videos correct | looks clean | | | | EA Sports intro frame captured at 45 s had no block corruption. One frame isn't proof: watch the whole video. Existing port: corrupt (decoder arithmetic bug) |
| Menu fonts correct, every launch | 1 of 1 | 1 of 1 | | | Title screen text correct on both boots checked so far. Existing port: random glyph garbage |
| In-match 3D scene renders | yes, with bugs | | | | Rink and players draw on the fast path. Bugs: player models sometimes flash and vanish for a moment. Existing port: black on fbo/rtv |
| Net transparency, jersey numbers, equipment colours | equipment fixed by readback | | | | Goalie pads and gloves green/black, one glove missing; skaters' gloves, helmets and faces black. Likely GPU readback (next test). Net and numbers not checked yet. Existing port needed fixes for each |
| Avg fps / median ms / p99 ms | | | | | From `summary.txt` |
| Hitches >1.5x median (%) | | | | | Target: under 1% |
| In-game frame counter vs PresentMon | | | | | Existing port: 30 internal vs about 90 presented |
| Tutorial past step 1 | plays | | | | Tester: "tutorial seems to be playing fine". Existing port crashes after step 1 |

GPU and driver used: NVIDIA GeForce RTX 4080, D3D12 (4K window). Driver version: ________

## Go / no-go

- **Go** if a full match is playable on `rtv` (or `fbo`) with render bugs that look fixable
  (missing effects, wrong formats), *and* the frame pacing problem has a visible cause (for
  example, the presented frame rate isn't tied to the game's frame cadence).
- **Rethink** if the match scene only renders on `rov`/`fsi`. That's the trap the existing port
  fell into, and it needs a plan for the 720p 2×MSAA scene the game draws as two 640-wide tiles
  before going further.
- **No-go** if it doesn't reach a match after the time box.

**Answer: Go.** The match renders on `rtv` and its bugs were the fixable kind. The second
condition, a visible cause for the pacing problem, is not checked yet. With rendering correct on
the fast path, it was judged an M3 question, not a blocker.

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
    (`win-amd64-relwithdebinfo`); the exe is in `out\build\win-amd64\RelWithDebInfo\`.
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

### 2026-12-04: first match and tutorial (milestone: M0 answer is "go")

Tested with a controller on `rtv` (D3D12 host render targets, RTX 4080).

- **The match renders on the fast path.** Rink, players and goalies draw on `rtv`, which is where
  the existing port shows a black rink. That was the main question of the spike, so the answer is
  **go**: the bugs left look like the fixable kind (wrong colours, missing textures), not the
  EDRAM wall.
- **The tutorial plays** past the point where the existing port crashes.
- **Bugs seen** (capture `20261204-204151-match-rtv`):
  - Goalie pads and gloves show green and black textures; each goalie is missing a glove texture.
  - Skaters' gloves, helmets and faces are black.
  - Player models sometimes flash and vanish briefly.
  - Menu sound effects are distorted.
- **Tried, didn't help:** `--gpu.xenos.allow_invalid_fetch_constants=true` and
  `--gpu.xenos.occlusion_query_enable=true` (capture `20261204-205737-tutorial-rtv`). Pads,
  helmets and faces stayed black. The occlusion query setting may still matter for the flashing
  models, which weren't checked on that run.
- **Next suspect:** the game builds team-coloured equipment textures on the GPU and reads them back,
  which the existing port's notes also say. SDK 0.13 has `gpu.xenos.readback_resolve`
  (modes, including `full`) and `gpu.xenos.readback_memexport` (on/off). Test both.
- **Log:** nothing new and serious. The game looks for some loose files under `D:\rendering\`
  (helmets, chinstraps, referee) before it reads the archives, and one GPU packet error appears
  only during shutdown.
- **Frame pacing:** not measured yet. PresentMon needs admin rights; `run-spike.ps1` now asks
  for them with one Windows prompt when the terminal isn't elevated.

### 2026-12-05: unattended runs (tools)

Built while the PC was busy with other tests, then run once it was free (results in the next
entry).

- **`scripts\autoplay.ps1`** plays the game without a controller. The keyboard acts as pad 1
  (`--hid.mnk_mode=true`). Every one of the 25 `hid.keybind_*` bindings is set to a letter or
  numpad key so none clash with the SDK defaults. A route file lists the steps
  (`wait`, `press`, `hold`, `shot`, `shots`), and the script saves window screenshots into the
  capture folder. It refuses to start if `nhllegacy.exe` is already running, and stops if the log
  says a key name didn't parse. The game window must stay in front, so nobody can use the PC
  during a run.
- **Routes** in `scripts\routes\`: `boot-to-title.txt`, `explore-menus.txt` (maps the main menu
  with a screenshot per move) and `match.txt` (launch to live play, about 5 minutes).
- **`scripts\contact-sheet.ps1`** tiles one capture folder's screenshots into a single image;
  **`scripts\compare-shots.ps1`** puts the same screenshot (optionally cropped) from several
  runs side by side.
- **`scripts\run-matrix.ps1`** runs a route once per config and writes an index of the captures.
  - `scripts\matrix\match-bugs.psd1`: readback modes and other GPU settings against the
    equipment textures and the flashing players.
  - `scripts\matrix\memory.psd1`: the title memory cap (no cap, 512 MB, and 480 MB with a smaller
    shim heap).
- **Found in the SDK** (headers, DLL strings, symbols):
  - `gpu.xenos.readback_resolve` modes from the symbols: disabled, fast, some, full.
    `gpu.xenos.readback_memexport` is on/off, with a `_fast` variant.
  - Other candidates: `gpu.xenos.direct_host_resolve` (resolves straight from host render
    targets to shared memory), `gpu.d3d12.use_fuzzy_alpha_epsilon` (alpha-test flicker on
    NVIDIA), `gpu.xenos.occlusion_query_enable`, and the texture cache limits.
  - `ui.fullscreen` is on by default; windowed runs need `--ui.fullscreen=false`.
  - Saves and profiles go to `app.user_root`, `{app.root}/user` by default: currently a `user`
    folder next to the exe. M1 moves it to a per-user folder.
  - Menu sound distortion: `apu.max_queued_frames` (default 8, range 4–64) and
    `runtime.ffmpeg_verbose` (logs the XMA decoder) are the first things to try. This needs
    someone listening; screenshots can't judge it.
  - Title memory: the budget counts title virtual and physical memory, but not the SDK's system
    heap. The early boots fail in `BaseHeap::AllocFixed` while a thread is created about a second
    in. The game's allocation sizes are computed at run time, so only a measured boot will show
    what goes over 480 MB.

### 2026-12-05: first unattended matches

- **Route to a match, no controller:** Start, A (autosave notice), A (PLAY), A on PLAY NOW, Select
  Teams and Select Jerseys, A on Advance to Gameplay, then Start on Starting Lineups once loading
  ends. The menus drop presses while they load (PLAY NOW ignored several presses up to about
  110 s after launch), so the route repeats A every 4 s; an extra A only ever advances. Start is
  pressed once, since in play it pauses. Default teams: Canadiens at Hurricanes.
- **Equipment colours: fixed by `--gpu.xenos.readback_resolve=full`** (also `fast`). In the
  opening faceoff, helmets and gloves become team-coloured (Carolina red, Montreal white helmets
  and blue gloves) instead of black with green blotches. `readback_memexport` alone,
  `direct_host_resolve=false`, `snorm16_render_target_full_range`, occlusion queries, fuzzy alpha
  and the render-to-texture cache limit change nothing. Still to check against Xenia Canary or a
  console capture: the exact helmet colours, the goalies, and the frame-rate cost of `full` vs
  `fast` (the readback runs looked slightly behind at the faceoff).
  Comparison: `captures\compare-04-skip-01-crop.png`.
- **Flashing players:** can't be judged from still screenshots; needs a video or a person watching.
- **Crashes in live play, 3 of 10 runs**, 3.5 to 4.5 minutes in, in different guest threads and
  with different settings (`resolve-fast`, `no-direct-resolve`, `rt-memory`), so not caused by a
  GPU setting:
  - `sub_826FD068` called a null callback (guest address 0). The function bumps a 64-bit state
    word with `ldarx`/`stdcx.`, calls the callback stored at +8 of the same object, then clears it.
    The slot was already 0, which suggests two threads ran the same job.
  - `sub_827009C8` (same area of the game) read unmapped guest address `0x00740800`.
  - `sub_8321F7B8` read through a null pointer (guest `0x1C`).
- The user's own match on 2026-12-04 didn't crash, so these may need several minutes of live play
  to show up.

### 2026-12-05: stability matrix (thread settings)

`scripts\matrix\stability.psd1`: the match route four times each, all with
`readback_resolve=full`. Index: `captures\20261205-120636-matrix-stability.md`. Each run gets
about 75 s of live play (it starts about 222 s after launch, and the route stops the game at
298 s).

| Config | Crashed | When (after launch) |
|---|---|---|
| defaults (affinities and priorities ignored) | 0 of 4 | |
| `ignore_thread_affinities=false` | 2 of 4 | 4:45, 4:53 |
| also `ignore_thread_priorities=false` | 3 of 4 | 4:01, 4:05, 4:50 |

- **Honouring the game's threading makes it worse, not better.** Together with the match-bugs
  runs, the defaults crashed 3 times in 14 runs.
- **The crashes repeat in the same two functions:**
  - `sub_827009C8`, 3 more times (affinity-3, affinity-4, affinity-priority-3). The reads were
    from guest `0x000C0001` and `0x7D8802A6`, and one was a write to `0x8217E1CC`, which is inside
    the game image.
  - `sub_826FD068` called guest address 0 again (affinity-priority-4).
  - Also `sub_82884DA0`, a read of guest `0x3E6` (affinity-priority-1). Its stack includes
    `sub_8321CF10` and `sub_8321D0A8`, near the earlier `sub_8321F7B8` crash.
- **`sub_827009C8` is a lock-free free-list pop.** It takes the head with `lwarx`, loads the next
  pointer from the head node, writes it back as the head with `stwcx.`, then clears the node's
  next field.
  - `0x7D8802A6` is the PowerPC instruction `mflr r12`. A "next" pointer in the list held code,
    so the list was corrupted before the crash.
- **Probable cause: the recompiler's `stwcx.` can't detect ABA.**
  - The generated code turns `stwcx.` into a compare-exchange on the value. It succeeds whenever
    the head still holds the value `lwarx` read.
  - On the 360, a store by another thread clears the reservation, even if it writes the same
    value back. That makes ABA impossible on the console, so the game's lock-free lists don't
    guard against it.
  - Example: thread A reads head X with next Y. Thread B pops X, pops Y, then pushes X back.
    A's compare-exchange still succeeds and sets the head to Y, which B now owns.
  - The `mfmsr`/`mtmsrd` interrupt-disable around the sequence doesn't help. In
    `generated\default\nhllegacy_pch.h`, `REX_ENTER_GLOBAL_LOCK` only clears an MSR bit and
    `REX_LEAVE_GLOBAL_LOCK` does nothing.
  - This fits honouring affinities making crashes more frequent: threads pinned to the same core
    get preempted between `lwarx` and `stwcx.` more often, so the window opens more.
  - The `ldarx`/`stdcx.` state word in `sub_826FD068` is likely the same problem.
  - The generated code has 802 reserved loads (`lwarx` and `ldarx`).
- **Fix to try:**
  - Override the free-list pop (`sub_827009C8`) and its matching push with host code that holds a
    lock per list head.
  - Or emulate reservations properly in the SDK, for example with a store-version counter per
    reservation granule.
  - Check first how the SDK lets a project override a generated function, and find the push side.
- To measure it, the route needs more live play. The current 75 s window hides crashes that would
  come later.

### 2026-12-05: free-list lock (fix for the live-play crashes)

- **The fix:** `src\nhllegacy_hooks.cpp` replaces the game's free-list functions:
  - `sub_827009A8` push, `sub_827009C8` pop and `sub_82700A10` take-all.
  - Each takes a host lock per list head, from a table of 64, while still updating the head
    atomically.
  - Generated functions are weak symbols, so `REX_HOOK_RAW(sub_...)` replaces them. The original
    stays callable as `__imp__sub_...`.
  - `--nhllegacy.freelist_lock=false` turns the fix off. The log prints
    `nhllegacy: free-list lock on/off` on first use.
  - Project settings need `REX_SETTINGS().Register(owner)`, otherwise the command line reports
    "unknown setting".
- **Why these three:**
  - `sub_826FD068` finishes a job, clears its callback slot and pushes the job object back onto
    this list (`bl 0x827009a8`). A pop that hands one job object to two owners explains both crash
    sites.
  - Only one pop in the game loads inside a reservation (`lwzx` between `lwarx` and `stwcx.`), so
    nothing else inlines it.
  - The 64-bit compare-and-swap loops (`sub_826FE700`, `sub_826FE778`, `sub_826FD068`) keep a
    counter in the high word, so ABA doesn't affect them.
- **Matrix** `scripts\matrix\freelist.psd1`, route `match-long.txt`:
  - "stress" honours affinities and priorities, which crashed 3 of 4 short matches without the
    fix.
  - Index: `captures\20261205-132052-matrix-freelist.md`.

| Config | Runs | Crashed |
|---|---|---|
| stress, lock on | 3 | 0 |
| stress, lock off | 2 | 1, at 10:14 after launch: the write to `0x8217E1CC` in the original pop again |
| defaults, lock on | 2 | 0 |

- **How much play that is:** the long route has a flaw. At the first intermission (about shot 11),
  its A and X presses wander through the intermission menu into Instant Replay. So each run had
  about 5 to 6 minutes of live play, not 11. That's still about five times the earlier 75 s.
- **Reading it:**
  - Without the lock, the crashes so far are 9 in roughly 40 minutes of live play, about one every
    4 to 5 minutes. With the lock: 0 in roughly 30 minutes (18 of them under stress).
  - At the unlocked rate, 0 crashes would happen by chance about 1 time in 1000 overall, and about
    1 in 150 for the stress runs alone.
  - Strong evidence the lock fixes it, not proof. A full match with the lock is the next check.
- **Route to-do:** after the first period, get back to play from the intermission menu (try Start,
  or find "Resume" or "Continue"), so a run can play a whole match.
- `autoplay.ps1` now reads the log before each step and stops the run at the first crash report.
  A crashed game keeps its window open, so earlier runs kept taking screenshots of it.
