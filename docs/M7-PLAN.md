# M7 game plan: Hockey Ultimate Team, with subagents

Written 2026-12-20, when M6 was waiting on the tester's clean run. M7's items are in
[ROADMAP.md](../ROADMAP.md); what the spike found is in [HUT-SPIKE.md](HUT-SPIKE.md); the 1.0 order
is in [1.0-PLAN.md](1.0-PLAN.md). This is how to get M7 done, split into tasks that subagents can
take, and in what order.

**Done when** (unchanged): a player opens HUT, plays a match, gets the reward, and finds their
cards and coins still there after a restart, with no separate server to run.

## Where it stands (paused 2026-12-22)

All the code is written and on `m7` (local, not pushed). What's left is seeing it work in the game.

**Seen in the game**
- On the Python server: a whole match at 60 fps, 150 coins paid, and 1,150 coins on the menu after a
  restart. A match at 120 fps held 120 (p99 about 9.1 ms) through the shootout.
- On the server inside the game, no Python: HUT opens for a new player with 2,000 coins, a squad, a
  club logo and both jerseys. No firewall prompt. The store works: a Pond Pack bought for 500 and
  opened, its six cards placed, 1,521 coins on every screen after. The collection and team page work.

**Never run in the game**
- **HUT on the newest code.** The menu gate's first run refused HUT's own login and crashed. Both causes
  are fixed (310840a), and that build hasn't been run. If the gate still gets in the way, leave
  `src/nhllegacy_online_gate.cpp` out of `CMakeLists.txt`: only the other online items need it.
- A restart on the built-in server, and a match on it. The reward screen, on either server.
- The six fixes from the review (LOG, 2026-12-22), cups, the auction house, `ask_name = true`.

**Known bug, not fixed:** the collection's team bonus reads "1,000 Reward Pack(s)", since that field counts
packs and we send coins. The fix is worked out in [hut/slice.md](hut/slice.md), "Where this stopped".

**What's left, in order**
1. Run C4 (the command is in [hut/slice.md](hut/slice.md), "Where this stopped"): the log should say
   `[net] gate: HUT's login goes on`, and C2's cards and 1,521 coins should still be there. Then the
   team bonus fix.
2. A match with no server but the game's own, at 60 and at 120 fps, with the reward screen, the coins
   and the record, and a restart after each.
3. One cup (Frozen Pond) and the auction house: a search, a buy now, a card listed.
4. The online sweep: `pwsh -NoProfile -Command "& .\scripts\modes.ps1 -Prefix online -SignIn"`, then the
   list in [hut/notes-gate.md](hut/notes-gate.md). HUT with its save held open by another program.
5. The live checks at the end of the notes in `docs/hut/` (core, replies, store, cups), and the dip to
   53-90 fps in the first intermission at 120.
6. HUT in the smoke tests: an entry in `tests/smoke.json` with `"saves": true` and
   `--nhllegacy.hut=true`, a saves folder, reference shots.
7. The done-when on a release kit's full build, at 60 and 120 fps, and with the 2026-27 roster.
8. Close out: ROADMAP, 1.0-PLAN, README's status, the LOG, the live roadmap.

**The user's calls at the end:** the prices and payouts, and whether HUT is on by default (it's off).

## Where it starts

