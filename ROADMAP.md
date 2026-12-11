# Roadmap

The aim is the best way to play NHL Legacy on PC: it should run smoothly on ordinary hardware,
draw every frame correctly, and come with the settings PC players expect. Each milestone ends
with a build someone else can use, and has a test that decides whether it's done.

## What "better" means

The current port ([puckhead73/nhl-legacy-recomp](https://github.com/puckhead73/nhl-legacy-recomp),
v0.6, inactive since July 2026) proved the game can be recompiled. Its open issues show what
players are missing, and that's the bar we set:

| Problem in the existing port | Our answer | Milestone |
|---|---|---|
| The scene only draws correctly on the slow, exact render path (FSI); fast paths show a black rink | The fast host render-target path (D3D12 `rtv`) is the default and is correct; the exact path stays as a fallback (Vulkan `fbo`: M7) | M1 |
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
- [x] Equipment colours: GPU readback (`readback_resolve=full`), on by default.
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
  reflections or player shadows. M1's done-when is `rtv` only. (Moved to M7 on 2026-12-10.)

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

**Status** (started 2026-12-05 on branch `m2-correct`; details in [docs/LOG.md](docs/LOG.md)):
- [x] VP6 video (2026-12-10): all 49 movies, and the alpha planes of the 39 that have them,
      match ffmpeg frame by frame. `--nhllegacy.vp6_dump_dir` dumps every frame the game decodes
      (players A and C), `scripts/vp6-check.py` compares them block by block, and the movies the
      offline game never reaches (attract, New Features, sizzle, rivalry, scenario demo) play in
      place of the boot logo (`scripts/vp6-replace.ps1`). Within 5 of ffmpeg everywhere, except
      the float IDCT's drift in one chroma block of the attract video (max 10, explained in the
      log). The third decoder (player B) never opens offline.
- [ ] Loading-screen crash (found 2026-12-10): A on the Play Now loading screen, MTL at NYR, read
      a null result from a request that finished with none. `--nhllegacy.load_poll_fix` (on)
      reports it as failed, which the game already handles: 8 of 8 runs clean. Left: compare
      with the console in Canary.
- [x] Fonts: 50 cold launches, 50 clean (2026-12-07). `scripts/matrix/fonts.psd1` boots to the
      PLAY menu 50 times (`run-matrix.ps1 -Background`, about 90 minutes) and
      `scripts/font-check.py` compares each launch's five text screens with the others. No
      garbage glyph on any screen: the existing port's glyph race doesn't show on SDK 0.13, like
      its VP6 corruption.
- [ ] Audio.
- [ ] All offline modes (started 2026-12-10): every menu mapped; every online item shows a clear
      sign-in message and returns to the main menu (no hang). `scripts/modes.ps1` runs one
      route per mode in the background: Play Now, NHL 94, Battle for the Cup and Winter Classic
      reach live play; the other seven get through their setup and their routes are being
      finished. Found: Winter Classic sometimes stops on the game's own out-of-memory break
      (its 232 MB video heap full while the match loads), likely the same shortage as the
      loading-screen crash below.
- [x] Test suite (2026-12-08): `scripts/smoke.ps1` runs two background tests, about 7 minutes,
      with the PC in use: boot to the PLAY menu (five screens compared block by block) and Play
      Now to live play (lineups and 24 s of play compared loosely, failing on a blank, black or
      frozen picture). Shots are checked against local reference images (`tests/reference/`,
      not in git) by `scripts/shot-check.py`; planted faults (scrambled menu text, a black
      screen, a black rink, a frozen game) all fail. Run it after every build.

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

- Measure the game's real update rate in matches and menus (it may differ between them) and
  present exactly one frame per game frame, at even intervals.
- Frame pacing modes: vsync, VRR (G-Sync/FreeSync) with a frame cap just under the refresh rate,
  and an uncapped mode for benchmarking.
- **Shader stutter:** asynchronous shader compilation plus a persistent pipeline cache, and an
  optional pre-warm on first launch so the first match doesn't hitch.
- Lower input latency: present as soon as a frame is ready, with no extra queued frames.
- An on-screen performance overlay (fps, frame time graph, GPU time) behind a hotkey.
- **Done when:** in a 10-minute match on a mid-range GPU (RTX 3060 / RX 6600 class) with vsync,
  under 1% of frames take more than 1.5× the median, the presented frame rate equals the game's
  frame rate, and PresentMon agrees with the in-game counter.

## M4: PC features (3–4 weeks)

Everything in one in-game settings menu (gamepad and mouse friendly), plus a config file and
command-line overrides for power users. SDK 0.13 gives us a head start: it already has a settings
overlay, an achievements screen, keyboard/mouse mode with key rebinding (`hid.*`) and
monitor/fullscreen/resolution settings (`ui.*`). Our work is to make these complete for this game
and pleasant to use, not to build them from nothing.

**Display**
- Any resolution, including 1440p, 4K and above, with a separate internal render scale
  (0.5×–4×) for performance or supersampling.
