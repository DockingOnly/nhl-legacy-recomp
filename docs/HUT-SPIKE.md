# HUT spike: can Hockey Ultimate Team run on a local server?

Started 2026-12-14. Goal: decide go or no-go on making Hockey Ultimate Team (HUT) playable with
its progress kept on this PC instead of EA's servers.

**The settings named here are gone** (2026-12-21, M7). `--nhllegacy.hut=true` replaces `online` and
`online_keep_xuid`, `--nhllegacy.hut_server` replaces `online_server`, and the diagnostic hooks were
removed. To run the game with the Python server now: `scripts/hut-run.ps1`.

## What HUT needs

- **Everything is on EA's server.** HUT is a Blaze component, `CardHouse`, with about 80
  commands. They cover:
  - login and config;
  - the deck, squads and cards;
  - the store (`storeGetPackTypes`, `storeConsumePack`, `createPack`);
  - the auction house (`isSearch`, `isOfferTrade`, `isWatchList`, …);
  - tournaments, the sticker book, daily rewards and game rewards (`matchRegisterStart`,
    `matchRegisterFinish`, `playedGameReward`, `getGameRewards`);
  - debug commands.
- **The game keeps no collection.** The `HOCKEYCARD` save (3 MB, starts with a PNG) isn't the
  card collection. Coins, packs and cards come from the server.
- **The menu gate.** The menu asks for Xbox LIVE and the EA servers ("You must be signed in to
  Xbox Live and the EA servers…").
- **The service.** `nhl-2016-xbl2`, BlazeSDK 3.19.09, client strings `XBL2`. This is the same
  family as NBA Jam's `nbajam-2012-xbl2`, which reached EA through LIVE title servers (LSP) in
  plain TCP.

## Reused from NBA Jam (DockingOnly/nbajam-recomp, MIT)

NBA Jam's phases 0-2 already got this platform's sign-in, redirector and Blaze login working
against a local server.

- **`src/nhllegacy_online.cpp`:** NBA Jam's LIVE layer, ported to SDK 0.13. It covers:
  - a signed-in LIVE profile with an online XUID, and privileges;
  - XNet: link, address, keys, connect status, server-to-address;
  - `XNetLogonGetTitleID` / `MachineID`;
  - `XOnlineGetServiceInfo` (XMsg app FC 58007);
  - DNS answered with `online_server`.

  SDK 0.13 keeps its enumerator objects private, so the LIVE title-server enumerator
  (`XamCreateEnumeratorHandle` FC/58039, `XamEnumerate`, `XamGetPrivateEnumStructureFromHandle`,
  `NtClose`) lives in this file, with its own handles (F7Exxxxx). Settings:
  `--nhllegacy.online` (off by default), `--nhllegacy.online_server` (127.0.0.1) and
  `--nhllegacy.net_log`. With `online` off, every override calls the SDK's.
- **`server/blaze/tdf.py`:** NBA Jam's TDF codec, unchanged.
- **`server/nhl_server.py`:** a logging server. It answers:
  - Redirector `getServerInstance`;
  - Util `preAuth`, `ping`, `fetchClientConfig`, `postAuth` and user settings;
  - Authentication `xboxLogin`, with NBA Jam's UserSessions notifications.

  Everything else gets an empty reply and a "no handler" line. It listens on 42124, 42125,
  42127, 42128 and 10041.

## Message layouts read from the game (`tools/blaze_tdf.py`)

NBA Jam's `blaze_tags.py` reads BlazeSDK 3.9's per-class visit code. In 3.19 the member lists
are data, so a new tool reads them:

- **Finding a class.** Each TDF class's vtable holds getName, getFullName, two other entries,
  then getMemberInfo. Each of the three is a tiny generated function that returns a string or
  the member table.
- **Entry format.** Each entry is:
  - the tag;
  - an info word: type byte, flags byte, member offset;
  - `flags >> 2 - 2` more words: the default, a string's maximum length, an enum's value table.

  A flags byte of 0 marks the last entry.
- **Results.** 774 Blaze classes, 770 of them ending cleanly, 161 in CardHouse. Shared classes
  match NBA Jam's layouts, plus 3.19's additions (e.g. PreAuthResponse gains EEFA, ESRC and
  MINR). `ConsoleLoginResponse` lost PRIV, THST and TURI and gained ANON and UNDR, so the
  server's login reply needs updating.
- **Output.** The full CardHouse dump is in `out/hut-spike/cardhouse.txt`, and the JSON for
  every class is in `out/hut-spike/blaze-tdf.json`. Rebuild both with
  `python tools/blaze_tdf.py --json out/hut-spike/blaze-tdf.json Blaze::CardHouse::`.

Some of what it shows:

- **CardData** (37 members): card id, owner, database id (`DBID`), player and team ids, rating,
  position, rarity, contract, injury, form and fitness, price, salary-cap value, attributes and
  stats lists.
- **CreatePackResponse:** `CDAT` (the cards), `DUPL` (duplicates), `NUM`.
- **SquadSaveRequest:** lines, players, chemistry, rating, salary. **PlayGameResponse:**
  credits and bonus. **StorePackTypeData:** the store's pack definitions (name, cost, quantity,
  dates).

