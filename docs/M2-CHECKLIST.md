# M2 offline playthrough checklist

Every offline mode on the PLAY menu, from the main menu to live play. Each one has an autoplay
route that runs it unattended. Run every route in the background (the screen stays usable),
then the smoke tests:

```powershell
pwsh -NoProfile -Command "& .\scripts\modes.ps1 -Extra '--nhllegacy.audio_log=true' -Out captures\modes-<date>.md"
.\scripts\smoke.ps1
```

`modes.ps1` writes one row per route: `done` means the route ran to its end and the game
didn't crash. Then check the last shots by eye: each route ends with `8-play-01..08`, 3 s
apart, which should show a match being played.

## Last full pass: 2026-12-14, the M2 closing build

`captures/modes-20261214-m2close.md` (last shots: `captures/modes-20261214-m2close-sheet.png`),
120 fps patches and Exit Game on the main menu included. All eleven routes ran to the end with
no crash or warning. Ten ended where they should (live play; Live the Life and Create Pro on the
Be a Pro play-by-play screen). Season's two Down presses in the Career menu were dropped, so it
went into Live the Life > Create Pro instead; rerun on the final build (with check volume),
`captures/m2close-season.log`, see `docs/LOG.md`. Smoke tests: both pass
(`captures/20261214-234404-smoke.md`, and again on the final build).

The first full pass, 2026-12-11: `captures/modes-20261211-final.md`. Playoffs was rerun after a
route fix: `captures/modes-20261211-playoffs.md`.

| Mode | Menu path | Route | Reached | Capture |
|---|---|---|---|---|
| Play Now | PLAY > Play Now | `smoke-match.txt` | live play (smoke test, checked against references) | `20261211-132033-smoke-match` |
| NHL 94 Anniversary | Quick Modes > NHL 94 Anniversary Mode | `mode-nhl94.txt` | live play, OTT v MTL on the NHL 94 ice | `20261211-124450-mode-nhl94` |
| Winter Classic | Quick Modes > Winter Classic | `mode-winter-classic.txt` | live play, NYR v PHI outdoors | `20261211-131409-mode-winter-classic` |
| NHL Moments Live | Quick Modes > NHL Moments Live | `mode-moments-live.txt` | live play, TB v CHI | `20261211-123957-mode-moments-live` |
| Training | Quick Modes > Training > Practice Mode > Free Skate | `mode-training.txt` | Free Skate on the practice rink | `20261211-130915-mode-training` |
| Season | Career > Season Mode | `mode-season.txt` | live play, ANA v SJ (after simming the calendar to the first game) | `20261211-125509-mode-season` |
| Be a GM | Career > Be a GM Mode | `mode-be-a-gm.txt` | live play, OTT at MTL (first preseason game) | `20261211-122352-mode-be-a-gm` |
| Live the Life | Career > Live the Life > New Pro > Live the Life (ready-made pro) | `mode-live-the-life.txt` | first game under way: Be a Pro's bench view, play-by-play to 18:58 of the 1st | `20261211-123123-mode-live-the-life` |
| Create Pro | Career > Live the Life > New Pro > Create Pro > Center, Apply, then New Pro > Live the Life | `mode-create-pro.txt` | first game under way: OTT at MTL play-by-play in the 1st | `20261211-170123-explore-createpro-ltl` |
| Battle for the Cup | Tournaments > Battle for the Cup | `mode-battle-cup.txt` | live play (a penalty cut-scene in the last shot) | `20261211-121856-mode-battle-cup` |
| Playoff Mode | Tournaments > Playoff Mode | `mode-playoffs.txt` | live play, WPG v ANA | `20261211-133605-mode-playoffs` |
| Tournament Mode | Tournaments > Tournament Mode | `mode-tournament.txt` | live play, CAN v GER | `20261211-130210-mode-tournament` |

Online items (Hockey Ultimate Team, EASHL, Online, GM Connected and the rest) show the game's own
"sign in" message, as they should offline: checked 2026-12-10, `captures/online-20261210.md`.

Smoke tests, 2026-12-11: match passes. Boot failed on the main menu because of three things
that change between days: a light glint on the arena rig, the featured text's pages, and the
EATRAX song title. The career saves the mode routes leave behind may also play a part. These are now ignore regions in `tests/smoke.json`, and the reference was rebuilt from
the same 53 runs. All of the day's boot captures pass against it.

## Audio, measured (`--nhllegacy.audio_log`)

From the full pass: 708 samples of 5 s (about an hour across ten modes, menus, loads and
play).

- One stream open, and its queue full (6-8 of 8 frames).
- Latency 42.5-42.7 ms.
- No frames refused.
- Underruns (5 s spans in which the stream had nothing queued) appear only in the first sample
  of a launch: 0-94, before the game starts its audio. There are none after that in any mode.

Every launch logs the SDK's known-harmless XMA register 0x601 warning. It also logs a failed open
of `D:\(null)\cacheaudio.big`, probably the game's optional audio cache.

## Checked by a person

- **Listened** (2026-12-14): the one complaint was quiet body checks. Fixed by
  `--nhllegacy.check_volume` (default 200%), which scales the game's five check impact voices
  and nothing else (`src/nhllegacy_mixer.cpp`, `docs/LOG.md` 2026-12-15).
- **Played a full game** with a controller, through the post-game screens and the save
  (2026-12-14).
- **Create Pro**: the stall after "Apply Changes and Continue" is fixed
  (`--nhllegacy.createpro_fix`, see `docs/LOG.md`, 2026-12-11). After Apply the editor returns
  to the position list, and Live the Life still starts with the ready-made Riley Reinhart.
  Checked by hand 2026-12-15 (a tester livestreamed about an hour of Create Pro): the created
  pro plays and its hockey card picture looks right.

## Carried to M3

- **NHL 94 star decal**: the star under the player with the puck shows horizontal stripes
  inside its outline (tester, 2026-12-15); in ROADMAP.md under M3. Fixed in M3 the same day
  (`--nhllegacy.star_fill_fix`, `docs/LOG.md` 2026-12-15).
- **Menus the routes don't visit**: rosters, Customize, Game Manual, the in-game pause menu
  and replays.

## Route notes

- Menus drop presses during transitions. Routes give each press a few seconds, and they add
  spare presses wherever an extra one is harmless. For example, Playoff Mode presses A twice
  more before its load, because A does nothing once the load has started.
- Season, Be a GM and Tournament open on a day with no game, so Play Next Game is greyed out.
  The routes open the Calendar, move right to the first game day, and choose "Simulate up to
  this day". Be a GM then shows two messages, each needing A.
- Each run of Season, Be a GM, Live the Life, Playoff Mode and Tournament leaves a new save in
  `%APPDATA%\NHLLegacyRecomp`. The routes don't need the old ones: "Create new ..." is always
  first in the list.
- Live the Life: after the first scenario screens, A does nothing at the Coach's Office. The
  route presses A ten times, then B.
