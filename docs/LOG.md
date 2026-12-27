# Development log

Newest last. The M0 spike's log, from setup through the free-list fix, is in [SPIKE.md](SPIKE.md).

## 2026-12-05: M1 starts

The spike closed with a Go. The work now follows M1 (Playable) in [ROADMAP.md](../ROADMAP.md).

- **The game runs with no flags.** `NhllegacyApp::OnConfigure` (`src\main.cpp`) calls
  `nhllegacy::ConfigureSettings` (`src\nhllegacy_settings.cpp`). That registers the project's
  `--nhllegacy.*` settings and sets title-layer defaults:
  - `runtime.title_memory_mb=0`, because the SDK's 480 MiB budget hangs the game at boot.
  - `gpu.xenos.readback_resolve=full`, the equipment colours fix.
  - `gpu.d3d12.render_target_path=rtv`.

  The player's config file, the environment and the command line still override these. Checked:
  a boot with only `--game_data_root` and window options reaches the title screen, and the log
  shows `free-list lock on`. The readback default was then used in the five full games below.
- **Settings:** the SDK only knows a project setting once its owner is registered with
  `SettingsRegistry::Register`. Its docs say to do that in `OnConfigure`, which runs before the
  config file, environment and command line apply.
- **Scripts:**
  - `run-spike.ps1` is now `run-session.ps1`. Its `-RtPath default` uses the game's default.
  - `autoplay.ps1` and `run-matrix.ps1` no longer pass the memory and render-path flags unless
    asked (`-TitleMemoryMb`, `-RtPath`).

### Open for M1

- **Flashing players:** needs a video or a person watching, then a cause.
- **Checks still to do:** net transparency, jersey numbers, goalie pads, and helmet colours
  against Xenia Canary screenshots.
- **Saves:** they still go next to the exe (`app.user_root` defaults to `{app.root}/user`). Move
  them to `%APPDATA%\NHLLegacyRecomp`.
- **Frame-rate cost** of `readback_resolve=full` against `fast`, measured with PresentMon.
- **Other atomics:** the game has 802 `lwarx`/`ldarx` sites. Only one free-list pop was ABA-prone
  by its pattern, but the same class of bug could hide in other lock-free code. If new crashes
  appear in live play, check there first.

## 2026-12-05: five full games, no crash

- **Route:** `scripts/routes/match-full.txt` follows `match.txt` into play, then presses only A
  every 5 s. The AI plays both teams. A resumes each intermission because the intermission menu's
  cursor starts on RESUME GAME (stick input had drifted it into Instant Replay).
- **Result:** `scripts/matrix/full-game.psd1` ran five games back to back on the defaults (no flags
  but `--game_data_root`). All five reached the final whistle and the end-of-game summary, with no
  crash report and no `Call to invalid` in any log. Scores (MTL-CAR): 0-1, 0-5, 0-2, 0-2, 0-3.
  Index: `captures/20261205-155541-matrix-full-game.md` (game 5 is missing from it because the
  matrix was stopped during its post-game screens, after its game had ended).
  With full-game-1 earlier that day, six full games without a crash.
- **Post-game screens:** not a hang, as first thought. After the game the menu starts on REMATCH;
  A opens "Rematch Game?" with the cursor on No, and A on No closes it again, back to the menu on
  REMATCH. The route's trailing A presses toggled between the two for the rest of the run.
  Up and down move the dialog's cursor; B, X, Y and Start do nothing there.

### Open

- **Route end:** the game's length varies (it ended between the route's 34th and 38th A cycles),
  so the route can't count presses to the end. It needs a step that waits for a screen, or a
  fixed exit (cursor down to EXIT, then A) checked from both the menu and the dialog.

## 2026-12-05: saves in a per-user folder

- **Where:** `app.user_root` now defaults (title layer, `src/nhllegacy_settings.cpp`) to
  `%APPDATA%\NHLLegacyRecomp` on Windows (the SDK's `GetUserConfigFolder`), Application Support
  on macOS, and `~/.local/share/NHLLegacyRecomp` (XDG data home) elsewhere. The player's config
  file and command line still override it.
- **Shader cache:** `app.cache_root` is `{app.root}/cache`, next to the exe. Caches are per
  machine and rebuildable, so they stay out of the roaming profile.
- **Old saves:** on the first run, if the per-user folder doesn't exist yet, the contents of
  `<exe>/user` are copied there (and `<exe>/user/cache` to `<exe>/cache`). The old folder is
  left as it was and can be deleted by hand.
- **Checked:** a boot logged the copy and wrote the shader cache to `<exe>/cache`. Then, with
  `<exe>/user` renamed away, a run to the PLAY menu loaded the profile and autosaved
  BUILDYOURAI into `%APPDATA%\NHLLegacyRecomp`; no `<exe>/user` was created.
  (The `no mount covers 'cache:'` errors in the log were there before this change.)

## 2026-12-05: controller session, render checks

A tester played Play Now with a controller on the defaults (capture
`captures/20261205-183846-flash-controller`).

- **Flashing players:** none seen. The spike saw them in `20261204-204151-match-rtv`, before
  `readback_resolve=full` and the free-list lock. Whether one of those fixed it isn't known; if
  it comes back, the record step below can catch it on video.
- **Looks right:** the net is a see-through mesh, jersey numbers show and are correct, goalie
  pads and gloves are correct, and helmet colours are correct.
- **Still to do:** a side-by-side with Xenia Canary screenshots of the same scenes (M1's
  done-when). This was a by-eye check.
- **Log:** no crash, clean exit. On closing the window, a guest thread was still running after
  2 s and the GPU logged `indirect buffer failed to execute a packet` twice. This happens only on
  shutdown (scripted runs are killed, so they never get there). Minor; look at it if quitting ever
  hangs or crashes.
- **Tooling:** `autoplay.ps1` has a `record <name> <secs> [fps]` step that records the window with
  ffmpeg's `ddagrab` while later steps run. Its first run failed on the space in the capture
  path (fixed); it hasn't produced a video yet.

## 2026-12-05: M1 closed

- **Xenia Canary reference:** a tester played Play Now (MTL at CAR) in Canary while
  `scripts/capture-window.ps1` screenshotted its window every 3 s
  (`captures/20261205-185003-canary-reference`). Side-by-sides in
  `captures/20261205-canary-vs-recomp`:
  - Faceoff close-up and goalie close-up: Canary draws helmets, gloves and goalie pads black;
    the recomp draws them in team colours. Canary's config has `readback_resolve = "none"` by
    default, the same readback the recomp turned on, so Canary isn't a reference for equipment.
  - Net: a see-through mesh in both. One recomp shot has the green goal-judge light lit behind
    the net; that shot is at a stoppage (no scoreboard), and the light is off in live play.
- **Vulkan `fbo`** (`--gpu.driver=vulkan --gpu.vulkan.render_target_path=fbo`, first try,
  `captures/20261205-185616-vulkan-fbo2`): menus, lineups and the match all render, no crash.
  Bug: the ice is flat white, with no arena-light reflections and no player shadows (see
  `6-rtv-vs-fbo.png`). Equipment colours and the net are fine. Nothing Vulkan-specific in the log
  (the invalid texture fetch constant warnings appear on `rtv` too). Moved to M2.
- **`record` step works:** 40 s of live play, 1280x720, 2400 frames at 60 fps
  (`06-play.mp4` in the Vulkan capture).
- **Passing `-Extra` with more than one flag:** `pwsh -File` joins the array into one argument.
  Use `pwsh -Command "& ./scripts/autoplay.ps1 ... -Extra 'a','b'"`.
- **M1 done:** five full games on `rtv` with no crash, render checks passed by a tester and
  against Canary, saves in a per-user folder.

## 2026-12-05: M2 started, video triage

- **Branch:** `m2-correct`.
- **EA Sports intro is clean.** A boot recorded at 30 fps (`captures/20261205-191255-m2-intro-video5`,
  `boot.mp4`) shows the legal screen, the EA Sports intro (about 43–48 s), then the title. Checked
  at 10 fps, and every frame around the biggest frame-to-frame jumps (ffmpeg scene scores) at
  full rate: all the jumps are the video's own camera cuts, with no block corruption. The existing
  port's intro is corrupt, so either SDK 0.13's recompiler no longer has the bug or it shows up
  only in other videos.
- **The game's videos:** 40 EA VP6 streams (`MVhd` chunks, audio as `SCxl` chunks, some with a
  separate `ALhd` alpha stream), found by scanning the archives:
  - `cacheboot.big`: the EA Sports intro, 1280x720, 365 frames.
  - `cachemovie.big` (`fe/movies/ntsc`, `rendering/transition`): `transition_eas.vp6`,
    `transition_replayout.vp6`, `replaywipe.vp6`, `matchupintronhl_marker.vp6`;
    1280x720 and 1024x512, 27–259 frames, with alpha.
  - `nocache.big`: 30 clips of 1024x512, mostly 300 frames (probably the arena and
    scoreboard videos), plus long ones: 1280x720, 896x496 and 384x192, 1646–2493 frames.
  ffmpeg's `vp6` decoder reads the streams (pulled out with a scratch script, not committed),
  so it can be the reference: hash every frame the game decodes and compare with ffmpeg's.
- **`autoplay.ps1` record fix:** in three runs the game window was moved 10–20 s after it opened
  (to a different place each time; not the game's code), and the recording kept the old region,
  so most of the video showed other windows. Autoplay now pins the window where it opened (moves
  it back during waits and logs it), the record step logs its region, and shots warn if the
  window has moved since a recording started.

### Next

- VP6: find the game's decoder output and dump per-frame hashes, then play through the
  transitions, a matchup intro and the arena clips.
- Fonts: the 50-cold-launch script (about an hour, and the game needs the screen).

## 2026-12-05: VP6 frame checks against ffmpeg

- **Two players.** Player A (open `sub_8278AD30`, close `sub_8278AE10`) plays everything seen so
  far. Its decoder hands each finished frame to `sub_8278AE90(frame number, frame, width,
  height)`, as On2's bordered YV12 (48-pixel border, chroma 24), stored bottom-up. Player B
  (`sub_8278B730` open, `sub_8278BB48` per chunk) has a decoder with scalar C IDCTs
  (`sub_82899350`, `sub_82898660`, picked from a 65-entry table by coefficient count in
  `sub_827CA538`, On2's function-table setup). It didn't run in the boot or in a match.
- **Not bit-exact with ffmpeg, by design.** Player A's decoder does its IDCT in VMX floats
  (`sub_827C2848`: int to float, `vmulfp`, truncate, `vsraw`), because VMX has no 32-bit integer
  multiply. Products above 2^24 round, so frames differ from ffmpeg's integer IDCT by 1-3 on a
  small share of pixels, keyframes included. The recompiled float ops match VMX here:
  `vcfpsxws` truncates (SDK `ConvertSaturate`), and SSE multiplies round like `vmulfp`. The
  recompiler emits `vmaddfp` as multiply then add (two roundings, where VMX rounds once), but in
  this decoder it is only used by the bilinear motion filter on bytes times small fractions, which
  are exact either way. Worth remembering if another VMX path shows +/-1 errors.
- **Tools.** `--nhllegacy.vp6_dump_dir=<dir>` (`src/nhllegacy_vp6.cpp`) writes each movie as
  `aNNN-WxH.y4m` (frame numbers in `FRAME Xn=` headers). `scripts/vp6-check.py <dir>` pulls the
  40 streams out of the archives once (into `out/vp6-streams`), finds each dump's stream by its
  first frame, decodes it with ffmpeg and fails any frame with an 8x8 luma (4x4 chroma) block
  off by more than 8. A planted 16x16 garbage block in one frame is caught.
  `scripts/routes/match-videos.txt` goes to puck drop without skipping the pre-game show.
- **Results** (`out/vp6-dumps/match2/report.md`; boot plus `match-videos.txt`, MTL home):

  | Stream | What | Frames | Max diff | Worst Y PSNR |
  |---|---|---|---|---|
  | `cacheboot-141a630` | EA Sports intro, 1280x720 | 365 of 365 | 4 | 64.9 dB |
  | `cachemovie-6a0` | transition, 1280x720 | 259 of 259 | 5 | 61.4 dB |
  | `cachemovie-87f940` | wipe with alpha, 1024x512 | 50 of 50 | 2 | 71.0 dB |
  | `cachemovie-99bf10` | wipe with alpha, 1024x512 (match.txt run) | 27 of 27 | 2 | 73.0 dB |
  | `nocache-6300ae20` | Centre Bell scoreboard clip, played 4 times, cut short each time | 196-288 of 300 | 3 | 68.6 dB |

  No bad blocks anywhere. The corrupt videos of the existing port don't happen on SDK 0.13.
- **Seen on the way:** when the game cuts a movie short, player A can deliver one more frame after
  the close; it's a correct frame (the dump starts mid-stream, which the checker handles). In
  some screenshots of the run the Claude app window was on top of the game; frame dumps read
  guest memory and aren't affected, but screenshots are.

### Still open for VP6

- The other 29 arena clips (one per arena, presumably) and the long videos (1280x720, 896x496,
  384x192; 1646-2493 frames): find the modes that play them.
- Alpha planes (`AL0K`/`AL0F`) aren't in the dumps; find where player A decodes them.
- Player B: find what plays through it.

## 2026-12-05: Font check for cold launches

The existing port draws random glyph garbage in the menus on some launches. M2 asks for 50 cold
launches with no bad menu.

- **Route** `scripts/routes/fonts.txt`: language select, title, autosave notice, main menu and
  PLAY menu, two screenshots of each 1 s apart. About 95 s per launch; `scripts/matrix/fonts.psd1`
  repeats it 50 times on the defaults.
- **Check** `scripts/font-check.py <matrix index .md>`: no hand-made reference. The reference is
  the per-pixel median of all launches. What changes between a launch's two shots is animation:
  blocks that move in at least 10% of launches are masked for all, and each launch also skips its
  own moving blocks. A launch fails a screen if an unmasked 8x8 block is off by more than 12 in
  both shots. Bad glyphs come from the font texture and stay for the whole launch, so they show in
  both shots and aren't masked. Output: `report.md`, reference and mask images, and a
  reference | launch | diff sheet per failure.
- **Seen while tuning:** the main menu's left column sometimes cycles to a news panel (injuries,
  standings); a union-of-motion mask then hid the whole menu, hence the 10% vote. The featured
  match on the main and PLAY menus changes between days (MTL-CAR this morning, BOS-MTL tonight).
  Something still moves the game window at about 17 s and 92 s into every launch; autoplay
  moves it back.
- **Trial** (3 launches, `captures/20261205-200234-matrix-fonts.md`): all clean, worst unmasked
  block 6.7, at most 9% of a screen masked (the title's PRESS START, the scrolling description
  and EATRAX ticker). A planted fault (the glyphs of QUICK MODES scrambled in one launch's PLAY
  menu) fails that launch with 22 blocks, worst 54.

### Next

- The 50-launch run (about 90 minutes; the game needs the screen), then font-check. It can now
  run in the background: see the next entry.

## 2026-12-07: Runs without the screen

Every scripted run used to take over the PC: `autoplay.ps1` typed keys into the focused window
and screenshotted the desktop. `autoplay.ps1 -Background` (and `run-matrix.ps1 -Background`)
now has the game run the route itself (`src/nhllegacy_autoplay.cpp`):

- **Pad:** an input driver named `autoplay` in a module the app registers itself
  (`OnRegisterModules`), selected with `--hid.drivers=autoplay`. A driver's pad reaches the title
  without window focus (only the keyboard-as-pad mode needs focus). The route sets its state.
- **Shots:** the app defines `__imp__VdSwap`, which the game calls instead of the SDK's (a
  consumer's definition of a kernel entry wins at link time), keeps the fetch constant from r4,
  and calls the SDK's VdSwap from `rex::kernel::GetExports(kXboxkrnl)`. A shot reads the
  frontbuffer from guest memory, where the GPU writes resolves back (readback_resolve=full, the
  default). The fetch constant's address is virtual, not physical: `FCF31000`, 1280x720
  `k_8_8_8_8`, tiled, no endian swap, swizzle BGR1. Shots are copied until two copies 5 ms apart
  match; every shot so far matched at once.
- **Route:** `--nhllegacy.autoplay_dir=<capture dir>` runs `steps.txt` from the title launch:
  the same steps as autoplay (wait, press, hold, shot, shots; not record). The game writes
  `steps.log` ("done" or "failed: ..." last) and `.bmp` shots, which autoplay turns into `.png`.
  The window is minimized 0.5 s after it opens (`SW_SHOWMINNOACTIVE`), and the sound is muted
  (`--apu.mute=true`).
- **Checks:** the fonts route, background, five times (a test, a 16-shot PLAY menu run, and 3
  launches through `run-matrix`): every press landed and every screen matched the window runs.
  Timing is the same minimized (title at 65 s, route done at 99 s). Against a window shot of the
  language screen the mean difference is 3.7 (the presenter's gamma), so don't mix the two kinds
  of shot in one comparison.
- **Font check, alternate states:** the PLAY menu's description opens on page 1/2 in some launches
  and 2/2 in others, and stays there (a shot every second for 16 s showed no change). The 3
  window-shot launches all had 2/2; one of the 3 background launches had 1/2 and failed (8
  blocks, worst 78). `font-check.py` now excuses blocks that another launch shows too, and lists
  them as alternate states with an `ALT` sheet; garbage glyphs are random and won't repeat. The 3
  background launches plus the test launch: 4 of 4 clean. The planted fault (QUICK MODES
  scrambled) still fails: 36 blocks, worst 58.
- **Not checked:** whether the window takes keyboard focus in the half second before it
  minimizes.

## 2026-12-07: 50 cold launches, no bad glyph

- **Run:** `run-matrix.ps1 -Matrix scripts\matrix\fonts.psd1 -Background`, 21:36 to 23:00, with
  the PC in use. Indexes `captures/20261207-213649-matrix-fonts.md` (launches 15 to 18 failed to
  start, see below) and `captures/20261207-230017-matrix-fonts.md` (those four again).
- **Result** (`captures/20261207-230741-font-check/report.md`): 50 of 50 launches clean.

  | Screen | Masked as animation | Worst unmasked block |
  |---|---|---|
  | Language select | 0% | 0.0 |
  | Title | 3% | 1.8 |
  | Autosave notice | 3% | 0.0 |
  | Main menu | 7% | 6.0 |
  | PLAY menu | 12% | 2.6 |

  The masks cover only moving parts (description text, ticker, the animated shield and banner,
  PRESS START), never menu items. 15 launches opened the PLAY menu description on page 1/2 (the
  rest on 2/2), reported as alternate states. The existing port's random glyphs don't show on
  SDK 0.13, like its VP6 corruption; there was no race to find.
- **Killed game lingering:** launch 14's game took over 20 s to exit after autoplay killed it,
  so launches 15 to 18 (started 5 s apart) found it still running and refused to start.
  `autoplay.ps1` now waits for a killed game to exit (and logs how long it took: 0.1 to 0.2 s in
  every run since), and waits up to a minute for a lingering copy before refusing.

### Next

- M2: the rest of VP6 (other arena clips, long videos, alpha planes, player B), Vulkan `fbo` ice,
  audio, all offline modes, test suite.

## 2026-12-08: Smoke tests

M2 asks for scripted boot and match smoke tests, with screenshots compared against reference
images, run on every change. `scripts/smoke.ps1` runs them in the background
(`autoplay.ps1 -Background`), so the PC stays usable; about 7 minutes in all.

- **Tests** (`tests/smoke.json`):
  - `boot`: the fonts route to the PLAY menu, two shots of each of five screens, compared in
    8x8 blocks (limit 12, as in font-check).
  - `match`: `scripts/routes/smoke-match.txt`, Play Now to live play: the lineups screen and
    8 shots of play 3 s apart, compared loosely (16x9 cells, each within the colour range of the
    reference runs plus 12; fail if over 10% are out in every shot of the series). Also fails a
    blank picture (luma spread under half the reference's) or a frozen game (no change between
    shots).
  - Either test also fails if the route doesn't finish, the game crashes or exits.
- **References** are local, in `tests/reference/<test>/` (game imagery, ignored by git):
  `smoke.ps1 -Reference` runs a test 3 times and `shot-check.py build` makes the median, the
  masks and the cell ranges. Boot's came from the 53 background launches of 2026-12-07; match's
  from 3 new runs. Rebuild them after a change that is meant to alter a screen.
- **What's masked** (exact shots): blocks that animate within a run in at least 10% of the
  runs, blocks where at least 10% of the runs differ from the median (the PLAY menu description
  opening on page 1/2 or 2/2), and hand-set rectangles in `smoke.json` for what changes between
  days: the featured match box on the main and PLAY menus. A run's own moving blocks are
  excused only where some reference run moved too (the EATRAX ticker cycled in one launch), so a
  flickering glitch in a still part still fails. Check `*-mask.png`: no menu item is masked.
- **Things that vary and broke the first tries:**
  - Play Now's teams are the day's featured match (MTL at CAR on 2026-12-05, BOS at MTL now), so
    the lineups screen is a loose shot. A 2026-12-05 lineups screen still passes (6% of cells
    out).
  - Stoppages: a whistle or penalty cuts live play to replays, close-ups and a wipe. In one
    test run a penalty filled a whole 12 s series and it failed (11% of cells out). Live play is
    now one 24 s series that passes if any shot looks like play, and building a reference drops
    shots unlike most of the others (17 of 24 kept: two of the three reference runs had a
    stoppage).
- **Planted faults** all fail: a menu item scrambled (the same in both shots: 27 blocks, worst
  60; different in each: 29 blocks), a black autosave screen, a blank lineups screen (76% of
  cells out, flat), the rink drawn black (84% out), a frozen game.
- **Result:** `captures/20261207-235441-smoke.md`, both pass. Boot's worst unmasked block is 1.8;
  match 0% of cells out.

## 2026-12-08: The white frame at a stoppage

One smoke-test run caught a solid white frame at a penalty (`captures/20261207-233621-smoke-match`,
`3-play-03.png`): about 235 everywhere, with the scene underneath just visible (820 pixels off
by 1-2, tracing the scoreboard and the rink markings). So it's a white layer over a drawn scene,
not a blank render target.

- **The movies flash to white.** All four `cachemovie.big` transitions have white frames in
  ffmpeg's decode (luma 255): the alpha wipes end on them (`87f940` frames 42-49, `99bf10`
  frames 18-26) and the 1280x720 transition `6a0` has some near its start.
- **Alpha planes decoded:** the wipes' `ALhd`/`AL0K`/`AL0F` chunks are a VP6 stream of their own;
  renamed to `MVhd`/`MV0K`/`MV0F` (scratch script), ffmpeg decodes them. At the white frames both
  wipes are colour 255 and alpha 255 (min 249): the movie asks for opaque pure white.
- **Two paths, two ranges.** The EA intro on screen is shot = 1.04 x movie luma - 1.5 (full
  range), and in the pre-game skips the transition `6a0` lands at exactly its own levels in
  frontbuffer shots (flat 64 as 64, flat 255 as 255; `captures/20261208-000413-wipe-recomp`
  s0-14, s0-15). The alpha wipe's 255 shows as 235 = 16 + 219 x 255/255: that draw path squeezes
  video into TV range (16-235).
- **Canary can't settle it by screen capture** (tester session with a controller, whole screen
  recorded at 60 fps, 2026-12-08). Canary's main transition goes black, one in-between frame,
  then white at 255, and every flat white it showed was 255. But its window is brighter than the
  recomp's frontbuffer: Canary = 1.05 x frontbuffer + 13, fitted on the lineups screen
  (correlation 0.90), so a frontbuffer 235 would show as about 261 and clip to 255, the same as
  255. And no stoppage happened, so the replay wipe never played. Canary is also broken in ways
  the recomp isn't (black helmets, gloves and pads with readback off; the goalie stick glitches).
- **Open, parked:** whether the alpha wipe's TV-range squeeze is the game's own shader or a recomp
  bug. Invisible on a 1-2 frame flash (it would also lift the wipe's blacks to 16). Settling it
  needs guest-side values from both: a RenderDoc capture of the wipe draw in the recomp (its
  pixel shader and constants), or Canary's frontbuffer rather than its window.
- **Canary by script** needs `--hid=winkey --keyboard_mode=1` (its keyboard pad is off by
  default) and a signed-in profile (with none it stops at its own Sign In dialog, which pad keys
  don't reach).

## 2026-12-09/10: Every VP6 movie, and a loading-screen crash

### The movies, by name

- **49 movies, not 39.** The archives are EA `EB` v3 (big-endian: file count at +4, offset shift
  at +10, name table offset/size at +12/+16, name length at +20; 16-byte entries from 0x30:
  offset >> shift, 0, size, hash; names in entry order). `vp6-check.py` now copies each movie out
  by its table entry and names it (`nocache-6300ae20-environment_15_half.vp6`). The old scan for
  `MVhd` chunks ran a movie into the next when the first had no audio end chunk, so 10 movies
  could never be matched. Three pairs are byte-identical (attract eng/fre, sizzle eng/fre,
  rivalryintro = scenariodemo).
- **Names for the 2026-12-05 table:** `6a0` is `matchupintronhl_marker`, `87f940`
  `transition_eas`, `99bf10` `transition_replayout`; `71d7d0` is `replaywipe` (unchecked).
- **What plays what** (from the decrypted image and the UI scripts):
  - The game image, read out of a running game's guest memory (the XEX is encrypted and LZX
    compressed, and the SDK has no unpacker): `rendering/movies/environment_%i_%s.vp6`,
    `fe/movies/ntsc/attract_eng.vp6` (CBootflow), the two transitions.
  - The UI is EA APT data in `BIGF` containers, RefPack compressed (`10 FB`). The main menu
    auto-plays `attract` through the ad manager when the global setting
    `MAIN_MENU_SHOW_ATTRACT_VIDEO` is set (uicontrolhandlers); a long-used profile never plays it
    (4 minutes idle at the title: nothing). New Features is a main menu item
    (`NewFeaturesMoviePlayer`, `/newFeatures.vp6`). `sizzle`, `rivalryintro` and `scenariodemo`
    aren't named anywhere offline; the scenario screen asks the ad manager (online) for its video.
  - Arena clips: `sub_83625348(player, message)`, message halfword `0x8000 | id << 1 | half`.
    The id is the home team's: 0-4 Anaheim to Carolina, 10 Detroit, 11 Edmonton, 15 Montreal,
    16 Nashville; past Philadelphia it isn't plain alphabetical order (Pittsburgh 23, San Jose
    25), and 31 is a team's. No team played 5, 8, 9, 19, 21, 22, 24, 26, 32 or 514, or a `_full`.
- **Movies the game never reaches offline** are played in place of the boot logo:
  `sub_8277B600(manager, request)` is the one entry for every movie (the pre-game and replays
  through `sub_83678578`, the front end and boot through `sub_825B3278`), the path is at
  request +0, and `sub_82777A00` copies it before the call returns. `--nhllegacy.vp6_replace=
  <text>=<path>` (test only) swaps the first path containing `<text>`; `scripts/vp6-replace.ps1`
  runs one launch per movie with `EAlogo=<path>`. Real paths: `fe/movies/ntsc/<name>.vp6` for
  the front end ones (`fe/movies/ntsc/EAlogo.vp6`, `replayWipe.vp6`), `rendering/transition/`
  and `rendering/movies/` for the in-game ones.
- **First launch on an empty profile** (`firstrun.txt`, `--app.user_root=<empty dir>`):
  language, title, an autosave notice, then a welcome questionnaire (what kind of player,
  gameplay style, controls, favourite team, interactive tutorial yes/no) before the main menu.
  The attract video didn't play there either. The main menu has no New Features item
  (`isNewFeaturesMenuItemHidden`); CUSTOMIZE > EA SPORTS MEDIA HUB lists My Highlights, EA Sports
  Trax, Custom Music and its tutorial, no movie.

### Alpha: a third player

- Player A decodes only a movie's video chunks (its decode calls carry exactly the `MV0K`/`MV0F`
  payload sizes). The alpha chunks (`AL0K`/`AL0F`) go to a third player with the same decoder:
  **player C**, vtable just before player A's (open `sub_8278A978`, close `sub_8278AA58`,
  decode `sub_8278AB50`, frame-ready `sub_8278AAD8`, same arguments and frame layout as A's).
  It's opened for every movie with an `ALhd` chunk: 39 of the 49 (every transition, the replay
  wipe, every arena clip).
- ffmpeg skips alpha chunks. `vp6-check.py` now also writes each movie's alpha chunks alone,
  renamed `MV*`, as `<name>.alpha.vp6`, which ffmpeg decodes as a plain VP6 movie; player C's
  dumps (`c<n>-<w>x<h>.y4m`) match those. The alpha is the Y plane: the game leaves the alpha
  buffer's U and V as they were (ffmpeg's are flat 128), so only Y is compared.
- The alphas are real masks (0-255; mean 90-185), except `replaywipe` and
  `environment_1_half`, which are solid 255. `transition_replayin`: Y within 1 on all 45
  frames.
- **Alpha sweep** (`scripts/vp6-replace.ps1`, one launch per movie with `ealogo` replaced,
  `out/vp6-dumps/alpha-20261210/summary.md`): the other 38 movies with alpha, each played to the
  end: 35 arena clips, `transition_eas`, `transition_replayout`, `replaywipe`. Every video (A)
  and alpha (C) dump matches its own stream on every frame: alpha max 1-5, no bad block. With
  `transition_replayin`, all 39 alpha planes pass.
- Player B: 69 dump runs on 2026-12-09/10, every movie played, and it never opened.

### The arena sweep

- `scripts/vp6-arenas.ps1`: Play Now once per home team with dumps on, `vp6-check` per launch,
  dumps deleted when they pass. Select Teams opens on the day's featured match with the pad on
  one side (home on 2026-12-09, MTL at DET; away on 2026-12-10, MTL at DET): right twice moves it
  home, down steps the home team. Menus drop presses now and then (three launches landed on the
  wrong team or left the pad in the middle), so the last clips are forced with
  `--nhllegacy.vp6_environment=<id>_<half|full>` (test only: rewrites the arena clip message).
- **Result** (`out/vp6-dumps/arenas-20261210/summary.md`): 22 arena clips checked (0-4, 6, 7,
  10-14, 16-18, 20, 23, 25, 27-29, 31; not 15: that launch landed on another team), each
  played 4-7 times, plus both intros in every launch. Every
  movie passes: max difference 3-5, no bad block.
- **Forced clips** (`out/vp6-dumps/envs-20261210/summary.md`): 5, 8, 9, 19, 21, 22, 24, 26,
  32, 514 (half) and 0-2 (full), 4-7 plays each: all pass. `1_full` and `2_full` first failed
  because the checker picked the stream by the first frame alone, and the `_full` clips share
  their first two frames exactly (`1_full` matched `0_full`). It now matches on the first 30
  frames. A dump that's closed before its first frame (one `2_full` play) is reported as empty
  and skipped.

### Every movie

| Movies | How | Result |
|---|---|---|
| ealogo, matchupintro | every launch | pass (max 4-5) |
| 35 of the 36 arena clips | Play Now, by team or forced | pass (max 2-5) |
| environment_15_half | `vp6_replace` (alpha sweep) | pass (max 3) |
| transition_eas, transition_replayout | replays in live play | pass (max 2) |
| replaywipe, transition_replayin | `vp6_replace` | pass (max 2) |
| newfeatures, sizzle eng/fre, rivalryintro, scenariodemo | `vp6_replace` | pass (max 3-5) |
| attract eng/fre | `vp6_replace`, 2493 frames | drift: one 8x8 block over the limit, see below |

- The sizzle and rivalry/scenario runs stopped at 1052 of their 1646-2493 frames (the route
  waits 75 s); every frame played matched.
- **attract** (byte-identical eng/fre): all 2493 frames played and match, except one V block
  (chroma, rows 112-119, x 320-327) in frames 2259-2467, max 9-10. From the last keyframe (2204)
  that block's error grows 1, 2, 3, 5, 6, 8 frame by frame, holds at 10 while the area stays
  still, and drops to 0-1 at 2468 when it's coded again. That's the float IDCT's rounding added
  up through 64 inter frames, not a decode fault: it has the longest keyframe gap of any movie
  here. The 8-pixel limit stays; this one is explained instead.

### A crash: A on the loading screen, MTL at NYR

- Pressing A about 5.5 s into the Play Now load, Montreal at the NY Rangers, crashes every time
  (5 of 5): with or without dumps, on the last commit's build too. The presses at 1-4 s don't.
  The same presses every 0.5 s through the whole load don't crash Detroit at home (pad on either
  side), and the sweep pressed A every 0.5 s through every other team's load: no crash.
- **Symptom 1** (4 runs): guest read of 0x38 in `sub_8366D088`, called from `sub_82E5D148`.
  `sub_83697368(owner, request, &handle)` polls an async request (vtable `822DBEC4`; status at
  +72, read through vtable +28; result at +88): status 4 stores the result in the handle and returns 1, status 6 returns 1 without
  touching it, 7 returns 2. A poller that first sees status 6 gets "done" with a null handle, and
  `sub_8366D088` reads its field 56.
- **Symptom 2** (1 run, with `--nhllegacy.load_poll_log=true`, which logs 1549 poll changes and
  shifts the timing): the game's own fatal-error path (`DbgBreakPoint` after its printf
  formatter) on a job-system worker thread (guest thread 7, last in `sub_826FED18`), on the same
  press.
- **Cause, as far as the logs go:** every crash had the same shape: one of three requests owned
  by the loading screen (`822DBEC4` requests at `BD355920/980/9E0`) reaches status 6 with no
  result (+88 = 0), and no poll ever took a result from it. Status 6 is set by vtable +16
  (`sub_83696010`, which also releases the request's job at +92), so it looks cancelled. It
  happens 5.5 s into the load **with or without presses** (same second in a no-press run); the
  press only decides whether anything then reads the null handle. The caller
  (`sub_82E5D148`) already handles 2 as a failed item: state -1, `sub_82E5CEA8`, request
  released, the same path `sub_8366D088` takes when it can't wrap a result.
- **Fix** (`--nhllegacy.load_poll_fix`, on by default): the poll hook reports "done with a null
  handle" as 2 (failed) instead of 1, with a warning. 8 of 8 runs of the crashing presses got
  through to the pre-game (the fix fired in 7 of them, 1 or 2 requests a run); a with-presses
  run and a no-press run both reach live play and look normal, and the no-press run hits the
  same case too.
- **Still open:** whether the console cancels the same requests (then it never reads the null
  handle, or reads it as failed) or the cancel is a recomp timing difference. A Canary run of
  the same presses needs the screen.

## 2026-12-10: Linux and Steam Deck moved to M7; offline modes

- **Roadmap:** there's no Linux PC or Steam Deck to test on, so the Linux build, the Deck preset
  and the Vulkan `fbo` ice moved to a last milestone, M7. M4 and M6 are Windows (D3D12) only.
- **Vulkan `fbo` ice, seen without the screen** (`captures/20261210-174005-vk-fbo-bg`, Play Now
  MTL at DET, `--gpu.driver=vulkan --gpu.vulkan.render_target_path=fbo`, background run): the
  first four live-play shots have the arena-light reflections and player shadows; the two
  faceoff shots after a stoppage are flat white. On `rtv` the reflections stay at faceoffs too
  (`captures/20261207-23*-smoke-ref-match-*`). So the bug is intermittent, and background shots
  (the guest frontbuffer) show it, so M7 can work on it without the screen. SDK 0.13.0 source,
  read-only, is cloned at `E:\Dev\rexglue-sdk-0.13-src` (the 0.10 checkout is the 3on3 port's).
- **The menus, offline** (`scripts/routes/explore-play.txt`, `explore-main.txt`; shots in
  `captures/20261210-1748*-explore-play2` and `-1753*-explore-play3`):
  - Main menu: PLAY, COMMUNITY, CUSTOMIZE; FEATURED: Hockey Ultimate Team, Live the Life,
    NHL 94 Anniversary Mode.
  - PLAY: Play Now, Hockey Ultimate Team, Quick Modes (NHL 94 Anniversary Mode, NHL Moments
    Live, Winter Classic, Training), Online (GM Connected, Online Versus Play, EA Sports Hockey
    League, Online Team Play, Online Shootout), Career (Live the Life, Be a GM Mode, Season
    Mode), Tournaments (Playoff Mode, Tournament Mode, Battle for the Cup).
  - COMMUNITY: View Player Hub, Leaderboards, Lobby, My Highlights. CUSTOMIZE: Creation Zone
    (Create Player, Create Team, Edit Player, Edit Team), Customize AI, EA Sports Media Hub,
    Favorite Team, Offer Code Entry, Profile Management, Roster Management, Save/Load/Delete,
    Settings. Create Team loads its editor.
  - Hockey Ultimate Team says "You must be signed in to Xbox Live and the EA servers in order to
    access the online features of this title", and OK returns to the main menu: a clear message,
    no hang. Online opens its own menu, and GM Connected its submenu (My Leagues, Search
    Leagues, Create New League).
- **Online and Community items, offline** (`scripts/modes.ps1 -Prefix online`, one launch per
  `scripts/routes/online-*.txt`, `captures/online-20261210.md`): every online item (GM Connected's
  My Leagues, Search Leagues and Create New League; Online Versus Play; EA Sports Hockey League;
  Online Team Play; Online Shootout) and View Player Hub, Leaderboards and Lobby show the same
  sign-in message, and OK returns to the main menu. My Highlights opens (Photos, Play Now) and
  B closes it. No hang, no crash, no warning in 11 launches: M2's "online-only menus show a
  clear message" holds as the game ships.
- **Every offline mode, first pass** (`scripts/modes.ps1`, one launch per
  `scripts/routes/mode-*.txt`, `captures/modes-20261210.md`): all ten (NHL 94, Moments Live,
  Winter Classic, Training, Live the Life, Be a GM, Season, Playoffs, Tournament, Battle for the
  Cup) open and run through their setup screens with no crash or warning. Pressing only A stops
  at each mode's own choice: NHL 94, Moments Live and Training reach their loading screen
  ("Press START"); Winter Classic and Battle for the Cup want the pad moved to a side; Season,
  Playoffs and Tournament want a team picked to control (left/right on its row, then A = Begin
  Mode); Be a GM's salary-cap question defaults to Cancel; Live the Life loops in Create Pro's
  equipment screens (its "apply?" question defaults to No). The routes now make those choices
  (second pass below).
- **Second pass** (`captures/modes-20261210-b.md`): NHL 94 reaches live play. Playoffs, Battle
  for the Cup, Moments Live and Training reach their match's loading screen, but Start came
  before "Press START" showed (loads take up to about a minute), so they stop there. Season,
  Tournament and Be a GM create a save (the name keyboard takes the A presses) and reach their
  calendar or hub. Live the Life's Create Pro is a tabbed editor (A goes into a choice, B
  applies and steps out, Start is Test On Ice) and the route ended in Test On Ice, which
  renders. Third pass under way with longer waits and the hubs' menus.
- **Winter Classic crashed once** (`captures/20261210-195123-mode-winter-classic`), in the
  menus 1.5 s after the load poll fix fired. Not a recomp fault in the usual sense: the guest
  called `DbgBreakPoint` itself, from its video allocator `sub_828A10C8` (via `sub_828A1000`,
  `sub_83069300`). That function asks the game's category heap (`sub_82E53E80`, category 30)
  and on null prints "XenonVideoAllocator memory allocation failed, size %d, type %s,
  MEMCAT_VIDEO" and "- According to the OS we have %dk available", then breaks
  (`xmem_exhausted`). A rerun went to live play at the outdoor rink and looked right, so the
  crash is intermittent.
- **The game's printf** (`sub_83076D88`) went nowhere; `--nhllegacy.game_print_log` (on) now
  copies it to the log, 5 copies per message at most. At boot the game prints its memory
  layout: 483,094,528 bytes available before it builds its heaps, 4,124,672 after. It takes
  nearly everything: VideoNL 232,783,872 (0xEF4DF000-0xFD2DF000), GlobalPP 179,306,368,
  ReplayBuf 23,068,544, AntAssetPP 16,777,088, IonPP 7,339,904, GlobalSBA 7,142,912,
  RenderAux 5,898,112 and smaller pools. So the allocation that failed was most likely inside
  the game's own video heap, not the OS's 4 MB. Next: catch the size in more Winter Classic
  runs, and see whether the cancelled load requests (status 6) are the same shortage.
- **Third pass** (`captures/modes-20261210-c.md`, no crash in 9): Battle for the Cup reaches
  live play (Stanley Cup final ice); NHL 94 again. Playoffs, Season and Tournament were still in
  the save-name keyboard (A types, B deletes, Start is Done) when the later steps ran; Training
  was one A short (Select Player); Moments Live dropped a press on Select Moment; Be a GM's
  Start shows "Start of Preseason" and then A opens GM Tracker; Live the Life's B asks "Apply
  Changes and Continue / Discard / Cancel" with Cancel selected. The seven routes are rewritten
  for these (Start at the keyboard, the extra presses, up 2 + A in Create Pro, and a map of the
  hubs' menus) but not run yet.
- **Winter Classic crash caught again** (`captures/20261210-204747-mode-winter-classic`, the
  first of three planned runs): "XenonVideoAllocator memory allocation failed, size 176425,
  type Normal, MEMCAT_VIDEO" and "- According to the OS we have 4028k available". A 172 KB
  request failing with 4 MB free at the OS means the game's own video heap (VideoNL, 232 MB)
  was full. Both crashes come at the same point (135.6 s into the route, the A press that
  starts the match load), and both are 0.75-1.5 s after the load poll fix reports the **same
  request** (BD35DF20, status 6, caller 8366D0A8) as failed. So the "cancelled" load requests
  are most likely the same shortage: a load that couldn't get memory, not a timing bug. In
  that case `load_poll_fix` only turns one symptom into a handled failure.
- **Next:** find what fills VideoNL in the recomp and not on the console (a leak, or a
  difference in how much the recomp keeps resident), starting from the game's video allocator
  (`sub_828A10C8`) and its category heap (`sub_82E53E80`); log VideoNL use over a Play Now and a
  Winter Classic load. Then run the rewritten mode routes.
- **Winter Classic's out-of-memory break found and fixed (2026-12-11): file reads were too fast.**
  `--nhllegacy.heap_log` (new, off by default) tracks the game's heaps: every allocation goes
  through `sub_827136F8` (heap object, size), with the category and name noted from
  `sub_82E53E80` (size, category, name) and `sub_828A10C8`, and frees through `sub_82714390`;
  it logs live totals, the live blocks by category and by name and caller at each 16 MB high,
  and the heap object at a failure.
  - The failing request is always the same: 176,425 bytes from the D3D runtime creating a
    resource (`sub_83069300`, attributes `24830000`, called from a job worker). Its attributes
    have no physical bit, so the "VIDEO" heap object's VideoNL allocator (`sub_828A63B8`, which
    only takes flag 0x10) refuses it and it is served from **GlobalPP** (`A33D0080-ADED0000`,
    171 MB, the game's general heap). VideoNL was never full (172-195 MB of 222 at the
    failures, with other threads still allocating).
  - At a failure GlobalPP holds 56 MB of `rendering/*.rx2` texture files (400 blocks) and the
    loader's read buffers (`824A21C4`, `824A09F4`), against 12 MB (163 blocks) at the same point
    of a load that passes: the loader had read most of the match's files before the workers
    turned them into textures. On the console a read takes real time; here it is a memory copy.
  - `--nhllegacy.read_mbps` (`NtReadFile`/`NtReadFileScatter` override, one shared budget, reads
    keep their order) tests that. Winter Classic match loads, same route: unlimited 7 of 13
    crashed (today's baseline 1/3, thread priorities and affinities honoured 1/3, earlier runs
    5/7), and the load poll fix fired in nearly all; at 30 MB/s 7/7, 60 MB/s 5/5 and 120 MB/s
    5/5 loaded to live play with **no crash and no cancelled request**. Default now 60 MB/s
    (half the highest rate tested; a match load reads about 67 MB, so it costs about a second).
    Captures: `captures/wcx-*-20261211.md`, `captures/heap-20261211-*.md`.
  - So the "cancelled" load requests (status 6) that `load_poll_fix` handles are the same
    shortage; the fix stays on as a safety net.
  - Honouring the game's thread priorities and affinities
    (`--runtime.ignore_thread_priorities=false`, `--runtime.ignore_thread_affinities=false`)
    changed nothing (1/3 crashed).
  - Route: `mode-winter-classic.txt` sometimes left the pad in the middle (Select Teams opens
    2-25 s after its A press, and presses before that are lost), so those runs never loaded.
    It now presses right every 3 s across that window; right does nothing on the venue screen.
  - Checks with the 60 MB/s default: `scripts/smoke.ps1` passes (boot, match); the MTL at NYR
    loading-screen route (`crash-mtl-at-nyr.txt`), which crashed every time without the poll
    fix, ran 3 of 3 clean with `--nhllegacy.load_poll_fix=false` and no null-handle poll
    (`captures/crash-nyr-throttle-20261211.md`).
- **Fourth pass over the seven rewritten mode routes** (`captures/modes-20261211-d.md`, with the
  60 MB/s read limit; no crash or warning in any): Training reaches Free Skate and Moments Live
  reaches live play. Tournament reaches Tournament Central; its Game Menu is Calendar, Coaching
  Options, Stats Central, EA Sports Media Hub, Customize, Quit Tournament. Be a GM reaches the Be
  a GM Hub (Montreal, September 2015); Game Menu: GM Tracker, Calendar, GM Options, Coaching
  Options, Stats Central, EA Sports Media Hub, Customize, Quit Be a GM. Playoffs and Season
  had one screen more than their routes: Begin Mode asks "Are you sure you want to advance?"
  (A = Yes), then the save list (A on "Create new ..."), then the name keyboard (Start = Done);
  with the extra A (`captures/modes-20261211-e.md`) Season reaches Season Mode Central (Game
  Menu from Calendar to Quit Season Mode). Playoffs goes hub (Play Next Game), Select Jerseys,
  Game Settings, Starting Lineups (slow to open: A on Advance) to the load; with 15 s per screen
  and a spare A it **reaches live play** (`captures/modes-20261211-h.md`, Stanley Cup Playoffs,
  Jets at Ducks). Live the Life still loops in Create Pro:
  "Apply Changes and Continue" returns to the editor; RB/LB rotate the player, up and Y do
  nothing, the tabs switch with LT/RT (Player Info, Appearance, Customization, Equipment, and
  round again), A on Equipment opens Select Stick and B leaves it without the dialog
  (`scripts/routes/explore-ltl-editor.txt`). The way out of Create Pro is still unknown.
- **Live the Life's Create Pro stalls** (2026-12-11; `scripts/routes/explore-ltl-stall.txt`
  holds the stall): after B > "Apply Changes and Continue" the editor stays on Create Player /
  Equipment with no player model, and B, A and Start do nothing for minutes. Not a hang: the game
  presents every frame (30 fps), reads only its background trickle, makes no Xam call (with
  `--log.categories.xam=debug`), and the four load requests Apply starts all finish within a
  second (`--nhllegacy.load_poll_log=true`). A non-invasive cdb attach (`cdbX64 -pv`) first
  showed the GPU in a WAIT_REG_MEM and the render thread waiting for ring space; that turned out
  to be the ordinary per-frame wait. Every swap is a blocking one: the game's D3D swap
  (`sub_827F0F38`, no front buffer) sets SCRATCH_REG1, raises an interrupt whose callback
  (`sub_827F0D88`) queues the swap for two vblanks on, and the vblank handler (`sub_827F0C58`)
  clears the word that releases the GPU. `--nhllegacy.swap_log` (off by default) logs that
  cycle; it ran normally through the whole stall. The cause is still unknown, and the route no
  longer needs the editor (below).
- **Live the Life without the editor:** the New Pro menu (Create Pro, Live the Life, Be a NHL
  Pro, Be a CHL Pro) has a Live the Life item that starts with a ready-made pro (Riley
  Reinhart, centre, Montreal): Start in the NHL, Player Bio, Season Expectations, Quick
  Settings, the save list and the name keyboard, Player Growth, the "New to Be A Pro" pages, the
  GM's Office (B only), an endorsement offer, the Likeability Summary, a billboard, a
  three-question pre-game interview and the Coach's Office (B only) lead to Be a Pro Central,
  with a preseason game that day (Ottawa at Montreal): Start opens the Game Menu on Play Next
  Game. The two pick-a-pro lists (Be a NHL Pro, Be a CHL Pro) didn't take A.
- **Playing from the career calendars:** Season, Tournament and Be a GM start a few days before
  their first game, so Play Next Game is greyed out (and up from Calendar wraps to Quit). The
  Game Menu is already open when the save's name keyboard closes. Calendar (A), right to the
  first game day, A: "Simulate up to this day / Cancel" (on Cancel: up, A); then A on the day:
  "Play Game / Sim Game / Cancel" (on Cancel: up 2, A). Be a GM shows two messages after the
  simulation (you are now the GM; the salary cap). Season (Ducks vs Sharks), Tournament (Canada
  vs Germany) and Be a GM (Senators at Canadiens) **reach live play** (`captures/modes-20261211-l.md`,
  `-n.md`).
- **Audio, measured** (`--nhllegacy.audio_log`, off by default: the SDK mix's stats every 5 s):
  one stream, its queue full (8 frames) and about 42.6 ms from submit to the device in every
  sample, menus and matches alike. Underruns (a period with nothing queued, heard as a gap) only
  in the first 5 s, while the stream opens at boot (66 and 92), then none: 0 in 87 and 69
  samples of Be a GM and Live the Life, and no refused frame. Every launch also logs "XMA: Write
  to unknown register (0601)", which the SDK notes as a harmless write around each context
  lock, and a failed open of `D:\(null)\cacheaudio.big` after `cache:\` fails (probably the
  game's optional audio cache on the hard drive's cache partition; nothing seems to miss it). Crackle, sync and levels still
  need a listener.
- **Every offline mode reaches a match** (2026-12-11, `captures/modes-20261211-final.md`, checklist
  in `docs/M2-CHECKLIST.md`). All ten mode routes ran in one background pass with
  `--nhllegacy.audio_log=true`. All finished without a crash and nine ended in play. Playoffs
  ended on its Starting Lineups screen: a dropped press put Select Jerseys at 6-a04, so Game
  Settings never got its A. Two spare As fixed it (A does nothing once the load has started),
  and the rerun reached play (`20261211-133605-mode-playoffs`). Live the Life's last shots are
  Be a Pro's bench view with play-by-play to 18:58 of the 1st: the game is under way. Audio:
  708 samples, with underruns only in each launch's first 5 s.
- **Boot smoke test failed on the main menu** (2026-12-11), 4 of 4 runs and the same every
  time; a run at 01:17 the same day had passed. The differences are menu content, not
  rendering faults:
  - A light glint on the arena rig. Its brightness over the rig was 58.4 in all 50 runs of
    12-07, 59.5 at 01:17 and 63.6 in today's runs. It is steady within a day, and the same with
    the read limit off and with the swap hooks compiled out. Not ruled out: the saves. Every
    mode route makes a new career save in `%APPDATA%\NHLLegacyRecomp` (83 files by 13:38), and
    the menu may react to them.
  - The featured text's page count, 1/2 in the reference against 1/1 now.
  - The EATRAX song title, a random track.

  These are now ignore regions in `tests/smoke.json`, and `tests/reference/boot` was rebuilt
  from the same 53 runs. Today's five boot captures pass, with their worst block at 8.4
  against a limit of 12. The menu items are still compared.
- **Create Pro's stall found and fixed** (2026-12-11; `--nhllegacy.createpro_fix`, on by
  default). "Apply Changes and Continue" calls ION_CreatePlayer's SubmitPlayer once. That saves
  the pro synchronously, and then the editor takes the pro's hockey card pictures before it
  closes. The UI (the Creation Zone helper script, `boot.big`) is told through
  `_global.OnScreenShotComplete`, and that message never came.
  - **The screenshot.** `HockeyCardScreenshotProcedure` (`sub_8363D750`) runs on the render
    thread as a per-frame state machine: a stage at +12 (2, then 8) and a step at +1472. It
    starts a stage only while the screenshot manager's ready byte (+10) is set.
  - **The messages.** The manager (`sub_8363E548`) takes its commands from the game's
    `ScreenshotMsg` channel: 0 starts a stage, 5 sets ready, 6 clears it. Each thread that
    listens gets its own copy of a message.
  - **The race.** When stage 2 finishes, the render thread posts "stage 2 done" (8/2). The Be a
    Pro handler (`sub_82AA4F88`, main thread) answers with ready (5/14) and "take stage 8"
    (0/8). The Create Player camera's handler (`sub_8336EF90`, render thread) answers any
    "stage 2-7 done" with not ready (6/14). The render thread drains its queue only after its
    vblank wait, a frame later than the main thread, so the camera's not ready arrives last and
    stage 8 waits forever.
  - **Why nothing undoes it.** The camera's own update (`sub_8336F070`), which posts ready
    when its photo is framed, never runs in Create Pro: the camera state (+304 of
    `[0x83C31EAC]`) stays 0 (idle), and only states 4-7 belong to a photo.
  - **The fix.** It drops the idle camera's not ready, so both stages finish (stage 8 in half a
    second). The editor then saves (ProgressSaveFlow), checks the name (FilterProName) and
    returns to the New Pro > Create Pro position list.
  - **Verified.** `scripts/routes/mode-create-pro.txt` creates a centre, applies, goes back to
    New Pro and follows the Live the Life route to Be a Pro Central and a preseason game
    (Ottawa at Montreal), with play-by-play in the 1st (`20261211-170123-explore-createpro-ltl`).
  - **Not settled.** Live the Life's Player Bio still shows the ready-made Riley Reinhart, and
    the Be a NHL Pro list (Pick an NHL Pro: League, Organization, Position, Overall; Y switches
    to the player list) shows real players by team. Where a created pro is played from, and
    whether the console also goes back to the position list after Apply, needs a person who
    knows the game.
  - **Tools.**
    - `--nhllegacy.createpro_log=true` logs the UI's native calls by name, every ION_CreatePlayer
      call, the picture procedure's stages, the manager's commands and the camera's messages.
    - `--nhllegacy.sample_seconds=N` (`src/nhllegacy_sampler.cpp`) samples every thread's stack
      500 times a second and logs the most frequent guest call chains every N seconds.
    - The stall route `scripts/routes/explore-ltl-stall.txt` still reproduces it with
      `--nhllegacy.createpro_fix=false`.
- **Tidy-up after Create Pro** (2026-12-11). The investigation's hooks are gone: the Create
  Player adapter's 27 methods, the UI thread's call counters, SubmitPlayer's body, the commit
  and roster calls, the Be a Pro message handler, the camera's update and ResolveBackBuffer.
  What stays, behind `--nhllegacy.createpro_log`: the UI's native calls by name,
  ION_CreatePlayer's calls, the picture stages, the manager's commands and the camera's
  messages. Unused route `explore-ltl-chain.txt` removed.
- **First test build** (2026-12-11, `scripts/package.ps1`,
  `out\package\NHLLegacyRecomp-test-20261211-3da44feb-dirty`).
  - **Contents.** The RelWithDebInfo exe and the SDK's DLLs, plus the Visual C++ 14.52 runtime
    copied beside them: the exe and every SDK DLL import VCRUNTIME140, VCRUNTIME140_1, MSVCP140
    and MSVCP140_ATOMIC_WAIT, so a PC without the redistributable couldn't start it. Also the
    licenses (the project's, ReXGlue's and its third-party components').
  - **Sizes.** 137 MB unpacked, a 45 MB zip, and a 26 MB self-extracting exe that unpacks the
    folder. The SDK ships only DLLs with import libs, so one exe with nothing beside it isn't
    possible without building the SDK statically.
  - **New in the game.**
    - Portable mode: `portable.txt` next to the exe leaves `app.user_root` at the SDK default
      (`<exe>/user`).
    - A default game location: a `game` folder with `default.xex`, or a `.iso` next to the exe
      or in `game`.
    - A startup log line naming the build (`build-id.txt`, written by the package script).
    - A launch error that says where to put the game files.
  - **Checked.** The self-extracting exe was unpacked silently (`-y -o<dir>`) and the disc
    image hard-linked beside it. Run with `scripts/autoplay.ps1 -GameExe <exe> -AutoGameRoot`, it
    found the image, booted from it (the SDK reads the .iso directly) to the title screen, the
    autosave notice and the first-run question, and kept its save, logs and shader cache in its
    own folder (`captures/20261211-175821-pkg-iso`).
  - **Share Logs.** `Share Logs.cmd` ran under Windows PowerShell 5.1 and made a zip with the
    log, the settings, the build id and a system summary (Windows, CPU, memory, GPU and driver,
    gamepads). None of the files names the Windows user or the PC.


## 2026-12-12: Frame pacing (M3)

Testers (RTX 4070 Ti and RTX 3070) reported frame pacing problems, rubber banding and generally
poor performance. Nothing could be measured from inside the game, so the first step was a
recorder.

- **`--nhllegacy.frame_log`** (`src/nhllegacy_frametime.cpp`; off in the build, on in the test
  package's `nhllegacy.toml`). Every 5 s it logs:
  - the game's frames (its blocking swap, `sub_827F0F38`);
  - the guest vblank (`sub_827F0C58`);
  - the host presents (the `IDXGISwapChain` vtable in dxgi.dll is patched for Present and
    Present1, found from a throwaway D3D12 swap chain);
  - what reached the screen: DXGI frame statistics give each displayed present's refresh, so
    the log counts how many refreshes each frame stayed up;
  - how long the render thread waited for the GPU (`sub_827EDAB0`, the ring-buffer wait);
  - CPU per thread (`GetThreadTimes`, with the SDK's thread names).

  Once a minute, and at a normal exit, it also logs a session line: periods at 60 and 30 fps,
  late frames, and the refresh histogram. `--nhllegacy.frame_csv=<file>` writes every event.
  The swap chain's description is logged once.
- **`autoplay.ps1 -Background -Visible`.** A minimized window skips its presents, so pacing needs
  the window on screen. `-Visible` sends it behind other windows instead of minimizing it. The
  route still runs inside the game.

What it showed (match.txt, RTX 4080, Ryzen 7 9800X3D, 4K 144 Hz display):
- **The game itself is steady.**
  - Live play runs at 60 fps. Goals, replays, cutscenes and the pre-game run at 30 fps, as
    the game chooses (swap interval 1 or 2), not because it can't keep up.
  - In live play no frame was over 1.5x the median; p99 was about 18 ms.
  - The guest vblank is a steady 60 Hz (p99 17.4 ms).
  - Every game frame gets exactly one present.
  - The only long frames, 80–150 ms, are at the scene change into the pre-game, with an empty
    shader cache or a full one alike. Shader compiling is already asynchronous
    (`gpu.xenos.async_shader_compilation=true`).
- **Headroom.**
  - The render thread waits for the GPU 93% of the time.
  - The game's main thread uses about 12% of a core, the SDK's GPU command thread about 30%.
  - A 2x2 resolution scale changed nothing.
  - So on this PC neither the CPU nor the GPU limits the frame rate.
- **The render thread spins a whole core.** It sat at 98–100% CPU even at 30 fps. The D3D
  runtime's GPU waits call `sub_827E2BC8` in a loop: 32 `db16cyc` no-ops, then a hang check. On
  the console that's an idle hardware thread; here it's a host core at 100%, which on a smaller
  CPU competes with the threads that do the work.
- **The display judders.**
  - The SDK presents with sync interval 1 and no tearing flag. The swap chain is flip-discard,
    3 buffers, created with ALLOW_TEARING.
  - At 144 Hz without VRR, a 60 fps frame stays up for 2 or 3 refreshes: 13.9 or 20.8 ms, about
    110 and 85 times in each 5 s. 30 fps scenes alternate between 4 and 5 refreshes.
  - That uneven motion is the most likely cause of the reported judder and rubber banding on
    144/165 Hz displays. Not checked on a tester's PC yet.

Changes:
- **`--nhllegacy.gpu_wait_sleep`** (default on). A hook on `sub_827E2BC8` backs off:
  - 50 µs of `pause`;
  - then `SwitchToThread` up to 300 µs;
  - then 250 µs sleeps on a high-resolution waitable timer.

  A gap of over 1 ms between calls starts a new wait. All seven callers are D3D GPU waits.
  Results:
  - The render thread went from 100% of a core to about 10%.
  - The whole game went from about 180% of a core to about 105%.
  - Live play stayed at 60 fps with the same p99 (`captures/20261212-085431-perf-sleep`).
- **`--nhllegacy.refresh_rate`** (default `auto`, `src/nhllegacy_display.cpp`).
  - In fullscreen, a display whose rate isn't a multiple of 60 is switched to the same
    resolution at the highest multiple of 60 below its rate. Whole rates (120) come before
    119.88. The switch happens when the title launches.
  - The change is `ChangeDisplaySettingsEx(CDS_FULLSCREEN)`: temporary. Windows restores the
    desktop mode when the process exits, even when it's killed, and `OnShutdown` restores it
    sooner.
  - `off` leaves the display alone; a number forces that rate.
  - Result at 144 → 120 Hz (`captures/20261212-090118-perf-120hz`): every 60 fps frame stayed
    up exactly 2 refreshes (16.67 ms on screen, p99 = max = 16.67 ms) and every 30 fps frame
    exactly 4. The desktop was back at 144 Hz afterwards.
- **Startup lines** for tester logs: the display settings (fullscreen, exclusive, monitor,
  vsync, frame limit, refresh_rate), the overlay keys (F4 settings, F3 debug overlay with guest
  fps and a frame-time graph), and the GPU settings that matter for speed.
- **Test package.** `nhllegacy.toml` turns `frame_log` on and documents `refresh_rate` and
  windowed mode. `README-TESTERS.txt` has a Smoothness section.
- **Smoke test.** The boot test failed on a long EATRAX song title, a random track, that ran
  past its ignore area and was still scrolling out on the Play menu. The area is wider and now
  on both shots. `shot-check.py` now applies `smoke.json`'s ignore areas at check time as well
  as when the reference is built, so widening one needs no rebuild.

Not done:
- VRR can't be detected from the app. With G-Sync/FreeSync on, `auto` still moves a 144 Hz
  display to 120 Hz, which is harmless. In a window there's no switch, so 144 Hz still judders
  without windowed VRR.
- The guest vblank isn't locked to the display. At exactly 120 Hz the 60 Hz timer drifts
  slowly against it; over a 5-minute run no frame slipped. A 59.94/119.88 Hz display (common
  on TVs) would repeat a frame about every 17 s; matching `gpu.vblank_rate` to the display's
  exact rate would fix that.
- No tester has run this yet. Their CPUs are unknown, and the logs from the next test build
  will show their frame and thread numbers.

Checks after the changes: all 11 offline-mode routes still reach their match with `gpu_wait_sleep` on
(captures/mode-20261212-092200.md). Each run used 60-93% of one core in total, against about 180%
before; 1-3% of game frames were late, nearly all at the pre-game scene change (worst about 175 ms).
Test build `NHLLegacyRecomp-test-20261212-3da44feb-dirty` was cut with `frame_log = true` and
`refresh_rate = 'auto'` in its nhllegacy.toml.

### VRR detection for refresh_rate=auto

Testers unfamiliar with PCs shouldn't have to turn the refresh switch off for G-Sync. Windows has
no call that says whether VRR is active (NVAPI and AMD's ADL each cover one vendor), so `auto`
now measures instead: the present hook (shared with the frame recorder, patched once) reads each
present's frame statistics, and for consecutive presents divides the time between them by the
refreshes between them. On a fixed-rate display that is the refresh period (6.94 ms at 144 Hz)
within 0.1 ms; with VRR a refresh lasts as long as the game's frame (16.7 or 33.3 ms). After 120
frames: 90% or more on the period → switch (on its own thread, not the presenting one); 20% or
less → VRR, left alone; in between it keeps watching up to 1800 frames, then leaves the display.
A number for refresh_rate still switches at once.

- Replayed on the saved CSVs: the 144 Hz run is 100% on the 6.94 ms period, the 120 Hz run 100%
  on 8.33 and 0% on 6.94, so the two cases don't overlap.
- Live, fullscreen on this PC (captures/20261212-105400-perf-vrrprobe): "100% of 120 frames went
  out on its fixed 6.94 ms refreshes (no VRR)", switched to 120 Hz in the first 5 s; afterwards
  every 30 fps frame stayed up 4 refreshes. Desktop back at 143.9 Hz after.
- Not seen: a display with VRR active, here or on a tester's PC. If the game misjudges one as
  fixed, the cost is a needless switch to 120 Hz, which VRR still handles.

### Overall performance: readback_resolve fast

To see the headroom rather than the 60 fps the game paces itself to, `--gpu.vblank_rate=240`
lets the game take a new frame every 4.2 ms. `scripts/routes/bench-match.txt` (Play Now, then
about 3 minutes of live play) and `scripts/bench-summary.py` (frame rate per 5 s report and a
summary of the live play) compare runs. All on this PC (RTX 4080, 9800X3D), 1280x720 window.

| Run | Live play, uncapped | Render thread waiting for the GPU | Capture |
|---|---|---|---|
| `readback_resolve=full` (the old default) | 78.8 fps, slowest 5 s 60.9 | 91% | 20261212-105816-bench-full240 |
| `readback_resolve=fast` | 127.5 fps, slowest 118.3 | 83% | 20261212-110533-bench-fast240 |
| fast, `readback_memexport=false` | 125.9 fps | 84% | 20261212-111827-bench-nomemexp |
| fast, 8 logical CPUs (`autoplay.ps1 -Cpus 8`) | 125.8 fps | 84% | 20261212-112525-bench-cpu8 |

- `full` makes the SDK wait for the GPU at every resolve the CPU reads back, so CPU and GPU take
  turns instead of overlapping. On this PC live play still had 25% headroom over 60 fps; a GPU
  half as fast (RTX 3070 class) would fall under 60, which fits the testers' reports. Blur
  (E:\Dev\blur-recomp) found the same: 7-18 fps with `full`, 30 locked with `fast`.
- `fast` reads back the previous result without waiting. Helmets, gloves and pads keep their
  team colours (smoke match passes; checked by eye on 2-play-04 of 20261212-111235-smoke-match).
  Made the title default.
- GPU 3D engine with `fast` at about 127 fps: 60-80% busy (performance counters), so about 5 ms
  of GPU per frame here.
- The game doesn't use memexport (no change with it off), and 8 CPU threads are enough: the
  SDK's GPU command thread is the busiest at 55% of a core at 126 fps.
- The SDK's other GPU defaults already favour speed (direct host resolve, submit on primary
  buffer end, bindless, tiled shared memory); the startup log now lists every GPU setting that
  isn't at the SDK default, plus all readback settings, so a tester's log shows them.

## 2026-12-12: Settings menu (M4) and a second performance sweep

**Settings menu.** `src/nhllegacy_menu.cpp` adds an overlay through the SDK's `AddOverlays`
(F1, `ui.bind.game_settings`; or Back+Start held 1 s, read with `IInputSystem::GetState`). The
SDK's own F4 overlay lists a few hundred settings by internal name; this is the short list a
player needs: Display, Graphics, Performance, Audio, Controls, Diagnostics. Each row is a list of
values, and a value may set several settings (window mode sets `ui.fullscreen` and
`ui.fullscreen_exclusive`). Writes go to the runtime layer and `ISettingsRegistry::Save` writes
the config file at once (it drops the file's comments). Rows whose setting the command line or
the environment holds show "(set at launch)"; rows whose setting doesn't exist (an input driver
not loaded) are hidden.

- ImGui's navigation owns the arrows and the D-pad and clears its focus for the frame it tries a
  sideways move, so `IsKeyPressed` on the focused row never saw left/right. The menu reads the
  raw key state (`GetKeyData`, with typematic repeat) and applies it to the row focused last.
- The SDK blanks pads while a menu shows and gives ImGui none, so the menu feeds the first XInput
  pad to ImGui itself. Not tried with a real pad yet.
- `--nhllegacy.menu_script` (debug) opens the menu and presses pad keys on a timer, through the
  same feed; with a PrintWindow capture that worked on a window behind others (DPI-aware), it
  checked navigation, left/right, B to close, and the save (captures/20261212-125425-menu-test).
- `--nhllegacy.dump_settings` (debug) logs every setting with its default, range, allowed values
  and help: the list the menu was built from.

**Redrawn with Dock UI.** Before the test build went out the menu moved to Dock UI
(`thirdparty/dock-ui`, a submodule; https://github.com/DockingOnly/dock-ui), the liquid-glass
look our other recomps share. Only its core is linked (`dock_ui`: theme, fonts, glass card and
chips, motion): its ReX layer (toasts, achievements panel, `dock::App`) is written against an
older SDK's dialog API, and this game has no achievements yet.
- One glass sheet, a tab per section (LB/RB, Tab, or click; the selected tab's chip glides), a
  row per setting with its value in a glass well between arrows, the focused row's help under
  the rows, and key hints in the footer that follow the pad or the keyboard, whichever was used
  last. Restore defaults (Y, or click) asks for a second press within 3 s.
- ImGui's navigation is off for the menu (`NoNav`): it moves its own focus from the raw key state,
  which also ends the sideways-move trouble above.
- This SDK gives overlays the window's real size, while Dock UI's sizes are pixels at 1080p (its
  older SDK scaled the overlay). The menu multiplies every size by the window height over 1080
  (at least 0.9 while the sheet fits) and draws text itself at the scaled size with Dock UI's
  fonts (`dock::AddFonts` into `IUISystem::GetFonts()`); ImGui 1.92 bakes glyphs at that size, so
  text stays sharp (checked at 720p and 1080p windows).
- Without the SDK backdrop-blur patch the glass doesn't frost, and the title screen's legal text
  read clearly through Dock UI's 62% body; the sheet uses an 86% body. Dock UI washes any tint in
  at 22%, which turned the sheet maroon with a red accent, so the sheet's tint is the accent
  halfway to the glass colour. The accent is red (`1.0, 0.34, 0.36`).
- The pushed Dock UI has no `dock::AccentText` yet (the local dock-ui checkout has it, not
  committed), so the menu has its own copy.
- Checked with `menu_script` (new keys `y`, `lb`, `rb`): every tab, changing and restoring a
  value, the Restore defaults prompt, closing (captures/20261212-134945-dock-menu-test and the
  three runs after it).

**Frosted glass: the SDK backdrop blur, ported to 0.13.** Dock UI's SDK patch
(`patches/rexglue/0031`) is written for the older SDK, where the presenter lived in `src/ui/d3d12`
with intermediate effect textures; 0.13 moved it to `src/gpu/xenos/host`, simplified it, and maps
ImGui textures straight to `OverlayTexture` pointers. The port
(`patches/rexglue-sdk-0.13/0001-overlay-backdrop-blur.patch`, applies to v0.13.0) keeps the patch's
shaders (its fxc bytecode as is) and passes, and adds what 0.13 needs:
- The game names the blur with a fixed `ImTextureID`, `rex::ui::kOverlayBackdropTexture` (odd, so
  never a texture's address); `ImGuiOverlay` turns it into the drawer's backdrop texture.
- Availability travels by virtual calls only (`IOverlayRenderer::IsOverlayBackdropAvailable` ->
  `UISystem` -> `IUISystem::IsOverlayBackdropAvailable`), so no new DLL exports.
- The patched SDK is built in its own clone and install (`E:\Dev\rexglue-sdk-0.13-blur`); the stock
  SDK and its source tree are untouched. The game's build points at it with `CMAKE_PREFIX_PATH`;
  built with the stock SDK the game has no `REX_UI_HAS_BACKDROP_BLUR` and draws the glass as before.
- With the blur Dock UI thins the glass's smoke; over the bright title screen that left dim text
  faint, so the menu adds 30% more smoke on top when the blur is there.
- Checked on the title screen and the Play menu (captures/20261212-143242-blur-menu-test,
  20261212-143350-blur-match-test). First mistake on the way: an edit landed inside a nested class
  of `Presenter` (an indented `protected:` matched); the build caught it.

**Mode routes: the main menu got slower as saves piled up.** The first regression on the final
build ended 6 of 11 routes in the wrong place (Be a GM went into Live the Life, and so on). Every
run had lost the same early press: after the autosave notice the main menu now takes about 9 s to
take input (busy spinner), because the game reads all the saves first, and the mode runs have left
about 20 (`%APPDATA%\NHLLegacyRecomp`, 216 MB). The routes pressed A at 8 s. Four routes still
reached play by luck. The routes now wait 14 s there. Same cause as the boot smoke test's spinner
below. Not a build problem: a capture of the first 40 s (captures/20261212-155928-busy-probe)
shows it.
With the longer wait all 11 reach play (captures/mode-final2.md, 16:01-17:13); the test build
was cut from that build. `scripts/package.ps1` now also reads the SDK path when it was passed on
the command line (the cache stores it as `rexglue_DIR:UNINITIALIZED`).

**Boot smoke test: the game's busy spinner.** From 13:27 the boot test failed on its main-menu
shot: the game's own busy spinner (a ring of dots left of the EA logo) still showed, where the
reference has none; it was gone by the Play menu shot. Not the settings menu (same with the menu
not installed, a temporary switch since removed) and not readback (same with `full`). The day's
mode runs rewrote the profile save, and the main menu now works on the saves a little longer.
Removing the day's saves from a copy (`--app.user_root`) doesn't bring the morning's state back:
the new profile save replaced the old one. `tests/smoke.json` now ignores that 60x60 spot.

**Sweep** (RTX 4080, uncapped with `--gpu.vblank_rate=240`, `bench-match.txt`):

| Run | Live play | GPU 3D busy | GPU per frame |
|---|---|---|---|
| 1x (720p), fast readback | 127.5 fps | 67% | ~5.3 ms |
| 2x (1440p) | 120.7 fps | 86% | ~7.1 ms |
| 3x (2160p), FXAA, 16x AF | 88.7 fps | 92% | ~10.4 ms |

An RTX 3070 is about half this card, so 2x fits 60 fps (~14 ms) and 3x doesn't (~21 ms). The
menu's help and the tester README say so. 2x keeps the equipment colours (smoke match passes,
captures/20261212-131530-smoke.md).

- Late frames at a real 60 fps are the same with `full` and `fast` readback on this PC (1.5-2% in
  the mode runs): this PC kept up either way, and what's left is elsewhere.
- **Open: one 66 ms frame in 30 fps menus every ~6 s** (later every 11-13 s), at the same times
  from boot in every run (73.7, 79.8, 88.0, 94.0, 100.0 s on the Play menu). The game's blocking
  swap returns one present late and the next returns at once; the render thread spends the whole
  frame waiting on the GPU ring, so the SDK's command processor is what runs late, on some
  content the menu cycles. Not the GPU wait sleep (same with it off), not the texture cache (same
  with 2/4 GB limits and a 600 s lifetime). `scripts/long-frames.py` lists them from a CSV; the
  CSV now also has each GPU wait over 0.5 ms. Live play at 60 fps barely shows it.

## 2026-12-12/13: Tester feedback on the 12-12 build

A tester played 47 minutes on an RTX 4070 at 2560x1440, 165 Hz with G-Sync/FreeSync
(`nhllegacy_001.log`) and reported six things. What each turned out to be, and what changed:

**1. Exit game.** The settings menu has an Exit tab: "Exit game" asks for a second press within
5 s, hides the window, puts the display's refresh rate back and calls `rex::app::RequestShutdown`.
Testing it found a shutdown hang that was already there: the Back+Start chord thread called
`IInputSystem::GetState`, which holds the input lock while the SDL driver runs work on the UI
thread, while the main thread joined that thread from the UI thread. Polling on the UI thread
instead hung too (a guest thread holds the same lock while it waits on the UI thread). The chord
now reads XInput directly. Exit closes the game in about a second, exit code 0.

**2/3. Frame pacing and 30 fps cutscenes.** In the tester's log live play is a clean 60 fps (99%
of frames under ~19 ms). The dips are the game's own 30 fps scenes (menus, cutscenes, the match
intro, replays) and the switches between 60 and 30; in 30 fps scenes the presenter also drops and
doubles a few frames (presents per game frame 0:N 2:N). `--nhllegacy.force_60fps` (now on by
default, and a Frame rate row under Performance) turns the game's swap interval of 2 into 1 in the
swap callback `sub_827F0D88`. Checked that nothing plays fast: the match intro lines up shot for
shot with the game's 30, and menu slides move on the same 0.1 s steps (shot-to-shot differences),
so animation follows the clock. Full-screen movies (1280x720: the boot logos, the team-logo clip
before a match) keep the game's 30: forced to 60 their frames bunched (one late, the next at once)
and only ~36 distinct frames a second reached the screen, worse than 30. The VP6 player's
open/close hooks (`sub_8278AD30`/`sub_8278AE10`) now log each movie and count the full-screen
ones; the arena screens' 1024x512 clips in the intro don't count.

**4/5. Black skaters at match start, Winter Classic helmets.** The intro's stalls led here. SDK
patch 0002 (`patches/rexglue-sdk-0.13`) counts the resolves `readback_resolve=fast` had to wait
for: in the intro the same range is resolved ~6 times a frame (one steady, ~5 more). Fast used to
give all of those one shared pair of buffers, so each got some other resolve's picture from the
frame before, which fits textures built from them coming out black or wrong. Now the n-th
resolve of a range in a frame has its own buffers and reads the n-th resolve of the frame before;
only resolves repeated every frame or two read a previous copy, and the rest wait, as `full`
does. In the intro, waits went from ~1500 per 10 s to 1-2. Winter Classic intro close-ups (helmets,
gloves, jerseys, goalie masks) match `full`. The black skaters didn't show on this PC with the
old build either, warm or cold shader cache, so that one waits on the tester.
A further change was tried and dropped: re-marking the range as GPU-written after fast's copy into
guest memory, so the GPU would keep its fresh resolve and only the CPU would see the previous one.
That turned a glove palm grey where `full` has it black: the game builds those textures from
what the CPU sees.

| `bench-match`, uncapped (`--gpu.vblank_rate=240`), RTX 4080 | Live play |
|---|---|
| `full` | 79.0 fps |
| `fast`, before | 127.5 fps |
| `fast`, patched | 126.5-128.4 fps |

The shader cache from these runs (`cache\shaders\shareable`, 608 KB of translated shaders and
90 KB of pipeline descriptions, every mode's routes) now ships in the test package, so a tester's
first match no longer translates hundreds of shaders while it plays. The tester's log shows
pipeline compile bursts (up to 393% of a core) in the first match.

**6. Sound glitch on select sides and jersey screens.** Not reproduced. Underruns logged with and
without the read throttle: none. SDK patch 0003 dumps the final mix (`REX_AUDIO_DUMP`); a
recording over 10 side switches and 10 jersey changes has no silent gap and no discontinuity.
Pops at "left" presses and jersey changes are one identical waveform each time (a sound effect).
The tester's select-sides window had no shader compiling and normal reads (28 MB at the jersey
screen). The test package now turns on `audio_log` (every 30 s, every 5 s while the sound runs
dry) and `read_log` (reads per thread every 5 s), so the next report shows what happened.

**Latency and the vblank lock.** The frame log now has present-to-screen time per period (DXGI
frame statistics against each present's count): ~12 ms in a window at 144 Hz. The guest vblank
was the SDK's free-running 60.000 Hz timer, which drifts against a real display (this one's 60 Hz
mode measures 59.974 Hz), so frames queue up and the queue walks. `nhllegacy_vblank.cpp` locks it
to the display: a thread waits on `IDXGIOutput::WaitForVBlank`, measures the period, and writes
`gpu.vblank_rate` at the title layer (display rate / k, plus at most 0.5% to pull the guest vblank
to 2.5-4 ms before a refresh). Fullscreen, `explore-match-start.txt`, frame log:

| Run | Present to screen (median of 5 s means) | Range |
|---|---|---|
| 60 Hz, no lock | 14.1 ms | 0.2-36.7 ms |
| 60 Hz, lock | 2.1 ms | 1.5-3.6 ms (phase error 0.7 ms mean) |

At 120 Hz this display runs G-Sync in fullscreen: each 60 fps frame stays up one refresh, and
WaitForVBlank's timing follows our presents, so the first lock flapped on and off over 600 times
in 4 minutes. It now stands down when over 90% of frames stay up one refresh in a mode with 2 or
more refreshes per guest vblank (the log says so), and once on it lets go only past 1 Hz off a
multiple of 60. With VRR the display already shows each frame as it arrives.

**Checks after these changes.** Match smoke test: pass. All 11 offline-mode routes finish with
no crash or warning, and every mode that should reach live play does (Winter Classic too). The
boot smoke test failed on its main-menu shot, the same with 60 fps menus off: the main menu
comes up later the more saves there are, and the mode runs had added 14 since the reference
(52 to 66), so the fixed-time shot caught it still sliding in. With those 14 set aside it passes.
`modes.ps1` now runs each route on a fresh copy of the saves (`out\mode-saves`, passed as
`--app.user_root`; `-KeepSaves` for the old behaviour), and the startup log names the save folder
actually used. Careful when trimming saves: PROFILE, BUILDYOURAI and HOCKEYCARD are rewritten
under a new timestamp each time, so a new-looking PROFILE is the profile itself; moving it
starts first-time setup, which also replaces the HUT save with an empty one.

**Slow menu screens (Battle for the Cup).** Twice today the Battle for the Cup route stopped at
the lineups: an A press at the series-length popup had no effect within 4 s. A short route
(`explore-bcpopup.txt`) that shoots 10 times a second around that press, 12 runs: the jersey
screen, which reads 28 MB first (123 reads of up to 256 KB on one thread), comes 0.5-5 s after
the press, with 60 fps menus on or off. With the read throttle off it came at 0.45, 0.55 and
2.2 s; with it on at 2.3, 2.6 and over 3.4 s, though the throttle held those reads only 0.49 s in
all. So most of the wait is the game's own, and the throttle adds about half a second here. The
route now waits 8 s after that press. Worth asking testers whether menus feel slow to answer;
the throttle could let short bursts through (a token bucket) if the Winter Classic loads, which
it protects, still hold with that (17 loads to check).

## 2026-12-13 (later): full-screen movies at 60

Full-screen movies (the EA logo at boot, 365 frames; the pre-match team-logo movie, 148 frames
in the Play Now run, no alpha) were left at the game's 30 because forcing 60 made them judder. Now they play
at 60 with a frame made between each two of the movie's (`--nhllegacy.movie_interpolation`, on by
default, Performance > Movie smoothing).

**Why forced 60 juddered.** A trace of the player's update (`sub_8277C658`, once a game frame on
the movie thread): the due frame is `trunc((time + offset at +644) * fps at +712 / 1000)`, stored
at +716, from a clock read at a slightly different point of each game frame. At 30, 363 of 364
frames stayed up one game frame. Forced to 60: 290 stayed up 2, 37 stayed up 3, 36 stayed up 1.

**The in-between frames** (`src/nhllegacy_motion.cpp`). Block motion search on a 3-level pyramid
(16x16 blocks, ±12 at the top, symmetric vectors so the midpoint needs no holes filled), then per
4x4 piece a choice among zero motion and the 4 nearest blocks' vectors, per pixel by a 3x3 cost.
Each result is clamped to the 3x3 range of both frames, ±8. Where unsure (the clamp moved a pixel
a lot, or the match is poor) it fades to a plain blend, per piece; past half the blocks unmatched
(a cut) it repeats the earlier frame. The first versions let flat-white vectors wipe out dark
lettering on the fast-spinning logo; zero motion as a candidate, the range clamp and the fallback
fixed that. 1280x720: about 5.2 ms a frame (parallel). `movie-interp-test` runs it on a `.y4m`
dump and writes a 60 fps `.y4m`.

**In the game** (`src/nhllegacy_vp6.cpp`):
- The frame-ready call `sub_8278AE90` gets decoded frame n. From frame 1 on it is passed to the
  player as 2n, after the in-between frame as 2n - 1 (made in guest memory from the guest heap).
  The frame count at +648 becomes 2 * count - 1, since the update ends the movie when it queues
  frame count - 1.
- The slot getter `sub_82778A38` hands the decoded packet back to the stream
  (`sub_8276ADB0`) before it takes a slot. The first version called it for both frames, so the
  stream counted data it had no packet for, and the decoder's next read (`sub_8276AC70`) spun
  forever a second into the movie. The in-between frame's call now skips the hand-back.
- A steady clock: in `sub_827768D0` (called by the update with the due frame at +716), the due
  frame moves on by fps × guest vblanks since the last update, locked to the game's own (nudged
  within 2 frames, reset past that), doubled while smoothing.
- With so little to draw, the game issued two swaps back to back and the host dropped the first
  (31 new frames a second). While a full-screen movie plays, a blocking swap now waits for the
  guest vblank to move on since the last one. Waiting longer after it (6 or 10 ms) made it worse.
- No smoothing with an alpha movie open (player C attaches alpha by frame number), or under
  1280 wide (the arena-screen clips are 1024x512 and drawn by the game at 60 anyway).

**Results**, boot movie, windowed at 144 Hz:

| Run | Shown frames up 1 / 2 / 3+ game frames | Notes |
|---|---|---|
| Forced 60, no smoothing (before) | 36 / 290 / 38 | |
| Smoothing | 722 / 3 / 1 | 364 in-between, 0 repeats, 5.2 ms mean, 7.7 max |
| Smoothing off (30) | 362 / 1 / 1 | as before |

Event trace in the movie: one swap and one present each vblank, with 1-3 pairs a second around
loads. Pre-match intro (`match-videos.txt`): 147 in-between, 7 repeats at its cuts, 285 / 1 / 2;
the match starts. With `force_60fps=false` or `movie_interpolation=false` the movies play at 30
as before. In-game shots of the in-between frames: clean edges, no ghosting.

**A crash at a movie's close, and the checks.** The first match smoke test crashed just after
the pre-match movie closed: the close ended the movie's state while the decoder thread was still
making an in-between frame from it (a write through freed memory in the motion search's parallel
loop). The state is now shared, so it lives until that frame is done. After that: boot and match
smoke tests pass, and the match test passes twice more with no crash. One of those runs failed
its play shot at exactly the 10% limit: the shot caught an in-game replay close-up, drawn
correctly. Test package: `NHLLegacyRecomp-test-20261213-baebaf31-dirty`.

## 2026-12-13 (later): the read limit lets short bursts through

The read limit (`read_mbps`, 60 MB/s) charged every read against one budget that never ran ahead,
so even a menu's few MB waited their turn: 3.0 s of reads held in all from boot to a match
(`match.txt`, `--nhllegacy.read_log`). The game's loads read in spikes: a Winter Classic match
load is 67 MB in about 6 s, 11 MB/s on average. `--nhllegacy.read_burst_mb` (default 16) lets
an idle device bank up to 16 MB of credit, so a spike that size goes at once and the rest at
60 MB/s. The crashing loads had 56 MB of unconverted files in GlobalPP against 12 MB in a
passing one, so 16 MB stays inside that margin.

| Check | Result |
|---|---|
| Reads held, boot to a match | 3.0 s without the burst, 0 with it (174 MB, ~3700 reads) |
| Winter Classic match loads (`captures/wcx-burst16-20261213.md`) | 8 of 8 to live play, no crash, no cancelled request, the load poll fix never fired (no limit: 7 of 13 crashed) |
| Smoke tests | boot, match: pass |

## 2026-12-13 (evening): tester report, round 2

Six items, with two 2560x1440 60 fps clips and two shadow stills. Written first in a cloud
session without a Windows PC (branch `claude/dreamy-archimedes-v6y2bj`, merged here), then built,
run and finished on the RTX 4080 PC; the results are under each item.

**Debug graph spikes (clip 35).** The penalty-box close-up after a fight (two players side by
side, about 1800 draws and 3.5 million vertices a frame against ~1300 in the replay before it)
ran at 49-52 fps with `force_60fps`: the frame graph is a sawtooth, forced frames alternating
between one and two vblanks. The game made that scene for 30. New
`--nhllegacy.force_60fps_fallback` (on by default; Display > Frame rate "60 everywhere", with
"60 always (even if uneven)" to turn it off): in a scene the game made for 30 (interval 2), once 8
of the last 60 forced frames missed a vblank (under about 53 fps), the game's 30 is kept until the
scene ends (the game asks for another interval, a second with no swap, or a full-screen movie).
After 10 s at 30 it tries 60 again, then after 20 s, 40 s and 80 s while the scene lasts. The
cloud version timed the gap between swaps (over 25 ms), which never trips at about 50 fps (frames
~20 ms apart); this one counts missed vblanks from the guest's own vblank counter. Checked with a
test switch that slowed every forced frame: 20 ms a frame tripped it in menus and replays (a flat
30.0, retries at 10, 20 and 40 s); 14 ms tripped once in a heavy moment and went back to 60; normal
speed on the 4080, even at 3x render resolution, never trips. Logged both ways.

**Pause-menu sound (clip 36).** Recorded here with `REX_AUDIO_DUMP` (match route, pause, scroll
the menu for 30 s), once with `force_60fps` and once without. Both have the tester's sound: a
27 ms menu sound that stops at full level, ~7 ms of silence, then the next tick (44 such cuts
with forced 60, 33 without). `audio_log` shows 0 underruns the whole run, so the output never ran
dry. A temporary log of the game's `XMAInitializeContext` calls (each new voice, with its frame
count) lined up with the recording (93% of sound onsets within 8 ms of a voice start): the cut
sounds come from voices with 35, 46, 58 and 162 ms of XMA data, and every one is heard for 27 ms.
The decoder is not running out of data; the voice is stopped at a fixed point. This game mixes in
its own (recompiled) XAudio code and hands the SDK finished 256-sample frames
(`XAudioSubmitRenderDriverFrame`), so stopping a voice without a fade is the game's own
behaviour, the same as on the console. Nothing to fix on our side; no change.

**Restart prompt.** Render resolution (`gpu.resolution_scale_*`, `kRequiresRestart` in the SDK),
refresh rate and frame-timing log wait for the next start, and only said so in a caption. Dock UI
(`SettingsSheetOptions::restart`, dock-ui branch `claude/dreamy-archimedes-v6y2bj`) now asks
"Restart now to apply this change?" in the footer after such a change (A / Enter restarts, B / Esc
or another row is Later) and the subtitle's count is a "Restart now" link. The menu restarts with
`rex::app::RequestRestart()`, which relaunches the exe with the same arguments once shutdown
completes (window hidden first, refresh rate put back, as Exit does). Checked with `menu_script`:
Render resolution changed, the footer asked, A restarted the game, and it came back with the same
command line.

**Exit game button on the game screen.** Exit is the last tab of F1 today. Not changed yet: what
the tester means (a button in the game's own menus, or one visible without F1) is asked.

**120 fps.** Measured: live play follows real time at 120. The match route at
`--gpu.vblank_rate=120` (the game draws 120 frames a second; 8.33 ms median) against 60, reading
the HUD clock from the screenshots. One shot a second for 30 s: the clock moved 6.28 s per shot at
60 and 6.29 s at 120. One shot every 4 s, repeated: 25 s per shot at 60 and at 120. (A first 120
run read 9 s per shot; its repeat read 25, so that was the play, not the refresh rate: this game
speeds its clock up and down with the play.) No slow motion and no double speed. "120 felt
sluggish" is not the simulation; input-to-screen delay is what is left to look at. The
penalty-box scene above also shows a 4070 at 1440p can't always hold 60.

**Shadow dithering (stills).** Live play captured in a 2560x1440 window at 1x and 2x render
resolution (window captures with the game on top), skaters zoomed to their pixels. At 2x the
outlines of skaters and the soft shadow next to them carry a fine white and dark speckle, the
tester's stipple. At 1x it isn't visible (the 1280x720 picture is stretched to the window, which
blurs it; the game's own 720p shots look smooth). 2x with `gpu.xenos.native_2x_msaa=false` looks
the same, so the SDK's 2x MSAA emulation isn't it. Most likely the game's own dithered edges,
which the console's 2x MSAA resolve averaged. Not fixed; for the tester: try FXAA (Graphics tab).

**Controls follow the device (asked during this round).** The mouse cursor hides the moment the
controller is used and comes back when the mouse moves; an idle cursor also hides after 3 s
(`ui.cursor_timeout`, title default 3). The menu opens with the hints for what was used last and
switches as the player switches (Dock UI: any pad press shows pad hints, `SetPadHints` at open).
The cursor is SDL's, hidden and shown on the UI thread through the SDL DLL the SDK loaded; a move
to where the cursor already is (Windows sends one when it hides) doesn't count. Checked with a new
`menu_script` step, `pad`, and real mouse moves: hidden, shown in the open menu, hidden, shown
over the game; footer pad hints at open, keyboard hints after the mouse moved.

**Restart now didn't take a mouse click (tester).** A / Enter and the header's "Restart now" link
restarted the game; clicking the footer's Restart now did nothing, and the same went for Later and
Restore defaults. Dock UI's settings list pushes two clip rects on the window's draw list (one to
draw the rows' glow, one for ImGui's hit testing) and popped ImGui's first, which set the window's
clip from the one left on the list: everything drawn after the list kept the list's rect as its
clip and could not be hovered or clicked (logged: footer button rect inside the window, mouse
inside it, clip (221,132)-(804,261)). Popped the other way round now. Checked with a real mouse
click (SetCursorPos and mouse_event on the game window): the game restarts. My first restart check
pressed A from `menu_script`, which never goes near the mouse.

**PlayStation and Switch button names.** The menu now reads pads through SDL (the SDK's input
driver is SDL's, which has every pad open), on the UI thread, XInput as the fallback. Before, it
read XInput only, so a DualSense couldn't drive the menu or open it with Back+Start (Create +
Options). The pad's kind picks the names: PlayStation draws cross, circle, square and triangle
and says L1/R1; Switch says B, A, Y, X and L/R for the same places; Xbox as before. Checked:
`menu_script` `pad ps` and `pad switch` (footers drawn right), and the DualSense on this PC is
found ("menu reads a controller with PlayStation buttons"). Its buttons weren't pressed (no one at
the PC).


## 2026-12-13 (night): round 2 follow-up, everything re-checked before the next build

No test build until all of this is checked and the regression runs are clean.

**Pause-menu sound, again: our bug, fixed (SDK patch 0004).** The tester still heard it, and the
earlier conclusion (the game's own voice stop) was wrong. The XMA decoder cleared a context's
`output_buffer_valid` whenever its output ring's read and write offsets were equal, even on a pass
that wrote nothing. Equal offsets with the bit clear is how a title reads a *full* buffer. This
game gives each new voice a kick before any input is valid (`sub_825B6C20`: `XMAInitializeContext`
with a 24-block output buffer, `XMASetOutputBufferValid`, `XMAEnableContext`; the first packet
comes after, `sub_825B6D78`), so its reader (`sub_825B7C00`) took a whole buffer of the last
voice's leftover PCM as ready, and decoding stood still until it had played it. Output buffers
come from a shared pool, so they hold an earlier sound. Every menu tick was 27 ms of an old sound,
cut at full level, a gap, then the real tick; every one-shot (body checks, puck, boards) lost its
start (up to 64 ms mono, 32 ms stereo) and as much of its end. Now the bit is cleared only when a
pass wrote and the buffer is full, as current xenia-canary does; error 4 (waiting for the next
packet) is cleared at the start of a pass so a new kick retries; a decoded frame is handed over in
full before the loop stops; a frame header crossing into a packet not given yet waits for it
instead of dropping the packet. Measured with `REX_AUDIO_DUMP`, same route, 26 s of pause-menu
scrolling: before, 140 sounds, onsets in pairs 36 ms apart (old sound, then the tick), 43 ending
at over half their peak; after, 80 sounds, one per tick, none cut. Live play: 0 dropouts and 0
underruns before and after. Waveforms: `out/interp/tick-before-after.png`.

**Hit sounds quiet.** The decoder fix gives every one-shot back its attack, the loudest part of a
check. The stereo fold drops LFE (ITU, `StereoWeights::lfe = 0`); a per-channel peak log showed
the game uses LFE in menus and music (peaks 0.03-0.14) but very little in live play (about 0.01
against 0.5 on the centre channel), so the fold isn't why hits are quiet. Left as it is; the
tester is asked to listen again.

**Exit Game in the game's own pause menu** (`src/nhllegacy_exitmenu.cpp`,
`scripts/exitmenu-check.py`). The pause menu is an EA APT movie (`offlinepause.big` in
`cache.big`). Its demo-only `OverrideExitMenuItem` is rewritten, before the game relocates the
movie's bytecode (`sub_82482170`), to push an "EXIT GAME" row after Exit whose callback opens the
movie's own two-button popup (title Please Confirm, "Exit to the desktop? Progress since your last
save will be lost.", Yes / No, No default); the retail path calls it where it deleted it. The
patch only applies to a movie that passes a magic, two header checks and an FNV-1a hash of the
bytecode and the string slots it uses. The text ids (`PC_EXIT_GAME`, `PC_EXIT_GAME_MSG`) aren't in
the game's tables, so the two localizer natives return our text for them. Yes calls
`ION_GameSetup.ExitToDashboard`, whose `XLaunchNewImage` (`sub_82AB7B48`) is hooked to the PC's
clean exit (window hidden, refresh rate restored, shutdown). Checked in a Play Now match: the row
reads EXIT GAME, A opens the popup, No goes back to the menu, Yes closes the game (exit code 0,
about 2.5 s after Yes with the window already hidden). The game's own Exit (quit the match) is
unchanged. Practice and shootout pause menus are separate movies and aren't patched. The
shutdown's "guest thread still running" and "indirect buffer failed" lines appear on every exit
and restart, from F1 too: not new.

**Skater outline grain at higher render resolutions: not fixed.** FXAA was the wrong advice: it
was already the only choice, and the tester reports FXAA (strong) makes it worse. Tried on the
4080 at 2560x1440: the SDK's alpha-to-coverage dither (a new `gpu.xenos.alpha_to_mask_dither`
with game / off / smooth modes, switched at run time on one frozen replay frame: no visible
difference; removed again), `native_2x_msaa=false`, whole guest pixels for the pixel position
(`param_gen`, an experiment, removed), and 3x render shown in a 1440p window. None removes the
speckled fringe on skater outlines. Set aside, as the user asked, for the shadows.

**Banding in the shadows skaters cast on the ice: the SDK halved the game's shadow filter.** The
game's ice and skater shaders sample the shadow map (slot 15) 16 times, a 4x4 grid at +-0.5 and
+-1.5 texels (`tfetch2D ... OffsetX=-1.5, OffsetY=0.5` and so on), compare each sample with the
pixel's depth (`add`, `floor`: lit or not) and average the 16. A soft edge made of 16 hard tests
comes in steps, and a thin shadow (a stick) shows as 3-4 parallel copies: that's in the game, and
at 1x too (Winter Classic, outdoors, long shadows: `out/interp/wc-shadows-1x.png`). With the
shadow map at 2x render resolution (768x768 becomes 1536x1536, `R32_FLOAT`; scene depth is 24-bit
unorm, so the float24 depth options don't apply), the SDK's
`draw_resolution_scaled_texture_offsets` (on by default) divides fetch offsets by the scale, so
the taps sit +-0.25 and +-0.75 console texels apart: the filter covers half the area, the soft
edge is half as wide and its steps are packed twice as close, which reads as dithering
(`out/interp/wc-shadows-2x.png`). It exists for post-process effects that read neighbouring
pixels; a shader dump (`--gpu.xenos.dump_shaders`, Winter Classic play) shows this game's only
fetch offsets are this filter, in all 63 pixel shaders that use any. Off is now the title
default: the filter has the console's footprint at any render resolution, its steps a console
texel apart (`out/interp/wc-shadows-2xT.png`). Matched frames aren't possible (the AI drifts
apart within seconds), so it was checked by the shader code and by eye on Winter Classic play.
Ruled out on the way: the anisotropic override (only textures with mips; the shadow map has one)
and the slope-scaled depth bias (the SDK already scales it by the render scale).

**120 fps (`nhllegacy.frame_rate`, Graphics: Frame rate 60 / 120).** The game's vblank runs at
the chosen rate; its clock still follows real time (checked earlier: the match clock ran at the
same speed at 120). Checks on the 4080:
- 3x render in a window, to force misses: the fallback dropped to 60 when 12 of the last 120 live
  frames missed a vblank, and tried 120 again after 10, 20, 40 and 80 s (37 periods at 120, 29 at
  60).
- Fullscreen on the 144 Hz 4K display: auto switched the display to 120 Hz, the vblank lock held
  one refresh per frame (120.0 Hz, phase within about 1 ms), 23 of 24 periods at 120. A live-play
  burst had no repeated frames at about 8 ms each; a replay burst had 2 repeats, and its force-60
  path fell back once and came back.
- Switched live in a match, no restart: 60 (16.7 ms swaps), 120 (8.3 ms), back to 60 (16.7 ms).

**The vblank lock on an unsteady refresh rate.** Tester log 004 (RTX 4070, 2560x1440 at 165 Hz
set to 120 Hz, borderless fullscreen, 2x render, 35 min): the lock turned on 204 times and off
203 times, the measured rate moving between 117.8 and 122 Hz, which is VRR (G-Sync or FreeSync)
pacing frames itself. Each switch costs a few uneven frames. Now, 5 lets-go within a minute turn
the lock off for that display (logged once, with the range seen); moving the window to another
display tries again. Can't be reproduced here (no VRR display); the smoke runs check a fixed
display is unchanged. Rest of log 004: 99% of periods at 60, about 2% of frames held for 1 or 3
refreshes, no audio underruns, no crash, cursor hiding and pad glyphs worked, closed with F1 Exit.

**Test scripts.** autoplay has `set <setting> <value>` (title layer: not saved; a command-line
value wins, with a warning) and `rdcapture <name>` (a RenderDoc capture of the next frame, when the
game runs under `renderdoc-cli capture`; RenderDoc's 1.0 API header is in `thirdparty/renderdoc`).
autoplay and capture-window now skip a game process that has exited but still lists (after a
RenderDoc run that crashed at start, one stayed listed and held the exe and DLLs). renderdoc-cli splits its `-a` arguments on spaces, so
paths with spaces need a junction to a space-free path.

**Regression pass, before the next test build.** SDK at exactly patches 0001-0004 (each checked
with `git apply -R --check`, and the changed-file set matches the patches), both configs built and
installed. Smoke tests: boot and match pass (`captures/20261213-152639-smoke.md`); the match log
shows `draw_resolution_scaled_texture_offsets=false` in force and the VRR guard silent on this
fixed-rate display. All 11 offline modes on a save copy: all done, no warnings, no crash
(`captures/modes-20261213-night.md`); last shots show live play in nine, the Create Pro menu and
the Moments Live summary in the other two, as before. Restart prompt: A relaunches with the same
arguments. The game started with a missing game folder shows its message and closes cleanly; the
crash seen at that exit happened only with RenderDoc attached.

## 2026-12-13 late: 120 fps everywhere, no fallback

Three test builds missed on 120 fps: the tester saw 13% CPU and under 70% GPU while live play
dropped to 60. Taken alone this time. The fallbacks are gone, and the GPU work stops waiting on
itself. All numbers: RTX 4080 + 9800X3D, `bench-match`, windowed, fallbacks off.

**Where the time went.** cdb stack samples with the vblank uncapped (`--gpu.vblank_rate=240`,
about 125 fps): the render thread waited for the GPU 74-83% of the time. The GPU Commands thread
ran at 49-67% of a core, about half of that in the `WAIT_REG_MEM` after each swap (the flip word
at physical `0x1D2DC004`, wait for 0), sleeping in millisecond steps. The read pointer went back
to the ring once per batch, so the render thread (`sub_827EDAB0`, waiting for ring space) saw
progress late.

**1. Command processor (SDK patch 0005).** It writes the read pointer back after each packet. A
`WAIT_REG_MEM` sleeps on an event that the vblank or a new write pointer sets, with microsecond
timing (`threading::WaitFor`). Uncapped: 124.9 to 132.8 fps.

**2. Flip queue (`nhllegacy.flip_queue`, on).** The trailing flip wait of each blocking swap
becomes a NOP, and the same wait goes in front of the next swap. The command processor builds
frame N+1 while N waits for its flip (comment in `nhllegacy_hooks.cpp`). Uncapped: flat 138 fps
(likely a driver frame cap on this PC: it holds with vsync off too); median frame 7.2 ms, was 8.2.

**3. Resolve readback ring (patch 0005).** Fence waits counted by cause (`cp_wait_log`) at 120,
2x: 45-51% of the command processor's time waited on host GPU fences, all for resolve readback.
`fast` waited for the previous frame's copy, so the CPU and the GPU took turns. Now each range
keeps 4 copies, and the newest finished one is read without waiting. Readback fence waits: 0.
Average 104.2 to 117.7 fps.

**4. Shared memory upload read-ahead (`gpu.xenos.shared_memory_read_ahead`, patch 0005).** At 2x
the host GPU was 96-98% busy in the slow scenes (nvidia-smi, and GPU timestamps by kind of work:
`gpu.xenos.gpu_time_log`). PIX can't read timing counters without admin rights, so the SDK logs
its own. About 8.2 ms of GPU per frame at 2x and 5.3 ms at 1x. Draws (about 2.2 ms), index
conversion (0.6 ms) and uploads (0.5 ms) cost the same at both scales: overhead, not pixels.
Counting barriers showed the shared memory buffer changed state about 560 times a frame. Every
upload (about 600 a frame) switches it to copy destination and back, and each switch stops the
GPU pipeline. Now an upload also takes every page that draws used this frame or the last and the
CPU has written since. Write watches keep it correct: a page written again is uploaded again when
requested. A/B live in one match at 2x: uploads per frame 600 to about 30; GPU busy 92-95% to
73-78%; draws 2.5 to 1.2 ms a frame, index conversion 0.45 ms to about 0. The GPU Commands thread
stays at about 52% of a core both ways. About 1.75x as many pages are copied; that doesn't show.

**Results (fallbacks off).**
- 2x, all four fixes: 119.9 fps average over the live match, slowest 5 s 118.8, no fence waits;
  menus and the match intro at 120 too (one 112 at a menu-to-load change).
- 1x before read-ahead: flat 120.0 (slowest 119.9) with the GPU 63-68% busy.

**Fallbacks removed.** `frame_rate_fallback` (live play to 60 for 10-80 s) and
`force_60fps_fallback` (half rate until a heavy 30 fps scene ends) are gone, with the menu's
"Full, even if uneven" choice. A config file that still sets them gets an unknown-setting warning
and nothing else.

**Tools.** autoplay `pixcapture <name>` takes a PIX GPU capture when `NHLLEGACY_PIX_CAPTURER`
names `WinPixGpuCapturer.dll` (loaded before the device is made). Without admin rights PIX gives
the event list but no timings. Frame at 2x in a match: 1287 indexed draws, 273 other draws, 41
dispatches, 429 buffer copies, 520 barrier calls.

**Regression on this build** (2026-12-14):
- Smoke tests, at the default 60: boot and match pass (`captures/20261213-235036-smoke.md`).
- All 11 offline modes at 120 fps and 2x render, each on a save copy, with the frame log: all
  done, no warnings, no crash (`captures/modes-20261213-120fps.md`). Live play averaged
  119.6-119.9 fps in every mode, slowest 5 s 114.9-118.2. One report outside play: Winter
  Classic, 88 fps for 5 s as its loading screen gave way to the outdoor rink (3344 submissions and
  41832 render-thread waits in that report, against about 1200 and 600), then 120 again.
- `match-long` at 120 and 2x (`captures/20261214-010917-long120-2x`): 10 minutes of live play
  with goals, celebrations, close-ups, an intermission and a penalty, 119.8 fps on average,
  slowest 5 s 109.9 (just after the penalty, a scene change with one 121 ms frame), no crash.
- The penalty-box close-up after a fight, with the new `scripts/routes/fight.txt` (a double tap of
  Y at a face-off drops the gloves; no A after the intro, so the scenes play). Two runs at 120 and
  2x (`captures/20261214-061254-fight-explore`, three fights; `captures/20261214-062143-fight120-2x`,
  one): every 5 s report holding that scene came in at 106-115 fps (game frames median 9.2-9.5 ms
  against 8.33), and 120 again right after it. No crash. With `--gpu.xenos.gpu_time_log`, the GPU
  was busy 96% of the 10 s around the scene (live play 66-68%, menus 13-16%): the 4080 at 2x is
  the limit there, not the CPU. Of those 9.6 s: resolves 3.0 s, render-target transfers 2.6 s,
  draws 2.2 s, textures 0.9 s, uploads 0.6 s. In live play resolves and render targets are also
  2.1 s each out of 6.7, more than the draws (1.3 s). The EDRAM emulation is most of the GPU's
  work, and the place to cut for this scene on a 4070 at 1440p.

## 2026-12-14: the GPU cost of emulating EDRAM (patch 0006)

The penalty-box close-up held 106-115 fps at 120 and 2x, with the RTX 4080 96% busy. Finer GPU
timestamps (`gpu_time_log` now splits render targets into dumps, transfers, clears and readback,
with counts) put live play at 1200 frames per 10 s: transfers 2.07 s (44400 transfers, 59
Gpixels, 246000 draws), readback 1.57 s (15600 readbacks, 36.5 GB: about 30 MB a frame to
system memory), dumps 0.3 s, resolve copies 0.2 s. The old "resolves" figure was mostly readback,
and "render targets" all transfers. The ROV path (`render_target_path=rov`) is worse: draws 4.5-5.8 s.

**What the transfers were.** A traced frame (`gpu_frame_trace`) shows NHL clearing EDRAM with a
full-screen rectangle at 4x MSAA (vertex shader 1E6883FCCDE1F688, depth and stencil ALWAYS and
replaced, write mask FF) and then drawing at 2x or 1x. Each clear copied the whole range into the
4x render target first, for the clear to overwrite (52-58% of the transfer work, weighting depth
copies by their 9 draws: NVIDIA has no shader stencil reference, so a depth copy is 8 stencil-bit
draws and 1). Of what was left, 81-82% copied out of a range such a clear had just set to one value.

**Changes** (`patches/rexglue-sdk-0.13/0006-edram-transfers-readback-queue.patch`):
1. `skip_overwritten_transfers`: before a rectangle draw the render target cache checks that it
   writes every sample of a render target whatever it held (depth: test ALWAYS and written;
   stencil ALWAYS, replace or zero, write mask FF, both faces; color: every channel, no blending;
   no pixel kill, alpha test or alpha to coverage; not culled), and that the rectangle covers
   the whole range: the vertex shader runs on the CPU (`DrawExtentEstimator::EstimateVertexBounds`)
   for its bounds, clipped by the viewport and scissors. Then the ownership changes without a copy.
2. `forward_depth_clears`: for such a depth clear the value is known: one Z for every vertex,
   through the host viewport (`GetHostViewport`), unorm24 depth, the stencil reference (or 0).
   The cache remembers the range until the render target is drawn to or resolve-cleared; a
   transfer out of it is marked, and the D3D12 transfer pass clears the destination to the value
   (`ClearDepthStencilView` on the transfer's rectangles) instead of drawing 9 times.
3. `readback_copy_queue`: a readback the CPU gets a frame late downscales into a 128 MB ring in
   video memory; after the submission a copy queue waits for it on the GPU and copies to the
   readback buffers, beside the next frame. The drawing queue waits for the copy queue only to
   reuse ring space still being copied. Readbacks that wait for the GPU (new or after a gap) keep
   the drawing queue's copy. Same build with it off (`captures/20261214-080111-fight-nocopyq`):
   live 56-57% busy, heavy scenes dropping to 113 fps; on: 50% and 117. The copy engine slows the
   drawing queue's uploads and transfers somewhat while it runs, but less than it takes away.

Not kept: two upload read-ahead variants (only pages not yet requested this frame; then only pages
the CPU wrote before the frame began). Neither cut the 11 MB a frame the read-ahead sends; the
second made uploads slower. Uploads count more pages than the CPU invalidates, which needs its own
look. The readback's own copy into guest memory invalidates nothing (counted, 0 pages).

**Result** at 120 fps and 2x on the RTX 4080 (`captures/20261214-082837-fight-final`, and the
penalty box in `captures/20261214-080715-fight-depthfwd`), GPU busy per 10 s:

| | Before | Transfer skip | + copy queue | + depth forwarding |
|---|---|---|---|---|
| Live play | 66-68% | 56-58% | 50-51% | 40-42% |
| Heaviest 10 s | 96% | 84-88% | 79-80% | 67-74% |
| Penalty box fps | 106-115 | | 117-118 | 119.5-120 |

Live play per 10 s now: draws 1.4-1.5 s, textures 0.7, uploads 0.7, transfers 0.31, dumps 0.3,
resolves 0.2, readback 0.15. Every 5 s report of the final run's match held 120.0. Shots match the
earlier runs (equipment colours, ice, crowd, the penalty-box split screen).

**Regression on this build** (2026-12-14, full SDK install, Release and RelWithDebInfo):
- Smoke tests at the default 60: boot and match pass (`captures/20261214-083433-smoke.md`).
- All 11 offline modes at 120 fps and 2x render on save copies, with the frame log
  (`captures/mode-20261214-084041.md`): all done, no warnings, no crash. Every mode averaged
  119.8-119.9 fps over its reports above 100, slowest 5 s 114.8-117.1, except Winter Classic's
  loading screen giving way to the outdoor rink: 97 fps for 5 s (was 88 on the last build), then 120.
- Live-play shots from every mode (two each) look right: team colours on jerseys and helmets,
  ice markings and logos, boards, crowd, the NHL 94 rink, the Winter Classic rink.

## 2026-12-14 (later): CPU and GPU overhead pass (patch 0007, page state off)

Asked for one more long pass at frame times and overhead, CPU and GPU. Everything at 120 fps and 2x
render on the RTX 4080 / Ryzen 7 9800X3D, fight route unless named.

**Where the CPU went.** The game's sampler gained `sample_threads` (sample only threads whose name
contains one of a comma list, then every 1 ms) and `sample_host` (per thread, the hottest host
functions, self and inclusive, by module!symbol). The command processor thread ("GPU Commands")
used 47-58% of a core in live play and waited for the guest about half the time
(`captures/20261214-100403-prof-cpu`). The rest: the resolve readback's copy into guest memory
about 14-16% of its samples (memcpy of about 30 MB a frame), the driver recording and replaying
command lists 13-20%, uploads 7-10%, texture binding 8%. The game's own threads mostly run guest
code or wait.

**Does the CPU read the readbacks?** A diagnostic made each readback's pages no-access in the
guest's three physical views after the copy and logged which ranges the CPU then touched
(`captures/20261214-101502-readwatch`). In a match, 15 ranges are resolved and read back every
frame (render targets of 240 KB to 3.7 MB) and the CPU never reads or writes any of them. Ranges
resolved once at match load (equipment colours) are read by the game once per fill. The diagnostic
itself made the game unstable: two runs ended about 230 s in, one with the device removed
(`INVALID_CALL` at submission) and one with an access violation in the driver during a command list
replay (debug layer on, no errors reported). A control run with a 22 ms busy-wait in every swap ran
412 s without a crash (`captures/20261214-102636-stall-control`), so it was the page protection
interfering, not a low frame rate. The diagnostic and the stall were removed; a lazy readback that
waits for a CPU access was not pursued.

**Patch 0007:**
- `readback_copy_thread` (on): readbacks the CPU gets a frame late are copied into guest memory by a
  "GPU Readback Copy" thread, in order. A readback slot isn't rewritten or freed until its copy is
  done, and a readback the CPU needs at once waits for the queued copies first. The GPU thread's
  waiting went from 49% to 60-61% of its samples and its memcpy from 16% to 6%
  (`captures/20261214-103512-prof-cp2`).
- `readback_steady_interval_ms` (30): a range resolved every frame is read back at most once in that
  time; guest memory keeps the last copy in between. Readbacks fell from about 15,600 to 3,900 per
  10 s (about 30 MB to 7.6 MB a frame); one-off resolves are read back every time.
- The texture cache remembers each key's guest extents for the scaled-resolve check instead of
  working out the guest layout at every texture bind.
- `gpu_time_log` diagnostics: texture loads by address (with barrier, load and copy GPU time),
  D3D12 commands replayed by kind, CPU-written pages that were valid and pages uploaded while valid.
  With `gpu.d3d12.debug`, the debug layer's warnings and errors are logged as they happen.

**Uploads: the page state reset.** Uploads sent about 4.5 million pages per 10 s (0.86 million
requested, 3.6 million read ahead) while the CPU invalidated only 1.43 million valid pages, and no
page was uploaded while still valid (`captures/20261214-105813-fight-upl`). The SDK's
`clear_memory_page_state`, on by default (upstream Xenia has it off), resets every page the GPU
didn't write to "not valid" at each frame end, so everything the CPU ever wrote was uploaded again
the next time it was used. CPU writes through all three physical views (0xA0000000, 0xC0000000,
0xE0000000) are watched by page protection, so the GPU copy stays current without the reset. The
game now sets it off as a title default (`src/nhllegacy_settings.cpp`). With it off
(`captures/20261214-110452-fight-nopagereset`): about 1 million pages per 10 s, upload GPU time
560-600 ms per 10 s down to 54-83, live play 31-34% GPU busy (was 35-36%), and the GPU thread
from 37-41% to 24-27% of a core. Shots match (menus, lineups, faceoff, fight bars, crowd, boards).

**Looked at and left:**
- Texture loads: about 1,900 a second, nearly all render targets the game resolves and samples
  again every frame (a 640x360 target about 3 times a frame, 1280x720 targets twice). Their GPU time
  is about 0.14 ms a frame for the load and 0.14 for the copy into the texture.
- Command replay: about 10,400 commands a frame (1,050 indexed and 400 other draws, 3.3 root
  constant buffer views per draw). The 3,000 timestamp queries a frame in those runs are
  `gpu_time_log`'s own.
- `NtSetTimerEx` showed as 2-7% of the GPU thread's samples. Measured on its own, setting and
  cancelling the high-resolution timer costs 0.4 us; the samples come from the sampler waking on the
  same clock tick as the thread's wait.
- The game's main thread spends about 10% of a core reading the time base in its own wait loop
  (under `sub_82FEC758` and `sub_8289FF38`). A cheaper clock would only make it spin faster.

**Result**, same build, all diagnostics off, before = page reset on, copy thread off, interval 0
(`captures/20261214-112028-ab-before` and `captures/20261214-112600-ab-after`):

| Live play, per 5 s | Before | After |
|---|---|---|
| GPU thread | 47-58% of a core | 25-32% |
| All threads | 118-150% | 98-137% |
| Game frames | 120.0, p99 9.0-9.2 ms | 120.0, p99 9.0-9.2 ms |

Frame times don't change: at 120 the game is paced by the emulated vblank and waits for it with the
GPU thread idle most of the frame. The cut is headroom for slower CPUs and GPUs.

**Regression**, install build (Release and RelWithDebInfo), 120 fps and 2x render:
- Smoke tests pass (`captures/20261214-113201-smoke.md`).
- All 11 offline modes finish on save copies with no warnings or crashes
  (`captures/mode-20261214-113808.md`). Live play from the load on averages 119.6-119.9, slowest
  5 s 114.4-118.2; the same measure on the patch 0006 regression gave 118.2-119.9, slowest 97.0-118.2.
  Winter Classic's loading-screen dip is now 114 for 5 s (was 97). The GPU thread uses 29-37% of a
  core in live play (was 48-52% in the 0006 regression).
- Shots from every mode look right: menus, lineups, rinks, jerseys, logos, crowd and the sim
  screens. NHL 94 mode's blue ice is the same on the 0006 build.
- Fight route (`captures/20261214-125039-fight-0007`): every 5 s report 118-120, no crash, but the
  opening faceoff dropped before the Y taps and no fight came up. The penalty-box scene on this
  code is from `captures/20261214-112600-ab-after` (two fights, penalty box and split screen at
  120.0). One shot there is a plain off-white frame (234-235); the same frame shows in shots from
  12-10, 12-11 and 12-12, so it is one of the game's own transitions.

## 2026-12-14 (evening): smooth cutscene cameras and players

Tester's first notes on the 12-14 build: long-lens cinematic shots feel stuttery, and their camera
pans look like they need smoothing.

**Cause.** In live play the camera and the four skeletons nearest the play are worked out on the
render thread for every drawn frame. In cutscenes both come from game logic, which steps about 30.8
times a second (32.5 ms). At 120 fps a pan therefore moved on every 4th drawn frame, sometimes the
3rd, about 12.6 px at a time in the pre-game close-ups (`captures/20261214-160851-cine-smooth2`), and
the players animate at the same rate.

**Finding where to blend.** `nhllegacy.matscan` (since removed) scanned guest memory for rotation
matrices and logged which changed on which of 16 drawn frames. Data breakpoints in cdb on the camera
ones showed the render thread writing them from a view list:
`sub_8361CAE8` -> `sub_83669BA0` builds 2,864 bytes on the stack, and `sub_8267F778` (reached only
through vtables) copies it into the renderer at `+336` via `sub_8267F7C8`. The list has 13 entries
of 176 bytes from `+144`: camera 4x4 at `+16` (rigid), projection 4x4 at `+80`, four floats at `+144`
(field of view, 0, near, far; long-lens shots have a field of view near 0.04). In the pre-game,
entry 0 is the main camera, 1-3 are mirrored reflection views and 8 is the 2D screen. The shader
constants (`sub_8361C390` -> ... -> `sub_82E29CB0`) derive from that list, so blending the
list reaches every camera consumer. `sub_83618470` is the 2D/UI camera.

Players: `sub_833676B8` (from `sub_83367988`, in the render frame `sub_8361D068`) copies each of 44
entries' newest pose, once per drawn frame, from the logic buffer (pointer at `+112` of its
144-byte descriptor at `obj+3120`, type 2 at `+12`) into the render thread's own buffer at
`[obj+17332] + i * 11136`. That's 174 world-space 4x4 bone matrices, in feet. Logic writes two
buffers in turn. Live play doesn't call it; its skeletons go through `sub_8335C030` every frame.

**Fix** (`--nhllegacy.smooth_cutscene_camera`, on by default; `nhllegacy_hooks.cpp`):
- The view list is blended in `sub_8267F778`'s source before the copy: rotations by quaternion,
  everything else linearly. Each pose is blended in place in the render thread's copy.
- **Camera alone made it worse.** The background panned on every frame, but the player the camera
  tracks moved -6, -6, -6, +20 px (`captures/20261214-164332-cine-smooth6`, c05). With the poses
  blended too, the player holds still on screen.
- **Blending each step over the frames it happened to get was still uneven.** Steps last 4 drawn
  frames, but every ~0.6 s only 3 (at 144 fps: 4 or 5), and that frame jumped about twice as far.
- **Shared clock.** The camera and every pose now share one clock fitted to the logic steps (a
  lightly filtered phase and period, 32.5 ms). Each frame shows the game as it was a step plus 1.25
  frames ago, about 43 ms at 120. Each stream keeps its last three values.
  - Every drawn frame moves the same share of a step (0.25-0.26 at 120), and the camera and the
    players stay in step with each other.
  - A camera cut (entry 0 turns more than 12 degrees, moves more than 4 units, or changes a lens
    value by more than a quarter in one step) is shown as a cut at its own time. So is a player
    who jumps more than 4 ft.
  - A value that changes on every drawn frame (live play) passes through untouched.
- **Snapshot padding.** The first clock build compared camera snapshots that had padding bytes, so
  the camera looked changed on every frame and passed through. Fixed by dropping the unused byte
  array that caused the padding.

**Result** (`captures/20261214-174353-cine-final`, 120 fps, 1x, frames c05-000..039 and
c06-000..039 kept):

| Pre-game shot, motion per drawn frame | No blending | Camera only | Camera, players, shared clock |
|---|---|---|---|
| c05 #28 close-up, player | 12.6 px on every 4th frame | -6, -6, -6, +20 | 1-2 px every frame |
| c06 goalie, net behind | stepped | 4-5 px, one 8 px double | 4-6 px every frame |

- During the pre-game, 117-120 new frames reach the screen each second.
- Game frames are 120/s with p99 9-10 ms. The single 25-43 ms frames there show up at the same
  moments without any blending (`captures/20261214-135840-cine120`), so they're the game's own.
- What's drawn in cutscenes is about 43 ms behind the game; before, it was 0-33 ms (stepping).

**Diagnostics removed** after the investigation: `tick_log`, `matscan`, the 703 call counters,
the scheduler, present-interval and scene-check loggers, the view-list dump and `dbghelp` in
`nhllegacy_hooks.cpp`.

**Regression** on the cleaned-up build (`captures/20261214-175144-smoke.md`,
`captures/mode-20261214-175752.md`, `captures/mode-ltl-rerun.md`):
- Smoke tests (boot, match at the default 60): pass.
- All 11 offline modes at 120 fps and 2x render, on save copies: every route finished, no
  warnings, no crashes. Shots from every mode look right (menus, team colours, ice, the cutscene
  close-ups in Season, Moments Live and Winter Classic).
- Average 119.4-119.9 fps per mode, slowest 5 s 111-117, as in the run before the smoothing,
  except:
  - Live the Life averaged 109.3 (slowest 62) in the first pass. From 18:20 to 18:29 (the end of
    Create a Pro and all of Live the Life) the vblank timer thread itself jittered (p99 17-31 ms
    instead of 8.6) and Present blocked 5-10 times longer, from the boot movies on, before any
    cutscene ran, with the game under half a core: something else loaded the PC. Run again on its
    own (`captures/20261214-191002-mode-live-the-life`): average 119.9, slowest 116.2, vblank p99
    under 9 ms throughout.
  - Playoffs' slowest 5 s (90.8) is one 1.2 s stall while the route saved the on-screen keyboard
    shot (`05-keyboard`), an autoplay artifact.

## 2026-12-14 (night): boot art, a PC splash and new language select clouds

The user's two images (`assets/boot/splash.webp`, `assets/boot/language-clouds.webp`) are now
the splash and the language select's background. Code in `src/nhllegacy_bootart.cpp`, assets
built by `scripts/make-boot-art.py`, both embedded in the exe as Win32 resources
(`nhllegacy_bootart.rc`, written by `CMakeLists.txt`). `--nhllegacy.boot_art=false` turns both
off.

**Where the language select's clouds are.** `language_bg.big` (cache.big) is an NHL 10
leftover (ice and the NHL 10 logo, 2048x1024 ARGB) that nothing shows. The clouds are
`nhlbootflowbackground.big` in cacheboot.big: an APT movie whose image (BIGF file "2") is an
XPR2 with one 2048x1024 DXT5 texture, tiled, 8in16, the picture in the top-left 1280x720 and its
last row and column repeated to the edges. The movie's quad is 1280x720, centred.

**The replacement.** Every APT movie's XPR2 goes through `sub_8282B500(r3, r4 = XPR2)` right
after loading, before parsing (it checks the `XPR2` magic and switches on the resource type). The
hook copies the new texels over the old ones when the 0x60-byte header matches ours and the
texels hash (FNV-1a over big-endian words) to the original's, so the GPU just sees an ordinary
load. `make-boot-art.py` builds the texture with Pillow's DXT5 encoder in the same layout (39.5
dB round trip over the picture) and checks the C++ constants against the game data.

**The game's own splash.** For the first 6-8 s the game shows its own boot splash, the old
clouds with the Legacy Edition logo. It is not an APT texture: logging every XPR2 the loader saw,
the first arrives 5.8 s after launch (the boot-flow movies, then the language select's 30 small
ones). The candidates in boot.big (`texlib_*.rx2`) are LZX-compressed RW4. So the PC splash is an
ImGui dialog on the background draw list, stretched to the window like the game's picture: black
from the first frame, fades in (0.35 s), holds until 0.5 s after the clouds texture is replaced
(at least 1.5 s; gives up after 30 s), fades out (0.7 s) onto the new clouds, then frees its
texture through the renderer (WantDestroy) and closes. It takes no input.

- Background shots every 0.1 s (`captures/20261214-213243-bootart-gap`): the language select is
  in the frontbuffer about 0.15 s after the replacement, so the fade starts on the new clouds.
- Recordings (`captures/20261214-213330-bootart2`, `-213417-bootart3`): black, the splash fades
  in with none of the old logo showing, holds, crossfades into the language select.
- Smoke boot (`captures/20261214-213448-smoke.md`): only `1-language` differs (the new clouds,
  as intended); title, autosave, main menu and play menu pass. Boot reference rebuilt from 3
  launches (`captures/20261214-21*-smoke-ref-boot-*`, checked by eye); rerun passes
  (`captures/20261214-214317-smoke.md`). Older boot references had the NHL Legacy clouds.
- The `Texture fetch constant ... "invalid" type` warnings at the language select (8 per boot)
  were there before this change.

## 2026-12-14 (night): Exit Game moves from the pause menu to the main menu

The user wants the in-match pause menu as the game has it (its Exit quits the match to the main
menu) and EXIT GAME on the main menu instead.

**Where the main menu comes from.** Not `cache.big`: `mainmenuitems.big` in `boot.big` (found by
scanning every BIGF in the archives for `isNewFeaturesMenuItemHidden`). Its top-level script
builds `objMainMenu.arrRootMenu` with nine unconditional pushes: the dynamic invite entry, PLAY,
COMMUNITY, CUSTOMIZE, the FEATURED header (`FUT_LiveTournaments`), HUT, the dynamic rivalry
entry, Be a Pro (Live the Life), NHL 94. Near the end, the demo path calls a set of demo-only
functions (one, `AddExitDemoItem`, pushes an `EXITDEMO` root item with its own `MenuCallback`)
and the retail path deletes them.

**The patch** (`src/nhllegacy_exitmenu.cpp`, same hook and checks as before, new tables):
`DisableItemsForDemo` (DefFunc2, 348 bytes) is rewritten to
`objMainMenu.arrRootMenu.splice(4, 0, {name: "PC_EXIT_GAME", MenuCallback: ...})`, and the
retail path's `delete DisableItemsForDemo` becomes a call. The callback shows
`_global.EA_ZONE.gStdPopup.showByObj` with title '', our message, OK / Cancel (`TXT_OK`,
`TXT_CANCEL`, Cancel default); OK calls `_global.ION_GameSetup.ExitToDashboard()` (hooked to the
PC exit as before), Cancel `_global.gRestoreMenu` (as the script's roster reset popup does). The
movie has no `splice` or `ExitToDashboard` string, so four strings go over the names of two other
retail-deleted demo functions (`OverrideHutMenuItemForDemo`: "ExitToDashboard", "splice";
`OverrideUnicornMenuItemForDemo`: "PC_EXIT_GAME", "PC_EXIT_GAME_MSG"); only their own headers and
0-parameter lists point there. `splice` is in the game's Array natives (next to `push` in the
image's string table). `scripts/exitmenu-check.py` now checks this patch: 159 of 348 bytes, the
instruction stream outside the function unchanged, the root order before the call site.

**Checked** (`scripts/routes/exit-game.txt`, background, `captures/20261214-222026-exitgame`):
EXIT GAME shows under CUSTOMIZE, above FEATURED, in the menu's own style; A opens the popup
("Exit to the desktop? ...", Ok / Cancel, Cancel highlighted); Cancel goes back to the menu with
EXIT GAME still selected; Up, A on Ok closes the game, exit code 0, 3.6 s after the press. A
Play Now match (`captures/20261214-222232-pausecheck`): the pause menu is Resume Game, Instant
Replay, Box Score, Team Management, Settings, Pull Home Goalie, Game Manual, Exit, with no EXIT
GAME.

## 2026-12-15: check volume, and M2 closed

**Quiet checks (the user's listening note).** The game's sound is an EA audio script with a mixer
of 295 levels (0-32767): buses `sm_*`, voices `ch_*`, skate layers `skt_*_vol`. Every level goes
through `sub_82D6D670(index, value)`, a switch that clamps the value and sets the script's
global variable (`sub_8256F140`); each case names its entry in the game's symbol table at
`83A48728` (name, script id) for its error message, which is how the indexes were named. The
same ids are in `audioboot2.big` (`sfx.abk` and the other banks), grouped by bus. The game sets
every level once at boot (`sub_82D81440`, from its tuning; logged with the new
`--nhllegacy.mixer_log`), and after that only `m_sfx_v`, with the SFX Volume setting
(32767, then 26213 at 7 of 10).

Checks play through `sm_playerCollision_v` (32767) > `sm_bodyCollision_v` (22500) > the impact
voices `ch_hardImpact_v` 7500, `ch_mediumImpact_v` 9600, `ch_hFImpact_v` 10000,
`ch_contactMedium_v` 12000, `ch_sharpContact_v` 15000. Boards (31000), puck (29500) and fights
(20000) have buses of their own. Scaling the body bus would raise contact and jostle foley and
the stick's hits on boards, glass and ice too, and it can only go up 46% before the cap, so
`--nhllegacy.check_volume` (`src/nhllegacy_mixer.cpp`, default 200, Audio > Check volume,
applies at the next start) scales only the five impact voices. The game's own volume table
(`82051734`) has all seven groups (commentary, menu music, arena music, SFX, crowd, rink speech,
goal horn) 0-10, default 7: raising SFX would raise every effect.

Measured with a 6-channel dump (`SDL_AUDIO_DRIVER=dummy SDL_AUDIO_CHANNELS=6
REX_AUDIO_DUMP=...`, `-Extra --apu.mute=false`), the bench match at 100 and 200%, live play
200-400 s, `scripts/audio-peaks.py`: the log shows the five voices doubled and nothing else
changed; the centre channel's transients (hits sit there, with the commentary) went from a
median of -13.3 to -9.0 dBFS, the fronts' RMS about +2 dB, no clipping (centre peak -2.1 dBFS).
Different matches, so the numbers are indicative; the levels are exact.

Not this: the stereo fold (ITU, centre at 0.707 under the fronts, LFE dropped) is standard, and
the 12-13 XMA fix already gave each hit its attack back. Whether 120 fps weakens impacts (the
game updates twice as often) wasn't measured; the complaint started on a 60 fps build.

**M2 closing pass** (build with every commit through `b445713`, plus this change): all eleven
mode routes done, 0 warnings (`captures/modes-20261214-m2close.md`). Season's Down presses in
the Career menu were dropped, so the route went into Live the Life > Create Pro (menus drop
presses during transitions; a route timing issue), and it was rerun on the final build. Smoke
boot and match pass. With the user's answers (a full game played by hand through the save;
checks were the only listening complaint) and a tester's livestream confirming Create Pro, M2
is closed. The NHL 94 star decal (tester, 2026-12-15) is carried to M3.

## 2026-12-15: tester logs, two pacing fixes, the NHL 94 star, and M3 closed

**The logs.** 004 (RTX 4070, 2560x1440 at 165 Hz, G-Sync) is an 8-second launch and exit: 120
fps (game 118/s, p99 10.3 ms), and `refresh_rate=auto` saw VRR (8% of frames on fixed refreshes)
and left the display at 165 Hz. The user accepts that tester's livestream as M3's PresentMon
check. 005 (RTX 3070, 1920x1080 at 144 Hz, FreeSync) is 76 minutes with no crash: 25 at 60 fps
(the default), then 50 at 120 from the settings menu, mostly at console resolution. Game frames
at 120 were steady: all 601 five-second periods at 110/s or more (589 at 118+), 0.27% of frames
over 1.5x the median, one audio underrun in the session. What reached the screen wasn't: at 120,
10% of frames stayed up for 2 refreshes and present-to-screen went from a median 7 ms (at 60) to
16. Two bugs:

1. **The VRR probe read the boot as a fixed-rate display.** It ran on the first frames, about 9
   a second while the game booted. Under a VRR display's lowest rate the display repeats each
   frame on refreshes of its own, at the mode's period, so those frames looked "fixed" (90% of
   140) and the display was switched to 120 Hz. Four seconds later the vblank lock saw each 60
   fps frame on one refresh (VRR) and stood down, but the mode had changed: 120 fps at a 120 Hz
   ceiling has no room, hence the repeated frames and the extra latency. Fix
   (`src/nhllegacy_display.cpp`): only frames at a game's pace count (at most 3 refreshes and 25
   ms apart). When the probe finds VRR it now tells the vblank lock, which stands down at once.
2. **60/120 flipped about 30 times in 3 seconds** when the tester picked 120: `TargetHz` compared
   the measured refresh rate against 110 Hz, and on a VRR display WaitForVBlank follows our own
   presents, so the measured rate sat on the line. Fix (`src/nhllegacy_vblank.cpp`): the choice
   uses the display mode's rate (read once a second), never the measured one; the measured period
   still drives the lock itself.

Both exits logged "guest thread still running after 2000 ms" (about 2.5 s to close): harmless,
not changed.

**The NHL 94 star** (carried from M2; a tester's screenshot). The star under the player with the
puck is one textured quad on the ice: red outline in the texture's x, fill in y, colour from the
vertices. The route `nhl94-star` reproduced it (stripes of ice across the fill, sometimes no fill
at all). Not depth: the target is D24S8, not 24-bit float, and
`depth_float24_convert_in_pixel_shader` and the ROV path both kept the stripes; outline and fill
are one draw anyway. RenderDoc (`renderdoc-cli capture`, 40 frames at faceoffs and play, the
autoplay step `rdcapture`) caught striped fills; `debug pixel` on the star's draw shows the cause.
Its pixel shader (ucode `B688CC0D61CBAF0B`, dumped with `--gpu.xenos.dump_shaders`):

    tfetch2D r0.xy__, r0.xy, tf0
    floors   r0.__z_, r1.w                         ; vertex alpha: 1 with the puck
    mad      oC0.___w, r0.zzzz, r0.yyyy, r0.xxxx   ; alpha = outline + floor(a) * fill
    max      oC0.xyz_, r1.xyzz, r1.xyzz

Every vertex has alpha 1.0, but the host's perspective-correct interpolation gives
`0x3F7FFFFF` (0.99999994) on some rows: floor makes those 0 and drops the fill there (a filled
pixel read `0x3F800000`). Fix: SDK patch 0008 (`rex::gpu::SetShaderUcodeFilter`, in rexbase
because the SDK installs no import library for its GPU module) lets the title change a shader's
microcode before translation; `src/nhllegacy_shaderfix.cpp` (`--nhllegacy.star_fill_fix`, on)
turns that one `floors` into `sgts` (x > 0 ? 1 : 0, scalar opcode 13 to 8, same operand), the
same for the 0 and 1 the game writes and blind to the rounding.

**Checked** (`captures/20261215-012404-nhl94-star-fix`, the same route): the log shows the filter
change `B688CC0D61CBAF0B` to `B67281DAC68AA38E` as the match loads, and the star is solid in all
14 shots that show it, in play and at faceoffs. The unfixed run (`20261215-003147-nhl94-star-base`)
had stripes in all of about 70.

Also: a re-configure from Git Bash, where `rc` isn't on PATH but LLVM's `llvm-rc` is, makes CMake
4.4 feed clang's preprocessed output and depfile flags to the cached rc.exe, which reads neither
(the boot art resource failed to build). `CMakeLists.txt` puts rc.exe's own rule back in that
case.

**Past 120.** The user asked whether 144 fps is possible, then moved the question to M4: probe
144 and an unlocked rate first (`scripts/routes/rate-probe.txt`: `bench-match` and 30 shots of
the HUD clock, at `--gpu.vblank_rate=144` and `240`), then choose between them.

**M3 closing pass** (the build with both pacing fixes, the star fix and SDK patches 0001-0008,
on `m3-smooth`): smoke boot and match pass (`captures/20261215-013202-smoke.md`); all eleven mode
routes are done with 0 warnings and every one reaches a match, checked by its last shots
(`captures/modes-20261215-m3close.md`). With the tester logs and the user's acceptance of a
tester's livestream for the PresentMon check, M3 is closed. Carried to M4: heavy stoppage
cutscenes at 120 fps, the shadow banding on the ice, and frame rates past 120.

## 2026-12-15 (night): M4's heavy scenes at 120, SDK patch 0009

M4 work runs on branch `m4-pc`. First open item: the stoppage scenes at 120 fps and 2x on the RTX
4080 (`scripts/routes/stoppages.txt`, 1-second GPU reports, `scripts/gpu-by-shot.py`).

**Baseline** (`captures/20261215-030023-stoppages-base`). The penalty-box split screen: 80% GPU
busy, a frame's GPU time a median 6.5-6.7 ms, p90 7.2-7.5, worst 9.15 ms (6 frames over 8.33 in
the whole run), 36 resolves a frame; dumps 147-156 and transfers 130-136 ms of GPU time a
second. Crowd shots: 5.5-5.9 ms. Every 5-second period held 118+ frames a second (one at 111
during boot); 2.2% of frames were over 1.5x the median.

**Three fixes, SDK patch 0009** (each behind its own `gpu.xenos` setting, on):

1. `dump_sample0_only`. A resolve that reads only sample 0 of an MSAA target (all depth
   resolves) dumps only that sample. The dump shader's threads in the lower half of each 40x16
   group (and the right half for 4x) return at once; the rest take sample 0 of the whole group's
   pixels. About a quarter of the split screen's dumps are those (the shadow maps).
2. `cutout_overwritten_transfers`. Why depth is copied into the shadow-map range before it is
   drawn: the 768x768 4x MSAA map sits in an 800-pixel pitch (20 tiles), so its clear never
   covers the whole range and 0006's skip doesn't apply; the old contents of 1,440 tiles (color
   and depth of other targets) were copied in. A clear now leaves its rectangle out of the
   transfers. A traced run that logs each clear's rectangle (`gpu_frame_trace` shows "overwrites
   ...") showed the game clears in pieces: the shadow map as 760..768 first, then 0..760; full
   screens as rows 352..360 first, then the rest. Only the first draw's piece can be left out
   (it is where the transfer happens), so the shadow maps gain little; the 640x360 targets cleared
   big piece first do.
3. `forward_color_clears`. Most transfers in the split screen were 4x to 2x, colour and depth,
   right after a 4x clear. 0006 already forwards the depth. The colour clear's pixel shader
   (`A4A965C189287B99`) is `alloc; exec_end: max oC0, r0, r0`: it passes interpolator 0 on, so
   the CPU vertex estimator (which already runs the vertex shader for the clear's bounds) now
   records interpolator 0 when every vertex has the same one, and a transfer out of that range
   into another `k_8_8_8_8` target becomes a `ClearRenderTargetView` with it. 700-1,000 a second
   in heavy scenes. (The first build missed the `alloc` before the `exec` and forwarded none.)

**After** (`captures/20261215-033727-stoppages-fix123c`; `-fix123b` had no fight): split screen
70% busy, median 5.9 ms, p90 6.0, worst 7.27, dumps 91-93 and transfers 117 ms a second; crowd
shots 4.1-4.4 ms. Periods all at 116+ frames a second; frames over 1.5x the median 1,078 (1,119
before). Those late frames aren't GPU time: the GPU sits idle in part of each, so they come from
the CPU side (command processor or guest), a separate look. Screenshots of the split screen and
live play look the same as before (shadows, ice reflections, the penalty-box cards).

The SDK tree had the 1 s report (`gpu_time_log_ms`) and the per-frame line built but in no patch;
both are in 0009. Patches 0001-0009 applied to a clean SDK checkout give the working tree
exactly.

## 2026-12-15 (late morning): M4's shadow banding is ours, SDK patch 0010; an XMA crash, 0011

**What the game's shadow filter does.** Read from the ice shader's microcode
(`074E9B385595E074`, one of 62 with the filter) and its constants, logged from the draw with a
temporary SDK log line (removed): the 16 taps of the shadow map (slot 15, 768x768, point
filtered) are compared with the pixel's depth, then weighted, not averaged. With
`f = frac(coord * c253.x + c254.y)`, `c253.x = 768` and `c254.y = 0.5` (compiler literals), the
corners get `(1-fu)(1-fv)` and so on, the edges `(1-f)` or `f`, the middle four 1. That is a 3x3
bilinear PCF, continuous at 1x: each tap changes texel exactly where its weight is 0. M2's note
that the steps are the game's own, at 1x too, was wrong. (A RenderDoc capture of live play at 1x
came first; pixel history doesn't take the game's 2x MSAA targets and the shader search misses
most shaders, so the constants came from the log.)

**Why 2x bands.** At 2x the map is 1536x1536 and the taps (offsets in console texels since M2's
title default) are point samples of host texels. A tap changes host texel halfway through a
console texel, where its weight is anything but 0, so the result jumps there. Across a penumbra
that is a grid of stripes, which reads as banding or dither, and a stick narrower than a console
texel shows as 3-4 copies.

**Fix: `gpu.d3d12.draw_resolution_guest_texel_offsets`** (SDK patch 0010, off by default; title
default on). With unscaled offsets, a 2D fetch with offsets from a resolution-scaled texture
snaps its coordinate to the guest texel grid: `(floor(c * size) + k) / size`, with
`k = (floor(s / 2) + 0.5) / s`, the host texel at or just past the guest texel's centre and off
its edges. Four ALU instructions per fetch, emitted only in shaders with offset fetches and only
above 1x; the texture's resolution-scaled bit gates it at run time. The filter then reads the
2x map exactly as the console reads its 768 map (the 2x map's extra detail goes unused).

**Checked.**
- `scripts/shadow-filter-sim.py` runs the game's exact filter (weights, literals and the SDK's
  1.5/1024 offset rounding) on a skater blob and a thin stick rasterized at 1x, 2x and 3x, as the
  SDK sampled them before and with the fix (`out/interp/shadow-filter-sim.png`). Largest step
  between neighbouring receiver samples (16 a texel): 1x 0.021; 2x before 0.243 and 4,600 steps
  over 0.05; 3x before 0.313 and 5,798; 2x and 3x after 0.021 and none.
- In the game, at 2x: Play Now in a 2560x1440 window, option off and on
  (`captures/20261215-104545-win2x-guesttexel-false`, `-104954-...-true`), and Winter Classic
  (`captures/20261215-105911-mode-winter-classic`, `-110353-...`). Shadows look right with it on;
  at those camera distances the bands weren't plain to see either way, and frames can't be
  matched (the AI drifts), so the simulation is the measurement. Another window covered most of
  the "on" Play Now captures.
  (Correction, midday: those two Play Now runs rendered at 1x. The scale arguments reached the
  game joined into one, `'2,--gpu.resolution_scale_y=2,...' is not a 32 bit integer, so it is
  ignored`, so they compared 1x with 1x. The Winter Classic pair and the camera-cut runs were at
  2x.)
- Not done: a sharper option that runs the filter on the host grid (`getWeights2D` in place of
  the shader's `frc`, through the ucode filter, with scaled offsets), using the 2x map's detail;
  its penumbra would be half as wide.

**Crash: XMA divide by zero (SDK patch 0011).** The Play Now run with the option off crashed at
237 s, as a movie opened: `INT_DIVIDE_BY_ZERO` in `rexkernel`, `RingBuffer::SetReadOffset` from
`XMAContext::PrepareOutputRingBuffer`, from `XMAEnableContext`. The game kicked a context whose
output buffer was valid with 0 blocks; the ring buffer wraps offsets modulo the size. The
decoder's own check for 0 blocks came after that. `Work()` now skips such a kick like an invalid
buffer and logs it once. Not reproduced on purpose; the later runs (Winter Classic twice, the
smoke tests) didn't log it.

Smoke tests (boot, match) pass with both (`captures/20261215-111000-smoke.md`). Patches 0001-0011
applied to a clean SDK checkout give the working tree exactly.

## 2026-12-15 (midday): detailed shadows at 2x, SDK patch 0012

**What a tester saw.** Watching the camera-cut runs (2x, patch 0010 on), the tester asked about
"strange shadows". 0010 reads one host texel per console texel: smooth, but the console's coarse
768 shape on a 2x picture. Next to this morning's run of the same route the outlines were square
steps and legs and sticks smeared (`out/interp/shadow-before-now-2x.png`). Asked whether to keep
that shape or use the 2x map's detail, the tester chose the detail.

**The weights' 768 is a literal, in one of several places.** Each of the 62 shaders computes
`frac(coord * 768 + 0.5)`, but the 768 sits in different constants (`c253.x`, `c254.x`, `c255.x`,
`c246.z`, `c247.w`, `c253.w` ...) and reaches the coordinate in four ways: a vector `mul`, a
`mad` that adds the 0.5 too, two scalar `mulsc`, or `maxs` into the previous-scalar register then
`muls_prev`. Rewriting one instruction into a `getWeights2D` fetch fits only the first form, and a
fetch can't replace an ALU slot paired with another scalar operation.

**Fix: scale the size constant (SDK patch 0012, `nhllegacy.shadow_detail`, on by default).**
- SDK: `rex::gpu::SetShaderTextureSizeConstants(hash, fetch_constant)` next to the ucode filter.
  For a marked pixel shader whose texture is resolution-scaled, the D3D12 command processor
  multiplies each float constant component equal to the texture's guest width or height by the
  render scale on that axis as it builds the pixel constants buffer, logs each shader's scaled
  components once, and rebuilds the buffer when the size or scale changes.
- Title (`src/nhllegacy_shaderfix.cpp`): the ucode filter walks each pixel shader's control flow
  with the SDK's `rex/xenos/ucode.h` and marks it when one fetch constant has 2D fetches at all
  16 offset pairs of -1.5, -0.5, 0.5 and 1.5. Found by fetches, not hashes, so shaders not
  dumped yet (other arenas, modes) are covered.
- The weights then follow the host texels the taps read: the console's filter on the 1536 map.
  It covers 3x3 host texels, 1.5x1.5 console texels, so the penumbra is half as wide as the
  console's: sharper shadows, with the 2x map's detail.
- `gpu.d3d12.draw_resolution_guest_texel_offsets` (0010) stays, off by default, for the console's
  shape; the title default that turned it on is gone. With both on the shadows would band again.

**Checked.**
- Simulation (`scripts/shadow-filter-sim.py`, now with a detail mode): largest step between
  neighbouring samples 0.042 at 2x detail and 0.063 at 3x, two and three times 1x's 0.021 as
  the weights follow two and three times as many texels, and no jumps (steps over 0.05 times
  that factor). Before: 4,600 at 2x, 5,798 at 3x.
- Play Now at 2x in a 2560x1440 window (`captures/20261215-113839-shadow2x-detail`): 15 shaders
  marked, 11 drawn; each logged exactly one scaled component, 768 times 2, and it is the literal
  its microcode multiplies the coordinate by (`python scripts/shadow-ucode-scan.py --log
  captures/20261215-113839-shadow2x-detail/nhllegacy.log`: 11 OK, 0 to check). Close-ups of live
  play: soft edges, separate legs, no stripe grid.
- The same route with 0010's console shape (`captures/20261215-114341-shadow2x-console`, nothing
  marked): square texel blocks across every shadow. Side by side, zoomed 3x, skaters at the same
  distance (frames drift between runs): `out/interp/shadow-detail-vs-console-2x.png`. A stick's
  shadow can still show as two or three faint strands: the stick is about one texel wide in the
  map, the game's own aliasing.
- Smoke tests (boot, match; 1x) pass (`captures/20261215-114927-smoke.md`). At 1x the match
  marked 15 shaders and scaled none: the shadow map isn't resolution-scaled there, so nothing
  changes.

## 2026-12-15 (midday): what a camera cut costs

M4 took over M3's camera-cut hitches. Cuts go into `frame_csv` now (event `cut`: a = 1 turn,
2 move, 3 lens, 4 other; b = 1 for a stepped cut), the 5 s report counts cuts with a late frame,
and `scripts/cut-frames.py` lines late frames (over 1.5x the median of the 240 frames around
them) up with cuts.

- Stoppages at 2x, 120 fps, twice on one fresh shader cache (`out/cutcache`): first run 12 of 44
  cuts with a late frame (worst 35.5, 30.6, 24.0 ms), second run 7 of 45 (worst 17.5 ms). The
  worst are first-sight pipeline compiles; the rest repeat every time.
- They aren't GPU time. In the second with the 327 s cut the GPU was busy at most 7.15 ms a
  frame, but one frame took 18.6 ms from its first command list to swap; after each such cut
  the render thread waits 13-15 ms for the GPU once, against 5-8 ms.
- A temporary SDK log of each fast-readback wait (`READBACKDBG`, not in any patch) on the same
  route (`captures/20261215-115544-cuts-rbdbg`, 15 of 53 cuts late): 13 of the 17 late frames
  at cuts hold 11-22 waits, 0.2-4 ms each, 7-15 ms in all. Always the same ranges: three
  768x768 shadow maps (`1C022000`, `1C262000`, `1C4A2000`), the 640x360 and 320x192 scratch
  targets and the 1280x720 frames. Either they resume after 10-20 frames without rendering (the
  shot change) or a scene resolves a range more times a frame than before, so its later
  occurrences are new keys. Fast readback lets only resolves repeated every frame or two read
  the previous copy (patch 0002); the others drain the GPU, once per resolve.
- Next: defer those waits to the next point the CPU can see GPU progress and complete them with
  one drain (ROADMAP, M4).

## 2026-12-15 (afternoon): deferred readback waits, SDK patch 0013

**Change.** With `readback_resolve=fast`, a resolve not repeated every frame or two had to wait
for the GPU at once, draining it once per resolve. `gpu.xenos.readback_defer_waits` (on) queues
those and completes them all with one wait just before the game could see the GPU got past them:
a scratch register write, `MEM_WRITE`, `REG_TO_MEM`, `COND_WRITE`, `EVENT_WRITE_SHD`/`_EXT`/`_ZPD`,
`INTERRUPT`, `XE_SWAP`, a `WAIT_REG_MEM` that has to wait, or running out of commands. A slot still
to be copied isn't reused, and a later copy into the same range waits for the earlier one. The
temporary `READBACKDBG` log is gone.

**Measured** (stoppages, 2x, 120 fps, warm cache `out/cutcache`, back to back):

| | defer on | defer off |
|---|---|---|
| Cuts with a late frame | 10 of 51 | 12 of 51 |
| Worst frame at a cut | 24.6 ms | 25.3 ms |
| Resolves needing fresh data | 256 | 252 |
| GPU waits for them | about 100 | 252 |
| Readback wait over the route | 148 ms | 157 ms |

(`captures/20261215-121835-cuts-defer-on`, `captures/20261215-122552-cuts-defer-off`.) The
deferred readbacks are completed at scratch register writes (most), events and idle, 2-3 at a
time: the game fences right after a few resolves, so there's little to batch. The deferral is
correct and harmless (smoke tests pass, `captures/20261215-123334-smoke.md`) but isn't the fix.

**What a late cut frame is.** A temporary per-frame log of the command processor's time by step
(frames over 12 ms; `captures/20261215-124001-cuts-cpdbg`, the instrumentation is
`cpdbg-instrumentation.diff` there):
- Cuts at 236, 338 and 390 s (18-24 ms frames): 6.4-7.7 ms waiting on one readback drain (the
  10 s report puts it under "resolve readback"), and 3-4 ms in `UpdateBindings` for 3,000-4,900
  draws (crowd shots). Draw setup otherwise 1-2 ms, resolves under 1 ms.
- The first cut of a stoppage (180 s, frames of 93 and 129 ms): 36 and 87 ms in
  `RequestTextures`, first-sight texture loads, plus 16 ms of render target work.
- The many 16.7 ms frames with 13 ms of guest memory waits are the 60 fps stretches, not hitches.

So the remaining drain costs about 7 ms because the fence follows the resolves at once and waits
for a whole frame of queued GPU work. Removing it means completing the fence asynchronously
(ROADMAP, M4).

## 2026-12-15 (afternoon): async fences, patch 0013 part 2

**Change** (`gpu.xenos.readback_async_fences`, on; folded into patch 0013). When deferred
readbacks are due, the command processor ends the submission and hands them to the readback copy
thread instead of waiting: the thread waits for the GPU's fence, copies them into guest memory,
and only then makes the writes that followed visible. A scratch register write (its register
value, which the title reads as a register, and its memory writeback), `MEM_WRITE` and
`EVENT_WRITE_SHD` are queued behind the copies while any are in flight. `REG_TO_MEM`,
`COND_WRITE`, `REG_RMW`, `EVENT_WRITE_EXT`/`_ZPD`, `INTERRUPT` and a `WAIT_REG_MEM` on a register
wait for the queue first. Swaps and running out of commands only hand off. The deferred
readbacks' slots are kept from reuse and eviction until copied.

**Measured** (stoppages, 2x, 120 fps, warm cache, back to back;
`captures/20261215-125301-cuts-async-on`, `captures/20261215-130010-cuts-async-off`):

| | async on | async off |
|---|---|---|
| Command processor's readback waits | 0 ms | 130 ms |
| Cuts with a late frame | 9 of 50 | 14 of 44 |
| Worst frames at cuts | 21.7, 14.6, 14.5 ms | 22.7, 18.9, 18.2 ms |
| Waits for a queued fence write | 0 | - |

The 21.7 ms cut is the first of a stoppage (first-sight texture loads). Frame time median 8.30 ms
and p99.9 16.2 ms, as before. The off run had fewer 60 fps replay stretches (44 cuts), so its
count of frames over 12.5 ms isn't comparable.

**Smoke tests pass** (`captures/20261215-130742-smoke.md`); the match handed 61 batches to the
copy thread with 194 fence writes queued behind them and never had to wait for one.

**Left at cuts:** first-sight texture loads at a stoppage's first cut, and 3-4 ms of
`UpdateBindings` in crowd shots of 3,000-4,900 draws.

## 2026-12-15 (afternoon): the new logo on the press start screen, in the intro and on the main menu

The user's logo (`assets/boot/title-logo.png`, NHL Ultimate Legacy Recomp) replaces the Legacy
Edition logo on the press start screen and at the end of the intro movie that leads to it. The
arena, the movie and the screen's animation stay as the game has them. A first pass also put
the user's clouds behind the press start screen; the user wanted only the logo, so that went.

**The press start screen** is `03_pressstart.big` in cacheboot.big: an APT movie with four
images. File "2" is the arena (2048x1024 DXT5, the language select's layout). File "4" is the
logo (512x512 DXT5, straight alpha); its geometry (file "5") is a quad from (-2.2, -1) to
(473.8, 364) with a texture offset of (2.2, 1), so it shows texels 0-476 x 0-365 at 1:1, and the
old logo filled 476x327 of them (its banner runs off the quad's right). Files "7" and "10" are a
small mark and a glow that sweeps the top right. No other XPR2 in the game data has file "4"'s
texels (many 512x512 player portraits share its header, so the hash decides).
`pressstartlogo.big` in cache.big is an NHL 12 leftover. The logo goes in through the APT image
hook, now a table (`kReplacements` in `src/nhllegacy_bootart.cpp`). The new logo's aspect
(1.555) is nearly the old one's (1.563): fitted to the old box less 4 px a side (468x301),
centred where the old logo was. Its RECOMP line is navy, made for white, and vanishes on the
dark arena: the user chose light silver for it, applied at build time (the PNG is unchanged).

**The intro** is `ealogo.vp6` (cacheboot.big, 365 frames, 1280x720): the EA logo, black, then
the arena coming up in steps with the old logo (a black silhouette from frame 178, brightening),
a cut at frame 290 to the full arena, which is exactly file "2" (the "plate"; BT.601 TV range
puts it within 1.5 levels of the movie), with the old logo at full strength, and at the end a cut
to the press start screen. The logo there is file "4" at (400.75, 116.25), fitted to the movie.
So inside the logo's box each frame is `F = B (1 - alpha a_old) + ab L_old`, and with
`B ~ g plate` that is linear in (g, g alpha, ab): least squares per frame fits every frame from 178
on within 1.2 levels. The swap, on a copy of each decoded frame in the VP6 frame-ready hook
(`src/nhllegacy_vp6.cpp`; the decoder's frame is its next frame's reference, so it is never
touched), recovers B where the old logo lets at least 15% through and uses `g plate` where it
doesn't, then draws `B (1 - alpha a_new) + ab L_new`, in the decoder's centred YUV.
`scripts/make-boot-art.py` builds the model (`assets/boot/intro-logo.bin`, 1.8 MB: per-frame
values and fingerprints, and the box's plate, old logo, taken from the movie's own full-strength
frames, and new logo), decoding the movie with ffmpeg; it checks the swap on the full-strength
frames against the plate with the new logo (0.22 levels off). Before touching a frame the game
checks 8 region means against that frame's fingerprint, so another movie or version is left
alone. The copy is shared like the smoothing's states, so a close during a frame can't free it
under the player. The 60 fps smoothing builds its in-between frames from the swapped frames.

- Booted in the background from a worktree build (`captures/20261215-135714-intro-logo`, a shot
  a second through the intro): the title logo replaced at load, the intro swapped from frame 178
  with no fingerprint misses on the game's own decoder, and the movie still smoothed to 60 (365
  frames, 0 repeats). By eye, brightened: the silhouette and the brightening steps show the new
  logo and nothing of the old; after the cut the movie and the press start screen match, so the
  cut to the title stays seamless.
- The model holds the game's own pixels (the arena and the old logo, from the movie), so it is
  not in the repository: `make-boot-art.py` writes it to `generated/boot-art/intro-logo.bin`
  (git-ignored, built from your copy of the game like the recompiled code), and CMake embeds it
  when it exists (configure again after building it). Without it the intro keeps its logo.
  Everything in `assets/boot/` is built from the user's art alone (plus each texture's 0x60-byte
  format header).

**The main menu** (`menu.big` in boot.big, the frame every front-end menu shares) has the old
logo over the Stanley Cup: file "118", 512x128 DXT5 with alpha, on shape 119, whose quad shows
texels 0-300 x 0-100 at 1:1 with texel (0, 0) at (86, 210). The old logo is wide and the user's
is stacked, so the script lays the user's four bands out the old way (the EA circle beside NHL
and the shield, the banner under both, RECOMP under that): the user picked that of two layouts
and asked for it a little bigger than the quad's texels allow, 292 px wide. So the movie's one
place record for shape 119 (Apt data 0x4000: depth 4, matrix [1 0 0 1 | 17 149.35]; nothing
moves depth 4 later) gets a = d = 1.1744, written when the movie's Apt data is relocated after
loading (the exit menu's relocator hook also calls `BootArtMovieLoaded`), after a byte-for-byte
match of the record and the one before it (bar their name pointers). Only the scale: a first
try also moved the translation, and the game drew the logo 28 px right of the plan, exactly at
the old translation (the instance keeps its own position). So the quad grows about the shape's
origin, texel (17, 24) at (103, 234), and the texture places the logo: centred on the cup's
axis (x 231.5, the old logo's centre too) and at y 264.5, 5 px under the old centre (higher
needs texels above the quad). DXT5 round trip 28.2 dB: the small RECOMP text costs it.
The logo now reaches the busy spinner left of the old EA circle while it shows; the user is
fine with that (it goes soon after the menu opens).

- In game (`captures/20261215-142551-menu-logo`, the boot route at 1x): the record scaled and
  the texture replaced at load; the main and play menus show the logo centred on the cup.
- At `resolution_scale` 2x2 the menu's logo shows a comb on the EA letters and fine edges
  (alternate pixels take the next texel row). The old logo does too
  (`captures/20261215-140551-cuts-heaps/00-play-menu.png` against its texture: 11.4 levels off,
  where the 1x reference is 1.5 off), so it is the 2x path for UI textures, not the logo.
- Smoke: the boot test's `2-title`, `4-main-menu` and `5-play-menu` references have the old
  logo: rebuild the boot reference.

## 2026-12-15 (afternoon): the new logo in the rest of the game

The user asked for the old logo to go wherever the game shows it. Three sweeps of the game data:

- **APT textures** (every XPR2 in every movie of every archive: 29,600, all decoded): SIFT
  against the old logo's three layouts (stacked, wide, the banner alone), each hit checked by
  eye. Besides the press start screen and the main menu, the old logo is in 17 more files
  (16 distinct textures: the scenario mode description's files "17" and "20" are one texture),
  and the Games on Demand splash (below).
- **Movies** (the 49 .vp6): only `ealogo.vp6`, the intro (done). `attract_eng`/`attract_fre`
  and `newfeatures` end on the NHL 15 logo, a different logo, left alone.
- **Render textures** (.rx2: chunked LZX around RenderWare 4 rasters; 25,025 of 29,171 rasters
  decoded and searched, the rest normal maps and tiny ones): only the game's own boot splash
  (boot.big `texlib_0`/`texlib_5` 1280x720 and `texlib_1`/`texlib_6` 640x480 DXT1, the old
  clouds with the stacked logo), which the user's splash already covers from launch until the
  language select, so it is left alone. Other old logos there (NHL 13 in `texlib_3`, the
  "EA NHL14" and "EA NHL" board ads in the arenas) are other games' logos.

`make-boot-art.py` builds the 16 (its table `ELSEWHERE`), and the same APT image hook and table
(`kReplacements`) swap them in at load. The new logo takes the old one's place: stacked where
it was stacked, else in the main menu's wide layout, fitted inside the old logo's box. Three
ways, by what is around the old logo:

| Texture (movie, file) | Size | How |
|---|---|---|
| scenario mode description (`subscreenscenariomodedescription` "17") | 512x512 DXT5 | clear, stacked |
| dynamic message (`subscreendynamicmsg` "15") | 256x256 DXT5 | clear, stacked |
| coach graphic (`coachgraphic4` "2") | 512x256 8888 | clear |
| Reebok (`reebok02` "2") | 512x128 8888 | clear |
| sim intervention (`simintervention` "65") | 256x128 DXT5 | clear |
| HUT tutorial, English and French (`tutorial_0` "4", "6") | 512x512 DXT5 | keep |
| game manual covers, 7 languages (`igm_01` "2"-"14") | 1024x1024 DXT5 | paint |
| world map (`1_4` "2") | 1024x512 8888 | paint |
| HUT pack card (`packs_category_0_en` "2") | 256x512 8888 | paint |

- **clear**: the texture is the old logo alone on transparency, so the new one is the user's
  logo alone (`assets/boot/`, committed, like the title and menu logos).
- **keep**: the old logo sits on transparency beside other art (the HUT tutorial's shield): its
  texels go transparent, then the new logo is drawn.
- **paint**: the old logo is on a picture: its texels are painted over from around them (OpenCV
  inpaint, Telea), then the new logo is drawn. RECOMP is the user's navy on the manual's light
  grey and light silver elsewhere.

The keep and paint textures hold the game's own art, so they go to `generated/boot-art/` (never
committed) and CMake embeds each when it is there (`NHLLEGACY_ELSEWHERE`; the configure names
any it lacks, and those stay the game's). The old logo's texels are found by fitting the main
menu's old logo to the texture (SIFT, a similarity transform by RANSAC: 27-125 matches, scales
0.52-2.20), and its alpha warped over. The 8888 textures are tiled 8in32 (B G R A per 32-bit word
before the swap); the script reads and writes both formats. The hook now hashes a texture once
even when several entries share its header (the manual's seven covers do).

In game (the worktree's Release build, 1x, on a copy of the saves):

- `captures/20261215-145311-logo-elsewhere` (Play Now to the opening lineups): the loading
  screen's "What's New!" panel loads the dynamic message subscreen; `NHLLEGACY_MESSAGE_LOGO`
  replaced, the stacked logo clean on the panel.
- `captures/20261215-145649-logo-manual` (main menu, then Back: the game manual):
  `NHLLEGACY_MANUAL_3` replaced (the English cover is file "6"); the cover shows the new logo,
  RECOMP in navy, the painted gradient unbroken.
- Not reached: the scenario mode description (a loading screen subscreen for scenario modes),
  the coach and sim intervention graphics, the Reebok ad (the jersey code unlock screen) and the
  world map. HUT's tutorial and pack card need EA's servers (`docs/HUT-SPIKE.md`). All go
  through the same match on header and texel hash as the two above.

The Games on Demand splash (`ddpsplash.big`, the light-theme stacked logo on ice) is loaded only
when the press start script's `gIsDDP` is set (the digital edition's welcome): every boot run so
far shows the arena press start screen, never this, so it is left alone.

## 2026-12-15 (evening): the logo art from the player's disc

The user wants new users to get every logo change, and the launcher (M6, which comes with the
full Dock UI work) to build the art when it builds the game. The art that holds the game's own
pixels (the intro's model and the 11 textures where the new logo sits on the game's art) was
embedded in the exe when present, so a test package built here would have carried it, though
the package promises no game files. Now:

- **The exe holds only the user's art** (`assets/boot/`: the splash, the clouds, the title, menu
  and five more logo textures). CMake embeds those nine and nothing else.
- **The game's art is read at boot** from a `boot-art` folder beside the game files: beside the
  folder or disc image `title.game_root` names, so `game\boot-art` in a source checkout and
  `boot-art` next to the exe in an install with a `game` folder. Each file is named after its
  resource (`manual-1.xpr`, `intro-logo.bin`); a missing one leaves that place as the game has
  it. The lookup (`BootArtFile`) runs once per file, from the APT loader's and the movie
  decoder's first use, under a lock since both can come first.
- **`setup.ps1` builds it** (step 2) from the player's dump: `make-boot-art.py --game-art-only`
  writes only that folder and leaves `assets/boot/` alone, in 7 s here. It finds Python 3.10+
  (the `py` launcher, else `python`, not the Store's stand-in), installs
  `scripts/requirements.txt` with pip when numpy, Pillow or OpenCV is missing, and warns and goes
  on without Python or ffmpeg (no ffmpeg: only the intro is skipped). `-SkipBootArt` skips it.
- **The launcher will do the same** when it builds the game (ROADMAP, M6 and Dock UI). On a
  player's PC it can't need Python or ffmpeg; the disc is checked by hash, so every PC gets the
  same art.
- Test packages carry none of it: on a tester's PC the title, main menu, loading screen message
  and the coach, Reebok, sim and scenario graphics have the new logo; the intro, the manual, the
  world map and HUT keep the old one until the launcher builds the art.

Checked: the setup step on its own (through `py`, 12 files), the script without ffmpeg (11
files, intro skipped), the full build (the committed assets byte for byte the same), and the
worktree's Release build, whose resources are the nine.

## 2026-12-15 (night): resolve readback at 2x and 3x, SDK patch 0018

Autoplay's shots at 2x had a comb on everything: every second column a row out. What's on screen
was always clean (RenderDoc's capture of the main menu at 2x), so it was the CPU's copy of a
resolve, which autoplay's shots and the game's readbacks (the equipment colours at load) both
read.

- **Cause.** The SDK's `resolve_downscale.cs.hlsl` turns a resolution-scaled resolve back into
  guest pixels for the CPU. It read each guest pixel's `scale_x * scale_y` host pixels as one
  block. The scaled resolve shaders (decoded from their DXBC) write host pixels in groups of 16
  bytes on one row: 8 pixels at 8 and 16 bits, 4 at 32, 2 at 64. A guest group's host groups
  sit column-major (host group column * `scale_y` + host row) at the guest group's address
  times `scale_x * scale_y`. At 2x and 32 bits, sample 1 of a guest pixel was the next guest
  pixel's top-left and sample 2 this pixel's bottom-left, so every odd column took the pixel a
  row down and one to the left.
- **Fix (patch 0018).** The shader now finds the host group and the pixel in it. A model of the
  layout reproduced the old broken shot, and a simulation of the new formula read the right
  host pixel in all 40 cases (every pixel size at 2x2, 3x3, 2x1, 1x2 and 3x2). The first build
  was worse: fxc compiled `(offset & mask) >> size` into a `ubfe` of the mask's width, which
  kept the bits above the group. Shifting first, then masking, gives the right width.
- **Checked** (`to-main` route, the main menu): at 2x the shot now matches a point downsample
  of RenderDoc's frame, mean error 2.3 of 255 (4.5 before, 11.6 with the first build). The
  doubled EA SPORTS badge and the jagged logo edges are gone
  (`captures/20261215-205830-comb-fixed2-2x`). 3x looks clean (`-211251-comb-fixed2-3x`). At 1x
  the shader doesn't run.

## 2026-12-15 (night): equipment colours with fast readback, SDK patch 0019

After the low-latency hold, runs at 1x showed green goalie pads and helmets in the wrong colours
(the user, several runs). The equipment textures are built at load on the GPU and read back by
the CPU through resolves (see 0002 and 0007), and `readback_resolve` fast gives the CPU the
previous copy of a resolve it counts as steady instead of waiting.

- **Cause.** Fast counted a range as steady when it was last resolved 1 or 2 frames ago. An
  instrumented SDK logged each resolve's range and gap: in the pre-game the game builds each
  player's equipment textures one after another in the same scratch range, one every 2-3 frames
  (1030C000: gaps 0, 2, 2, 2, 2, 2, 3, 2). Every gap of 2 passed as steady, so the CPU took the
  previous player's texture: 18 such resolves at 1x. With the hold the gaps were mostly 2; before
  it mostly 3, which waited, so it showed less often (the build from before the hold also had
  Quick's blocker wrong).
- **Fix (patch 0019).** Steady now means resolved in each of the last
  `gpu.xenos.readback_steady_frames` frames (default 2); once steady, a frame without it (gap 2)
  doesn't start the count again. A strict version (gap 1 only, 8 frames) tripled the waits and
  bunched them at camera cuts (160-184 in bursts, about 20 ranges each starting again), hence
  the setting and its short default. The readback stats line gains a 1-2 frames column.
- **Checked** (`equipment` route, the LA-MTL save copy, 1x, 60 fps): Quick's and Price's pads and
  blockers and every helmet in the lineup are right with 1 and 2
  (`captures/20261215-221103-equip-1x-steady2`, `-221540-equip-1x-steady1`). Whole route with 2:
  154 waits, 16 late frames of 14,413, 1 of 28 cuts with a late frame (1: 100 waits, 14 of
  14,422). At 2x, 120 fps in play every range repeats every frame:
  11,948 readbacks steady, 12,271 with the old rule.

## 2026-12-15 (night): frame rate 144

The probe for frame rates past 120 (`scripts/routes/rate-probe.txt`, 1x, the user's 144 Hz
display): at `--gpu.vblank_rate=144` the HUD clock and play kept normal speed, 66,768 game frames
in 8 minutes (139 a second with menus and loads), 585 late. At 240 the game managed 154 a second
and 2,852 frames came late (3.9%). The user chose a fixed 144 and dropped 240, an unlocked rate
and a VRR cap.

- **Built.** `nhllegacy.frame_rate=144` (Frame rate 144 in the menu). `TargetHz` gives 144 only
  when it's asked for and the display is at a multiple of 144 Hz, or VRR at 144 Hz or faster;
  elsewhere the game runs as at 120. With `refresh_rate` it keeps a 144 Hz display as it is and
  switches a 165 or 240 Hz one to 144 Hz if it can. The overlay's target follows the rate the
  game really runs at, and the session totals count periods at 144. At 60 and 120 nothing
  changes.
- **Checked** (`captures/20261215-211435-rate144-2x`, 2x, a match): 70 of 72 five-second periods
  at 144 fps, 105 of 50,828 game frames late, 3.7% of shown frames stayed up 2 refreshes. Every
  run since (60 and 120) used this build.

## 2026-12-15 (night): choppy cutscenes at 60 fps

At 60 fps the pre-game cinematics stuttered: about once a second a pan jumped ahead and then held
for 3 frames. 120 fps was smooth. With `nhllegacy.smooth_cutscene_camera=false` the camera stepped
at an even 30 Hz and looked fine, so it was the smoothing (12-14), which had only been tuned at
120. It went unnoticed until tonight because nearly every run before 20:27 was at 120 fps; the
equipment and comb runs after it used the default, 60.

- **Cause.** Logic steps come about 30.5 times a second: at 120 fps every 3 or 4 drawn frames, at
  60 every 2 and about once a second after 1. A stream (the camera views, each player's skeleton)
  that changed within 1.5 frames of its last change was taken for live play: its history was
  dropped and the raw value shown, a step and a bit ahead of the blended picture, and the next
  change (2 frames later) went back to blending from the dropped point, which held until the
  delay caught up: the jump and the 3 held frames. Separately, the step clock took any change
  within half a step (16.4 ms) of the last as the same step seen by another stream, and one
  frame at 60 (16.7 ms) is more only by frame-time noise; merged, a step showed late and the
  next held.
- **Fix** (`nhllegacy_hooks.cpp`). A stream turns live after 3 quick changes in a row and back
  after 2 slow ones in a row (`ChangeRate`). Each stream remembers the last step it reported, so
  its own next change is always a new step; another stream's change within the larger of half a
  step and 1.5 frames is the same one.
- **Checked** (`cinematic` route, 1x, 60 fps). Mid-pan stalls of 2+ held frames between moving
  frames, before: 4 (`captures/20261215-223836-cine60-now`), 6 (low_latency off), 5 (the worktree
  build from 15:34), 4 (smoothing on, 23:07). The jump-then-3-held pattern was 3-5 of them per
  run. After: none of that pattern in `-231949-cine60-fix` or `-232541-cine60-fix-lamtl` (the
  LA-MTL save copy); the stalls left are at cuts, among them a 10-frame freeze before one cut
  that every run has, smoothing on or off. The user watched both fixed runs: no chop. At 120
  (`-233135-cine120-fix`) the same stalls as the old code's run (`-223231-cine-now`): the intro's
  fast camera and a cut chain in c04.

## 2026-12-16: the 12-16 test build, a DualSense, and VRR on the user's display

**The build.** `NHLLegacyRecomp-test-20261216-f494c216` (`out/package`), from `m4-pc` at `f494c21`
(the patch notes and tester README on top of `46aa952`), SDK patches 0001-0019. Another session
had uncommitted work in `src/nhllegacy_frametime.cpp` and was running the game from the shared
build folder, so it was built in a detached worktree (`E:\Dev\nhl-legacy-pkg`: `generated/` copied,
`game/` and `tests/reference/` linked, `dock-ui` copied without its `.git`), 1 min 35 s. The SDK
install was checked first: a clean SDK tree with the 19 patches applied matches the blur tree
(one file differs only in line endings), and RelWithDebInfo had nothing to rebuild.

- **Smoke tests.** Match passed (`captures/20261216-pkg-smoke/20261216-001150-smoke-match`).
  Boot failed on 4 of 5 shots against the 12-14 references: the new logo on the title, autosave
  and menus, the main menu's EXIT GAME item, and the Play menu's featured game, which follows the
  date (SJ-MTL 15/12 then, LA-MTL 17/12 now). The shots were right by eye, so the boot
  references were rebuilt from 3 runs of this build (the user agreed; the old ones are in the
  session scratchpad), and boot passed (`-002336-smoke-boot`, worst block 2.5 of 12). The
  featured game will make the play-menu shot fail again on another day.
- **Sharing the game.** Only one copy runs at a time (`autoplay.ps1` refuses a second), and the
  present-stall session's runs (`stall1`-`stall3`) took the slot twice; the user paused it.

**The pad** (the user, DualSense, `captures/20261216-002910-user-vrr-dualsense`). The menu saw
no pad at start and read the DualSense through SDL 2 s later ("PlayStation buttons").
Create+Options held 1 s opens and closes the menu, Circle closes it, every tab works with the
D-pad and the left stick, L1/R1 switch tabs, the hints show PlayStation symbols and switch to
keyboard/mouse and back, and the game ignores the pad while the menu is open. No bug found.

**VRR on the user's display** (RTX 4080, 3840x2160 at 144 Hz, G-Sync, fullscreen, 2x, same run):

- **Probe.** "frames already reach it evenly (20% of 496 on its fixed 6.94 ms refreshes; VRR
  ...), so it stays at 144 Hz", 10 s after boot. The display never changed mode.
- **Vblank lock.** Off 7 ms later: "the display uses VRR (G-Sync or FreeSync)".
- **Frame rate.** Changed once each from the menu: 60 (menus, 60.0 fps after boot), 120 at
  00:29:42 (menus, 120.0 in 13 of 15 periods; the first after the change and a load), 144 at
  00:30:57 for the whole match (21 minutes). 60 and 120 in a match weren't played.
- **144 ran at 138.** The guest vblank ran at 144.0 a second, but game frames and presents held
  138.0, with 3.3 s of every 5 s inside Present (each about 5 ms). The user has NVIDIA's Low
  Latency Mode on Ultra, which with G-Sync caps a 144 Hz display at 138 (Reflex does too). So 6
  vblanks a second pass with no game frame, present to screen is 4.8 ms (0.2 at 120), and about
  5% of frames count as up for 2 refreshes (`on the display` 131/s against 138 presented; the
  bookkeeping may not hold under VRR). Input to screen 18.0 ms median. The session totals
  counted these periods as 144. Periods under 137: 22 of 255 (worst
  97 fps, longest frame 49 ms); 178 camera cuts, 76 with a late frame. The user found it smooth.
  ROADMAP has the choice (guest vblank at the cap, 144 on VRR only above 144 Hz, or leave it).
- **Shadows.** The user saw no lined shadows on the goalie in this match at 2x (the 12-15 report
  was at 1x).

## 2026-12-16: the game's own button prompts follow the pad

M4 item "The game's own button prompts match the pad". The list and its results are in
[BUTTON-PROMPTS.md](BUTTON-PROMPTS.md).

**Where the prompts come from.** A sweep of every texture of 128 px or less in the archives found
the button art: 41 small movies in `boot.big` (`a.big`, `lb.big`, `start.big`, `las_u.big` ...).
Each is one XPR2 texture of 32x32 to 64x64 DXT5, stored as 0x60 header + 16 KB of tiled texels,
with a shape file that maps it. `cache.big` has the same copies. The other small pad pictures
(`stdcontroller.big`, `nhlcontrollers.big`, the `controller_360.big` diagrams) are controller
drawings, not prompts.

**The art.** `scripts/button_prompts.py` ports the 3 on 3 port's prompt tool (the user's MIT
code) from RW4 to XPR2. It keeps the game's outline and fills in our glyph:
- PlayStation: the four shapes, L1/R1/L2/R2, L/R for the sticks (also L3/R3), and marks for
  OPTIONS, Create and Home (31 textures).
- Switch: B/A/Y/X by position, L/R/ZL/ZR, plus, minus and Home (11 textures).

Only the 4x4 blocks that changed are re-encoded. Setup builds `prompts-playstation.bin` (511 KB)
and `prompts-switch.bin` (181 KB) into `boot-art`. They hold the game's pixels, so they are never
in the repo or a package.

**The swap** (`src/nhllegacy_prompts.cpp`).
- The APT loader hook already sees every XPR2 (boot art). A button is known by its header and the
  hash of its texels. Its texels are replaced before the parser copies them.
- The parser (`sub_82748A20`, hooked) copies the texels into a 4 KB-aligned block and returns the
  texture header. Word 1 of the fetch constant, masked to 0xFFFFF000, is that block in the
  0xE0000000 view; that copy is what the GPU reads.
  - Two wrong turns first: re-checking the XPR2 after load (the GPU never reads it), and masking
    to the physical address + 0xA0000000 (that view is 0x1000 off: hash mismatch).
- On a pad change, every remembered block is checked against the hash we left there and
  rewritten. The SDK's shared-memory write watch invalidates the cached texture, and the next
  frame shows the new art: no SDK patch.
- Blocks whose hash no longer matches (unloaded movies) are forgotten. The list is pruned at 128.

**Words.** A temporary hook logged every id the string service looks up (`sub_8296B2A8`: what
ION_Localization and the C++ screens both reach). That covered 396 ids in a practice run and 120
in the front-end walk. Only `PressStart` ("Press START", the loading screens' footer) names a
button. The hook now writes "Press OPTIONS" / "Press +" for it. The title's "PRESS START" is not
a string: the title movie loads a picture (`artAssets/pressStart/...`).

**The setting.** Controls > Button prompts: Automatic, Xbox, PlayStation, Switch
(`nhllegacy.button_prompts`). Automatic follows `NotePad` (the F1 menu's pad-kind test, by SDL
type). Before anything is pressed, the first pad connected decides. Keys count only with
`hid.mnk_mode` (Xbox prompts). The F1 menu's own hints follow the same choice.

**Checked** (all with PlayStation forced unless said):
- **Live switching** (`menu_script` `pad ps` / `pad switch` / `pad`, `20261216-033648-prompts-live4`):
  the PLAY menu footer goes LT/RT, L2/R2, ZL/ZR, LT/RT on the frame after each switch. 6 textures
  rewritten each time.
- **Walks:** the front end, Play Now's set-up, loading, the pause menu (`-034459-prompts-ps`),
  Be a GM (`-034950`), Create Pro / Be a Pro (`-035727`), practice (`-040718`) and a fight
  (`-041218`). Every icon prompt is PlayStation, including the on-screen keyboard and the fight
  HUD. No prompts in live play.
- **"Press OPTIONS"** on What's New and Starting Lineups (`-044205-mode-training`).
- **The setting:** set to PlayStation through the menu with a scratch config (`-044747-persist1`,
  saved as `button_prompts = 'playstation'`). After a restart with that file, the main menu showed
  L2/R2, R and square (`-044913-persist2`).
- **Smoke, Xbox (Automatic, no pad):** match passed (`20261216-045246-smoke-match`). Boot failed
  on the main menu and PLAY menu shots (`-045057-smoke-boot`, worst blocks 94 and 207 of 12).
  - The prompts in those shots match the reference: A, LT/RT, RS, X.
  - The failed blocks are the animated background (ribbons, the Canadiens logo), the footer bar,
    the EATRAX song and featured text, and the coin count / REDEEM COINS, which the reference
    doesn't have. That is the menu's own changing content, as on earlier days.
  - Not rerun on the base build to prove it.
- **60 and 120 fps:** prompts are textures swapped at load and on a pad change, with no per-frame
  work. The walks ran at the default 60.

**Left.**
- Three pictures still show Xbox: the title's "PRESS START", the practice rink's "LS"/"RS", and
  the Xbox 360 controller pictures on Select Teams and Select Jerseys.
- Shootouts weren't reached (only an online route).
- Switch is untested on a real pad.
- A real switch between the DualSense and the Xbox pad mid-menu.

**The user's DualSense check, later the same day.**
- First try: the game crashed. It was started without its output kept, so no log or dump. The
  settings file was changed at 9:49 (2x scale, FXAA, 144 fps), so a settings restart may also
  have been taken for a crash.
- Likeliest cause: a pad switch rewrites every texture it swapped earlier. When the game frees
  one, the SDK takes the pages away (no access), and the next switch's read or write faults.
  The walks never covered it: every switch said "0 unloaded".
- Fix: each read or write of a loaded texture checks its pages first (`VirtualQuery`) and catches
  an access fault in case the game frees it in between. The SDK's write watch still runs first.
- A repro walk switching every 25 s (`-095835-crash-repro`) didn't crash. It switched 20 times,
  15 textures each, none freed. The user changed the render resolution mid-run, and the game
  restarted itself.
- Second try, fixed build (`-100814-user-dualsense`): the glyphs show PlayStation and nothing
  crashed. The DualSense was the only pad, so nothing switched.
- Live switch on the fixed build (`-101418-prompts-live-fix`): switches rewrote 1, then 3
  textures, 0 skipped. The user's DualSense was still connected and set PlayStation again within
  20 ms of each simulated Xbox press, so the scripted Switch step didn't show.

## 2026-12-17: the lined shadows in cutscenes were ours, SDK patch 0020

The M4 item from 12-15: thin dark lines across the goalie in the team intro's spotlight shot, at
render scales 1x and 3x, not 2x. Route: `cinematic.txt` cut after burst c04 (the goalie shot);
the runs line up by the spotlight flash (the first frame whose crop is brighter than 130 on
average), and a score counts thin dark vertical dips in the goalie's crop 8, 10 and 12 frames after
it (clean about 17.7k at 1x, lined about 20k).

**Bisect at 1x** (`captures/20261217-*-goalie-1x-*`). Lines with `half_pixel_offset=false` too,
so the half-pixel theory was wrong. Clean on the ROV path, and clean with the five EDRAM settings
of 0006 and 0009 all off. One off at a time: still lined with each one off except
`dump_sample0_only` (17.8k). A RenderDoc capture at 1x: the 768x768 4x D24S8 shadow maps
(3 a frame, each resolved with a depth clear, one dump of a single 4x target each). The copy
reads only sample 0, and the dump shader's math is right.

**What reads the stale samples.** Writing sample 0 into every sample slot (every thread loading
sample 0 of its own pixel) was clean. Sample-0 dumps of only the 4x targets, or of only the 2x
ones, were each clean too; only both together drew the lines. The 4x shadow maps (tiles
0-1920, 20-tile pitch) and the 2x scene depth (tiles 736-1456) share EDRAM, so something later
reads samples that one target's sample-0 dump left stale from the other. Which reader wasn't
pinned down: every resolve in a traced frame had its dump first.

**Fix, SDK patch 0020.** The sample-0 dump still loads only sample 0 (a quarter of the threads
for 4x), but stores it into all the pixel's samples. Also, a target with more samples than the
resolve is now dumped whole: a 1x resolve over a 4x target reads its samples as pixels (17
such dumps in a traced frame, 8x23-tile 4x targets beside 1x ones). The goalie shot is clean at
1x (17.8k), 2x and 3x (19.0k to 18.3k) (`captures/20261217-goalie-compare/fixed.png`,
`fixed-3x.png`).

**Cost.** Dumps 58 ms a second in the goalie cutscene at 2x 120 fps both with the fix and with
the setting off (`*-goalie-2x-gpu-fix`, `-off`). The stoppages route at 120 fps 2x
(`*-stoppages-s0fix`, `-s0off`): heavy seconds about 50% busy, dumps 60 and 58 ms a second,
frame median 4.1 ms both, none over 8.33 ms; no fight in either run, so no split screen. 0009's
saving was in the stores it skipped, and that's what drew the lines, so it is gone: the split
screen's dumps go back toward the 150 ms a second they took before 0009.

## 2026-12-17: present stalls don't come on an idle PC; the 66 ms menu hitch is gone

**Present stalls.** The 12-16 watcher samples (`captures/20261216-00*-stall1..3`) were all one
stall per boot, 400-470 ms, about 5 s in, while the boot splash was up. The splash is the game's
only overlay dialog, and only while one is open does the SDK's present loop wait for the UI
thread (`UISystem::DrawOverlays` > `RunSynchronous`). The UI thread was in SDL's
`WIN_PumpEvents` > `PeekMessage`, handling a message sent to its window: DefWindowProc >
uxtheme > `SendMessageW`, nested once, blocked in `NtUserMessageCall`. Only the UI thread owns
windows in the process (listed with `EnumThreadWindows`), so it waits for another process.
Today, with the PC idle, there was no stall in 7 runs: 3 boots, the 12-15 cuts route (stalls of
0.3-2 s at 58-235 s then) warm and with an empty shader cache, and 2 stoppages runs. The
watcher now also hooks the UI thread's sent messages (`WH_CALLWNDPROC` and `WH_CALLWNDPROCRET`)
and logs which ones it is inside during a stall; the next stall on the user's own desktop says
which message.

**The 66 ms menu hitch** (12-12: one 66 ms frame every 6-13 s on the 30 fps Play menu). On
today's build the Play menu held for 130 s at frame rate 60 and at 120 with no frame over 1.4x
the median (`captures/20261217-*-menu-hold-60`, `-120`, `scripts/long-frames.py` from 85 s).
The menu now swaps at the set rate. Closed.

## 2026-12-17: the replay wipe's 235 white is the game's own

Parked since 12-08: the alpha wipes (`transition_replayout`, `transition_eas`, `replaywipe`)
show the movie's 255 white as 235, as if squeezed into TV range, while the 1280x720 transition
shows full range.

**Catching the wipe.** The wipes play at stoppages, at a different time in each run. A new
test setting, `--nhllegacy.vp6_rdcapture=<w>x<h>:<frames>`, asks RenderDoc (when attached) for
a capture of the next frame when a movie of that size decodes one of those frame numbers, at
most 6 a run, into the autoplay dir. The stoppages route under `renderdoc-cli capture` with
`1024x512:20,24,44,47` caught `transition_replayout` mid-sweep
(`captures/20261217-105356-rdc-wipe/wipe5_f20_frame16245.rdc`, event 9233: a full-screen quad,
one crowd pixel goes from 204 to 236 there). Some 1024x512 movies are arena clips, so not every
capture has a wipe.

**Where the range goes.** The draw's pixel shader is the game's YUV-to-RGB: four 8-bit planes
(Y, U, V, alpha) and three float constants. RenderDoc's debugger loops on the translated
shader's switch inside a loop, and a replacement shader didn't take, so the planes themselves
were checked: the 4 sets of 1024x512 / 512x256 R8 textures in the capture, exported and fitted
against ffmpeg's decode of the movie (flipped vertically). Y and alpha are both exactly
16 + 219/255 x the decoded value (0 -> 16, 255 -> 235, rms 0.2-0.4 levels). The decoder's
frames match ffmpeg at the frame-ready call (12-10), and the SDK uploads 8-bit textures as a
plain copy of guest memory, so the game's own code squeezes the frame when it copies it into its
textures, and the wipe shader's constants pass Y through (white comes out 236). Whether its
alpha constant expands the squeezed alpha back wasn't read. Closed as the game's look; a real
console wasn't compared.

## 2026-12-17: crowd-shot binding, SDK patch 0021

The M4 lead from 12-15: 3-4 ms of `UpdateBindings` in crowd shots of 3,000-4,900 draws, with
about 600,000 constant buffer binds and 300,000-570,000 `EndQuery` calls a second.

**Ruled out first.** Root parameters are already set only when they change (the SDK keeps an
up-to-date bit per root parameter), and the `EndQuery` calls are `gpu_time_log`'s own
timestamps. A temporary log of constant buffers rebuilt with the same bytes as the previous one:
about half of the pixel float buffers, 11-17% of vertex float, 3-7% of fetch. The game writes
its constants before every draw, and any write marks the buffer stale. Reusing identical
buffers would save little.

**Where the time went.** A temporary `rdtsc` log by step (`REX_BINDDBG`, gone now;
`captures/20261217-125524-bind-fine`, short stoppages route, 2x, 120 fps): in the heaviest
seconds `UpdateBindings` took 265-370 ms, and 210-260 ms of it was one step, the pixel
shader's float constants. Everything else together was about 50 ms. Patch 0012 (texture size
constants) copies each constant into the upload buffer and then, for a marked shader drawn with
a scaled texture, reads it back from there to compare it with the texture's size. The upload
buffer is write-combined memory, and CPU reads from it are uncached: about 1 us a draw.

**Fix (SDK patch 0021).** The comparison reads the constant from the register file, the same
16 bytes it was just copied from. Nothing drawn changes. Same short route
(`-130045-bind-fix`): the step's total over the route went from 2,663 to 387 ms, and the busiest
second of `UpdateBindings` from 368 to 120 ms.

**Full route, A/B** (stoppages, 2x, 120 fps, warm cache `out/cutcache`, `frame_log`, no timing
log; `captures/20261217-131323-ab-before`, `-130600-ab-after`):

| | without 0021 | with 0021 |
|---|---|---|
| 5 s periods at 120 fps | 70 of 72 | 72 of 72 |
| Slowest 5 s periods | 107.4, 111.7 fps | 116.0, 116.9 fps |
| Command processor thread, busiest periods | 74-81% of a core | 52% |
| Cuts with a late frame | 5 of 44 | 7 of 45 |

The late cut frames don't move (they swing from run to run); they aren't binding. What's left
in `UpdateBindings` (up to 120 ms a second in the busiest scene) is spread over the steps.

## 2026-12-17: what the late frames at camera cuts are, after 0021

With crowd-shot binding fixed, the stoppages route (2x, 120 fps, warm cache) still has a late
frame at 5-7 of about 40 cuts. Three temporary logs, all removed again:

- **The swap thread's CPU time per frame** (`QueryThreadCycleTime` at each `VdSwap`): 1.2 ms in
  a normal 8.3 ms frame, 2-4 ms in a late one. The thread that swaps mostly waits.
- **Every thread's CPU time per frame** (`captures/20261217-*-thrcpu`; its own thread list
  refresh every 240 frames made a late frame every 2 s, ignored). At the late cuts either the
  command processor (2 ms a normal frame) takes 5-9 ms, and 36 ms at the first stoppage cut, or
  one game thread (XThread2CC0, F8000058) runs 6-7 ms of guest code while the command processor
  idles.
- **The command processor's time by phase** (`rdtsc` at the `GpuTimeMark` tags, plus idle waits
  and submission; `-cpdbg`, `-pagedbg`): in the whole route after boot only 3 frames kept it busy
  12 ms or more: the match opening (48 ms: render targets 13, textures 12, readback 6, submit 5),
  the first stoppage cut (50 ms: textures and the texture code's untagged time 34, submit 7),
  and one 10 ms readback wait. With `gpu_time_log` off the "other" tag is mostly time after the
  texture code restores its tag, so it's texture work too. Upload pages (2 MB, kept once made):
  8 made at the opening and 20 at the first stoppage cut, 0.3-0.5 ms each, 4 and 7 ms in all.
  Making them at boot would cost about 60 MB and leave 40+ ms in those frames, so it wasn't done.

So the late cut frames are: first sight once a match (40-50 ms), an occasional readback wait,
and the game's own work at a cut (13-16 ms frames, over the 12.5 ms "late" line). The roadmap
item stays open; what's left worth doing is first sight.

## 2026-12-17: the last three prompt pictures

The three prompts that were pictures, not buttons, now follow the pad too. `scripts/prompt_pictures.py`
draws them from the player's disc into the same `prompts-*.bin` files (PlayStation 41 textures,
Switch 19), so nothing of EA's ships.

- **Title, "PRESS START"** (`cache.big` `xenon_<lang>.big`, 512x64 DXT5, seven languages). The
  PS3 build's own pictures (`cacheboot.big` `ps3_<lang>.big`) give the letters P, E, S, T, O and
  N in the same face; the word is built from them (I from T's stem, + from E's arms), scaled to
  the line by the S heights, and the line recentred. The lettering is slanted (0.21 about row
  25), so columns are taken upright first. Cutting the glow left seams, so only the faces move
  and the glow is drawn again: black, alpha 90 x a 2 px blur of the faces, 1 px right (RMS 2.5
  against the original). German needed START's own cap height, since the umlauts reach higher.
  Shots: `20261217-160435-title-playstation` "PRESS OPTIONS", `-160544-title-switch` "PRESS +".
- **The pad on Select Teams / Jerseys** (`boot.big` `stdcontroller.big`). PlayStation: the
  movie's own PS3 pad (file 19) resized into the Xbox pad's 64x46 rectangle. Switch: the Xbox
  pad's shape recoloured by role (dark body, light lines). Shots `-160712-teams-playstation`,
  `-160933-teams-switch`.
- **"LS" / "RS" on the practice rink** (`cacherender.big`
  `rendering/controllervis/texlib_0.rx2`: chunklzx, then an RW4 file whose rasters sit one after
  another from 0x1000, 32x32-block aligned; LS and RS are its two 128x32 DXT1 ones). The engine
  streams these itself, so the APT hooks never see them. SDK patch 0022 adds a texture load
  filter: the title sees each texture's base level as the GPU is about to load it, with a
  writable pointer. The title matches LS / RS there by size, format and hash, and writes the
  style's texels. PlayStation shows "L" / "R" (the game's own letters, centred); Switch keeps
  "LS" / "RS", as its stick buttons do. `scripts/lzx.py` is a Python port of libmspack's LZX
  decoder for setup; it matches the C one byte for byte on three files.
  - The SDK's pointer is its raw physical view, which no write watch covers and which is past
    `base + 4 GB`, so a first try never remembered the labels for a switch. The game sees
    physical p at `0xA0000000 + p`, `0xC0000000 + p` or `0xE0000000 + p - 0x1000`, and only
    the view it allocated from is open. The filter now remembers the label under that view, and
    a switch's write there faults into the watch, which reloads it. `-165554-sticks-switch`: on
    the rink, PlayStation, Switch, PlayStation, Xbox, 12 textures rewritten each time, the
    labels followed.
  - The training route missed the rink in 2 of 5 runs here (the load ran past its 75 s wait and
    Start went in before "Press START" showed); a copy with 100 s reached it.

## 2026-12-17: the settings menu's restart offer

The user saw "Restart" missing sometimes after a change that needs one. The sheet (Dock UI)
offers it for a `next_start` row whose value differs from the one it had when the menu first
showed it; a row is `next_start` if the menu flags it or an SDK setting behind it is
`kRequiresRestart` / `kInitOnly`. A settings dump (`--nhllegacy.dump_settings`) shows only render
resolution and anti-aliasing flagged by the SDK; the menu flagged Refresh rate, Check volume (the
game sets its mixer levels at boot) and Frame timing. Every other row's setting was traced to
where it's read: the SDK's window, input, audio, present, filtering and readback settings are
read live or watched. Two weren't:

- **Rest the CPU while waiting**: `GpuWaitSleepEnabled` keeps `gpu_wait_sleep` in a `static
  const`. Now flagged.
- **Frame rate**: the rate applies live (the vblank thread reads it every frame), but in
  fullscreen `ApplyRefreshRate` picks the display's rate from it at launch only (a multiple of
  144 with 144). Flagging the row would offer a restart for 60 to 120 too, so Dock UI's
  `SettingRow` gained `restart_if(launch, now)`: the row waits only when the change crosses 144,
  in fullscreen, with Refresh rate not "Leave as is". Such a row isn't tagged "Next start".
  The perf overlay's target line also follows the setting now (it was set at launch).

Checked with `menu_script` and window shots (`captures/20261217-183345-menu-restart`, windowed):
Frame rate 60 to 120 offers nothing; Rest the CPU off shows "Restart to apply" on the row, the
header line and the footer's "Restart now?". Moving to another row ends the footer offer by
design (A goes back to the rows); the header's "Restart now" stays, but it's a mouse click only,
so a pad player who moved on has no restart button until they change a value again.

Then fixed at the user's word: while changes wait and no question has the footer, it shows a
Restart now button left of Restore defaults (accent glass, the X cap with a pad, R with the
keyboard). Dock UI's `SheetInput::kRestart` (X on ImGui's and the host's pad, R on the keyboard)
restarts then and does nothing otherwise; `menu_script` takes `x`. Window shots
(`captures/20261217-185933-menu-restart-x`): after Rest the CPU off and a move down, the footer
shows "X Restart now"; `x` logged "restart to apply changes" and the game came back (the
relaunched copy, which had the same script, was stopped by hand).

## 2026-12-17: the camera-cut target, and the present stalls' first fix (SDK patch 0023)

**Camera cuts.** The old "done when" (no cut frame over 1.5x the median) can't be met while the
game's own cut work takes 13-16 ms at 120 fps. The user set a new target: at 120 no cut frame over
16.7 ms (one extra refresh at most), at 60 no late cut frame, first sight not counted.
`scripts/cut-frames.py --limit MS` lists every frame over a line with its time from the last cut
(a first-sight frame can end 58 ms after its cut, past the old cut window). Stoppages, 2x, warm
cache, today's build:
- 120 (`captures/20261217-192232-cut-target-120`): over 16.7 ms only the opening (134-135 s),
  the first stoppage (180, 185 s) and one 19.1 ms frame where two cuts came 20 ms apart
  (288.1 s). Every vblank around it had a present but one, so it held one extra refresh.
- 60 (`-192940-cut-target-60`): 2 of 158 cuts late, both first sight.

Met; the roadmap item is closed, and first sight is a new optional item.

**Present stalls.** The user chose both: fix the known cause, and catch one on their desktop. The
60 fps run above caught one: 184 s in, in a match, 763 ms with no present while the game swapped
37 times. The present thread was in `DrawOverlays` > `RunSynchronous`, the UI thread inside
`WM_SYSCOMMAND` sent from another thread for 419 ms (uxtheme > `NtUserMessageCall`), the same
cause as the boot splash ones. Which overlay was up mid-match isn't known (the splash closed at
8 s; the F1 menu and F9 overlay weren't opened).

SDK patch 0023: `DrawOverlays` waits 3 ms for the UI thread to build the overlay frame, then calls
the build off and draws the last frame's overlays again. A build that already started is waited
for, so ImGui's draw data is never read while it's rebuilt; the first frame an overlay is up waits
as before. `--nhllegacy.ui_busy_test_ms` (debug only) posts a sleep to the UI thread 3 s into the
boot splash. At 500 ms: without 0023, "present stall over: 508 ms with no present"
(`captures/20261217-193921-ui-busy-old`); with it, no stall and "the UI thread was busy for 480
ms: the overlays were drawn again for 29 frames" (`-193851-ui-busy-0023`, `-193956-ui-busy-0023b`).
Left: a session on the user's desktop with `frame_log` on, to see whether anything else stops
presents.

**The user's match with 0023** (2160p, 144 fps, FXAA, 22 minutes, `nhllegacy_1167.log`): no present
stall. The 258 ms one in the session before it was the Restart now display change.

**The penalty-box split screen at 3x, 144** (`captures/20261217-201424-split-3x-144`, stoppages,
`gpu_time_log`): the split screen took about 14 ms of GPU time a frame (98% busy, that stretch
94 fps), stoppage close-ups 8-10 ms, live play about 5 ms. 144 leaves 6.9 ms; at 2x the split
screen took 5.9 ms. The user's session dipped less (about 123 fps over 10 s), since GPU timing
adds its own cost. The user chose to say so in the menu: Render resolution and Frame rate now say
2160p is for 60, and 120 or 144 wants 1440p or lower.

**The end score's garbled digits** (the user saw them for about a second at the end of their
match, 3x, readback fast). `scripts/routes/match-full-end.txt` plays `match-full.txt` up to
`08-full-26` and then takes 1,200 shots 0.5 s apart without pressing anything. At 3x/144 that was
too early: the game sat on the first intermission's score screen, whose digits were clean in all
1,200 shots (`captures/20261217-202138-endgame-3x-fast`). Not caught yet; the route needs to keep
pressing through intermissions and start the dense shots after the final horn.

**Second try at the end score, and pink garbage at 3x.** `match-full-end.txt` (A through the
intermissions, then from about 28 minutes a shot every 0.5 s) missed again: at 3x/144 this game
ended about 20 minutes in (`captures/20261217-205350-endgame-3x-fast`, between 08-full-30 and 31),
so the dense part saw only the post-game screen. A cycled Rematch's dialog, so the screen came back
195 times; its digits matched a clean shot in all 3,510 shots except for the boxes' shine sweep and
fade-in. The route now starts the dense shots at about 15 minutes.

During the run the user saw pink patches on goalie pads and gloves in replays and close-ups. The
shots (a pink-pixel scan of every shot) show noisy rainbow garbage on gloves, pads, pants, the
referee's sleeves and a coach's jacket in 08-full-25 and 08-full-30, and in 08-full-20 of the first
3x run: late in the game, 3x only. Today's 2x runs and the 3x stoppages run have none (their pink
hits were crowd colours). The log shows nothing new. It may also be what garbled the score digits.

## 2026-12-18: three more full games at 3x, no garbage and clean end scores

With the dense shots from about 15 minutes (`match-full-end.txt`, A every ~5 s and a shot every
0.5 s), each game caught the last seconds of the clock, the final horn, the bench celebration and
Game Awards. 2,736 shots each, scanned for pink garbage, and the end score checked by eye:

| Game (3x, FXAA) | Garbage | End score |
|---|---|---|
| 120 fps, readback fast (`captures/20261218-080731-endgame-3x-120-fast`) | none | 0-4, clean |
| 144 fps, readback full (`-085042-endgame-3x-144-full`) | none | 0-3, clean |
| 144 fps, readback fast (`-093457-endgame-3x-144-fast`) | none | 0-9, clean |

The third is the setup that showed garbage in both games on 2026-12-17 (3 shots of about 80 in
play). Neither the garbage nor the garbled digits came back, so both stay open as rare; the next
step is to see which texture holds the garbage when it shows.

## 2026-12-18: the rest of the button prompts walked with PlayStation prompts

Forced with `--nhllegacy.button_prompts=playstation`, while the user was away:

- **The eight modes nobody had walked** (`scripts/modes.ps1`: live-the-life, season, playoffs,
  tournament, battle-cup, nhl94, winter-classic, moments-live; `captures/20261218-110424` to
  `-114812`). Every help bar, the saves, keyboards, calendars, hubs, settings and Select Team(s)
  showed PlayStation buttons. One miss: the modes' Starting Lineups screen drew an Xbox 360 pad.
- **That pad** is a third copy of the picture, not the Select Teams one. The APT loader never saw a
  texture with its hash, so the GPU side found it: a temporary dump of every 64x64 texture the
  texture load filter (patch 0022) was shown, decoded offline. The Xbox pad there matched no copy
  I'd checked byte for byte; a search for its texels found `cache.big` `nhlcontrollers.big` file 16
  (the same header as `stdcontroller.big` 26, about 2,200 bytes different; the movie also has a PS3
  pad, file 8). My first search, by picture likeness, had scored it just past its cutoff (49 against
  40). `scripts/prompt_pictures.py` now redraws it and `cache.big` `controllers.big` file 6 (a
  fourth copy, not seen drawn) like Select Teams' pad: 43 PlayStation entries, 21 Switch. Season
  again (`-133208-mode-season`): a DualShock on Starting Lineups.
- **Instant Replay** from the pause menu (`scripts/routes/prompts-replay.txt`,
  `-125414-prompts-replayhelp-ps`): L2/R2, Cross, L1/R1, the sticks, circle (Save), Create (Hide),
  square (Set Marker), triangle (Edit Clip), L3 (Take Photo). All PlayStation.
- **The end of a game** (`match-full-end.txt`, `-120415-prompts-endgame-ps`): Game Awards (Help,
  Advance), Game Stats, the Rematch prompt and the post-game menu, all PlayStation.
- **Live switches** on the title and Select Teams (`menu_script` pad ps / switch / xbox,
  `-130646-prompts-live-title-teams`): the title went PRESS START, OPTIONS, +; Select Teams'
  pad and help bar followed each switch (1 texture rewritten on the title, 9 on Select Teams).
- **The Game Manual** (`scripts/routes/prompts-manual.txt`, `-134235-prompts-manual2-ps`): its
  help bar is PlayStation, but the controls pages (Offense, Defense, ...) show Xbox icons (LB, RB,
  RT, A, Y, BACK) drawn in black. Each page is one 1024-wide picture (`nocache.big`
  `igm_02`-`igm_15`, a set per language), and the disc has no PlayStation pages. Left as an
  open item: it means finding every icon on every page and drawing the PlayStation one over it.
- Not reachable: the online lobby (`cache.big` `room.big` file 49 is another Xbox pad picture, in a
  different drawing) and shootouts.

## 2026-12-18: what the shipped shader cache covers

- The package copies `out/build/win-amd64/RelWithDebInfo/cache/shaders/shareable` (`.xsh`,
  `.rtv.d3d12.xpso`, `.rtv.d3d12.xrtp`), the cache every scripted run on this PC adds to. Now:
  857 shaders (18 ms to translate at boot), 548 pipelines (113 ms), 36 render target pipelines
  (18-21 ms). The day's new runs (eight modes, replays, a full game, the manual, all at 3x from
  the build's settings) added 1 pipeline and about 1 KB of shaders: the routes have stopped
  finding new ones.
- From a fresh copy of exactly those three files (`out/seed1x`, `out/seed2x` as
  `--app.cache_root`), with `--log.categories.gpu=debug`, which logs "Creating graphics
  pipeline" for each one made:
  - a full game at 1x (`match-full.txt`, `captures/20261218-135020-shaders-seed-1x-full`), to
    the post-game screens;
  - the stoppages route at 2x (`-141842-shaders-seed-2x-stoppages`).
  Both logged 548 creations, all at boot, none after, and none of the three files grew. A
  tester's first match makes no pipeline and translates no shader while it plays, for
  everything the routes reach.
- Not measured: the same boot with the driver's own cache cold (a fresh install). That moves the
  548 creations' cost into the boot, behind the splash. Measuring it needs NVIDIA's shader cache
  cleared on this PC.

## 2026-12-18: the split-screen saving was never lost

The roadmap item from 12-17 said patch 0020 (sample 0 stored into every sample of a sample-0
dump, which fixed the goalie lines) gave back 0009's split-screen saving, dumps going "back
toward the 150 ms a second they took before 0009". That was never measured: the 12-17 runs had
no fight. Measured today, stoppages route at 120 fps 2x with 1-second GPU reports, heaviest
seconds (the penalty-box split screen), dumps in ms a second:

| Build | Split screen dumps | Run |
|---|---|---|
| 0020 as shipped (fill every sample) | 92, 92, 78 | `captures/20261218-151845-split-fill3` |
| `dump_sample0_only=false` | 92, 92, 81 | `captures/20261218-155455-split-s0off-2` |
| fill only 2x targets (4x skip) | 86, 85, 80 | `captures/20261218-153301-split-fill1` |

(`-split-fill2`, `-split-fill0` and `-split-s0off-1` had no fight.) So 0009's 150 to 92 came
from its other two fixes, `cutout_overwritten_transfers` and `forward_color_clears`, and 0020
costs nothing against the setting off; 12-15's after-run (0009, 2x) measured the same 91-93.

**Which stores the goalie needs.** A temporary SDK switch (`dump_sample0_fill`, a 2x/4x mask,
since removed) and the goalie route at 1x, today's matchup (Toronto at home, so no spotlight
flash for the old score script; judged by eye on brightened crops):
- no fill (`captures/20261218-145938-goalie-1x-nofill`): the lines are back, so 0020's other half
  (a target with more samples than the resolve dumped whole) doesn't fix them alone;
- fill both (`-145531-goalie-1x-fill`), fill 2x only (`-150951-goalie-1x-fill2x`), fill 4x
  only (`-151357-goalie-1x-fill4x`): clean.

That matches 12-17 (lines only when both kinds skipped). Skipping the 4x targets' stores would
save 6 ms a second, 0.05 ms a frame, and would need the goalie checked again at 2x and 3x; not
worth carrying. The item is closed with no SDK change. Which pass reads the skipped samples
was not found.


## 2026-12-18: audio: the output device

M4's "volume per channel" item: the game already has it. Its own volume table (`82051734`, see
"check volume" 2026-12-15) holds seven groups, 0-10, set from its Settings menu: commentary,
menu music, arena music, SFX, crowd, rink speech, goal horn. A PC slider per channel would only
repeat those, so the F1 menu keeps one overall Volume (`apu.gain`) and Check volume, and the
row's help points to the game's own levels. The missing piece was the output device: the SDK
opened only the system default.

**SDK patch 0024** (`apu.device`, a string, empty = system default):
- `IAudioDriver::SetDevice(name)`, a no-op by default; the SDL3 driver opens the playback device
  whose `SDL_GetAudioDeviceName` matches, else the default with one warning per missing name.
  Both opens (6 channels, then the stereo retry) use it. Each open logs the device and channels.
- The mix thread compares the setting with the name it opened every 20 ms device check, and on
  a change closes the device and opens the new one on the next period.

**Menu:** Audio > Output device: System default, then SDL's playback devices by name, and a
saved name that isn't connected as "<name> (not connected)" so the row still shows it. The list
is read when the menu opens, so a device plugged in shows the next time.

**Checked** (muted runs): `set apu.device ...` in an autoplay route
(`captures/20261218-161925-audio-device`; `set` now takes the rest of the line as the value, `""`
for empty): Razer headset, Realtek digital out, LG TV, then a bogus name (warning, default) and
empty (default), each reopened in 50-160 ms. Through the menu with `menu_script` (Audio tab,
right, right, left, left; `-162154-menu-device`): Realtek, LG TV, Realtek, System default, each
logged as the row's value and then reopened. Autoplay shots don't show overlays, so the row
itself wasn't seen. Every device reported 2 channels on this PC.

## 2026-12-18: FSR 1 and CAS

M4's anti-aliasing and sharpening item. Anti-aliasing was already there: Graphics >
Anti-aliasing (FXAA, FXAA strong) is the SDK's `swap_post_effect`, applied at next start. What
was missing was sharpening. SDK 0.13's presenter had only bilinear and bilinear-dither left;
Xenia's AMD FidelityFX passes (CAS, FSR 1 EASU + RCAS) were in the SDK before 0.13
(`E:\Dev\rexglue-sdk`, behind `REX_HAS_FIDELITYFX_SDK`) and were dropped.

SDK patch 0025 brings them back for Direct3D 12:
- `gpu.xenos.present_effect` = bilinear | cas | fsr, plus `present_cas_additional_sharpness`
  (0-1) and `present_fsr_sharpness_reduction` (0-2 stops, 0.2). The paint config is rebuilt
  every frame from the settings, so the menu applies it at the next frame.
- The chain is Xenia's: FSR runs EASU in 2x2 steps (up to 4) to the output size, then RCAS at
  1:1; CAS sharpens at 1:1 or resamples by up to 2x2; bilinear stretches whatever is left.
  Dithering, if on, goes on the last pass only. 0.13's flow had one effect, so the passes before
  the last go into intermediate textures (R10G10B10A2, at most 5, made at the size needed and
  destroyed when not), and the last pass writes the swap chain as before.
- The seven DXBC pixel shaders are the old SDK's, unchanged (their bindings, t0 / s0 / b0
  root constants, match 0.13's bilinear shader). Vulkan keeps bilinear. A root signature or
  pipeline that fails falls back to bilinear with an error in the log, not a black screen.
- The overlay backdrop blur still samples the guest output itself.

Menu: Graphics > Sharpening and upscaling: Off, CAS, CAS (strong, sharpness 0.5), FSR 1.

Checked on screen (foreground autoplay, screen captures, title screen):
- 720p into a 2560x1440 window (`-175325/-175435/-175544-ffx-s1-*`): edge strength 2.37
  bilinear, 2.91 CAS, 4.15 FSR. FSR's edges are the cleanest (logo, shield, lettering), no
  ringing or garbage at the picture's edges.
- 1440p into 2560x1440, 1:1 (`-ffx-s2-*`): CAS sharpens (2.86 to 3.39); FSR gives CAS's picture
  (difference 0.007, the pulsing prompt).
- 1440p into fullscreen 4K (`-180048/-180200-ffx-4k-s2-*`): FSR sharper (1.54 to 2.33), 144
  held, pacing the same as bilinear.
- Live through the menu (`-180545-ffx-menu-live2`): Off, CAS, CAS (strong), FSR 1 each logged;
  after closing, the picture's edge strength equals the FSR reference (16.84 on the logo crop).
  The row was seen on screen (help text fits).
- The GPU cost of the passes wasn't timed separately: no run lost frames with them on.

Found on the way: `menu_script`'s `close` hid the overlay directly, which left the sheet drawn
(`-180341-ffx-menu-live`). It now sends the menu's own close, like B (checked:
`-180753-menu-close-check`). Only the test script used that path.

Not done: MSAA raised to 4x/8x (the roadmap's wish) isn't possible on this path, the game sets
up its EDRAM render targets and their sample counts. SMAA wasn't added.

## 2026-12-18: present stalls closed; game hitches found

**The check.** Three stoppages runs at 2x with `frame_log` and a frame CSV, in the background but
visible, while the PC was in use: 120 fps twice and 60 once (`captures/20261218-185018-stallcheck-120-a`,
`-185729-stallcheck-120-b`, `-190438-stallcheck-60`). A gap between presents only counts as a
presentation stall if game frames kept coming: for each gap over 100 ms, the gap minus the longest
stretch inside it with no game swap is what presentation held back (`present_gaps.py`, in the
session scratchpad; the CSV's `present` and `swap` events). Held back over 100 ms: none in any run.
0023 drew the overlays again 32 times for a busy UI thread (up to 157 ms). The gaps over 100 ms
that are left are the game's own: the boot and the front end's loads (0 and 55 s, every run), and
two long game frames, below. The roadmap item is closed.

**Game hitches.** Run a had one game frame of 750 ms at 318.7 s and then 8-15 fps for 5 s (329-335
s); run b one of 2,560 ms at 389.2 s (and 434 ms just before). Live play both times (shots s119-s122
and s183-s186: s185 and s186 show the same clock). The 60 fps run had none, and the 14 stoppages
runs of 2026-12-15 to 17 had no game frame over 300 ms after the first minute. In run b's 5 s
around it two guest threads were busy, F800007C 56% and F8000058 39% of a core (about 20% each in
play), while the command processor's thread fell to 12%. In run a's slow stretch `ExecuteCommandLists`
took 737 ms per 10 s (about 300 usually), which could be something else on the PC using the GPU,
but no build was running then. Both runs
pressed Y twice at faceoffs shortly before (the fight route), but the shots show plain play.
`frame_log` now logs the three busiest threads' stacks when no swap comes for 300 ms after the
game has been swapping (`game hitch` lines, at most 20 a session).

**Input latency on the user's display.** `scripts/latency-matrix.ps1 -Tag <name>` runs
`bench-match` fullscreen and in front at 60 and 120 fps, Low latency on and off, and summarises
each run (input to screen and its parts as the median of the 5-second medians, late game frames,
the display lines) into `captures/latency-<tag>-<time>.md`. The parsing was checked on
`captures/20261215-173413-lat-120-final`: 26.3 ms and 0.08% late, as logged then. The user runs it
once with G-Sync on and once off (steps in the roadmap).

**The RTX 4070 check.** Step 4 of `scripts/package/README-TESTERS.txt` now spells it out for the
next package: 1440p, 120, fullscreen, readback Fast, Low latency on; the F9 details; a period with a
fight; the overlay in a crowd shot, the penalty-box split screen and live play; hitches at cuts
counted; exit from F1 and Share Logs.

**The 3x garbage, a suspect.** Reading the SDK's texture cache: a texture counts as resolution
scaled when any one of its pages was last written by a resolve, and is then loaded whole from the
scaled resolve buffer, whose 16 MB heaps are created with `CREATE_NOT_ZEROED` (the log's
"Non-zeroed heap creation: yes"). A page in it that the CPU wrote (the watch clears that page's
bit only) or that no resolve at scale covered reads leftover video memory. The game builds the
equipment textures with resolves, which fits pads, gloves, pants and sleeves; why only 3x is
open. A diagnostic, `gpu.xenos.scaled_resolve_log` (partly scaled texture loads and new scaled
heaps), is SDK patch 0026 (off by default; the game's build folder has it); the first full 3x game with it ended about 2 minutes in, before a match. Testing was then put on hold
by the user, as was the Canary run of the loading-screen cancel (Canary still needs a profile).

## 2026-12-18: heavy stoppage scenes on the RTX 4070, closed

The RTX 4070 tester reported smooth gameplay and cinematics across the board, so the item carried
from M3 (heavy stoppage cutscenes at 120 fps, first seen on that card) is closed. The report came
by word: no F9 overlay screenshots or shared logs with it, so there are no GPU times from the 4070
to set beside the 4080's (split screen 5.9 ms median, crowd shots 4.1-4.4 ms at 2x, patch 0009).

## 2026-12-18 (evening): the 3x garbage and the long game frames, not seen again

With testing back on, the run-based M4 items got their runs (the other M4 pieces went to their own
sessions and worktrees: the game's button prompts, ultrawide, Dock UI on 0.13, save import).

**The 3x garbage, with SDK patch 0026's log.** A full game at 3x, 144 fps, FXAA, readback fast,
`--gpu.xenos.scaled_resolve_log=true` (`captures/20261218-211611-garbage-3x-144-fast-b`, the setup
that showed the garbage twice on 12-17): no garbage in its 454 shots, and no partly scaled texture
load at all in the game. All 58 scaled resolve heaps were made in the first 3 minutes (928 MB at
16 MB each). So the suspect (a texture with some pages scaled reading the not-zeroed heap for the
rest) never came up, which neither confirms nor clears it. The launch flags and the code of the
two garbage games (12-17 20:21 and 20:53) and the four clean ones (12-18 08:07, 08:50, 09:34 and
this one) are the same apart from this log, and nothing landed in between: it's rare, not fixed.
The next 3x runs keep the log on.

**End-score digits.** The same game's last minutes, final horn, Game Awards and post-game screen:
clean digits throughout, the fourth clean 3x game.

**An odd stretch, not a hang.** From about 9:45 left in the 3rd to the horn (about 4 minutes of
real time), two players stood pinned on the puck along the boards by the bench and the others barely
moved, with no whistle, while the clock ran. Shots changed only at the edges (small movements),
and the frame stats were normal. Probably the AI and the route's A every 5 s (the other full games
moved freely); noted in case it comes back.

**How the 3x runs ended.** Both tries (19:13 and 21:16) ended in a clean exit with steps left:
the first mid-match at 5 minutes, this one in the post-game after the horn. Just before each, the
UI thread was busy with a message for 80-110 ms, then the title terminated: the window was closed.
The save-import session's run started 14 s after the second, but that session only waited for the
game to be gone and closed nothing; no script of ours sends a close.

**Long game frames, with the stack sampler.** Two stoppages runs at 120 fps, 2x, `frame_log` on
(`captures/20261218-214445-hitch-120-a`, `-225744-hitch-120-b`): no `game hitch` line, the longest
game frame in live play 188 ms, presents never held back (gaps over 100 ms only at the boot). With
the 3x game, three runs without one; 2 of 20 runs have had one, both on the 12-18 afternoon. Kept
open; the next one logs its stacks.

Runs now wait for each other across sessions: autoplay refuses a second copy, so a run queued
behind another session's game retries until it starts.

## 2026-12-18: the Game Manual's pages follow the pad; a Switch walk

The last Xbox prompts on the offline screens were the Game Manual's controls pages: pictures with
the icons drawn in (`nocache.big` `fe/ion/artassets/ingamemanual/<language>/xenon/igm_NN.big`,
1024x1024 DXT5, 28 pages in 7 languages).

- **Finding the icons** (`scripts/manual_prompts.py`): every solid blob of icon size (dark, or
  light in the blue notes), holes filled, compared by correlation with the game's own icons on the
  English pages (A, B, X, Y, LB, RB, LT, RT, Back, and the sticks so they win over a lettered
  disc). 520 icons on 13 pages, the same count per page in every language: igm_03-igm_15 and
  igm_22/23 (two feature pages the manual's page cycle doesn't reach). Bold O's in the text reach
  0.85 against A/B/X/Y and a Cyrillic capital 0.89 against Back, so those two have higher bars
  (0.87, 0.93) than the rest (0.83); the game's icons score 0.85 and up.
- **Redrawing**: the outline and rim stay; inside, button_prompts.py's strokes: the cross, circle,
  square and triangle in the letters' white, L1/R1/L2/R2 at the letters' height, the Create mark
  (the word "BACK" under that icon erased). Switch: the face letters are the game's own icons'
  letters swapped by place (A shows B, X shows Y), because the stroke A lost its crossbar at
  11 texels; L/R/ZL/ZR and -.
- **Storing it**: a page is 1 MB, so 91 pages would add 90 MB to each boot-art file. A texture
  over 64 KB is stored sparse instead (`button_prompts.sparse_entry`): the 16-byte chunks that
  change, each with the game's bytes beside ours, behind the size's top bit (`kSparse`). The
  files grew by about 300 KB each (PlayStation 1.34 MB, Switch 1.00 MB). A switch puts the
  game's bytes back where the old style changed them, then the new style's
  (`nhllegacy_prompts.cpp` `PutChunks`), so no copy of a page is kept. The sparse entries come
  last in the files: an older exe stops at the first one ("cut short") and keeps the rest.
- **In the game** (`scripts/routes/prompts-manual-styles.txt`,
  `captures/20261218-215328-manual-styles`): Xbox, PlayStation, Switch and back to Xbox on each
  of pages 3-15 (RT cycles 3-15, then the contents), 11-12 textures rewritten a switch, the help
  bar following too; then pages turned with PlayStation and Switch already set load in that style.
  Pages 22 and 23 were checked in the preview only.
- **Switch walk** (`--nhllegacy.button_prompts=switch`; until now only the title, Select Teams and
  the rink had Switch shots): `prompts.txt` (front end, Select Teams' dark pad, Starting Lineups'
  "Press +", pause), `prompts-replay.txt`, and `modes.ps1` be-a-gm, create-pro, training. Every
  prompt shot shows the Switch style. `fight.txt` played without a fight this time, so the fight
  HUD has PlayStation shots only (its icons are the same button textures).
- Smoke with Xbox prompts: match passes; boot fails only on the main and PLAY menus' daily content (the matchup, the date, the coins), as before this change; the prompts in those shots match the reference.
- Nothing here moves, so no 60 / 120 fps comparison was needed.

## 2026-12-18: ultrawide and 16:10 (widescreen)

**What it does.** On a window or display wider than 16:9 (21:9, 32:9) the game's 3D now shows more
at the sides, keeping its vertical view (Hor+). On one taller than 16:9 (16:10) it shows more
above and below (Vert+). The scoreboard, menus and other UI stay 16:9 in the centre, and movies keep
16:9 with bars. Display > Picture shape now has three choices: Widen (the new default), Keep 16:9
(black bars, as before) and Stretch (the old Fill). On a 16:9 screen all three look the same.
The settings: `nhllegacy.widescreen` (on), and `gpu.xenos.present_letterbox` is now off by default.
A config file saved with the letterbox on still shows Keep 16:9, so nobody's choice changes.

**How: a squeeze the presenter undoes.** The game still draws its 1280x720 frame, and the
presenter still stretches it to the window. Before the stretch, the 3D cameras' projections are
squeezed by the inverse of that stretch: clip-space x is multiplied by (16/9)/aspect on a wider
screen, or y by aspect/(16/9) on a taller one. The stretch then gives a widened picture with
nothing stretched. The game puts its cameras in a view list it hands to `sub_8267F778` (already
hooked for the cutscene smoothing): 13 entries of 176 bytes from +144, each with a camera at +16
and a projection at +80 (row-major for row vectors, so clip x is column 0) and fov, near and far
at +144. `WidenViewList` (`src/nhllegacy_aspect.cpp`) scales column 0 (or 1) of every
perspective entry (P[15] = 0, |P[11]| = 1) after the smoothing copies the list. Live play, replays,
the pregame cinematics, stoppage close-ups and the faceoff, bench and arena shots all go through
it. No culling pops or cut-off boards or crowd were seen at the edges at 32:9 (the game culls
against the projection it's given).

**The UI: SDK patch 0027.** The game's front end, HUD and pause menu are APT (EA's Flash player),
which doesn't use the view list: view entry 8, the front end's "2D camera", turned out to be
unused by it (squeezing it changed nothing). APT draws with its own vertex shaders, which take a
world, view and projection matrix from c0-c11 and a depth from c12. Captures in RenderDoc
(title, menu, play and pause) found the title's 1280x720 UI draws all on one vertex shader. A run
with `gpu.xenos.dump_shaders` and the new `nhllegacy.aspect_log` (which logs each new shader pair
and the view list) listed 265 shader pairs. Three vertex shaders have that exact constant set:
`A007DD41D71B71C9` (the 48-byte vertex with a colour transform, the capture's shader),
`47424EB9196C8D65` and `EFE585CA950F88F9` (text and solid shapes). Nothing else does: the 3D
shaders read the view list's matrices from c36 up. RenderDoc's shader hashes aren't the DXBC
checksums, so the match was made on the microcode.
SDK patch 0027 (`draw-squeeze`) adds a per-draw title callback (`rex/gpu/draw_squeeze.h`). It
receives each draw's vertex and pixel shader microcode hashes and can return a scale towards a
point in guest pixels. The D3D12 command processor then scales the draw's NDC scale and offset
around that point and moves the scissor to match. It's inert unless a title sets the filter, and
only the D3D12 path has it. The game's filter squeezes the three APT shaders by the same factors
towards (640, 360), which undoes the presenter's stretch for them: 16:9 in the centre with the
widened 3D (or black, in the front end) around it. `nhllegacy.hud_shaders` takes more hashes for
testing.

**Shots.** `scripts/routes/widescreen.txt` drives the boot, the title, the main menu, the lineups,
the pregame, live play, the pause menu and its Instant Replay row, and 24 shots of play with its
stoppages. Autoplay's `shot` now stretches each shot to the window's shape, so the shots look like
the screen. Windowed runs at 60 fps:
- 2560x1080 (21:9, shots 1707x720), 3440x1440 (21.5:9, 1720x720), 5120x1440 (32:9, 2560x720, the
  window kept its shape on the 3840-wide display), 1920x1200 (16:10, 1280x800). In each, the
  language select, title, autosave notice, main menu, play menu and lineups were 16:9 centred with
  bars. The intro movie was 16:9 with bars. Live play, the faceoff and stoppage cameras, the
  goal-replay wipes and the pregame arena were widened, with round faceoff circles. The scoreboard,
  the line-change lists, the offside warning and the goal banner were in their 16:9 places,
  unstretched. The pause menu was 16:9 in the centre with the widened rink around it.
- 1920x1080 with widening on and off: the boot frame was identical, and the title, autosave notice,
  menus and lineups differed by about 0.3 of 255 on average or less, only in the moving arena lights.
  On a 16:9 window the scale is exactly 1 and nothing is touched.
- 3440x1440 at 120 fps: the same as at 60. A goal's replay (the white wipe, then the Replay tag)
  was widened, and so were the stoppage scenes and the bench close-up.
- Picture shape through `menu_script` at 2560x1080 with its own config file: the title was
  widened (1707x720), Keep 16:9 made it letterboxed (1280x720) at once, and after a restart the
  config file held `present_letterbox = true` and the title was still letterboxed.
The cutscene smoothing at 120 runs first and the widening after it, both on the copy the game
rewrites every drawn frame (shots minutes into play still had round circles). A projection that
still holds what the widening wrote last time is now left alone, so a list the game doesn't
rewrite can't be squeezed twice.

**Left.** Vulkan (`gpu.backend`) gets the widened 3D but not the HUD squeeze: patch 0027 is in the
D3D12 command processor only. Any UI not drawn with APT's three shaders would come out widened;
none was seen, and `nhllegacy.hud_shaders` can add one without a rebuild. The game still renders
1280x720 and the presenter stretches it, so at 32:9 the picture is softer across than up and down;
a render target as wide as the window would need the SDK's EDRAM and resolve sizes to change. The
pause menu's Instant Replay wasn't played through the route (its "down" only selects the row; the
game had no replay to show then), but goal replays were seen in live play.

## 2026-12-18: Dock UI, all of it

ROADMAP M4 "Dock UI, all of it". Dock UI branch `claude/rex13-app` (on dock-ui's `main`, with
`claude/youthful-curie-36utn6` merged, not rebased); the submodule points at it. SDK patch 0028 (numbered 0027 on its branch).

**What the game has now.** `NhllegacyApp` derives from `dock::rex13::App` (new in dock-ui): theme
and fonts (the launcher's accent from `dock-theme.ini` when there is one, which `dock::SetTheme`
already did), toasts, and the achievements panel with unlock toasts in place of the SDK's. The F1
menu stays the game's own (moving it onto `dock::rex13::InstallSettingsMenu` is left) and gains a
Keys tab and an Achievements row. New toasts: controller connected / disconnected by name (SDL's
list, twice a second; the ones there at launch are only logged), the display switched to 120 Hz
or not, settings that couldn't be saved, closing the menu with changes waiting for a restart, and
screenshots: F12 (`ui.bind.screenshot`, new) saves the window as the player sees it to Pictures\NHL
Legacy. Toasts wait for the game's first VdSwap and stay out of autoplay runs unless
`--nhllegacy.test_toasts`. The splash fades on Dock UI's cubic curves.

**SDK patch 0028.** The SDK refused an overlay named like one of its standard four, so a program
couldn't take over F7, and its unlock toast was always made. 0028 lets `AddOverlays` replace a
standard overlay that has no `create` of its own (keeping `ui.bind.<name>`) and adds
`ui.achievement_toast` (init-only). Nothing else was needed from the SDK: the list, unlock times
and the unlock callback are the title runtime's achievement manager, and the icons are the XDBF's
PNGs (`TitleRuntime::GetTitleXDBF`, section image), decoded with the SDK's stb_image into
`ImTextureData` registered with ImGui, as the splash does. They have to be made inside the
frame: the first build read the list in `Open()`, outside it, cached every icon as missing and
drew empty wells (`captures/20261218-215754-dock-ui`); the sheet now reads the list at its next
Draw. With the icons made, the game then died the first frame the panel drew one: a fail-fast
(CFG) in `D3D12ImmediateDrawer::Draw` → `CreateShaderResourceView` on the present thread, no crash
report and no dump from WER (cdb attached to the run gave the stack). The frame's draw command had
`_TexID` = the ImTextureData's address and no `_TexData`: `ImTextureRef(texture)` had picked
ImGui 1.92's legacy `ImTextureRef(void*)` constructor, so the SDK's renderer read our
ImTextureData as one of its `OverlayTexture`s. `GetTexRef()` (as the splash already does) fixed
it (`captures/20261218-231636-dock-ui`: icons in the panel and on the unlock toast). At shutdown they are left registered and
not freed: the renderer's own shutdown may still walk them.

**The panel.** `dock::AchievementsSheet` (dock-ui core, so it has unit tests): All / Unlocked /
Locked with counts, "3 of 49 unlocked • 45 / 1000 G" and a ring, the player's ones first (latest
on top), the controller read through SDL or XInput on the UI thread (never `GetState`). A hidden
dialog owns F7 (as the performance overlay does) and a second one draws the sheet, added while it
shows, so it costs nothing hidden, frost included. While open it wants exclusive input (the SDK
re-checks dialogs every frame) and broadcasts XN_SYS_UI 1, then 0 as the fade starts. The list
and 49 icons go to `%APPDATA%\NHLLegacyRecomp\achievements\454109EC.list.json` and `icons\` at
each launch, the format `Dock.Wpf`'s `AchievementStore` reads, beside the SDK's
`454109EC.toml` unlocks.

**Key rows.** In dock-ui's core a row with `keys` and no choices is a key row; the host reads the
key (`KeyListen`: begin, poll every frame, end, clear). `dock::rex13::KeyRows` builds them on SDK
0.13 for the menus' keys and the 25 `hid.keybind_*` bindings. The SDK's own `IKeyCapture` turned
out useless inside a menu: while ImGui wants the keyboard the SDK passes key events to ImGui and
never to its input system, so the capture's key state never changes. The rows read ImGui's keys,
as the SDK's F4 overlay does, and the sheet calls `SetNextFrameWantCaptureKeyboard` while one
listens, so overlay hotkeys (F1, F7) are swallowed and can be bound instead of firing. A new key
replaces a binding's first key; a key another row had moves (the footer says from where); Delete
unbinds; Restore defaults resets them. The SDK's F4 overlay is unbound by default now. Controller
buttons can't be remapped: SDK 0.13 has no settings for it.

**Window shots.** Background shots read the guest frontbuffer, which has no overlays. New autoplay
step `winshot <name>`: PrintWindow with `PW_RENDERFULLCONTENT` into a PNG through WIC (the same
code as F12). Two traps: asked for 32bppBGR the PNG encoder picks 24-bit and `WritePixels` then
reads 4-byte pixels as 3 (vertical stripes), so it writes BGRA with alpha forced opaque; and the
capturing thread must be per-monitor DPI aware, or `GetClientRect` gives the scaled size and only
the top-left of the window is captured (`captures/20261218-215151-dock-ui`, both faults).
`scripts/routes/dock-ui.txt` holds the route and the menu / panel test steps that go with it.

**Checks.** dock-ui's unit tests pass (5 new: key rows bind, B cancels, closing stops listening,
left/right don't listen, the achievements sheet opens and fades); dock-ui's SDK 0.10 sources still
compile against `E:/Dev/rexglue-sdk`. `scripts/routes/dock-ui.txt` with its menu / panel steps
(`captures/20261218-231636-dock-ui`): the controller toast, F1 > Keys, a key row listening, the F7
panel (All, then Unlocked with icons and dates) and the unlock toast with its icon; the launcher's
list and 49 icons were written. Smoke: match passes (`20261218-233309-smoke-match`); boot fails
shots 4 and 5 by the same blocks as main's run of Dec 17 (`captures/20261217-183541-smoke-boot`:
the date-picked featured game, the song, the coin count), so its reference wants rebuilding, not
this change. Left for a person with a controller: README-TESTERS TEST ME 7-9.

## 2026-12-18: Xbox 360 save import

**Where the game keeps saves.** Under the save folder (`app.user_root`: `%APPDATA%\NHLLegacyRecomp`,
or `<exe>\user` when portable), the SDK's content layout: `B13EBABEBABEBABE\454109EC\00000001\<name>\`
holding one file named like the save (`PROFILE 20261218010909`), and
`B13EBABEBABEBABE\454109EC\Headers\00000001\<name>.header`, the SDK's 0x148-byte big-endian
`XCONTENT_AGGREGATE_DATA` (device 1, type 1, display name, file name, XUID, title). The XUID is the
SDK's one signed-in profile (`rex::xam::UserProfile`). No save file holds the XUID. On a console the
same save is an STFS package named after the save in `Content\<console XUID>\454109EC\00000001\`,
the game's file at its root.

**The importer.** `src/nhllegacy_saveimport.cpp` reads STFS packages itself (no SDK, so it runs as
a small tool, `tools/save-import.cpp` -> `nhllegacy-import.exe`, without booting the runtime). The
block and hash-table arithmetic follows the SDK's own STFS reader (Xenia's), which mounts content
for the game: one or two copies of each hash table, the live copy picked by the level above, files
followed down their hash chains. Every data block, file-table block and hash table is checked
against its SHA-1 up to the top hash in the header, so a wrong table choice or a damaged package is
caught; `--no-verify` skips that. Sources: one package, or a folder searched for packages (a USB
drive's `Content`) and for extracted saves (`...\454109EC\00000001\<save>\`, Xenia's `content`).
Other games' packages, other content types and stray files are skipped and named.
- Saves go under the local profile whatever console profile made them. A source with saves of
  several console profiles stops and lists them (`--profile <XUID>`).
- PROFILE, BUILDYOURAI and HOCKEYCARD are one save each to the game, rewritten under a new name, so
  an import moves every save of those kinds to `save-backups\<time>` (two of a kind in the source:
  the newest name wins). Other saves go in beside the player's, replacing one of the same name.
  Files are written to `save-import-staging` first, outside the content folder the game lists.
- A renamed package (`season copy.con`) goes in under the name of the one file inside it.
- A gamer profile package (`FFFE07D1\00010000`) is read for `454109EC.gpd` (XDBF): achievements
  flagged earned are added to `achievements\454109EC.toml` in the SDK's format, with their unlock
  time; unlocks already there keep theirs.
- The tool refuses while `nhllegacy.exe` runs (unless given `--user-root`), and waits for Enter
  when started by a drop or a double-click.

**Test.** `scripts/stfs-pack.py` builds CON packages from a folder (complete hash tree, unsigned),
laying the blocks down in order rather than with the reader's formulas, and writes GPDs.
`scripts/save-import-test.py` copies this PC's saves (only reading the real folder), renames
PROFILE, BUILDYOURAI, HOCKEYCARD, a DYNASTY and a SEASON as a console would (2013 names), packs
them in different layouts (two hash levels for PROFILE and HOCKEYCARD; read-only; fragmented
chains; live table copies flipped, the others junk; a renamed package), adds a synthetic save with
a subfolder and an empty file, a gamer profile, another game's package and a stray file, and
imports the USB-style folder into a copy of the save folder. 50 checks pass: every imported file
byte-identical, the headers right, the seven replaced singleton saves (with headers) in the backup
unchanged, every other save untouched, achievements merged, a re-import, a damaged package
refused with nothing written, another game's package skipped, two profiles asking which, a source
inside the save folder refused, and a Xenia-style folder imported.

**The game on an imported folder.** An empty save folder plus the importer alone (the five real
saves as console-named packages): `scripts/routes/save-import.txt`, `-Background -Visible`, the
`m4-pc` build, `--app.user_root` on it (`captures/20261218-213605-save-import`). Before the run every
file's last-access time was set to 2001 (NTFS last-access updates are on here), with a control
file beside them. The game went from the autosave notice straight to the main menu (an empty
folder asks the first-run questions, `firstrun.txt`) and opened the Play menu. Afterwards: the imported PROFILE and all five headers had been read, the control
file and the DYNASTY, SEASON and HOCKEYCARD files not (the main menu reads only the profile); the
game autosaved Be a Pro as `BUILDYOURAI 20261219023721` and removed the imported
`BUILDYOURAI 20131105120001`, so it took the import as its own save. No new warnings in the log.

### Open

- **A real console save.** The packages here are ours: a console's are signed, may carry
  thumbnails and real license entries, and can only confirm the hash-tree checks on real data.
  Nothing in a save names the profile, but whether the game accepts a save made under another
  XUID (and a real gamer profile's GPD) needs a save from the user's console.
- **A menu action** (F1: pick a file or folder, import, offer a restart), after the Dock UI port,
  which is reworking the menu now.

## 2026-12-19: F1 on Dock UI's menu, and F1 > Saves

**The menu.** `src/nhllegacy_menu.cpp` (about 1,290 lines) kept a full copy of the settings menu
while Dock UI's SDK 0.13 menu (`dock::rex13::InstallSettingsMenu`, made from it on 12-18) fell
behind. The game now installs Dock UI's and keeps only its own rows (about 250 lines): Refresh
rate, Frame rate, Menus and cutscenes, Movie smoothing, Rest the CPU, Low latency, Check volume,
Button prompts, Frame timing in the log, and its own words for Window mode (the refresh rate put
back on leaving fullscreen), Picture shape (Widen), Render resolution, Texture filtering, Graphics
readback and Volume. Dock UI gained (branch `claude/rex13-menu-port`, off `claude/rex13-app`):
- a game row with an SDK row's section and label replaces it; `SdkSetting::after` places a row
  after another (Check volume after Volume, Button prompts after the stick dead zones);
- `key_rows` (the Keys tab after Controls, its keys in Restore defaults), the Achievements row
  (`AchievementsInstalled()`), controller connect / disconnect toasts, the restart-pending and
  save-failed toasts, `unbind_sdk_settings` (F4 off, its hint gone);
- the Sharpening and upscaling and Output device rows (left out on an SDK without patches 0025 and
  0024) and the 16:10 and ultrawide window sizes;
- Diagnostics always the last settings tab; the `notice` script step; `close` by the sheet's own
  close (12-18's fix); `RestartGame()`.

`scripts/routes/menu-tabs.txt` shoots every tab. Against m4-pc's menu
(`captures/20261219-092754-menu-tabs-before`; the port's in the worktree's `captures/`): the same
rows in the same order on every tab, values as each build's settings file has them, plus the new
Saves tab. No warnings.

**F1 > Saves.** Import a save (one package) and Import from a folder (a USB drive's `Content`, or
another emulator's content folder). Importing while the game runs isn't safe: the game holds its
profile in memory, and its next autosave would write the old one back. So the row opens the
Windows picker (on its own thread, owned by the game's window), checks the choice with a dry run
(every package read and verified), and on success writes `<save folder>\save-import-pending.txt`
and restarts the game (`dock::rex13::RestartGame`). At the next start, before the title runs, the
note is deleted and its source imported (`RunPendingImport`, `src/nhllegacy_saveimport_menu.cpp`),
and a toast says how it went. Several console profiles, damaged packages or no saves end in a toast
and change nothing. `--nhllegacy.save_import_pick=<path>` stands in for the picker in tests, and
then the menu doesn't restart (the restarted game would run the same steps again).

Test, on a copy of the saves with `save-import-test.py`'s USB folder: `save-import-menu.txt`
(the dry run found 6 saves, the note written, the test toast), then `save-import-menu-boot.txt`:
6 imported (PROFILE, HOCKEYCARD, DYNASTY, SEASON, TOURNAMENT with its subfolder, BUILDYOURAI),
the renamed `season copy.con` under its save's name, 2 achievements merged, the 7 earlier
PROFILE / BUILDYOURAI / HOCKEYCARD saves and their headers in `save-backups\<time>`, the note gone,
main menu on the imported profile, and the game autosaved Be a Pro under its own name as on 12-18.
The toast ("6 saves from your Xbox 360. Your earlier ones are in save-backups.") shows from about
2 to 5 s, over the splash.

**Post-merge mode pass** (m4-pc 4cc9cc7, defaults: 1x, 60): all 11 mode routes reach play with
no warnings (`captures/mode-20261219-postmerge.md`).

## 2026-12-19: A soak: one hitch, with stacks; no garbage; clean end scores

While the user was away: three cycles of a full game at 3x, 144 fps, FXAA, readback fast with
`--gpu.xenos.scaled_resolve_log=true` and `frame_log` (yesterday's `match-full-end` steps), then the
stoppages route at 120, 2x with `frame_log` (m4-pc 4cc9cc7, `captures/20261219-093354` to `-115732`).

**The 3x garbage.** None in 3 games (2,736 shots each). Every shot went through a new scan,
`scripts/pink-scan.py` (strongly pink pixels; it picks out the 12-17 garbage shots 08-full-20 and
08-full-25 at 0.05% and 0.12%, and every shot today is 0.00%). And again no partly scaled texture
load: the 52-54 scaled heaps were all made in the first 3 minutes. That makes 7 clean 3x games in a
row since the 2 bad ones on 12-17, which is the item's done-when; it's closed with the cause never
seen, and the log and the scan stay for if it comes back.

**End-score digits.** Clean to the post-game in all 3 (0-6, 0-6, 0-4).

**Game hitches.** None in the 3 stoppages runs. One in the third 3x game, at 826 s (11:28:10, live
play): no swap for 305 ms, a present of 599 ms, and the UI thread busy for 793 ms. The stacks the
sampler logged show the game's busiest threads asleep (`KeDelayExecutionThread`) or waiting
(`NtWaitForSingleObjectEx`, `KeWaitForMultipleObjects`) at 16% of a core each, not busy. Just
before, low latency's wait said three times in a row that the GPU hadn't reached the swap within
100 ms, and the 5 s stats listed the vblank lock thread at 85% of a core (it's never listed in any
other period of these runs). So this one sat on the host's side, between the GPU, the driver and
the display, not in the game's code. No other program was building or running a game, and the
Windows System log has nothing at that minute. Kept open (once in 3 hours of 3x play): the next one
should say whether the vblank lock is spinning, say with a `frame_log` line of its wait times.

**After the merge.** m4-pc 5c80d3d rebuilt (reconfigured for the new source file), and the F1 menu
walked on it (`captures/20261219-120737-menu-tabs-merged`): all 10 tabs, Saves included, as on the
branch.

## 2026-12-19: M4 close-out checks

**Settings survive a restart** (M4's done-when). On a fresh config file (`--app.config_file`) and a
copy of the saves, one run went through F1 changing rows with the menu script, and a second run
started on the same file and only looked (`captures/20261219-123338-persist-change`,
`-123531-persist-look`). 22 settings changed: Picture shape, Refresh rate, Frame rate (120), Menus
and cutscenes, Movie smoothing; Render resolution (2x), Anti-aliasing, Sharpening (CAS), Texture
filtering; Graphics readback (Accurate), Prepare shaders, Rest the CPU, Low latency; Volume (125%),
Check volume (250%), Output device, Mute in the background; Vibration, both dead zones, Button
prompts, Keyboard and Mouse as a controller. All 22 came back: the file was the same after the
second run, and every tab showed the first run's values. Not covered: Frame timing in the log (the
script fell a step behind when the restart prompt opened) and Window mode, Display, Window size and
Mute, which autoplay sets on the command line.

**Smoke.** The boot reference was rebuilt from 3 runs of m4-pc (the main and PLAY menus' daily
content, and the coin bar now loaded; the old reference is in the session scratchpad); boot then
passed. The main menu's left column is masked now: it moves between the two shots a second apart.
Match failed once at 12% of cells (limit 10%, a faceoff by the boards with the crowd in frame) and
passed on the rerun.

**The end-score digits** item is closed by its done-when (7 clean 3x games).

**The vblank lock thread.** The soak's one hitch came with this thread at 85% of a core: it spins
when `WaitForVBlank` comes back at once, which happens while the output isn't refreshing. It now
sleeps 1 ms a loop after 8 early returns in a row and logs how many came back early (at most once
per 5 s), so the next hitch says whether the display stopped refreshing.

**Two more hitch games on the vblank change.** Full 3x games at 144
(`captures/20261219-124215-vbfix-3x-144-1`, `-132523-vbfix-3x-144-2`): no game hitch, no early
`WaitForVBlank` returns, the lock at 143.99 Hz with a mean phase error under 1 ms. No pink garbage
(`pink-scan.py`, 0.00% in all 5,472 shots), and the 51-52 scaled resolve lines are all heaps made
in the first 3 minutes, with no partly scaled loads.

## 2026-12-19: M5 starts: the mods folder and the asset tool

**The mods folder** (`src/nhllegacy_mods.cpp`, SDK patch 0029, `docs/MODDING.md`). Files in
`game\mods\<mod>\` (a package: `mods\` beside the exe) take the place of the game's: a whole
file by its path, an archive's entry under a folder named after the archive, and an entry of a
BIGF archive inside an archive the same way, one folder deeper. `mods\load-order.txt` orders
the mods (lower wins). Patch 0029 lets the title serve a file's bytes in place of the file's own:
for an archive with replaced entries the loader builds a list of pieces: the patched table, runs
of the original, and the new files, each in its entry's own place, with the entries after it
moved by the difference in size. Nothing is copied. A first version put new files past the
archive's end, and the game crashed: one of its readers (`sub_82821CF8`) goes front to back and
skips gaps by reading them into a 4 KB stack buffer, so a far jump overran the guest stack. A
BIGF with replaced members is rebuilt in memory in its own order. A replaced member whose
original was RefPack is stored in a RefPack stream of literals.

**The asset tool** (`scripts/nhl-assets.py`): `list` and `extract` for the game's archives (EB
v3 `.big`, BIGF inside them, RefPack), `topng` and `frompng` for textures, and `unpack` and
`pack` for `.rx2`. The formats are written up in its docstring:
- **EB v3 names have folders:** a u16 folder index before each name, and a folder table after
  the names (count at +22). Bare names repeat across folders.
- **RW4 (an `.rx2` unpacked):** its dictionary (count 0x20, offset 0x30) gives each raster's
  fetch constant (type 0x20003, at +0x1C), and the constant's base address field is the
  dictionary index of its texel block (type 0x10031). The mips sit where the SDK's
  `GetGuestTextureLayout` puts them. Checked on every `.rx2`: 14,719 with textures, all their
  sizes exact. DXT1, DXT3, DXT5 and DXN are supported. Left out: 1,161 8888 textures (jersey name
  bars among them) and 72 cube maps.
- **chunklzx:** `lzx.py` read the chunk records wrong until today (each chunk is u32 0, n, 3,
  then n - 4 bytes of XMem blocks, starting at the alignment). It now has an LZX packer too (one
  verbatim block per chunk, frames realigned to 16 bits).

**What the game needs of a packed `.rx2`,** found one run at a time with centre ice in Toronto
(`centerlogo_27_cm.rx2`):
- The original's bytes served as a mod: the Leafs logo, as without mods (`-163521-center-same`).
- The RW4 bytes with no packing at all: the logo too (`-163908-center-raw`). The game reads an
  unpacked `.rx2` the same.
- LZX stored blocks: a crash in RenderWare (`sub_82718288`) loading into the match.
- A block per frame, no zero byte after the last: another crash there.
- One block per chunk and a zero byte after its last XMem block: no crash, but centre ice was a
  plain blue square (the team colour), even for the original re-packed. libmspack unpacks that
  file to the original byte for byte (a harness on the SDK's copy), so the LZX was right.
- All 16,358 of the game's chunklzx files end with 4 zero bytes after the last chunk. With them,
  the re-packed original shows the logo (`-164341-center-repack-end`), and a test pattern from
  `frompng` shows on centre ice (`-164729-center-ice-end`).

**In game, all of it at once** (`-165304-mods-all`): the test pattern at centre ice, and a test
pattern in Toronto's wide logo (`cache.big` `teamlogoswide/w27.big/42`, a RefPack member of a
BIGF) behind its starting lineup. The lineup doesn't use `teamlogos/t27` or `teamlogossmall/s27`
(an earlier run replaced those and the screen didn't change). No crash in any run since the
splicing.

### Left for later
- 8888 and untiled textures (the jersey name bars) and cube maps in `topng` / `frompng`.
- A real RefPack packer: replaced RefPack members are stored, so they are bigger than the game's.

### Merged into m4-pc
`claude/m5-mods` fast-forwarded into `m4-pc` (`a762f80`) and pushed. The first smoke run after
the rebuild failed every boot shot: the picture was one row taller (717 rows, not 716) and every
edge moved a little. Not the merge: the reference (and the 12:27 run that passed) were at the
shipped defaults (their logs say 1x), and this run read the build folder's `nhllegacy.toml` (3x,
144 fps, FXAA). Narrowed down by runs of the 08:24 build and of `193c2e7` against today's SDK (both
716 rows, at the defaults; the SDK reinstall at 15:07 compiled only the file overlay), and by
`--nhllegacy.mods=false` failing the same. With the settings file aside, boot and match pass.
`smoke.ps1` now moves the build folder's `nhllegacy.toml` aside for each launch and puts it back.

The asset tool's default extract folder, `extracted-assets\`, is in `.gitignore` (game files).

## 2026-12-19: The achievements panel froze the game on close (SDK patch 0030), and L3+R3

**The freeze.** The user, with a DualSense and an Xbox pad plugged in: Circle didn't close the F7
panel, then Windows said the game wasn't responding (no crash report: nothing crashed). It
happened again on the next try, and with the window left frozen `cdbX64 -pv` took every thread's
stack (`captures/20261219-2210-achievements-freeze`). The UI thread was in
`UISystem::DrawOverlays` -> `SyncOverlayBlock` -> `InputSystem::ReleaseUIBlock`, waiting for the
input lock; a game thread held that lock in `XamInputGetState` -> `GetState` -> the SDL driver's
`GetDeviceState` -> `Pump`, which waits for the UI thread (`RunOnUIThread(SDL_PumpEvents)`).
Circle had closed the panel (the log says "panel closed"); the picture froze during its fade. It
needs a controller read through SDL, so no scripted run (autoplay's driver, or keyboard) met it;
the settings menu releases its block the same way.

SDK patch 0030 (`rexhid`): `ReleaseUIBlock` only tries the lock. When it's taken, the release is
counted and the next reader holding the lock (`GetState`, `TakePadPresses`, `GetKeystroke`)
finishes it: the buttons held then stay consumed until let go, then the block drops. Until then
the game still reads a neutral pad, so the press that closed the panel never reaches it. The SDK's
input tests pass (its three SDL tests fail here only because two real pads are connected; they
expect just their virtual one). Checked by the user: Circle closes the panel, no freeze.

**L3+R3** (the user's choice of chord): both sticks pressed in and held for a second open the
achievements panel and close it again, on any controller (dock-ui `577d180`,
`AchievementsOptions::pad_chord`).

## 2026-12-20: M4's last hands-on items: pad switching, TEST ME 7-9, latency on the user's display

The user, with a DualSense and an Xbox pad: the game's prompts followed whichever pad was pressed
on every screen, including right after leaving one, with no crash; one switch found a texture the
game had unloaded and skipped it (the path behind the 12-16 crash, first time it ran). The Keys
tab, the pad toasts and F12 work. The achievements panel needed SDK patch 0030 (entry above).

Latency with `scripts/latency-matrix.ps1` (fullscreen, 2x, overlay off), input to screen in ms:
G-Sync on 43.6 / 59.6 at 60 fps (Low latency on / off) and 27.0 / 34.7 at 120; G-Sync off
(display switched to 120 Hz) 38.6 / 50.7 and 25.5 / 33.9. On is lower in every mode with fewer
late frames. G-Sync was turned off for the run through the NVIDIA Control Panel and turned back
on after (windowed and full screen mode, as before). The first G-Sync launch's VRR probe missed
VRR (90% of frames on fixed refreshes) and ran at 120 Hz; its rerun found VRR. ROADMAP has the
table.

## 2026-12-20: M4 closed

All 35 M4 items done, dropped or moved (the user closed it). Open ends went to their milestones:
to M6, Dock UI's `claude/rex13-menu-port` onto dock-ui's `main` (the submodule's commit
`577d180` isn't pushed, so a clean clone can't build yet), a Switch Pro check of the menu and the
Switch prompts, and the VRR probe on testers' displays; to After 1.0, controller button
remapping (an SDK patch). The past-120 decision is recorded as decided (Frame rate 144; 240 and an
unlocked rate dropped on 2026-12-15). README's status, `docs/BUTTON-PROMPTS.md` and the live
roadmap updated. `m4-pc` merged into `main` (fast-forward; every worktree branch was already in it).

Later the same day: dock-ui's `claude/rex13-menu-port` merged into its `main` (`13fe0aa`, a merge
commit over main's six newer commits: the SDK 0.13 pad watcher through SDL on the UI thread, the
config file's safe start, the licence) and pushed; the game's submodule moved to it. The build had
lost the SDK path from its CMake cache (rexglue_DIR NOTFOUND on a re-configure): configured again
with `-DCMAKE_PREFIX_PATH=E:/Dev/rexglue-sdk-0.13-blur/out/install/win-amd64`, as setup does. Smoke
on that build: boot and match pass (`captures/20261220-065058-smoke.md`). M6's `m6.dockui` done.

## 2026-12-20: M5 rosters: 2026-27 as a ROSTER save, built on the player's PC

`scripts/roster/` (README in `rosters/`). Rule 2 shapes it: a ROSTER save holds whole EA tables,
so it never ships. What ships is `rosters/2026-27/facts.json` (the NHL API's facts) and the tools;
`build.py` makes the save on the player's PC from their own disc's `nhlng.db`.

**The save** (`rostersave.py`, a library the M11 importer can call). The game's own ROSTER save
(made through CUSTOMIZE > Save/Load/Delete > Save > Rosters, on a copy of the saves) is the
reference: name `RosterFile`, version 4, one section with the 39 tables of the `rosters` save
group at fixed capacities (2,456,120 bytes in all), unused rows filled with `DB`, the file ending
`DB DB DB DB`. Two details made the first rebuild 16 bytes short: the players index table
(`caBZ`) has byte 29 of its header set and a 16-byte trailer after its rows, and the next table's
CRC covers that trailer. The writer now rebuilds the game's save byte for byte; from the disc's
database, only the AI growth fields differ (the game works them out at boot). Records' bits that
no field covers are 0 on every used row on the disc, so rewritten rows zero them too.

**Who is who.** 800 players from the NHL API (32 rosters and each player's page; the stats REST
API answered 400). 272 match a row the game already has, by birth date, last name (accents
folded) and goalie or not; they keep their face, name call and photo. The other 528 take the rows
of 2015 players who are on no roster but the NHL and All-Star ones (oldest first), with a generic
face of the same skin tone (the same for a player every build), no name call and no photo. Junior,
European and AHL rosters lose 147 players to the NHL; 2015 players not in use take those places.
National teams, the Winter Classic throwback rosters and EASHL are left as they are.

**Teams.** The NHL and All-Star rosters are one block of 722 rows: 30 teams of 22 or 23 (the
teams with the most players get 23), All-Star teams of 20 by conference. Each team dresses 12
forwards, 6 defence and 2 goalies by our ratings; lines take the best player for each slot, with
a small cost for playing off position; power play by production, penalty kill by defence,
overtime and shootout too; the captain and alternates by NHL games among the best ten (the API
doesn't say who wears a letter). Numbers stay unique on a team, as on the disc: the better player
keeps his, the other gets a free one. Seattle and Vegas players (no team in the 30-team game until
M9) and players a team has no room for are free agents: 280 in all, 118 of them current players.
Utah's players fill Arizona's slot, under Arizona's name and logo for now (decision 3).
`show.py` checks every team: bios agree with rosters, nobody on two teams, 12/6/2 dressed, every
line and unit slot filled once, one captain and two alternates.

**Ratings** (`ratings.py`, ours). Points per game in every league scaled to the NHL and weighted
to recent seasons, NHL ice time and games, ranked within forwards and defence; size, penalty
minutes, faceoffs and age tilt the attributes; a style from the same facts. The game ignores the
stored overall and works out its own from the attributes, on a steeper scale: on the first build
it came out as about 98 - 1.57 x (95 - attribute level), so Koivunen's 74 showed 65. Attributes
are now set around the level that gives the overall we mean; on the next build every Edmonton
and Pittsburgh skater (42) showed within 2 of ours. The game's style labels put grinder at 5 and
power forward at 8 (I had them swapped). Goalies: save percentage outside the NHL less what
today's NHL goalies did in that league above their NHL numbers (measured from the facts: AHL
.009, KHL .015, Czech .020, others .020), and a cap for goalies with few NHL starts. Before it,
Postava rated 87.5 from his Czech and AHL seasons and started for Detroit; now he's 77, behind
Gibson. The game's goalie scale is steeper again: Silovs's 71 showed 54, Hellebuyck's 94 showed
96. All 60 dressed goalies read in Team Rosters (`scripts/routes/roster-goalies.txt`) on two
builds fit game overall = 1.755 x attribute level - 69.0 within about 1.5 (a curve fits no
better; the misses are single players), so goalie attributes are set from that. On the final
build (`captures/20261220-082140-roster-goalies`) 46 of 60 goalies read within 2 of our level,
0.9 low on average; the furthest are 5 off (Ersson low, DiPietro high: save percentage moves
their reflex ratings more than the level does).

**Dates and money.** The game's calendar is 2015-16 until M8, so every date moves back 11 years
(`--year-shift`): ages, contracts and the draft work; birth years show 11 years early. Contracts
are a placeholder by level and age, each team's payroll scaled under $69M (the game's 2015 cap is
$71.4M), until decision 2.

**Stable ids** (for M11): `<saves>\rosters\<save>.ids.json` lists every NHL API id with its game
row and, for the 272 matched players, the EA id.

**Checked in game** (`scripts/roster/run-route.ps1` on a copy of the saves): the game loads the
save at boot with no "damaged" message; Team Rosters shows the new teams and overalls
(`captures/20261220-073346-roster-view`, `…-074947-roster-view`); a Play Now match, Kings at Red
Wings, plays from the 2026-27 starting lineups to live play (`captures/20261220-074256-roster-match`).

**The loader is the game's own.** CUSTOMIZE > Save/Load/Delete > Load > Rosters lists every
ROSTER save by the name in its `.header`: ours as "NHL 2026-27", the game-made one as "ROSTER1".
Loading asks "Are you sure you want to proceed? All unsaved changes will be lost." with Cancel
selected (my first route pressed A and cancelled). With Proceed, loading ROSTER1 brings 2015's
Anaheim back (Perry, Getzlaf, Kesler) and loading ours brings 2026-27's (Lacombe, Carlsson,
Granlund) (`captures/20261220-081023-roster-load`). So M5's loader needs nothing of ours in the
game; M8's Rosters page stays planned.

## 2026-12-20: Decision 3: team names ship, logos are built on the player's PC

The user's call on the plan's decision 3 (logos and team names are trademarks even when the data
is public): a team name is text that identifies a club, so our tools write it; logos are artwork,
so they're only ever built on the player's PC (M10's tool), never in our release. `build.py` now
names Arizona's row 22 Utah / Utah Mammoth / UTA in the roster save's team table. Its art key
(`artabbr` PHX) stays, so the Coyotes' logo, jerseys and arena stay until M10, and the
announcer's name call for the club (by `audioid`) is still Arizona's. No ® after the name: the
game's own names carry one, but we don't claim a registration we can't check. Seattle and Vegas
get their names with M9. Recorded in POST-1.0-PLAN.md, ROADMAP.md and the live roadmap.

In game (`scripts/routes/roster-utah.txt`, `captures/20261220-084955-roster-utah`): Team Rosters
now sorts the club as Utah (between Toronto and Vancouver; the list is by name), but its label
still reads "Arizona". The names on screen come from the language files, not the roster:
`fe/loc/nhl_<lang>.db` in `cacheboot.big`, one table (`LanguageStrings`: string id, hash, text),
with the text in type-14 long strings that `tdb.py` doesn't read yet. Showing "Utah" there means
building an edited copy of the player's own language file into the mods folder on their PC.

The 2026-27 roster is installed on the user's PC (`build.py` run from their Terminal, so the files
land in the real `%APPDATA%`, not the app's private copy): `ROSTER 20261220135459`, the only roster
save there, checks good.

**Portraits** (the user's ask): the 528 new players have no photo. Added to M11 in POST-1.0-PLAN.md
and the live roadmap (`m11.portraits`): import them from NHL 27, then NHL 24 for players NHL 27
lacks, matched through the roster's stable ids, packed as `p<artid>.big` into `mods\imported\`,
with an index `build.py` reads to set `artid` and `hasportrait`. M10's NHL.com headshot tool stays
the fallback. NHL 27's portrait count is still to check when the Frostbite reader exists.

## 2026-12-20: Utah's name in the language files (the names mod)

The label fix the user asked for. `scripts/roster/loc.py` reads and rebuilds the language files:
their two text fields are Huffman-compressed (types 13 and 14), the code ported from the NBA JAM
mod tools' `tdb.py` (MIT, the user's). Two layout details that tool didn't have: an empty text is
"no string" (offset 0xFFFFFFFF, 33 in English), and the file pads to a multiple of 8 before its
CRC. With both, all eight language files rebuild byte for byte.

`build.py` now also writes the mod `NHL 2026-27` into the mods folder (beside the game folder:
`game\mods` in a checkout): the player's own eight language files with Arizona's strings swapped,
by id (`TEAM_TEXTS`): city, team name, nickname, alternate nickname and abbreviation, for both of
the club's id forms (`_22` and `_PHX`/`_ARZ`), so Utah / Utah Mammoth / Mammoth / UTA (Russian
Юта). The logo names (Logo46, Logo64) stay Arizona's, since they name the art. The game's state
and city names (`OSDK_STATE_ARIZ`, `Arizona`, `PHOENIX`) aren't the club's and stay. The mod is
built on the player's PC from their copy, like the save, so nothing of EA's ships.

In game, on the save copy with `--nhllegacy.mods_folder=out/roster-mods`
(`captures/20261220-093109-roster-utah-label`): the log shows the mod's 8 files replacing
`cacheboot.big`'s entries, and Team Rosters' label reads "Utah". Not checked yet: a match's score
bug (UTA) and the other languages on screen.

Installed for the user: `game\mods\NHL 2026-27`, the same bytes as the tested files (`game\` is
git-ignored). The game adds it to `mods\load-order.txt` at its next start. Playing the game's
2015 rosters, a `#` before its line turns the names off.

**The match check** (`scripts/routes/roster-utah-match.txt`, `captures/20261220-095425-roster-utah-match`,
test saves and `--nhllegacy.mods_folder=out/roster-mods`): Play Now, Utah at Detroit. Select Teams
shows Utah / MAMMOTH (14 Downs from the featured Los Angeles: `roster-utah-teams.txt` maps the
list), Starting Lineups "Utah VS Detroit" and "Mammoth", and the score bug in live play
**UTA 0 DET 0**. The match plays from the 2026-27 lineup with no errors in the log. The other
languages are still unchecked on screen. Route note: with the roster save and the mod, the main
menu drops the A at 82 s while it loads, so routes that press A once per menu land one menu short;
the new routes press one more A (the repeated-A routes like `match.txt` aren't affected).

## 2026-12-20: Commentary choice scoped (M13)

The user's ask: a setting in the audio settings that picks the commentary, NHL 27's new booth or
Legacy's NBC voices, expecting the audio tags to need renaming into one set both can use. Scoped
as M13 (after 1.0, after M11's Frostbite reader), planned in
[POST-1.0-PLAN.md](POST-1.0-PLAN.md) and on the live roadmap. Nothing built or measured yet: the
game's dump isn't on this machine.

- **The booths.** Legacy is NHL 15's Xbox 360 and PS3 edition, whose booth is Emrick, Olczyk and
  Ferraro: NBC's voices without NBC's music and graphics, which were in the PS4 and Xbox One
  versions only (Game Informer, 2014). NHL 27's is John Buccigross and Darren Pang (EA's NHL 27
  features page).
- **Feasible, as data.** NHL 27's commentary logic is in a PS5 executable we can't run, so the
  option is NHL 27's voices driven by Legacy's commentary code. The tags go one way: NHL 27's lines
  take Legacy's line ids and are rebuilt into Legacy's bank format, and the game's code is
  unchanged. Kind C: the banks are built on the player's PC from their own NHL 27; we ship the
  code and the id map, never audio or the lines' words.
- **What the game already shows:** commentary and rink speech are separate levels in its own
  Settings, and the mixer has a speech voice (`ch_speech_v`), so the booth is a set of its own.
- **Unknowns the spikes answer:** the speech banks' format and codec (if XMA only, nothing open
  writes it: the fallback is a host-side swap in the SDK's XMA decoder), how lines are picked and
  timed, when banks load (a restart or the next match), what a missing line does, and how many of
  a match's lines NHL 27 has a match for (go at 80%).
- **Decision 5, decided the same day (the user):** a line with no NHL 27 match is silent, so each
  call has one crew; the Legacy booth is never mixed in. Step 1's spike still has to show that a
  silent line doesn't stall the commentary.

## 2026-12-20: M5 `mods\imported\`: the importers' slot, tested with 8,983 files

The last part of "Ready for the post-1.0 importers" (POST-1.0-PLAN.md: a fixed slot for imported
content, below `mods\my`, above other mods, tested at importer scale with no hitch in a match).

**The slots** (`src/nhllegacy_mods.cpp`, `docs/MODDING.md`): `mods\imported` and `mods\my` load
after every mod `load-order.txt` lists, in that order, so the player's own edits win over imported
content, which wins over other mods. They aren't added to the list; a `# imported` line turns one
off, and naming one puts it at that line like any mod. A new `load-order.txt` says so in its header.

**Three things that wouldn't have held at that scale**, fixed before testing:
- Each replaced file kept an `ifstream` open after its first read. MSVC's streams are C runtime
  `FILE`s, 512 open by default, so an import past that would have failed to read the rest. Now a
  mod's file is opened for each read and closed.
- A nested BIGF looked up each new file by a linear scan with a lower-cased copy of every entry's
  name (files x entries). Now a map, built once.
- The log listed every replaced file. Now the first 40 an archive, then "(N more files not listed
  above)"; the same for files one mod takes from another.

`--nhllegacy.read_log` now also logs every read of a mod's file (path, offset, bytes, time).

**The test** (`out/mods-scale`, not in git): `imported` holds 8,983 of the game's own files,
unchanged, extracted with `nhl-assets.py`: `cacherender.big`'s `rendering/player` (1,589: faces and
bodies), `pant` (968), `sock` (954), `stadium` (67, 5-6 MB each, the size of a 2048² DXT5 with
mips) and `icesurface` (472, with the 1024² lightmaps); `cache.big`'s portrait textures for
`playerheadssmall/p0_4000` (3,025, each the XPR2 member of a `p<artid>.big`) and
`teamlogoswide` (1,908); 1.1 GB. A load-order check rides along: `NHL 2026-27` (listed),
`imported` and `my` each hold `nhl_eng_us.db`; the log says "imported replaces NHL 2026-27's" and
"my replaces imported's", and the order is `NHL 2026-27, imported, my (8993 files)`.

`bench-match.txt` on the test saves, frame CSV and log, `out/mods-base` (only the names mod) twice
and `out/mods-scale` three times (`captures/20261220-1039*` to `-1121*`):

| Run | p99 | late | live play >16 ms | >33 ms | max |
|---|---|---|---|---|---|
| base | 7.88 | 10 | 2 | 0 | 19.8 |
| base 2 | 8.04 | 16 | 7 | 0 | 25.0 |
| scale | 8.15 | 30 | 13 | 0 | 26.2 |
| scale 2 (read log) | 7.95 | 8 | 7 | 0 | 27.2 |
| scale 3 (mod reads logged) | 8.07 | 16 | 7 | 0 | 30.7 |

All at 137.6-137.9 fps against the 144 cap. The scale runs are within the two base runs' spread.
The mod reads say why: 4,489 reads, 4,308 at boot (rebuilding the nested archives), 181 at match
load (faces and kits), none in live play; the longest 14.9 ms, 2 over 5 ms. The match start's
77-89 ms frames are the known first-sight frames, in the base runs too.

Boot: `cache.big`'s 3,343 rebuilt nested archives take 1.3 s on the game's loader thread with the
files in Windows' cache, 3.9 s cold; the boot movie keeps drawing, the menu comes that much later.
They're held in memory (`cache.big` 140 MB bigger: the portraits' RefPack members go in stored).
Building each nested archive when the game first reads it would move that out of boot, if M11's
one-step import finds it matters.

Not tested: true 2048² textures. The game has none (its biggest are 1024²), `nhl-assets.py frompng`
keeps a texture's size, and the game's memory is sized for the originals; M11's full-resolution
textures go in at upload instead ("at no cost in game memory").

## 2026-12-20: M5 closed: a fresh install, the 2026-27 roster and a sample jersey mod

M5's done-when: "a fresh install can load the 2026-27 roster and a sample jersey mod without
editing any game file".

**The sample** (`scripts/sample-jersey.py`, `docs/MODDING.md` "A jersey"): one colour of all a
club's jerseys turned into another, keeping the shading, built from the player's own files (it
holds EA's art, so it's never shared). Default Utah, the Coyotes' red to blue (hue 0 to 205).
Where the jerseys are:
- `nocacherender.big`, `rendering/jersey/texlib_<set>_<team>_<n>.rx2`, one a jersey; texture 3 is
  its colours (1024² DXT1), texture 0 the letters and numbers. Teams are the 2014-15 clubs in
  alphabetical order from 0, Winnipeg at 1 (Atlanta's place), Arizona/Utah 22, Toronto 27.
  Utah's 2014-15 home and away are `texlib_1_22_3` and `_4`; `texlib_0_22_0`/`_1` and
  `texlib_1_22_0`/`_1` are older Coyotes sets, `texlib_0_22_3`/`_4` Winnipeg Jets throwbacks.
- Select Jerseys doesn't draw them: it shows a picture of each, an XPR2 in `cache.big`'s
  `fe/ion/artassets/jerseys/jersey_<set>_<team>_<n>.big`.
- Socks and pants are their own textures (`cacherender.big` `rendering/sock`, `rendering/pant`),
  which the sample leaves alone: Utah's socks keep their red stripes.

The first version guessed `texlib_0` was skaters and `texlib_1` goalies, and recoloured `_0` and
`_1` (home, away) only. The match came up red. `--nhllegacy.read_log` (each read of a mod's file)
showed none of them read, and a temporary log of every read of `nocacherender.big` named what the
match does read: one texlib per club, `texlib_1_22_4` for Utah (away) and `texlib_1_1_3` for
Winnipeg, plus `jersey_*` model parts and the name bar. So the sample now does every jersey of the
club; the overlay was right all along.

**The fresh install** (`out/fresh-install`, not in git), three routes:
- `fresh-install-boot.txt` on an empty `--app.user_root` and an empty mods folder: the game makes
  PROFILE, BUILDYOURAI and HOCKEYCARD on its first start (build.py needs the profile folder).
- `scripts/roster/build.py --saves ... --mods ...`, then `scripts/sample-jersey.py --mods ...`:
  the ROSTER save, the names mod and 16 jersey files (8 jerseys, 8 pictures).
- `fresh-install-jersey.txt` on a copy of that: a fresh profile asks first (the autosave notice,
  player type, gameplay, controls, favourite team, the tutorial). Utah is picked as favourite
  (the carousel sorts it as Utah, 4 left of Anaheim), so Play Now's Select Teams starts on it.

`captures/20261220-115554-fresh-jersey2`: the favourite team reads "Utah Mammoth"; Select Teams
Utah MAMMOTH at Winnipeg; Select Jerseys' Away, 2014-15 Home and 2014-15 Away pictures all blue;
Starting Lineups "Utah VS Winnipeg" with Keller, Trocheck, Guenther, Sergachev, Weegar, Vejmelka;
live play with UTA on the score bug and Utah in white with blue numbers and trim. The log: mods
"NHL 2026-27, Sample jersey", `nocacherender.big: 8 entries replaced`, `cache.big: 8`, the 8
pictures read at start and `texlib_1_22_4` at match load; warnings and errors the same as a run
without mods (8 texture-fetch warnings, 7 "no mount covers").

M5 is closed. First sight at a match's opening (optional) moved to After 1.0.

## 2026-12-20: Mods: nested archives served as the game reads them (importer-scale boot 1.3 s to 82 ms)

Follow-up to the importer-scale test above, for M11's imports (`src/nhllegacy_mods.cpp`).

**Before:** when the game first opened `cache.big`, every nested BIGF archive with a replaced file
was rebuilt in memory: the archive and each mod file read whole. With the scale set (rebuilt as
`out/mods-scale`: the same 3,343 portrait and logo pictures in `cache.big` and 4,050 files in
`cacherender.big`, 1.1 GB) that took 1,337 ms on the loader thread and held 140 MB more.

**Where the time went** (timed with a temporary log): not the 1.1 GB. A packed (RefPack) original
is replaced by a packed file, so each mod file's first 5 bytes are read to see whether it already
is: 3,343 file opens, 1,199 ms (about 0.27 ms an open on this PC, likely Defender; 0.18 s on 8
threads). The other 408 ms were three small reads of `cache.big` per nested archive.

**Now:**
- A nested archive is planned from its table alone: a `SpliceOverlay` of its patched table, runs
  of the original, the mod files and padding, the way EB archives already were. Nothing is read
  until the game reads it, and nothing is held.
- Stored RefPack (`RefPackStoredSource`) is made as it's read, for any offset and length.
- The mod files' first bytes are read on up to 8 worker threads from `InstallMods`, for files under
  a `.big` folder inside an archive; the archive waits for them only if it's opened first.
- Each nested archive's start (table and, in small ones, its files' first bytes) in one read.
- The log gives each archive's build time ("built in N ms").

**Checks:**
- `cache.big` builds in 82-83 ms (was 1,337); `cacherender.big` 13 ms as before.
- Every byte the same: a temporary log hashed the whole overlay (FNV-1a) with the old code and the
  new. `cache.big` (452,764,384 bytes) `7420050006cf26ec` both, also read in 55,000 pieces of
  1-16,384 bytes; `cacherender.big` `6f36981a7ac9c9f4` both.
- The sample jersey on a fresh install (`fresh-install-jersey.txt`, its Select Jerseys pictures
  are nested files): blue on Select Jerseys and in live play, no read errors
  (`captures/20261220-131502-fresh-jersey-lazy`).

Not measured: a cold file cache (it was 3.9 s); the opens now run beside the boot instead of on
the loader thread. One change in behaviour: a mod file that can't be read when the archive is
planned used to be left out; now it's kept, and the game's read of it fails with the log's
"couldn't read" line.

## 2026-12-20: Asset tool: every texture in the game (8888, linear, cube maps)

Optional follow-up to M5, for M10's arena work and M11's kits (`scripts/nhl-assets.py`, commit
`e82eda2`). A survey read every `.rx2` in the game's EB archives: 16,260 files, 29,171 textures.
`topng` and `frompng` now take all of them, each one's layout adding up to its block's size:
- **8888** (1,161; 8in32, A R G B like the menu pictures): the jersey name bars
  (`rendering/jersey/name_*_cm.rx2`, 256², white with the letter areas in yellow) and some
  effects. All but one are linear, not tiled: rows of 256 bytes, mips too (the SDK's
  `GetGuestTextureLayout`). Through `topng` and `frompng` their base bytes come back unchanged,
  all 1,161.
- **Cube maps** (72): the arena reflections on helmets (`cacherender.big`,
  `rendering/enviro/helmet_<team>.rx2`, 256² DXT5: helmet_10 is Detroit's arena, the Red Wings
  logo at centre ice on -Y) and the trophy's. Six faces a level, each laid out like a 2D surface,
  `bytes` apart; the next level after all six. The PNG is the faces side by side, +X -X +Y -Y +Z
  -Z. DXT re-encoding moves them about 1 level a channel, as any DXT texture.

RefPack packing was left out: the mods folder already serves stored RefPack the game reads, so
packing would only save memory.

## 2026-12-20: The clubs' own captains and alternates; M7 is now M14, on hold; the M6 plan

- **Letters** (`rosters/2026-27/letters.json`, `build.py`, commit `a1e9d83`): the NHL's API has no
  captaincy, so the C and A's come from Wikipedia's list of current captains and alternates
  (edited 2026-12-01). All 103 names matched a player of the same club in today's `facts.json`
  ("Alexander Ovechkin" is "Alex" there), a check that the list was read right. The game's own
  data has one C and two A's on every one of its 30 clubs, so the build keeps that shape:
  Columbus, Detroit and Vancouver have no captain and give the C to their alternate with the most
  NHL games (Werenski, DeBrincat, Boeser), clubs rotating more than two alternates keep the two
  with the most, and Columbus's two missing A's (the page lists Werenski and "rotating") go to the
  most NHL games among its best ten. Dry run: "letters: 30 clubs' own".
- **M14** (the user, 2026-12-20): Linux, the Steam Deck and the Vulkan work move from M7 to M14,
  on hold until further notice. `roadmap.json` gets `"on_hold": true`: the milestone stays listed
  but is left out of its group's figures (`roadmap.py`, the page); After 1.0 is 41-51 weeks by the
  plan without it.
- **M6 plan** (`docs/M6-PLAN.md`, now `docs/1.0-PLAN.md`): three open decisions in `roadmap.json` (where 1.0 is published,
  how releases are built since GitHub's runners can't run the code generator without
  `default.xex`, and how the launcher builds the logo art without Python or ffmpeg), the work in
  order, about 3 weeks.

## 2026-12-20: Utah's name in every language the game has

The names mod writes all eight language files (`build.py` TEAM_TEXTS); only English had been seen.
The boot language select is a carousel, Right from English: Svenska, Suomi, Deutsch, Français,
Русский, Čeština (`nhl_lng_lg.db` is the game's upper-case copy, not a menu language). Czech and
Finnish have no Xbox console language, so `--kernel.user_language` can't pick them; the routes
press Right at 14 s, then A. Each run then follows `roster-utah-match.txt` to Starting Lineups on
the test saves with `out/roster-mods` (`captures/20261220-1323*-utah-rus` to `-1343*-utah-cze`).

In all six, Select Teams shows "Utah" over MAMMOTH against Detroit / RED WINGS, and Starting
Lineups "Utah vs Detroit" (or "Utah - Detroit") with Mammoth on the team bar and Utah's 2026-27
lineup. The menus are in each language; the game writes club cities in Latin in Russian too
("Utah" beside "Detroit"), so the "Аризона" swap is for other text. Each run's log has the same 89
warnings and errors as the others, none from the mods.

## 2026-12-20: 1.0 re-planned: the launcher first, HUT in 1.0, public at 1.0

The user's calls on the M6 plan's open decisions:
- **Releases are built by the launcher on the player's PC**, as the NBA Jam and 3on3 ports do
  (Dock UI's `Dock.Launcher`: the Build Tools, the build pipeline, updates, problem reports). A
  release is the launcher and a build kit, with no game files or recompiled code, which also
  settles what the release holds. "The full Dock UI" goes first.
- **The logo art is built in C++ inside the game.**
- **HUT is in 1.0.** The repo goes public when 1.0 is ready, after the launcher and HUT.

The roadmap's road to 1.0 is now three steps, the last of them with id `1.0`:
- **M6, launcher and build kit** (2.5-3.5 weeks): Dock UI on its `main` (done), the launcher, an
  XDVDFS reader in `Dock.Launcher` (NHL Legacy is a disc, the NBA Jam and 3on3 ports read
  packages), the kit and release script, the art in the game, the launcher's pages, the crash
  handler, RecompLauncher.
- **M7, Hockey Ultimate Team** (4-6 weeks): the spike's done items, then the replies, the catalog
  from the rosters, progress in a file, versions from the running game, the server inside the
  game. M7 was Linux and the Steam Deck until this morning; they're M14.
- **1.0, release** (1-1.5 weeks): docs, issue templates, the testers' checks, the repo public,
  the done-when test.

The done-when now leaves out the one-time build: compiling the generated code here took 2,316
CPU-seconds (the latest build of each of 1,088 objects in `.ninja_log`, longest 30 s), about 2.5
minutes on this PC's 16 threads and 5-15 on a player's, plus the Build Tools download. (Those were
RelWithDebInfo builds. The launcher's Release build took 90 s here the same day: next entry.) Plan:
`docs/1.0-PLAN.md` (was `docs/M6-PLAN.md`). By the plan 1.0 is 7-10 weeks away; the live
roadmap's pace says 1-2, which won't hold for HUT, whose catalog has to be built.

## 2026-12-20: The build kit, built the way the launcher builds it

M6's first step, a dry run of the release before the launcher exists.
- **`scripts/make-release.ps1`** (after NBA Jam's `make_release.ps1`):
  - **What it writes:** `out\release` with `buildkit\kit.json`, `buildkit\source` (109 tracked
    files) and `buildkit\sdk`, plus a README and the licences. The source is CMake, the manifest
    and function lists, `src`, `thirdparty` without Dock UI's `wpf` and `tools`, `assets\boot`,
    and the two tools the build compiles. The SDK is the installed one's Release files.
  - **Size:** 48 MB. The launcher is added once `launcher\` exists.
  - **The guard** refuses game files, a prebuilt game, generated code and shader caches. It
    allows `.xpr` only in our own `assets\boot`.
- **`scripts/kit-build.ps1`** follows Dock UI's launcher core (`BuildPipeline.cs`) step by step:
  - copy the kit's source to a work folder, point the manifest's `game_root` and `file_path` at
    the game folder;
  - configure with Ninja, Release, and the Build Tools' own Clang, CMake and Ninja against the
    kit's SDK;
  - `nhllegacy_codegen`, then configure again, then build with the launcher's job count;
  - copy the exe and DLLs.

  Run inside `E:\Dev\devenv.cmd`.

**Times, two runs on this PC** (16 threads, 16 jobs, from an empty work folder):

| Stage | Run 1 | Run 2 |
|---|---|---|
| Prepare | 2.6 s | 1.9 s |
| Recompile | 18.7 s | 18.6 s |
| Compile | 70.6 s | 69.5 s |
| Install | 0.2 s | 0.2 s |
| **Total** | **92 s** | **90 s** |

The generated code is 730 files (384 MB), and the work folder 687 MB. The 2,316 CPU-seconds
measured that morning were RelWithDebInfo; a Release build without debug info is much quicker.
A player's PC with a third of these threads would take a few minutes.

**The kit-built game passes the smoke match**
(`captures/20261220-142604-kit-build-smoke`, `shot-check.py check match`: lineups 4% of cells
out, live play 1%, limit 10%).
- **Setup:** `autoplay.ps1 -GameExe` on `out\kit-test\install\nhllegacy.exe`, a copy of the saves,
  the shipped defaults (no settings file).
- **SDK:** its DLLs are the kit's Release ones, which have the patches. Both configs were
  installed at the same time on 12-19.
- **Errors:** its log has the same 7 "no mount covers `cache:`" errors as every run.

**Found:**
- **The shader cache can't ship any more.** The kit-built game started with none and made 268
  pipelines: 25 at boot, 243 after Starting Lineups, 40 of them in live play. The testers'
  package ships this PC's cache to avoid that. Its `.xsh` files are the game's shader microcode,
  so they're out under the user's call. The pipeline descriptions (`.xpso`, `.xrtp`) are hashes
  and states. Plan: ship those, and get the shaders from the player's disc at first start (new
  item `m6.shaders`).
- **The game already runs from a disc image** (an `.iso` next to the exe or in `game\`), so the
  launcher needs only `default.xex` out of the disc for the recompile.
- **`Dock.Launcher` is on dock-ui's local `launcher-core` branch** (`d5e3b24`): one commit, 17
  behind dock-ui's `main`, not on GitHub, and not in our submodule. It reaches dock-ui's `main`
  with the user's OK.
- **The launcher core installs only the exe and DLLs.** NHL's profile adds `dock-fonts` and
  `nhllegacy-import.exe` (`AfterInstall`); `kit-build.ps1` copies them already.
- **Still to check on a clean account:** the Visual C++ runtime (the testers' package carries it
  app-local).

## 2026-12-20: The disc image read in C#

M6's disc item, in Dock UI's launcher core (dock-ui `0d0e073`, local branch `launcher-disc-image`
off `launcher-core`, in the worktree `E:\Dev\dock-ui-disc`).

- **`XdvdfsImage`:** finds the game partition at any of the four places (a trimmed image at 0, full
  XGD3, XGD2 and XGD1 dumps), walks every folder's binary tree, reads one file or unpacks them all.
  A damaged image fails with a message, never a hang: every folder and entry is visited once, every
  offset and size is checked against the file, and a name like `..` or one with a slash is refused.
- **Into the launcher:** `GameSource` takes a disc image, or finds one in a picked folder
  (`GameProfile.OnDisc`: discs before packages, and the messages ask for a disc image). The build
  pipeline unpacks it after checking the drive's free space.
- **`$SystemUpdate` left out:** every Xbox 360 disc carries the console's system update (151 files,
  158 MB on ours). extract-xiso skips it by default, which is why `game\extracted` has no such
  folder; the game never reads it, so unpacking skips it too.
- **Tests:** 19 new (45 in all, all pass), on small disc images the tests write: the four partition
  places, a folder of 300 names (a tree nine deep, a table over several sectors), unpacking,
  cancelling, another game's disc, a disc without `default.xex`, a file that isn't a disc, and eight
  kinds of damage (entry loop, folder loop, a file or folder past the end, a short table, `..`, a
  slash, an empty name).
- **On the user's disc** (`NHL Legacy Edition (USA, Europe)`, 8,738,846,720 bytes):

  | Check | Result |
  | --- | --- |
  | Partition | `0x2080000` (XGD3) |
  | `GameSource.Resolve` | 19 ms, `DiscImage`, `default.xex` the known version |
  | Finding it in its folder (5 disc images there) | 6 ms |
  | Files | 20 game files + 151 in `$SystemUpdate`, 3 folders |
  | Against `game\extracted` (extract-xiso) | same 20 paths and sizes, same SHA-256s |
  | Unpacking 6.3 GB | 2.8 s (to C:, the image on E:) |

- **Not done: running from the image without a copy.** The plan was to take only `default.xex` out
  for the recompile and let the game run from the `.iso`. But `mods\` and `boot-art\` sit beside
  `title.game_root`, so pointing the game at the image where the player keeps it would put them
  beside that `.iso`. That goes with the launcher's folder layout (a hard link next to the exe on
  the same drive, or the game's mods and boot art beside the exe), so it moved to the launcher item.
  Until then the launcher's `game\` is an unpacked copy, as for a package.

## 2026-12-20: Crash handler: a minidump beside the log (M6)

A crash now leaves `nhllegacy_crash_<yyyyMMdd-HHmmss>.dmp` next to the log in use, and a box that
says where both are and how to send them. In the game (`src/nhllegacy_crash.cpp`), not an SDK
patch: no reinstall of the shared SDK.

How it sits with the SDK's crash reporter (`crash_win.cpp`):
- The SDK's reporter is an unhandled-exception filter (installed in `rex::Init`, again with the
  title's options once the log is open). Ours is installed in `OnInit` over it, so it runs first
  and calls the SDK's filter before writing the dump: the log keeps the SDK's exception,
  registers, stack and backtrace, then gets "nhllegacy: crash dump <path> (1.0 MB, written in
  69 ms)". The SDK's own box is turned off once ours is in (`GetCrashOptions`); a crash before
  `OnInit` still shows the SDK's box.
- Handled exceptions never get there: guest memory faults go to the SDK's vectored handler, and
  the generated code's `__except` blocks catch the rest. C++ exceptions are passed through to the
  CRT (terminate, then abort), so the abort path writes their dump, with the exception record.
- A stack overflow is dumped before the SDK's report (the report needs stack that may not be
  there). SIGABRT (abort, failed asserts, uncaught C++ exceptions) and the CRT's invalid-parameter
  handler are covered too. The dump is written by a thread started at boot (MiniDumpWriteDump
  shouldn't run on the crashing thread), which also shows the box; a second crashing thread waits.
- Exit codes are the crash's own (0xC0000005, 0xC00000FD; 3 after abort), with no Windows error
  window. The newest 5 dumps are kept.

The box: "NHL Legacy has crashed", the folder, the log's and the dump's names, then "in the
launcher, Report a problem packs them for you. In a test build, run Share Logs". None in autoplay
runs, without a window, or with `--nhllegacy.crash_box=false`, which `autoplay.ps1` now passes;
the dump is written either way. When a run crashes, `autoplay.ps1` copies the dump into the
capture folder and names it in its error. Share Logs packs the newest dump if one of the packed
sessions wrote it, copied as it is: the logs have the user name blanked, a dump can't be, so the
testers' README says that its folder paths can show it.

Dump contents (`MiniDumpWithThreadInfo | WithIndirectlyReferencedMemory | WithUnloadedModules |
WithFullMemoryInfo | IgnoreInaccessibleMemory`, 0x21860): every thread's stack, registers and
name, the memory the stacks point to, the module and memory-region lists, and a comment stream
with the build and the log's name. Not guest memory, not the modules' globals, not handles or the
environment. Measured on this PC, after boot, release build with PDB:

| Test crash (`--nhllegacy.test_crash=`) | Size | Written in | Stack in cdb (`.ecxr; kn`) |
| --- | --- | --- | --- |
| `main` (posted to the UI thread) | 1.0 MB | 187 ms | TestCrashMain, rexuird ExecutePosts, App::RunFrame, wWinMain |
| `worker` (a host thread) | 1.0 MB | 69 ms | TestCrashWorker, TestCrashThread |
| `guest` (render thread, in VdSwap) | 1.0 MB | 66 ms | TestCrashGuest, `__imp__VdSwap`, `sub_827F1C88`... |
| `guest:200` in a match (bench-match) | 1.1 MB | 121 ms | as above |
| `stack` (stack overflow) | 2.1 MB | 166 ms | TestCrashStack, recursing |
| `abort` | 1.0 MB | 69 ms | OnAbort, ucrtbase abort, TestCrashThread |
| `throw` (uncaught `std::runtime_error`) | 1.0 MB | 68 ms | the C++ exception record, its message readable |

78 threads with their names. Other flags measured: +HandleData 1.2 MB, 101 ms (handle names hold
file paths, so it stays out); +DataSegs 40.1 MB, 251 ms; `--nhllegacy.crash_dump_flags` sets any
(debug builds' settings). The box showed on top and closed with OK, also with the UI thread dead;
with `crash_box=false` and `--app.log_root` elsewhere the dump went to that folder and the game
ended by itself 11 s in.

Open:
- A player's dump needs the PDB of the player's own build: the launcher builds the game on their
  PC, so the kit has to keep the PDB (or build deterministically) for a problem report to be read.
- `__fastfail` (stack-buffer overrun, heap corruption) ends the process without any handler; only
  Windows Error Reporting's LocalDumps could catch it, and that is a machine setting.
- An uncaught C++ exception off the main thread shows in the log only as "SIGABRT": the CRT's
  terminate handler is per thread, so the SDK's message for it runs on the main thread only. The
  dump still has the exception and its message.
- The invalid-parameter path is in but wasn't forced in a test.

## 2026-12-20: The launcher, playing from the disc image (M6)

`launcher\` is the NHL Legacy launcher: nbajam's window (`E:\Dev\nbajam-recomp\launcher`) on
Dock UI's shared core (`Dock.Launcher`) instead of nbajam's own copies of it. Taken out: the
player name, nbajam's mods and the video reset (the mods page and the settings cards are M6's
pages item). NHL's own: the words, the accent (`#FF575C`, the game's overlays), the banner and
icon (`launcher\make-art.py`, from `assets\boot`'s clouds and logo only), and "NHL Ultimate
Legacy" in the title bar (the user). Achievements read `%APPDATA%\NHLLegacyRecomp\achievements`
(3/49 shown from the real list), or `user\` beside the exe in a portable copy.

The game plays from the player's `.iso` where it is (the user's call). How:
- **The build** takes `default.xex` out of the image into the build tree and recompiles from
  there; the Unpack stage shows "Plays from your disc image, nothing to unpack". Nothing goes in
  `game\`.
- **The install** writes `title.game_root = "<the image>"` at the top of `nhllegacy.toml`, with
  forward slashes. It was `game_data_root` first, and the game didn't start: the SDK reads the
  file as TOML with tables, and a top-level `game_data_root` is an old flag name its alias list
  drops ("--game_data_root was not provided"). `title.game_root` (or `[paths] game_data_root`)
  is the setting. The game's help text for a missing copy said `game_data_root` too; fixed.
- **Dock UI's `GameConfig.Set` appended a new key at the end of the file**, where TOML reads it as
  the last table's (`[gpu]` in the test file), and in a file with both line endings it split
  nothing and appended too. It now puts a new key above the first `[table]`, as the game's own
  writer (`dock::WriteTomlLine`) does, and keeps each line's ending.
- **`mods\` and `boot-art\`** sit beside the exe when `title.game_root` is a file (a disc image),
  else beside the game folder as before, so a source checkout still uses `game\mods`
  (`BesideGameFolder` in `nhllegacy_settings.cpp`, used by both). The startup log now names the
  game files in use when the settings file or command line set them ("(title.game_root is set)").
- **A moved image:** the ready screen and Play say where it was and to put it back or pick it
  again; `--play` exits with 4101 and says the same. Picking the same disc again needs no
  rebuild (same kit, same `default.xex`): the launcher only points the game at it.
- In Dock UI (`6b2b06f`, merged into its `main` and pushed as `b5dd58f`): `GameProfile.DiscImageSetting`
  and `InstallExtra` (NHL's `dock-fonts` and `nhllegacy-import.exe`), `GameSource.Installed()`,
  `UseDiscImage`, `TakeXex`; 49 tests (4 new).

End to end on this PC, from `make-release.ps1 -AllowDirty` (`out\release`, 117 MB):
- `NHL Legacy Launcher.exe --prepare --game=<the .iso>`, with a `nhllegacy.toml` that already had
  a `[gpu]` table and mixed line endings: built in 95 s; `title.game_root` landed above `[gpu]`;
  no `game\` folder and no build tree left; the folder is 235 MB besides the image. A second
  `--prepare` says "Already built".
- The smoke match on that `nhllegacy.exe` (autoplay `-AutoGameRoot`, a copy of the saves), with
  `mods\` (the 2026-27 roster) and `boot-art\` copied beside the exe: the log names the image
  "(title.game_root is set)", the mod in `out\release\mods` and the boot art from
  `out\release\boot-art`; lineups, live play with the 2026-27 roster, the same 7 "no mount
  covers cache:/update:" lines as every dev match today and nothing else.
- The window from the release folder: the ready screen ("Plays from NHL Legacy Edition
  (USA, Europe) (...).iso"), and the disc image passed to it shows as a verified 5.9 GB disc
  image, played where it is.

Not exercised: the Build Tools install (this PC has them; the done-when's clean account covers
it), and the window's own Build click (the same `BuildPipeline` the command line ran).

## 2026-12-20: The shader cache, built from the player's disc (M6)

A release can't ship this PC's shader cache: its `.xsh` is the game's shader microcode. Without
one, a first match makes its pipelines as it plays and skips the draws that aren't ready yet (LOG
2026-12-12). So the game builds the cache from the player's disc when it starts
(`src/nhllegacy_shaders.cpp`, `039c018`).

**Where the shaders are.** This PC's cache (the build folder's, every scripted run adds to it)
holds 866 shaders: 529 vertex, 337 pixel.
- **On the disc:** 863 are in `boot.big`, uncompressed, in its `shaders/*.fxo` effect files. The
  bytes are the same as the cache's, in the console's byte order.
- **In the game's image:** 3 small ones (two vertex shaders of 24 and 27 dwords, a 9-dword pixel
  shader) are in the xex at `0x822FFB18`-`0x822FFC8C`, its D3D's own. By `OnTitleLaunch` the
  image is in guest memory.
- **Pixel shaders** are the disc's byte for byte (335). The NHL 94 star shader is the disc's with
  the title's own fix (`FixShaderFromDisc` in `nhllegacy_shaderfix.cpp`).
- **Vertex shaders** are the disc's as the game's D3D binds them to a vertex declaration:
  - it fills in each vertex fetch's layout (format, offset, stride): 6,053 dwords in 527 shaders;
  - it turns the code for an element the declaration doesn't have into its no-op (`c8000000
    00000000 02000000`): 243 instructions;
  - it copies the shader with whatever followed it in memory: 16 dwords after the last
    instruction;
  - it rewrites one instruction in 5 shaders (the missing element's default value).

**The list** (`assets/shaders/454109EC.shaders`, 113 KB, a resource of the exe):
- for each shader: where it is (`boot.big` offset or guest address), its size, its XXH3 and the
  binding's changes;
- the changes: the fetches' changed bits as XOR masks; everything else as the bound shader's own
  dwords (the no-ops, the filler, the 5 rewritten instructions), never derived from the disc's;
- the writer checks every changed dword against the shader's control flow (fetch, no-op, after the
  last instruction, or one of at most 2 rewritten instructions) and takes nothing else;
- this PC's pipeline descriptions, once each: 571 (the SDK's `.xpso` had 1,287 records, a
  pipeline appended again when a run makes it anew), and 38 render target pipelines. Hashes and
  render states.

So the list holds no microcode of the game's. `scripts/shader-list.ps1` writes it from the build
folder's cache (`--nhllegacy.shader_list`, 12 s, the same bytes on a second run); rebuild the game
afterwards to embed it. `make-release.ps1` puts `assets\shaders` in the kit.

**At launch** (`OnTitleLaunch`: the disc is mounted and the image loaded; the GPU opens its cache
only after it, in `TitleRuntime::Launch`):
- the shaders the `.xsh` lacks are read (`boot.big` in one read, the image from guest memory), the
  changes applied, each checked against its hash, and appended;
- the descriptions the `.xpso` and `.xrtp` lack are appended;
- what the player's own runs added stays; a file from another SDK version is left for the SDK to
  empty; a damaged record cuts the file where the SDK stops reading;
- the disc is read as it is, mods or not (`ReadOriginalFiles` in `nhllegacy_mods.cpp`, the
  overlay is skipped for that one open);
- `--nhllegacy.shader_cache_from_disc=false` turns it off.

**Checked** (smoke match routes, a copy of the saves, `--log.categories.gpu=debug`, which logs
each pipeline made; an empty `--app.cache_root` unless said):

| Run | Cache built | Pipelines made after boot | Shots |
| --- | --- | --- | --- |
| Dev build, 1x, 60 fps (`match`, `-190617-shaders-fresh-1x60`) | 866 shaders in 7 ms | 0 (554 at boot, 111 ms) | live play drawn whole |
| Dev build, the user's 3x, 144 fps (`smoke-match`, `-191156`) | 866 in 7 ms | 0 (554 at boot, 107 ms) | pass: lineups 4%, play 0% |
| Rebuild off, 1x, 60 fps (`-191619-shaders-off-1x60`) | none | 237: 13 in menus, 48 loading and at lineups, 164 from the cut-scenes into live play | pass: 6%, 0% |
| Release `039c018`, launcher-built from the `.iso` (`-193631-shaders-release-final`) | 866 in 10 ms | 0 (554 at boot, 83 ms) | pass: 3%, 2% |
| An older cache (401 shaders, 253 pipelines) and a mod that grows `boot.big` by 8 KB (`-192819`) | 465 added, 401 kept; 318 pipelines added | (boot only) | - |
| Second start on that cache (`-192853`) | all there, 5 ms | (boot only) | - |
| The older cache with record 100 of its `.xpso` damaged (`-193338`) | cut at 100, 471 added | 554 at boot | - |

- **Same as this PC's:** the rebuilt `.xsh` is byte for byte this PC's (651,956 bytes), and so is
  the `.xrtp`. This PC's own full cache also makes 554 pipelines at boot from its 571
  descriptions. None of the files grew during a match.
- **The release:** `make-release.ps1` (117 MB). Its launcher's `--prepare --game=<the .iso>` built
  the game in 99-109 s.
- **First start with a new exe:** the first release run (`-192315`, the list before its
  pipelines were made unique), with the driver's own shader cache cold for it, made the 554
  pipelines in 2,571 ms, behind the splash. Later starts took 83 ms.
- **Warnings:** the same as the kit smoke run's (`-142604`).

Open:
- The descriptions are the default render path's (`rtv`). With `rov` or Vulkan the shaders come
  from the disc, but the pipelines are still made as the game draws.
- A shader no route on this PC reached is still made as it's first drawn. Refresh the list when
  runs add shaders: run `shader-list.ps1`, then rebuild.
- The testers' package (`package.ps1`) still copies this PC's cache files. The exe no longer needs
  them.

## 2026-12-20: The launcher says NHL Ultimate Legacy everywhere (M6)

The title bar and window title already said "NHL Ultimate Legacy". Now the rest of the launcher
does too, at the user's request:
- **The exe:** `NHL Ultimate Legacy Launcher.exe` (the `.csproj`'s `AssemblyName`), with the same
  Product and Description. The release README and `make-release.ps1` name it.
- **Messages:** the error box, the "Game built" and update toasts, the RecompLauncher dialog and
  the update button's tooltip.
- **Kept:** "NHL Legacy Edition" where it means the disc (the disc picker, "Verified copy of NHL
  Legacy Edition", the profile's `Title`).
- **Updates:** Dock.Launcher's updater looks for its own exe name in a release. No release is
  published yet, so no installed launcher looks for the old name.

Checked: `dotnet build launcher -c Release -warnaserror` (0 warnings), and the launcher's own
`toast` and `ready` screenshots.

## 2026-12-20: The logo art, built by the game from the player's disc (M6)

The new logo sits on some of the game's own pictures: the Game Manual's covers, the HUT tutorial
(English and French), the world map, a HUT pack card and the intro movie. What's made for those
holds the game's pixels, so no release can carry it. Until now `make-boot-art.py --game-art-only`
built them into `boot-art` with Python, OpenCV and ffmpeg, which players don't have. Now
`nhllegacy.exe` builds them itself, from the player's disc, when the files are missing
(`src/nhllegacy_artbuild.cpp`).

- **What ships:** numbers and the user's logo (`scripts/art-recipe.py` writes them):
  - `src/nhllegacy_art_recipe.inc`: where each picture is on the disc and its texels' hash, and
    the old logo's fitted place on each (SIFT and RANSAC here, a 2x3 matrix there);
  - the intro's per-frame values and fingerprints;
  - `assets/boot/layers/`: the new logo as each picture shows it, the user's art alone (5 PNGs,
    319 KB).
  - The disc is checked by hash, so the numbers fit every copy.
- **What runs on the PC** (`src/nhllegacy_image.cpp`):
  - DXT decode, as Pillow decodes it, and a DXT1/DXT5 encoder of our own (no `stb_dxt`);
  - the Xenos tiling;
  - Pillow's alpha compositing and Gaussian blur;
  - OpenCV's dilate, `warpAffine` and Telea inpainting.
  - OpenCV 5.1 warps in double-precision coordinates, not 4.x's 1/32-texel fixed point; checked
    against cv2.
- **The pictures:** built on a thread at `OnTitleLaunch` in 1.6 s. The boot-art folder's first
  read waits for it, well before the game wants any of it. Only missing files are built.
- **The intro:** its model needs the old logo as the movie shows it, and a texture-derived one
  was off by up to 238 levels at the logo's edges. So the first time the intro plays, the game
  sums its own VP6 frames 300-364 (the hold) as it decodes them, through the VP6 frame hook. At
  frame 364 it finishes the model and writes `intro-logo.bin`. That first intro keeps the old
  logo; from the next start it's swapped.
- **Settings:**
  - `--nhllegacy.boot_art_build=false` turns it off.
  - `boot_art_folder` and `boot_art_dump` are developer settings for the checks below.

Checked against the Python builder, from an empty folder:

| What | Result |
|---|---|
| The 11 pictures before encoding | byte for byte make-boot-art.py's (warp, inpainting, compositing, bleed) |
| Encoded (PSNR against that picture) | ours 38.6 dB on the HUT tutorial and 43.3 on the manuals, Pillow's 34.9 and 38.9; the 8888 world map and pack card exact |
| `intro-logo.bin`, recorded at 60 fps (`-201542`) and at the user's 3x/144 (`-201928`) | the same file both times (1,841,036 bytes). Header, regions, frame values and alpha layers are Python's exactly; `lo` within 1 level at a few pixels (the game's VP6 against ffmpeg's) |
| Second start, 60 and 144 (`-201706`, `-202052`) | the new logo in the intro's fade, hold and press-start screen |
| Game Manual (`-202232`) | `MANUAL_3` swapped from the built file |
| The release (`10a6238`, 118 MB), its kit built as the launcher builds it (112 s with the release), into an empty folder (`-202929`) | the same 12 files, byte for byte; the pictures took 2.8 s |

Open:
- **The PlayStation and Switch prompts** (`prompts-*.bin`) are the boot-art folder's other files
  that hold the game's pixels. `make-boot-art.py` still builds them, and the game doesn't yet,
  so a release has no PS or Switch prompts. Next.
- **`setup.ps1`** still runs `make-boot-art.py` for a source checkout; it can stop once the prompts
  are built in the game too.

## 2026-12-20: The PlayStation and Switch prompts, built by the game (M6)

On a PlayStation or Switch pad the game swaps the textures that show Xbox buttons for redrawn
ones, from `prompts-playstation.bin` and `prompts-switch.bin` in the boot-art folder. They're the
game's own pictures with the buttons drawn again, so no release can carry them. Until now only
`make-boot-art.py` built them, with Python, numpy, Pillow and OpenCV, so a release showed Xbox
prompts on every pad. Now `nhllegacy.exe` builds them itself from the player's disc when they're
missing, after the logo art (`src/nhllegacy_promptbuild.cpp`, `e381132`).

- **What's built:** 134 textures for PlayStation, 112 for Switch:
  - the help bar's buttons (31 movies in `boot.big`), each drawn in its own outline and colours;
  - the title's PRESS START in 7 languages: OPTIONS or +, in letters cut from the PS3 build's
    own picture on the same disc;
  - the controller on Select Teams and two more copies of it (the PS3 build's pad, or a Pro
    Controller drawn from the Xbox one);
  - the practice rink's stick labels, from an LZX-packed RenderWare file (`lzx.py`'s decoder,
    ported: the SDK's is in a plugin DLL with no export for it);
  - the Game Manual's controls pages (91 pages in 7 languages), every Xbox icon redrawn.
- **What ships:** numbers (`scripts/prompt-recipe.py` writes `src/nhllegacy_prompt_recipe.inc`):
  where each picture is on the disc and its texels' hash, and the Game Manual's 526 icons as
  `manual_prompts.py` finds them (connected components, and a correlation against the game's own
  icons). `--check` compares instead of writing.
- **The drawing is the scripts', ported to give the same pixels:**
  - Python's float `sum` (compensated since 3.12), `math.hypot`, half-even rounding;
  - numpy's float32 arithmetic: its gray is OpenBLAS's fused multiply-adds, its mean is pairwise;
  - Pillow's Lanczos on RGBA (premultiplied, 8-bit passes), its bicubic affine (the first pass's
    sums in float) and its blur;
  - OpenCV's area resize (`src/nhllegacy_image.cpp`) and its erosion.
  - Each picture is checked by hash before use; one that doesn't match is left as the game has
    it, and the log says so.
- **Time:** 1.7 s at launch, on the logo art's thread, after it (1.7 s too).
- **`setup.ps1`** needs no Python or ffmpeg now (`57d1d83`). README says so.

Checked from an empty boot-art folder:

| What | Result |
|---|---|
| The 246 pictures before encoding (`--nhllegacy.boot_art_dump`) | byte for byte `button_prompts.py`'s |
| The two files against a Python build | the same entries, order, sizes, hashes, headers and sparse flags; ours slightly smaller |
| Encoded (PSNR against the picture) | ours 52.6 dB (PlayStation) and 56.4 (Switch), Pillow's 50.5 and 54.3; ours is never lower on any entry |
| In the game, PlayStation and Switch: the title, the menu's help bar, Game Manual pages 3 and 4 (`-214504`, against Python's files in `-214705`) | the same; the only pixels that differ off the moving backgrounds are on the icons, up to 47 of 255, from the two DXT encoders |
| The release (`57d1d83`, 0.6.0, 118 MB), its kit built as the launcher builds it (102 s), into an empty folder (`-214930`) | the same 14 files, byte for byte, the two prompt files among them; the logo art took 1.73 s and the prompts 1.24 s after it |

Python is now a developer's tool only: the recipe scripts (`art-recipe.py`, `prompt-recipe.py`) and
`make-boot-art.py`, which stays the reference the checks compare against.

## 2026-12-20: The launcher's settings and mods pages (M6)

The last of M6's launcher pages (`launcher\SettingsPage`, `launcher\ModsPage`, `e6d903a`). The
ready screen now has Settings, Mods (with how many are on) and Achievements under Play; "Settings
file" moved onto the settings page.

**Settings** are the game's own F1 rows that matter before it starts, in the menu's words and with
its choices (`launcher\GameSettings.cs`): window mode, picture shape, frame rate, refresh rate,
menus and cutscenes, movie smoothing, render resolution, anti-aliasing, texture filtering, low
latency, readback, volume, check volume, mute, button prompts, vibration and keyboard as a
controller. Each is a glass card with its value between two arrows (the keys' left and right
move it too), saved to `nhllegacy.toml` as soon as it changes. A key the file leaves out shows
the game's default: the game's title default where it has one (`kTitleDefaults`: letterbox off,
readback fast), else the SDK's. The SDK reads every TOML value as text
(`CollectLeaves`), so a value's TOML type doesn't matter to the game. The rows have to follow
`GameRows` in `nhllegacy_menu.cpp` and Dock UI's `SdkSettings`: there's one list in each.

**Mods** lists the mods folder in the order the game loads it (`launcher\Mods.cs`, the same rules
as `LoadOrder` in `nhllegacy_mods.cpp`): a switch on each mod, arrows to move it, `imported` and
`my` in their fixed places last (off is `# imported`, as the game reads it), and a switch for all
of them (`nhllegacy.mods`). Each mod shows its files, its size and the game files it changes.
`load-order.txt` is written with the player's own `#` notes kept. The folder is
`nhllegacy.mods_folder` if set, else `mods` beside the exe, where the launcher's install puts it.

**A bug on the way, in Dock UI's launcher core.** The game saves its settings with the SDK's
`Save()`, which writes the whole file again as tables (toml++): the launcher's top-level
`title.game_root = "..."` comes back as `game_root = '...'` under `[title]`. `GameConfig` read
top-level lines only, so after any change in the game's own menu (or F9's overlay, which saves
too) the launcher no longer found the disc image and went back to setup. A rebuild or update then
wrote `title.game_root` above `[title]` again: the same table defined twice, which toml++ refuses
("cannot redefine existing table 'title'", checked by compiling the SDK's toml++), so the game
started with none of its settings. The package's own `nhllegacy.toml` has a `[title]` table too.
`GameConfig` now finds a key wherever the file keeps it (top level dotted, its table, or a table
above it) and replaces it there, puts a new key at the end of the deepest table the file has for
it, else dotted at the top level as before (nbajam's flat keys are unchanged), and reads
single-quoted strings and escapes. Dock UI branch `launcher-toml-tables` (`53daabd`): 7 new tests,
all 7 failing on the old code, 56 passing; every file they write parses in the SDK's toml++.

Checked:
- **The pages** from a test folder with a settings file in the game's own table form and six
  mods, driven through UI Automation (`powershell.exe`, the buttons by their names): seven
  settings changed, each landing in its table (`present_letterbox` under `[gpu.xenos]`,
  `button_prompts` under `[nhllegacy]`, `apu.gain` dotted at the top as the file has no `[apu]`),
  toml++ reads the result, and the page reads the values back. The mod switches first saved only
  on a mouse click (`Click`): a keyboard or UI Automation toggle changed nothing. They use
  `Checked`/`Unchecked` now.
- **A release** (`make-release.ps1`, 118 MB): its `nhllegacy.toml` written as the game saves it,
  `[title] game_root` naming an old place. `--prepare --game=<the .iso>` built the game in 114 s
  and replaced that line in `[title]`; nothing was added above it.
- **The game reads what the launcher wrote.** From that release's own window (UI Automation):
  Refresh rate set to Leave as is and Texture filtering to 8x, and a test mod (a file the game
  doesn't have) turned off and moved above the 2026-27 roster mod. The game's log: "game files:
  <the .iso> (title.game_root is set)", `refresh_rate off`, `gpu.anisotropic_override=4`, and
  "mods: 1 ... NHL 2026-27 (8 files)" with no word of the test mod. Portable, with a copy of the
  saves in `user\`.
- **The smoke match on it, twice.** The first start in the empty folder builds the logo art (2.1
  s) and the prompts (1.7 s) and records the intro's model, so the splash ended 5 s later and the
  title came late; the timed route's START at 65 s was missed and it ended on the lineups (still
  the 2026-27 roster). The second start (the art there, the new intro logo from frame 178) went to
  live play, with the same warnings as the first release match (7 "no mount covers", 26 missing
  `D:\rendering` files, 8 texture fetch constants). A route run on a fresh folder needs a first
  start before it.

Not done here: the done-when's run on a Windows account with no developer tools (the Build
Tools install and the VC++ runtime). Dock UI's `launcher-toml-tables` was merged into its `main`
(`fe354d6`, pushed) and the submodule points there.

**A tester's copy for the done-when.** `make-release.ps1 -Testers` adds
`scripts/release/README-TESTERS.txt` to the player's release and names the zip
`-test-<date>`. Its TEST ME is the first run as a new player sees it: unzipping a downloaded zip,
SmartScreen, the disc check, the Build Tools install, the build, the first and second start
(and a missing VC++ runtime DLL, if any), both pages, the disc image kept after a change in the
game's menu, and a problem report, with a table for the times. Making it turned up a bug in
`make-release.ps1` from the start of M6. PowerShell variable names ignore case, so `$repo` (the
repo root) overwrote the `-Repo` parameter, and every release's launcher was stamped with a
folder path, which the launcher drops. So no release had an update check or an "Open a new issue
on GitHub" link. The root is `$root` now, and the stamp reads `DockingOnly/nhl-legacy-recomp`.
The copy (0.6.0 at `9abaf84`, 78 MB zip) holds only the launcher, the build kit, the two
READMEs and the licenses. Unzipped into an empty folder, its launcher opens on "Let's set up
your game". Until the repository goes public at 1.0, a tester's Check for updates says GitHub
didn't answer, and the issue link won't open. The notes say so.

## 2026-12-20: The game's own tweak settings, set by name (dev tools step 1)

Step 1 of [DEV-TOOLS-PLAN.md](DEV-TOOLS-PLAN.md): `src/nhllegacy_tweaks.cpp`, with
`--nhllegacy.tweaks` and `--nhllegacy.tweak_dump`. Branch `dev-tweaks`.

**How the game keeps them.** Every tweak is an object built by one of ten constructors over a
shared one (`sub_8256A180`), which stores the menu path (+4), name (+8), description (+12) and a
type number (+16), and pushes the object on a list (head `0x83D93AD0`, next at +20). Each class
has one method of its own, reset to default, which shows where its value lives:
- bool (type 1, `sub_8256A580`): default +28, value +29;
- int (2, `sub_8256A7D0`) and float (4, `sub_8256AA58`): default +28, min +32, max +36, value +40.

Some are also linked to a settings manager entry that keeps a copy (bool +25, int and float +36,
the entry at +32 or +44). The other types (7, 9-14: vectors, a string, and four kinds with four
words each) are in the dump with their raw words; they can't be set yet.

**What it does.** The bool, int and float constructors are hooked: after the game's constructor,
a name in `--nhllegacy.tweaks` (`name=value,...`) gets its value written over the default, the
value and the manager's copy, so a reset to default keeps it. Each is logged ("tweak
gHutDemoMode (HUT/Demo) = 1, was 0"). At 30 s and 120 s a check logs and rewrites any value the
game changed, names that matched nothing are logged, and `--nhllegacy.tweak_dump=<file>` writes
every registered setting (type, name, path, value, default, range, description). The dump holds
the game's text, so it stays local. With both settings empty, nothing is written.

**Checked** (worktree build, 1x/60, boot to the title):
- `captures/20261220-202415-tweaks-first`: `gHutDemoMode=1`, `gMaxTicksOfFakeShotRecording=42`
  (int, was 2), `gPenShotMinSpeed=1.5` (float, was 20) set at registration and still held at
  30 s and 120 s; `gNoSuchTweak` reported. The dump: 12,397 settings (8,120 float, 1,572 int,
  1,235 bool, 1,470 of the other types). The plan's "about 12,000" came from the strings.
- `captures/20261220-202647-tweaks-fps`: `sShowFramerate=1` (Render/Profile "Show Framerate")
  draws the game's own frame-time readout ("16.7ms", blue, top centre) on the title; without it
  that area has no blue text. So a value set this way is one the game acts on.

Open: setting the other types (strings need guest memory for the text); whether any setting is
read once before boot reaches our hook (none seen so far).

## 2026-12-20: HUT's demo and arcade switches (dev tools step 2)

HUT run with the game's own `gHutDemoMode` and `gHutArcadeMode` (set through step 1's
`--nhllegacy.tweaks`): none, demo, arcade and both, each with the local server
(`--nhllegacy.online`) and without. Each run used a copy of the saves, mods off, and the HUT menu
route plus MY COLLECTION and PLAY GAME. Captures `20261220-2047..2116-hut-*`; the server logs are
in `captures/hut-switches/`.

| Switches | With the server | Without |
| --- | --- | --- |
| none | HUT opens for a returning player (1,000 coins, Getting Started); 15 kinds of HUT request, 29 in all | "You must be signed in to Xbox Live and the EA servers…" |
| demo | HUT opens as a new player: EA's Build/Manage/Compete screen, then Name Your Team, Enter Abbreviation, Open Your Free Starter Pack. No HUT request at all; the rest (sign-in, config, the main menu's own) is unchanged | The same: HUT opens with no sign-in |
| arcade | The same screens and requests as none; one field changes, `CLNT` 0 to 1, in login, getConfig, gamerGetInfo, gamerSetInfo and createPack | The sign-in message |
| both | The same as demo | The same as demo |

**Past the menu in demo mode** (`20261220-213519-hut-demo-team` offline,
`20261220-214035-hut-demo-team-online` with the server): the team name takes 5 to 14 characters
(`TEAM_NAME_MIN_LENGTH` 5 and `TEAM_NAME_MAX_LENGTH` 14 in the game's constant table; Done stays
grey below 5), and the abbreviation keeps "HUT". Then "Are you sure you want to save your team
name and advance?", Yes, and a loading screen (two spinners) that doesn't end: over 70 s offline
and with the server, and still no HUT request reaches the server. The game keeps running and
answering, so it waits on something of its own. Not followed further (the timebox).

**What the code says.** A helper read the demo paths; the empty tables and the 80-card limit
were checked by hand.
- 34 of HUT's request functions build a local "DemoResponse" in demo mode instead of sending;
  the other 46 or so still go to the network.
- Demo cards come from seven tables compiled into the game, and in the retail game they're
  empty: every cell points at an empty string (`0x83A5AD30`-`0x83A5AD60`). Every pack is the
  same 30-card starter set; the picks were made from a 71-row table (card id, names, rating,
  team, eight attributes, position).
- Demo progress lives in memory only ("DemoCards::UserStorage", 1,732 bytes), freed at exit;
  nothing saves it. The collection holds 80 cards, rewards come back empty, and the tournament
  is one hard-coded 16-team knockout.
- Arcade mode, apart from `CLNT`: a match's report uses game type 40, its length is a fixed
  3,600, and the minimum game time check passes. No retail code turns either switch on.

**For M7.** Demo mode isn't HUT on its own content: the content was taken out, nothing is saved,
and the first pack stalls. That's the plan's "no change" outcome: M7 keeps the local server, the
replies, the catalog and the save file. Two things carry over:
- HUT's menus run with no Blaze and no sign-in, through demo mode's local answers. M7's last
  item (HUT started from the game, no separate server) could answer through those same paths,
  with our data in place of the empty tables, instead of a Blaze server inside the game. An
  option to weigh then, not decided.
- Arcade mode only reaches the server as `CLNT`=1, which the server can ignore.

**Fixed on the way**
- `scripts/routes/online-hut-menu.txt`: HUT is four presses down now (EXIT GAME moved to the main
  menu in 4afbdd9, on another branch than the spike); with three, the route stopped on EXIT GAME.
- The server reported the roster version from the spike (`34MbVi…`), and the roster in these
  saves has another (`23qADY…`, from the game log's "local roster version"), so HUT asked for a
  roster update and wouldn't open. `server/nhl_server.py --roster-version` reports a given one.
  M7's "versions read from the running game" item is the real fix.

Not run: the kiosk and E3 demo flags (low priority in the plan).

## 2026-12-20: EA's front-end bypass from the command line (dev tools step 3)

`--nhllegacy.fe_bypass` takes the game from boot into a match with no menu presses, through the
bypass EA left in the retail executable (`src/nhllegacy_bypass.cpp`).

**What EA's commands do.** The command table at `0x839BDE04` (`{handler, name, 0, 0}`) has ten
front-end commands. Nothing in the retail game runs them, and each handler only writes globals:
"bypass on" (`0x83BCE498`), a game mode (`0x83BCE49C`), two teams (`0x83BCE4A0`, `0x83BCE4A4`),
one more value per side (`0x839BDBC8`, `0x839BDBCC`), a drill (`0x839BDBD0`) and a path
(`0x83BCE4A8`). `EnableFEBypass a b c d` is mode 0 with teams a and b; `_Practice` is mode 7,
`_Tutorial` mode 6, `_Generic m` mode m with teams 28 and 28, `_PracticeDetailed` practice with
teams. `FEBypassAdjust` and `FEBypassAdjustTime` edit the script below.

**What the front end does with them.** Front end init (`sub_8299B8A0`) makes a small script
player only if the bypass is on. The boot flow starts it as it reaches Press Start, and the front
end's update runs it: a table of `{tick, type, arg}` steps that presses front-end input 0 at
tick 1110 and input 3 at 2200, then at 6000 calls the starter. The starter (`sub_829D7078`) gives
the game setup the mode, both teams and the per-side values, then sets `_level0.FlowSubState`
to 2, and the front end goes to the match. A tick is about a millisecond: the start came 6.1 to
6.2 s after Press Start in every run. (With a path set, the script is eight input presses
instead, with no starter.)

**The setting** writes the same globals, first thing in front end init, and logs the script and
the start: `match:HOME,AWAY[,X0,X1]`, `practice:DRILL[,HOME,AWAY,X0,X1]`, `tutorial:N`,
`mode:N`, `path:N`, and `@TICK` to move the start step. Team numbers are the roster's
exhibition team index (0 Anaheim, 1 Winnipeg ... 15 Montreal, 19 NY Rangers, 28 Vancouver,
29 Washington, 30 and 31 the All-Star teams, AHL from 32). The values per side default to 0 and
-1, as EA's generic form passes; they're probably the controller for each side (-1 the CPU), not
checked.

**Checked** (worktree build, 1x/60, no input at all):
- `captures/20261220-215251-bypass-match` (`match:28,28`): language select, legal screen, title,
  then the bypass presses Start and A and starts Vancouver against Vancouver at Rogers Arena, the
  full intro (no A presses skip it), the faceoff and live play; the clock ran to 11:32 by 4
  minutes.
- `captures/20261220-215845-bypass-mtl-nyr` (`match:19,15`): Montreal at the Rangers, in the
  Rangers' arena. The start at about 62 s after launch, the faceoff at about 143 s, live play from
  about 153 s.

**Use**
- Smoke test `match-direct` (`tests/smoke.json`, `scripts/routes/smoke-match-direct.txt`):
  Montreal at the Rangers through the bypass, ten shots of live play from 165 s, coarse with the
  frozen-game check. About 3.5 minutes. Fixed teams, so the shots don't change with the day's
  featured match, and no menu timing (which grows with the saves) can move them. A test in
  `tests/smoke.json` can now carry its own `flags`. Reference built from three runs
  (`20261220-2203..2210-smoke-ref-match-direct-*`).
- `scripts/routes/bench-match-direct.txt`: `bench-match.txt`'s six cycles of live play after the
  bypass, for `--nhllegacy.frame_log` benches (`bench-summary.py <log> 160`).
  `bench-match.txt` itself is unchanged; `latency-matrix.ps1` uses it.

Not checked: practice, the tutorial, other modes and the path script (the same globals, so
likely, but not run), and what the per-side values are. The match test with menus stays: the
menus are still tested.

**Smoke** (worktree build): boot and match pass (`captures/20261220-221404-smoke.md`), and
match-direct passes (`captures/20261220-223205-smoke.md`). In the full run match-direct didn't
start: another checkout's game was running, and smoke runs one copy at a time. A first rerun
failed on shot size alone (1327x720 against 1280x720): the window's client area wasn't 16:9 while
the shots were taken, and shots are stretched to the window's shape (`ToScreenShape`). Its
picture was live play; the next rerun passed.

## 2026-12-20: M6 closed: the tester's copy, from the disc to two matches

The user reported the tester's run of the copy made for M6's done-when: the release from
`make-release.ps1 -Testers` (0.6.0 at `9abaf84`, a 78 MB zip with `README-TESTERS.txt`). On the
tester's PC the launcher took the disc, built the game, and two full matches played.

The rest of the done-when was checked here before the copy went out:

- **Pages:** settings, mods, achievements and a problem report are reachable from the launcher
  (UI Automation runs, LOG "The launcher's settings and mods pages").
- **Release contents:** the zip holds only the launcher, the build kit, the two READMEs and the
  licences. `make-release.ps1`'s guard refuses game files, a prebuilt game, recompiled code and
  shader caches.

Not reported yet: whether the tester's PC already had the Build Tools (so whether the launcher's
install ran there), and the stage times from `README-TESTERS.txt`'s table. Neither holds the
milestone; they go here when they come in.

M6 is closed: 10 of 10 items, RecompLauncher moved to 1.0. Next is M7 (HUT).

## 2026-12-21: The Winter Classic arch's NHL shield fits its logo

A tester reported the NHL shield on the tunnel arch in the Winter Classic intro (Pittsburgh 2011)
looking mis-scaled: the logo small, up and to the left, its left edge cut off, with a white grid
margin at the right and top. NHL 15 on the console shows the same at the same camera (YouTube
`ZUqsAjPWcr4`, 0:28-0:41), so it is EA's art; fixed anyway.

- **Cause:** the shield is a 3D model in the venue (`stadium_700_container_0.rx2`, mesh entry 2384,
  428 vertices, material `adbdambient`). Its face is textured from the venue's 512x1024 ad atlas,
  whose "NHL + NHLPA" panel has the logo at about texels 75-163 x 271-372. The face's UVs span
  76-184 x 259-382, so they frame more than the logo. The shader's spotlight projectors (c24..c31)
  are zero at this draw and play no part. That was read from a RenderDoc capture with a
  `qrenderdoc --python` script: the draw's float constants, and its fetch constants and textures.
- **Fix:** `src/nhllegacy_wcshield.cpp` hooks the stadium renderer's setup (`sub_836AE4A8`) and
  finds the shield's vertex buffer in physical memory. It matches the first 16 bytes, then
  FNV-1a over all 11,984 bytes against the file's. It moves the face's 72 UVs (u < 0.6; the rim's
  point elsewhere and stay) by `0.83 x + (0.022646, 0.224185)`. The venue leaves two copies, the
  file's blocks and the one the GPU draws from, and both are fixed; fixing only the first changed
  nothing on screen. The 0.83 is the smallest scale whose footprint holds the whole logo (99.8%
  of its silhouette), measured by rendering the face from the atlas.
- **Checked:** `scripts/routes/wc-pittsburgh-arch.txt` (play now, Winter Classic, Pittsburgh 2011,
  needs `--app.user_root=out/mode-saves`) at 60 and 144 fps. The log shows both copies fixed, and
  the intro shots show the logo filling the shield with no panel margin.

## 2026-12-21: The repository is public, and 0.6.1 is the first GitHub release

- The repo went public early, so the tester's launcher can update straight from GitHub Releases.
  The plan was to go public at 1.0. 1.0 itself still follows M7.
- v0.6.1 is the first release. It carries the Winter Classic arch shield fix (PR #13).
- How a release reaches launchers: bump `<Version>` in `launcher\NhlLegacyLauncher.csproj`, merge
  to main, run `make-release.ps1 -Zip`, check the result with `kit-build.ps1`, then
  `gh release create v<ver> <zip> --target <full commit sha> --latest`.
- The launcher reads releases/latest (pre-releases are skipped) and takes the
  `*-windows-x64.zip`. `buildkit\kit.json`'s version must equal the tag.

## 2026-12-21: M7 wave 2, the reply checker

W2-D. Static work: no game run. `tools/hut_check.py` checks every reply and notification the
server sends against the game's own message layouts (`out/hut-spike/blaze-tdf.json`, read at run
time and never copied into the repo; the list element types come from
`out/hut-spike/cardhouse-lists.txt`).

**Run it**
- `python tools/hut_check.py --self-test`: builds `nhl_server.Server` and a `Connection` in
  process (empty saves file in a temp folder, `clock.set_fixed`), sends every registered handler
  (Util, Redirector, Authentication, OSDK, dynamic messaging, CardHouse) an empty request and a
  minimal plausible one, twice (a new player, then a signed-in player with cards and a squad),
  and checks every reply and queued notification as written to the wire and decoded again.
- `python tools/hut_check.py out/rec/session.jsonl`: a recording (W2-C's `--record`); `out`
  packets are checked, `in` packets only with `--check-requests`. HTTP lines are skipped.
- `--commands` prints the command -> class map; `--test` runs `tests/hut/test_hut_check.py`
  (plain asserts, synthetic layouts); `--json`, `-v` (notes), `--strict` (warnings fail),
  `--layouts`, `--lists`. Without `--layouts` it looks in this checkout, then the main one (a
  worktree has no `out\`). Exit code 1 if there are errors.

**What it reports** (one line each: where, command, tag path such as `SQAD.PLRS[3].STRD`, what's
wrong, what the layout says): a tag the class lacks; a wire type that doesn't fit the member's
type; a list element or map key/value type that doesn't fit; members out of tag order, or a tag
twice; nested structs, list elements and union members checked against their own class, down the
tree. Warnings: no reply class known for the command, a reply where the game has none, a string
longer than its member, an integer outside its width. Errors (0x3000) are checked against the
command's error class, else the body must be empty.

**The command -> class map.** CardHouse by rule (`isSearch` -> `ISSearchResponse`, a request class
and no reply class -> an empty reply) plus an override table (`NumericResponse`, `SquadRename`,
the empty-reply commands), and an explicit table for Util, Redirector, Authentication, OSDK
settings and dynamic messaging, and the four UserSessions notifications. 74 of the 90 CardHouse names in
`hut.COMMANDS` are mapped (including every P0 command), and all 23 others (Util, Redirector,
Authentication, OSDK, dynamic messaging); 16 CardHouse commands have no reply class (the debug, server-side and "guess" ones: poke, debugGetRandomCards, debugCard, webLogin,
timerEvent, storeRefresh, cardsRefresh, configRefresh, storePackRewards, tournamentRefresh,
tournamentCreateTrophyCard, trnmntStart, trnmntGamePlayed, trnmntGameStarted,
debugChangeTournamentDB, debugTournamentListDB). They warn if a reply is ever sent.

**What the layout data can't say** (tables at the top of the tool; a wrong entry gives a wrong
finding, never a hidden one): the class of a nested struct (explicit table, else the one class in
the neighbourhood whose members include every tag, with a note under `-v`), the class of a union's
member, element types of lists outside CardHouse and of the CardHouse lists built from a shared
vtable (`82334474`, `823347FC`, `8233E380` ints, `8233386C` strings), and map key/value types.
The layout's `int?` is also what a map member reads as, so it takes an int or a map. Classes the
game's data doesn't have (`FetchConfigResponse`, the extended-data update notification, preAuth's
`CONF` wrapper) are assumed from the server's own code.

**Findings on today's replies.** `--self-test` on `server/` as of e9a70bf: 72 packets, 0 errors,
0 warnings. No real problems in today's replies. Not covered by the self-test: replies built from
rarely-set members (card lists `STAT`, `TRNG`, `ATTR`, `STRD`, which `card_fields` doesn't write
yet) and anything the live lane adds. The checker's own run on real layouts with deliberately
wrong P0 replies (unknown tag in a `SquadSearch` result, a string `ID` in `matchRegisterStart`)
found each one.

**Checks of the checker:** `python tools/hut_check.py --test`: 10 of 10 (a good reply passes; a
wrong type, an unknown tag, an unordered struct, a wrong list element type, a wrong map, a bad
union member, a recording with a bad reply and a cut packet each fail).

## 2026-12-21: M7 wave 2, the TDF codec in C++

W2-C, static work only (the game was not run). Branch `m7-w2c-tdf`, from the wave's prep commit.

**Built**
- `src/hut/tdf.{h,cpp}`: the TDF codec in plain C++23, no SDK. Values, a decoder bounded the way
  `tdf.py`'s is (depth 32, counts no larger than the bytes left, integers to 64 bits, structs that
  must end), an encoder that writes struct members in tag order, `Dump` with `tdf.dump`'s lines.
- `src/hut/blaze.{h,cpp}`: the 12-byte header as `nhl_server.py` frames it, `FrameReader` (any
  split of the stream, a size cap, an error state), `EncodeFrame`, message types, component ids.
- `tests/hut`: the host-only exe `hut-tests` (no framework; `check.h` has the assert macros), unit
  tests of every wire type, the decoder's limits and the framing, and the golden test over
  `tests/hut/golden`. In the root `CMakeLists.txt` as `hut-tests`, with `enable_testing()` and
  ctest entries `hut-unit` and `hut-golden`: the project's first.
- `server/nhl_server.py`: `--record DIR` (DIR/session.jsonl, one JSON line per packet),
  `--clock SECONDS`, `--replay FILE --write FILE` (the requests through the handlers, no game, no
  sockets, from an empty saves file). While recording or replaying, preAuth's component list no
  longer grows from the requests seen. `server/scrub.py` replaces a session's XUID and gamertag.
- `tests/hut/make_golden.py` builds the golden sessions from made-up requests (the tour's member
  lists, no EA content) and replays them; `--check` says whether they are current. Rerun it when a
  handler's reply changes, and read the diff.
- `tests/hut/make_vectors.py`: the codec's test vectors from `tdf.py`, in `vectors.inc`.

**Frames over 64 KB** ([docs/hut/framing.md](hut/framing.md)): the game takes them. Flag 0x10 in
the type field and the length's high 16 bits at header bytes 12-13; the limit is at least 512 KiB
(sub_824CB840, sub_824CBB28, sub_824C8058). Both codecs write and read it.

**Differences from `tdf.py`:** the C++ decoder's integers are 64-bit (a value of 2^63 or more is an
error; Python reads up to 69 bits), and the C++ side reads and writes floats and lists in lists
(Python's encoder can't). Everything else the vectors and goldens check matches, down to the error
messages.

## 2026-12-21: M7 wave 2, the slice

Details: `docs/hut/slice.md`.

**W2-A, the hand-made deck: done** (8c693a0, merged into m7).
- `scripts/roster/hut-deck.py` makes `deck.json`. It holds 30 cards from the active roster and a
  20-card opponent, and it lives under `out\` only.
- HUT's entry reaches the menu with the cards (a6, a9).
- MY COLLECTION shows them with names, ratings, positions and attributes (a6).
- MY TEAM's lines screen shows four full lines (a9).

Three things had to be right:
- **GRAD (card level).** With GRAD 0 the game asks for a card background that doesn't exist.
- **The cards placed (CDTP 7) before the first deckInfo.** As UCDL cards, entry ended on "An
  Error has occurred". As a 30-card starter pack, the game crashed in `sub_82FB0720`.
- **A starting squad built by the server in the game's own SquadSave layout.** The game's own
  build from the sticker book had no defencemen and empty lines.

**W2-B, the CPU match: open.**
- **Error baseline, done.** Sports Seasons and Cups get ERR_COMPONENT_NOT_FOUND (0x4002, a
  framework error). HUT ONLINE SEASONS shows "Error Loading Seasons Data", and OK goes back to
  PLAY GAME. No crash (b1).
- **Single player (b2).** It reaches SELECT TEAMS against SquadSearch's opponent, and the
  SquadLoad that follows is answered.
- **Not done yet:**
  - The pad has to go to a side before A starts the match. `hut-slice-match.txt` does that but
    hasn't run.
  - No match, reward, coins or restart check yet, at 60 or 120 fps.
- **Fixed after b2, not yet run:** SquadSearch's SQID came back cut to 8 bits (9001 -> 41), so
  the opponent's SQID is now 201.
- **Unexpected request:** component 0x8D6 command 3 (IDEN), given an empty reply. Nothing broke.

**Runs:** W2-A 9 (a7 without a server: a browser held port 5077; the owner didn't count it).
W2-B 2 of 16.

**Tooling:** `scripts/hut-run.ps1` now:
- refuses to start if a server is already listening;
- waits for the server's "listening" line;
- keeps its stderr;
- binds 127.0.0.1 when another program's connection holds a port.

## 2026-12-21: M7 W3-C, HUT's save file

HUT progress is one file per player in `<user folder>\hut` ([notes-save.md](hut/notes-save.md)).

- **The file:** a version, a checksum and a TDF body. It's written to a temp file, then renamed,
  and the last good copy is kept as `.bak`. Damaged files are set aside, never deleted, and a
  newer version's file is left alone.
- **Checked:** 60 random kills a run always left a save that loads. A 1,000-card save (231 KB)
  takes about 9 ms to write.
- **The Python server's `hut.json`** is brought over once, for a player with no save yet, if it's
  in the hut folder.
- **Launcher:** an Ultimate Team switch (`nhllegacy.hut`, off by default) and a Reset HUT button,
  which renames the save aside. Problem reports get only the saves' sizes and versions. Updates
  keep `user\` and `hut\`.
- **Not yet run in the game.** A new member of `PlayerSave`, `Card` or `Squad` needs a line in
  `save_format.cpp` and a higher `kSaveVersion`, or it isn't saved.

## 2026-12-21: M7 W3-A and W3-E, HUT's cards come from the loaded roster

Notes: [notes-catalog.md](hut/notes-catalog.md).

- **The roster:** at the roster check, the game's roster tables are copied out of its memory
  (`src/hut/roster*.cpp`), with every pointer checked. The server makes one card a player from
  them: 5,395 cards in about 3 ms.
- **Ratings** use the game's own overall formula, with its tables read from the player's game.
  HUT's `gCardOverallWeights_*` turned out to be unused. The disc roster gives 1,097 gold, 1,861
  silver and 2,437 bronze cards; 2026-27 gives 1,149, 1,924 and 2,322.
- **Our own numbers:** the five attributes, rare cards and prices, in
  `assets/hut/recipe/cards.toml`.
- **When the roster changes,** owned cards find their player by name and birthday. Between the disc
  roster and 2026-27, 4,867 match and 528 don't. A card without its player waits in the save until
  a roster has him.
- **`scripts/roster/build.py`** keeps new players' game_ids from the last `ids.json`. With changed
  facts, the old code moved 472 of 521 new players; now none move.
- **Checked:** the host tests, also under ASan and UBSan. **Not yet run in the game.**
- **To look at when tuning:** 75 NHL players come out at 95 or more on 2026-27, against 1 on the
  disc. That comes from our roster's ratings.
- `make-release.ps1` now copies `assets/hut`, so a release builds with the recipe files.

## 2026-12-21: M7 W4-A and W4-F, packs, the store and a new player

Notes: [notes-store.md](hut/notes-store.md).

- **The store** sells four packs for coins, drawn by the odds and guarantees in
  `assets/hut/recipe/store.toml`. There's a daily reward, and starting over works.
- **A new player** gets 26 cards, a full squad, a team name and 2,000 coins before HUT opens.
- **Why run a5 crashed:** with no active squad the client builds one on a stack array that holds 28
  cards (`sub_82FDB688`), and got 30. So the squad exists before any card goes out, and packs stay
  within the 40-card pile.
- **createPack came at every entry** because the Python server sent LOGU back empty. It holds the
  "had the starter pack" flag.
- **The team's name** is the gamertag for now. Asking for one is written, but off until it's tried
  in the game. The game has Xbox Live check a typed name (`sub_82FB7BB8`), which would have refused
  every one, so with HUT on that check always passes.
- **Checked:** 21 new host tests; 100 pass with the save and catalog lanes merged. **Not yet run in
  the game.**

## 2026-12-21: M7 W3-B and W3-D, the HUT server is in the game

Notes, and the list of what to check in the game: [notes-core.md](hut/notes-core.md).

- **`--nhllegacy.hut=true`** (off by default) starts a C++ server on its own thread, on 127.0.0.1
  and free ports. The connect hook moves the game's three fixed ports to it, so no separate server
  has to run and no port can be taken.
- **The replies that aren't HUT's** (redirector, Util, login, OSDK) match the Python server byte for
  byte on the recorded sessions: 154 checks, 0 differences. Commands nobody answers get an error
  instead of an empty reply.
- **Rosters:** the roster and tuner checks answer "current", and the roster check hands the loaded
  roster to the catalog.
- **Settings:** `hut_server` points the game at the Python server instead. `online`,
  `online_server` and `online_keep_xuid` are gone, and the spike's tracing with them. `[net]` lines
  need `net_log`.
- **Decoder:** a message's own item count no longer decides how much memory is reserved for it.
- **Checked:** the unit tests use real loopback sockets (split frames, a slow reader, a stop while
  connected, restarts), and the whole game links. **Not yet run in the game.**

## 2026-12-21: M7 W4-C and W4-D, tournaments and the auction house

Notes: [notes-cups.md](hut/notes-cups.md).

- **Tournaments:** eight single-player cups of 8 or 16 teams, from
  `assets/hut/recipe/tournaments.toml`. The server keeps the bracket, plays the other games and pays
  each win's prize once.
- **Open question 6 is answered:** the game uses the `trnmnt*` commands, not the offline save blobs.
- **The auction house** is simulated, as decided on 2026-12-21. The market is made from the roster
  (`auction.toml`): bids, buy now, a watch list, and the player's own listings, which sell by the
  clock. `enabled = false` turns it off: bids are paid back and listed cards stay the player's.
- **Shared:** a card's CDST is 1 unless something sets it, the only value the trade pile shows.
- **Still to connect:** the match, deck and card commands have to call this code. The list is in the
  notes.
- **Checked:** 39 new host tests, whole cups and 1,500 random trades among them. **Not yet run in
  the game.**

## 2026-12-21: M7 W2-B, a HUT match plays to its end and pays

Notes, and every command the match sends: [slice.md](hut/slice.md).

- **Run b4** (60 fps, the Python server): a HUT team against the CPU, from PLAY GAME > SINGLE PLAYER
  to the final goal. Lost 0-1 in overtime, 150 coins, balance 1,000 to 1,150. This was the go/no-go
  for the content waves.
- **What it took:** the opponent's squad in slot order (18 skaters, then 2 goalies), its id from 1
  to 127, and getConfig's 144 numbers, which the game works the coins out from. With none of them
  every match pays 0.
- **changePlayers sends whole cards of zeros** after a match. Merging them wiped 27 cards; only
  injuries, fatigue, training and stats are kept now.
- **Seen wrong, fixed in the Python server, not seen again yet:** both teams wore Anaheim's jersey,
  and the player's team had no name on the scoreboard.
- **Not seen yet:** the reward screen, the new balance in HUT's menu, both after a restart, and a
  match at 120 fps.
- `hut-run.ps1` can run a build with the server inside (`-Internal`, `-GameCheckout`). Not run yet.

## 2026-12-21: M7, HUT teams get their own jerseys

- Both teams wore Anaheim's jersey in a HUT match because the server sent no jersey numbers. The
  catalog now reads each team's home and away jersey from the loaded roster (`stockteamjerseys`).
  A roster without that table still works, with jersey 0.
- The player's team gets a club: `club_team` in `assets/hut/recipe/store.toml`, or any NHL team.
  Its logo and two jerseys are made from the loaded roster each time (`src/hut/club_items.*`), and
  the save keeps only the team. Older saves get a club at the next login.
- All 30 NHL clubs have two numbers in the disc roster and in 2026-27. Host tests pass (171).
  **Not yet seen in the game**, and the club's items still have to be connected to SquadLoadActive.

## 2026-12-21: M7 W4-B and W4-E, HUT's session, squads, cards and rewards

- The 39 commands HUT opens and plays with are in C++ (`src/hut/hut_session.cpp`, `hut_squads.cpp`,
  `hut_cards.cpp`, `hut_rewards.cpp`). A new player gets a squad, plays teams from the roster, is
  paid once per match, and keeps coins, record, squad and cards between visits.
- The team wears its club's badge and kits, and opponents wear their own.
- The meaning of getConfig's 144 numbers was read from the game's code. The economy is ours, in
  `assets/hut/recipe/rewards.toml`: finishing a match pays 220 plus goals, shots and hits.
- Contracts, careers, injuries and goalie fatigue are written but off, because packs hold only
  players and nothing could renew or heal them.
- One bug found by the tests: the game's first squad save left every skater's place empty.
- hut-tests: 224 pass. The replay of the CardHouse commands differs from hut.py in 23 of 108 checks,
  all intended (`docs/hut/notes-replies.md` has the meanings). **Not yet seen in the game.**

## 2026-12-21: M7, HUT packs no longer pay for themselves

- With the first numbers a pack's cards could be sold at the auction house for 5 to 30 times the
  pack's price, so coins would have meant nothing after the first Pond Pack. Found by drawing packs
  from the disc's roster and the 2026-27 one with the real ratings.
- The market and quick-sell prices are lower and grow more slowly with the rating, and packs hold
  fewer rare cards (`assets/hut/recipe/cards.toml`, `store.toml`). A pack now returns 23 to 37% of
  its price at quick-sell and at most about 95% at auction, on both rosters.
- `catalog_of_the_users_rosters` checks it on both rosters (224 host tests pass). The table is in
  `docs/hut/notes-store.md`.

## 2026-12-21: M7, the build kit configures again

- `CMakeLists.txt` always added `tests/hut`, which a release's build kit doesn't hold, so the
  launcher's first build step would have failed on every player's PC ("not an existing directory").
  The tests are now added only when they're there. Checked by configuring an assembled kit with and
  without the change. The kit's full build is still to be run.

## 2026-12-21: M7, HUT opens on the server inside the game; its store no longer crashes it

- First run with no Python (`captures\*hut-in-c1`): a new player with an empty save gets to HUT's menu
  with 2,000 coins, a squad, a club logo and both jerseys. The roster is read in about 10 ms and the
  catalog made in 9. Windows showed no firewall prompt and made no rule for the exe.
- Opening the store crashed. The game looks each pack's id up in its own table of 86 Microsoft offers
  and measures a null name for any other id; ours start at 101. Three hooks in `nhllegacy_online.cpp` (`sub_82F73F18`,
  `sub_82F74128`, `sub_82F741F8`) look such an id up as offer 1, whose name is empty, which the game
  takes as "not sold by Microsoft". Checked in the game's code and table; not run yet.
- "EST." on HUT's menu showed tomorrow's date in the evening: the game writes the date as it gets it,
  and the server sent UTC. It now sends the PC's local time (224 host tests pass).

## 2026-12-22: M7, what a review across HUT's parts found

Six defects, each fixed with a host test (230 pass):

- Two running copies of the game wrote over each other's HUT save. The second now starts without HUT
  and says why (a lock file in the hut folder).
- A save another program held at sign-in was replaced by a new starter team for the session. HUT now
  refuses the visit, says why, and reads the save again next time. The same goes for a save from a
  newer version.
- A failed write was only in the log. The player is told, and it is tried once more when the game ends.
- `matchRegisterFinish` with the ID of an earlier match was dropped, so a won cup match could have to be
  played again. It now ends the match being played.
- A captain's letter the player took off, and a new position or number, came back at the next launch.
  Cards now remember what the roster last said (save version 2; version 1 is still read).

Also merged: the menu gate (`src/nhllegacy_online_gate.cpp`, `docs/hut/notes-gate.md`). With HUT on, every
other online item gets the game's own "must be signed in" message. Not run in the game yet.

## 2026-12-22: M7, HUT's store works on the built-in server; the menu gate's first run crashed

- `captures\*hut-in-c2`: a Pond Pack bought and opened, its six cards placed, 2,000 - 500 + 21 = 1,521 coins
  on every screen. The collection and team page work. The server stopped in 17 ms on quit.
- `captures\*hut-in-c3`, the first run with the gate for the other online items: it refused HUT's own login,
  then crashed. The game swaps the script's print callback for an empty function at startup, so the gate
  never saw the menu's pick, and it raised the failure on the wrong object. Both are fixed in 310840a,
  which compiles and hasn't run.
- Still open: the restart check, a match on the built-in server, the reward screen. The collection's team
  bonus shows coins as "1,000 Reward Pack(s)"; the fix is worked out in docs/hut/slice.md, not written.
- Paused here. What's left, in order: docs/M7-PLAN.md, "Where it stands".

## 2026-12-22: M7 closed, HUT works on the server inside the game

- **The done-when, on the development build** (`captures\*hut-in-c4`, `c5`, `c6`): three matches, all lost,
  each with its reward screen (220, 244 and 220 coins). Coins, record and cards were the same after two
  restarts (1,955 coins, 0-3-0). The match at 120 fps held it: median 8.33 ms, p99 9.04 ms. b6's dips didn't
  come back with nothing else running.
- **On a release kit's own build, a new player** (`*kit-m7-new`, `*kit-m7-new2`, 60 fps, the disc's roster):
  2,000 coins, a 0-4 loss, 220 coins paid, 2,220 and 0-1-0 after a restart. The kit builds in 102 to 149 s.
- **On a kit rebuilt with the fixes below, at 120 fps, with the 2026-27 roster and team names** (`*kit-m7-2627`, `-restart`): a new
  player, a 0-1 loss to San Jose, 220 coins, 2,220 and 0-1-0 after a restart, no update prompt. Every 5 s
  period ran at 120 (228 of 228); in the match, median 8.33 ms, p99 9.00 ms.
- **When things go wrong** (`*hut-f-*`): the window closed inside HUT quits in 0.4 s; a kill just after a
  purchase keeps the purchase whole, coins and cards; with the server not started HUT says "The EA servers
  are not available at this time" and the menu goes on; with HUT off there is no server and no gate line.
- **Cups and the auction house:** the entry fee is taken once, a loss eliminates, a squad that doesn't
  qualify is refused; a search, a buy now, and a listing that ran out and came back.
- **The other online items** say "must be signed in" and give the menu back, and HUT opens again after
  (docs/hut/notes-gate.md).
- **Fixed: a HUT save another program held crashed the game.** The game has names for some errors and takes
  any other for a login that worked, so HUT opened on an empty team. The server now answers BUSY: "The server
  is temporarily unavailable", back to the menu, and the next visit opens the same team. The file was never
  touched.
- **Fixed: the team bonus** read "1,000 Reward Pack(s)". A full team now pays one Big Club Pack, once.
- **A test fault, not the game's:** pressing A blindly with the stick held opened the game manual between
  periods and stopped the run. The loop now looks at a shot first.
- **Smoke:** a new `hut` test (HUT's menu to a team in MY COLLECTION, on its own saves). boot, match,
  match-direct and hut pass on the merged build. The hut references are all from one day, so its first run on
  another date is worth a look.
- **Not seen:** a won match or cup, a second cup round, a bid, a listing that sells, `ask_name = true`. Their
  replies have host tests (234 pass).

## 2026-12-22: HUT on by default, and release 0.7.0

- **Decided by the user:** HUT is on by default from 0.7.0. Prices and payouts stay as they are until
  testers have played it.
- **With HUT on, the main menu took 20 s longer to open**, behind "connecting to the EA servers". After the
  sign-in the game asks LIVE for the account (`XAccountGetUserInfo`, `sub_830D84D8`) and polls for its
  country for up to 20,000 ms (`sub_82E6DF78`). The SDK failed the request, and an empty answer reads as
  no country. `src/nhllegacy_online.cpp` now answers with the console's own country and language, and the
  menu opens about 1 s later than with HUT off (`captures\*hd-fixed`, `*hd-connect-false`).
- **A new player's first start** shows the same screens with HUT on and off (`*hd-new-on`, `*hd-new-off`).
- **All 11 offline modes reach play with HUT on** (`*hd-mode-*`, `*hd-ab-*`). NHL 94, Battle for the Cup and
  Training stopped at "Press START" the first time: with three copies running the load was slower and the
  route pressed A. They reach play with Start pressed again.
- **Smoke: boot, match, match-direct and hut pass.** With HUT on, the menus' news panel has one message from
  our server and slides away between repeats; with it off, EA's messages follow each other and it stays up.
  The boot test's ignore box now covers the whole panel.
- **HUT opens again after the whole game stood still for a minute** (`*hd-pause`): the game drops its
  connection, signs back in when HUT is picked, and has the same team and coins.
- **Fixed: Training's player list could hang for 9 to 36 s** after Free Skate was picked, with the menu's
  background still moving. It isn't from HUT: 7 of 15 runs with HUT on and 3 of 7 with it off. The slow
  Training loads of 2026-12-17 were probably the same.
  - In every dump of a hang the main thread waits in `sub_82FECBB8` for the lock at `0x83BFEAA0`, and the
    lock's owner is the render thread. Its loop (`sub_83612350`) holds that lock for the whole drawn frame,
    our pacing wait in `HoldForGpu` included, and takes it back right after leaving it.
  - The console hands a released lock to the thread waiting for it. The SDK's `RtlLeaveCriticalSection` only
    marks it free and wakes that thread, so the render loop took it back first, frame after frame.
  - `sub_82FEC188` (the loop's leave) in `src/nhllegacy_hooks.cpp` now yields until the waiting thread has
    the lock. The list was up within 6 s in all 12 runs (`*hd-fix-*`).
- **Smoke on the final build:** boot, match, match-direct and hut pass (`captures\20261222-140939-smoke.md`,
  `-141917-smoke.md`).
- **The release kit** (made from `f9cd179`, zip 78.6 MB) builds the game. On that build, HUT opens with no
  setting passed (`*kit07-hut`) and all 11 modes run (`*kit07-<mode>`): nine to play on the ice, Create a Pro
  and Live the Life to the first match's shift simulation, where their routes end.
- **A match at 120 fps on that build** (`*kit07-120`, `match-direct`, no other game running): 24,000 frames in
  200 s, exactly 120 a second, median 8.33 ms, p99 9.36 ms, max 16.2 ms.
  - Twice, for about a second, frames came at 6 to 7 ms and 12 to 14 ms in turn. See the next entry.
- **Testers' list:** "Test me" in the README: what we have never seen (a win, a cup round, a bid, a sale) first.

## 2026-12-22: uneven frames at 120 fps while the PC is busy

The two uneven seconds in `*kit07-120` fall in the code generation of another session's two builds, which
keeps every core busy. Reproduced with 4 s bursts of load on all 16 threads, 4 s apart, in a match at 120 fps
(`*vsync-old`, the 0.7.0 kit; `*vsync-new`, the same with the fix below). Three bursts of each kind; between
bursts no vblank was over 2 ms off in either.

| Load | Build | Vblanks over 2 ms off | Longest gap | Frames in 4 s (480 is 120 fps) |
|---|---|---|---|---|
| below normal priority | 0.7.0 | 43 to 63% | 29 to 67 ms | 350 to 446 |
| below normal priority | fixed | 23 to 89% | 13 to 14 ms | 476 to 480 |
| normal priority | 0.7.0 | 96 to 99% | 54 to 64 ms | 78 to 91 |
| normal priority | fixed | 23 to 85% | 14 to 15 ms | 176 to 189 |

- **Fixed: the vblank thread waited its turn.** The SDK's vsync thread ran at normal priority. The vblank hook
  (`sub_827F0C58`) now makes it time critical. That ends the long gaps, not the uneven frames.
- **The rest was this PC's Windows clock, which slowed down under load.** What was left were steps of 6.2 to
  6.7 ms and twice that, the pattern of the two spells. A test program without the game saw the same: a clock tick
  every 1.0 ms or less with the PC idle, every 6.7 ms with every core busy, and a 2 ms high-resolution timer then
  woke 4.7 ms late (median) on every core, even for a time critical thread. An event still woke a thread in
  0.005 ms, so it was the timers and not the scheduling. Every timed wait in the game had the same delay.
- **Gone after a change to Windows, not the game.** The boot options `useplatformtick` and `disabledynamictick`,
  which are not defaults, were removed and the PC restarted. The clock now ticks every 0.5 ms with 0 to 16 busy
  threads. Both went at once and with a restart, so which of the three did it was not separated.

The match again with the clock right (`*vsync-old-clock`, 0.7.0; `*vsync-new-clock`, fixed), nothing else running:

| Load | Build | Vblanks over 2 ms off | Longest gap | Frames in 4 s, each burst |
|---|---|---|---|---|
| below normal priority | 0.7.0 | 1.7 to 3.8% | 16 to 39 ms | 475, 477, 479 |
| below normal priority | fixed | 0% | 10 ms | 480, 480, 476 |
| normal priority | 0.7.0 | 88 to 93% | 40 to 71 ms | 127, 136, 139 |
| normal priority | fixed | 0 to 0.2% | 10 ms | 482, 480, **233** |

- **The last burst fell to 58 fps** with the vblanks even, and was back at 120 the moment the load stopped. The cause
  is below.

**The dip: Windows favours the program in front.** With every core busy and another window in front, the game's
threads wait their turn behind the load. A run with 33 separate 2 s load starts (`*vsync-hook-short`) fell to 40 to 80
fps in 28 of them and held 120 in five in a row, going from one to the other in the middle of a burst. So the next run
(`*vsync-focus1`, the vblank fix alone, 16 threads, 3 s bursts) switched the window in front and the priority between
bursts, and noted which window was in front:

| Game window | Normal priority | Above normal priority |
|---|---|---|
| in front | 120, 120, 120, 120 fps | 120, 120, 120, 120 fps |
| behind another window | **61, 50, 62, 44** | 120, 118, 120, 120 |

- **Fixed: the game runs at above normal priority** (`SetPriorityClass` at the end of `OnTitleLaunch`, `src/main.cpp`).
  With the priority it now sets itself (`*vsync-final1`): 118 to 120 fps in all ten bursts behind another window, three
  of them with 32 threads, and 120 in front. Put back to normal in the same run, it fell to 51, 59 and 42.
- **The clean runs in between proved nothing.** They compared the two priorities without noting which window was in
  front. A game sent to the back by `autoplay.ps1` stays the active one until something else is clicked (it was in
  front for 99% of the first 5 s of `*vsync-focus1`), and there the priority makes no difference.
- **It was always there.** The 16 December test build (`*vsync-dec16`), same load: 33, 58, 56 and 57 fps behind another
  window, 120 in front, and 120 in all four bursts behind another window once its priority was raised from outside.
- **Smoke passed on this build**: boot, match, match-direct and hut (`20261222-225921-smoke.md`).
- **The test is `out\vsync-test\focus.ps1`**, read with `focus.py` (not in git).

## 2026-12-22: the first won HUT match

Played by the user on main's build (`ee9d9d9`'s code) at 3x and 144 Hz, with a DualSense, on a copy of the HUT test
saves (`captures\20261222-231904-hut-win`; `before.hut` and `after-match.hut` are the save either side). A route
walked the menus and then left the pad to the user (`--hid.drivers=autoplay,sdl3 --hid.shared_pads=true`).

- **HUT 5, Calgary 2.** GAME AWARDS: 220 for finishing, 196 skill bonus, 416 in all.
- **The coins went up by that total,** 1,955 to 2,371, in the server's log, on HUT's menu and in the save.
- **The record went from 0-3-0 to 1-3-0.** In the save: result 1, 5-2, one win, a win streak of 1, the losing streak
  back to 0.
- **The cards took the match in:** a game each on 19 cards, five goals between the skaters, and the goalie's first
  win.
- **Nothing else in the save changed** but the time the auctions were last looked at, and after the game closed the
  file was still the same. After a restart HUT's menu still says 2,371 and 1-3-0.

## 2026-12-23: the user's HUT play notes, fixed

Three notes from 2026-12-22: PLAY GAME, STATS and the tutorials offered what needs EA's servers, and HUT's arenas
flashed HONDA on every sign.

- **The menus** (`*hut-notes-menus`, 60 fps). PLAY GAME has SINGLE PLAYER and TOURNAMENTS, STATS has PLAYER STATISTICS
  and TEAM OVERVIEW, and the New Features tutorials have only the Auction Assistant. LT and RT page through 16
  tutorials either way, with no Online Seasons. `src/nhllegacy_exitmenu.cpp` patches three movies from one table now.
  Check with `hut-menus.txt` and `exitmenu-check.py`.
- **HONDA was EA's choice for HUT:** `sub_836112B8` ("is this a HUT match?", asked only for arena art) picked ribbon set
  998 and a scoreboard of HUT's own. It says no now, and the scoreboard shows the home team's logo: Chicago's with the
  HUT team away (`*hut-notes-signs60`), the Oilers' with it at home (`*hut-notes-signs144`).
- **That left the ribbons red and blue for everyone.** A ribbon set belongs to the arena, and HUT's arena is nobody's
  (999). `sub_836A95F8` now gives HUT the home club's (0 to 29); a club outside the NHL has no set and keeps 999.
  Seen with Anaheim at home: black and orange (`*hut-notes-ribbons`).
- **The signs ran too fast in cutscenes, in every mode:** one step a drawn frame, made for 30 fps. The step is now 30 a
  second (`0x83B1F194`, set in the `sub_8361D068` hook). The clock at 0x83D30A38, read from the running game: 30.0 a
  second at 60 fps and at 144, in HUT, and at 60 in Play Now (`*hut-notes-playnow`).
- **Left as it is:** HONDA's logo in the menus' footer and in the Select Teams headers.
- **Smoke passed on this build**: boot, match, match-direct and hut (`20261223-002526-smoke.md`).

## 2026-12-23: release 0.7.1

Tag `v0.7.1` at a9442e8: the frame rate fixes for a busy PC and the user's HUT play notes. The kit was made by
`make-release.ps1` in a clean worktree and built by `kit-build.ps1`, as the launcher does it. Tested on that build:

- **Boot and HUT** match the smoke references.
- **A match at 120 fps with every core busy:** 115 to 120 fps in 8 bursts, 7 of them behind another window.
- **HUT's menus and all 16 tutorials** (`*kit071b-menus`): no Online Seasons, Play a Friend or Leaderboards entry.
- **The arena in a HUT match** (`*kit071b-signs`): the signs and the scoreboard are the home team's.
- **The public download** is the tested zip, byte for byte, and `releases/latest` gives 0.7.1.

**The first run of the two HUT routes tested nothing.** HUT's daily reward came up, took the first press, and every
press after it was one step behind, with no error. Their saves need the day's reward collected, or a
`hut\recipe\store.toml` with it off, as in `tests\reference\hut-saves`.

## 2026-12-23: the three lanes to 1.0, merged

`rel-game`, `rel-kit` and `rel-docs`, as [1.0-PLAN.md](1.0-PLAN.md) has them. No game code changed: both of the game
lane's checks came out right.

**Equipment with fast readback, in the editors.** The other port saw one composite take the picture of the one
before it. Ours doesn't, on the same route with `readback_resolve` at `full` and at `fast`
(`scripts/routes/equipment-editors.txt`, about 10 minutes; `*rel-editors-full`, `*rel-editors-fast`):
- Create a Player: helmet, gloves, pads and sticks look the same in both, for a skater and a goalie.
- Create Team opens with a random team, so its kits can't be matched shot for shot. Each team's colours are right.
- Not checked: Edit Player and Edit Team, saving a change, 120 fps or a higher render resolution in the editors.

**Leaving the game,** from the title screen. Each ended with code 0, no process left and the cursor back:

| How | Time | Capture |
|---|---|---|
| Closing the window | 0.45 s | `*rel-exit-close` |
| Alt+F4 | 0.35 s | `*rel-exit-altf4` |
| Exit in the F1 menu | 0.38 s | `*rel-exit-f1` |

Not checked: during a match, a video or a save.

**The kit, 0.9.0.**
- **Notices:** `THIRD_PARTY.md` and every licence text go in `licenses\`, and `make-release.ps1` stops if one is missing.
- **RecompLauncher:** `recomplauncher.json` passes the live schema. `--prepare` built the game from the disc image in 99 s,
  a second run says it's already built, and a wrong file gives exit 2. `--play` starts that build and gives back its
  exit code (`*rel-play`). RecompLauncher itself hasn't been tried.
- **The Build Tools install, for real:** `--prepare --accept-vs-license` with `NHLLEGACY_LAUNCHER_TOOLS_ROOT` on an
  empty folder. The install took 70 s and 6 GB, the build 102 s, 2 min 53 s in all, and the game reached the title
  screen (`*rel-tools-play`). This PC already had the Windows SDK, so a new PC downloads more. The first try
  stopped at once: a folder deep in a worktree is too long a path for Microsoft's installer. Players get its
  default folder.

**Dock UI's licence:** at the commit used it is PolyForm Strict, not MIT, and it is built into the launcher and the
game. `THIRD_PARTY.md` says so. SignPath's free signing takes only open-source licences, so it's out of reach until
Dock UI has one. The user's to decide.

## 2026-12-23: 0.9.0, the candidate, tested

The zip was made from `4d37d29` and the game built from it by `kit-build.ps1`. Every run is on that game, with
nothing else running but a second copy of our own during the HUT match and the modes.

- **The two checkers' findings are closed.** The code review of everything since 0.7.0 found nothing that holds up
  the release; its three fixes are in the release script (`4d37d29`). The cold reader's are in the install guide
  (`cc19ee6`). Left: one SDK file in the kit names the folder it was built in (`E:/Dev/rexglue-sdk-0.13-blur`);
  taking it out needs an SDK rebuild.
- **Smoke:** boot, match, match-direct and hut pass (`20261223-173657-smoke.md`).
- **An update from 0.7.1,** with the launcher's own updater and the zip served from this PC: the saves, the HUT team,
  changed settings and a mod are the same files before and after (179). The rebuild took 68 s, and HUT opens there
  with the same team, coins and cards (`*rc090-updated-hut`).
- **A HUT match** (`*rc090-hut-match`): lost 0-1 to Vancouver. GAME AWARDS says 220 coins, and the save went from 1,521
  to 1,741 with the loss in its record.
- **All 11 modes,** checked by eye (`rc090-modes-a.md`, `-b.md`): nine to play on the ice, Create a Pro and Live the
  Life to the first match's shift simulation, where their routes end. No warnings.
- **Not checked:** the update downloaded from GitHub, which needs 0.9.0 there, and a pad unplugged during a match.

## 2026-12-23: release 0.9.0

Tag `v0.9.0` at `4d37d29`, the commit the tested zip was made from. The public download is that zip, byte for byte
(SHA-256 `e4f7d198…`), and `releases/latest` gives 0.9.0. A 0.7.1 install updated from it with the launcher's own check
and updater: the kit and the launcher are the tested ones, and the player's 179 files didn't change.

Next is gate 4 of [1.0-PLAN.md](1.0-PLAN.md): the user's dry run on a second Windows account.

## 2026-12-25: a franchise that stays on "Simulating"

Found while testing M8: a franchise stopped on a Sunday, on "Simulating" for good, with one game thread at 100%. It is
EA's own fault and 0.9.0 has it. Fixed on `main` for 1.0.0, not in a release yet.

- **The list:** the calendar's events are 950 places in a list ordered by date (`82BB8608` adds one, `82BB70F8` takes one
  out). The events of a day that is over are freed without being taken out, so the first event of a day still points back
  at the last one of the day before.
- **The fault:** every Sunday the game cancels the week's event after it has run, which joins the two events beside it. When
  a club signs a player that day and the freed place has just been given out again, the new event is joined to the start of
  the day. The list is then a circle, and an event added for a later date looks for its place forever. If none is
  added in time, the circle breaks and most of the season's events drop out without a sign.
- **When:** the places are given out in turn, so it can happen about once each time round the list. Most signings are in the
  summer and in a franchise's first weeks.
- **The fix** (`src/nhllegacy_hooks.cpp`): only events that point back at the one that goes are joined.

**Shown,** in a new franchise at 60 fps on a copy of the saves. With the game idle on the Calendar on Sunday October 11, 2015,
the week's event was pointed at an event three days on, as if that one had been given the freed place:

| Game | Result | Capture |
|---|---|---|
| 0.9.0, built from its release kit | frozen on "Simulating", the list a circle of 15 events | `*hang3-old` |
| 0.9.0, pointed ten days on | no freeze, but 19 of 673 events left two days later | `*hang-old` |
| This branch | went on, on three Sundays in a row (three, two and one days on), nothing lost | `*hang3-new` |
| This branch, pointed ten days on | went on, nothing lost, and simulated to January 15, 2016 without an error | `*hang-new` |

**Smoke:** boot, match, match-direct and hut pass on this branch (`20261225-220759-smoke.md`, `20261225-221352-smoke.md`).

**When M8 merges:** `m8` has the same hook in `src/nhllegacy_franchise.cpp`. Keep one of the two, or the game won't link.

## 2026-12-27: 0.9.1, the candidate again, tested

0.9.0 plus the franchise fix of 2026-12-25; no other game code changed. The zip was made from `a47f65d` in a clean worktree
(branch `rel-0.9.1`) and the game built from the unpacked zip by `kit-build.ps1` (101 s).

- **Smoke:** boot, match, match-direct and hut pass (`20261227-071040-smoke.md`).
- **A franchise through a year** (`*rc091-season-60`): a new one with Los Angeles on a copy of the saves, at 60 fps, simulated
  from September 20, 2015 to September 20, 2016. The draft gave 210 different players, then re-signing, free agency and the next
  season's schedule. No freeze, and the calendar's list was whole at each of the 8 stops where it was read.
- **All 11 modes,** checked by eye (`rc091-modes-a.md`, `-b.md`, `-c.md`): nine to play on the ice, Create a Pro and Live the
  Life to the first match's shift simulation, where their routes end.
- **The logs** have the same few error lines at the start as 0.9.0's (`no mount covers 'cache:'`, an XGI message) and no others.
- **An update from 0.9.0,** with that version's updater and the zip served from this PC. On the install the 0.9.0 test left
  (0.7.1, then 0.9.0), the player's 180 files (saves, HUT team, changed settings, a mod) are the same after the update and
  after the rebuild, and HUT opens with the same team, 1,521 coins and cards (`*rc091-updated-hut2`). A new 0.9.0 install with a
  copy of the user's saves kept its 176 too; those saves have no HUT team, so HUT starts a new one there (`*rc091-updated-hut`).
- **Not checked:** a franchise that had already frozen on 0.9.0, a season at 120 fps, a HUT
  match to its end, and a pad unplugged during a match.

**Faster:** the modes ran as three calls of `modes.ps1` with different `-Modes`, beside the season: about 25 minutes instead of
an hour, at about 27% CPU with three copies running.

## 2026-12-27: release 0.9.1

Tag `v0.9.1` at `a47f65d`, the commit the tested zip was made from. The public download is that zip, byte for byte (SHA-256
`827a3748…`), and `releases/latest` gives 0.9.1. 0.9.0's updater found it on GitHub and installed it over a copy of an installed
0.9.0: the launcher and the kit are the tested ones, and the player's 180 files didn't change.

Next is still gate 4 of [1.0-PLAN.md](1.0-PLAN.md), now on 0.9.1: the user's dry run on a second Windows account.
