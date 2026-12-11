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
