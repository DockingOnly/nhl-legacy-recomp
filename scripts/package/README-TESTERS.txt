NHL Legacy Recomp - test build
==============================

A PC port of NHL Legacy Edition (Xbox 360), made by static recompilation. This is a test build:
expect bugs, and please report them (see "Reporting a problem" below).

TEST ME
-------
For each step, a few words, a screenshot or a clip is plenty. Run Share Logs at the end. Keep
your usual settings unless a step says otherwise. Frame timing goes into the log already
(frame_log = true in nhllegacy.toml): leave it on.

Everyone with G-Sync or FreeSync:
1. Start the game in fullscreen and play a match for 3-4 minutes at 60 (F1 > Display > Frame
   rate), then 3-4 minutes at 120, and 144 if your display goes that high. Your display should
   keep its own refresh rate the whole time (no black flash a few seconds after the start), and
   each change of frame rate should happen once. Close the game and run Share Logs. Say your
   display's model and refresh rate, and whether G-Sync/FreeSync is on for fullscreen only or
   for windows too. The last two builds fixed the game switching these displays to 120 Hz and
   flipping between 60 and 120; no one with such a display has tried the fixes yet.

Everyone with a controller:
2. The settings menu: hold Back and Start (Create and Options on a PlayStation controller) for
   a second to open it, and again to close it. Go through every tab with the D-pad and with the
   left stick, switch tabs with LB and RB (L1 and R1), change a setting and change it back. The
   hints at the bottom should show your controller's buttons. Then use the keyboard or mouse in
   the menu and go back to the controller: the hints should switch each time. Tell us which
   controller you used (Xbox, PlayStation, Switch Pro) and anything that didn't respond.

RTX 4070 at 1440p (165 Hz, G-Sync):
3. Stoppages at 120: the penalty-box close-up after a fight, bench shots and crowd shots at
   whistles. Do they hold 120 now, and how often do you see a dip or a hitch at a camera cut?
   F9 shows the frame rate and a graph if you want to watch it.
4. Shadows under the skaters at your 1440p render: they should be smooth at the edges, with no
   stripes or steps. A screenshot of anything that still looks banded.
5. 144: if 120 holds, try Frame rate 144 for a period. With G-Sync at 165 Hz it should run at
   144. Does it hold?

And for everyone:
6. Equipment in team colours: goalie pads, helmets and gloves at the start of a match and in
   close-ups. Anything in the wrong team's colours (green pads were one), a screenshot.
7. Cutscenes at 60: the close-ups before faceoffs. In the last build a pan could jump ahead and
   stand still for a moment about once a second.

When you're done, run Share Logs and send the zip with your notes.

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
Press F1, or hold Back and Start (Create and Options on a PlayStation controller) for a second,
for the settings menu. It has a tab for each group:
- Display: fullscreen or window, which display, window size, black bars or stretched, the
  refresh rate, the frame rate (60; 120 or 144 on a fast PC with a fast enough display), menus
  and cutscenes at full rate or the console's half rate, movie smoothing, and the performance
  overlay.
- Graphics: render resolution (720p as on the console, or 1440p/2160p for a sharper picture),
  anti-aliasing (FXAA) and texture filtering.
- Performance (low latency, graphics readback, shaders, CPU use), Audio
  (volume, check volume, mute), Controls (vibration, stick dead zones, keyboard and mouse) and Diagnostics
  (open the logs folder, share logs).
- Exit: closes the game and goes back to the desktop (press Exit twice). The game's own main
  menu has an EXIT GAME item too, under CUSTOMIZE (it asks first).
Up and down pick a setting, left and right change it (D-pad, left stick or arrow keys; with the
mouse, click a value, or its left arrow to go back). LB and RB (Tab on the keyboard) switch tabs.
B, Esc or F1 closes it. Changes are saved as you make them; the ones marked NEXT START (render
resolution, refresh rate) take effect when the game next starts, and the menu offers to restart
the game for you right away (A or Enter: Restart now; B or Esc: Later). "Restore defaults" (Y on
the controller) asks for a second press, then puts every setting in the menu back. The game
ignores its input while the menu is open. The hints at the bottom of the menu show the buttons of
whatever you used last, controller or keyboard, and switch when you switch. With a PlayStation
controller they show its buttons (cross, circle, triangle, L1, R1); a Switch Pro controller's
show its letters. The game's own prompts stay Xbox: that's the game's art.

The mouse cursor hides as soon as you use the controller, and when the mouse sits still for 3
seconds; move the mouse and it comes back.

