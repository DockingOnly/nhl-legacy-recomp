# Roadmap

The aim is the best way to play NHL Legacy on PC: it should run smoothly on ordinary hardware,
draw every frame correctly, and come with the settings PC players expect. Each milestone ends
with a build someone else can use, and has a test that decides whether it's done.

Where each milestone stands is on the [live roadmap](https://claude.ai/artifact/HViG4ZSAYKhyfonuhZ47FW),
drawn from [docs/roadmap/roadmap.json](docs/roadmap/roadmap.json): update it with
`scripts/roadmap.py` when an item closes ([docs/roadmap/README.md](docs/roadmap/README.md)).

## What "better" means

The current port ([puckhead73/nhl-legacy-recomp](https://github.com/puckhead73/nhl-legacy-recomp),
v0.6, inactive since July 2026) proved the game can be recompiled. Its open issues show what
players are missing, and that's the bar we set:

| Problem in the existing port | Our answer | Milestone |
|---|---|---|
| The scene only draws correctly on the slow, exact render path (FSI); fast paths show a black rink | The fast host render-target path (D3D12 `rtv`) is the default and is correct; the exact path stays as a fallback (Vulkan `fbo`: M14, on hold) | M1 |
| Jagged frame pacing: about 30 game frames shown as about 90 presented frames | One present per game frame, steady timing, VRR support, measured with PresentMon | M3 |
| Intro and arena videos are corrupt (a VP6 decoder bug, worked around with ffmpeg) | Find the bug in the recompiled code and fix it there, upstream if it's in the SDK | M2 |
| Menu fonts sometimes turn to garbage | Find the race and fix it; check every launch in automated runs | M2 |
| The tutorial crashes after step 1 | Fixed, and every offline mode is tested end to end | M1–M2 |
| No ultrawide; resolution hidden behind F1 | A proper settings menu, any resolution and aspect ratio | M4 |
| Out-of-date rosters | A 2026-27 roster update and a roster loader | M5 |
| No license, so nobody else can build on it | MIT-licensed, documented, reproducible build | M0 onward |

## M0: Spike (2–4 days), done 2026-12-05: Go

Can the game boot on ReXGlue SDK 0.13 and reach a match on a fast render path? Yes. Details and
the measurement sheet are in [docs/SPIKE.md](docs/SPIKE.md).

- Unpack the disc, recompile with SDK 0.13, build.
- Boot to the menus, play a match, try each render path, measure frame pacing.
- **Done when:** the go/no-go in SPIKE.md is answered and written down.

## M1: Playable (2–3 weeks), done 2026-12-05

A full game of hockey on the fast path, from launch to the final whistle.

**Status** (details in [docs/LOG.md](docs/LOG.md)):
- [x] Match renders on `rtv`, launch to live play, controller or scripted.
- [x] Equipment colours: GPU readback, on by default (`readback_resolve=fast` since 2026-12-12; was `full`).
- [x] Live-play crashes: the recompiled free-list pop could hand one job to two threads (ABA).
      A free-list lock is on by default.
- [x] Runs with no command-line flags (title defaults in `src/nhllegacy_settings.cpp`).
- [x] Tutorial plays past step 1 (tester report).
- [x] Five full games in a row with no crash (2026-12-05, `scripts/matrix/full-game.psd1`,
  defaults only; see docs/LOG.md).
- [x] Flashing player models: not seen in a controller session (tester, 2026-12-05). They were
  last seen in the spike, before the readback and free-list fixes.
- [x] Net (see-through mesh), jersey numbers, goalie pads and gloves, and helmet colours look
  right (tester, by eye, 2026-12-05). Side-by-side with Xenia Canary: the recomp matches it, and
  beats it on equipment colours (Canary has readback off by default).
- [x] Saves in a per-user folder (`%APPDATA%\NHLLegacyRecomp`; 2026-12-05).
- Carried to M2: on Vulkan `fbo` the match runs, but the ice is flat white with no light
  reflections or player shadows. M1's done-when is `rtv` only. (Moved to M7 on 2026-12-10, now M14.)

- Missed functions and recompiler warnings resolved (function list in the manifest, as needed).
- The 720p 2×MSAA scene the game draws as two 640-wide halves renders correctly on `rtv`
  (D3D12) and `fbo` (Vulkan). Depth/stencil clears between the halves and the resolves are
  handled on the host path rather than forcing the exact path.
- Rink net alpha-to-coverage, jersey numbers and equipment colours (GPU readback) correct.
- Saves and profiles stored in a per-user folder (`%APPDATA%\NHLLegacyRecomp`,
  `~/.local/share/...`), never next to the game files.
- Tutorial passes step 1.
- **Done when:** five full exhibition games in a row on `rtv` with no crash and no visible render
  bugs, checked against Xenia Canary screenshots of the same scenes.

## M2: Correct (2–3 weeks)

Everything the game shows and plays is right, in every offline mode.

**Status: closed 2026-12-15** (started 2026-12-05 on branch `m2-correct`, merged to `main`;
details in [docs/LOG.md](docs/LOG.md)). Final pass on the closing build: all eleven mode routes
and both smoke tests clean ([docs/M2-CHECKLIST.md](docs/M2-CHECKLIST.md)). Create Pro was
confirmed by a tester's livestream the same day. Carried to M3: the NHL 94 star decal (see M3).
- [x] VP6 video (2026-12-10): all 49 movies, and the alpha planes of the 39 that have them,
      match ffmpeg frame by frame. `--nhllegacy.vp6_dump_dir` dumps every frame the game decodes
      (players A and C), `scripts/vp6-check.py` compares them block by block, and the movies the
      offline game never reaches (attract, New Features, sizzle, rivalry, scenario demo) play in
      place of the boot logo (`scripts/vp6-replace.ps1`). Within 5 of ffmpeg everywhere, except
      the float IDCT's drift in one chroma block of the attract video (max 10, explained in the
      log). The third decoder (player B) never opens offline.
- [x] Loading-screen crash (found 2026-12-10, cause found 2026-12-11): A on the Play Now loading
      screen, MTL at NYR, read a null result from a request that finished with none. The
      requests were cancelled because GlobalPP, the game's general heap, ran out: file reads are
      a memory copy here, so the loader reads a match's files far faster than the workers turn
      them into textures. `--nhllegacy.read_mbps` (default 60) paces reads like the console's
      drive: 3 of 3 runs clean even with `--nhllegacy.load_poll_fix` off, and no cancelled
      request. The poll fix stays on as a safety net.
- [x] Fonts: 50 cold launches, 50 clean (2026-12-07). `scripts/matrix/fonts.psd1` boots to the
      PLAY menu 50 times (`run-matrix.ps1 -Background`, about 90 minutes) and
      `scripts/font-check.py` compares each launch's five text screens with the others. No
      garbage glyph on any screen: the existing port's glyph race doesn't show on SDK 0.13, like
      its VP6 corruption.
- [x] Audio (measured 2026-12-11, listened 2026-12-14): `--nhllegacy.audio_log` samples the mix
      every 5 s. Across all ten mode routes (708 samples, about an hour), one stream, its queue
      full (6-8 of 8), latency 42.5-42.7 ms, no refused frames, and underruns only in a launch's
      first 5 s, before the game starts its audio. Crackle, sync and levels need a listener
      ([docs/M2-CHECKLIST.md](docs/M2-CHECKLIST.md)). 2026-12-13: an XMA decoder bug (SDK
      patch 0004) made every new voice start with a slice of an old one (the pause-menu and
      jersey-screen glitches) and cut the attack off every one-shot (quiet hits); fixed, measured
      clean. Listening, the one complaint left was quiet body checks: the game's mixer sets its five
      check impact voices low (7,500-15,000 of 32,767), so `--nhllegacy.check_volume` (default
      200%, Audio > Check volume) scales just those voices, nothing else (2026-12-15).
- [x] Shadow banding at higher render resolutions (2026-12-13): the SDK halved the game's 16-tap
      shadow filter at 2x by scaling fetch offsets; off by title default (the game's only fetch
      offsets are that filter). The steps the filter leaves are the game's own, at 1x too.
      Banding still reported 2026-12-15: carried to M3, then M4. (Corrected in M4: the steps
      at 2x were ours too, and the game's filter is smooth at 1x; fixed by SDK patch 0010.)
- [x] All offline modes (2026-12-10 to 2026-12-15): every mode reaches live play (full passes
      2026-12-11 and 2026-12-14 in [docs/M2-CHECKLIST.md](docs/M2-CHECKLIST.md)): Play Now, NHL 94, Winter Classic, Moments
      Live, Training (Free Skate), Season, Be a GM, Live the Life, Battle for the Cup, Playoffs
      and Tournament. `scripts/modes.ps1` runs one route per mode in the background. Season, Be a
      GM and Tournament sim the calendar to their first game day. Every online item shows a clear
      sign-in message and returns to the main menu (no hang). Winter Classic's out-of-memory
      break was GlobalPP running out during the load, fixed by the read limit above. Live the
      Life's Create Pro stalled after "Apply Changes and Continue": a screenshot message race,
      fixed by `--nhllegacy.createpro_fix` (on by default; `mode-create-pro.txt` reaches a match
      through it). A full game was played by hand with a controller, through to the save
      (2026-12-14), and a tester's livestream showed a created pro playing, with a good hockey
      card picture (2026-12-15).
- [x] Test suite (2026-12-08): `scripts/smoke.ps1` runs two background tests, about 7 minutes,
      with the PC in use: boot to the PLAY menu (five screens compared block by block) and Play
      Now to live play (lineups and 24 s of play compared loosely, failing on a blank, black or
      frozen picture). Shots are checked against local reference images (`tests/reference/`,
      not in git) by `scripts/shot-check.py`; planted faults (scrambled menu text, a black
      screen, a black rink, a frozen game) all fail. Run it after every build.
- [x] Test builds (2026-12-11): `scripts/package.ps1` makes a portable package for testers in
      `out\package\`, as a folder, a zip and one self-extracting exe, with the Visual C++
      runtime beside the game so nothing needs installing. `portable.txt` keeps saves, logs and
      caches in the folder; the game finds a disc image or a `game` folder next to the exe; each
      log names its build. `Share Logs.cmd` zips the newest logs and a system summary, with the
      Windows user and PC names removed, for bug reports. The PDBs go in a separate symbols zip
      that stays here, for reading crash reports.

- **VP6 video:** every movie the game can play offline decodes without corruption, checked frame
  by frame against ffmpeg (the existing port's corrupt videos). Any bug found is fixed at its
  root (and sent to ReXGlue if it's in the recompiler), with no external video player. Small
  differences (up to about 5) are expected: the game's decoder does its IDCT in VMX floats, so it
  isn't bit-exact with ffmpeg, on the console either.
- **Fonts:** find the race behind random glyphs. 50 cold launches in a script, zero bad menus.
- **Audio:** XMA music, crowd and commentary in sync and without crackle; volume levels match
  the console.
- **All offline modes** reachable and playable: every mode on the main menu that doesn't need EA's
  servers. Online-only menus are hidden or show a clear message, never a hang.
- **Test suite:** scripted boot-to-menu and match smoke tests, render-target screenshots compared
  with reference images, run on every change.
- **Done when:** a playthrough checklist of every offline mode passes, and the smoke tests run
  clean.

## M3: Smooth (2 weeks): the headline feature

Hockey is fast, so stutter is the first thing players notice. This milestone is about frame
timing, not just frame rate.

**Status: closed 2026-12-15** (started 2026-12-12 on branch `m3-smooth`, merged to `main`; details
in [docs/LOG.md](docs/LOG.md)). Final pass on the closing build: all eleven mode routes reach a
match with 0 warnings, and both smoke tests pass (`captures/modes-20261215-m3close.md`). A tester's
livestream stood in for the PresentMon check. Carried to M4: heavy stoppage cutscenes at 120 fps,
the shadow banding, and frame rates past 120 (see M4). Also left open, and added to M4 after the
close (2026-12-15): shader stutter (async compiles, pipeline cache, pre-warm), lower input
latency, the performance overlay, and VRR checked on real displays.
- [x] Measure: `--nhllegacy.frame_log` logs the game's frames, the guest vblank, the presents,
      the refreshes each frame stayed on screen (DXGI frame statistics) and CPU per thread. On
      in the test package. Live play is 60 fps, and replays and cutscenes 30, by the game's
      choice. One present per game frame. Present-to-screen time per period (2026-12-13).
- [x] 60 fps in cutscenes, replays, menus and the match intro (`--nhllegacy.force_60fps`, on by
      default, Performance > Frame rate): animation follows the clock, checked shot for shot.
      Full-screen movies keep the game's 30 (2026-12-13).
- [x] Full-screen movies at 60 (`--nhllegacy.movie_interpolation`, on by default, Performance >
      Movie smoothing; 2026-12-13): a motion-compensated frame between each two of the movie's
      30, about 5 ms each on the decoder thread; a steady movie clock; one swap per guest vblank
      while one plays. Boot logo: 722 of 726 shown frames up exactly one game frame.
- [x] The read limit lets 16 MB bursts through (`--nhllegacy.read_burst_mb`, 2026-12-13): reads
      held from boot to a match went from 3.0 s to 0; Winter Classic loads 8 of 8.
- [x] The render thread no longer spins a core while it waits for the GPU
      (`--nhllegacy.gpu_wait_sleep`): about 180% of a core down to about 105%.
- [x] Even pacing in fullscreen on 144/165 Hz displays: `--nhllegacy.refresh_rate=auto` runs
      them at 120 Hz, so every frame shows for exactly 2 refreshes (measured). It first watches
      the first 120 frames and leaves a VRR display (G-Sync/FreeSync) alone: frames on fixed
      refreshes are told apart from frames the display waited for. VRR side seen live by two
      testers on 2026-12-15 (below); the fixes from their logs await a tester's run (M4).
- [x] GPU readback without waiting (`readback_resolve=fast`): live play uncapped from 79 to
      128 fps on an RTX 4080, equipment colours unchanged. `scripts/routes/bench-match.txt` and
      `scripts/bench-summary.py` measure it.
- [x] Lock the guest vblank to the display (`--nhllegacy.vblank_lock`, on by default): in
      fullscreen at 60 Hz, present-to-screen went from a median 14 ms (up to 37, drifting) to a
      steady 2.1 ms; phase error under 1 ms. It stands down on VRR displays (frames on one
      refresh each in a 120 Hz mode) and on rates not near a multiple of 60 (2026-12-13).
- Dropped: ~~a scene too heavy for 60 keeps the game's 30 until it ends
      (`--nhllegacy.force_60fps_fallback`, 2026-12-13)~~. Built for the penalty-box close-up
      (~50 fps on a 4070 at 1440p), then removed late on 2026-12-13 with the 120-to-60 fallback
      below, once 120 held without them ("120 fps everywhere, no fallback" in
      [docs/LOG.md](docs/LOG.md)). A config file that still sets either gets an unknown-setting
      warning and nothing else.
- [x] 120 fps (`--nhllegacy.frame_rate=120`, 2026-12-13): the game's vblank at 120, its clock
      still real time; switches live without a restart, and locks to a 120 Hz fullscreen display
      one refresh per frame. Movies stay at 60. Testers' logs held it (2026-12-15, below).
      Dropped the same night: ~~drops to 60 for 10/20/40/80 s when 12 of 120 live frames miss~~
      (`frame_rate_fallback`).
- [x] The vblank lock stands down for good on a display whose rate keeps moving (tester log 004:
      G-Sync at 117.8-122 Hz, 203 lets-go in 35 min): 5 in a minute turn it off for that
      display. Not reproducible here.
- [x] Testers' logs from the 12-14 build (2026-12-15). 004 (RTX 4070, G-Sync at 165 Hz) saw
      VRR and kept 165 Hz. 005 (RTX 3070, FreeSync at 144 Hz, 76 minutes, no crash) held 120:
      every 5-second period at 110 frames or more. It also showed two bugs, both fixed:
      - The VRR probe judged the display from slow boot frames and switched it to 120 Hz, so
        10% of frames showed twice. It now counts only frames at play speed, and tells the
        vblank lock when it finds VRR.
      - The 60/120 choice compared a measured rate with 110 Hz and flipped about 30 times in
        3 s. It now uses the display mode's rate.
      The user accepted a tester's livestream for the 10-minute PresentMon check.
- [x] Carried from M2: Create Pro checked by hand (2026-12-15, a tester's hour-long livestream):
      the created pro plays and its hockey card picture looks right
      ([docs/M2-CHECKLIST.md](docs/M2-CHECKLIST.md)).
- [x] Carried from M2: the NHL 94 Anniversary star's stripes (2026-12-15). Not depth. The
      star's pixel shader floors a vertex alpha of 1.0, which the host GPU interpolates to
      0.99999994 on some rows, so those rows lost the fill. `--nhllegacy.star_fill_fix` (on)
      makes that one instruction "above 0" through SDK patch 0008, which lets the title change
      a shader's microcode before it is translated. Checked with the route: the star
      is solid in all 14 shots that show it (stripes in all of about 70 before).

- Measure the game's real update rate in matches and menus (it may differ between them) and
  present exactly one frame per game frame, at even intervals.
- Frame pacing modes: vsync, VRR (G-Sync/FreeSync) with a frame cap just under the refresh rate,
  and an uncapped mode for benchmarking.
- **Shader stutter:** asynchronous shader compilation plus a persistent pipeline cache, and an
  optional pre-warm on first launch so the first match doesn't hitch. (The test package ships the
  shader cache from the mode routes since 2026-12-13.)
- Lower input latency: present as soon as a frame is ready, with no extra queued frames.
- An on-screen performance overlay (fps, frame time graph, GPU time) behind a hotkey.
- **Done when:** in a 10-minute match on a mid-range GPU (RTX 3060 / RX 6600 class) with vsync,
  under 1% of frames take more than 1.5× the median, the presented frame rate equals the game's
  frame rate, and PresentMon agrees with the in-game counter.

## M4: PC features (3–4 weeks), done 2026-12-20

**Closed 2026-12-20** (the user): every item below is done, dropped or moved. What was still open
went to its milestone: Dock UI's branch onto its `main`, a Switch Pro check and the VRR probe
check to M6; controller button remapping to After 1.0. The Vulkan parity of the D3D12-only patches
is in M7 (now M14, on hold), first sight in M5, the console save in M6.

**Status** (started 2026-12-12):
- [x] One settings menu, F1 or Back+Start held 1 s (`src/nhllegacy_menu.cpp`): Display (window
      mode, display, window size, 16:9 or fill, refresh rate, frame counter), Graphics (render
      resolution 1x-3x, FXAA, anisotropic filtering), Performance, Audio (volume, mute), Controls
      (vibration, dead zones, keyboard and mouse) and Diagnostics (logs). Keyboard, mouse and
      controller drive it the same way; changes save to the config file at once. Checked with
      `menu_script` (scripted pad presses) and window captures.
- [x] The menu is drawn with Dock UI (`thirdparty/dock-ui`, our shared liquid-glass look): a tab
      per section, glass rows, pad or keyboard hints. Core layer only; its achievements panel and
      toasts need its ReX layer ported to this SDK first.
- [x] Frosted glass: Dock UI's SDK backdrop-blur patch ported to SDK 0.13
      (`patches/rexglue-sdk-0.13`); test builds ship the patched SDK. D3D12 only.
- [x] A person with a controller: the XInput feed inside the menu and the Back+Start chord are
      untested (the test runs have no pad).
      - Checked 2026-12-16 by the user with a DualSense (build `f494c216`): the menu read it
        through SDL 2 s after boot ("menu reads a controller with PlayStation buttons").
        Create+Options held 1 s opens and closes the menu, Circle closes it, every tab works with
        the D-pad and the left stick, L1/R1 switch tabs, the hints show PlayStation symbols and
        switch to keyboard/mouse and back, and the game ignores the pad while the menu is open.
        Settings changed from the pad were saved (texture filtering, frame rate).
      - Xbox and Switch Pro pads go through the same SDL calls; XInput is only the fallback
        when SDL's pad calls are missing. Neither was in the user's hands: an Xbox pad and a
        Switch Pro are in the 12-16 build's TEST ME list.
- [x] The menu offers to restart after a next-start change (Dock UI's restart prompt,
      `rex::app::RequestRestart`): checked 2026-12-13, the game comes back with the same command
      line.
- [x] Controls follow the device in use: the mouse cursor hides as soon as the controller is
      used and comes back when the mouse moves (an idle cursor also hides after 3 s), and the menu
      opens with the hints for what was used last, switching as the player switches.
- [x] The menu reads every pad SDL has (DualSense, DualShock, Switch Pro, Xbox), not only XInput
      ones, and names buttons the pad's way: PlayStation shapes and L1/R1, Switch letters. The
      game's own prompts follow it too (next item).
- [x] The game's own button prompts match the pad (added 2026-12-15, needed for 1.0): the front
      end, the pause menu and the in-game prompts show PlayStation shapes on a DualSense or
      DualShock and Switch letters on a Switch Pro, not only the F1 menu.
      - **Find every prompt.** Walk the screens with `menu_script`: the title's press-start, the
        front end, pause, Be a Pro, Create Pro, GM mode, practice, shootouts and fights. Note how
        each prompt is drawn: an icon texture, a glyph in the game's font, or a word in its
        strings ("START", "BACK"). The list of screens is the test list.
      - **Our own art.** Draw each prompt in the game's style and size, in the same atlas cells, so
        nothing moves. It has to be our work, not Sony's, Nintendo's or EA's files (rule 2).
        Words in the strings change to the pad's names (OPTIONS, Create, +, -).
      - **Swap at runtime, like the menu.** The prompts follow the pad used last, with the same
        pad-kind test as the menu (`GlyphsFor` in `src/nhllegacy_menu.cpp`). Keyboard and mouse
        keep Xbox prompts. Swap the texture as the texture cache uploads it, matched by the
        game's texture, and drop it from the cache when the pad kind changes; a font page is a
        texture too. This likely needs a small SDK patch (a texture-replace hook), which M5's
        texture mods could use as well.
      - **Switch by place, not label.** SDL reports buttons by where they are, so the game's A is
        the bottom button, which a Switch pad labels B. The prompt says B there, as the menu does.
      - **A setting.** Controls: Button prompts, Auto (pad used last), Xbox, PlayStation or
        Switch.
      - **Done when:** a tester with a DualSense sees the pad's own prompts on every screen on the
        list, and they change within a frame or two of picking up the other pad. With an Xbox
        pad, the smoke shots are unchanged. Switch Pro prompts are built the same way but nobody
        here has one: they ship marked untested and don't hold up 1.0 (the check is in M6).
      - **Built 2026-12-16** (branch `claude/m4-pad-prompts-c98d35`). The list and its results are
        in [docs/BUTTON-PROMPTS.md](docs/BUTTON-PROMPTS.md).
        - Nearly every prompt is one of 41 button textures in `boot.big`.
          `scripts/button_prompts.py` redraws 31 for PlayStation and 11 for Switch: the game's
          outline with our glyph. Setup builds them from the disc into `boot-art`.
        - `src/nhllegacy_prompts.cpp` swaps them as they load. On a pad change it rewrites the
          loaded ones in guest memory, and the texture cache's write watch reloads them on the next
          frame. No SDK patch was needed. A switch rewrote 6 textures on the PLAY menu.
        - The loading screens' "Press START" string reads "Press OPTIONS" / "Press +".
        - Controls > Button prompts (Automatic, Xbox, PlayStation, Switch) is saved and survives
          a restart.
        - Walked with PlayStation forced: the front end, Play Now's set-up, loading, pause, Be a
          GM, Create Pro / Be a Pro, practice and a fight. Every icon prompt is PlayStation.
        - Smoke with Xbox prompts: match passes. Boot fails only on the menus' animated
          background and daily content; the prompts in those shots match the reference.
        - The user's DualSense check, 2026-12-16: the glyphs show PlayStation. Their first try
          crashed with no log kept. The likeliest cause is a switch rewriting a texture the game
          had freed (the SDK takes freed pages away), which no walk had covered. Every touch of a
          loaded texture is now checked first and the fault is caught. Not reproduced, so not
          proven.
        - 2026-12-17, switching stress run (`captures/20261217-112719-prompt-switch`, a route
          from the stoppages one with `set nhllegacy.button_prompts` after every wait; autoplay's
          `set` now calls `ApplyPromptSetting` like the menu): 58 switches through the front end,
          Play Now's set-up, the loading screen, a match, replays and a fight, 1-12 textures
          rewritten each, no crash. Every switch logged "0 unloaded", so the game never freed a
          tracked texture between switches: the freed-texture path behind the user's crash still
          wasn't exercised. A shot taken at the moment of a switch mixes styles for that frame (each
          texture reloads on the next one); 3 s later the fight HUD was all PlayStation.
        - Left:
          - ~~A real switch between the DualSense and the Xbox pad mid-menu~~ Done 2026-12-19 by
            the user with both pads plugged in, Button prompts on Automatic: the prompts followed
            each pad on every screen (title, front end, loading, pause, the Game Manual), switching
            right after leaving a screen too, with no crash. 15 switches in the log
            (`nhllegacy_1272`); at 22:20:38 one found "14 textures rewritten, 1 unloaded", the
            first time the freed-texture path behind the 12-16 crash ran, and it held.
          - ~~Three pictures still show Xbox~~ Done 2026-12-17: the title reads "PRESS OPTIONS"
            / "PRESS +", Select Teams / Jerseys show a DualShock / a dark Pro-style pad, and the
            practice rink's stick labels read L / R for PlayStation (Switch keeps LS / RS).
            `scripts/prompt_pictures.py` draws them into the same boot-art files. The rink's
            labels are RenderWare textures outside APT, so they came with SDK patch 0022 (a
            texture load filter) and `scripts/lzx.py` (the game's LZX packing, in Python for
            setup). A live switch on the rink was checked; on the title and Select Teams too
            (2026-12-18, `captures/20261218-130646-prompts-live-title-teams`: PRESS START /
            OPTIONS / + and the pad followed each switch).
          - 2026-12-18 walk with PlayStation prompts: the eight other modes (Live the Life,
            Season, Playoffs, Tournament, Battle for the Cup, NHL 94, Winter Classic, Moments
            Live), Instant Replay, and a full game to Game Awards and the post-game menu. All
            PlayStation except the modes' Starting Lineups, which drew an Xbox 360 pad from a
            third copy of it (`cache.big` `nhlcontrollers.big` file 16): now redrawn like Select
            Teams' and checked in Season.
          - ~~The Game Manual's controls pages still show Xbox buttons~~ Done 2026-12-18 (branch
            `claude/m4-pad-prompts-85bd4a`, LOG "the Game Manual's pages"):
            `scripts/manual_prompts.py` finds the 520 icons on 13 pages in all 7 languages and
            redraws them (PlayStation shapes, L1-R2, Create; Switch letters swapped by place from
            the game's own icons, L/R/ZL/ZR, -). A page is stored sparse (only the chunks that
            change), so the boot-art files grow by about 300 KB, not 90 MB. Switched live
            Xbox / PlayStation / Switch on every page in the game (3-15), and pages loaded with a
            style already set start in it.
          - 2026-12-18 Switch walk (`--nhllegacy.button_prompts=switch`): the front end, Select
            Teams, Starting Lineups ("Press +"), pause, Instant Replay, Be a GM, Create Pro and
            practice all show Switch prompts. The fight route didn't start a fight that run, so
            the fight HUD wasn't shot in Switch style (its icons are the same textures).
          - Shootouts weren't reached offline. The online lobby (`room.big`) has its own Xbox pad
            picture; online isn't reachable.
- [x] Ultrawide and save import (HDR dropped 2026-12-19, the user's call).
- [x] Key rebinding in the menu and achievements (2026-12-18, "Dock UI, all of it" below): F1 >
      Keys, F7.
- [x] Volume per channel and output device (2026-12-18, LOG "audio: the output device"). The
      game's own Settings already has its seven volume groups (commentary, menu music, arena
      music, SFX, crowd, rink speech, goal horn, 0-10), so ours stays one overall gain plus
      check volume. New: Audio > Output device (SDK patch 0024, `apu.device`), live, by the
      device's name, System default following Windows.
- [x] Sharpening and upscaling (2026-12-18, LOG "FSR 1 and CAS"). Graphics > Sharpening and
      upscaling: Off, CAS, CAS (strong), FSR 1, live (SDK patch 0025, `gpu.xenos.present_effect`;
      0.13 had dropped Xenia's FidelityFX passes). Direct3D 12 only. Checked on screen at 720p
      and 1440p into a 2560x1440 window and 1440p into fullscreen 4K: sharper, no edge garbage,
      144 held. Anti-aliasing stays FXAA / FXAA (strong) (the SDK's swap effect, in the menu
      since M4's start). The game's MSAA can't be raised: its sample counts are part of the EDRAM
      layout the game itself sets up. SMAA not added (FXAA covers post-process AA).
- [x] Ultrawide (21:9, 32:9) and 16:10 (2026-12-18, LOG "ultrawide and 16:10"). Display >
      Picture shape: Widen (new default), Keep 16:9, Stretch. Widen squeezes the game's 3D cameras
      (the view list, `src/nhllegacy_aspect.cpp`) by the inverse of the presenter's stretch, so
      the rink widens at the sides (Hor+), or above and below on 16:10 (Vert+), and nothing is
      stretched. The front end, HUD and pause menu (APT's three vertex shaders) stay 16:9 in the
      centre (SDK patch 0027, a per-draw squeeze, Direct3D 12 only), and movies keep 16:9 with bars.
      Window size has 1920x1200, 2560x1080, 2560x1600, 3440x1440, 3840x1600 and 5120x1440.
      Checked with autoplay shots (`scripts/routes/widescreen.txt`) at 2560x1080, 3440x1440,
      5120x1440 and 1920x1200 (front end, live play, a goal replay, stoppages, pause) and at 120 fps.
      At 1920x1080, widening on and off give the same picture. Left: any UI not drawn with APT's
      shaders would be widened (none seen). Vulkan's HUD squeeze moved to M7 (2026-12-19), now M14.
- [x] Carried from M3: heavy stoppage cutscenes at 120 fps (tester's note: bench shots, RTX
      4070). Closed 2026-12-18 on the 4070 tester's report: smooth gameplay and cinematics
      across the board (by word; no overlay shots or logs came with it). On the RTX 4080 at 2x it now holds the budget (2026-12-15, SDK patch 0009): the
      penalty-box split screen went from 80% GPU busy to 70%, a frame's GPU time from a median of
      6.5-6.7 ms (worst 9.2) to 5.9 (worst 7.3), crowd shots from 5.5-5.9 ms to 4.1-4.4; every
      5-second period at 116 frames a second or more. The 4070 tester's check, written as
      step 4 of the next package's TEST ME (`scripts/package/README-TESTERS.txt`, 2026-12-18:
      1440p, 120, fullscreen, the F9 details in a crowd shot, the split screen and live play,
      hitches at cuts counted, then Share Logs). What 0009 did:
      1. A depth or other sample-0 resolve of an MSAA target dumps only that sample (split-screen
         dumps from about 150 to 92 ms of GPU time a second).
      2. Why depth is copied into the shadow-map range: the game clears the 768x768 map as two
         rectangles in an 800-pixel pitch, so no one draw covers the range and the old contents
         are copied first. Transfers now leave out the part a clear covers, but the game draws an
         8-pixel strip first, so the shadow maps gain little (its 640x360 targets do).
      3. Colour clears are forwarded the way patch 0006 forwards depth clears: 700-1,000 copies a
         second become clears.

      The late frames that remain (about 2% over 1.5x the median, the same before and after)
      aren't GPU time: the GPU is idle part of those frames. How to test:
      `scripts/routes/stoppages.txt` (the fight route, a screenshot about every second through 70
      stoppages; a fight doesn't always happen) with `--nhllegacy.frame_rate=120
      --gpu.resolution_scale_x=2 --gpu.resolution_scale_y=2 --nhllegacy.frame_log=true
      --gpu.xenos.gpu_time_log=true --gpu.xenos.gpu_time_log_ms=1000`, then
      `python scripts/gpu-by-shot.py captures/<run>`. Add `--gpu.xenos.gpu_frame_trace=true` (and
      `gpu_time_log_ms=3000`) for one traced frame per report.
- [x] Carried from M3 (from M2): banding in the shadows skaters cast on the ice (reported
      2026-12-15). Fixed 2026-12-15 (SDK patch 0012 with `nhllegacy.shadow_detail`, on by
      default); a tester to confirm at 1440p. It was ours, not the game's:
      - The game's filter is already smooth at 1x. Its 16 point taps of the 768x768 shadow map
        are weighted by the pixel's place within a texel, `frac(coord * 768 + 0.5)` (the
        shader's literals, logged from the draw), into a 3x3 bilinear PCF. M2's note that the
        steps are "the game's own, at 1x too" was wrong.
      - At 2x the map is 1536x1536, but the weights still follow the 768 grid. A point tap changes
        host texel halfway through a console texel while its weight doesn't move, so the result
        jumps there: a grid of stripes across every penumbra, and a thin stick as 3-4 copies.
      - First fix, the same morning: `gpu.d3d12.draw_resolution_guest_texel_offsets` (patch
        0010) reads one host texel per console texel. Smooth, but with the console's coarser
        shape, and a tester saw it as "strange shadows": blocky outlines, legs and sticks
        smeared. It stays as an option, off by default.
      - The fix kept: the title marks each shader with the 16 taps (found by its fetches, so
        shaders not seen yet are covered), and the GPU multiplies the shader's constant equal to
        the map's size by the render scale (patch 0012). The weights then follow the host texels
        the taps read: the console's filter on the 2x map, smooth and twice as detailed.
      - Checked by simulating the game's exact filter (`scripts/shadow-filter-sim.py`): largest
        step between neighbouring samples 0.021 at 1x, 0.243 at 2x before, 0.313 at 3x before;
        no jumps after, in either mode. In the game, every shader drawn at 2x had exactly one
        constant scaled, the literal its microcode multiplies the coordinate by
        (`python scripts/shadow-ucode-scan.py --log <run>/nhllegacy.log`).
- [x] Found 2026-12-15, fixed 2026-12-17 (SDK patch 0020): lined shadows on the players in
      cutscenes (reported by the user). In the pre-game team intro's goalie shot (the goalie at
      his net under a spotlight), thin dark, mostly vertical lines crossed his jersey and pads, at
      render scales 1x and 3x (720p and 2160p), not 2x.
      - Cause: our own SDK patch 0009, `gpu.xenos.dump_sample0_only`. A depth resolve of an MSAA
        target dumped only sample 0 of each pixel into the EDRAM buffer and left the other
        samples' old contents there. The goalie shot's 768x768 4x shadow maps (tiles 0-1920) and
        the 2x scene depth (tiles 736-1456) share EDRAM, and with both dumped that way something
        later read the stale samples. Only both together drew the lines.
      - Found by bisecting at 1x on the goalie shot (`captures/20261217-*-goalie-1x-*`, scored by
        thin dark dips in the crop): the ROV path and all five of 0006/0009's settings off were
        clean; turning off each one alone left the lines except `dump_sample0_only`. The
        half-pixel-offset theory was wrong (lines with `half_pixel_offset=false` too). Writing
        sample 0 into every sample slot fixed it; sample-0 dumps of only the 4x or only the 2x
        targets were each clean.
      - Fix (patch 0020): the sample-0 dump still loads only sample 0 (a quarter of the threads
        and loads for 4x), but stores it into all the pixel's samples. Also, a target with more
        samples than the resolve is dumped whole (a 1x resolve over a 4x target, seen 17 times
        in a traced frame, reads its samples as pixels).
      - Checked: the goalie shot at 1x, 2x and 3x (`captures/20261217-goalie-compare/fixed.png`,
        `fixed-3x.png`); 1x scores like the setting off.
      - Cost: the same as the setting off. Dumps 58 ms a second in the goalie cutscene at 2x
        either way; on the stoppages route at 120 fps 2x the same busy share and frame times
        (no fight, so no split screen, in either run). 0009's saving was in the stores it
        skipped, so it is gone: the split screen's dumps go back toward 150 ms a second (about
        +6% GPU busy there on the RTX 4080, from 0009's numbers). Getting it back means finding
        what reads the other samples, then skipping only stores nothing reads.
- [x] Crash in live play (found 2026-12-15 during the shadow runs, fixed the same day, SDK
      patch 0011): an integer divide by zero in the XMA decoder, as a movie opened. The game
      enabled a context whose output buffer was marked valid but had 0 blocks, and the ring
      buffer wraps its offsets modulo the size. Such a kick is now skipped like an invalid buffer
      (logged once). Seen once in about a dozen runs that day; not reproduced on purpose.
- [x] Carried from M3: frame rates past 120 (asked 2026-12-15). The probe
      (`scripts/routes/rate-probe.txt` at `--gpu.vblank_rate=144` and `240`) kept the HUD clock
      and play at normal speed. **Built 2026-12-15:** Frame rate 144 in the menu
      (`nhllegacy.frame_rate=144`): the guest vblank runs at 144 on a display at a multiple of
      144 Hz, or VRR at 144 Hz or faster, else as 120; with `refresh_rate` it keeps a 144 Hz
      display and switches a 165 or 240 Hz one to 144 Hz. The overlay's target and the
      session totals know 144. Checked at 2x in a match on the user's 144 Hz display
      (`captures/20261215-211435-rate144-2x`): 70 of 72 five-second periods at 144 fps, 105 of
      50,828 game frames late, 3.7% of frames stayed up 2 refreshes. 240, an unlocked rate and
      a VRR cap were dropped by the user (2026-12-15).
- [x] Carried from M3 (found after it closed): small hitches when the on-ice camera switches
      to a new shot (reported 2026-12-15). It's M3's kind of work, listed here with the other
      M3 leftovers. The heavy-scenes item above may be the same thing: its remaining late frames
      (about 2% over 1.5x the median) aren't GPU time.
      - **Line late frames up with cuts.** The motion blending already detects a camera cut
        (more than 12 degrees, 4 units or a quarter of a lens value in one step). Log each cut
        into `frame_log`, then run `scripts/routes/stoppages.txt` and the cinematic routes at
        120 fps with `frame_log`, `gpu_time_log` and `read_log` on.
      - **First sight or every time?** Run the same route twice on one shader cache.
        - If the hitch goes away the second time, it's pipeline compiles or texture uploads on a
          new shot. The fix is M3's unfinished shader-stutter item (now its own M4 item below):
          async compiles, a persistent pipeline cache, and a pre-warm, beyond the cache the test
          package ships.
        - If it stays, look at what a cut does every time: new render targets and EDRAM
          transfers, a file read held by the read limit, or the blending clock's 43 ms delay
          meeting the cut.
      - **Found (2026-12-15, midday):** cuts are logged now (`frame_csv` event `cut`;
        `python scripts/cut-frames.py <csv> 70 --list 25`). Stoppages at 2x, 120 fps: 12 of 44
        cuts had a late frame on an empty shader cache (worst 35 ms), 7 of 45 on the same cache
        the second time (worst 17.5 ms). So first-sight compiles are the big ones; the rest
        repeat. Those are CPU-side: the GPU stays under 7.2 ms a frame while one frame takes
        13-19 ms from its first command list to swap. A temporary log of each readback wait
        (`captures/20261215-115544-cuts-rbdbg`) puts 11-22 waits in 13 of the 17 late frames at
        cuts, 7-15 ms in all: the shadow maps, the 640x360 and 320x192 scratch targets and the
        1280x720 frames resume after 10-20 frames without rendering, or resolve more times a
        frame than before (new occurrence keys), and fast readback drains the GPU once for each.
      - **Deferred waits done (2026-12-15, afternoon; SDK patch 0013,
        `gpu.xenos.readback_defer_waits`, on).** Those readbacks are queued and completed with
        one GPU wait just before the game could see the GPU got past them. It works but barely
        moves the numbers: the game fences with a scratch register after 2-3 resolves, so 256
        fresh readbacks became about 100 waits instead of 252, and the wait time over the route
        went from 157 to 148 ms. Cuts late: 10 of 51 with it, 12 of 51 without (worst 24.6 and
        25.3 ms). Smoke tests (equipment colours) pass.
      - **What a late cut frame is made of** (a temporary per-frame log of the command
        processor, `captures/20261215-124001-cuts-cpdbg`): about 7 ms waiting on the one drain
        left (the fence comes right after the resolves, so it waits for a whole frame of queued
        GPU work), plus 3-4 ms binding in 3,000-4,900-draw crowd shots. The first cut of a
        stoppage instead has 36-87 ms of texture loads (first sight, texture cache, not
        pipelines).
      - **Async fences done (2026-12-15, afternoon; patch 0013, `gpu.xenos.readback_async_fences`,
        on).** The command processor no longer waits: it hands the copies to the readback copy
        thread, which waits for the GPU and copies, and the fence writes that follow reach the
        game only after them. Stoppages, 2x, 120 fps, back to back: readback waits 130 ms -> 0,
        cuts late 9 of 50 (14 of 44 without); worst cut frames 21.7 (the opening cuts, texture
        loads; first thought to be a stoppage's first cut), then 14.6 and 14.5 ms, against
        22.7, 18.9 and 18.2 without. No queued fence write ever had to be waited for. Smoke
        tests: see the log.
      - **First-sight textures split (2026-12-15, evening;** a temporary per-frame log,
        `captures/20261215-135008-cuts-texdbg`, its diff saved there). The two big bursts are
        the match's opening cuts (lineups to the opening faceoff), not stoppages: 95 and 270
        textures in one frame. Creating the host textures took 22 and 62 ms (about 0.23 ms per
        committed resource), uploading the guest data 7.5 and 21.7 ms; converting them (the
        compute dispatches) and binding stayed under 1 ms. No texture was created twice over
        the route (226 in all, none evicted), so a pool of freed textures would never be used.
        After the opening, a stoppage's cuts create 0-10 textures.
      - **Texture heaps done (2026-12-15, evening; SDK patch 0015, `gpu.d3d12.texture_heap_mb`,
        64).** Textures are placed in 64 MB heaps instead of each getting its own committed
        resource, and the next heap is made on a worker thread before the last one fills. The
        same 270 textures take 3.5 ms to create (the 95: 1.8 ms), and the opening frames went
        from 76 and 101 ms on screen to 57 and 63 ms. The route ends with 5 heaps (320 MB).
        - Left in those two frames: the guest data upload (22 ms for 67 MB: 10.7 ms copying,
          5.8 ms making 16 more 2 MB upload pages, the rest marking ranges valid), and about
          36 ms that isn't texture work. Not shaders, as first thought: the 11 shadow shaders
          logged are the ucode filter's first look each session, and on a warm cache nothing is
          translated or compiled there (shader stutter below). At 180 s it's creating render
          targets (13-17 ms), resolves (9-12 ms) and the render target cache's own pipelines
          (5-6 ms, now made at boot, SDK patch 0017); at 185 s about 24 ms outside the draws,
          not broken down yet. Both are once per session, at the opening.
        - A second run on the build without the timing log: opening frames 61 and 66 ms.
        - Cuts late over the route: 4 of 49 before, 7 of 46 and 8 of 36 with it (the count
          swings from run to run). Apart from the opening, each late one has under 1.5 ms of
          texture work; they come from elsewhere (binding, shaders).
      - **Left:** the opening frames' render targets and resolves, and whatever else makes the
        late cut frames above (crowd-shot binding: done, below).
        (First-sight shaders: done, see shader stutter below.)
      - **Crowd-shot binding done (2026-12-17, SDK patch 0021).** Timed by step (a temporary
        `rdtsc` log, `captures/20261217-125524-bind-fine`), `UpdateBindings` was almost all one
        step: the pixel shader's float constants, about 1 us a draw (210-260 ms a second in the
        heaviest seconds, against about 50 ms for everything else in it). Patch 0012's texture
        size constants read each constant back out of the upload buffer to compare it, and that
        buffer is write-combined memory, slow to read from the CPU. 0021 reads the register
        file instead (the same bytes). The route's float-constant time went from 2,663 to 387 ms
        and the busiest second of `UpdateBindings` from 368 to 120 ms.
        - Root parameters were already bound only when changed, and the `EndQuery` calls were
          `gpu_time_log`'s own timestamps. Constant buffers rebuilt with the same bytes: about
          half of the pixel float ones, 11-17% of the vertex ones, 3-7% of fetch, so reusing them
          wouldn't pay much.
        - Full stoppages route, 2x, 120 fps, warm cache, back to back without and with 0021
          (`captures/20261217-131323-ab-before`, `-130600-ab-after`): 5-second periods at 120 fps
          70 of 72 -> 72 of 72 (the slowest 107.4 and 111.7 fps -> 116.0); the command
          processor thread's busiest periods 74-81% of a core -> 52%. Cuts with a late frame 5 of
          44 -> 7 of 45 (noise; the late cut frames aren't binding).
      - **What the late cut frames are (2026-12-17, after 0021;** temporary per-frame logs, all
        removed: each thread's CPU time per frame, and the command processor's time by phase).
        The thread that swaps uses about 1.2 ms of CPU a frame and waits the rest, so a late
        frame is another thread being late. Three kinds, over a route with 38 cuts, 5 late:
        - **First sight, once a match:** the opening (48 ms of command processor work) and the
          first stoppage cut (50 ms): render targets, texture loads, command submission, and
          new 2 MB upload pages (8 and 20 of them, 4 and 7 ms). Making pages ahead would cost
          about 60 MB and leave 40+ ms, so it wasn't done.
        - **A resolve readback wait,** 4-10 ms in a cut frame (async fences, 0013, already
          cover most).
        - **The game's own threads** at a cut, 6-7 ms of guest code on one thread
          (XThread2CC0, F8000058) while the command processor idles: frames of 13-16 ms.
        The command processor busy 12 ms or more: 3 frames in the whole route after boot.
        At 1.5x the median (12.5 ms) the "done when" below can't be met while the game's own
        cut work takes 13-16 ms; the open question is first sight.
      - ~~**Done when:** at 120 fps on the 4080, no frame at a cut takes more than 1.5x the median
        over the stoppages route, and a tester confirms on their PC.~~ Can't be met: the game's
        own work at a cut takes 13-16 ms.
      - **New target (decided by the user 2026-12-17):** at 120 fps, no frame at a cut over
        16.7 ms, so a cut holds the picture one extra refresh at most, never two; at 60, no late
        frame at a cut. First sight (the match opening and its first stoppage) isn't counted: it
        is its own item below. One confirming run at each rate, then close.
        `python scripts/cut-frames.py <csv> 120 --limit 16.7` lists every frame over the line.
      - **Met, closed 2026-12-17** (stoppages, 2x, warm cache, `captures/20261217-192232-cut-target-120`,
        `-192940-cut-target-60`):
        - 120 fps, 56 cuts: frames over 16.7 ms only at the opening (134-135 s, 23-54 ms) and
          the first stoppage (180 and 185 s, 23-59 ms), and one of 19.1 ms where two cuts came
          20 ms apart (288.1 s). Its presents missed one vblank only, so the picture held one
          extra refresh. The two runs from earlier the same day (`-131323-ab-before`,
          `-130600-ab-after`) had nothing over the line past first sight.
        - 60 fps, 158 cuts: 2 with a late frame, both first sight (180 and 185 s).
- First sight, once a match: moved to M5 (2026-12-19).
- [x] Carried from M3 (left open when it closed; added here 2026-12-15): shader stutter.
      Closed 2026-12-18 by the user: the shipped cache covers the routes (below); the cold
      driver cache on a fresh install was left unmeasured (a longer boot, not a stutter).
      Players get only the shader cache the test package ships, built from the mode routes, so
      a shader those routes never drew still compiles on first sight. The cut numbers above
      show the cost: 12 of 44 cuts late on an empty cache, 7 of 45 the second time.
      - First see what SDK 0.13's shader storage already does (where it writes, whether it keeps
        pipelines or only translated shaders), so we add only what's missing.
      - Compile in the background, and draw nothing with a pipeline that isn't ready (one
        missing draw beats a 35 ms frame), as long as it's ready within a frame or two.
      - Keep the pipeline cache between runs, so each player's own games fill it.
      - A pre-warm on first launch (and after a driver change) from the shipped cache, behind
        the boot splash.
      - **What SDK 0.13 already does (2026-12-15, evening):** most of the above. With
        `gpu.xenos.async_shader_compilation` (on), the D3D12 pipeline cache makes a draw's
        pipeline on its creation threads (3/4 of the logical CPUs, 12 here) and skips the draw
        until it's ready. `store_shaders` (on) keeps the translated shaders and the pipeline
        descriptions in `<cache_root>/shaders/shareable` (`454109EC.xsh`, `.rtv.d3d12.xpso`),
        so each player's games fill it. At boot it translates the stored shaders and makes the
        stored pipelines before the game draws: 453 shaders in 11 ms and 291 pipelines in
        75 ms, with the driver's own cache warm. Two gaps: draws with no pixel shader (shadow
        maps, depth passes) had their pipelines made while the frame waited, and the render
        target cache's own pipelines were made on first use every session.
      - **Measured** (a temporary per-frame log of pipeline work,
        `captures/20261215-152040-shaders-empty`, its diff saved there; stoppages, 2x, 120 fps):
        on an empty cache the match's opening made 257 pipelines.
        - 227 of them on the creation threads: 900 ms of their time, with 3,048 draws skipped
          meanwhile.
        - 30 depth-only ones while the frame waited: 14.4 ms, 12.2 of it in one frame.
        - 27 vertex shaders translated on the command processor: 3.1 ms.
        - After the opening only 1 more. On the same cache the second time: none.
      - **Depth-only pipelines done (SDK patch 0016, `gpu.d3d12.async_depth_only_pipelines`,
        on).** They are queued like the rest, unless the vertex shader writes to memory. On an
        empty cache no pipeline is made and no shader translated while a frame waits. A shadow
        can be missing for a frame or two the first time it's drawn.
      - **Render target pipelines done (SDK patch 0017).** The render target cache's transfer
        and dump pipelines are recorded in `454109EC.rtv.d3d12.xrtp` and made at boot (22 in
        6 ms). Before, a route made 15 (16 ms) on the go, 7 of them in the match's first
        frame: 5-6 ms, and 34.5 ms on an empty cache. The test package ships the file with
        the other two.
      - **Numbers** (frames over 25 ms on screen after the lineups; cuts with a late frame):
        - Empty cache before: 79, 88 and 38 ms; 6 of 30.
        - Empty cache with 0016 and 0017: 79 and 71 ms; 6 of 43.
        - Warm before: 59-60 and 61-64 ms; 5 of 51 and 8 of 58.
        - Warm with 0017: 54 and 65 ms; 5 of 51.
        - Two runs had one 300-400 ms pause where the game kept swapping but nothing was
          presented. A run from before these patches had two (2 s and 0.6 s), so it's host
          presentation, not shaders. Not looked into yet.
      - **Left:** the empty-cache opening is still 15-25 ms over the warm one. The creation
        threads compile the opening's 144 pipelines at once (54 and 90 in two frames), and
        meanwhile the command processor's own driver work in those frames (render target
        pipelines, copies) takes several times longer. For testers this is only what the
        routes never drew. The warm opening (54-65 ms) isn't shaders; see the cut hitches
        above.
      - **What a tester gets (2026-12-18):** the package ships the build folder's own cache,
        which every scripted run adds to: 857 shaders, 548 pipelines and 36 render target
        pipelines, made at boot in about 150 ms. A day of new routes (eight modes, replays, a
        full game, the manual) added 1 pipeline, so the routes have stopped finding new ones.
        Two runs from a fresh copy of exactly what the package ships, with
        `--log.categories.gpu=debug` (every pipeline made is logged): a full game at 1x to the
        post-game screens (`captures/20261218-135020-shaders-seed-1x-full`) and the stoppages
        route at 2x (`-141842-shaders-seed-2x-stoppages`). Both made their 548 pipelines at boot
        and **none after**, and no cache file grew. So a tester's first match compiles nothing
        while it plays, for everything the routes reach. The empty-cache opening above only
        happens without the shipped cache.
      - **Not measured (closed without it):** the driver's own cache. On a fresh install the
        548 pipelines are made cold at boot (behind the splash: a longer boot, not a stutter).
        Measuring it means clearing NVIDIA's shader cache on the PC, which every other game
        would rebuild too.
      - **Done when:** the stoppages route on an empty cache is no worse at cuts than the second
        run, and a first match after a fresh install shows no frame over 1.5x the median.
- [x] Carried from M3 (added 2026-12-15): lower input latency. Present as soon as a frame is
      ready, with no extra frames queued. Measure first: the frame latency logged at start
      (`src/nhllegacy_frametime.cpp`) and Dock UI's measured input latency (first input read
      after a frame starts to that frame's swap, below). Compare vsync, VRR and 120 fps, then
      cut what's queued without breaking the even pacing M3 built.
      - **Done when:** the measured latency is known for each mode, and is lower than before
        in each with no new late frames.
      - **Measure (2026-12-15):** `frame_log` now logs a latency line every 5 s and for the
        session, in four parts:
        - the first pad read after a swap (`XamInputGetState`) to the next swap;
        - the swap to the GPU reaching it (the swap callback);
        - from there to the host present;
        - from the present to the screen (DXGI's present statistics).
        A frame replaced before it was presented isn't counted.
      - **Before** (bench-match, 2x, windowed on a 144 Hz display, vsync):
        - 120 fps: 34.7 ms (p99 38.6) = 7.8 to the swap + 15.1 to the GPU + 0.3 + 11.4.
        - 60 fps: 59.3 ms (p99 63.6) = 16.1 + 31.6 + 0.4 + 11.3.
        - The game ran a frame ahead of the GPU. Its render thread swapped, then spent most of
          its time (84% at 120 fps) waiting for room in the command buffers, so a swap reached
          the GPU a frame and a half after it was made. At 120 fps 2.5% of game frames were
          late and 4-5% never reached the screen (114-116 new frames a second).
      - **Built: `nhllegacy.low_latency`** (on; Performance > Low latency in the menu,
        `src/nhllegacy_hooks.cpp`). After each blocking swap the render thread hands the
        segment to the GPU and waits until the GPU has reached the swap. The game's main
        thread, which waits for the render thread to take each frame, then reads the pads
        that much later.
        - 120 fps: 26.9 ms (p99 30.8) = 7.8 + 7.6 + 0.4 + 11.4. Late game frames 0.09% (from
          2.47%); in live play 0.39% (from 1.07%). Every frame reaches the screen (120 a
          second).
        - 60 fps: 43.5 ms (p99 47.5) = 16.1 + 15.9 + 0.4 + 11.3. Late frames 0.07% (from
          0.30%); in live play 0.01% (from 0.09%).
        - Captures: `20261215-163534-lat-120`, `-164230-lat-60` (before);
          `-164947-lat-120-a0`, `-165643-lat-60-a0` (after). The final build at default
          settings measured the same: 27.0 and 43.5 ms, late frames 0.08% and 0.07%
          (`-173413-lat-120-final`, `-174109-lat-60-final`).
      - **Tried and dropped:**
        - Waiting only for the swap before: no change (34.9 and 59.4 ms). The game never ran
          more than one frame ahead.
        - Waiting on until the vblank has flipped the frame before: 25.5 ms at 120 fps and
          41.6 at 60. But the present then waits for the host GPU to draw the frame, and at
          120 fps 1.0% of frames came late and 150 stayed up three refreshes.
      - **Left:**
        - VRR and fullscreen aren't measured: the runs are windowed, in the background. The user
          measures them on their own display (2026-12-15). Present
          to screen (11 ms) is the window: the 2.5 ms vblank lead plus a refresh of desktop
          composition. Fullscreen's independent flip should take most of that refresh off.
        - Pad read to swap (one game frame) is the game's own: it reads the pads at the start
          of a frame and swaps at the end.
      - **The user's steps (written 2026-12-18), on their 144 Hz G-Sync display:**
        `scripts/latency-matrix.ps1` runs `bench-match` fullscreen, in front, at 60 and 120
        fps with Low latency on and off (4 runs, about 16 minutes; don't use the PC meanwhile),
        and writes `captures/latency-<tag>-<time>.md`: input to screen and its four parts (the
        medians of the 5-second medians), the share of late game frames, and what the log says
        about VRR and fullscreen.
        1. G-Sync on (NVIDIA Control Panel > Set up G-SYNC, "full screen mode"):
           `.\scripts\latency-matrix.ps1 -Tag gsync-on`
        2. G-Sync off: `.\scripts\latency-matrix.ps1 -Tag gsync-off`. With `refresh_rate`
           auto the display runs at 120 Hz then (fixed refresh, vblank lock on).
        3. Optional, 144: `-Rates 144 -Tag gsync-on-144` (and with G-Sync off).
        That's the "done when": each mode's latency, and on lower than off in each with no
        more late frames.
      - **Done 2026-12-19/20** on the user's display (RTX 4080, 3840x2160, 144 Hz, fullscreen
        borderless with tearing allowed, 2x, overlay off). Input to screen, median ms (late game
        frames):

        | | 60 on | 60 off | 120 on | 120 off |
        |---|---|---|---|---|
        | G-Sync on (VRR, 144 Hz) | 43.6 (0.07%) | 59.6 (0.28%) | 27.0 (0.06%) | 34.7 (2.17%) |
        | G-Sync off (fixed 120 Hz) | 38.6 (0.06%) | 50.7 (0.26%) | 25.5 (0.05%) | 33.9 (2.2%) |

        Low latency on is 8-16 ms lower in every mode with fewer late frames. With G-Sync off
        the VRR probe found 100% of frames on fixed refreshes and switched the display to 120 Hz
        in all four runs (the "Display at 120 Hz" toast); the desktop went back to 144 Hz after.
        Present to screen is shorter on the fixed 120 Hz (5.8 ms at 60 fps against 11.6 with
        VRR at 144). Summaries: `captures/latency-gsync-on-20261219-222339.md` (its 60-on run
        missed VRR and ran at 120 Hz: rerun in `latency-gsync-on-rerun-20261219-225738.md`) and
        `latency-gsync-off-20261220-060957.md`.
        - The probe missed VRR once in 5 G-Sync launches (the first, 90% of 710 frames on fixed
          refreshes over 12.6 s, so it chose 120 Hz). Cause not proven; it reads as G-Sync not
          engaging on that launch. Worth a look if a tester reports 120 Hz on a VRR display.
- [x] Carried from M3 (added 2026-12-15): a performance overlay behind a hotkey. **Built
      2026-12-15** (`src/nhllegacy_perf.cpp`, SDK patch 0014): Dock UI's overlay on F9
      (`ui.bind.performance`), cycling counter -> window -> details -> off. A Display row in the
      menu gives the same four choices (`nhllegacy.performance_overlay`, 0-3, saved).
      - The window is compact (asked for the same day): the frame rate and frame time on one
        line, a short graph, then the frame time range, 1% low and pacing. Its details drop
        open below: jitter, early/late, input to swap (from the game's `XamInputGetState`),
        GPU time and GPU busy per frame, and the render size. It scales with the square root
        of the screen height (0.85 at 1080p, 1.2 at 2160p). The layout is Dock UI's
        (`thirdparty/dock-ui`), so other games on it get it too.
      - GPU time: patch 0014's `rex::gpu::SetFrameGpuTimeCallback` times each command list's
        start and end, only while the details are open. Swaps and pad reads are recorded only
        while the overlay shows, so hidden costs nothing.
      - Checked: 60 fps 1x (front end: 60 fps, 16.67 ms, input to swap 16 ms); 120 fps 2x in a
        match: 121 fps, GPU 4.1 ms a frame (50% busy). A dip read 101 fps at 13:36:10, where
        `frame_log` had 103.5 for the 5 s around it.
      - The compact size was approved on a full-screen display (2026-12-15), and the F9 cycle
        by hand works (the user, 2026-12-15).
      - **Done when:** F9 shows it in a match at 60 and 120 fps, it costs nothing while hidden,
        and its fps agrees with `frame_log`.
- [x] Carried from M3 (added 2026-12-15): VRR on real displays. Testers 004 (G-Sync, 165 Hz)
      and 005 (FreeSync, 144 Hz) ran it and their logs found two bugs, both fixed (the VRR probe
      read slow boot frames; the 60/120 choice flipped); no tester has run the fixed build yet.
      - The user (2026-12-15) or a G-Sync or FreeSync tester runs the next build with
        `frame_log` on: the probe finds VRR, the display stays at its own rate, and the vblank
        lock stands down.
      - M3's planned VRR pacing mode, a frame cap just under the refresh rate, was dropped with
        the unlocked rate (the user, 2026-12-15): VRR displays run at 60, 120 or 144.
      - **Done when:** a tester's VRR log shows the probe and lock behaving.
      - Done 2026-12-16 on the user's display (RTX 4080, 3840x2160 at 144 Hz, G-Sync on,
        fullscreen, build `f494c216`, `frame_log`, 2x): the probe found VRR 10 s after boot (20%
        of 496 play-speed frames on the fixed 6.94 ms refreshes) and kept the display at 144 Hz;
        the vblank lock went off at once ("the display uses VRR"). 60 and 120 each switched once
        and the display never changed mode. In the menus 60 held 60.0 fps after boot, and 120
        held 120.0 in 13 of 15 five-second periods (the first after the change, and a load);
        the match was played at 144 (21 minutes). 60 and 120 in a match on VRR aren't measured. See LOG, 2026-12-16. Testers 004 and 005 have
        the 12-16 package for their own displays.
- [x] Found 2026-12-16 (LOG, "VRR on the user's display"): Frame rate 144 on a 144 Hz G-Sync
      display runs at 138, not 144. The guest vblank ran at 144.0 a second, but each Present
      waited about 5 ms (3.3 s of every 5), so game frames and presents held 138.0. That is the
      NVIDIA driver's own cap: the user has Low Latency Mode on Ultra, which with G-Sync limits
      a 144 Hz display to 138 (Reflex does the same). It felt smooth to the user. Costs: 6 guest
      vblanks a second with no game frame, present to screen 4.8 ms (0.2 at 120), and about 5%
      of frames counted as up for 2 refreshes (possibly the fixed-refresh bookkeeping under VRR).
      The session totals counted those periods as 144 fps.
      - Options: run the guest vblank at the driver's cap on a VRR display at exactly 144 Hz
        (138), offer 144 on VRR only above 144 Hz, or leave it and say so in the README.
      - **Done when:** 144 on a 144 Hz VRR display has a game frame for every vblank, or it's
        decided to leave it.
      - **Decided 2026-12-17 (the user): leave it at 144.** The cap is the driver's, set by the
        player. The game's clock is real time, so play runs at the right speed at 138, and VRR
        shows each frame as it comes, so it stays smooth (the user saw it so). The cost is the
        driver's own ~5 ms wait in Present, which a player chooses with that setting. Running the
        guest vblank at 138 would take 6 fps from every 144 Hz VRR player without the cap. The
        tester README says F9 shows 138 there.
- [x] Found 2026-12-15: autoplay's shots at 2x and 3x combed (every second column a row out),
      and so was what the game reads of a resolve with the CPU at those scales. The SDK's
      downscale shader read the scaled resolve in the wrong layout. Fixed by SDK patch 0018; at
      2x the main menu shot matches RenderDoc's frame (mean error 2.3 of 255, was 4.5). See LOG,
      2026-12-15 (night).
- [x] Found 2026-12-15: wrong equipment colours with `readback_resolve` fast (green goalie pads,
      helmets off), more often since the low-latency hold. The game builds each player's equipment textures
      in one scratch range every 2-3 frames, and fast took those resolves for ones repeated every
      frame, so the CPU got the previous player's. Fixed by SDK patch 0019
      (`gpu.xenos.readback_steady_frames`, 2): pads, blockers and helmets right at 1x in the
      `equipment` route.
- [x] Found 2026-12-15: choppy cutscenes at 60 fps (pans jumped ahead and held 3 frames about
      once a second; 120 was smooth). The cutscene smoothing took a logic step one frame after
      the last for live play. Fixed in `nhllegacy_hooks.cpp`; the user watched two runs at 60
      with no chop, and 120 is unchanged. See LOG, 2026-12-15 (night).
- [x] Found 2026-12-15 (logged under the shader item, not filed until 2026-12-16): presents stop
      for 0.3-2 s while the game keeps swapping, so the picture freezes and then jumps ahead.
      Most stoppages and equipment runs from 2026-12-15 had one or two (frame CSVs in `out/`):
      several in the first 15 s, the rest anywhere. The next present takes its usual 0.2 ms, so
      the thread that presents (the UI thread, when an overlay is up) is busy elsewhere. The
      5-second summary's present line misses a stall that crosses two periods; its "presents
      per game frame" count of 0 shows it.
      - Now: `frame_log` samples the presenting thread's stack when presents stop for 150 ms
        while swaps go on (`present stall` lines in the log).
      - 2026-12-16 (`captures/20261216-00*-stall1..3`): one stall per boot, 400-470 ms, about
        5 s in, while the boot splash (the game's only overlay dialog) was up. The present
        thread waits in `UISystem::DrawOverlays` > `RunSynchronous` for the UI thread, which
        sits in SDL's `WIN_PumpEvents` > `PeekMessage`, handling a message sent to its window:
        DefWindowProc > uxtheme > `SendMessageW`, nested once, blocked in `NtUserMessageCall`.
        Only the UI thread owns windows in the process, so the reply it waits for is another
        process's. Without an overlay the present loop doesn't wait on the UI thread at all.
      - 2026-12-17, the PC idle (user away): no stall in 7 runs (3 boots, the 12-15 cuts route
        warm and with an empty shader cache, which had stalls of 0.3-2 s at 58-235 s then, and 2
        stoppages runs). So it needs something on the desktop, not this build alone.
      - Now also: hooks on the UI thread (`WH_CALLWNDPROC` and `RET`) log which sent messages
        it is inside during a stall ("UI thread inside WM_... from another thread N ms").
      - Next: the user's normal desktop. Boot a few times and play with `frame_log` on, then
        read the message lines. If a stall comes without an overlay, the stack says where.
      - **Decided 2026-12-17 (the user): both.** Fix the known cause now, and catch a stall
        on the user's own desktop for the rest.
      - **Fixed: SDK patch 0023.** While an overlay is up the present waited for the UI thread
        to build the overlay frame, so a UI thread stuck in another program's message froze the
        picture. The present now waits 3 ms, then draws the last overlay frame again and goes on
        (the first frame an overlay is up still waits). Test: `--nhllegacy.ui_busy_test_ms=500`
        (debug only) keeps the UI thread busy 3 s into the boot splash. Without 0023, 508 ms
        with no present (`captures/20261217-193921-ui-busy-old`); with it, no stall, "the
        overlays were drawn again for 29 frames" (`-193851-ui-busy-0023`, `-193956-ui-busy-0023b`).
      - **One caught on the user's desktop (2026-12-17,** the 60 fps cut run,
        `captures/20261217-192940-cut-target-60`, 184 s in, in a match): 763 ms with no present,
        the present in `DrawOverlays` > `RunSynchronous`, the UI thread inside `WM_SYSCOMMAND`
        (0x0112) sent from another thread for 419 ms, in uxtheme. The same cause, so 0023 covers
        it. Which overlay was up mid-match isn't known.
      - **Left: catch one on the user's desktop with 0023.** Play normally with
        `--nhllegacy.frame_log=true` (any session, using the PC as usual). A `present stall`
        line means something else stops presents; "the UI thread was busy" lines are 0023
        doing its job.
      - **Done when:** three stoppages runs have no gap over 100 ms between presents.
      - **The user's own 22-minute match with 0023 (2026-12-17, 2160p, 144, FXAA):** no present
        stall at all.
      - **Closed 2026-12-18** (LOG, "present stalls closed; game hitches found"). Three
        stoppages runs at 2x with `frame_log` while the PC was in use (120, 120, 60;
        `captures/20261218-185018-stallcheck-120-a`, `-185729-stallcheck-120-b`,
        `-190438-stallcheck-60`): no presents held back while the game swapped, in any of them.
        0023 covered a busy UI thread 32 times (up to 157 ms, "the picture kept going"). Gaps
        over 100 ms were left only where the game itself didn't swap: the boot and the front
        end's loads, in every run, and two long game frames in the 120 runs (750 ms and 2.6 s),
        a new problem, filed below.
- [x] Found 2026-12-18 (the present stall check above): single game frames of 0.75 s (318 s)
      and 2.6 s (389 s) in live play on the stoppages route at 120 fps, 2x, in two runs of two.
      None in the 60 fps run, and none over 300 ms after the first minute in 14 stoppages runs on
      2026-12-15 to 17. The game itself stopped swapping, so it isn't presentation; around the
      2.6 s one two of the game's own threads were busy (F800007C 56% and F8000058 39% of a
      core, against about 20% usually) while the command processor idled. The 0.75 s one came
      with a slow stretch (8-15 fps for 5 s at 329-335 s) where `ExecuteCommandLists` took
      twice its usual time, which could be another program on the GPU, but the PC had no
      build running then.
      - Now: `frame_log` logs the stacks of the process's three busiest threads when no swap
        comes for 300 ms after the game has been swapping (`game hitch` lines in the log; at
        most 20 a session).
      - 2026-12-18 evening, with it on: two more stoppages runs at 120 fps, 2x
        (`captures/20261218-214445-hitch-120-a`, `-225744-hitch-120-b`) and a full 3x game at
        144 (`-211611-garbage-3x-144-fast-b`): no hitch. The longest game frame in live play was
        188 ms, and no presents were held back. So 2 runs of 20 have had one, both on the same
        afternoon. Kept open as rare; the next one logs its stacks.
      - 2026-12-19 soak (LOG "A soak: one hitch, with stacks"): three stoppages runs at 120, 2x,
        none; three full 3x games at 144, one hitch (`captures/20261219-111423-garbage-3x-144-fast-3`,
        826 s, no swap for 305 ms, the worst present 599 ms). Its stacks put the game's threads
        asleep or waiting (16% of a core each), not busy: the GPU didn't reach the swap for over
        100 ms three times running, and the vblank lock thread, never listed otherwise, took 85%
        of a core. So this one was on the host's side (GPU, driver or display), not in the game's
        code. Nothing else ran on the PC; Windows logged nothing then.
      - That thread spinning means `WaitForVBlank` came back at once, which it does while the
        output isn't refreshing (display off or asleep, a mode change). Now it backs off 1 ms a
        loop after 8 early returns in a row and logs `WaitForVBlank came back early N times`
        (at most once per 5 s), so the next hitch says whether the display stopped refreshing.
      - 2026-12-19 afternoon, on that change: two more full 3x games at 144
        (`captures/20261219-124215-vbfix-3x-144-1`, `-132523-vbfix-3x-144-2`): no hitch, and no
        early `WaitForVBlank` returns logged.
      - **Done when:** a hitch's stacks say where the game spends the time, and it's fixed or
        shown to be outside the game.
      - **Closed 2026-12-19 (the user's call)** by its done-when: the one hitch caught with stacks
        (1 in 11 runs since they're logged) was outside the game, its threads waiting on a GPU
        that didn't reach the swap. The two on 12-18 came before the stacks and had two game
        threads busy, so they aren't explained; a hitch whose stacks show the game's own threads
        busy reopens this. `frame_log` keeps logging the stacks and the vblank thread's early
        returns.
      choppy. Measured (`captures/20261217-201424-split-3x-144`, gpu_time_log): the split screen
      takes about 14 ms of GPU time a frame at 3x (98% busy, 94 fps), stoppage close-ups 8-10 ms,
      live play about 5 ms, against 6.9 ms at 144. At 2x the split screen took 5.9 ms. **Decided
      (the user): say so in the menu.** Render resolution and Frame rate now say 2160p is for 60
      and 120 or 144 wants 1440p or lower; README-TESTERS says the same. No code fallback.
- [x] Found 2026-12-17 by the user (2160p, 144 fps, FXAA, readback fast): when the score showed
      at the end of the game, its digits were wrong or garbled for about a second.
      - Suspects: `readback_resolve` fast handing the CPU a previous resolve (it once gave wrong
        equipment colours), or a 3x-only readback path.
      - First try (`captures/20261217-202138-endgame-3x-fast`, `scripts/routes/match-full-end.txt`):
        the route stopped pressing A too early and sat on the first intermission's score screen;
        its 1,200 shots (one every 0.5 s) all have clean digits. Not caught.
      - Second try (`captures/20261217-205350-endgame-3x-fast`): the game ended about 20 minutes
        in, before the dense shots began, so the final horn was missed; the post-game screen came
        back 195 times (A cycles Rematch's dialog) and its digits were clean in all 3,510 shots
        (only the boxes' shine sweep and fade-in differ). The route now starts the dense shots at
        about 15 minutes.
      - May be the pink garbage below on the digit texture: both were seen at 3x only.
      - 2026-12-18, with the dense shots from about 15 minutes: the last seconds of the clock, the
        final horn and Game Awards were caught in three 3x games (120 fast, 144 full, 144 fast),
        with clean digits every time. Not seen again.
      - 2026-12-18 evening, a fourth 3x game (144 fast, `captures/20261218-211611-garbage-3x-144-fast-b`):
        the last minutes, the final horn, Game Awards and the post-game screen, all clean.
      - 2026-12-19: three more 3x games at 144 fast, clean digits to the post-game in each (7
        clean 3x games in a row since 12-17).
      - Closed 2026-12-19 by its done-when (7 clean 3x games, readback fast); the cause was
        never seen.
      - Next: keep it open as rare; if it comes back, note the scene, and a shot of it helps.
      - **Done when:** the end score shows clean digits through the final horn at 3x with readback
        fast, or the cause is found and fixed.
- [x] Found 2026-12-17 by the user (2160p, 144 fps, FXAA, readback fast): pink patches on goalie
      pads and gloves in replays and close-ups. The shots show noisy rainbow garbage, not a wrong
      colour, on gloves, pads, pants, the referee's sleeves and a coach's jacket: a texture holding
      the wrong memory. Late in the game: `captures/20261217-202138-endgame-3x-fast` 08-full-20
      (about 14 minutes in), `-205350-endgame-3x-fast` 08-full-25 and 08-full-30 (17-20 minutes).
      None in any 2x run on 2026-12-16 or 17 (their pink hits were crowd colours), nor in the
      7-minute stoppages run at 3x (`-201424-split-3x-144`). Nothing in the log points at it.
      - Three more full games at 3x on 2026-12-18, none with garbage (2,736 shots each, the
        third period a shot every 0.5 s): 120 fast (`captures/20261218-080731-endgame-3x-120-fast`),
        144 full (`-085042-endgame-3x-144-full`) and 144 fast again (`-093457-endgame-3x-144-fast`,
        the setup that showed it twice). So it's rare, and these runs can't say which setting
        brings it.
      - Next: what texture holds the garbage, the next time it shows (RenderDoc on a close-up late
        in a 3x game, or a log of the texture loads around it).
      - **A suspect (2026-12-18, from the SDK source, not yet seen in a run):** the texture
        cache loads a texture from the resolution-scaled resolve memory if *any* of its pages
        was last written by a resolve (`TextureCache::IsRangeScaledResolved`), and the 16 MB
        heaps behind that memory are made with `CREATE_NOT_ZEROED`. Pages of such a texture
        that the CPU wrote, or that no resolve at scale ever covered, then read whatever that
        video memory held: noise. The textures on the list (pads, gloves, pants, sleeves) are
        the ones the game builds with resolves. Why only at 3x isn't explained yet.
      - A diagnostic, SDK patch 0026 (off by default):
        `--gpu.xenos.scaled_resolve_log=true` logs every scaled texture load whose pages are
        only partly scaled (address, size, format, pages scaled of total) and every new scaled
        heap. If partly scaled loads line up with the garbage, the fix is to load those
        textures unscaled from guest memory (readback puts the resolve there) or fill the
        missing pages.
      - A full 3x game with it (2026-12-18 evening, 144 fast, the setup that showed it twice,
        `captures/20261218-211611-garbage-3x-144-fast-b`): no garbage in its 454 shots and **no
        partly scaled texture load at all**; all 58 scaled heaps were made in the first 3
        minutes. So the suspect never came up in a clean game, which neither confirms nor
        clears it. The same flags and the same code (nothing landed between 12-17 20:53 and
        12-18 08:07) gave garbage in 2 games and none in 4: it is rare, not fixed. (Both tries
        ended in a clean exit, not a fault: the window was closed, the first mid-match, this
        one in the post-game. Each time the UI thread was busy with a message for about
        100 ms just before. No session's script closed it.)
      - Next: keep `--gpu.xenos.scaled_resolve_log=true` in 3x runs; the next game that shows
        garbage says whether a partly scaled load came before it.
      - **Done when:** two full games at 3x show no garbage in any shot.
      - 2026-12-19 soak (LOG "A soak: one hitch, with stacks"): three more full 3x games at 144
        fast with the log on (`captures/20261219-093354-garbage-3x-144-fast-1`, `-102411-...-2`,
        `-111423-...-3`, 2,736 shots each): no garbage (every shot scanned for the pink noise; the
        scan finds 08-full-20 and 08-full-25 of the 12-17 games), and again no partly scaled load
        (52-54 heaps, all in the first 3 minutes). Seven clean 3x games in a row since the two
        bad ones, so the done-when holds; the cause was never seen. If it comes back, the log
        and `scripts/pink-scan.py` are the first step.
- [x] Added 2026-12-17 (LOG, "the lined shadows in cutscenes were ours"): win back 0009's
      split-screen dump saving that patch 0020 gave up. 0009's `dump_sample0_only` skipped the
      stores of samples 1-3 (dumps 150 to 92 ms a second in the split screen); something later
      reads those samples where the 4x shadow maps (tiles 0-1920) and the 2x scene depth (tiles
      736-1456) share EDRAM, which drew the lines. 0020 stores sample 0 into every sample: right,
      but as costly as the setting off.
      - Next: find the reader. Candidates: a transfer or host depth store that reads the EDRAM
        buffer, a resolve or clear whose dump doesn't cover what it reads, the copy's sample
        select at 2x. A temporary build that fills the skipped samples with a marker value
        (NaN for depth) and a RenderDoc capture of the goalie shot at 1x show which dispatch or
        draw reads it. Then skip only stores nothing reads.
      - **Done when:** the split screen's dumps are back near 92 ms a second at 120 fps 2x with
        the goalie shot still clean at 1x, 2x and 3x, or the reader is shown to need them.
      - **Closed 2026-12-18 (LOG, "the split-screen saving was never lost"):** measured, the
        split screen's dumps are 92 ms a second with 0020 and 92 with `dump_sample0_only` off.
        The 150 to 92 came from 0009's other two fixes (`cutout_overwritten_transfers`,
        `forward_color_clears`); 0020's "back toward 150" was a guess, never measured. Skipping
        the 4x targets' extra stores (the 2x ones kept) was clean at 1x and saved 6 ms a second
        (0.05 ms a frame), not worth a patch. The reader of the skipped samples stays unknown.
- [x] Found 2026-12-12 (LOG, "Settings menu (M4) and a second performance sweep"), gone by
      2026-12-17: on today's build the Play menu held 130 s at frame rate 60 and 120 with no
      frame over 1.4x the median (`scripts/long-frames.py`, from 85 s; `captures/20261217-*-menu-hold-*`).
      The menu now swaps at the set rate, not 30. Original report: one 66 ms
      frame every 6-13 s in 30 fps menus, at the same times from boot in every run. The game's
      swap returns a present late; the command processor runs late on something the menu
      cycles. Not the GPU wait sleep, not the texture cache. Check it again on today's build
      first: the command processor has changed a lot since (patches 0005-0019).
      - **Done when:** the Play menu holds 30 fps for 2 minutes with no frame over 1.5x the
        median, or the cause is shown to be the game's own.
- [x] Parked 2026-12-08 (LOG, "The white frame at a stoppage"), settled 2026-12-17: the replay
      wipe's flat white is 235, not 255, and that's the game's own look. A RenderDoc capture of
      the wipe (`captures/20261217-105356-rdc-wipe`, `--nhllegacy.vp6_rdcapture`) shows the
      movie's Y and alpha planes on the GPU hold exactly 16 + 219/255 x the decoded value (fit
      against ffmpeg's frames, rms under 0.5), while the decoder's own frames match ffmpeg: the
      game's code squeezes them into TV range when it copies the frame into its textures, and
      the wipe's pixel shader (the game's constants) doesn't expand them back. See LOG,
      2026-12-17.
- Moved to After 1.0 on 2026-12-19 (the user's call): whether the console cancels the same
  loading-screen requests that `load_poll_fix` fails. The fix holds (8 of 8); the question
  doesn't change it.

Everything in one in-game settings menu (gamepad and mouse friendly), plus a config file and
command-line overrides for power users. SDK 0.13 gives us a head start: it already has a settings
overlay, an achievements screen, keyboard/mouse mode with key rebinding (`hid.*`) and
monitor/fullscreen/resolution settings (`ui.*`). Our work is to make these complete for this game
and pleasant to use, not to build them from nothing.

**Display**
- Any resolution, including 1440p, 4K and above, with a separate internal render scale
  (0.5×–4×) for performance or supersampling.
- Ultrawide (21:9, 32:9) and 16:10: the camera widened properly, the HUD and menus kept at 16:9
  in the centre, no stretching (done 2026-12-18).
- Windowed, borderless and exclusive fullscreen; monitor selection; remembers the window size.
- Anti-aliasing: FXAA (done). Raising the game's own MSAA isn't possible (the game sets the
  EDRAM layout and sample counts); SMAA not added.
- Anisotropic filtering up to 16×, and a sharpening option (FSR 1 / CAS) for upscaled output
  (both done).
- HDR output: dropped (2026-12-19, the user's call).

**Input**
- XInput and SDL gamepads: Xbox, PlayStation (with PlayStation button prompts), Switch Pro.
  Hot-plug, rumble, every local player slot the game supports.
- Keyboard and mouse that's really playable, with sensible defaults.
- Full rebinding for every device, with per-player profiles and dead-zone settings.

**Audio**
- Master, music, effects and commentary volume, and output device selection.

**Comfort**
- Fast boot: no unneeded waits at start-up.
- Achievements: the game's achievement list read from the XEX (the SDK has an
  `rexglue init achievements` tool), with unlock pop-ups, a list screen and local tracking.
- Import Xbox 360 saves and profiles from a USB/STFS package. **Done 2026-12-18** (docs/LOG.md
  "Xbox 360 save import"; console saves still to try):
  - [x] `nhllegacy-import.exe`, beside the game and in the test package: give it (or drop on it) a
        CON save package, a USB drive's `Content` folder or an emulator's content folder. It takes
        NHL Legacy saved games only (title `454109EC`), checks every block against the package's
        hash tree, and puts them under the local profile in the game's save folder (portable or
        `%APPDATA%`), with the content header the game's save list reads. PROFILE, BUILDYOURAI
        and HOCKEYCARD replace every save of their kind; replaced saves move to
        `save-backups\<time>`. Several console profiles: it asks which (`--profile`). A gamer
        profile package adds its NHL Legacy achievement unlocks to the game's record.
  - [x] Tested on packages built from a copy of this PC's saves (`scripts/stfs-pack.py`, one or two
        hash-table copies, fragmented, live copies flipped, two hash levels): 50 checks in
        `scripts/save-import-test.py` pass (byte-identical saves, backups, refusals).
  - [x] The game on a save folder made by the importer alone (`scripts/routes/save-import.txt`):
        main menu after the autosave notice (no first-run questions), the imported PROFILE read,
        the imported BUILDYOURAI autosaved over by the game.
  - A real console save (and a gamer profile): moved to M6 on 2026-12-19 (the user's call).
  - [x] A menu action (2026-12-19, LOG "F1 on Dock UI's menu, and F1 > Saves"): F1 > Saves,
        Import a save / Import from a folder. The picker's choice is checked (a dry run), noted in
        `save-import-pending.txt` and the game restarts; the next start imports it before the
        title runs, with a toast. Walked with `save-import-menu.txt` and
        `save-import-menu-boot.txt` on a copy of the saves.

**Dock UI, all of it** (added 2026-12-14)

Today the game uses only Dock UI's core layer: the F1 settings sheet. Every screen the PC
version adds should be Dock UI, so the game looks like one product, and like the other recomps
on it. Most of the work goes into `thirdparty/dock-ui` itself (our repo), so the next SDK 0.13
game gets it for free.

**Status (2026-12-18, LOG "Dock UI, all of it").** Dock UI branch `claude/rex13-app` (ce82d5e
merged onto dock-ui's `main`, SDK 0.10 still building); the game's submodule points at it. SDK
patch 0028 lets a program replace the SDK's achievements list and unlock toast.
- [x] ReX layer on 0.13: `dock::rex13::App` (theme, fonts, toasts, achievements panel), key rows,
      the achievements sheet in the core. dock-ui's table lists NHL Legacy "Done" for in-game.
- [x] The game on `dock::rex13::App` (`src/main.cpp`), NHL Legacy's name and accent,
      `dock_ui_copy_fonts`. Shutdown drops the game's overlays, then Dock UI's, then the SDK's.
- [x] Toasts: controller connected / disconnected with its name, the display switched to 120 Hz
      (or couldn't be), settings that couldn't be saved, screenshots (F12, new: Pictures\NHL
      Legacy, the overlays included). Held until the game's first frame (its first VdSwap), off
      in autoplay runs unless `--nhllegacy.test_toasts`. Closing the menu with changes waiting
      for a restart says so in a toast too.
- [x] Achievements on F7 and F1 > Achievements: list and unlocks from the title, XDBF icons,
      unlock toasts, controller (LB/RB, stick, D-pad, B), XN_SYS_UI while open, the list and
      icons written to `<user_root>/achievements/454109EC.list.json` and `icons/`.
- [x] Key rows in F1 > Keys: the menus' keys (F1, F7, F9, F12) and every keyboard-as-controller
      button; Enter / A listens, Esc / B cancels, Delete unbinds, a taken key moves. The F4 hint
      is gone and the SDK's settings overlay is unbound by default (`ui.bind.settings`).
      Controller buttons can't be remapped: SDK 0.13 has no setting for it (an SDK patch, After
      1.0).
- [x] Overlays as Dock cards: the performance overlay already was (`dock::DebugWindow`); the
      splash fades on Dock UI's curves.
- [x] Launcher accent: `dock::SetTheme` reads `dock-theme.ini` (`LauncherAccent`) by default.
- [x] Frosted: the panel lays the backdrop blur under itself while it draws, so it costs nothing
      hidden (the dialog is removed after its fade); toasts are the same cards as before.
- [x] A person with a pad: TEST ME 7-9 in `scripts/package/README-TESTERS.txt`. Done 2026-12-19
      by the user with a DualSense and an Xbox pad: F7 and L3+R3 open and close achievements
      (Circle froze it on close at first: SDK patch 0030, LOG 2026-12-19), the Keys tab rebinds
      and restores defaults, the disconnect/connect toasts name each pad, F12 saves a
      screenshot, and the 120 Hz toast shows with G-Sync off.
- [x] The F1 menu on `dock::rex13::InstallSettingsMenu` (2026-12-19): `nhllegacy_menu.cpp` keeps
      only NHL Legacy's rows and words; Dock UI's menu (branch `claude/rex13-menu-port`) took
      what the game's copy had grown. Every tab walked against the old menu
      (`scripts/routes/menu-tabs.txt`): the same rows in the same order, plus Saves.
- What the M6 launcher needs from this: read `<user_root>/achievements/454109EC.list.json`,
  `icons/<image id>.png` and the SDK's `454109EC.toml` unlocks (`Dock.Wpf`'s `AchievementStore`
  does, given that folder: `%APPDATA%\NHLLegacyRecomp\achievements`, or the portable folder),
  and write `dock-theme.ini` next to the exe for the accent.

- **ReX layer on SDK 0.13.** `dock::App`, toasts and the achievements panel were written for
  the older SDK's `rex::ReXApp`. Port them to 0.13's `rex::app::TitleApp` (its hooks, overlay
  and drawer API, the pixel-sized ImGui the settings sheet already handles) inside dock-ui,
  keeping the old SDK building. Update dock-ui's back-port table when it's done.
  - Start from dock-ui's branch `claude/youthful-curie-36utn6` (commit `ce82d5e`, 2026-12-13,
    not in dock-ui's `main`): prompts that follow the pad pressed last, done in the library.
    It has `dock_input.h` (`dock::App` learns each pad's name and USB ids from SDL's GUID),
    `ReportPadStyle`, a throttled pad watcher (`SetPadWatcher` / `PollPads`) and an SDK 0.13
    version, `dock::rex13::WatchPads`, on `GetPadInfo`. The game does this itself today
    (`PollPads` and `dock::SetPadStyle` in `src/nhllegacy_menu.cpp`); once the branch is in
    dock-ui, the game should use it instead. Merge or rebase it onto dock-ui's `main`
    (`06f6ef3` onward came after it), don't rewrite it.
- **The game on `dock::App`.** `NhllegacyApp` derives from it, with NHL Legacy's name and
  accent. Link `dock_ui_rex`, add `dock_ui_copy_fonts`. The game's own setup moves into overrides
  that call `dock::App`'s version first. Shutdown closes the panel before the SDK's drawers go.
- **Toasts for everything the PC version says.** One voice for messages that are now log lines
  or nothing at all, through `dock::ShowNotice`:
  - controller connected or disconnected, with its name;
  - the display switched to 120 Hz for even pacing (`refresh_rate=auto`), and switched back;
  - a setting that couldn't be saved, and changes waiting for a restart;
  - screenshots saved, and where.

  They're held until the first frame and kept quiet in autoplay runs, so smoke shots and window
  captures don't change.
- **Achievements on Dock UI.** This replaces the SDK's own achievements screen for the Comfort
  item above:
  - the list from the XEX (`rexglue init achievements`);
  - unlock toasts;
  - the panel on F7 and as a row in the settings sheet, with full controller support and
    `XN_SYS_UI` while it's open, so the game ignores the pad;
  - the list and icons written where the M6 launcher's achievements page reads them.
- **Key rebinding rows in the sheet.** "Press a key to bind" rows for keyboard and pad, built in
  dock-ui's core (it's on dock-ui's roadmap), so the F4 hint and the SDK's overlay can go.
- **The game's own overlays as Dock cards.**
  - The frame counter, and the performance overlay (fps, frame-time graph, GPU time; carried
    from M3, see the M4 status), drawn with `DrawCard` and `DrawLabel`.
  - The boot splash keeps its own full-screen image, but uses Dock UI's easing for its fades.
- **Same accent as the launcher.** The game reads `dock-theme.ini` (`dock::LauncherAccent`), so
  the M6 launcher, built on `Dock.Wpf`, and the game match.
- **The launcher comes with this work** (decided 2026-12-15): M6's launcher, below, is built
  together with the rest of Dock UI. When it builds the game from the player's disc it also builds
  the new logo's art (see M6).
- **Frosted everywhere.** Toasts and the panel pick up the backdrop blur we already ship (SDK
  patch 0001). Check that they cost nothing while hidden, and stay readable on the bright ice.
- **Done when:**
  - the game runs on `dock::App` with toasts, achievements and rebinding rows;
  - every PC-added screen is Dock UI;
  - dock-ui's table lists NHL Legacy as "Done" for in-game;
  - a person with a pad has used the sheet, the panel and rebinding;
  - the smoke tests still pass.

**Platforms**
- Windows 10/11 (D3D12).
- **Done when:** each feature has a setting, it survives a restart, and it's checked on an
  NVIDIA GPU. Restart checked 2026-12-19 (LOG "M4 close-out checks"): 22 settings changed in
  F1's Display, Graphics, Performance, Audio and Controls tabs on a fresh config file came back
  the same after a restart, in the file and in the menu. There are no AMD or Intel testers (2026-12-15): bugs on those GPUs are fixed after
  1.0, as players report them.

## M5: Content and mods (2 weeks), done 2026-12-20

**Closed 2026-12-20:** its done-when met on a fresh install (below), every item done or moved.
First sight at a match's opening, optional, went to After 1.0.

- [x] **2026-27 rosters:** current teams and players, as a roster file the game loads, built by a
  repeatable script (data from public sources, no EA assets redistributed). Done 2026-12-20
  ([rosters/README.md](rosters/README.md), `scripts/roster/`): `fetch_facts.py` reads the NHL's
  public API into `rosters/2026-27/facts.json` (800 players, facts only); `build.py` writes a
  ROSTER save on the player's PC from their own disc's database. Ratings are ours
  (`ratings.py`: production scaled from every league, ice time, size, penalties, age; goalies by
  save percentage and starts), and the overall the game works out lands within about 2 of ours
  (a few goalies up to 5). The 272 players the game already had keep their face, name call and
  photo; the 528 new ones take the rows of 2015 players no longer in use, with a generic face. 30
  teams of 22-23 with lines, power play, penalty kill, overtime and shootout; the clubs' own
  captains and alternates (`rosters/2026-27/letters.json`, since 2026-12-20: one C and two A's a
  club as the game's data has, the most NHL games filling a missing captain). Utah plays in Arizona's slot as Utah Mammoth (decision 3, decided
  2026-12-20: team names ship, logos are only ever built on the player's PC), with the Coyotes'
  logo, jerseys, arena and name call until M10; the name is in the save and in a mod of the
  player's own language files (`NHL 2026-27`, all 8 languages), both built on their PC. Left for later: Seattle and Vegas players are
  free agents until M9; dates are moved back 11 years until M8 moves the calendar (ages and
  contracts work, birth years show 11 years early); contracts are a placeholder under the 2015
  cap (decision 2). Checked in game: Team Rosters, a match.
- [x] **Roster loader:** pick a roster file from the menu; community rosters are a drop-in file.
  Done 2026-12-20: the game's own CUSTOMIZE > Save/Load/Delete > Load > Rosters is the loader. It
  lists every ROSTER save by name (ours shows as "NHL 2026-27" beside the game's own), and loading
  one switches the rosters (checked both ways, `scripts/routes/roster-load.txt`). At start the
  game loads the newest, which `build.py` makes ours. A community roster is a facts file in the
  same format (`build.py --facts FILE --name NAME`). M8's Rosters page is still planned.
- [x] **Mod folder:** files in `mods\` override the game's files without touching the original dump
  (jerseys, arenas, faces, music). A simple load-order list. Done 2026-12-19
  (`src/nhllegacy_mods.cpp`, SDK patch 0029, [docs/MODDING.md](docs/MODDING.md)): whole files,
  archive entries and entries of archives inside archives, spliced in place at run time, with
  `mods\load-order.txt`. Checked in game with a test pattern at centre ice and in a menu logo.
- [x] Asset tools for modders: unpack/repack the game's archives, convert textures to and from
  PNG, documented formats. Done 2026-12-19 (`scripts/nhl-assets.py`): list and extract the
  archives (the mods folder does the repacking, at run time), `.rx2` and menu pictures to PNG and
  back with new mips, `.rx2` unpack and pack (its own LZX packer), the formats in its docstring.
  Not yet: 8888 textures (jersey name bars) and cube maps; RefPack members are stored, not packed.
- [x] **Ready for the post-1.0 importers** ([docs/POST-1.0-PLAN.md](docs/POST-1.0-PLAN.md)): the
  roster save writer is a reusable library, every player row keeps a stable id (NHL API id, plus
  the EA id where known), and `mods\imported\` has its own load-order slot, tested with thousands
  of files. Done 2026-12-20: `scripts/roster/rostersave.py` is the library, and each build writes
  `<saves>\rosters\<save>.ids.json` (NHL API id, game row, EA id for the 272 players the game
  already had). `mods\imported` and `mods\my` load after every listed mod, in that order
  (`docs/MODDING.md`); a mod's file is opened only while it's read, so no count of files runs out
  of the C runtime's 512 streams. Tested with 8,983 files (faces, kits, 3,025 portraits, 1,908
  logo files, the 6 MB stadium files; 1.1 GB): no read errors, none read during live play, and
  live play the same as without them over three runs against two (no frame over 33 ms in any).
  Boot was 1.3 s longer (3.9 s on a cold file cache) while 3,343 nested archives were rebuilt;
  since 2026-12-20 a nested archive is laid out from its table and served as the game reads it
  (82 ms at that scale, the same bytes, none held in memory).
  True 2048² textures need M11's full-resolution path: the game has none, and its memory holds
  the original sizes.
- First sight, once a match (from M4, optional): moved to After 1.0 on 2026-12-20.
- **Done when:** a fresh install can load the 2026-27 roster and a sample jersey mod without
  editing any game file. **Met 2026-12-20** (LOG, "M5 closed: a fresh install"): an empty saves
  folder and mods folder, the game started once (it makes its profile saves), then
  `scripts/roster/build.py` (the roster and the names mod) and `scripts/sample-jersey.py` (Utah's
  red to blue, `docs/MODDING.md`). Through the first-run screens to Play Now: Utah Mammoth as the
  favourite team, its 2026-27 lineup at Starting Lineups, UTA on the score bug, the blue jerseys
  in Select Jerseys and on the ice. The game's own files are read-only throughout.

## M6: Launcher and build kit (about 3 weeks), done 2026-12-20

**Closed 2026-12-20:** its done-when met by a tester's run (below). Every item is done, and
RecompLauncher went to 1.0, after the HUT work.

The full Dock UI, first (the user, 2026-12-20): a launcher that takes the player's disc and builds
the game on their PC, the way the NBA Jam and 3on3 ports do. A release then holds the launcher and
a build kit (our sources and the patched SDK), and no game files or recompiled code. Plan and order:
[docs/1.0-PLAN.md](docs/1.0-PLAN.md).

- [x] **Dock UI on its `main`** (from M4): done 2026-12-20. `claude/rex13-menu-port` merged into
  dock-ui's `main` (`13fe0aa`, with main's pad-watcher, config-file and licence commits) and
  pushed; the game's submodule points at it. The smoke tests pass on it.
- [x] **Launcher** on Dock UI's `Dock.Wpf` (window) and `Dock.Launcher` (the work: the player's copy,
  the Build Tools, the build pipeline, updates, problem reports, RecompLauncher's `--prepare` and
  `--play`). First run: pick the disc image or an extracted folder; `default.xex` is checked
  against the supported release's hash; the Build Tools are installed if missing; the game is
  built from the kit, then Play. Leave room for the later step "Own NHL 24 or NHL 27? Point at
  its folder", which the post-1.0 one-step importer fills in.
  - Done 2026-12-20 (`launcher\`, LOG "The launcher, playing from the disc image"): nbajam's
    window on Dock UI's shared core, with NHL's words, accent, banner and icon (`make-art.py`,
    from the repository's own art). The title bar reads "NHL Ultimate Legacy" (the user).
  - **The game plays from the `.iso` where the player keeps it** (the user, 2026-12-20): nothing
    is unpacked. The build takes `default.xex` out of the image, and the install writes
    `title.game_root` at the top of `nhllegacy.toml`. `mods\` and `boot-art\` sit beside the exe
    when the game root is a disc image (`BesideGameFolder`); a folder root keeps them beside it,
    so a source checkout still uses `game\mods`. A moved or deleted image is caught before Play,
    and picking the same disc again needs no rebuild. In Dock UI: `DiscImageSetting` and
    `InstallExtra` in the profile, and `GameConfig.Set` now adds a key above the first `[table]`
    (at the end it read as the last table's, so the game never saw it). On dock-ui's `main` as
    `b5dd58f`, and the submodule points there.
  - Not exercised here: installing the Build Tools (this PC has them). The done-when's run on a
    clean account covers it.
- [x] **The disc image in C#** (2026-12-20, dock-ui `0d0e073`, on its `main` in `208035d`):
  `XdvdfsImage` in `Dock.Launcher` reads a full dump
  (XGD1/2/3) or a trimmed image, so no extract-xiso. `GameSource` takes a disc image or a folder
  holding one (`GameProfile.OnDisc` asks for the disc first), and the build pipeline unpacks it,
  leaving out the console's `$SystemUpdate` as extract-xiso does. 19 new tests on small disc
  images of their own, damaged ones included. On the user's disc: the partition at `0x2080000`,
  `default.xex` the known version, the same 20 game files as `game\extracted` with the same
  SHA-256s, unpacked in 2.8 s (6.3 GB).
  - **No unpack after all** (the launcher item): the game plays from the image where the player
    keeps it, with `mods\` and `boot-art\` beside the exe.
- [x] **Dock UI's launcher core onto its `main`** (2026-12-20): the core (`d5e3b24`) and the disc
  reader (`0d0e073`) merged in dock-ui `208035d` and pushed; its CI builds the core and runs its 45
  tests. The game's submodule is on `208035d` (no C++ change from `13fe0aa`), and Dock UI's sync
  hook moved the nbajam and 3on3NHL checkouts there too.
- [x] **Build kit and release script:** `scripts/make-release.ps1` assembles the launcher, the kit
  (this repo's sources, the patched SDK 0.13, Dock UI), the README and the licences, and refuses
  game files, recompiled code and translated shaders (as NBA Jam's `make_release.ps1` does).
  - Dry run 2026-12-20 (LOG, "The build kit, built the way the launcher builds it"): the kit is
    48 MB (109 source files and the SDK's Release files). `scripts/kit-build.ps1` follows the
    launcher core's steps on it: 90 s from kit to game on this PC (prepare 2 s, recompile 19 s,
    compile 70 s with 16 jobs), a 687 MB work folder.
  - With the launcher, 2026-12-20: the release is 117 MB (the launcher stamped with this
    repository for updates and bug reports). Its launcher builds the game from the disc image in
    95 s here, and the folder is 235 MB afterwards, the disc image apart.
  - The launcher core installs the exe and DLLs; NHL's profile (`InstallExtra`) adds Dock UI's
    fonts and `nhllegacy-import.exe`. Check the Visual C++ runtime on a clean account (the
    testers' package carries it app-local): part of the done-when's run.
- [x] **The shader cache, built on the player's PC:** done 2026-12-20 (`039c018`, LOG "The
  shader cache, built from the player's disc"). The game builds the `.xsh` from the player's
  disc as it starts: 863 of this PC's 866 shaders are in `boot.big` (its `.fxo` effect files) and
  3 in the game's image. The exe carries a 113 KB list (`assets/shaders`): where each shader is,
  its hash and the D3D binding's changes to the vertex shaders, plus 571 pipeline descriptions
  and 38 render target pipelines. No microcode of the game's. From an empty cache, a first match
  makes no pipeline after boot, against 237 without it, at 1x/60 and 3x/144 and from the
  launcher-built release on the `.iso`. The rebuilt `.xsh` is byte for byte this PC's.
  `scripts/shader-list.ps1` refreshes the list.
  - Open: the descriptions are for the default `rtv` path; `rov` and Vulkan get the shaders but
    still make their pipelines as the game draws.
- [x] **The new logo's art inside the game:** done 2026-12-20 (LOG "The logo art, built by the
  game from the player's disc"). `nhllegacy.exe` builds it into `boot-art` when it's missing, in
  C++, with no Python or ffmpeg. The art is the logo where it sits on the game's own art (the
  intro, the game manual, HUT, the world map): it holds the game's pixels, so no release carries
  it. What ships is numbers (where each picture is, its hash, the old logo's fitted place, the
  intro's per-frame values) and the user's logo as layers (`scripts/art-recipe.py`).
  - **On the PC:** DXT decode and our own encoder, the Xenos tiling, and ports of Pillow's
    compositing and blur and OpenCV's warp, dilate and Telea inpainting. It takes 1.6 s at
    launch.
  - **The intro's model** is made from the game's own VP6 frames the first time the intro plays;
    that first intro keeps the old logo.
  - **Checked:** the 11 pictures are byte for byte the Python builder's before encoding, and our
    DXT5 is closer to them than Pillow's. The intro's model is Python's to within 1 level, and the
    same at 60 and 144 fps.
- [x] **The PlayStation and Switch prompts inside the game:** done 2026-12-20 (LOG "The
  PlayStation and Switch prompts, built by the game"). `nhllegacy.exe` builds
  `prompts-playstation.bin` and `prompts-switch.bin` into `boot-art` when they're missing, in C++,
  in 1.7 s after the logo art. They're the game's own pictures with the buttons drawn again (the
  help bar's buttons, the title's PRESS START, the pads, the practice rink's stick labels, the
  Game Manual's controls pages), so no release carries them. What ships is numbers
  (`scripts/prompt-recipe.py`): where each picture is on the disc and its hash, and the Game
  Manual's 526 icons as `manual_prompts.py` finds them.
  - **Checked:** all 246 pictures are byte for byte the Python builder's before encoding. The
    files have Python's entries, order, sizes, hashes and headers, and our DXT is closer to the
    pictures than Pillow's on every entry. In the game the title, the help bar and the Game
    Manual look the same as with Python's files, apart from the encoders' small differences on the
    icons. A release's kit build (0.6.0) builds the same files, byte for byte, into an empty folder.
  - `setup.ps1` needs no Python or ffmpeg now (`57d1d83`).
- [x] **Launcher pages:** done 2026-12-20 (LOG "The launcher's settings and mods pages"). The
  ready screen opens Settings, Mods and Achievements; a problem report and updates from GitHub
  releases were in already.
  - **Settings** on glass cards: the game's own F1 rows that matter before it starts (display,
    graphics, performance, audio, controls), in the menu's words and choices, written to
    `nhllegacy.toml` as soon as they change. A key the file leaves out shows the game's default.
  - **Mods:** the mods folder in load order, each mod on or off and moved up or down, `imported`
    and `my` in their fixed places, and a switch for all of them. `load-order.txt` is read and
    written the way the game reads it; the player's notes in it stay.
  - **Found on the way, fixed in Dock UI's launcher core** (`launcher-toml-tables`): the game
    saves its settings as tables, so `title.game_root` came back as `game_root` under
    `[title]`. After any change in the game's own menu the launcher lost the disc image, and a
    rebuild or update wrote the key again above `[title]`, which the game's TOML reader refuses
    (the game then starts with no settings at all). `GameConfig` now reads and writes by table.
- [x] **Crash handler:** done 2026-12-20 (`3f593b6`). A crash leaves `nhllegacy_crash_<date>.dmp`
  next to the log in use (`logs\` beside the exe, as the launcher expects), about 1 MB, written
  in 66-187 ms, after the SDK's report and backtrace in the log; then one box says where both
  files are and to send them with the launcher's "Report a problem", or Share Logs. No box in
  autoplay runs, without a window or with `crash_box=false`; the dump is written either way.
  Share Logs packs the newest dump. Open: a player's dump needs their own build's PDB (LOG.md).
- **RecompLauncher:** moved to 1.0 by the user on 2026-12-20, after the HUT work.
- [x] **Done when:** on a Windows account with no developer tools, the launcher takes the disc image,
  installs the Build Tools, builds the game and plays a match; settings, mods, achievements and a
  problem report are reachable from it; and the release holds no game files or recompiled code.
  Met 2026-12-20 (LOG "M6 closed"):
  - **The tester's run:** the tester's copy of the release (`make-release.ps1 -Testers`, 0.6.0 at
    `9abaf84`) took the disc on the tester's PC, built the game, and played two full matches.
  - **Checked here before it went out:** the pages are reachable from the launcher, and the zip
    holds only the launcher, the build kit, the READMEs and the licences.
  - **Not reported yet:** whether that PC already had the Build Tools, and the stage times
    (README-TESTERS.txt's table).

## M7: Hockey Ultimate Team (4-6 weeks)

Moved into 1.0 by the user on 2026-12-20, after the launcher. (M7 was Linux and the Steam Deck
until that day; they're M14 now.) HUT's state (cards, coins, squads, packs) lived on EA's Blaze
server, so playing it needs a local server that answers it, with the progress kept in a file in
the user folder. The spike (2026-12-14, Go; [docs/HUT-SPIKE.md](docs/HUT-SPIKE.md)) built on the
NBA Jam port's Blaze work. How to get it done, in waves of tasks for subagents (2026-12-20):
[docs/M7-PLAN.md](docs/M7-PLAN.md).

- [x] Xbox LIVE sign-in faked with the profile's own XUID (`--nhllegacy.hut` now), EA's
      redirector and the Blaze 3.19 login on `server/nhl_server.py`.
- [x] The OSDK setup the menus need (settings groups, a main-menu message, the roster and
      tuner versions): no crash, and picking HUT shows "Loading Hockey Ultimate Team…".
- [x] Every Blaze message layout (`tools/blaze_tdf.py`, 161 of them HUT's) and most HUT
      command numbers (`tools/blaze_commands.py`; HUT is component 0x864).
- [x] First, HUT's own switches (2026-12-20, [docs/DEV-TOOLS-PLAN.md](docs/DEV-TOOLS-PLAN.md)
      step 2, [docs/LOG.md](docs/LOG.md)): with `gHutDemoMode` HUT opens with no server and no
      sign-in and sends no HUT request, but the demo's card tables are empty in the retail
      game, it saves nothing, and the first pack stalls on a loading screen. `gHutArcadeMode`
      only sets `CLNT`=1 in five requests. No item below shrinks; the last one gains an
      option (answer HUT inside the game through demo mode's 34 local paths).
- [x] What HUT needs, read from the game (2026-12-20/21, M7-PLAN wave 1, notes in
      `docs/hut/`):
      - a card is a roster player (`DBID` = his `game_id`), and the match plays his roster
        ratings;
      - 93 HUT commands, of which the game sends 75 and the done-when needs 22;
      - the roster can be read from the loaded database in memory;
      - the in-game server is designed;
      - a tour of every HUT screen. HUT ONLINE SEASONS crashes on empty replies, so
        components we don't serve get Blaze errors.
- [x] One HUT match played from a hand-made deck on the dev server (`server/hut.py`), the go/no-go
      before the content: Go, 2026-12-21, 150 coins paid and kept after a restart
      (docs/hut/slice.md).
- [x] HUT's replies (`src/hut/`): login, squads, card search, packs, the store, match rewards, cups,
      the collection, and an auction house with simulated buyers and sellers (off switch: the user,
      2026-12-21). Friends and head-to-head are empty.
- [x] Progress saved in `hut` in the saves folder, one game at a time, damaged files set aside and
      never deleted (docs/hut/notes-save.md).
- [x] The content the server held: cards, packs, odds, prices and rewards built from the loaded
      roster and the recipe files in `assets/hut/recipe` (docs/hut/notes-store.md).
- [x] The roster and tuner checks report "current" with HUT on, so edited rosters don't bring back
      the update prompt.
- [x] Started from the game for the player (no separate server to run), with the spike's
      diagnostic hooks removed. Decided 2026-12-20 (the user): a server inside the game, in
      C++, listening on loopback (the game's own connects already reach Winsock through the
      SDK). Set aside: answering through demo mode's local paths, since about 46 of HUT's
      request functions still go to the network there and its first pack stalls.
- **Done when:** a player opens HUT, plays a match, gets the reward, and finds their cards and coins
  still there after a restart, with no separate server to run.

  Met 2026-12-22 (LOG "M7 closed"), on a release kit's own build: a new player on the disc's roster at
  60 fps, and one on the 2026-27 roster at 120 fps.
  - **Not seen in the game:** a won cup (a won match was, 2026-12-22), a second cup round, a bid, a listing
    that sells. Host tests cover those replies.
  - **Decided 2026-12-22 (the user):** HUT is on by default from 0.7.0. The prices and payouts stay as
    they are until testers have played with them.

## Track: EA's dev tools in testing (planned 2026-12-20)

The retail executable still holds EA's dev tools: about 12,000 tweak settings registered at
boot, a front-end bypass, input record and replay, and debug screens. The plan, its order and
the testing routine they feed: [docs/DEV-TOOLS-PLAN.md](docs/DEV-TOOLS-PLAN.md). Developer use
only; every switch is off by default.

- [x] Setting the game's settings by name (`--nhllegacy.tweaks`) and a local dump of all of
      them (`--nhllegacy.tweak_dump`), from hooks on the registration functions. Done
      2026-12-20 (`src/nhllegacy_tweaks.cpp`): 12,397 settings; bool, int and float can be
      set, checked again at 30 s and 120 s; `sShowFramerate=1` shows the game's own frame-time
      readout.
- [x] The menu bypass (`--nhllegacy.fe_bypass`): live play with no menu presses, for a
      `match-direct` smoke test and benches that start at live play. Done 2026-12-20
      (`src/nhllegacy_bypass.cpp`): EA's bypass script presses Start and A at the title and
      starts a match 6 s after Press Start, with any two teams; `match-direct` (Montreal at the
      Rangers, about 3.5 minutes) and `bench-match-direct.txt` use it. Practice and the
      tutorial forms are untried.
- [ ] Input record and replay: a recorded match replayed to a tick, checked for repeatability
      at 60 and 120 fps; if it holds, A/B runs replay instead of timed routes.
- [ ] The debug menu opened, if steps above need it (timeboxed, optional).

## 1.0: Release (about 1 week)

After M6 and M7. The repo was to go public here (the user, 2026-12-20). It went public early, on
2026-12-21, so the tester's launcher can update from GitHub Releases. v0.6.1 is the first release.

- [x] **RecompLauncher** (from M6; moved after the HUT work by the user on 2026-12-20):
  `recomplauncher.json` (the disc as the input, its hash) with the launcher's `--prepare` and
  `--play`. Done 2026-12-23, not yet tried in RecompLauncher itself.
- [x] **Docs:** install guide (the launcher's steps), FAQ, known issues, build-from-source and
  contributing guides. Done 2026-12-23 (`docs/INSTALL.md`, `CONTRIBUTING.md`).
- [x] **Issue templates** that ask for the problem report, the GPU, driver and render path. Done
  2026-12-23.
- **A Switch Pro pad** (from M4): the menu reading it and the Switch prompts (built and walked
  with Switch forced, `docs/BUTTON-PROMPTS.md`), checked by a tester who has one. Without one
  they ship marked untested; doesn't hold up 1.0.
- **The VRR probe on testers' displays** (from M4): on the user's G-Sync display it missed VRR on
  1 launch in 5 (90% of frames on the fixed refreshes over 12.6 s) and ran the display at 120 Hz
  for that session (ROADMAP M4 latency, LOG 2026-12-20). Check the probe's line in G-Sync and
  FreeSync testers' logs; if a miss shows up again, look at why before 1.0.
- **Save import on a real console save** (moved from M4 on 2026-12-19): a save and a gamer
  profile packaged by an Xbox 360, not built here. Checks the console's signature and whether
  the game accepts saves made under another profile's XUID. From the user or a tester; until
  then the importer is tested on packages built from this PC's saves (50 checks).
- **Public:** the licence settled (it stays MIT, the user, 2026-12-22), the repo made public (done
  2026-12-21, early), 1.0 published from the release script's draft. The checks in the "Checks before 1.0"
  track run before it: the texture race is closed in SDK 0.13, equipment colours in the editors and
  leaving the game were checked 2026-12-23, and a pad's unplug and replug is left for the dry run.
- **The test:** a dry run on a second Windows account on this PC, timed from the release page, then
  a tester who hasn't seen the project.
- **Done when:** someone who hasn't seen the project installs it from the release page and plays
  a match, in under 10 minutes of their own time besides the one-time build. That build took
  90 s on this PC's 16 threads (2026-12-20, `scripts/kit-build.ps1`), so a few minutes on a
  player's, plus the Build Tools download the first time.

## After 1.0

The main plan after release is a modern league: 2026/27 season, 32 NHL and AHL clubs, current look, an editor
(M8–M12 in [docs/POST-1.0-PLAN.md](docs/POST-1.0-PLAN.md), from a study of nhl-legacy-remaster). Also:

- **Commentary choice (M13, added 2026-12-20):** pick the booth in the audio settings, Legacy's own
  (Emrick, Olczyk and Ferraro) or NHL 27's (Buccigross and Pang). NHL 27's lines are given Legacy's
  own line ids and rebuilt into Legacy's banks on the player's PC, from their own NHL 27, so the
  game's commentary code runs unchanged. After M11's Frostbite reader; the Legacy-side spike can
  come first. Plan, risks and the go test: M13 in [docs/POST-1.0-PLAN.md](docs/POST-1.0-PLAN.md).
- **More from NHL 24 and 27 (added 2026-12-20):** found by listing both games' asset names
  against Legacy's files. Added to M10 and M11 in [docs/POST-1.0-PLAN.md](docs/POST-1.0-PLAN.md):
  - a PA announcer who says today's players' names (NHL 24's, swapped whole);
  - goal songs, horns and chants for all 32 clubs, not just the new three;
  - goalie pads, blockers, gloves and helmets;
  - kits for the AHL, CHL and European clubs;
  - rafter banners drawn from public facts;
  - your own goal songs through Legacy's own My Media screen;
  - goal celebrations from NHL 24, behind a two-week spike. Both games use EA's ANT animation
    format. Gameplay animations, cutscenes, AI and the broadcast overlay stay out, for the
    reasons in the plan.
- Above 120, or interpolated in-between frames for live play (120 itself runs natively since
  2026-12-13).
- HD texture packs (higher-resolution ice, boards, crowds, jerseys).
- Widescreen-native replays and camera options (free camera for screenshots).
- Controller button remapping (from M4): F1 > Keys rebinds the keyboard, but SDK 0.13 has no
  setting for pad buttons, so it needs an SDK patch.
- **The loading-screen cancel on a console** (moved from M4 on 2026-12-19): whether the console
  cancels the same loading-screen requests that `load_poll_fix` turns into a failure (LOG, "A
  crash: A on the loading screen"), or it's a recomp timing difference. The fix holds (8 of 8).
  Needs a Canary run of the same presses, with the screen: a Canary profile created once in its
  own UI first, and the route's MTL at NYR found again on the day (the team picks follow the
  day's featured match).
- **First sight, once a match** (from M4, then M5 on 2026-12-20): the match opening (lineups to
  the opening faceoff) and its first stoppage each have one or two frames of 40-60 ms: render
  targets, texture creation and upload, new upload pages (LOG, 2026-12-17, "what the late frames
  at camera cuts are"). Making upload pages ahead costs about 60 MB and leaves 40+ ms, so it would
  take preparing that scene's textures and render targets during the loading screen.
- Online play between PC players, if a practical route exists. HUT's local server (M7) is the
  base: the same sign-in and Blaze login, pointed at a shared server instead.

## M14: Linux and Steam Deck (on hold until further notice)

**On hold since 2026-12-20 (the user):** this was M7, and it waited on test hardware. It's now
M14 and stays on hold until the user picks it up again; nothing in 1.0 or M8-M13 waits on it.
It holds what moved here from M1, M2 and M4 (2026-12-10 and 2026-12-19).

- **Vulkan `fbo` ice:** the ice draws flat white, with no reflections or player shadows (fine on
  `rtv`). It comes and goes (fine in live play, white after a stoppage in one run), and
  background runs show it, so it can be worked on in Windows without the screen.
- Native Linux (Vulkan) build, and release builds for Linux from CI.
- Steam Deck: a Deck preset (800p, 40/45 Hz cap, controller prompts, suspend and resume), the
  Deck's 16:10 screen, and its controls as a gamepad.
- **Vulkan parity for M4's Direct3D 12-only patches** (moved from M4 on 2026-12-19): the
  ultrawide HUD squeeze (SDK patch 0027, so the front end, HUD and pause menu stay 16:9 in the
  centre) and Sharpening and upscaling, FSR 1 / CAS (patch 0025).
- **Dock UI on Linux:** the backdrop blur in the Vulkan presenter (SDK patch 0001 is D3D12
  only, so the glass draws unfrosted there), and the `dock-fonts` folder (Inter) shipped with
  the Linux build, since Segoe UI isn't there.
- **Done when:** a match plays correctly on Vulkan `fbo`, and on a Linux PC and a Steam Deck.

## Risks

| Risk | What we do |
|---|---|
| The tiled 2×MSAA scene can't be made right on the host render-target path | Fall back to the exact path where needed (per draw or per scene) and spend the effort on making it faster; decide at the end of M0/M1, not later |
| SDK 0.13's breaking changes, or a later SDK release, break the build | Pin the SDK version per release; update on purpose, with the smoke tests |
| VP6 bug is deep in the recompiler | Build a small test case, report it to ReXGlue, carry a local patch until it's fixed upstream |
| Steam Deck/Linux GPU drivers lack a feature we rely on | Keep the Vulkan host path free of optional extensions; test on the Deck in M14 (on hold) |
| Legal: game assets and EA trademarks | Never ship game files or code recompiled from them: players supply their own dump and the launcher builds the game on their PC; rosters as data built from public facts |
| HUT's content (the card catalog, packs, rewards) was EA's server's, not on the disc | Build it from the rosters as data; keep the server's answers small and checked against the game's message layouts (M7) |

## Rough timeline

About 19–26 weeks of part-time work from the spike to 1.0 by the plan (spike done 2026-12-05), with HUT
(M7) in 1.0 since 2026-12-20; the work so far has gone several times faster than the plan, and
the live roadmap's forecast scales by that. M3 (smooth) could start alongside M2 once M1 was in. Linux and the Steam Deck (M14, once M7) are on hold until further notice.
