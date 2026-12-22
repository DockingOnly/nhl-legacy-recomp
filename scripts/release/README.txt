NHL Legacy Recomp
=================

A PC version of NHL Legacy (Xbox 360), built on your PC from your own copy of the game.

This release holds no game files and no game code. The launcher reads your disc image, installs
Microsoft's free C++ Build Tools if they're missing, and builds the game from the build kit in
buildkit\. That takes 5-15 minutes, once. After that, the game starts in seconds.

Getting started
1. Unzip this folder somewhere you can write to (Documents, or another drive; not Program Files).
2. Open "NHL Ultimate Legacy Launcher.exe".
3. Drop your disc image (.iso) on it, or browse for it. The game plays from the image where it
   is: nothing is copied. If you move or delete the image later, the launcher asks for it again.
4. Build game. Then Play.

Where things go
- Mods: mods\ next to the launcher.
- Saves, achievements and rosters: %APPDATA%\NHLLegacyRecomp.
- Settings: nhllegacy.toml next to the launcher.
- Logs and crash reports: logs\. "Report a problem" in the launcher packs them in one zip.

The launcher's Settings and Mods pages change both before the game starts. In the game, F1 opens
its settings menu.

Hockey Ultimate Team
Single player, against the computer, with no internet needed: PLAY, then Hockey Ultimate Team. Your
team, cards and coins are saved on this PC, in hut\ in the saves folder. The auction house is
simulated: the other buyers and sellers aren't real people. The game's other online modes stay
closed. To turn it off: the launcher's Settings, Ultimate Team, or F1 in the game (then restart it).
"Reset HUT" in the launcher starts you over and keeps the old save beside the new one.

More: the repository's README (https://github.com/DockingOnly/nhl-legacy-recomp) and the
Releases page (https://github.com/DockingOnly/nhl-legacy-recomp/releases). Updates arrive through
the launcher: press Check for updates.

Licences: licenses\.