The menu is new and uses our new look. Please tell us if anything in it is hard to read, doesn't
respond to your controller, or changes the wrong thing.

F4 opens the full list of every setting, for the curious. F9 cycles the performance overlay:
the frame rate, a small window with a frame-time graph, its details (input delay and the
graphics card's time per frame), off.

If your PC struggles: keep Render resolution at 720p, Anti-aliasing off, and Graphics readback
on Fast. With power to spare: 1440p suits an RTX 3070 or 4070 class card, and 2160p needs an RTX
4080 class one (in our tests 2160p took about twice the graphics work of 720p per frame).

Smoothness
----------
The game now runs at 60 frames a second everywhere: in play, and also in replays, cutscenes and
menus, where the console drops to 30. Those still play at their normal speed, only smoother.
Full-screen movies (the logos at boot, the team logos before a match) were made at 30: they now
play at 60 too, with a new picture made between each two of the movie's own (Display >
Movie smoothing; off plays them at 30, as made). Display > Menus and cutscenes has "Half (as on
the console)" if you prefer the original.

120 frames a second (Display > Frame rate > 120) is new and needs a display at 120 Hz or more and
a fast PC: play, replays, cutscenes and menus then run at 120, at the same speed. There is no
drop to 60 any more: if your PC can't keep up in a heavy scene, the frame rate dips for that
moment. Full-screen movies stay at 60. Please tell us how it feels next to 60.
In cutscenes the game moves the camera and the players only about 30 times a second; the game
draws them part way between those steps, so pans move on every frame (about 40 ms behind the
game). To see them step as on the console, set smooth_cutscene_camera = false in nhllegacy.toml.
A display rate that isn't a multiple of 60 can't show 60 frames evenly:
- In fullscreen (the default), a 144 or 165 Hz display is switched to 120 Hz while the game runs,
  so each frame shows for exactly two refreshes. Your own rate comes back when the game closes.
  The screen may go black for a moment a few seconds after the game starts while it switches.
- With G-Sync or FreeSync there's nothing to set: the game watches its first frames at play
  speed, sees that they already reach the screen evenly, and leaves the display alone. The log
  says which it chose.
- In a window, frames follow your desktop's refresh rate. At 144 Hz that judders unless G-Sync or
  FreeSync is on for windowed games. Fullscreen avoids it.
- Frame rate 144 runs at 144 on a 144 Hz display (it stays at 144 Hz), or with G-Sync or
  FreeSync at 144 Hz or faster; in fullscreen a 165 or 240 Hz display is switched to 144 Hz.
  Anywhere else it runs as 120.
- F9 shows the frame rate, then a frame-time graph with pacing.

Everything stays in this folder: saves in "user", logs in "logs", shader caches in "cache".
Delete the folder to remove it all.

What's in this build
--------------------
PATCH-NOTES.txt lists what changed in this build and the ones before it.
- Every offline mode reaches a match in our tests: Play Now, NHL 94 Anniversary, Winter
  Classic, NHL Moments Live, Training, Season, Be a GM, Live the Life (including Create Pro),
  Battle for the Cup, Playoff Mode and Tournament Mode.
- Online modes are not supported; they show a sign-in message and go back to the menu.
- 60 frames a second in cutscenes, replays and menus (see Smoothness), and a new 120 option.
- Fixed: 120 frames a second dropping to 60. The CPU and the graphics card were taking turns
  instead of working at the same time; they now work side by side, and the graphics card does
  about half the work it did for the same picture. The drop to 60 and the drop to 30 in heavy
  scenes are gone.
- EXIT GAME in the game's own main menu, and an Exit tab in the settings menu.
- Fixed: menu sounds in the pause menu and on the team and jersey screens glitched. Every new
  sound first played a slice of an old one: our sound decoder told the game a buffer was full of
  new sound when it still held the last one. The same bug cut off the start of every one-shot
  sound in play (checks, the puck, the boards), which may be why hits sounded quiet. Please
  listen for both again.
- Fixed: banding and dither-like steps in the shadows players cast on the ice at 1440p and above.
  The game softens its shadow edges with 16 samples of its shadow map; at a higher render
  resolution we were taking them half as far apart, which halved the softening. Shadow edges
  still come in a few soft steps: that's the game's own design, also on the console.
- With G-Sync or FreeSync, the game no longer keeps trying to lock to a refresh rate that the
  display is changing all the time (the last log showed it turning on and off 200 times).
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
- Shadows on the ice at your usual settings: a screenshot of anything that still looks banded or
  speckled helps a lot. Also try FXAA off and on.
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