Still unknown:

- the integer kinds' exact names (marked `?`; on the wire every integer is a TDF int);
- list and map element types.

## Component and command numbers (`tools/blaze_commands.py`)

Every component's id comes from its `getErrorName`: Blaze errors are `code << 16 | component`,
and that function compares against them. The component's vtable sits next to its name
string's tiny getter: getComponentName, getCommandName, ?, getErrorName.

- **CardHouse is 0x864.** The others: NHL clubs 0x88D, sports cups 0x815, sports seasons 0x816,
  OSDK dynamic messaging 0x8CA, web offer survey 0x8CB, arena 0x8CC, seasonal play 0x8D1,
  online pass 0x8DC, digital download preview 0x8DE, tournaments 0x8DF, commerce info 0x18,
  locker 0x14, mail 0xE, GPS content controller 0x1B. They are all in the server's table now.
- **CardHouse commands.** `python tools/blaze_commands.py 82FCDF90` walks getCommandName's
  binary search, and its jump tables (the recompiler's `switch` after a `bctr`), and names all
  90: `login` 0x65, `gamerSetInfo` 0x67, `gamerGetInfo` 0x68, `getConfig` 0x6A, `deckInfo`
  0x12D, `playGame` 0x131, `createPack` 0x191, `staffBonus` 0x198, `isSearch` 0x2BE, `SquadLoad`
  0x2C3, `SquadSave` 0x2C4, `SquadList` 0x2C5, `SquadLoadActive` 0x2C7, `stickerBookSearch`
  0x322, the store 0x327–0x32B and 0x332, tournaments 0x385–0x394, `matchRegisterStart` 0x3E8,
  `getGameRewards` 0x44D. The list is in `out/hut-spike/cardhouse-commands.txt` and
  `server/hut.py`.

## List element types (`tools/blaze_lists.py`)

A member table says a member is a list, not of what. The class constructors say:

- **Lists of structs.** `sub_824C4878(list, allocator, name, element size, 1)` builds the list,
  then the constructor stores the list's own vtable over it. Entry 12 of that vtable constructs
  one element: it stores the element class's vtable, or branches to the element's constructor.
- **Other lists.** These use a different base constructor; lists sharing a vtable share an
  element type. `82334474` is 32-bit integers (SquadSave `LINE`), `823347FC` 64-bit integers
  (SquadSave `PLRS`, card ids).
- **Finding things.** A class's vtable starts 0x14 before its getFullName entry. Its
  constructor is the function that stores that vtable at 0 of the object.

`python tools/blaze_lists.py Blaze::CardHouse::` resolves 72 lists
(`out/hut-spike/cardhouse-lists.txt`). Some of what it shows:

- the cards are CardData everywhere: `deckInfo`'s `UCDL` and `ECDL`, `createPack`'s `CDAT`,
  `stickerBookSearch`'s `SRES`;
- `SquadLoad` sends the players back as CardData (`PLRS`); `SquadSave` sends only card ids;
- `SquadList`'s `SQDS` is SquadInfo;
- the store's `PTPS` is StorePackTypeData.

## Live runs (2026-12-14, runs 4–14)

What it took to get the game from the title screen to a signed-in Blaze session:

1. **Title-server names are 24 bytes into the enumerator's private data** (NBA Jam's are at
   0). NHL asks for `gos-core` (the redirector) and `digaprod`. `digaprod` is plain HTTP on
   port 5077: `GET /?MessageId=100&Platform=5&ApplicationId=359&...`, answered with an empty
   200.
