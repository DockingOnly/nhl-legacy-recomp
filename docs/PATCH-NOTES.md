# Patch notes (developer)

What changed in each test build since the first tester report, what was checked and what is
still open. Newest first. The full working notes are in [LOG.md](LOG.md); the tester-facing
version of this file is `scripts/package/PATCH-NOTES.txt`, which ships in each package.

Status words: **verified** = measured or seen working on the RTX 4080 PC; **tester** = can't be
reproduced here, needs a tester to confirm.

## Release 0.9.1 (2026-12-27)

The candidate for 1.0 again, with one fix. A launcher on an older version offers it as an update and rebuilds the game
from its kit.

### Fixed
- **A franchise could stay on "Simulating" for good** (verified). EA's own fault: the calendar's list of events could turn
  into a circle when a club signed a player on a Sunday. See LOG, 2026-12-25.

### Checked
- **The game built from the release zip** (verified): the smoke tests, all 11 modes, and a franchise simulated from
  September 2015 through the draft and free agency to September 2016.
- **Updating from 0.9.0** (verified, with the zip served from this PC): saves, HUT team, settings and mods stay as they were.

### Open
- **tester:** the list under 0.9.0.

## Release 0.9.0 (2026-12-23)

The candidate for 1.0. The game plays as in 0.7.1; what's new is around it.

### New
- **Install guide,** with known issues and an FAQ: [INSTALL.md](INSTALL.md). Also a contributing guide and forms for
  bugs and ideas.
- **RecompLauncher** (verified up to its schema and our side of `--prepare` and `--play`): `recomplauncher.json` ships
  in the release.
