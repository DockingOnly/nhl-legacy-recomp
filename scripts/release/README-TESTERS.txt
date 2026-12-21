NHL Legacy Recomp - launcher test build
=======================================

This is the copy a player will download: the launcher and the build kit, with no game in it. The
first time, the launcher builds the game on your PC from your own disc image. This test is about
that first time, as a new player sees it, so please don't set anything up beforehand.

README.txt is what players get. This file is only for testers.

TEST ME
-------
Write the times in the table at the end as you go. For each step, a few words or a screenshot is
plenty. Anything confusing counts as a problem too: we want to know where a new player would get
stuck.

Before you start:
0. Tell us what your PC already has: Settings > Apps > Installed apps, search "Visual Studio".
   Is Visual Studio or "Build Tools" listed, and which year (2022, 2026)? A PC with nothing
   listed is the case we most want to see. Please don't install or remove anything for this
   test. You need:
   - your NHL Legacy disc image (.iso);
   - free space on C: for Microsoft's C++ Build Tools (their installer shows how much);
   - 4 GB more where you unpack this folder, while the game builds.

Unpack and open:
1. Save the zip from the link the way you'd save any download (don't copy it over from another
   PC). Then right-click it > Extract All, into a folder of your own: Documents or another drive,
   not Program Files. Don't run anything from inside the zip.
2. Open "NHL Ultimate Legacy Launcher.exe". The launcher isn't signed yet, so Windows may say
   "Windows protected your PC": screenshot it, then More info > Run anyway. Tell us if your
   antivirus says anything.

Set up:
3. The launcher should open on "Let's set up your game". Drop your .iso on it, or press Browse
   for file. It says "Checking your copy..." and then "Verified". How long did the check take? The
   game plays the image where it is: nothing is copied, so leave the image there.
4. It looks for build tools and says what it found. Screenshot that.
5. Press Build game.
   - If you don't have the Build Tools, the launcher asks before it installs them, and Windows
     asks you to let Microsoft's installer make changes: say yes. How long did the install take?
   - Then the build itself, "about 5-15 minutes". Show details shows its log. Use your PC as you
     like meanwhile, but don't let it go to sleep.
   - If anything fails, screenshot it, press Report a problem (step 11) and stop there.
   Did the build need anything the launcher didn't do for you?

Play:
6. It should say "Ready to play". Press Play. The launcher closes when the game starts. The first
   start takes longer: the game builds its shaders, its logo art and its button prompts from your
   disc. How long was it from Play to the title screen? If Windows says a file is missing
   (VCRUNTIME140.dll, MSVCP140.dll or another .dll), screenshot it: that's one of the things this
   test checks.
7. Play Now, any teams, and play a period. Is anything wrong with the picture, the sound or the
   controller? Close the game from F1 > Exit. Open the launcher and press Play again: this time
   the title screen should come up within seconds.

The launcher's new pages:
8. Settings (under Play). Change three things: Frame rate (120 if your display does 120 Hz or
   more), Volume, and Window mode. Press Play: the game should start with them (F9 shows the
   frame rate). In the game, go to F1 > Display > Movie smoothing, switch it, then F1 > Exit.
   Open the launcher again: Settings should show the change you made in the game.
9. That launcher should have gone straight to "Ready to play", with your disc image, without
   asking for it again. (This build fixes a bug where the launcher lost the image after any
   change in the game's own menu.)
10. Mods: this copy has none, so the page should say so, and "Open the mods folder" should open
    mods\ next to the launcher. If you have a mod folder, put it there and press Refresh.
    Switch it off and play: the game shouldn't load it.
    Achievements: a new save should show 0 of 49.

Send it back:
11. Press Report a problem, even if everything worked. It saves a zip in reports\ and shows it in
    File Explorer. Send us that zip with your notes. Skip its "Open a new issue on GitHub"
    button: the project's GitHub page stays private until 1.0, so it won't open for you. For the
    same reason, Check for updates says GitHub didn't answer. That's expected in this build.

Times, in minutes:
  Checking your copy (step 3):          ___
  Build Tools install (step 5):         ___  (or "already had them")
  Build (step 5):                       ___
  First start, Play to title (step 6):  ___
  Second start, Play to title (step 7): ___

Your saves and earlier test builds
----------------------------------
This build keeps saves in %APPDATA%\NHLLegacyRecomp, the way a player's copy does. The earlier
test builds kept theirs in their own folders, and they stay there untouched. So this test starts
from a new save, which is what we want. Bring your saves over only after the steps above.