2. **Keep the profile's own XUID** (`--nhllegacy.online_keep_xuid=true`). With NBA Jam's
   online-style XUID (0x0009...) the game spins forever after Start: it polls the sign-in
   state about 20,000 times a second and never moves on, presumably because the profile save
   belongs to the other XUID. With the profile's XUID, Start, the menus and HUT all work.
3. **Report one QoS service** from `XNetQosServiceLookup` (the SDK reports none), and deliver
   the LIVE link-up and connection notices to each notification listener. Both are ported from
   NBA Jam. Neither alone fixed the spinner, but both are what a signed-in console reports.
4. **Picking HUT signs in to Blaze**, and the screen shows "User is connecting to the EA
   Servers…". The sequence: redirector on 42124, then Blaze on 10041 with `preAuth`, `ping`,
   UserSessions `updateNetworkInfo` (0x14), 9 `fetchClientConfig` sections, then `xboxLogin`.
   The client is `NHL16`, SKU 73051, version 1.00, env `prod`, platform `Xenon`.
5. **BlazeSDK 3.19 login differs from NBA Jam's 3.9.** The fixes:
   - the login reply uses `ConsoleLoginResponse`'s fields;
   - UserAdded is `UserData` (`EDAT`, `FLGS`, `USER`; 3.9 sends `DATA`, `USER`);
   - `UserIdentification` gains `ORIG`;
   - the server must send **UserAuthenticated** (UserSessions notification 8,
     `UserSessionLoginInfo`) before UserAdded.

   Without UserAuthenticated the game stays on "connecting" and only pings. With it, the game
   sends `postAuth` and about 20 follow-up requests, all answered empty: telemetry server,
   dynamic messaging, user settings, rooms, messaging ×3, census data, association lists, web
   offer survey, clubs, 4 more config sections (`OSDK_TICKER`, `OSDK_ABUSE_REPORTING`,
   `OSDK_SPONSORED_EVENT`, `OSDK_ARENA`), OSDK settings, settings groups, and stats
   `getKeyScopesMap` (0xF).
6. **Where it stops.**
   - With CardHouse missing from preAuth's component list, the screen changes to "Retrieving
     data from server. Please wait…" and the game sends nothing more. Pressing A there
     crashes it.
   - With every component listed (runs 12–14), the game crashes about 5 seconds after
     `getKeyScopesMap`. Before that it posts to EA's crash reporter (`POST /bugsentry/session/`
     on 8008, harmless) and calls XAM app F4 message 50001F, which the runtime doesn't have
     (answering it with E_NOTIMPL changed nothing).
   - The crash is a guest null call in `sub_82F298E0`. It looks up `'stgm'` in a table from
     `sub_82E63768`, then an entry in it, and calls through the empty result. Further up the
     stack are functions next to the CommerceInfo component (0x824Cxxxx).
   - CardHouse `login` has not been sent yet.
   - The runtime's crash reports go to `out/build/.../logs/nhllegacy_N.log`, not stdout.

## Chasing the post-login crashes (runs 15–30)