- **On `main`:**
  - the LIVE sign-in with the player's own profile;
  - EA's redirector and the Blaze login;
  - the OSDK setup;
  - every message layout (161 of HUT's);
  - `server/hut.py`, which answers login, squads, and empty packs and card searches.

  HUT's main menu opens with 1,000 coins.
- **From `dev-tweaks`, merged into `main` by PR #11 (2026-12-20):**
  - **`m7.switches` is done:** demo mode isn't HUT on its own content. Its tables are empty in
    the retail game, nothing is saved, and the first pack stalls.
  - **Fixes:** the HUT route's fourth press down, and the server's `--roster-version`.
  - **Tools:** the tweak settings and the front-end bypass, which HUT tests will use.
- **Never seen yet:**
  - a card, since there's no catalog;
  - what most of CardData's fields mean;
  - a HUT match.

  The match is the biggest unknown. It's why a one-match slice comes before the content.

## Your calls (before wave 2)

1. **Merge `dev-tweaks` into `main`** by a PR. M7's routes and server need its fixes.
2. **Where the server lives: in the game, in C++, on loopback.** Decided by you on 2026-12-20.
   - **Why it works:** the game's own `connect` already goes to Winsock through the SDK
     (`NetDll_connect` in `src/nhllegacy_online.cpp`). A listener on 127.0.0.1 in a thread of
     `nhllegacy.exe` is all it takes, with no other program and no Python.
   - **Python's part:**
     - `server/nhl_server.py` and `hut.py` stay for the slice (wave 2), since they change without
       a rebuild;
     - then they're the reference the C++ server is tested against;
     - after that, new replies go straight into C++.
   - **Not demo mode's local answers:** about 46 of HUT's 80 request functions still go to the
     network in demo mode, and its first pack stalls.
3. **Content for 1.0:**
   - **Cards:** skaters and goalies first. Contracts, injuries and training only if the game
     makes a squad need them (W1-A and W1-B will say). Jerseys, logos and arenas only if packs
     can't do without them.
   - **Modes:** single player only. Play against the CPU, the single-player tournaments, and an
     auction house that's simulated (buy at the catalog's price, quick-sell to the "market").
     **Decided (the user, 2026-12-21):** simulated, with a switch (`auction.enabled`) that turns
     it off if it can't be made to work right. Friends and head-to-head stay empty.
4. **The economy is ours:** starting coins, pack prices and odds, rewards. These are numbers in a
   recipe file we write (`assets/hut/recipe.toml`). Wave 3 proposes defaults, and you tune them.

## Rules every brief carries

- **EA's content never ships.** The catalog is built on the player's PC from their own roster,
  when HUT first opens. The recipe ships, and it's numbers only. Server logs, captures and dumps
  hold EA's text, so they stay in `out\` and `captures\` (both git-ignored). Docs name fields,
  functions and addresses, and nothing more.
- **`game\exefs` and `game\romfs` are read-only.**
- **Game runs use a copy of the saves** (`--app.user_root`). Never move PROFILE, BUILDYOURAI or
  HOCKEYCARD.
- **One game copy at a time.**
  - A second copy makes a run fail ("already running"), so every task that runs the game goes
    through one live lane, one task after another.
  - Static tasks (reading code, writing code, unit tests) run side by side.
- **Writers work in their own worktrees**, on files no other task touches. They commit on their
  own branch with a LOG.md entry. They don't push, merge or publish. I merge, and I update the
  roadmap and the live roadmap artifact.
- **SDK threading** (the memory notes):
  - no `GetState` from the server's thread;
  - shutdown through `RequestShutdown`;
  - the save file is written off the game's thread.
- **Anything a match touches is checked at 60 and 120 fps.**

## Waves

Model and effort follow the routing rules: opus at high effort for reverse engineering and
design, sonnet at medium for bounded code, and haiku for nothing here.

### Wave 0: set up (me, half a day)

- **0.1** Merge `dev-tweaks`, on your OK (call 1). Done 2026-12-20: PR #11. It's merged from a
  branch of its own, so the `dev-tweaks` worktree and the uncommitted step-4 work in it aren't
  touched. The merge builds; a smoke run on it is the live lane's first step.
- **0.2** Branch `m7` off `main`. Apply the roadmap changes at the end of this plan, then publish
  the live roadmap. Done 2026-12-20.
- **0.3** Record call 2 in this plan, and in ROADMAP's `m7.inside`. Done 2026-12-20: in the game,
  in C++, on loopback (your call).

### Wave 1: what we don't know (1-2 days; four static agents side by side, one live)

Each task writes a note under `docs/hut/`.

**W1-A: what CardData's fields mean.** Static. Opus, high effort.
- **Goal:** for each of CardData's 37 members, find:
  - what it means;
  - which roster table and field it points to;
  - what the game does with it.

  Also: `CDTP`'s values (the card kinds), the element types of `ATTR`, `STAT`, `TRNG`, `AIAT` and
  `STRD`, and the smallest card the game shows and plays.