- **Every licence notice** is in `licenses\`, with `THIRD_PARTY.md` as the list.

### Checked for 1.0
- **The game built from the release zip** (verified): the smoke tests, all 11 modes and a HUT match that paid out.
- **Updating from 0.7.1** (verified, with the zip served from this PC): saves, HUT team, settings and mods stay as they
  were.
- **Equipment colours in the editors** (verified): the same with fast readback as with full.
- **Leaving the game** by closing the window, Alt+F4 and F1 (verified, from the title screen): under half a second,
  nothing left running.
- **The Build Tools install** (verified from the command line): from no tools to a running game in 3 minutes here.

### Open
- **tester:** the list under 0.7.1, a pad unplugged and plugged back in during a match, a Switch Pro pad, and
  RecompLauncher itself.

## Release 0.7.1 (2026-12-23)

Smoother play while the PC is busy, and HUT without what needs EA's servers. A launcher on 0.7.0 or earlier offers it as an update and rebuilds the
game from its kit. Made by `make-release.ps1` from `main`.

### Fixed
- **Half the frame rate behind another window** (verified). With every core busy and another window in front, a
  match fell from 120 fps to 42 to 62. The game now runs at above normal priority and holds 118 to 120. The
  16 December test build has it too.
- **Uneven frames while every core is busy** (verified). The thread that times the frames waited its turn for up to
  71 ms; it now comes before other work, and the longest gap is 10 ms. See LOG, 2026-12-22.
- **HUT's menus offered what needs EA's servers** (verified): Online Seasons, Play a Friend, Leaderboards and
  their tutorial are gone.
- **HUT's arenas flashed HONDA on every sign** (verified): they show the home team's art.
- **Arena signs scrolled too fast in cutscenes** (verified at 60 and 144 fps), in every mode.

### Open
- **tester:** a won cup, a second cup round, a bid, a listing that sells. A won match was seen on 2026-12-22.

## Release 0.7.0 (2026-12-22)

Hockey Ultimate Team, on by default. A 0.6.1 launcher offers it as an update and rebuilds the game
from its kit. Made by `make-release.ps1` from `main`.

### New
- **Hockey Ultimate Team** (verified at 60 and 120 fps, on the disc's roster and the 2026-27 one).
  A server inside the game answers for EA's: matches and cups against the computer, packs, the
  collection and a simulated auction house. Progress is saved in `hut` in the saves folder. The
  switch is Settings > Ultimate Team in the launcher and F1; an install that never had the setting
  gets it on. See [hut/slice.md](hut/slice.md) and LOG, 2026-12-22.
- **Other online modes** say "must be signed in" and give the menu back (verified).

### Fixed
- **Training's player list could hang for up to 36 s** (verified), with HUT on or off. The render loop
  kept taking back a lock the main thread was waiting for. `sub_82FEC188` in `src/nhllegacy_hooks.cpp`
  now lets the waiting thread have it. See LOG, 2026-12-22.

### Open
- **tester:** a won match or cup, a second cup round, a bid, a listing that sells. Host tests cover
  their replies; none has been seen in the game.
- **tester:** a PC whose firewall has never seen the game. The server listens on 127.0.0.1 only, so
  Windows shouldn't ask.
- Prices and payouts wait for testers' word.

## Release 0.6.1 (2026-12-21)

The first release published on GitHub (the repository went public the same day), so a 0.6.0
launcher offers it as an update and rebuilds the game from its kit. Made by `make-release.ps1`
from `main`.

### Fixed
- **Winter Classic arch shield** (verified at 60 and 144 fps, `scripts/routes/wc-pittsburgh-arch.txt`).
  The NHL shield on the tunnel arch at Pittsburgh 2011 showed its logo small, up and to the left,
  clipped, with the ad panel's white grid beside it. This is EA's own UV mapping into the venue's
  ad atlas, and NHL 15 on the console shows the same. `src/nhllegacy_wcshield.cpp` moves the
  face's UVs onto the logo when the venue loads. See LOG, 2026-12-21.

## Test build 2026-12-17

Built from the working tree on `m4-pc` (`baea8ef` plus uncommitted work: the prompt pictures,
SDK patch 0022 and the settings menu's restart fix, with Dock UI's `restart_if` uncommitted in
its submodule), so its name ends in `-dirty`. SDK patches 0001-0022. Test builds have no setup
tool, so `boot-art` (the button prompt art and pictures, the logo on the disc's own art) isn't in
it: PlayStation and Switch prompts show only as the "Press OPTIONS" / "Press +" string.

### New
- **Button prompts follow the pad** (verified here with the setup-built art; in this package
  only the string). Controls > Button prompts. See [BUTTON-PROMPTS.md](BUTTON-PROMPTS.md).

### Faster
- **Crowd-shot binding** (verified, RTX 4080, 2x, 120 fps). SDK 0021: 0012's texture size
  constants are read from the register file, not back out of the write-combined upload buffer.
  Stoppages route slowest 5 s 107 to 116 fps; command processor's busiest periods 74-81% to 52%
  of a core.

### Fixed
- **Cutscene lines** (verified). SDK 0020: 0009's sample-0 dumps store the sample into all of a
  pixel's samples, so the 4x shadow maps and 2x scene depth sharing EDRAM no longer read stale
  samples. 0009's split-screen saving is gone (roadmap item).
- **Restart offer in the settings menu** (verified, windowed, by `menu_script` with window
  shots). Two rows needed a restart and didn't say so: Rest the CPU while waiting
  (`gpu_wait_sleep` is read once) and Frame rate across 144 in fullscreen (`ApplyRefreshRate`
  picks the display's rate at launch). Dock UI's `SettingRow::restart_if` lets a row say which
  changes wait; Frame rate 60 to 120 stays live and offers nothing. The perf overlay's target
  line now follows Frame rate at once. And once the player says Later or moves to another row,
  the footer keeps a Restart now button while changes wait (Dock UI `SheetInput::kRestart`: X,
  R or a click); before, only the header's link (mouse-only) was left. Checked with window shots
  and an X press that restarted the game (`captures/20261217-185933-menu-restart-x`).

## Test build 2026-12-16 (`NHLLegacyRecomp-test-20261216-f494c216`)

Built from `f494c21` on `m4-pc` (M4 in progress) in a clean worktree, with SDK patches 0001-0019.
Smoke tests pass (boot against references rebuilt for the new logo and EXIT GAME). Checked on
the user's PC with this build: a DualSense in the settings menu (all of it works), and G-Sync at
144 Hz (the probe finds VRR, the display stays at 144 Hz, the vblank lock stands down; Frame rate
144 runs at 138 there under NVIDIA's Low Latency Mode Ultra). See LOG, 2026-12-16. Everything
since the 2026-12-15 build (`67add28`, patches 0001-0008). Its README-TESTERS.txt opens with a
TEST ME list: a VRR run with `frame_log`, the settings menu with a real pad, and for the RTX 4070
tester the stoppage scenes at 120 fps and shadows at 1440p. The 12-15 build's two VRR fixes are
in this one too; no tester has run them yet.

### Faster
- **Heavy scenes at 120 fps** (verified, RTX 4080, 2x). SDK 0009: resolves that read only
  sample 0 dump only it, clears leave their rectangle out of transfers, colour clears are
  forwarded like 0006's depth clears. Penalty-box split screen 80% to 70% GPU busy (frame median
  6.5-6.7 to 5.9 ms, worst 9.2 to 7.3); crowd shots 5.5-5.9 to 4.1-4.4 ms.
- **Camera cuts** (verified). SDK 0013: readbacks the CPU must see fresh are deferred and handed
  to the readback copy thread with the fences behind them. Stoppages at 2x, 120 fps: command
  processor readback waits 130 ms to 0, worst frames at cuts 18-23 to 13-15 ms.
- **First-sight textures** (verified). SDK 0015: textures placed in 64 MB heaps
  (`gpu.d3d12.texture_heap_mb`). The match's opening creates 270 textures in one frame: 62 ms
  to 3.5 ms; the opening frames 76 and 101 ms to 61 and 66.
- **Shader stutter** (verified). SDK 0016: depth-only pipelines are made on the creation threads
  (30 on an empty cache, 14.4 ms, were made while the frame waited). SDK 0017: the render target
  cache's own pipelines are recorded and made at boot (22 in 6 ms; the package ships the file).
- **Input latency** (verified, windowed). `nhllegacy.low_latency` (on, Performance > Low
  latency): the render thread waits after each swap until the emulated GPU reaches it, so the
  game no longer runs a frame ahead. Bench match at 2x: 120 fps 34.7 to 27.0 ms, 60 fps 59.3 to
  43.5 ms; late game frames 2.47% to 0.08% at 120. Fullscreen and VRR not measured.

### New
- **Frame rate 144** (verified on the user's 144 Hz display): `nhllegacy.frame_rate=144`. Runs
  at 144 on a display at a multiple of 144 Hz, or VRR at 144 Hz or faster; elsewhere as at 120.
  `refresh_rate=auto` keeps a 144 Hz display and switches a 165 or 240 Hz one to 144 Hz. At 2x
  in a match: 70 of 72 five-second periods at 144 fps, 105 of 50,828 frames late.
- **F9 performance overlay** (verified): Dock UI's overlay, F9 cycles counter, window, details,
  off (`nhllegacy.performance_overlay`, also Display > Performance overlay). The details show
  input to swap and the GPU's time per frame (SDK 0014). The F9 cycle was checked by hand.
- **Detailed shadows above 1x** (verified, 2x): `nhllegacy.shadow_detail` (on). SDK 0012 scales
  the shadow filter's map-size constant with the render scale, so the 1536x1536 map at 2x gets
  the console's filter at twice the detail, with no stripes. SDK 0010 (the console's coarser
  shape) is kept as an option.
- **The new logo** (verified): on the press start screen, the main menu and the loading screen's
  panels, from art in the exe. The places where it sits on the game's own art (the intro's end,
  the game manual's cover, the HUT tutorial, the world map) are built from the player's disc by
  `setup.ps1` into `boot-art`; a package has none, so testers see the old logo there.

### Fixed
- **Choppy cutscenes at 60 fps** (verified; the user watched two runs). About once a second a
  pan jumped ahead and held 3 frames: the smoothing took a logic step one frame after the last
  for live play. 120 was smooth and is unchanged. `nhllegacy_hooks.cpp`.
- **Wrong equipment colours** (verified at 1x, 60 fps). Green goalie pads, helmets in another
  team's colours: fast readback took a resolve repeated 2 frames later as steady, and the game
  builds each player's equipment in one scratch range every 2-3 frames. SDK 0019: steady now
  means resolved in each of the last 2 frames (`gpu.xenos.readback_steady_frames`).
- **2x and 3x readback combed** (verified): SDK 0018 reads scaled resolves in the layout the
  resolve shaders write. What the CPU reads (equipment colours at load) is right at 2x and 3x.
- **A crash as a movie opened** (seen once): SDK 0011, an XMA output buffer with 0 blocks.

## Test build 2026-12-15 (`NHLLegacyRecomp-test-20261215-67add285`)

Built from `67add28` on `main` (M3 closed), clean tree, with SDK patches 0001-0008. Its
README-TESTERS.txt opens with a TEST ME list for the RTX 4070 tester. The packaged exe boots to
the title screen (`captures/20261215-025250-pkg-boot`).

### Fixed
- **VRR displays switched to 120 Hz anyway** (tester; can't be reproduced here, no VRR display).
  Log 005 (RTX 3070, FreeSync 144 Hz): `refresh_rate=auto` judged the display from about 9 boot
  frames a second, which a VRR display below its lowest rate shows on fixed refreshes, so it
  switched to 120 Hz; at 120 fps 10% of frames then showed twice and present-to-screen went from
  7 to 16 ms. The probe now counts only consecutive presents at most 3 refreshes and 25 ms apart,
  and when it finds VRR it turns the vblank lock off at once. `src/nhllegacy_display.cpp`.
- **60/120 flipping after choosing 120** (tester): about 30 switches in 3 s on the same FreeSync
  display. `TargetHz` compared the measured refresh rate (which follows our own presents on a
  VRR display) with 110 Hz; it now uses the display mode's rate. `src/nhllegacy_vblank.cpp`.
- **NHL 94 Anniversary star drawn as stripes** (verified: the `nhl94-star` route, 14 of 14 shots with the star solid; the unfixed build's run had stripes in all of about 70). Its pixel shader
  (`B688CC0D61CBAF0B`) floors the vertex alpha, 1.0 at every vertex but interpolated to
  0.99999994 on some rows, so those rows lost the fill. `--nhllegacy.star_fill_fix` (on,
  `src/nhllegacy_shaderfix.cpp`) turns that `floors` into `sgts` through SDK patch 0008
  (`rex::gpu::SetShaderUcodeFilter`, a title filter on shader microcode before translation).
- **Body checks too quiet** (verified by measurement; tester to listen). The game's mixer plays
  checks through five impact voices set low (7,500-15,000 of 32,767). `--nhllegacy.check_volume`
  (default 200%, F1 > Audio > Check volume, 100-300%, applies at the next start) scales just
  those five; boards, puck, skates, crowd and commentary are unchanged. `src/nhllegacy_mixer.cpp`;
  `--nhllegacy.mixer_log` logs every mixer level the game sets.

### Changed
- **EXIT GAME moved from the pause menu to the main menu** (verified): the in-match pause menu is
  the game's own again (Resume Game ... Game Manual, Exit; Exit quits the match to the main menu
  as on the console). The main menu has EXIT GAME under CUSTOMIZE: an OK / Cancel popup (Cancel
  first) with the same message; Cancel goes back to the menu, OK exits cleanly (code 0).
  `src/nhllegacy_exitmenu.cpp` now patches `mainmenuitems.big` (boot.big) instead of
  `offlinepause.big`; `scripts/exitmenu-check.py` checks the new patch,
  `scripts/routes/exit-game.txt` runs it.

## Test build 2026-12-14 evening (`NHLLegacyRecomp-test-20261214-1bb10a6c-dirty-b`)

Built from the uncommitted tree on top of `1bb10a6` on `m2-correct`, with SDK patches 0001-0007.

Answer to the tester's first notes on that build: long-lens cinematic shots feel stuttery, and their
pans need smoothing.

### Fixed
- **Stuttery cutscene camera pans and players** (verified on the RTX 4080; tester to confirm).
  In cutscenes the camera and the players come from game logic, which steps about 30.8 times a
  second, so at 120 fps a pan moved on every 4th drawn frame (sometimes the 3rd) and players
  animated at 30. The drawn picture now blends between the last two logic steps on one shared clock
  (`--nhllegacy.smooth_cutscene_camera`, on by default; details in [LOG.md](LOG.md), 2026-12-14
  evening):
  - camera pans and players move the same share of a step on every drawn frame; the pre-game
    close-up that moved 12.6 px on every 4th frame now moves 1-2 px on every frame;
  - camera cuts and players that jump stay instant;
  - live play, whose camera and nearest skeletons already change every frame, passes through
    untouched;
  - what's drawn in cutscenes is about 43 ms behind the game (was 0-33 ms).

### Checked
- Smoke tests: pass. All 11 offline modes at 120 fps and 2x render, on save copies: no warnings,
  no crashes, shots right, 119.4-119.9 fps average and slowest 5 s 111-117, as before the
  smoothing (Live the Life checked twice: the first pass ran while something else loaded the PC).

### Still to check
- Bench shots are still heavy (tester's second note): next.
- The tester's logs from the 12-14 build.

## Test build 2026-12-14 (`NHLLegacyRecomp-test-20261214-1bb10a6c-dirty`)

Built from the uncommitted tree on top of `1bb10a6` on `m2-correct`, with SDK patches 0001-0007.

Answer to "120 fps missed three times": the frame rate now holds by making the CPU and the GPU
stop waiting on each other, not by dropping to 60.

### Fixed
- **120 fps dropping to 60, with 13% CPU and under 70% GPU** (verified on the RTX 4080; tester to
  confirm). Four causes, all of them waits (details in [LOG.md](LOG.md), 2026-12-13 late):
  - after each frame the emulated GPU sat idle until that frame reached the screen (flip queue);
  - the CPU got resolve readbacks by waiting for the GPU's last copy (4-copy readback ring);
  - every upload of CPU-written vertex data stopped the host GPU's pipeline, about 600 times a
    frame (upload read-ahead: about 30 now);
  - the command processor slept in millisecond steps and reported ring progress late.

  At 120 fps and 2x render, the live match averages 119.9 fps, slowest 5 s 118.8 (was 104, slowest
  82). The host GPU is about 75% busy instead of 95%.
- **Heavy scenes below 120 at 2x render, such as the penalty box after a fight** (verified on the
  RTX 4080; tester to confirm on the 4070). Most of the GPU's work was emulating the console's
  render-target memory, not drawing the game (patch 0006, details in [LOG.md](LOG.md),
  2026-12-14):
  - full-screen clears no longer copy the old picture in first, only to overwrite it;
  - after a depth clear, the next render target of another layout is cleared to the same value
    instead of copied (1 clear instead of 9 draws);
  - the 30 MB a frame of resolve readback goes to system memory on a copy queue, beside the
    drawing.

  The penalty box now holds 119.5-120 fps (was 106-115). The host GPU is 40-42% busy in live play
  (was 66-68%) and at most 67-74% in the heaviest scenes (was 96%).
- **Less CPU and GPU work per frame, for headroom on slower PCs** (verified on the RTX 4080 and
  Ryzen 7 9800X3D; details in [LOG.md](LOG.md), 2026-12-14 later):
  - the emulation re-uploaded everything the CPU had ever written to the GPU each frame
    (`clear_memory_page_state`, an SDK default); the game turns it off, as CPU writes are watched
    anyway: about a tenth of the upload work;
  - resolve readbacks are copied into game memory on a thread of their own (patch 0007);
  - a render target the game resolves every frame is read back at most every 30 ms (the game never
    reads those with the CPU); one-off resolves such as equipment colours still are every time.

  The emulated GPU's thread uses 25-32% of a core in live play (was 47-58%), all threads together
  98-137% (was 118-150%). The host GPU is 31-34% busy in live play at 2x. Frame times are unchanged
  (120.0, p99 9.0-9.2 ms): at 120 the game waits for the emulated vblank.

### Removed
- **The 120-to-60 fallback and the half-rate fallback for heavy cutscenes.** Display > Menus and
  cutscenes is now Full rate or Half.

### Checked
- Smoke tests pass. All 11 offline modes reach play at 120 fps and 2x render and hold 115-120
  there; 10 minutes of live play average 119.8 (slowest 5 s 110).
- Again with patch 0006: smoke tests pass; all 11 modes at 120 and 2x average 119.8-119.9, slowest
  5 s 114.8-117.1 (Winter Classic's loading screen 97 for 5 s, was 88); colours and rinks look
  right in every mode. The fight route's match held 120.0 in every 5 s report.
- Again with patch 0007 and the page reset off: smoke tests pass; all 11 modes at 120 and 2x
  average 119.6-119.9, slowest 5 s 114.4-118.2 (Winter Classic's loading screen 114, was 97); the
  GPU thread uses 29-37% of a core in live play (was 48-52%). Shots look right in every mode. The
  fight route held 118-120 in every 5 s report, and two fights with the penalty box ran at 120.0.

### Still to check
- 120 at 1440p on the tester's RTX 4070, in live play and the penalty box (about 50 there before
  these fixes). The heaviest scenes use 67-74% of the RTX 4080 at 2x render.

## Test build 2026-12-13 night (`...-543bff55-dirty-c`)

Commit `ae730d1` on `m2-correct`; Dock UI `cbf1a67` on its branch
`claude/dreamy-archimedes-v6y2bj`. The package was built from the same tree before the commit,
so its name still says `543bff55-dirty`.

### Fixed
- **Pause-menu sound glitch, and the select-sides/jersey glitch** (verified). Our XMA decoder
  told the game a voice's output buffer was full of new sound when it still held the last voice's
  leftovers (`output_buffer_valid` cleared on passes that wrote nothing). Every new sound played
  27 ms of an old one, a gap, then itself. SDK patch `0004-xma-output-valid.patch`. Recorded
  before: 140 sounds for 80 menu ticks, onsets in pairs 36 ms apart, 43 cut at full level. After:
  80 sounds, none cut. Live play: no dropouts or underruns either way.
- **Hits sounding quiet** (tester). The same bug cut the first 32-64 ms off every one-shot sound
  (checks, puck, boards), which is the loudest part of a hit. Fixed with the above. The LFE
  channel was ruled out (the game barely uses it in play).
- **Banding / dither in skater shadows on the ice at 1440p and up** (verified by shader code and
  eye; tester to confirm). The game's ice and skater shaders soften shadows with 16 hard samples
  of the shadow map, +-0.5 and +-1.5 texels apart. The SDK's `draw_resolution_scaled_texture_
  offsets` (on by default) divided those offsets by the render scale, so at 2x the filter was half
  its size and its steps packed into a dither-like pattern. A shader dump showed this filter is
  the game's only use of fetch offsets (63 pixel shaders), so it's now off by title default
  (`src/nhllegacy_settings.cpp`). The few soft steps left are the game's own, also at 1x.
- **Vblank lock flapping on G-Sync/FreeSync** (logic verified; VRR side tester). Tester log 004
  showed the lock turning on and off 204 times in 35 min, the measured rate wandering 117.8-122 Hz.
  Five lets-go within a minute now turn the lock off for that display, logged once
  (`src/nhllegacy_vblank.cpp`).

### New
- **120 fps** (verified): Display > Frame rate 60 / 120 (`nhllegacy.frame_rate`). The game's
  vblank runs at 120; its clock still follows real time. If 12 of the last 120 live frames miss a
  vblank it runs at 60 for 10 s, then 20, 40, 80 before trying again. Switches live without a
  restart. Fullscreen on a 144 Hz display: switched to 120 Hz, locked one refresh per frame, 23 of
  24 periods at 120. Movies stay at 60. The "Menus and cutscenes" row (was "Frame rate") picks
  full rate, full even if uneven, or half as on the console.
- **EXIT GAME in the game's own pause menu** (verified): `src/nhllegacy_exitmenu.cpp` patches the
  pause menu's APT movie (hash-checked) to add the row and a Yes/No popup; Yes exits cleanly (code
  0, refresh rate put back). Practice and shootout pause menus aren't patched.

### Tools
- autoplay steps `set <setting> <value>` and `rdcapture <name>` (RenderDoc capture of the next
  frame). autoplay and capture-window ignore a game process that has exited but still lists.

### Checked before this build
- SDK exactly patches 0001-0004; smoke tests boot and match pass; all 11 offline mode routes
  reach play with no warning or crash; restart prompt relaunches; missing game files show the
  message and close cleanly.

### Still open
- Fine speckle on skater outlines at 2x (not the shadows): set aside.
- Tester to confirm: pause and jersey sounds, hit volume, shadows, 120 fps feel, VRR behaviour.
- Merge Dock UI's `claude/dreamy-archimedes-v6y2bj` into its `main` when you're happy.
- Housekeeping: after a reboot, delete `locked\` and `nhllegacy.locked-145802.exe` in
  `out\build\win-amd64\RelWithDebInfo` (left by a process from a RenderDoc run).

## Test build 2026-12-13 evening (`...-543bff55-dirty`, then `-b`)

- **Heavy scenes drop to a steady 30** instead of an uneven 40-55 (the penalty-box close-up):
  `force_60fps_fallback`, counted from missed guest vblanks. Verified with a slowed test switch.
- **Restart prompt** after a setting that needs a restart (render resolution, refresh rate):
  "Restart now" relaunches with the same arguments. `-b` fixed the footer's Restart now, Later
  and Restore defaults not taking a mouse click (Dock UI popped its clip rects in the wrong order).
- **Cursor** hides on controller use and after 3 s still; the mouse brings it back.
- **Menu hints** follow the last device used; PlayStation and Switch controllers get their own
  button names, and the menu now reads them through SDL (a DualSense couldn't drive it before).
- **Reads**: short bursts (up to 16 MB) skip the read limit, so menus wait less; Winter Classic
  loads still 8 of 8 clean.
- Wrongly concluded at the time: the pause-menu sound was called the game's own behaviour (fixed
  in the night build), and FXAA was suggested for the shadows (it was already the only option).

## Test build 2026-12-13 (`...-baebaf31-dirty`)

- **60 fps everywhere**: menus, replays and cutscenes forced from 30 to 60 (`force_60fps`), at
  normal speed. Full-screen movies at 60 with motion-compensated in-between frames
  (`movie_interpolation`), on the decoder's thread.
- **Exit tab** in the settings menu; fixed an existing shutdown hang found on the way.
- **Vblank lock** to the display in fullscreen: present-to-screen at 60 Hz from up to 37 ms to a
  steady ~2 ms.
- **Readback fix** for `readback_resolve=fast`: repeated resolves of one range in a frame each
  get their own buffers (SDK patch 0002). Should fix black skaters at match start and Winter
  Classic helmets (tester); intro close-ups match the slow, exact mode here.
- Shader cache ships in the package; audio and read logging on in test builds.