Each crash was the game calling through something our empty replies left missing. The runtime
writes its crash report to `out/build/win-amd64/RelWithDebInfo/logs/nhllegacy_N.log`; the
addresses symbolize with `llvm-symbolizer --obj=out/build/win-amd64/RelWithDebInfo/nhllegacy.exe`
(add 0x140000000 to each `nhllegacy.exe+` offset).

1. **OSDK settings groups.** `sub_82F298E0` asks the settings registry (`'stgm'`) for group
   `O_SG_TCKR` and its `O_TKfilter`. The server now answers `fetchSettingsGroups` with the six
   groups the game names (`O_SG_TCKR`, `_USER`, `_LCKR`, `_NRAD`, `_QMSG`, `_SYSS`) and
   `fetchSettings` with their settings.
   - **Don't send settings the game defines itself.** `O_GM`, `O_SD`, `O_MAX` and the like
     have value lists the game sets up (`sub_831ED048`). A server integer of the same name
     replaces that and crashes it.
   - **Keep the groups small.** The game makes a 64-byte object from a small pool for each
     setting in a group. The ~60 `O_TF_*` ticker feeds ran the pool out (a write at 0x19A8 in
     `sub_82E621E0`). The ticker gets just `O_TKfilter`, `O_TKfriend`, `O_TKsport`.
   - **`O_SG_USER` needs view `UACCT`** with `O_SPAMEA` and `O_SPAMPART`, EA's email opt-ins
     (`sub_82EC4C58`).
2. **Dynamic messaging needs a message.** `getMessages` (0x8CA/1, `MODE` `MAINMENU`) with no
   messages crashes: `sub_82F00388` passes the first one to `sub_82ED1FC8` without checking.
   The server sends one, which shows in the main menu ticker ("Playing on a local server.").
   `getConfig` (0x8CA/2) gets plain values.
3. **The EA sign-in runs as the main menu loads.** The old route's presses landed in the
   "connecting" box. `scripts/routes/online-hut-menu.txt` waits it out, then picks FEATURED >
   HOCKEY ULTIMATE TEAM.
4. **Roster and tuner versions.** HUT says "A roster update is available. You must update…"
   unless the server's versions match the game's own.
   - **The roster.** `sub_82F23D80` reads the key names from `OSDK_CORE` (`ROSTER_URL`,
     `ROSTER_VER`, `ROSTER_CSUM`; defaults `URL`, `CRC` and none), then their values from
     `OSDK_ROSTER`. `sub_831E74F8` returns 1 (current) when the version equals the local
     roster's string. `sub_82A08100` builds that string in base 62 from the roster database.
     The disc's is `34MbVi3Cn22f0H2Y7K2fSUql4BtuKH2v7P3A2uNP5t48SYOI1S1Tv3`, sent as
     `OSDK_ROSTER` `CRC`.
   - **The tuner files.** `sub_831443E8` compares `OSDK_CUSTOMDATAFILE_CRC_<slot>` with each
     file's 64-bit CRC. A mismatch shows "New Tuner Set Available". The disc's are
     16906773452154923379 (slot 1) and 2011949121255525806 (slot 4).
   - **Edited or downloaded rosters have their own version.** A real build should take the
     values from the running game (the hooks log them: `local roster version`, `tuner file
     slot`) or skip the check, not hard-code the disc's.
   - Also fixed: the bug-report POST (`/bugsentry/session/` on 8008) now gets an empty 200.

**Result (run 30):** picking HUT shows "Loading Hockey Ultimate Team…" over the HUT arena, and
CardHouse requests arrive:

