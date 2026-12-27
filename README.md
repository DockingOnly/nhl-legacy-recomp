# NHL Legacy Recomp

A native PC port of **NHL Legacy** (Xbox 360, EA Sports), built by statically recompiling the
game's PowerPC code to C++ with the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk). No
emulator runs while you play.

> **Status: 0.9.1, the release candidate for 1.0.** M1-M7 are done. Full games play correctly on
> D3D12 at 60, 120 or 144 fps with even pacing, up to 3x render resolution, with a PC settings menu
> (F1), achievements (F7), button prompts that follow the pad, ultrawide, a mods folder, save
> import from the Xbox 360 (not yet tried with a real console's save) and 2026-27 rosters (built
> with a [script from the source](rosters/README.md)). The plan to 1.0 is in
> [ROADMAP.md](ROADMAP.md), where things stand is on the
> [live roadmap](https://claude.ai/artifact/HViG4ZSAYKhyfonuhZ47FW), and progress is in
> [docs/LOG.md](docs/LOG.md).
>
> **Installing?** The [install guide](docs/INSTALL.md). **Testing it?** Start with
> [Test me](#test-me).

**No game files are included, now or ever.** You need your own disc of NHL Legacy and must dump
it yourself. This project isn't affiliated with or endorsed by Electronic Arts, the NHL, the NHLPA
or Microsoft.

## Goals

What we're aiming to do better than existing ports:

- **Smooth frame pacing:** a flat frame-time graph, not just a high fps number.
- **Runs on most GPUs:** the fast host-render-target path by default, with the per-pixel (FSI)
  path only as an accuracy fallback.
- **Correct movies, text and fonts,** with no external decoders.
- **2026-27 rosters,** ultrawide, and resolution settings in the menu.
- **Windows,** and an in-folder build for RecompLauncher. Native Linux and Steam Deck are M14, on
  hold until further notice.

## Download and play

Get the latest zip from the [Releases page](https://github.com/DockingOnly/nhl-legacy-recomp/releases).

You need:
- Windows 10/11 x64.
- A DirectX 12 GPU.
- Your own NHL Legacy disc image (`.iso`).

1. Unzip it somewhere you can write to (not Program Files).
2. Open `NHL Ultimate Legacy Launcher.exe`.
3. Give it your `.iso`. The game plays from the image where it is, so keep it there.
4. Press Build game. It installs Microsoft's C++ Build Tools if they're missing, then builds the
   game on your PC. That takes 5-15 minutes, once.
5. Press Play.

The [install guide](docs/INSTALL.md) has each step, where your saves are, how to bring saves over
from your Xbox 360, the [known issues](docs/INSTALL.md#known-issues) and the
[FAQ](docs/INSTALL.md#faq). The launcher's Check for updates button fetches new releases. The zip
holds no game files.

### Hockey Ultimate Team

HUT is in 0.7.0 and later, and it's on from the start. EA's servers are gone, so the game answers
itself: a small server inside it, reachable only from your own PC, and no internet needed.

- **To turn it off,** use the launcher's Settings (Ultimate Team), or F1 in the game and a restart.
- **What's in it:** matches and cups against the computer, packs bought with coins you earn, your
  collection, and an auction house whose other buyers and sellers are simulated.
- **What isn't:** head-to-head, online seasons and friends. The game's other online modes show its own
  "must be signed in" message.
- **Your team is saved on your PC,** in `hut` in the saves folder. "Reset HUT" in the launcher starts
  over and keeps the old save.
- **How it pays** is in data files you can change: [docs/hut/notes-store.md](docs/hut/notes-store.md).

## Test me

For testers, on 0.9.1. The first four have never come up in our own matches, so they matter most.
A few words and a screenshot (F12) are plenty for each.

**Hockey Ultimate Team** (PLAY, then Hockey Ultimate Team)

- [ ] **Win a cup round, then play the next one.** PLAY GAME, TOURNAMENTS. The Frozen Pond Cup is free.
- [ ] **Win a whole cup.** Do you get the prize?
- [ ] **Bid on a card** in the auction house. If you win it, is it in your cards? If you're outbid, do the
      coins come back?
- [ ] **Sell a card.** List one cheap and look again after an hour or more. Do the coins arrive?
- [ ] **Restart the game.** Are your coins, record, cards and lines as you left them?
- [ ] **Prices and rewards.** They're a first guess. How many matches does a pack take, and does that feel
      too slow, too fast or right? Is anything not worth buying, or too cheap?

**Everything else**

- [ ] **The update.** After Check for updates and the rebuild, are your saves and settings still there?
- [ ] **Windows Firewall.** It shouldn't ask about the game. Tell us if it does.
- [ ] **Training.** Practice Mode, Free Skate: the player list should come up in a few seconds.
- [ ] **Your usual modes.** Anything slower, choppier or odd since the version you had?

**When something goes wrong,** press **Report a problem** in the launcher. It packs the logs and crash
reports in one zip and offers to open a GitHub issue to attach it to. Say what you were doing and roughly
when. Issues are public, and the logs can show your Windows user name in folder paths. More on
[reporting and testing](CONTRIBUTING.md#report-a-problem).

## Contributing

Building from source, test builds, the layout of the code and how to send a change are in
[CONTRIBUTING.md](CONTRIBUTING.md). One rule comes first: no game files, no recompiled code and no
disassembly in the repository, issues or pull requests.

## License

MIT for this project's own code (see [LICENSE](LICENSE)). It doesn't cover the game, its code or its
data.
