# HUT's catalog source: reading the roster from inside the game (W1-C)

Written 2026-12-20 for M7 ([M7-PLAN.md](../M7-PLAN.md), task W1-C). Static work only: the
recompiled code, the guest image `out/guest-image.bin`, the disc's `db\nhlng.db` (read into
`out\hut-w1c\`, never into the repo) and our roster scripts. Nothing here was run in the game;
way 1 since has (`hut-in-c4`, `kit-m7-new`: the roster is read at HUT's roster check).

The question: how C++ in `nhllegacy.exe` lists every player and team, with what a card needs,
from the roster the game is actually using.

## The answer

**Read the loaded database in guest memory, on the game's main thread, when HUT checks the
roster.** Key the catalog by the game's own roster version string.

Why:

- **It's always the active roster.** Memory holds whatever the game last loaded or changed: the
  disc's roster, a ROSTER save (ours or the player's), a roster picked in CUSTOMIZE > Load, an
  online roster, and edits made in the menus but not saved. Reading files can't see the last
  two, and has to guess which save was loaded.
- **The in-memory tables are the file's format.** Each table's field descriptors and records
  are read from the file byte for byte. `tdb.py`'s field decoding works on memory unchanged.
- **The game already tells us when.** HUT calls the roster check on the main thread every time
  it opens. `src/nhllegacy_online.cpp` already hooks it.
- **It's small.** About 400–500 lines of C++ with tests (see "Size of the work").

Reading `db\nhlng.db` and the ROSTER save from disk (way 2) is the fallback only for tests and
tools. It's compared in "Way 2" below.

## Where the database is in memory

The game uses EA's TDB library (bit-packed tables, the file format of `tdb.py`) with EA's
"Datagate" layer on top (`Datagate::Database::Constructor` at `8234B65C`). Datagate adds the
real table names, the save groups and queries.

### The chain from a fixed address

| Step | Read | What it is | Sure? | Shown by |
|---|---|---|---|---|
| 1 | `be32(0x83D93ADC)` | holder (a 4-byte heap block); 0 before the database exists | High | `sub_8256F748` returns it; `sub_8256F418` creates it |
| 2 | `be32(holder + 0)` | Datagate manager | High | `sub_83612EF0` (`lwz r3,0(r3)`); `sub_82A07D88` returns it |
| 3 | `be32(manager + 8)` | the Datagate database | High | `sub_82A08100` passes it to every lookup; `sub_827AE6B0` stores it there |
| 4 | `be32(dgdb + 12)` | the TDB database | High | `sub_827AE6B0`: `stw r3,12(r31)` after `sub_82799698` opens it |
| 5 | `be32(tdb + 12)` | the first TDB table; the next is at table `+40` | High | `sub_82799B50` walks this list |

Other globals:

- **`0x83DA3A00`**: the guest `CRITICAL_SECTION` every TDB call takes (`RtlEnterCriticalSection`
  is `0x8398CAEC`, leave is `0x8398CADC`). High.
- **`0x83D947A8`**: the head of all open TDB databases, linked at `+16`. There are others than
  the roster's (`db/draft_roster.db`, `db\dynamic_ratings.db`), so use the chain above. Medium.
- **TDB database `+24`**: a busy byte, set to 1 while a load or save runs (`sub_827AE940`,
  `sub_827B8AA8`). TDB calls return error 31 while it's set. High.

### A TDB table in memory

Made by `sub_8279D810` from the file's 40-byte table header (read from its `+4`), then the field
descriptors and records read straight from the stream (`sub_8279D0D8`).

| Offset | Size | Field | File header offset | Sure? |
|---|---|---|---|---|
| +0 | 4 | shortname (4 ASCII bytes, e.g. `cPbu`) | (index) | High |
| +4 | 2 | capacity (rows allocated) | +20 | High |
| +6 | 1 | field count | +28 | High |
| +8 | 4 | owning TDB database | | High |
| +12 | 4 | record size in bytes | +8 | High |
| +36 | 4 | flags (low bit cleared) | +4 | High |
| +40 | 4 | next table | | High |
| +56 | 4 | records (capacity × record size) | | High |
| +60 | 4 | variable-length data (field types 13–15; none in the roster tables) | | Medium |
| +64 | 4 | bit offset of the row's "deleted" bit: always the record's last bit | +12 | High |
| +68 | 4 | size of the variable-length data | +16 | Medium |
| +76 | 2 | rows in use (count) | +22 | High |
| +84 | 16 × n | field descriptors, exactly as in the file: type, bit offset, shortname, bits | +40 | High |

- **A row is live** when its index is below the count (`+76`) and its deleted bit is 0. The
  table checksum `sub_827A25B0` skips rows that way. High.
- **The disc's rows all have the bit clear.** Rows past the count in a ROSTER save are `0xDB`
  bytes, so the bit is set (`rostersave.py`). Checked on the disc's tables.
- **Fields decode as in `tdb.py`:** most significant bit first, from the record's start. Type 0
  is a NUL-padded string, 2 signed, 3 unsigned.
- **Capacities change at run time.** A ROSTER save's tables are bigger than the disc's (skater
  equipment 7,331 rows against 5,066), and `sub_827B9110` grows a table. Never cache a table
  pointer or its records pointer: find the table again each time.

### Datagate's view (not needed, but it explains the leads)

- **The Datagate database:**
  - `+28` table descriptors, 68 bytes each, sorted by name hash; `+32` their count;
  - descriptor `+8` the name hash, `+12` the shortname, `+32` the TDB table;
  - `+68` save-group count, `+76` save groups, 28 bytes each: `+8` hash, `+12` table count,
    `+20` an array of descriptor pointers.
- **Names are hashed** by `sub_827B6708`: CRC-32 with the usual reflected table (at
  `0x82304320`), start 0, no final XOR, each byte with bit `0x20` cleared. The same hash names
  tables, fields and save groups. Checked against every table name in the meta file and every
  constant below.
- **Lookups:**
  - `sub_827B5D40(dgdb, hash)` finds a table by name hash;
  - `sub_827B5D48(dgdb, name)` and `sub_827B5DB0(dgdb, hash)` find a save group;
  - `sub_82799B50(tdb, shortname)` finds a TDB table. It moves the table to the front of the
    list, so our code doesn't call it; it walks the list without changing it.
- **The table enum** at `0x82056F48` is the tables' name hashes in alphabetical order (checked
  for the first 48). The save
  groups are at `0x82057188`: 12 bytes each, the hash, the name, flags.

### What the roster version reads (`sub_82A08100`)

- **Its 54 characters** are 9 values of 6 base-62 characters each (digits at `0x820574A0`).
- **The first value** is the checksum of the `rosterupdate` save group (hash `0xE44563C1`, 35
  tables), from `sub_827B89E8` → `sub_82799A40`.
- **The other 8** are single tables, by the enum indexes at `0x82057480`:
  - `exhibitiondlcnew`, `exhibitionfreeagents`, `exhibitiongoalieai`;
  - `exhibitionplayerbiotable`, `exhibitionplayers`, `exhibitionrostertable`;
  - `exhibitionskaterai`, `favoriteteamschedule`.
- **Each checksum covers the live rows' bytes** (`sub_827A25B0`), so any change to a player,
  team or line changes the string.
- **Its first argument is unused.** It takes the buffer in `r4`, at least 55 bytes. High.

Every table a card reads is covered: the players and ratings tables directly, `exhibitionteams`
through the `rosterupdate` group.

## The tables and fields

From the disc's database (`tdb.py DB META`). Shortnames are the file's and memory's keys. Field
shortnames are the same in every table that has the field (`game_id` is `zIBw` everywhere).

| Table | Short | Record | What a card uses |
|---|---|---|---|
| `exhibitionplayerbiotable` | `cPbu` | 132 B | `game_id` `zIBw` (14 bits), `firstname` `PedH` (25-byte string), `lastname` `RMbQ` (25), `position` `aljv` (3 bits: 0 C, 1 LW, 2 RW, 3 D, 4 G), `handedness` `pkRG` (1: 1 = right), `jersey` `tRVs` (7), `team` `BSXd` (8: team row + 1, 0 = none), `proteam` `WBbd`, `active` `NYKk`, `height` `QBpy` (in − 54), `weight` `WZNs` (lb − 120), birth `year` `dnFq` (− 1900) / `month` `pLKJ` (0-based) / `day` `iwsK` (0-based), `intlcountry` `hleL`, `headid` `DaPp`, `artid` `rnOl`, `hasportrait` `LcvS`, `rookie` `vnCd` |
| `exhibitionskaterai` | `yvSd` | 52 B | by `game_id`: the 6-bit ratings `c_*` (stored − 36), e.g. `c_speed` `bEdA`, `c_offawareness` `VlLd`, `c_defawareness` `OTvp`, `c_passing` `oRUd`, `c_wristaccuracy` `ObeE`, `c_slapshotpower` `DCvJ`, `c_faceoffs` `KrwV`, `c_bodychecking` `oisw`; `playerstyle` `sFgQ`; `c_potential` `koEt` (not biased) |
| `exhibitiongoalieai` | `yuHm` | 36 B | by `game_id`: goalie ratings `c_*` (− 36), e.g. `c_positioning` `fdgB`, `c_reboundcontrol` `SiKH`, `c_5hole` `nMNR`, `c_gsh` `DTrq`, `c_gsl` `ejux`, `c_ssh` `vcIl`, `c_ssl` `mshm`, `c_breakaway` `Nhuq`; `playerstyle` `sFgQ` |
| `exhibitionplayers` | `caBZ` | 4 B | `playerid` `qFky` (= `game_id`) ↔ `index` `qEfv` (what rosters point at); `table` `BERR` (0 for these players) |
| `exhibitionrostertable` | `ulGe` | 16 B | `team` `BSXd` (team row, 0-based here), `playerindex` `TWSX`, `jersey` `tRVs`, `captain` `lcCm`, `rosterstatus` `jZSh`, 71 one-bit line slots (`l1c` `ctKP`, `g1` `WPGf`, …) |
| `exhibitionteams` | `ttOk` | 160 B | `index` `qEfv`, `abbrname` `nnsx`, `shortname` `ITNQ`, `fullname` `JkmY`, `league` `jjMx`, `active` `NYKk`, `artabbr` `RPbr`, `conferencegroup` `uTwO`, `divisiongroup` `KMGC`, colours `primarycolor_r/g/b` `AmXZ`/`jeqM`/`QWUE` |
| `exhibitionfreeagents` | `QEoV` | 4 B | `playerindex` `TWSX` |

How they join (from `build.py`, which builds rosters that load):

- **A team's players:**
  - rows of `exhibitionrostertable` with that `team`;
  - each row's `playerindex` → `exhibitionplayers.index`;
  - that row's `playerid` = `game_id` → the bio, skater or goalie row with the same `game_id`.
- **A goalie** has `position` 4 and a row in `exhibitiongoalieai`; a skater has a row in
  `exhibitionskaterai`.
- **The NHL teams are rows 0–29** of `exhibitionteams`, and the All-Star teams 30 and 31. A
  card's league filter is `league`.

**Any other field** is a lookup in `out\hut-w1c\nhlng-meta.xml`'s table (made by
`tdb.py`/`build.py` from the player's own disc): name → shortname, then read it with the same
decoder. A field outside these seven tables needs no new code, only its table's shortname.

**The overall isn't a field.** The game never reads the stored `c_overall`. It computes one from
the attributes (`worth2.brk`; [POST-1.0-PLAN.md](../POST-1.0-PLAN.md), "OVR formula"). HUT also
has its own weights, the tweaks `gCardOverallWeights_Forwards/_Defense/_Goalie` under
`HUT/CardOverall` (W1-A's area). The catalog takes the raw attributes. The card's overall is
HUT's formula over them, computed by us or by calling the game's function on the main thread.
Which one is open.

## When the roster changes, and how our code knows

What changes the tables in memory (from the code; the triggers are partly guesses):

| Change | Where | Sure? |
|---|---|---|
| Boot: the disc's `db\nhlng.db` and `-meta.xml` load | `sub_827AE578` → `sub_827AE6B0` (Datagate name `NHL07NG` at `8234B694`) | High |
| A ROSTER save is applied: at boot (the newest one, M5's finding) or from CUSTOMIZE > Load | `sub_82A15228` / `sub_82A150B8`: reset the `rosterupdate` group's tables from `nhlng.db` (`sub_827B8EF8`), then load the save's database on top (`sub_827AE8F8` → `sub_82799BE0`, mode 3: replace) | Medium (that these are the ROSTER loaders is a guess from the group they use) |
| An online roster | `sub_82BB6F98` (loads a downloaded buffer on top), `sub_831E7410` (loads one, checks its version, and puts the old one back if it doesn't match) | Medium |
| Edits in the menus (edit player, trades, signings) | the tables are written in place, e.g. `sub_82BEB950` | Medium |

- **All of them set the byte `0x83A38FB8` to 1.** But the game's own `sub_82B81B58` clears it, so
  we can't poll it.
- **The roster version string changes with every one of them.** It checksums the live rows of
  every table the catalog uses.

**How our code knows:** take the snapshot in the existing `sub_831E74F8` hook
(`nhllegacy_online.cpp`), after the original returns:

1. Call `sub_82A08100` with a guest buffer, or keep the string from the `sub_82A08100` hook when
   its caller was `sub_831E74F8`.
2. If the string equals the catalog's, do nothing.
3. Otherwise, read the seven tables into host structs. Rebuild the catalog off the game thread
   from those structs.

Why that hook:

- **It runs on the main thread.** Run hut-spike27's log shows `[net] local roster version` on
  `t09168`, the thread that logs the game's start-up banner.
- **It runs every time HUT opens,** before the card searches.
- **The game has just walked the same tables itself.** It took about 14 ms (39.699 → 39.713 in
  that log).
- **Not inside `sub_831E7410`.** It calls `sub_82A08100` on a roster it loaded only to check,
  then may put the old one back, so the `sub_82A08100` hook alone isn't a safe place.

Rules for the reader (from the memory notes and the above):

- **No reads from the server's thread.**
  - A roster load replaces tables and frees their memory, and a grown table moves its records.
  - A host thread reading then can see freed pages: wrong data at best, an access violation at
    worst.
  - The snapshot is copied out on the main thread, then handed over under a host mutex.
- **Skip the snapshot while a load runs.** Check that the TDB database's busy byte (`+24`) is 0;
  `0x83BCE462` is 1 during the roster loads above. Optional:
  `RtlEnterCriticalSection(0x83DA3A00)` around the read, called from the hook as other hooks
  call guest functions.
- **No `GetState`** from either side.

## Way 2: reading `db\nhlng.db` and the ROSTER save from disk

What it takes:

- **The disc's database:**
  - the EB v3 reader is already in `src/nhllegacy_mods.cpp`;
  - a C++ port of `tdb.py`'s reader, about 200 lines;
  - `nhlng-meta.xml` isn't needed, since shortnames are enough.
- **The save:**
  - `gamesave.py`'s container: a 16-byte name, a CRC, then sections;
  - section 1 is a little-endian length and a zlib stream; `stb_image.h`'s zlib decoder is in
    `thirdparty`.
  - Then lay the save's tables over the disc's, as the game does: the `rosterupdate` tables come
    from the save, the rest from the disc.
- **Which save:**
  - the newest `ROSTER <time>` under the profile's `454109EC\00000001` is right only at boot;
  - CUSTOMIZE > Load, an online roster or a menu edit makes it wrong;
  - knowing those needs hooks on the load paths anyway.

Verdict:

- **It's more code than way 1, and still wrong in those cases.** Use it only as the test
  harness.
- **The same decoder,** given a table view (records, record size, count, deleted bit, field
  descriptors) built from a file header instead of a guest table, lets unit tests run on the
  player's `nhlng.db` with no game.

## Player ids

- **Within one loaded roster, `game_id` (`zIBw`, 14 bits) is the id.** Bio, skater and goalie rows
  have it, `exhibitionplayers.playerid` is it, and rosters reach it through `index`. High.
- **A player in both the disc and the 2026-27 roster keeps his `game_id`.**
  - `build.py` matches the 272 players by birth date and last name and writes into their own
    rows; the `ids.json` `ea_id` is that same `game_id`.
  - Their bio changes: birth years move back 11 years, and the names are ours.
- **A player the 2026-27 roster added takes a donor's `game_id`:** a 2015 veteran's. So the same
  `game_id` is a different person in the disc's roster and in ours.
  - `ids.json`'s `row` is that `game_id`, not a row number.
- **A rebuild can move a new player to another `game_id`.**
  - `build.py` starts from the disc every time and hands out donors in order.
  - It doesn't read the previous `ids.json`, so a refreshed `facts.json` (a trade, a call-up)
    can shift who gets which donor.
  - Players created in the game probably get new ids (a guess: the save's tables have spare
    rows).

What this means for HUT:

- **A card can point at a new player.**
  - He's an ordinary row: bio, ratings, a roster spot, an `exhibitionplayers` entry.
  - But `headid` is a generic face, and `artid` 0 and `hasportrait` 0 mean no photo. What the
    card viewer shows then is open (W1-A).
- **An owned card must not trust `game_id` alone across roster changes.**
  - Store with it a person check: first and last name and birth month and day (the year shifts
    with `--year-shift`).
  - When the roster's version changes, re-match owned cards by that check. A card whose person
    is gone stays owned but shows as retired, or is refunded: a design call.
- **Suggested fix in our tools (small):** let `build.py` keep a new player's previous `game_id`
  from the last `ids.json`, so our own roster updates never move a card.

## Size of the work (way 1)

| Piece | Lines (rough) |
|---|---|
| Guest reader: the chain, table by shortname, row liveness, field decode | 150 |
| Snapshot: the seven tables into host structs (players, ratings, teams, roster spots) | 150–200 |
| Hook glue in the `sub_831E74F8` hook, version check, hand-off under a mutex | 50 |
| File-backed table view and unit tests on the player's `nhlng.db` | 100–150 |

About 1–2 days for one agent (sonnet, medium). The catalog itself (rarity, prices, the card
overall) is wave 3's.

## Open questions

1. **Is the `sub_831E74F8` hook reached before the first card search every time?** It was in the
   spike's runs (called more than once per HUT entry). An in-process server that answers the
   roster check differently should keep it that way.
2. **Which functions load a ROSTER save at boot and from the Load menu?** `sub_82A15228` and
   `sub_82A150B8` are the guess. Not needed for way 1, but needed to log or hook it.
3. **After a mode-3 load, is the Datagate descriptor's `+32` updated?** `sub_827B9B28` re-points
   it; `sub_827AE940` may not. Way 1 walks the TDB list instead, so it doesn't matter, but don't
   use descriptor `+32`.
4. **What the card's overall is,** and whether the HUT match reads the exhibition tables or its
   own copy of the card's ratings (W1-A).
5. **What a card shows for a player with no photo** (the 2026-27 roster's new players). Seen: a silhouette
   with his name (`hut-in-c2`, the lines screen).
6. **The person check** for owned cards across roster changes, and what to do when the person
   is gone: a design call for wave 3.

## Scratch (not in the repo)

`out\hut-w1c\`:

- `nhlng.db` and `nhlng-meta.xml`: the player's own, read from `cacheboot.big`;
- `tables.txt`: `tdb.py`'s table list;
- `all.asm`: every function's PowerPC text from `generated/`;
- `fn.py`: prints one function;
- `dghash.py`: the name hash, checked against the meta file.
