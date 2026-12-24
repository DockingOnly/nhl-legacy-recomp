# After 1.0: a modern league

Written 2026-12-13, after studying [megarohas/nhl-legacy-remaster](https://github.com/megarohas/nhl-legacy-remaster)
(v0.19.1, last push 2026-11-30). This plan picks up once [ROADMAP.md](../ROADMAP.md)'s 1.0 ships (M6 the launcher, M7 HUT, then the release). Linux
and the Steam Deck (M14, once M7) are on hold until further notice (2026-12-20).

The goal is the feature set the remaster shows, built our way. That means a 32-club NHL and AHL, current rosters and
schedule, ratings from the game's own formula, current uniforms, logos, faces and equipment, team tactics, and award
history. Players get all of it as files they install, plus tools that build the rest on their own PC.

## The remaster in brief

- **What it is:** another ReXGlue port of the same `default.xex` (SHA-256 `d818eb15…c55624`, same as ours), on SDK
  0.10 with 7 local patches, plus a large mod pipeline. 817 commits between 2026-10-07 and 2026-11-30. Docs are in
  Russian.
- **No license.** We take facts from it: guest addresses, file formats, what a bug was and why. We never take code.
  This is the same rule as for puckhead73's port. They followed it too: they copied 21 function addresses from that
  port and rewrote the code.
- **They ship no builds.** People build it themselves or get a folder "in person". Most of their visible content is
  personal-use only: kits, faces, masks, sticks and skates from NHL 24 (PS4) and NHL 27 (PS5), a roster built from NHL
  27's database and contract sites that forbid redistribution, and the NHL 12 font and menu. We can't ship any of that,
  and neither can they.
- **What they don't have:** a release anyone can download, frame pacing work, a settings menu, tests. Their render
  path is ROV (exact, slow) by default.

## Ground rules

1. **No code from the remaster** (or puckhead73's port). Facts from their docs, like addresses, table names, formats
   and limits, are fine. We re-check every address against our own build before we use it: some of theirs were
   matched automatically from NHL 13 and are marked as guesses.
2. **We ship facts and our own work, never EA's work** (reworded 2026-12-14 to draw the line between facts and EA's
   expression; it doesn't move toward shipping EA content).
   - **Facts are free, whoever told us them:** names, birth dates, height, weight, handedness, positions, jersey
     numbers, teams, the schedule, results and award winners. We still take them from public sources (the NHL API),
     so everything we ship has a clean source trail. An EA database is only ever a private cross-check on a
     developer's PC.
   - **EA's expression never ships, in any form:** Legacy's own files (beyond the 1.0 rule), anything from other EA
     games, EA's ratings and attribute values, EA database files or tables pulled from them in bulk, and textures,
     meshes, face scans, audio, fonts and menus. "In any form" includes patches, diffs or deltas that rebuild them,
     converted or resized copies, and links to anyone else's copies.
   - **Ratings are ours:** computed from public stats through the game's own OVR formula (M8), never tuned to match
     EA's numbers.
   - **Importer output stays on the player's PC.** Our tools never upload it, pack it into a shareable mod, or put it
     in `Share Logs`. Content sources whose terms forbid redistribution (contract sites) stay out too, whatever the
     data is (decision 2 at the end).
3. **Three kinds of content, kept apart:**
   - **A. Ship it:** built from public facts or our own art. Rosters from the NHL's public API, ratings from stats run
     through the game's own formula, the real schedule, award winners, created uniforms and goalie masks made from
     Legacy's own Create-a-Team pieces or drawn by us. These go out as mod files (database, ROSTER save, textures we
     made).
   - **B. Build it on the player's PC:** tools that read the player's own copy of Legacy, and nothing else, then write
     the result into `mods\`. Examples: logos rendered from SVGs the tool downloads, NHL headshots, cloned arena
     models. We ship the tool, never its output.
   - **C. Importers for other EA games (core, decided 2026-12-13):** read the player's own NHL 24/27/12 files and port
     kits, faces, equipment, masks, the font and the menu. Code only. These are the most work and the most legally
     sensitive. See the decisions at the end. Because we can't ship this content, the importer has to feel like we
     did: see "One-step import" in M11.
4. **Our own tools first.** The 3on3 port (MIT, ours) already has `ea_tdb.py` (the TDB database), `ea_big.py`
   (BIGF/EB archives), `rw4_texture.py` (RW4 `.rx2` textures), `xenos_texture.py`, `apt_dis.py` and `ui_mod.py` (APT
   front-end edits), and a roster pipeline (`fetch_roster_facts.py`, `roster_apply.py`) built on the public NHL API.
   Legacy uses the same formats, so we extend these rather than starting again.

## What 1.0 must already have (M5, so this plan can build on it)

M5 ("Content and mods") is before release. The study changes how we do it:

- **Mod folder = a VFS overlay mounted as `cache:`.** The game itself opens `cache:\<path>` for every file before it
  looks in the `.big` archives. So a host device mounted at `cache:` makes loose files override archive files with
  no repacking. Paths inside a mod are the game's own (`db\nhlng.db`, `rendering\jersey\…`).
  - Load order: the game's own writes, then `mods\my` (always wins), then the other mod folders in `mods\order.txt`
    order.
  - Mods are read-only: a write copies the file to the cache first, a delete hides it for the session.
  - **Build the path index once at start-up and answer from memory.** Their first version checked the disk on every
    lookup and caused 8–14 ms hitches in matches.
  - We already override `NtReadFile` (the read-rate limit), so the read pacing has to cover overlay files too.
  - Uncompressed RW4 files are accepted as-is. The game only unpacks files that start with
    `chunkzip`/`chunkref`/`chunklzx`/`chunlzma` (`sub_8242FC70`).
- **Roster loader = writing a ROSTER save.** At boot the game loads the newest `ROSTER <UTC time>` save, on top of
  the database, so a new `nhlng.db` alone does nothing once a roster save exists.
  - A roster update is a new save folder named newer than all the others, with its `.header` file
    (XCONTENT_AGGREGATE_DATA, 0x148 bytes, UTF-16BE display name).
  - The save must be exactly the size the game computes, or it shows "appears to be damaged". The rule is a
    35-table count table at `0x820574E0`: per table, 749 if its rows are 749 or fewer, otherwise rows + 60.
  - Our loader checks this before writing, and refuses while the game is running.
- **Ready for the importers (added 2026-12-14).** M11's one-step import goes through these same pieces, so M5 builds
  them to be reused:
  - The ROSTER save writer is a library (size rule, CRCs, `.header`) that the roster importer calls too, not code
    tied to our shipped roster.
  - Every player row in our roster pipeline keeps a stable id: the NHL API id, plus the EA id where we know it. Faces
    imported later attach to roster rows by that id, so a roster update never forces a re-import.
  - The overlay has a fixed slot for imported content, `mods\imported\` (below `mods\my`, above shipped mods), and
    the start-up index is tested at importer scale: thousands of files, 2048² textures, with no hitch in a match.

## Feature map

Effort is in part-time weeks for us, with our own tools. Their dates show it's doable: the 32-team code took them
about a week of heavy days.

| Feature (from the screenshot) | Kind | How (facts from the study) | Effort |
|---|---|---|---|
| 32-club NHL (SEA, VGK, UTA for ARI) | A | Data and code, both described below. The biggest job. | 4–6 wk |
| 32-club AHL | A | Same machinery: Coachella Valley and Henderson in Custom Team rows 224/225, Tucson for Springfield. | +1 wk |
| 2026/27 rosters and lines | A | Public NHL API (already in 3on3), lines from public line charts, matched by name and birth date. | 2 wk |
| Contracts | A (partial) | Public cap numbers by hand or from community files; the scrape-friendly sources forbid redistribution. Ship cap/floor/min, plus contracts we can source cleanly. | 1 wk |
| Real 2026/27 schedule | A | NHL API schedule (1,344 games) into `nhlschedule`, `favoriteteamschedule` and `nhlfutureschedule`. | 1 wk |
| Ratings "by the game's own formula" | A | Reproduce the OVR formula (below), then solve attributes from stats so the game shows the OVR we want. | 1–2 wk |
| National teams and All-Star rosters | A | Rows 133–153 (21 national teams) and 222/223, from public rosters. | 1 wk |
| Year moved to 2026/27 | A | About 260 code sites where 2015 is hard-coded (below). | 2 wk |
| Team tactics per club | A | `exhibitionteamstrategies` (61 fields). Unverified that the AI uses them: measure it first. | 0.5 wk |
| Stanley Cup and award history | A | `stockawardstable`, 432 rows, can grow to about 1,700 (11-bit index). | 1 wk |
| Franchise, draft and Be a Pro fixes | A | Mostly bugs that 32 teams expose (below). | in 32-club |
| Logos (UI sets, center ice, puck) | B | Tool renders the NHL SVGs on the player's PC into the six `teamlogos*` sets and `centerlogo_<art>_cm`. | 1–2 wk |
| Portraits | B | Tool fetches NHL headshots on the player's PC and packs `p<artid>.big` (BIGF/APT/XPR2, DXT5). | 1 wk |
| Helmet decals | A/B | `rendering/logo/texlib_A_S_V.rx2`, 256×128 DXT5, from the logo tool. | 0.5 wk |
| Current uniforms | A or C | **A:** our own kits drawn on Legacy's Edge mesh with the in-game number and name system (weeks of art per club). **C:** port NHL 24/27 kits (their hardest work: 350 KB of notes). | A: 1 wk tools + art · C: 6–8 wk |
| Arenas | A/B | Seat colours are a byte patch of `crowd_N.cwd`; new arenas clone a model number (never checked). New bowls weren't attempted. | 1 wk |
| Face scans | C | NHL 24/27 heads share Legacy's base head (same vertices and UVs), so only positions change. | 2–3 wk |
| Sticks, skates, equipment | C | One stick mesh, brand = texture; 11 skate slots; tables in the exe image. | 2–3 wk |
| Custom goalie masks | A (+C) | Original designs (procedural) in free mask slots 292+, editor catalog extended by a hook. | 1–2 wk |
| NHL 12 font and main menu | C | Three TTFs replaced (keep the `name` table); NHL 12 menu background plus two APT bytecode edits. | 1 wk |
| Editor app | — | A roster editor first; an asset browser later. Our own design. | 3–4 wk |
| Commentary choice (added 2026-12-20) | C | Legacy's booth or NHL 27's, in the audio settings: NHL 27's lines given Legacy's line ids and rebuilt into Legacy's banks on the player's PC (M13). | 6–10 wk |
| PA announcer who knows today's players (added 2026-12-20) | C | NHL 24's arena announcer has player-name clips (three pitches), numbers, goals and penalties. The whole PA is swapped, never mixed (as decision 5). | 2–3 wk |
| Goal songs, horns and period horns for every club (added 2026-12-20) | C | Widens "real sounds for the new clubs" to all 32: NHL 27 has a goal song per club and a horn system with intensity levels. | +1 wk on M11 sounds |
| Chants for all 32 clubs (added 2026-12-20) | C | NHL 27's chant system (organ and voices, rally, drums, mascot, per club) into Legacy's 118 chant banks. | +1 wk on M11 sounds |
| Goalie gear (added 2026-12-20) | C | Pads, blockers, gloves and goalie helmets: NHL 27's branded designs onto Legacy's catalog slots. | 1–2 wk |
| Rafter banners (added 2026-12-20) | B | Our tool draws championship and retired-number banners from public facts into Legacy's 318 banner textures. | 1 wk |
| Kits for other leagues (added 2026-12-20) | C | The kit importer extended to the AHL, CHL and European clubs Legacy has (NHL 27 has ECHL, CHL, DEL, Liiga and more). | +1–2 wk on kits |
| Your own goal songs (added 2026-12-20) | A | Legacy's own My Media "Audio Track Replacement" screen, fed from a music folder on the PC instead of the Xbox media library. | 1–2 wk |
| Goal celebrations (added 2026-12-20) | C | NHL 24's celebrations retargeted onto Legacy's skeleton, in place of Legacy's own. Both games use EA's ANT animation format; behind a spike. | spike 2 wk, then 4–8 wk |

## Milestones

### M8: Current season (about 6 weeks)

The data foundation, still on 30 teams, so every piece can be tested on its own.

- **Database tools:** extend `ea_tdb.py` to write TDB v6. It needs:
  - table and field name CRCs (CRC-32, initial value 0, with the case bit stripped from letters);
  - growing a table (move the catalog, fix `db_size`, redo the CRCs);
  - the trailing "row free" bit on every record, which caused a draft duplicate bug for them;
  - the free list in the first 16 bits of deleted rows.
- **ROSTER save writer and loader** (if M5 hasn't done it): the size rule above, with the CRCs.
  - Wrapper: 0x2C-byte header, then zlib. CRC32 over 0x1C..end at +0x10, version at +0x14, CRC32/BZIP2 at +0x28.
  - The data ends with the TDB plus `DB DB DB DB`.
  - A "Rosters" page in the settings menu lists roster files and makes the chosen one the newest.
- **Year:** move "now" from 2015 to a configurable season. A scanner of ours over the recompiled code finds
  `li`/`subfic`/`addi`/`cmpwi` sites using 2014–2016 (they found 314). Each site is classified, then patched with mid-asm
  hooks generated into a TOML.
  - Leave alone the ~55 that aren't years: address halves, stack offsets of 2016, a struct offset, the online
    "product year", an RGB565 mask.
  - Handle the derived ones: birth-year limits 1965/2000, Be a Pro 1996/1995, draft years 2006/2033, "recent draft"
    2004, 1994.
  - Franchises store their league year, so a franchise has to load with the season it was made in. Tag our saves with
    it.
- **OVR formula:** the game never reads the stored overall; it computes one.
  - Call chain: `82B1FAC8 → 82A6C870 → 82A66948 → 82A66610 → 82A61210`. The result is stored at player +130.
  - Weights come from `fe/resource_kernel/worth2.brk` (resource 22, parser `82A5A340`). Skaters use table 9 (forwards)
    or 6 (defence); goalies use 13.
  - Per category: the weighted sum is clamped to [lo·W, hi·W] and scaled to 0–999.
  - OVR is the categories mixed by shares (forwards 16/16/16/20/10/22, goalies 60/20/20), clamped to 36–99.
  - We read `worth2.brk` ourselves, reproduce the formula in Python and check it against in-game values from a script.
- **Roster pipeline:** grow the 3on3 pipeline to Legacy's tables.
  - Players: `exhibitionplayerbiotable`, `exhibitionskaterai`/`goalieai`. Rosters: `exhibitionplayers`,
    `exhibitionrostertable` (key = team·40 + slot). Free agents: `exhibitionfreeagents`.
  - Encodings: attribute − 36 in 6 bits, height − 54 in, weight − 120 lb, year − 1900, dollars in $5,000 units.
    Team references are row+1 in most tables but zero-based in rosters, jerseys and awards.
  - New players overwrite donor rows (retired veterans), because sorted tables can't take inserts.
  - Ratings come from stats over three seasons with league equivalents, solved to a target OVR.
  - Lines: 71 line-slot bits per club, 20 dressed, a C and two As.
- **Draft class:** the first franchise's draft pool is full of 25–30-year-old juniors, because every CHL player
  without NHL rights counts as draftable. Replace the pool fill (`82B5ECE8`) to drop players over 20; the game fills
  the gaps itself.
- **Schedule, awards and tactics:**
  - The real schedule goes into the three schedule tables (the ROSTER save carries them too).
  - Award history goes into `stockawardstable` (NHL from 1994/95). Readers: `82BB01C8`, `82BAE238`, `82BADD90`.
  - Tactics go into `exhibitionteamstrategies`, after a test shows they change how the AI plays.
- **Done when:** a fresh install with our roster mod shows 2026/27 rosters with sensible OVRs, the real schedule and
  dates, and a franchise plays three seasons (draft, free agency, rollover) without a hang. All of it is checked by
  `modes.ps1` routes.

### M9: 32 clubs (about 6 weeks)

- **Data transform:** our own script over the database.
  - SEA and VGK take rows 30/31 (the All-Star teams, which move to Custom Team rows 222/223).
  - Utah takes Arizona's row 22.
  - Divisions become 8/8/8/8.
  - **Widen every franchise team field from 5 to 6 bits in the table headers inside `nhlng.db`**, not only in
    `nhlng-meta.xml`. Otherwise team 32 truncates to 0, the game deletes Vegas's roster and the sim hangs on
    `rand() % 0`.
  - Grow `leaguegmdata`/`leaguestaffdata` to 32, `leaguedraftpick` to 1,344 and `leaguetempscheduletable` to 3,200.
  - The schedule becomes 32 × 84.
- **Code sites:** about 110 one-instruction "30" sites, about 20 replaced functions, about 70 mid-asm hooks. We find
  them with our own scanner and verify each one. Known places:
  - League tree `82A1E910` (division sizes, append teams 30/31).
  - Franchise menu `829CCA18`.
  - The `team < 60` check `82AFC398`.
  - Random-team mask `82B97860`.
  - Stats leaders `82B26C40`/`82B27050`.
  - Schedule buffer 1,350 → 1,600 games (28 bytes each).
  - Team summary cache `0x83BDC414` (entries 30/31 run past the end).
  - Draft order tables `0x83A15178`/`0x83A151F0`, and picks per round (`82B4D0BC`).
  - AI-GM records (`*(0x83BC72E8)`, 20-byte records that overwrite "user team" at +636).
  - Free-agent interest (116-byte records, places +45, interest +75).
  - Fantasy draft singleton `0x83BDC6A0`.
  - Offseason loop `82B2166C`.
  - Each hook sits behind one `--nhllegacy.teams=32` switch that the 32-club mod turns on. With the switch off, the
    game is exactly stock.
- **Sim guard:** if a roster is incomplete, the faceoff loop `8298A438` spins forever and `829937F8` reads past the
  list. They saw it as a Be a Pro crash. Make the on-ice list valid before those run.
- **Saves:** franchises made on 30 teams can't load on 32 or the other way round. Tag each save with its team count
  and season, and say so in the load menu instead of crashing.
- **Then the AHL** (+1 week): the same transform, AHL numbering 32–61 (62/63 with 32 clubs), `ahlaffiliate` widened
  to 8 bits, schedule 32 × 72. The franchise limit of 126 teams drops the AHL All-Star row.
- **Done when:** five simulated 32-club seasons in a row: every team plays 82, the draft has 32 picks a round, SEA,
  VGK and UTA sign free agents and show in the stat leaders, and no hang.

### M10: Look of 2026, shipped or built on the player's PC (about 4 weeks)

- **Asset tools:** RW4 `.rx2` read and write for textures (extend `rw4_texture.py`), with Xenos tiling, 8in16 byte
  order and packed small mips. Also BIGF/APT/XPR2 for UI images.
- **Logos:** a tool renders the official SVGs on the player's PC into the six UI sets, the center-ice disc (1024²
  DXT3, ring at r 380), the helmet decal and the puck. New clubs get fresh art ids (100+) and Custom Team rows, never
  a reused slot.
- **Portraits:** a tool fetches the season's NHL headshots on the player's PC into `p<artid>.big`.
  - The game shows one of four silhouettes for players with no portrait (`60000 + artid % 4`).
- **Created uniforms (kind A):** a uniform builder on Legacy's own Edge jersey.
  - Each kit uses a jersey, a name/number map and pants/socks textures. The game draws the names and numbers itself,
    so we never bake them in.
  - `stockteamjerseys.style = 2` is a free custom slot with no exe change.
  - Start with the three new clubs, then any club that changed its look since 2015.
- **Arena tweaks:** seat colours from a small recipe file (`crowd_N.cwd` byte patch); new clubs on cloned arena
  models.
- **Goalie masks:** original procedural designs in free slots from 292 up (`maskid` is 9 bits).
  - Extend the editor catalog (86 records of 36 bytes, `82BEC578` and neighbours) from a text file.
- **Rafter banners (kind B, added 2026-12-20):** Legacy's banners (`rendering/banner/banner_<arena>_<n>_{dm,tm}`,
  318 files) stop at 2014: no Cups for St. Louis, Washington, Tampa, Colorado, Vegas or Florida, and no number
  retired since. Our tool draws them from public facts (year, title, number and name) in each arena's existing
  banner style, on the player's PC. No EA art and no logos.
- **Your own goal songs (kind A, added 2026-12-20):** Legacy already has a My Media "Audio Track Replacement" screen
  (`fe/ion/game/screens/mymedia/audiotrackreplacement.big`). It assigns songs per club, per league or for every
  club, and per game event, from the Xbox media library, with EA Trax switchable on or off.
  - First check what the recomp gives that screen today (the media library calls, the screen itself).
  - Then answer those calls from a music folder beside the game, decoded on the host.
  - The result: a club's real goal song from the player's own files, with no EA content involved.
- **Done when:** every club shows its current logo in menus and at center ice, the new clubs have full uniforms, and
  the masks appear in Create a Player. Nothing EA-made is in our release.

### M11: Importers for other EA games (core: parity with the remaster)

Decided 2026-12-13: our edition has to match the remaster's content, and these assets can only reach players this
way (they can't ship them either). Each importer reads the player's own dump and writes into their `mods\` folder.
We publish nothing they produce.

**Sources (decided 2026-12-14): NHL 24 and NHL 27, both PS5.** The remaster used NHL 24 for PS4. The PS5 copy holds
the same content, only packed differently, and they already solved PS5's texture layout and unshared mesh vertices
for NHL 27. Either version must work in the importers, since players will own either one. What each game gives:

| | NHL 24 (PS5) | NHL 27 (PS5) |
|---|---|---|
| Face scans | 619 scans (the remaster built 182 heads for current players) | Recent players (293 built), anyone NHL 24 lacks |
| Jersey, shorts and sock meshes | **The base:** NHL 27 kits are mapped onto NHL 24's meshes | Reuses NHL 24's layout |
| Uniforms | 2023/24 looks | **Current 2026/27 looks**, Utah |
| Equipment | 2023/24 sticks, skates, gloves, helmets | Current; model numbers continuous since NHL 14 |
| Masks, helmet decals, center ice | Older | Current (masks 2048², center ice 1024² BC7) |
| Portraits | About 13,700 | Not counted yet: check when the reader lands |
| Database | | Ratings, national teams, award history, the 2026/27 schedule (`nhl_game.db`) |

Player supplies a complete dump, including the `.toc` index files: without them the remaster lost about 8,000
pieces, almost all of the equipment models. Dumps live outside the repo (beside the Legacy dump in
`E:\PC Port Game Files`), never in git.

**Dumps on this PC (checked 2026-12-14, both complete):**

- **NHL 24** (PPSA11193, v1.060, the final update; the folder name says v01.024):
  `E:\PC Port Game Files\NHL.24-PPSA11193-USA-Game-v01.024-PS5`, 159 GB.
  - Standard Frostbite layout: `Data` (base game: `layout.toc`, 8 superbundle index files, 142 data files in install
    packages 00–06) and `Patch` (the update: 7 index files and 73 data files; it falls back to `Data` for `ui`).
  - Every index file starts with the `00 D1 CE 01` signed header, and the content after offset 0x22C is not
    scrambled.
  - `layout.toc` names every superbundle and install package found on disk. No empty files; the two data files
    ending in zeros end in under 256 KB, which is padding.
- **NHL 27** (PPSA34063, v1.003.001): `E:\PC Port Game Files\NHL 27 [PPSA34063]`, 55 GB on disk, 204 GiB unpacked.
  The game's files are in a homebrew repack, not loose:
  - `ampr_emu.index` (`AMPRIDX3`) lists 344 files. Records of 0x18 bytes start at 0x28: a tag, a name offset and
    length into the name table at 0x2070, and the size.
  - The list has the full `Data` and `Patch` trees: 40 index files, 264 data files, `layout.toc` in both.
  - `ampr_zstd.index` (`AMPRZPK1`) holds:
    - a 310 × 32-byte table at 0x80;
    - 836,976 block entries of 8 bytes at 0x2740. Each is a global offset (low 44 bits), size − 1 (18 bits) and a
      flag in the top 2 bits: 1 = zstd, 0 = stored as is. Blocks are 256 KiB unpacked.
    - the 14 pak sizes at 0x6652C0.
  - The data is in `ampr_zstd-000…013.pak` (`AMPRZDT1`, 0x40-byte header). Blocks run back to back in one global
    offset space. When a block doesn't fit, it starts the next pak right after that pak's header, so each pak begins
    at its first block's offset − 0x40.
  - Checked by unpacking all 836,976 blocks: every zstd block's checksum passed, and the output is exactly the
    219,367,765,567 bytes the file list adds up to.
- On PS5 the data files seem to hold game data uncompressed: the console's storage does the compressing, which is
  why NHL 24 is 159 GB. To confirm when the reader parses its first data block; it would make the reader simpler
  than the remaster's PS4 one (no Oodle needed).
- The check scripts are in the session scratchpad, not the repo. The reader will have its own versions.

Order of work: the Frostbite reader first. Then faces from NHL 24, the most direct match to Legacy: same base head,
nothing to redraw. Then portraits (added 2026-12-20: small, and every roster screen shows them). Then kits (NHL 24 meshes plus NHL 27 textures), then equipment, masks and decals. A roster
importer reads NHL 27's database, with the public NHL API as the fallback for players who don't own it.

- **Faces (NHL 24, then NHL 27 for newer players):** same base head, same 3,157 vertices and UVs. Keep Legacy's indices, UVs and bones, and
  replace only the positions, matched by UV. Hair strands get baked into the hair texture. Match players by EA id,
  name and birth date only when there is exactly one match.
- **Portraits (NHL 27 first, then NHL 24; added 2026-12-20, the user's ask):** the M5 roster gives the 528 players
  the game didn't have no photo (a silhouette). NHL 27 has this season's players, NHL 24 covers anyone NHL 27 lacks.
  - Match each portrait to a roster player the same way as faces (EA id, else name and birth date, one match only),
    through the roster's stable ids (`<saves>\rosters\<save>.ids.json`).
  - Convert on the player's PC: untile and decode (the reader), crop and resize to Legacy's portrait size, DXT5,
    packed as `p<artid>.big` (BIGF/APT/XPR2, the same packer as M10's headshot tool) into `mods\imported\`. New
    players get fresh art ids, never a reused slot.
  - The importer writes an index (NHL API id → art id); `build.py` reads it and sets `artid` and `hasportrait` on
    those players, so rebuilding the roster keeps the portraits.
  - M10's NHL.com headshot tool stays the fallback: players neither game has, and players who don't own either game.
- **Kits (NHL 27 textures on NHL 24 meshes):** a transfer onto Legacy's Edge mesh by nearest surface point, plus per-club fixes for the
  collar, crest, sleeves and laces. Their biggest effort. Do it after M10's builder, which shares the drawing part.
- **Sticks, skates, masks, helmet decals:** textures transferred onto Legacy's catalog slots.
- **Goalie gear (added 2026-12-20):** pads, blockers, gloves (trappers) and goalie helmets. Legacy has about 3,800
  of these textures (`rendering/{goaliepad,blocker,trapper,goaliehelmet}`; pads are `fegoaliepad_<n>_<k>_{dm,tm}`, a
  colour map and tint masks). NHL 27 has the current branded designs (Vaughn, Warrior, Brian's and others). Same
  transfer as the masks.
- **Kits for other leagues (added 2026-12-20):** the kit importer goes on to the AHL, CHL and European clubs Legacy
  has. NHL 27 carries ECHL, CHL, DEL, Liiga and more, and franchise players see those clubs every season.
- **Arena sound for every club (added 2026-12-20):** "Real sounds for the new clubs" widened to all 32. NHL 27 has
  a goal song per club (`Sound/Music_FB/BE/GoalHome`, `GoalHome_Licensed`), a horn system with intensity levels
  (`sfx_fb/arena/goalhorn`) and a period horn. Its chant system has organ and voices, rally, drums, mascot and a
  per-club loader (`Sound/Crowds_FB/Chants`). Legacy's side is `audio/sfx/NNN_goal.abk` (one per club),
  `NNN_period.abk` (32) and 118 `NNN_chant.abk`. These are `ABKC` banks whose codec isn't known yet: the first thing
  to find out, and it gates this item, the PA and M13.
- **PA announcer (added 2026-12-20):** Legacy's PA (`audio/speech/ann_eng_*`, 129 MB) can't say the new players'
  names. NHL 24's announcer has player-name clips in three pitches (`NamesAnn_Down`, `_High`, `_Up`), plus numbers,
  goals, penalties, times and attendance. The importer swaps the whole PA, never mixing the two voices (as decision
  5), with the same pipeline as M13 at a sixth of its size. A setting picks Legacy's PA or NHL 24's.
- **Goal celebrations (added 2026-12-20, behind a spike):** see "Animations" below.
- **NHL 12 font and menu:** a straight file swap (keep each font's `name` table) plus two same-length APT bytecode
  edits.
- Needs: a Frostbite reader (TOC/SB/CAS, zstd and Oodle, PS5 texture untiling, rejoining PS5's unshared mesh
  vertices). That is a large dependency, and Oodle can't be redistributed either: the player would point the tool at
  their own copy. PS4 untiling is a later add-on for players with PS4 copies.

#### One-step import: it should feel like we shipped it (added 2026-12-14)

We can't ship this content (rule 2), so the importer carries the whole experience. A player who owns NHL 24 or NHL 27
gets what a download would have given them: one place to point, one button, and nothing to unpack, rename or copy by
hand. Every piece of M11 plugs into this flow as it lands; it isn't a separate job at the end.

- **Where it starts.**
  - The M6 launcher's first run, right after the Legacy disc check, has an optional step: "Own NHL 24 or NHL 27 on
    PS5? Point at its folder." It can be skipped and reached again later from the launcher and from a Content page in
    the settings menu.
  - It looks beside the Legacy dump and in folders the player has pointed at before. It never scans whole drives.
- **It knows what it's been given.** It accepts either layout: loose `Data`/`Patch`, or the AMPR repack. It finds the
  game and version from the dump itself (title id `PPSA11193` / `PPSA34063`, `layout.toc`). Before starting, it
  checks the dump is complete, `.toc` files included (without them the remaster lost about 8,000 pieces). If anything
  is missing it says exactly what, instead of importing half.
- **One summary, one button.** Before it runs, one screen shows:
  - the game and version found;
  - what will be imported: faces (with a count), kits, equipment, masks, sounds, commentary, the roster;
  - the disk space needed and roughly how long it will take.
- **While it runs:**
  - The dump is only read, never changed.
  - Progress is shown per piece, with counts. A piece can be cancelled, and the import resumes where it stopped (a
    done marker per piece).
  - The game can stay open: output goes to a staging folder and is switched in at the next start.
- **When it's done.** The content is on at once. If the game is running, it offers a restart (Dock UI's restart
  prompt, `rex::app::RequestRestart`). A short report lists what was imported and what was skipped, and why (for
  example "player matched more than one row").
- **Both games at once.** Given both, it merges them in a fixed order the player never has to think about: NHL 27
  for current looks and recent players, NHL 24 for the meshes and older faces, and for each player the newest scan
  wins.
- **Updates feel like patches.** It records which importer version built each piece. When a build of ours improves a
  piece (a better kit fit, say), the launcher says so ("Kits improved: update, about 4 min") and reruns only that piece
  from the dump it remembers. If that dump is gone, the old output stays.
- **Roster updates don't break it.** Imported faces attach to roster rows by stable player id (see M5 above), so a new
  shipped roster keeps them.
- **Switching and removing.** The settings menu switches between classic 2015 and 2026/27 (saves kept apart per
  content set). "Remove imported content" deletes `mods\imported\` and nothing else.
- **The one step that may not be one click:** Oodle. If a piece needs it (NHL 24 PS5 data may be stored uncompressed;
  to confirm), the importer asks once for the player's own Oodle DLL from a PC game they own, says why, and remembers
  it.
- **Done when:** someone who hasn't seen the project, with only a Legacy image and an NHL 27 dump, goes from the
  launcher to a match with imported faces and kits in one sitting. No terminal, no file moved by hand. Time it, as for
  1.0's done-when.

#### Animations: goal celebrations, behind a spike (added 2026-12-20)

The user's ask: are any of the "rewrite" items worth it, animations most of all? Celebrations are; gameplay
animations aren't.

- **What we found.** Both games keep animation in EA's ANT format, in the same `GD.STRM` container. Legacy's is
  `gamedata/anim/anim.cba` in `data0.big` (28 MB, reflection `GD.REFL`); NHL 24's sits in its data files under a
  newer reflection revision (`GD.REF2`). Legacy has about 100 celebration clips (names from NHL 08 to NHL 14, like
  `NHL10_player_celeb_crouchfist_Burrows01`); NHL 24's celebration picker has about 150 icons. Legacy's skeleton uses
  HumanIK-style bone and effector names (`LeftArm`, `LeftArmRoll`, `HIK_*`).
- **Why celebrations work and gameplay clips don't.** A celebration starts after the goal, when the puck is dead, so
  nothing in play depends on its timing or root motion. Skating, shooting, dekes, checks and saves are timed against
  Legacy's physics and its animation graphs (puck release frames, contact frames, blend windows); NHL 24's versions
  would change how the game plays and break those tags, and the PS5 game's logic that picks them can't come along.
- **The approach.** Replace Legacy's celebrations one for one by kind (along the boards, knee slide, fist pump, stick
  up), never add new states to the graph.
  - Decode NHL 24's clips on the player's PC and retarget them to Legacy's skeleton by bone name, correcting for the
    rest poses.
  - Two ways in, chosen by the spike: write them into Legacy's `anim.cba` in its own clip format, or, if that
    format's compression is too costly to write, play them host-side by overriding the skater's pose while one of
    Legacy's celebration clips is running.
- **Spike (2 weeks), go or no-go.** One NHL 24 celebration on one Legacy skater in a match. Answers: can we decode
  NHL 24's clip compression (the deal-breaker), how closely the skeletons match, which way in works, and whether the
  stick and gloves stay attached.
- **Then (4–8 weeks):** the full set, matched by kind, with a setting for Legacy's celebrations, NHL 24's, or both
  in rotation. Bench and crowd reactions only if the spike finds them cheap.
- **Not worth it, and why:**
  - Gameplay animations, for the reasons above.
  - Cutscenes: Frostbite timelines with their own cameras, lighting and effects.
  - The broadcast overlay: Frostbite UI. Drawing a modern score bug of our own in our graphics layer, from game
    state, would be cheaper.
  - AI, physics and X-Factors: code in the PS5 executable; new systems, not ports.
  - Full arena models: NHL 24 has every current arena, Seattle's and Vegas's included (Utah's is generic). One bowl
    is weeks of mesh, material and lighting work. Possible later for Seattle and Vegas only, after M10's cloned
    arenas.

### M12: Editor (about 4 weeks)

- **Roster editor first:** player cards (ratings show the game's own OVR live), trades, lines, new players, saved as a
  new ROSTER file. Same checks as the loader.
- **Asset browser later:** view, export and import jerseys, logos, portraits and music into `mods\my`, with a
  "restore" option.
- Form: decide when we get there. Options are a page in our settings menu (Dock UI) for quick edits, or a separate
  app. Their Electron app is 360 MB; a small native or web-based one is enough.
- Writing is blocked while the game runs from the same folder.

### M13: Commentary choice (about 6–10 weeks, after M11's Frostbite reader)

Added 2026-12-20 (the user's ask): a setting that picks the booth, Legacy's own or NHL 27's.

- **The two booths.** Legacy is NHL 15's Xbox 360 and PS3 edition, so its booth is NHL 15's: Mike "Doc" Emrick
  (play-by-play), Eddie Olczyk (colour) and Ray Ferraro (bench). They are NBC's voices; NBC's music and graphics were
  only in the PS4 and Xbox One versions. NHL 27's booth is John Buccigross and Darren Pang. Whether NHL 27 has a bench
  reporter isn't checked.
- **What we can build.** NHL 27's commentary logic is in a PS5 executable we can't run. So the NHL 27 option is NHL
  27's voices driven by Legacy's own commentary code: Legacy decides what is said and when, and NHL 27's crew says it.
  The game's line ids and code stay as they are; the work is data. Each NHL 27 line is given the id of the Legacy line
  with the same meaning, and the lines are rebuilt into Legacy's own bank format. Legacy's ids are the common key,
  never NHL 27's, so the game reads either set the same way.
- **Ground rules: kind C.** NHL 27's audio and the rebuilt banks only exist on the player's PC
  (`mods\imported\`). We ship the code and the tag map: pairs of line ids, with speaker and event, which we work
  out. No audio and no line text in it: the lines' words are EA's script.

**1. Spike, Legacy side (about 1 week; needs nothing from NHL 27, so it can start any time).**
- Find the commentary banks on the disc and their format. The game already keeps the booth apart: its mixer has a
  speech voice (`ch_speech_v`), and its own Settings set commentary and rink speech (the arena announcer) separately.
- The codecs its speech player reads. Music is EALayer3, decoded by EA's player in the game's own code; if speech
  is XMA only, nothing open writes XMA (see the risks).
- How a line is picked: the event to line-id table, the variants per event, how name calls (`audioid`), numbers
  and team names are put into a sentence, and how the game knows a line's length (it times the next line by it).
- When the banks load, at boot or per match. That decides whether a change needs a restart.
- What the game does when a line is missing or empty: skip it, try another variant, or wait on it.
- A speech log (`--nhllegacy.speech_log`): every line a match plays, by id. It measures coverage from here on.

**2. Spike, NHL 27 side (about half a week, after the reader).**
- Where its commentary lives (Frostbite sound assets or a speech bank of its own), its codec, and how its lines are
  named or grouped. Event or speaker data next to the lines makes the map much cheaper. vgmstream decodes most of
  EA's codecs (EALayer3, EA-XAS, EA Opus): the reference for our decoder, as ffmpeg was for VP6.
- **Go if** Legacy's player reads a codec we can write (or the host swap in the risks works), and a sample map of
  the core events covers 80% of the lines a logged match plays: goal, shot, save, hit, penalty, faceoff, the start
  and end of each period, name calls.

**3. Catalogs (about 1 week).** Both games' lines as a table: id, speaker, event, length, variants. Where a game
has only numbers, the lines are transcribed on the developer's PC with a local speech-to-text model to group them by
meaning. The transcripts stay on that PC.

**4. The tag map (about 2–3 weeks, the bulk).**
- For each Legacy line id, an NHL 27 line with the same meaning and the same role: play-by-play for play-by-play,
  colour for colour. Matched by event and text by a script, then checked by ear.
- Exchanges (a play-by-play line, then the colour reply) map as a pair.
- A Legacy line with no match stays silent. We never fall back to the Legacy booth's line, which would put both
  crews in one call (decision 5, decided 2026-12-20). Ferraro's bench lines go silent if NHL 27 has no bench reporter.

**5. Name calls, numbers, teams (about 1 week).** NHL 27 has name calls for current players, and Utah, Seattle and
Vegas. Players are matched by EA id through the roster's stable ids (`<saves>\rosters\<save>.ids.json`), so with
NHL 27 commentary on, many of the 528 players M5 added without a name call get one. The Legacy booth keeps its own
2015 name calls.

**6. The bank builder (about 1 week).** Decode NHL 27's lines, resample them to Legacy's rate, match their level
to Legacy's commentary (so the game's commentary volume means the same in both), encode them in a codec Legacy reads,
and write Legacy's banks, with Legacy's ids and the new lengths, into `mods\imported\commentary-nhl27\`. It shares
the decoder and encoder with M11's goal horns and chants (`.abk`).

**7. The setting (about 1.5 weeks).**
- `--nhllegacy.commentary`: `legacy` (the default) or `nhl27`.
- F1 > Audio > Commentary: "Legacy (Emrick, Olczyk)" or "NHL 27 (Buccigross, Pang)", greyed with "Import NHL 27
  first" until the banks exist.
- The mod overlay turns the commentary folder on or off by the setting. It builds each archive's layout once, when
  the game first opens it, so a change applies at the next start (the restart prompt), unless the spike finds the
  banks are opened per match.
- The same choice in the game's own Settings, next to its commentary level: an APT edit, like Exit Game on the main
  menu, writing the same setting.

**8. In the one-step importer, and the check (about half a week).** Commentary is one piece of the import, with its
own count, coverage figure and done marker, re-run alone when the map improves. The check: a logged match with each
setting. In NHL 27 mode no line comes from the Legacy booth, a silent line never stalls the commentary, and the
levels are within 1 dB of Legacy's.

**Done when:** with NHL 27 imported, a player picks NHL 27 commentary in the audio settings, plays a match and hears
only Buccigross and Pang, name calls for current players included. Picking Legacy brings back the original booth
unchanged.

**Risks:**
- **Legacy's speech is XMA only.** Nothing open writes XMA. Then the builder writes the banks with the new lengths
  and placeholder XMA packets that name the line, and the SDK's XMA decoder (ours to patch, as in 0004 and 0011)
  puts out that line's audio from the imported files instead. About 2–3 more weeks.
- **Too little matches.** NHL 27's lines were written for NHL 27's game. The spike's sample map answers this
  before the big work starts.

## Where we beat the remaster (added 2026-12-14)

Matching their content is the floor. These four come from their own docs and use what we have that they don't: our
own graphics layer, both dumps, and the settings menu.

1. **Full-resolution textures (about 3 weeks, after the first faces import).** They shrink everything to fit the
   Xbox 360's memory: NHL 24 faces go from 1024² to 512² DXT1, NHL 27 masks from 2048² into 512² DXT1 slots, and
   kits use the 1024² mip (`heads-nhl24.md`, `goalie-masks.md`, `kit-catalog27.md`). We swap in the full-size texture
   in our graphics layer as the game uploads it to the GPU, matched by a hash of the game's texture. The game keeps
   its small copy, so it costs no game memory.
   - The importer writes both: the small texture the game loads, and the full-size one with the small one's hash.
   - Risk: the cost of hashing on upload. Hash once per texture upload, not per draw, and measure it in a match.
   - Limit: Legacy uses one normal map for all heads (`texlib_999`), so each player's own normals are still baked
     into the colour texture, as the remaster does.
   - This needs an SDK patch of ours in the texture cache, next to patches 0005–0007.
2. **Real sounds for the new clubs (about 1–2 weeks).** In the remaster, Seattle, Vegas and Utah have goal horn 0
   and chant 0 (none) and a neutral arena and city announcement (255) (`logos-arenas.md`). NHL 27 has their real
   horns and chants. An importer converts them into Legacy's per-club `audio/sfx/NNN_goal.abk` and
   `NNN_chant.abk`, and sets `goalhorn` and `chantaudioid` in the team rows. It can also update horns that other
   clubs have changed since 2015. Not checked yet: NHL 27's audio format, and the codec inside Legacy's `.abk`.
3. **One-step setup.** Their pipeline is a set of developer tools. Ours is one importer that should feel like we
   shipped the content: point at an NHL 24 or NHL 27 folder once, press one button, and it's on. Improvements arrive
   like patches. Full design in M11, "One-step import".
   - A settings-menu switch picks classic 2015 or 2026/27 through the M5 mod overlay, with no reinstall or repack.
     Saves are kept apart per content set, so a 2026/27 franchise never loads into the classic league.
4. **More faces.** They built 475 heads, 182 from NHL 24 and 293 from NHL 27, all for current NHL players. We match
   across both games by EA id, name and birth date, and also cover AHL players, prospects and national-team players.
   No count until the matching runs.

**And keep the engine lead:** frame pacing, 120 fps, the settings menu, tests and packaging, which they don't have.
The pre-1.0 checks below cover bugs they ran into, so our 1.0 avoids them from the start.

Suggested order: the Frostbite reader, then faces at full resolution (proves the importer and the texture swap
together), then sounds, then the rest of M11. The one-step importer grows with each piece, not as a separate job.

## Things to check before 1.0 (found while studying)

These come from their engine notes and may affect our release now, not later:

1. **Texture load race** (their SDK patch 0006): a CPU write between `SharedMemory::RequestRanges` and
   `Texture::MakeUpToDateAndWatch` leaves a stale texture marked fresh. About 2 in 14 first matches showed red
   pinstripe jerseys or odd gloves. Check whether SDK 0.13 has fixed it; if not, it's an SDK patch of ours.
2. **Equipment composites with fast readback:** with partial readback, the second composite of the same size
   (helmet, gloves, goalie gear, Custom Team kits) can read the previous one, giving wrong colours. They force a full
   readback for the length of a composite (`sub_836214A8`, `sub_8361F3E0`). We use `readback_resolve=fast`: check Create
   a Player and Custom Team kits.
3. **Input race:** they saw heap corruption in the SDK's `InputSystem::RefreshDevices` during hot-plug on 0.10, and
   added a lock around `XamInput*`. Check whether 0.13 has it, with a plug/unplug test.
4. **Exit:** the SDK's `_Exit` left their cursor hidden, and hiding the window during close left the process alive
   with music playing. Our Exit Game path should be tested for both.
5. **Profile settings into careers:** a new career copies factory sliders and rules, not the player's. They copy the
   profile block (+660, 656 bytes) into the career copy (+1316) on entering career modes. A small quality fix, could
   go in 1.x.

## Decisions for you

1. **Other-game importers (M11):** decided 2026-12-13: yes, for parity with the remaster. Still open: do they live in
   this repo or a separate one? Sources: NHL 24 and NHL 27, both PS5 (decided 2026-12-14; both dumps checked complete), so we can
   match the remaster's kits, faces and equipment.
   Also: ask megarohas for an MIT license on their code. It would save rewriting their hooks and tools; their
   EA-derived assets stay unshareable either way.
2. **Contracts.** The public sources that list contracts don't allow redistribution. Do we ship cap/floor/min only,
   hand-enter key contracts, or leave contracts to the game's rating-based default?
   **Decided 2026-12-24 (the user): key contracts by hand,** from club announcements and the news, a formula for everyone
   else, and 2026-27's cap, floor and minimum ([notes](m8/notes-contracts.md)).
3. **Logos and team names** are trademarks even when the data is public. Do we ship them in the mod, or always build
   them on the player's PC (kind B)? **Decided 2026-12-20 (the user): names ship, logos are only ever built on the
   player's PC.** A team name is text that identifies a club, so our tools write it (`build.py` names Utah now;
   Seattle and Vegas come with M9), without the ® the game's own names carry. Logos are artwork: M10's tool renders
   them on the player's PC (kind B), and no logo image is ever in our release.
4. **Order.** The suggested order is M8 (current season), then M9 (32 clubs), then M10 (look), M11 (importers) and M12 (editor), with M13 (commentary) any time after M11's reader (its Legacy-side spike before). Doing M9 before M8 makes the remaster's headline feature come first, but leaves no tested data
   foundation under it.

5. **Commentary lines NHL 27 has no match for (M13).** Silence, so each call has one crew, or the Legacy booth's
   line, so nothing goes unsaid but both crews are heard in one match? **Decided 2026-12-20 (the user): silence.**
   In NHL 27 mode a Legacy line with no match plays nothing; the Legacy booth is never mixed in.

## Facts appendix

All addresses are for our `default.xex` (SHA-256 D818EB15…5624), taken from their docs. **Unverified by us.**

- **Database:**
  - `db\nhlng.db` plus `nhlng-meta.xml` and `draft_roster.db` live in `cacheboot.big`.
  - `fe\loc\NHL_ENG_US.db` is localisation: Huffman strings keyed by hash.
  - `fe\resource_kernel\*.brk` and `fe\salarydata.bin` hold tuning tables.
  - Name hash `827B6708`, table find `827B6FA8`, query `827B4818`.
- **Saves:**
  - The save group table is at `0x8208BBA4`.
  - The ROSTER list is built at `83253260` and sorted at `83248B30`.
  - Group size checks: `8324D128`/`8324D1F0`, `827B8AA8`, `82BB6D68`, `82A07E58`.
  - A ROSTER save carries 39 tables, including the schedules and `exhibitionteamstrategies`, but not `league*`.
  - `stockawardstable` is in no save.
  - `draft_roster.db` must have exactly the 10 EA tables: two extra tables overflowed the save buffer and corrupted
    the heap.
- **Schedule:**
  - There is no generator. Season 1 comes from `nhlschedule`, later seasons from `nhlfutureschedule` (selector
    `82A07C78`, shuffled within divisions at `82AFA838`, re-dated at `82B218E0`).
  - Preseason (`82B1E988`) is a round-robin within at most 4 divisions of 8.
  - The default next game comes from `favoriteteamschedule` (`82BAC198`/`82BABE40`).
- **Money:**
  - Cap, floor and minimum are not in the database; they come from a table by year (`82BBCAE8`, `82BBCBB8`). Cap
    enable byte `0x83A14D82`, values at `0x83A15268`.
  - Contracts in the 556-byte player struct: +472 dollars, +476 length, +480/+484 extension.
  - The game moves extensions into contracts at rollover (`82B49E28`) but never creates any.
- **Unlocks:** ExtraContentManager is at `*(0x83BDD2D0)`, unlock checks `82BC2B48`/`82BC2B98`/`82BC1F20`. Preorder
  gear, 37 masks and boosts can all be opened.
- **Coins:** the 2,500 cap is stored in the PROFILE save, so the constant at `0x820504A8` does nothing; raise the
  field before each credit (`829F7368`).
- **Practice goalie:** the names "Corey Crawford" are hard-coded at `0x8207C174`/`0x8207C17C`.
- **Sticks and skates:** the catalogs are in the exe image. The stick table is 27 records of 0x7C bytes.
- **Equipment records:** a save holds at most 6,045 equipment records.
- **Uniform files:** `rendering/jersey/texlib_S_A_V.rx2` (1024² DXT1 colour, shine, normal map, 512² number font),
  `name_S_A_V_cm.rx2` (zone map: blue 0 = name, 1 = back number…), `rendering/pant/…`,
  `rendering/sock/sock_S_A_V_cm.rx2`. Files are named by `teamartid`.
  - Equipment colours come from `stockteamequipmenttable`/`stockgoalieequipment`, not textures.
- **Heads:**
  - `rendering/player/player_<headid>.rx2` (head 2,623 vertices plus mouthbag 534 plus haircap plus eyes) and
    `texlib_<headid>.rx2` (512² face DXT1, 256² hair DXT3). Every head shares the normal map `texlib_999`.
  - Head ids under 60000 are real scans; `stockplayerheads` has 1,645 rows.
- **Arenas:** `stadium_N_container_0.rx2`, `crowd_N.cwd` (a position, rotation and RGB colour for every seat),
  `jumbotron/texlib_N`. The model number is never checked.
- **Music:** `audio/music/music_samples.{sbs,sbr}` and `music_musicboxdata.bin`. 195 EALayer3 streams; 16 EA Trax
  menu songs.
- **Fonts:** `fe\ion\fonts\EAHelveticaNeue{ConBol,Med,Hv}-Mod.ttf` are drawn at run time (FontFusion). The 3D on-ice
  name font is `rendering\indicator\indicatorfont.ttf`.
