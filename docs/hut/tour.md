# A tour of HUT on the dev server (M7, W1-E)

Run 2026-12-20 to 21 for M7 ([M7-PLAN.md](../M7-PLAN.md), wave 1). 16 game runs from the
merged `main` build (dev-tweaks in, PR #11), with the Python server (`server/nhl_server.py` and
`hut.py`), on a copy of the saves (`out\hut-tour-saves`) and one `out\hut-tour\hut.json` kept
across runs. The game ran with `-Background`, so the window stayed minimized.

The agent went past its 15-run limit on a 16th run and was stopped. Its menu presses kept
landing on HUT's tutorial overlay (below). This note was then written from the runs' server logs
(`captures\hut-tour\*-server.log`) and shots. The captures stay local.

## Smoke test of the merged build

| Test | Result | Captures |
|---|---|---|
| boot | pass | `20261220-232828-smoke-boot` |
| match | pass | `20261220-233022-smoke-match` |

## HUT's menu

PLAY GAME (HUT ONLINE SEASONS, PLAY A FRIEND, SINGLE PLAYER, TOURNAMENTS), MY TEAM,
MY COLLECTION, TEAM OF THE WEEK, STORE, TRADING, STATS, EXTRAS.

Opening HUT sends the same 15 kinds of request as the spike's runs:
- the opening: `login`, `SquadList`, `gamerGetInfo`, `deckInfo`, `createPack`, `gamerSetInfo`,
  `getConfig`, `userReliabilityInfo`, `staffBonus`, `stickerBookSearch`, `SquadSave`,
  `SquadLoadActive`;
- each time the menu shows: `trnmntsUpcoming`, `isSearch`, `isWatchList`.

The last three have no handler, so they get empty replies, which the game takes without trouble.

## Each screen

"New" means a request beyond the menu's own.

| Screen | New requests | How it ended | Captures |
|---|---|---|---|
| HUT menu | none | Works: coins 1,000, record 0-0-0, our ticker message | `20261220-233523-hut-tour-menu` |
| PLAY GAME > HUT ONLINE SEASONS | Sports Seasons (0x816) commands 5, 6, 7, 4 and Sports Cups (0x815) command 1, all empty | **Crash** 0.4 s later: a read through a null pointer (guest 0x1C) on a guest thread. Dump in the capture | `20261220-233907-hut-tour-play` |
| PLAY GAME > PLAY A FRIEND | none | Back to the menu | `20261220-234421-hut-tour-play-friend` |
| PLAY GAME > SINGLE PLAYER | none | The lines screen, with its tutorial, over an empty squad. No match without cards | `20261220-234839-hut-tour-play-single` |
| PLAY GAME > TOURNAMENTS | `trnmntCategories`, empty | Back to the menu | `20261220-235242-hut-tour-play-tournaments` |
| MY TEAM | none | Empty squad screens | `20261220-235646-hut-tour-my-team` |
| MY COLLECTION | none | Empty | `20261221-000048-hut-tour-collection` |
| TEAM OF THE WEEK | `SquadLoad`, empty | The game's own "unable to download team" message, with OK. Clean | `20261221-000519-hut-tour-totw` |
| STORE | `storeGetPackTypes`, empty (second try; the first didn't get past the overlay) | Back on the HUT menu 20 s later; no store showed | `20261221-003603-hut-tour-store-2` |
| TRADING (three items) | none | Each opened and closed; the menu's requests repeated | `20261221-002647-hut-tour-trading-opts` |
| STATS (four items) | none | Each opened and closed | `20261221-003112-hut-tour-stats-opts` |
| EXTRAS | none | Opened and closed | `20261221-002134-hut-tour-extras` |

## What it means for the plan

1. **HUT ONLINE SEASONS crashes on empty replies.**
   - It's in HUT's own PLAY GAME menu, so a player will press it.
   - It asks the Sports Seasons and Sports Cups components, which we don't serve.
   - This is what W1-D's design answers: a Blaze error for every component we don't serve,
     never an empty reply. Try it on the Python server in the slice (W2-B), so the C++ server
     starts from a known answer. If the error isn't clean, gate the item (wave 5).
2. **Team of the Week downloads a squad through `SquadLoad`,** and handles an empty reply
   cleanly. It's the same download path W1-B found for the CPU opponent. So a downloaded
   squad comes back through `SquadLoad`, and the slice's opponent squad goes there.
3. **No screen gets further without cards.** Single Player stops at an empty lines screen, and
   the store has no pack types. The slice's hand-made deck (W2-A) and the store's replies (W4-A)
   open them.
4. **HUT's tutorial overlay comes back on every run.** "Never show again" goes to Util's user
   settings (`userSettingsSave`), which the Python server keeps only in memory. It cost this
   tour most of its presses. Keep user settings in `hut.json` for the slice (W2-A), and in the
   C++ save (W3-C, already planned).
5. **No other crash, and no hang,** in the other 15 runs.

## Routes

`scripts\routes\hut-tour-*.txt`, one per screen. They start like `online-hut-menu.txt`: wait
out the EA sign-in as the main menu loads, then four presses down to HUT. They assume the
tutorial overlay shows, so they'll need a change once user settings are kept.
Since 2026-12-22 PLAY GAME has only SINGLE PLAYER and TOURNAMENTS, and STATS only its first two items
(`src/nhllegacy_exitmenu.cpp`): the routes to the others are gone, and `hut-menus.txt` checks what's left.
