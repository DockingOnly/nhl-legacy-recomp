# Patch notes (developer)

What changed in each test build since the first tester report, what was checked and what is
still open. Newest first. The full working notes are in [LOG.md](LOG.md); the tester-facing
version of this file is `scripts/package/PATCH-NOTES.txt`, which ships in each package.

Status words: **verified** = measured or seen working on the RTX 4080 PC; **tester** = can't be
reproduced here, needs a tester to confirm.

## Next test build (not built yet)

### Changed
- **EXIT GAME moved from the pause menu to the main menu** (verified): the in-match pause menu is
  the game's own again (Resume Game ... Game Manual, Exit; Exit quits the match to the main menu
  as on the console). The main menu has EXIT GAME under CUSTOMIZE: an OK / Cancel popup (Cancel
  first) with the same message; Cancel goes back to the menu, OK exits cleanly (code 0).
  `src/nhllegacy_exitmenu.cpp` now patches `mainmenuitems.big` (boot.big) instead of
  `offlinepause.big`; `scripts/exitmenu-check.py` checks the new patch,
  `scripts/routes/exit-game.txt` runs it.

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
