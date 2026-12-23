# Install NHL Legacy on your PC

NHL Ultimate Legacy is a fan-made PC version of NHL Legacy Edition. It isn't made or endorsed by EA.
This guide takes you from the download to your first match.

Your own part takes about 10 minutes. The first time, your PC then works for 15 to 35 minutes while
you do something else: it installs Microsoft's build tools and builds the game. A fast PC needs only
a few minutes.

## What you need

- **A disc image of your own NHL Legacy Edition for Xbox 360: have it ready before you start.** It is
  one file, ending in `.iso`, that holds a copy of the whole disc. You make it from your own disc;
  this guide doesn't cover how, and we don't help find game downloads. A folder the image was
  unpacked into works too.
- **Windows 10 or 11, 64-bit,** and a graphics card with DirectX 12.
- **About 12 GB free on your Windows drive (C:)** the first time: 8 GB for Microsoft's C++ Build
  Tools and 4 GB while the game builds, most of which you get back. The launcher and the finished
  game take about 250 MB where you unzip them.
- **An internet connection.** Microsoft's tools are about 3 GB to download.
- **A controller** (Xbox or PlayStation), or the keyboard (see [Play](#5-play)).

## 1. Download

Open the [releases page](https://github.com/DockingOnly/nhl-legacy-recomp/releases). Under **Assets** of the
newest release, download the file that ends in `-windows-x64.zip`, not "Source code".

## 2. Unzip and open the launcher

1. Right-click the zip and choose **Extract All**. Unzip all of it into a folder such as Documents, or
   one on another drive. Not `Program Files`.
2. In that folder, open **NHL Ultimate Legacy Launcher** (Windows may show `.exe` after the name).
3. Windows may show a blue box that says **Windows protected your PC**. The launcher isn't signed
   (signing is a paid certificate that tells Windows who made a program), so Windows doesn't know
   it. Click **More info**, then **Run anyway**.

If there is no **Run anyway**, see [Smart App Control](#known-issues) under Known issues.

![The launcher's first screen, with a box to drop your disc image on](images/launcher-setup.png)

## 3. Pick your disc

First put the `.iso` where it will stay. The game plays straight from it, so it has to be there every
time you play. It isn't copied or changed, and nothing is uploaded.

The launcher opens on **Let's set up your game**. Do one of these:

- drag your `.iso` onto **Drop your disc image here**;
- press **Browse for file** and choose the `.iso`;
- press **Choose folder** and choose the folder the image is in, or an unpacked copy of the disc.

It looks at the copy (**Checking your copy…**) and then shows **Verified copy of NHL Legacy
Edition**. If it shows **Unrecognized version** instead, your copy isn't the one this was made and
tested with (the USA and Europe disc). You can still try (**Build anyway**), but it may not work.

![The disc image chosen, marked as a verified copy](images/launcher-disc.png)

## 4. Build the game

Press **Build game**.

**If you don't have Microsoft's C++ Build Tools yet**, the launcher asks **Install Microsoft C++
Build Tools?** These are Microsoft's free tools that turn source code into a program. By
continuing you accept the Visual Studio Build Tools license terms; the link **Build Tools and
license terms** on that box opens them. Press **Install and build**.

- Windows asks for permission. Say yes; it may want an administrator's password.
- Microsoft's installer opens its own window and shows its progress. Leave it open. Allow 10 to 20
  minutes; on a fast PC and connection it took just over one.
- The build then starts by itself.
- If it says Windows needs to restart, restart. Then open the launcher, pick your disc again and
  press **Build game**.

![The launcher asking to install Microsoft C++ Build Tools](images/launcher-build-tools.png)

**Then the game builds**, under the heading **Lacing up**. It usually takes 5 to 15 minutes, once,
and about 2 on a very fast PC. You can keep using your PC. **Show details** shows what it is doing.
If you press **Cancel** and **Stop**, the next build picks up where this one stopped.

![The build under way, with its steps and a percentage](images/launcher-building.png)

When it is done you see **Game on!** and then the **Ready to play** screen.

## 5. Play

**With a controller:** connect it first. **With the keyboard:** press **Settings**, turn on **Keyboard
as a controller**, and go back.

Then press **Play**. The launcher closes and the game opens. The first start takes a little longer than
later ones, while the game prepares its graphics.

![The Ready to play screen with the Play button](images/launcher-ready.png)

**Your first match:**

1. At **PRESS START**, press Start.
2. Press A to close the note about saving. The game asks what kind of player you are and how you
   like to play. Pick what suits you, or press A to take what is marked.
3. In the main menu, choose **PLAY**, then **PLAY NOW**.
4. Pick the teams and jerseys, pressing A to go on.
5. When the starting lineups say **Press START**, press Start. A skips the scenes before the face-off.

**Hockey Ultimate Team** (you collect player cards and build a team) is under **PLAY** too. It works
offline, against the computer.

**Buttons outside the match:**

| To | Controller | Keyboard |
|---|---|---|
| Open the PC settings menu | hold Back and Start for a second (PlayStation: Share or Create, and Options) | F1 |
| See your achievements | none | F7 |
| Show the frame rate | none | F9 |
| Take a screenshot (saved in `Pictures\NHL Legacy`) | none | F12 |
| Quit | **EXIT GAME** in the main menu, or **Exit** in the settings menu | Alt+F4 |

**The keyboard as a controller** (you can change the keys in the F1 menu):

| Controller | Key | Controller | Key |
|---|---|---|---|
| Left stick | W A S D | Right stick | arrow keys |
| A | Space | B | Backspace |
| X | L | Y | P |
| Left bumper | 1 | Right bumper | 3 |
| Left trigger | Q | Right trigger | E |
| Left stick press | F | Right stick press | K |
| Start | Enter | Back | Tab |
| D-pad | Shift and an arrow key | | |

The **Settings** button in the launcher has the picture, sound and control settings, such as 60,
120 or 144 frames a second and the render resolution (how sharp the picture is drawn). Start with
the defaults. **Mods** and **Achievements** have their own buttons.

## Updating

The launcher looks for a new release by itself from time to time, and **Check for updates** at the
top looks right away. When there is one, press **Update now**. The launcher downloads it, installs
it in its folder and restarts. Then it asks to rebuild the game (**Rebuild now**), which takes 5
to 15 minutes. Your disc image, saves, settings and mods stay as they are.

## Saves, settings and other files

| What | Where |
|---|---|
| Saves, rosters and achievements | `%APPDATA%\NHLLegacyRecomp` (paste that into File Explorer's address bar) |
| Ultimate Team | `%APPDATA%\NHLLegacyRecomp\hut` |
| Screenshots | `Pictures\NHL Legacy` |
| Settings | `nhllegacy.toml`, next to the launcher |
| Mods | `mods`, next to the launcher |
| Logs and crash reports | `logs`, next to the launcher |

If you put an empty file named `portable.txt` next to the launcher before you first play, saves go
into a `user` folder there instead of `%APPDATA%`.

## Bringing saves from your Xbox 360

**This hasn't been tried yet with a save made on a real console.** It is tested with save files in
the same format. Your console's copy is only read, never changed.

**The profile, Be a Pro and hockey card saves replace the ones you have here.** Your earlier ones are
kept in `save-backups` in the save folder.

Copy your saves from the console to a USB drive. Then, in the game, open the settings menu (F1),
go to **Saves** and press **Pick** beside **Import from a folder** (choose the drive's `Content`
folder) or **Import a save** (choose one save file). The game restarts and brings them in.

You can also close the game and drag a save file or folder onto `nhllegacy-import.exe`, next to the
launcher. The importer's other options are in [CONTRIBUTING.md](../CONTRIBUTING.md#importing-xbox-360-saves-in-detail).

## Uninstalling

There is no installer, so you delete folders. **First move your `.iso` out of the folder you unzipped, if
it is there,** and the `user` folder too if you used `portable.txt` and want your saves.

1. The folder you unzipped. It holds the game, settings, mods and logs.
2. `%APPDATA%\NHLLegacyRecomp`, **only if you want your saves gone**.
3. `%LOCALAPPDATA%\nhllegacy` and `%TEMP%\nhllegacy-launcher`, if they exist (leftovers from
   building).

Your screenshots stay. Microsoft's Build Tools stay too; remove them with the Visual
Studio Installer if nothing else of yours uses them.

## When something goes wrong

Press **Report a problem** at the top of the launcher. It puts the latest logs, the newest crash
dump, your settings and a list of your PC's parts into one zip in the `reports` folder, and offers
to **Open a new issue on GitHub**: a public problem report, for which you need a free GitHub account.
Attach the zip and say what you were doing.

Issues are public. The logs can show your Windows user name in folder paths, and a crash dump is a
small piece of the game's memory at the moment it crashed.

If the Build Tools install or the build fails, the launcher says why. Check your internet connection and
free space, then press **Try again**. **Open log** shows the details.

## Known issues

- **Windows warns about the launcher**, because it isn't signed. See [step
  2](#2-unzip-and-open-the-launcher).
- **Smart App Control,** a setting in some Windows 11 PCs, blocks programs that aren't signed and has no
  **Run anyway**. The launcher and the game aren't signed, so we expect it to block both; we haven't tested
  it. Windows has no exception for a single program, only turning the setting off (Windows Security,
  **App & browser control**). That lowers protection for the whole PC, and on some versions of Windows
  it can't be turned on again without a reset, so think before you do it.
- **Importing a save made on a real console is untested.**
- **A Switch Pro controller is untested.** The Switch button prompts have only been checked by
  forcing that style on.
- **Hockey Ultimate Team:** winning a cup, playing a second cup round, bidding on an auction and
  selling a card haven't been seen in a real game yet. Prices and rewards are a first guess.
- **Online play doesn't work.** EA's servers aren't used. Ultimate Team has no head-to-head, online
  seasons or friends, and other online modes say you must be signed in.
- **2160p (3x) render resolution can't keep up at 120 or 144 fps** in replays and close-ups, even
  on a very fast graphics card. Use 1440p or lower there.
- **G-Sync and FreeSync displays:** now and then the game doesn't notice the feature when it
  starts, and runs that session at 120 Hz. Closing it and starting again gives it another try.
- **Windows only.** Linux and the Steam Deck are on hold.

## FAQ

**Is the game included?**
No. You need your own copy. The launcher builds the PC version from it, on your PC.

**Where do I get a disc image?**
You make it from your own disc. We don't say where to download games.

**Can I delete or move the `.iso` after building?**
No, the game plays from it. If you move it, the launcher says it isn't where it was. Press **Use
another copy** and pick it in its new place; for the same disc there's nothing to rebuild.

**The launcher says it can't save files in its folder.**
Move the whole folder somewhere you can write to, such as Documents, and open it again.

**It says the buildkit folder is missing.**
Unzip the whole download again. Don't run the launcher from inside the zip.

**Helmets, gloves or pads have the wrong colours, or are black.**
In **Settings**, set **Graphics readback** to **Accurate**. It is much slower, so switch back if it
doesn't help, and tell us.

**The game stutters on my PC.**
Lower **Render resolution**, set **Frame rate** to 60, or turn **Low latency** off.

**Is there a 2026-27 roster?**
Not in the download. It is made with a script from the source code: see
[the rosters notes](../rosters/README.md).

**Does Ultimate Team need the internet?**
No. Its server runs inside the game and only your own PC can reach it. You can turn it off under
**Ultimate Team** in **Settings**. **Reset HUT** there starts a new team and keeps the old save (HUT is
Hockey Ultimate Team).

**Can I use mods?**
Yes: **Mods** in the launcher, then **Open the mods folder**. A mod replaces some of the game's
files while it is on. Your disc image is never changed.