- **Leads:**
  - **Demo mode builds CardData from a 71-row table** (card id, names, rating, team, eight
    attributes, position). The function that fills it maps each column to a member, which is
    most of the answer.
  - The request builders of `debugCreateCards` and `debugCard`.
  - The readers of each member by its offset (`CDTP` +24, `DBID` +28, `PTID` +216, `TMID` +212,
    `ATTR` +184; layouts in `out/hut-spike/cardhouse.txt`).
  - The card viewer screen (`viewcardsscreen.big`).
- **Output:** `docs/hut/carddata.md`, with a table of tag, offset, meaning, source in the roster,
  how sure we are, and the function or address that shows it.
- **Done when:** every member has a meaning or an explicit "unused/unknown", and the minimal card
  is written out.
- **Done 2026-12-20:** [hut/carddata.md](hut/carddata.md).
  - **A card is a roster player.** `DBID & 0xFFFFFF` is the player's `game_id`.
  - **The match plays him with his roster ratings,** plus the card's boosts (`AIAT`). I checked
    this in the code: `sub_82F82DE0` to `sub_82F82668`, `sub_82B19F50`, `sub_82B387A8`.
  - **What's only shown:** `ATTR`, `RTNG` and the names. `TMID` and `PTID` are team indexes.
    `SUB` is the card kind, which for a player is his position.
  - **The tiers are the game's own:** `RTNG` 64 or less bronze, 65-74 silver, 75 and up gold.

**W1-B: the command map.** Static, plus the logs we have. Opus, high effort.
- **Goal:** for each of the 90 CardHouse commands, find:
  - which screen sends it;
  - which reply fields the game reads;
  - what it does with an empty reply or an error.

  Then sort them: P0 (needed for the done-when), P1 (the rest of HUT for 1.0), P2 (simulated)
  and off.
- **Leads:**
  - `out/hut-spike/cardhouse-commands.txt`, `cardhouse.txt` and `cardhouse-lists.txt`;
  - the server logs in `out/hut-spike` and `captures/hut-switches` (the `dev-tweaks` worktree);
  - the request builders by command id, and the readers of each `*Response` class.
- **Output:** `docs/hut/commands.md`.
- **Done when:** the table is complete, and P0 is the shortest list that gets from HUT's menu to a
  match, its reward and back.
- **Done 2026-12-20:** [hut/commands.md](hut/commands.md).
  - **Counts:** 93 commands, of which the game can send 75. 22 are P0, 35 P1, 10 P2, and the
    rest are off.
  - **The match against the CPU seems to load a downloaded squad** (`SquadSearch`, `SquadLoad`),
    so the slice needs an opponent squad. This is medium confidence; W1-A found that a side with
    an NHL team value skips HUT's build. The slice settles it.
  - **The game works out a match's coins itself** and sends the total (`PlayGameRequest.CRED`).
  - **`getGameRewards` isn't HUT's.**
  - **Errors:** SDK errors and the database error drop the connection. Version fields use -1 for
    "unchanged".