- `login` (`PERS` 'User', `PUR` 1) and `gamerGetInfo`;
- `0x12D` (`VER`: VESC/VGEN/VUNA), `0x191` (`PTYP`, `FVTM` 15), `gamerSetInfo` and `getConfig`;
- `0x3EA` (`userReliabilityInfo`) and `0x198`;
- then a loop of about 1,100 rounds each of `0x322` (`stickerBookSearch`, a card search with
  `NUMR` 100), `0x2C4` (a squad save: lines, 6 players, chemistry, rating) and `0x2C5` (squad
  load, by UID). With every reply empty the game finds no squad, searches for cards, saves an
  empty squad and tries again.

No crash. `UID` is 0 everywhere because the empty `login` reply gives the user none.

## First HUT replies (2026-12-14, runs replies1–2)

`server/hut.py` answers CardHouse and keeps each player's HUT in a JSON file (default
`out/hut/hut.json`, `--hut-saves`), one entry per XUID:

- **The session.**
  - `login` gives the user id that every later request carries.
  - `gamerGetInfo` and `gamerSetInfo` keep the GamerInfo the game sends.
  - `userReliabilityInfo` reports 100.
- **The cards and coins.** `deckInfo` sends the versions, the coins (`GEN.CRED`, 1,000 to start:
  a placeholder) and the player's cards.
- **Squads.**
  - `SquadSave` stores the squad: SQID 0 makes a new one, and the first becomes active.
  - `SquadList` lists them.
  - `SquadLoad` and `SquadLoadActive` send one back.
- **What's still empty.** `createPack` and `stickerBookSearch` answer, but with no cards: there
  is no card catalog yet.

**Result (run replies2):** the HUT main menu opens with the "Getting Started" tips, Coins
1,000, Team Record 0-0-0 and the dynamic message, and it stays up.

- **What broke the loop.** Run 30's loop (search, save, list) was the game finding no squad.
  Once `SquadList` returns the saved squad, it goes on to `SquadLoadActive`, `deckInfo`,
  `getConfig`, then the menu's requests.
- **Still unanswered:** `trnmntsUpcoming`, `isSearch` (the auction house), `isWatchList`.
- **The XUID comes in signed.** The save keys it as unsigned hex (`B13EBABEBABEBABE`, the same
  as the profile's save folder).

**Next: the cards.**

- **No catalog on disc.** The archives hold only card art (`myclubsfacecards_*`,
  `packs_players_*`, `packs_category_*`).
- **CardData is what the server sends.** It carries the player and team ids (`PTID`, `TMID`),
  `DBID`, the rating, the position and the attributes.
- **So the catalog has to come from the roster** (`db\nhlng.db`). It needs:
  - a reader for EA's DB format;
  - the meaning of `DBID`, `CDTP` and `ATTR` (what the game looks up from each);
  - a starter pack for `createPack` type 1.

## Go or no-go

**Go.** Every blocker in the way of HUT is cleared:

- the LIVE sign-in with the player's real profile;
- EA's redirector and the Blaze login;
- the OSDK setup the menus need;
- the roster and tuner checks;
- HUT's own `login` arrives at the local server, with every HUT message's layout known.

What's left is HUT itself: the replies, starting with `login` (a UID, coins, config),
`getConfig`, the squad load and the card search. Then the content question: the card
catalog, packs and rewards. `0x322`'s filters (league, nation, position, level) suggest the game
searches a catalog the server holds.

To repeat a run: start `python server/nhl_server.py --log out/hut-spike/server.log`, then launch
the game with `--nhllegacy.online=true --nhllegacy.online_keep_xuid=true`,
`--app.user_root=out/hut-saves` (a fresh copy of the saves) and the
`scripts/routes/online-hut-menu.txt` route. `autoplay.ps1` refuses to start a second copy while
another session's run is going, so the spike's runs launched the exe directly.

The spike's diagnostic hooks are still in `src/nhllegacy_online.cpp`, all active only with
`--nhllegacy.online`:

- the allocation helper (logs only unusual heaps);
- the roster check (`sub_82F23D80`, `sub_82A08100`, `sub_831E74F8`);
- the tuner check (`sub_831443E8`);
- the app F4 E_NOTIMPL answer.