- Ultrawide (21:9, 32:9) and 16:10: the camera widened properly, the HUD and menus kept at 16:9
  in the centre, no stretching.
- Windowed, borderless and exclusive fullscreen; monitor selection; remembers the window size.
- Anti-aliasing: the game's own MSAA raised to 4×/8× where the host path allows, plus a
  post-process option (FXAA/SMAA) for paths without MSAA.
- Anisotropic filtering up to 16×, and a sharpening option (FSR 1 / CAS) for upscaled output.
- HDR output (stretch goal).

**Input**
- XInput and SDL gamepads: Xbox, PlayStation (with PlayStation button prompts), Switch Pro.
  Hot-plug, rumble, every local player slot the game supports.
- Keyboard and mouse that's really playable, with sensible defaults.
- Full rebinding for every device, with per-player profiles and dead-zone settings.

**Audio**
- Master, music, effects and commentary volume, and output device selection.

**Comfort**
- Skip the EA logos and intro movies (optional).
- Fast boot: no unneeded waits at start-up.
- Achievements: the game's achievement list read from the XEX (the SDK has an
  `rexglue init achievements` tool), with unlock pop-ups, a list screen and local tracking.
- Import Xbox 360 saves and profiles from a USB/STFS package.

**Platforms**
- Windows 10/11 (D3D12).
- **Done when:** each feature has a setting, it survives a restart, and it's checked on an
  NVIDIA, an AMD and an Intel GPU.

## M5: Content and mods (2 weeks)

- **2026-27 rosters:** current teams and players, as a roster file the game loads, built by a
  repeatable script (data from public sources, no EA assets redistributed).
- **Roster loader:** pick a roster file from the menu; community rosters are a drop-in file.
- **Mod folder:** files in `mods\` override the game's files without touching the original dump
  (jerseys, arenas, faces, music). A simple load-order list.
- Asset tools for modders: unpack/repack the game's archives, convert textures to and from
  PNG, documented formats.
- **Done when:** a fresh install can load the 2026-27 roster and a sample jersey mod without
  editing any game file.

## M6: Release 1.0 (1–2 weeks)

- **Launcher:** first-run setup asks for the disc image or extracted folder, checks it's the
  supported release (hash of `default.xex`), unpacks it, then starts the game. Settings and mods
  are reachable from the launcher too.
- **RecompLauncher:** an in-folder build that RecompLauncher can install and update.
- Release builds for Windows from CI (GitHub Actions), with symbols kept for crash reports.
- Crash handler: writes a minidump and log, and tells the player where to send them.
- Docs: install guide, FAQ, known issues, build-from-source guide, contributing guide.
- Issue templates that ask for the log, GPU, driver and render path.
- **Done when:** someone who hasn't seen the project installs it from the release page and plays
  a match in under 10 minutes.

## M7: Linux and Steam Deck (last: needs test hardware)

Moved here from M2 and M4 on 2026-12-10: there's no Linux machine or Steam Deck to test on yet.
Everything Windows-only ships first.

- **Vulkan `fbo` ice:** the ice draws flat white, with no reflections or player shadows (fine on
  `rtv`). It comes and goes (fine in live play, white after a stoppage in one run), and
  background runs show it, so it can be worked on in Windows without the screen.
- Native Linux (Vulkan) build, and release builds for Linux from CI.
- Steam Deck: a Deck preset (800p, 40/45 Hz cap, controller prompts, suspend and resume), the
  Deck's 16:10 screen, and its controls as a gamepad.
- **Done when:** a match plays correctly on Vulkan `fbo`, and on a Linux PC and a Steam Deck.

## After 1.0

- Frame interpolation or a higher-tick update for 120 Hz+ (only if the game logic allows it).
- HD texture packs (higher-resolution ice, boards, crowds, jerseys).
- Widescreen-native replays and camera options (free camera for screenshots).
- Online play between PC players, if a practical route exists.

## Risks

| Risk | What we do |
|---|---|
| The tiled 2×MSAA scene can't be made right on the host render-target path | Fall back to the exact path where needed (per draw or per scene) and spend the effort on making it faster; decide at the end of M0/M1, not later |
| SDK 0.13's breaking changes, or a later SDK release, break the build | Pin the SDK version per release; update on purpose, with the smoke tests |
| VP6 bug is deep in the recompiler | Build a small test case, report it to ReXGlue, carry a local patch until it's fixed upstream |
| Steam Deck/Linux GPU drivers lack a feature we rely on | Keep the Vulkan host path free of optional extensions; test on the Deck in M7 |
| Legal: game assets and EA trademarks | Never ship game files; players supply their own dump; rosters as data built from public facts |

## Rough timeline

About 14–18 weeks of part-time work from the spike to 1.0 (spike done 2026-12-05). M3 (smooth) can start alongside M2
once M1 is in. M7 (Linux and Steam Deck) waits for test hardware.
