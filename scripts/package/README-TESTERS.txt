NHL Legacy Recomp - test build
==============================

A PC port of NHL Legacy Edition (Xbox 360), made by static recompilation. This is a test build:
expect bugs, and please report them (see "Reporting a problem" below).

You need
--------
- Windows 10 or 11, 64-bit, and a graphics card with DirectX 12.
- Your own copy of NHL Legacy Edition for Xbox 360, as a disc image (.iso) or extracted. The game
  is not included and must not be shared.
- An Xbox-style controller is recommended.

Setting up
----------
1. Unpack this folder anywhere you like (it's portable: nothing is installed).
2. Put your disc image (.iso) in this folder, next to nhllegacy.exe.
   Or put your extracted disc (the folder with default.xex) here as a folder named "game".
   Or point nhllegacy.toml at it (open it in Notepad; the notes explain how). Changing a setting
   in the F1 menu rewrites nhllegacy.toml without those notes; your settings stay.
3. Run nhllegacy.exe.

The shaders from our own test runs come with this build (in "cache"), so the first matches no
longer build most of them while you play. Your graphics driver still prepares them once the first
time, so the very first boot and match may stutter briefly.

Settings
--------
Press F1, or hold Back and Start on the controller for a second, for the settings menu. It has a
tab for each group:
- Display: fullscreen or window, which display, window size, black bars or stretched, the
  refresh rate, the frame rate (60 everywhere, or the game's own 30 in cutscenes), movie
  smoothing, and a frame rate counter.
- Graphics: render resolution (720p as on the console, or 1440p/2160p for a sharper picture),
  anti-aliasing (FXAA) and texture filtering.
- Performance (graphics readback, shaders, CPU use), Audio
  (volume, mute), Controls (vibration, stick dead zones, keyboard and mouse) and Diagnostics
  (open the logs folder, share logs).
- Exit: closes the game and goes back to the desktop (press Exit twice).
Up and down pick a setting, left and right change it (D-pad, left stick or arrow keys; with the
mouse, click a value, or its left arrow to go back). LB and RB (Tab on the keyboard) switch tabs.
B, Esc or F1 closes it. Changes are saved as you make them; the ones marked NEXT START (render
resolution, refresh rate) take effect when the game next starts, and the menu offers to restart
the game for you right away (A or Enter: Restart now; B or Esc: Later). "Restore defaults" (Y on the controller) asks for a second press, then
puts every setting in the menu back. The game ignores its input while the menu is open.

The menu is new and uses our new look. Please tell us if anything in it is hard to read, doesn't
respond to your controller, or changes the wrong thing.

F4 opens the full list of every setting, for the curious. F3 shows the frame rate.

If your PC struggles: keep Render resolution at 720p, Anti-aliasing off, and Graphics readback
on Fast. With power to spare: 1440p suits an RTX 3070 or 4070 class card, and 2160p needs an RTX
4080 class one (in our tests 2160p took about twice the graphics work of 720p per frame).

Smoothness
----------
The game now runs at 60 frames a second everywhere: in play, and also in replays, cutscenes and
menus, where the console drops to 30. Those still play at their normal speed, only smoother.
Full-screen movies (the logos at boot, the team logos before a match) were made at 30: they now
play at 60 too, with a new picture made between each two of the movie's own (Display >
Movie smoothing; off plays them at 30, as made). A scene too heavy for your PC to keep at 60
(the penalty-box close-up of two players is the heaviest we know) goes back to a steady 30 until
it ends, which looks smoother than an uneven 40-55. Display > Frame rate has "60 always" to turn
that off, and the game's own 30 everywhere if you prefer it.
A display rate that isn't a multiple of 60 can't show 60 frames evenly:
- In fullscreen (the default), a 144 or 165 Hz display is switched to 120 Hz while the game runs,
  so each frame shows for exactly two refreshes. Your own rate comes back when the game closes.
  The screen may go black for a moment a few seconds after the game starts while it switches.
- With G-Sync or FreeSync there's nothing to set: the game watches its first frames, sees that
  they already reach the screen evenly, and leaves the display alone. The log says which it chose.
- In a window, frames follow your desktop's refresh rate. At 144 Hz that judders unless G-Sync or
  FreeSync is on for windowed games. Fullscreen avoids it.
- F3 shows the frame rate and a frame-time graph.

Everything stays in this folder: saves in "user", logs in "logs", shader caches in "cache".
Delete the folder to remove it all.

What's in this build
--------------------
- Every offline mode reaches a match in our tests: Play Now, NHL 94 Anniversary, Winter
  Classic, NHL Moments Live, Training, Season, Be a GM, Live the Life (including Create Pro),
  Battle for the Cup, Playoff Mode and Tournament Mode.
- Online modes are not supported; they show a sign-in message and go back to the menu.
- 60 frames a second in cutscenes, replays and menus (see Smoothness).
- An Exit tab in the settings menu, to close the game properly.
- Fixed: the last build's speed-up for reading pictures back from the graphics card gave some of
  them the wrong picture: the match intro builds several player textures a frame from one
  picture, and they all got the same stale one. That fits the players drawn black at the start
  of a match and the Winter Classic helmets. Our Winter Classic and intro close-ups now match the
  slow, exact mode; the speed-up stays. Please look at both again.
- In fullscreen at 60 or 120 Hz, the game now keeps its frames in step with your display's
  refreshes, so each frame shows for the same time and controls answer sooner (at 60 Hz here,
  a frame now reaches the screen about 2 ms after it's done instead of up to 37). With G-Sync or
  FreeSync on, the display already follows the game's frames, so this stays out of the way.
- The log now also records the sound (times it ran dry) and the game's disc reads, to track
  down sound glitches like the one reported on the team and jersey screens.

Worth checking for us
---------------------
- A full game, three periods, through the post-game screens and the save.
- Sound: crackle, gaps, or sound out of sync with the picture.
- Create Pro: after "Apply Changes and Continue", where does your new pro show up?
- Anything that looks wrong: missing or flickering graphics, wrong colours, broken text. Helmets,
  gloves and pads in team colours are worth a look, since the speed-up changed how they're made.
- Smoothness: stutter, judder or players jumping around in play. Say whether you were in
  fullscreen or a window, your display's refresh rate, and whether G-Sync/FreeSync is on.
  The log records the frame timing, so Share Logs after a match that felt bad is the best report.

Reporting a problem
-------------------
1. Close the game (or let it crash).
2. Double-click "Share Logs.cmd". It packs the latest logs and a short system summary
   (Windows version, CPU, memory, graphics card and driver, controllers) into a zip in the
   "shared-logs" folder and opens that folder. Your Windows user name and PC name are blanked
   out; saves and game files are never included.
3. Send the zip with a few lines: what you did, what you expected, and what happened.
   A screenshot or a phone video helps a lot.
