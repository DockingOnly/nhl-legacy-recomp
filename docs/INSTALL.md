# Install NHL Legacy on your PC

This takes you from the download to your first match. Your own part takes a few minutes. The
computer then builds the game once, which you don't have to watch.

- [What you need](#what-you-need)
- [1. Download](#1-download)
- [2. Unzip and open the launcher](#2-unzip-and-open-the-launcher)
- [3. Pick your disc](#3-pick-your-disc)
- [4. Build the game](#4-build-the-game)
- [5. Play](#5-play)
- [Updating](#updating)
- [Saves, settings and other files](#saves-settings-and-other-files)
- [Bringing saves from your Xbox 360](#bringing-saves-from-your-xbox-360)
- [Uninstalling](#uninstalling)
- [When something goes wrong](#when-something-goes-wrong)
- [Known issues](#known-issues)
- [FAQ](#faq)

## What you need

- **Your own copy of NHL Legacy Edition for Xbox 360**, as a disc image (an `.iso` file) that you
  make from your disc. The folder an image was unpacked into works too. No game files come with
  this download, and we don't help find game downloads.
- **Windows 10 or 11, 64-bit.**
- **A graphics card with DirectX 12.**
- **Disk space:**
  - Microsoft's C++ Build Tools, if you don't have them: about 3 GB to download, about 8 GB on
    disk.
  - 4 GB free on your Windows drive while the game builds. Most of it is given back afterwards.
  - At least 200 MB free in the folder you unzip the launcher into, besides your disc image.
- **A controller** (Xbox or PlayStation), or the keyboard (see [Play](#5-play)).
- **An internet connection** for the download and for installing the Build Tools.

## 1. Download

Open the [releases page](https://github.com/DockingOnly/nhl-legacy-recomp/releases) and, under the
newest release, download the file named `nhl-legacy-recomp-<version>-windows-x64.zip`.

## 2. Unzip and open the launcher

1. Right-click the zip and choose **Extract All**. Unzip all of it, into a folder you can write to,
   such as Documents or a folder on another drive. Not `Program Files`.
2. In that folder, open **NHL Ultimate Legacy Launcher.exe**.
3. Windows may show a blue box that says **Windows protected your PC**. The launcher isn't signed
   (signing is a paid certificate that tells Windows who made a program), so Windows doesn't know
   it. Click **More info**, then **Run anyway**.

![The launcher's first screen, with a box to drop your disc image on](images/launcher-setup.png)

## 3. Pick your disc

The launcher opens on **Let's set up your game**. Do one of these:

- drag your `.iso` onto **Drop your disc image here**;
- press **Browse for file** and choose the `.iso`;
- press **Choose folder** and choose the folder the image is in, or an unpacked copy of the disc.

It looks at the copy (**Checking your copy…**) and then shows **Verified copy of NHL Legacy
Edition**. If it shows **Unrecognized version** instead, your copy isn't the one this was made and
tested with. You can still try (**Build anyway**), but it may not work.

**Keep the disc image where it is.** The game plays straight from it. It isn't copied or changed,
and nothing is uploaded.

![The disc image chosen, marked as a verified copy](images/launcher-disc.png)

## 4. Build the game

Press **Build game**.

**If you don't have Microsoft's C++ Build Tools yet**, the launcher asks **Install Microsoft C++
Build Tools?** These are Microsoft's free tools that turn source code into a program. By
continuing you accept the Visual Studio Build Tools license terms; the link **Build Tools and
license terms** on that box opens them. Press **Install and build**.

- Windows asks for permission. Say yes.
- Microsoft's installer opens its own window and shows its progress. Leave it open. It took just
  over a minute on a fast PC and connection; allow 10 to 20 minutes on a slower one.
- If it says Windows needs to restart, restart, then open the launcher again.

If you already have Visual Studio with some parts missing, the launcher asks to add only those
(**Add and build**).

![The launcher asking to install Microsoft C++ Build Tools](images/launcher-build-tools.png)

**Then the game builds**, under the heading **Lacing up**. It usually takes 5 to 15 minutes, once,
and about 2 on a very fast PC. You can keep using your PC. **Show details** shows what it is doing.
If you press **Cancel** and **Stop**, the next build picks up where this one stopped.

![The build under way, with its steps and a percentage](images/launcher-building.png)

When it is done you see **Game on!** and then the **Ready to play** screen.

## 5. Play

Press **Play**. The first start takes longer than later ones, while the game prepares its
graphics.

![The Ready to play screen with the Play button](images/launcher-ready.png)

In the game:

| To | Controller | Keyboard |
|---|---|---|
| Open the PC settings menu | hold Back and Start for a second | F1 |
| See your achievements | | F7 |
| Show the frame rate | | F9 |
| Take a screenshot (saved in `Pictures\NHL Legacy`) | | F12 |
| Quit | **EXIT GAME** in the main menu, or **Exit** in the settings menu | Alt+F4 |

To play with the keyboard, turn on **Keyboard as a controller** (launcher: **Settings**). WASD is
the left stick, the arrows are the right stick, Space is A and Enter is Start.

The **Settings** button in the launcher has the picture, sound and control settings, such as 60,
120 or 144 frames a second and the render resolution (how sharp the picture is drawn). Start with
the defaults. **Mods** and **Achievements** have their own buttons.

**Hockey Ultimate Team** is under **PLAY** in the game's main menu. It works offline, against the
computer.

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

Copy your saves from the console to a USB drive. Then, in the game, open the settings menu (F1),
go to **Saves** and press **Pick** beside **Import from a folder** (choose the drive's `Content`
folder) or **Import a save** (choose one save file). The game restarts and brings them in.

The profile, Be a Pro and hockey card saves replace the ones you have here. Your earlier ones are
kept in `save-backups` in the save folder. You can also close the game and drag a save file or
folder onto `nhllegacy-import.exe`, next to the launcher.
The importer's other options are in [CONTRIBUTING.md](../CONTRIBUTING.md#importing-xbox-360-saves-in-detail).

## Uninstalling

There is no installer, so you delete folders:

1. The folder you unzipped. It holds the game, settings, mods and logs.
2. `%APPDATA%\NHLLegacyRecomp`, **only if you want your saves gone**.
3. `%LOCALAPPDATA%\nhllegacy` and `%TEMP%\nhllegacy-launcher`, if they exist (leftovers from
   building).

Your disc image and screenshots stay. Microsoft's Build Tools stay too; remove them with the Visual
Studio Installer if nothing else of yours uses them.

## When something goes wrong

Press **Report a problem** at the top of the launcher. It puts the latest logs, the newest crash
dump, your settings and a list of your PC's parts into one zip in the `reports` folder, and offers
to **Open a new issue on GitHub**. Attach the zip and say what you were doing.

Issues are public. The logs can show your Windows user name in folder paths, and a crash dump is a
small piece of the game's memory at the moment it crashed.

If the build fails, the launcher says why. **Open log** shows the details, and **Try again** tries
again.

## Known issues

- **Windows warns about the launcher**, because it isn't signed. See [step
  2](#2-unzip-and-open-the-launcher).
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
The download doesn't build one for you. It is made with a script from the source code, which needs
Python: see [the rosters notes](../rosters/README.md).

**Does Ultimate Team need the internet?**
No. Its server runs inside the game and only your own PC can reach it. You can turn it off under
**Ultimate Team** in **Settings**, and **Reset HUT** there starts a new team (the old save is kept).

**Can I use mods?**
Yes: **Mods** in the launcher, then **Open the mods folder**. A mod replaces some of the game's
files while it is on. Your disc image is never changed.