**W1-C: the roster, read from inside the game.** Static. Opus, high effort.
- **Goal:** the way for C++ in `nhllegacy.exe` to list players and teams with the fields a card
  needs. Compare two ways:
  - read the loaded database in guest memory: which roster is active (the disc's or a ROSTER
    save such as M5's 2026-27), and when it changes;
  - read `db\nhlng.db` out of `cacheboot.big`, plus the active ROSTER save.

  Also: can a card point at a player the 2026-27 roster added?
- **Leads:**
  - `scripts/roster/tdb.py`, `ratings.py` and `build.py`;
  - `rosters/README.md`;
  - the roster version function `sub_82A08100`, which walks the loaded roster to make its
    base-62 string, so it's a way into the database in memory;
  - `src/nhllegacy_saveimport.cpp`.
- **Output:** `docs/hut/roster-source.md`: the recommended way, with its functions and
  addresses, and the fields it gives.
- **Done 2026-12-20:** [hut/roster-source.md](hut/roster-source.md).
  - **Read the loaded database in guest memory.** A fixed address leads through Datagate to the
    TDB tables, which are byte for byte the file's format, so `tdb.py`'s decoding applies. It
    always sees the active roster, with edits.
  - **When:** on the main thread, in the roster check hook (`sub_831E74F8`) as HUT opens. Key it
    by the game's roster version string.
  - **Player ids:** `game_id` is the id within one loaded roster. Players the 2026-27 roster
    added take a donor's `game_id`, so the same id can be another person in another roster.

**W1-D: the server inside the game, designed.** Static. The Plan agent, opus at high effort.
- **Goal:** a design for the C++ server. It covers:
  - **the listeners:** 42124 for the redirector, 10041 for Blaze, 5077 for `digaprod` over HTTP,
    8008 for the bug reporter;
  - **starting early enough:** listening before the main menu's sign-in;
  - **the code:** the TDF codec, the dispatch table, and how the replies are split into files;
  - **threading and shutdown**, per the SDK hazards;
  - **the save file**, written off the game's thread;
  - **the versions**, taken from the hooks that already exist;
  - **the other online modes** (EASHL, GM Connected, the community hub) when the LIVE layer is on:
    their routes `scripts/routes/online-*.txt` must end on a clean message, not a crash.
- **Output:** `docs/hut/inside-design.md`. It holds the files (`src/hut/*.cpp`), the classes,
  the threads, the tests and an estimate.
- **The test plan in it:** recorded request and reply pairs from the Python server, which the C++
  server must match byte for byte. Every reply is also checked against `blaze-tdf.json`.
- **Done 2026-12-20:** [hut/inside-design.md](hut/inside-design.md). It changed W2-C, W3-B, W3-C,
  W3-D and wave 5 below. The biggest change is that the game's version checks run after the
  server's replies, so W3-D forces them instead.

**W1-E: a tour of HUT.** The live lane. Sonnet, medium effort. Needs 0.1.
- **Goal:** with the Python server, walk every HUT screen reachable today, and log what each
  sends and where it stops (a wait, an error, a crash). The screens:
  - PLAY GAME's options;
  - STORE;
  - MY COLLECTION;
  - AUCTION HOUSE;
  - TOURNAMENTS;
  - the squad screens.
- **Output:**
  - the routes `scripts/routes/hut-tour-*.txt`;
  - `docs/hut/tour.md`: each screen, what it sent, and how it ended;
  - the captures, which stay local.
- **Done 2026-12-21:** [hut/tour.md](hut/tour.md).
  - **The merged build passed its boot and match smoke tests.**
  - **The tour:** 16 runs, of which 15 had no crash or hang. The agent went past its run limit,
    with its presses stuck on HUT's tutorial overlay, so I stopped it and wrote the note from
    its logs.
  - **HUT ONLINE SEASONS crashes on empty replies**, from Sports Seasons and Sports Cups.
  - **Team of the Week downloads a squad through `SquadLoad`** and shows a clean message when
    it gets an empty one.
  - **Nothing gets further without cards.**
  - **The tutorial overlay comes back every run,** because the Python server keeps user
    settings only in memory.

### Wave 2: the slice, one HUT match (2-4 days)

The thing no one has seen. It's done on the Python server, because it changes without a rebuild.

**W2-A: a hand-made deck** (me, or opus at high effort, with the live lane).
- **What:** answered by `hut.py`:
  - about 30 cards for real players of the active roster;
  - coins and a squad;
  - **an opponent squad of 20 cards** for `SquadSearch` and `SquadLoad` (W1-B).
- **The cards:** each is the minimal card in `docs/hut/carddata.md`:
  - `DBID` = the player's `game_id`, `SUB` = `POSI` = his position;
  - `TMID` and `PTID` = his team's index;
  - `CID` above 0, contract games (`USRE`) and career length (`FTNS`) above 0.
- **Where the values come from:** the saves' roster, read with `scripts/roster/tdb.py` on this PC.
  The values stay in `out\`; none go in the repo.
- **Keep Util's user settings in `hut.json`** (`userSettingsSave`/`Load`), so "never show again"
  on HUT's tutorial sticks and the routes stop landing on it (W1-E).
- **Check:** MY COLLECTION shows the cards with names and ratings, and the squad screen fills.

**W2-B: a match against the CPU from HUT** (the live lane).
- **The replies,** P0 in W1-B's order:
  - `SquadSearch` and `SquadLoad` (the opponent);
  - `matchRegisterStart` and `playGame` (`STAT` 1, at kickoff);
  - after the match, `playGame` (`STAT` 2: add the game's `CRED` to the coins and return the
    balance), `matchRegisterFinish` and `playedGameReward`;
  - `changePlayers`, and `logout` when leaving HUT.
- **Never send an SDK error or the database error:** those drop the connection.
- **First question the slice answers:** does the CPU match need the downloaded squad, or can an
  NHL team be the opponent (W1-A versus W1-B)?
- **Try the error baseline early.** Answer Sports Seasons (0x816) and Sports Cups (0x815) with a
  Blaze error instead of an empty reply, then press HUT ONLINE SEASONS (`hut-tour-play.txt`):
  today it crashes (W1-E). A clean message there means the C++ server's baseline works.
- **Check:**
  - the match loads the squad's players;
  - the reward screen shows, and the coins change;
  - after a restart, `hut.json` brings them back.

**This is the done-when on the dev server, and the go/no-go.** If a HUT match can't be started,
stop and re-plan before building content.

**Meanwhile, static, in worktrees:**

**W2-C: the TDF codec and Blaze framing in C++.** Sonnet, medium effort. About 3 days.
- **Files:** `src/hut/tdf.{h,cpp}` and the framing.
- **Recording in `nhl_server.py`**, which this task owns (design in `docs/hut/inside-design.md`,
  point 8):
  - `--record DIR` writes every packet in and out;
  - `--clock` fixes the time;
  - `--replay` makes the replies again with no game;
  - a script scrubs the XUID and gamertag.
- **Check:** byte for byte with `server/blaze/tdf.py` on the recorded, scrubbed packets in
  `tests/hut/golden/`. Sessions holding catalog cards stay in `out\hut-golden\`.
- **Tests:** a host-only `hut-tests` exe under ctest (no SDK, `ws2_32`). These are the
  project's first ctest entries.
- **Open question it owns: replies over 64 KB.** The frame header's length is 16 bits, and a
  `deckInfo` with a few hundred cards could pass it. Read the game's frame decoder for a longer
  length, or plan to page the replies.

**W2-D: the reply checker.** Sonnet, medium effort.
- **What:** `tools/hut_check.py` decodes every reply in a server log or packet dump and checks it
  against `out/hut-spike/blaze-tdf.json`: unknown tags, wrong types, wrong list element types.
- **Use:** every reply task after this must pass it.

### Wave 3: the content and the server in the game (about a week)

**W3-A1: the roster snapshot.** Sonnet, medium effort. 1-2 days (W1-C's estimate). Its own
worktree.
- **Files:** `src/hut/roster.*`, and the snapshot taken in the roster check hook.
- **What it does:**
  - walks W1-C's chain from the fixed address to the TDB tables;
  - copies the bio, skater, goalie, player and team tables a card needs into host memory, on
    the main thread, in the `sub_831E74F8` hook as HUT opens;
  - hands the copy to the server through `GameInfo`.

  It doesn't read the roster from the `sub_82A08100` hook alone: `sub_831E7410` calls that on a
  roster loaded only for a check.
- **Rule:** the server thread never reads guest memory, since roster loads free and move the
  tables.
- **Tests:**
  - the decoder on `tdb.py`'s format;
  - a snapshot taken twice from the same roster is the same.

**W3-A2: the catalog.** Opus, high effort. Its own worktree. Needs W3-A1.
- **Files:** `src/hut/catalog.*` and `assets/hut/recipe.toml`.
- **What it does:**
  - **one card per player** (skaters and goalies) in the snapshot, as W1-A mapped them;
  - **ratings stay the roster's:** the match reads them by `game_id`, so a card holds only what
    its screens show;
  - **`RTNG` and the five `ATTR` values** by our formula from the roster's ratings, weighted by
    HUT's own `gCardOverallWeights_*` (read through the tweak system);
  - **the game's own tiers:** bronze, silver and gold by `RTNG`;
  - **prices and odds** from the recipe;
  - **opponent squads** for `SquadSearch`, made from the snapshot's NHL lines.
- **Not in 1.0:** special editions (`DBID` bits 28-30: legends, all-stars and the like).
- **Keeping cards across roster changes** (W1-C):
  - a card's `game_id` can be another person in another roster, so the save keeps each card's
    person: names, and birth month and day;
  - on a roster change, cards are matched to people again;
  - a card whose person isn't in the active roster stays in the save but isn't sent, and comes
    back when that roster does;
  - so nothing is ever lost. This rule is yours, decided 2026-12-20: missing-player cards stay
    in the save.
- **Tests:**
  - the card count;
  - every field of one known player's card;
  - two builds from the same roster are identical;
  - the person check across the disc roster and the 2026-27 one;
  - `make-release`'s guard finds no EA data in the repo.

**W3-E: keep new players' ids across roster rebuilds.** Sonnet, low effort. Half a day.
- **What:** `scripts/roster/build.py` reuses the last `ids.json`, so a refreshed 2026-27 roster
  doesn't move a new player to another `game_id` (W1-C).
- **Fix on the way:** `rosters/README.md` calls the `ids.json` `row` a game row. It's the
  `game_id`.

**W3-B: the server in the game.** Opus, high effort. Its own worktree. Needs W1-D, W2-C and the
slice.
- **The design:** `docs/hut/inside-design.md` (W1-D). In short:
  - one host thread runs a `WSAPoll` loop, bound to 127.0.0.1 only;
  - the game's sockets are non-blocking and it polls, so nothing waits on the server;
  - the server thread never waits on the game, the UI or the SDK, and never reads guest memory.
    Hooks publish what it needs (a `GameInfo` copy).
- **What:** the redirector, Util, authentication and OSDK parts of `nhl_server.py`, and the
  slice's replies from `hut.py`, on W2-C's codec.
- **Every component we don't serve gets a Blaze error**, never an empty reply. Empty replies
  are what crashed the spike.
- **Ports:** the game uses 5077, 42124 and 8008, plus Blaze on the port the redirector names. The
  server listens on free ports, and the `NetDll_connect` hook moves the game's three fixed ports
  there. In developer mode (`hut_server` set to an address), the Python server keeps the fixed
  ports.
- **When it runs:** it binds in `OnTitleLaunch`, before `title.Launch`, so the first connect
  (about 0.5 s in) finds it. A second launch (a title restart) mustn't start it twice. It stops
  in `OnStop`, with a bounded join.
- **Settings:** `nhllegacy.hut` (the player's switch: the LIVE layer, the profile's own XUID and
  the server) and `nhllegacy.hut_server` (`internal`, or the Python server's address).
  `online` and `online_keep_xuid` go.
- **The spike's diagnostic hooks go:** the allocation helper, the roster logging, and
  `NHL_TRACE`/`CountCall` on the hot path (`XNotifyGetNext` runs ~50,000 times a second). The app
  F4 answer goes after one live run without it. The table is in the design, point 7.
- **Check:**
  - the recorded slice session's replies, byte for byte;
  - the slice played again with no Python running;
  - quitting with HUT open takes the usual ~2.5 s, and "Restart" works;
  - HUT's menus at 60 and 120 fps with the server running.
- **Size:** 8-10 days with the codec done (the design's estimate).

**W3-C: the save.** Sonnet, medium effort.
- **Files:** `src/hut/save.*`.
- **Where:** the HUT progress, one file per profile in the user folder (beside the profile's
  saves).
- **How it's written:**
  - with a version number in it;
  - to a temp file, then renamed;
  - with the last good copy kept.
- **Also kept in it:** Util's user settings (`userSettingsSave`), which Python keeps only in
  memory, so first-time screens don't come back every run.
- **Read the Python save once,** so the slice's hand-made deck carries over.
- **The launcher:** add it to the files an update must never replace (`Dock.Launcher`'s
  player-owned list) and to the problem report.
- **Check:** a kill during a save, then the next start reads the last good copy.

**W3-D: the roster and tuner checks report "current".** Sonnet, medium effort. Half a day.
- **Changed by W1-D:** the game builds its roster version, and reads its tuner CRCs, only
  *after* the server's `OSDK_ROSTER` and `OSDK_CUSTOM_DATA` replies. The logs show the reply at
  21:56:04.530 and the check at .544. So no hook can hand the values to the server in time.
- **What:** with HUT on, the hooks on `sub_831E74F8` (the roster check) and `sub_831443E8` (the
  tuner check) call the game's function, then report "current" and "no update". Edited and
  downloaded rosters never prompt, and nothing crosses threads. The server still sends the last
  values a hook saw, or the disc's.
- **Fallback:** call `sub_82A08100` ourselves before the Blaze login, if forcing the checks
  breaks something else that reads them (W1-B may say).
- **Check:** no update prompt with the disc's roster, and none with the 2026-27 roster save
  loaded; HUT opens, and the cards still find their players. That's `m7.versions`.

### Wave 4: the rest of HUT, in C++ (about a week)

**Python is frozen from here.** Each group gets its own file and worktree. They're written side
by side and tested one after another in the live lane. Every reply passes W2-D's checker. Opus
for the groups that need reading the game, sonnet for the ones already clear.

| Task | Commands | Notes |
|---|---|---|
| **W4-A: packs and the store** | `storeGetPackGroups`, `storeGetPackTypes`, `storePackQuantities`, `storeConsumePack`, `storeRefresh`, `storePackRewards`, `createPack`, `discardCard` | Odds from the recipe, duplicates (`DUPL`), quick-sell for coins |
| **W4-B: rewards and staff** | `playGame`, `playedGameReward`, `staffBonus`, `completion`, `getDailyRewardsInfo` | The game works out a match's coins itself (`CRED`), so the server mostly keeps the balance. `getGameRewards` isn't HUT's (off) |
| **W4-C: tournaments** | `tournamentList` and the `trnmnt*` commands, `tournamentCreateTrophyCard` | Single player only. Demo mode's 16-team knockout is a model |
| **W4-D: the auction house** | `isSearch`, `isStart`, `isWatchList` and the rest of `is*` | Simulated, off only if it can't be worked out right (decided 2026-12-21, call 3) |
| **W4-E: cards in play** | `applyCard`, `consumeCard`, `changePlayerInjury`, `moveCard` | Only what W1-A and W1-B show the game enforces |
| **W4-F: a new player** | Name Your Team, the abbreviation, the free starter pack, `resetUser` | The flow demo mode stalled in. Check it with the real server |

### Wave 5: finish (2-3 days)

- **The online layer, for HUT only.** It's on when HUT is enabled (whether HUT is on by default
  is your call then).
- **The other online modes** (design point 6) must end on a clean message:
  - run each `scripts/routes/online-*.txt` route with the LIVE layer on, and log what each sends;
  - the baseline is W3-B's Blaze errors;
  - a cheap probe first: refuse multiplayer privileges to everything but HUT
    (`XamUserCheckPrivilege`);
  - if the errors' messages aren't clean, gate the menu's sign-in check for every item but HUT
    (about a day of reading the front end).
  - Also try Offer Code Entry, the EA Sports Media Hub and Roster Management's download.
  - **HUT ONLINE SEASONS is inside HUT's own menu,** so it must end clean before 1.0, whether
    by the errors or by a gate (W1-E: it crashes on empty replies today).
- **The firewall:** no Windows Firewall prompt on a clean PC (the server binds 127.0.0.1 only).
- **Tests:**
  - a HUT smoke test (`tests/smoke.json`): boot, HUT, and MY COLLECTION shows a fixed deck,
    which the server's debug commands grant (DEV-TOOLS-PLAN step 5);
  - the done-when on a release kit build, at 60 and at 120 fps, then once more with the 2026-27
    roster loaded.
- **The launcher:** a HUT row on the settings page, and possibly a "reset HUT" button.
- **Docs:**
  - LOG entries;
  - ROADMAP, `roadmap.json` and the live roadmap;
  - the README's known issues;
  - `1.0-PLAN.md`.

## Lanes

| Lane | Wave 1 | Wave 2 | Wave 3 | Wave 4 | Wave 5 |
|---|---|---|---|---|---|
| Static reading (opus) | W1-A, W1-B, W1-C, W1-D | | | Reading for W4-C and W4-E | |
| Writing (worktrees) | | W2-C, W2-D | W3-A1, W3-A2, W3-B, W3-C, W3-D, W3-E | W4-A to W4-F | Cleanup |
| Live (one game at a time) | W1-E | W2-A, W2-B | Integration of W3 | Each W4 group | The done-when |
| Me | 0.1-0.3, reviewing the notes | The go/no-go | Merges | Merges | Release check, docs |

At most 5 agents run at once, under the session's 10. The live lane is the bottleneck, so static
work is lined up to keep it fed.

## How a brief is written

Every subagent gets a brief, which is all it knows:
- the goal and the done-when;
- the files it owns and the files it may read;
- what's ruled out (what an earlier task settled);
- the rules above, pasted in;
- the output's form;
- the model and the effort.

For static readers:
- the recompiled code is in `generated/`; look up guest addresses there;
- `tools/blaze_*.py` read the message layouts;
- they don't run the game.

For the live lane:
- `scripts/autoplay.ps1`, or the exe started directly for runs with the server, on a copy of the
  saves;
- check that no other copy of the game is running first;
- server logs go in `captures/<run>/`.

## Roadmap changes proposed (applied at 0.2)

- **`m7.switches`:** done 2026-12-20, from `dev-tweaks` (`1b0e26a`).
- **Add `m7.slice`** (weight 1), before `m7.replies`: "One HUT match played from a hand-made deck
  on the dev server: the go/no-go before the content."
- **`m7.inside`:** gets call 2's answer as its note (in the game, C++, loopback; 2026-12-20).
- **M7's doc:** this plan, with HUT-SPIKE.md linked from it.

## Risks

| Risk | What we do |
|---|---|
| A HUT match needs more than the cards: team ratings, chemistry and lines the server worked out | The slice comes before the content. W1-B looks for the fields the match reads |
| A card's `game_id` is another person after a roster change (W1-C) | The save keeps each card's person and matches again; a card with no match is kept, not sent (W3-A2) |
| The CPU match needs a downloaded opponent squad (W1-B, medium) | The slice hand-makes one; the catalog makes them from NHL lines |
| Players new in 2026-27 have no photo (`artid` 0, W1-C) | See what the card shows for them; a plain silhouette is fine |
| The server's thread runs into the SDK's threading hazards | W1-D designs around them; W3-B is checked under load at 60 and 120 |
| A save is lost or damaged | Temp file then rename, the last good copy kept, a version number |
| The server isn't listening before the main menu's sign-in | Start it at title launch; W1-D checks the timing |
| Turning on the LIVE layer breaks the other online modes | Blaze errors for every component we don't serve from W3-B's first build; their routes run in wave 5; a menu gate if the errors' messages aren't clean |
| A reply passes the frame's 16-bit length (a large collection in `deckInfo`) | W2-C reads the game's frame decoder; else the replies are paged |
| The server's fixed ports are taken on a player's PC (8008 is common) | Free ports, with the game's connects moved there by the hook |

## Estimate

By the plan, 4-6 weeks part-time:
- wave 1: 1-2 days;
- the slice: 2-4 days;
- waves 3 and 4: about a week each;
- wave 5: 2-3 days.

M5 and M6 went several times faster than their plans, and the live roadmap scales the forecast by
that. The slice is the one place it could slip by weeks rather than days.
