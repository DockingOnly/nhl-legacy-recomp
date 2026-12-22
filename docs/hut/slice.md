# M7 slice: a hand-made deck and a CPU match (W2-A, W2-B)

The slice puts real cards into HUT and plays one match against the CPU, from HUT's PLAY GAME >
SINGLE PLAYER. This file covers what the dev server (`server/hut.py`) sends and what the game
did with it. It names fields, functions and addresses only. The deck's text and the server
logs stay in `out\` and `captures\`.

Status, 2026-12-21: **W2-A is done** (merged into m7). **W2-B: a HUT match against the CPU starts,
plays to its end and pays** (run b4, 60 fps: lost 0-1 in overtime, 150 coins, balance 1,000 to
1,150). The reward screen, the restart and 120 fps followed on 2026-12-22 ("Where this stands").

## The deck (W2-A)

`scripts/roster/hut-deck.py --saves <saves> [--meta nhlng-meta.xml] --out <dir>\deck.json`
reads the active roster save (the newest `ROSTER *` under the saves) and writes `deck.json`
beside the `--hut-saves` file (under `out\`, never committed):

- **The player's 30 cards** come from NHL teams other than the opponent's: 6 C, 6 LW, 6 RW, 4 LD,
  4 RD and 4 G, picked at even steps down each position's overall.
- **The opponent** is one team's dressed players (`--opponent`, default MTL), 20 cards. Each card
  has the line slots it plays (`slots`).

Each card is carddata.md's minimal card:

- DBID is the playerid, with bits 24-31 = 0.
- SUB = POSI = the position (D by handedness: 1 is RD, else LD).
- TMID = PTID = `exhibitionteams.index`.
- RTNG is `c_overall` + 36, and JERS is the jersey number.
- STRD is the first and last name.
- USRE is 20 and FTNS is 500.
- STAT and TRNG are five zeros each.

The card also needs two more things:

- **GRAD, the card level, is required.** The game picks the card's background
  (`fe/ion/artassets/cards/player_backgrounds/{common|rare}_{1..3}.big`) from it. With GRAD 0 it
  looked for `common_0.big`, which doesn't exist, and HUT's entry ended on an error (runs a1, a2).
  GRAD follows the game's tier function `sub_82F98EA8`: up to 64 is 1, up to 74 is 2, under 100
  is 3.
- **ATTR holds the five attributes the card shows** (skaters: SKT SHT HND CHK DEF; goalies: their
  five), each + 36.

Lists inside CardData (ATTR, STAT, TRNG, STRD, AIAT) are encoded with their element types
(`CARD_LIST_TAGS` in hut.py).

### How the deck reaches the game

The cards must already be placed when the game first asks for them.

| Run | Delivery | Result |
|---|---|---|
| a3, a4 | unassigned, in deckInfo's UCDL | HUT showed them as an opened pack. Then: assignCards to the sticker book, a SquadSave, and always "An Error has occurred. You will be returned to the NHL main menu" (FE key `Unknown_error_leaving_fcc`, raised in the Flash FE, not in C++) |
| a5 | as the starter pack (createPack PTYP 1, 30 cards) | **Crash** in the pack callback `sub_82FB0720`: `sub_82FAAC00` reads through a bad pointer (guest 0x9AC0AABA) in the second pass over the cards. Dump: `captures\20261221-121151-hut-slice-a5-collection` |
| a6 | the a4 state (cards CDTP 7 and the game's own squad) in hut.json | Entry reached the HUT menu. MY COLLECTION shows the cards with names, ratings, positions and attributes |
| a8 | placed (CDTP 7), no squad | The game built a squad from stickerBookSearch (CTYP 1), but with no defencemen and every LINE entry -1. The lines screen was empty |
| a9 | placed, **with a squad built by the server** | Entry reached the menu, and MY TEAM's lines screen shows four full lines |

So `Store.user` gives a player with no deck yet two things:

- the cards, at CDTP 7 (the sticker book);
- `starting_squad()`, made in the layout of the game's own SquadSave (run a4):
  - PLRS is 31 card ids: the 20 dressed (4 C, 4 LW, 4 RW, 3 LD, 3 RD, 2 G, best first), up to 7
    reserves, then 0s;
  - LINE is 59 indexes into PLRS, in `LINE_SLOTS` order: 4 forward lines, 3 pairs, PP1/PP2,
    PP4 x2, PK4 x2, PK3 x2, G1/G2, the 2 extra attackers and the 5 shooters.

createPack (the starter pack) is still asked for at every entry. It gets 0 cards, which is
harmless.

Other replies added for HUT entry and the collection:

- **assignCards**: CDTP = DTYP per CID.
- **stickerBookStats2** (0x320): empty STAT and TTLS lists. Its callback `sub_82FB12B8` only
  checks ACHV.
- **stickerBookStats** (0x321): 19 counts. TPLY and B/S/GPLY come from the placed player cards.
  The game sent 0x320, never 0x321.
- **stickerBookSearch**: filters TEAM (TMID), POS (POSI) and LEAG. The team tiles send TEAM =
  `exhibitionteams.index`.
- **changePlayers**: merges the cards by CID.

### Tutorials

HUT's tutorials ("Y Dismiss and never show again") don't go through Util user settings: no
`userSettingsSave` was sent in any run. The entry tutorial was dismissed with Y in a8 and didn't
come back in a9. So the flag is kept on the game's side, probably in the profile in the saves
copy. Where exactly hasn't been checked.

## The error baseline (W2-B)

`nhl_server.py` answers every Sports Seasons (0x816) and Sports Cups (0x815) command with a Blaze
**framework** error, ERR_COMPONENT_NOT_FOUND (0x40020000; the header's error field holds 0x4002).
It used to send an empty reply.

The framework's errors are 0x4001-0x4072, from the game's getErrorName `sub_824D04A8`. The SDK's
own errors are 0x8001xxxx and up. ERR_SYSTEM and ERR_TIMEOUT are on CardHouse's list of errors
that drop the connection (`sub_82F8F368`), so neither was used.

Run b1 (`captures\20261221-125832-hut-slice-b1-seasons`), PLAY GAME > HUT ONLINE SEASONS:

- the game sent only Sports Seasons command 0x5;
- it showed "Error Loading Seasons Data" with OK, and OK went back to PLAY GAME;
- the connection stayed up, and there was no crash (the tour crashed here on the empty replies).

**The error is clean.**

## Single player: the way to a match (W2-B)

1. PLAY GAME > SINGLE PLAYER opens the lines screen (a tutorial the first time). The card on it
   lists SKT, SHT, HND, CHK, DEF in that order (b3).
2. Start gives "Your team is eligible to play in the game. Do you want to advance, or edit your
   lineup?". A is Advance.
3. **SquadSearch** {CLNT 0, MAXN 3, NAME '', TOR 95, UID} goes out, and SELECT TEAMS shows the
   player's squad and the result (TMNM, ROFF, RDEF, RGK, LOGO). The player was away in b4 and home in
   b6; the pad starts on the player's side either way.
4. A sends **SquadLoad** {SQID, UID = the result's OID}, then SELECT JERSEYS opens; A again gives
   STARTING LINEUPS, then GAME SETTINGS.
5. HUT's game settings are skill level, game style and dynamic ratings, plus volume and visual pages.
   **There is no period length.** A whole match took about 13 minutes with A pressed every 5 s.
6. A starts the match (the commands below). The loading screen waits for START.
7. After the last goal the post-game menu opens (INSTANT REPLAY, 3 STARS, BOX SCORE, ... EXIT). The
   commands after the match have already gone out by then.

## What the code says about the opponent, the match and the coins (static, 2026-12-21)

Read from the recompiled code and the front end's movies. "Live" marks what a run has shown too.

### The opponent

- **SQID must be 1-127.** The game sends it back cut to a *signed* 8 bits (`82FA31E0`,
  `82F9730C`; live, b2). OID isn't cut.
- **PLRS entry n is dressed slot n: 0-17 skaters, 18-19 goalies, exactly 20 cards.** The download
  fails when one of the first 20 has CID 0 or DBID 0, or when card 18 or 19 isn't a goalie. SELECT
  TEAMS then says "This team does not have a valid roster" (live, b2: the goalie was entry 9).
  There's no bound check on PLRS: about 31 cards fit before other data is overwritten.
- **SquadLoad's UID must be the opponent's.** With the player's own id the squad is stored as the
  player's.
- **SquadSearch:** TOR is the player's squad rating, MAXN is always 3, NAME always empty. The game
  keeps up to 20 results but has team ids for 10 (0x222E0 + n). They show as a league of their own
  (7777), up/down picks the team, LB/RB the league.
- **An NHL team can be the opponent.** The other leagues are in the same list, and such a team
  needs no SquadLoad (`IsOfflineTeam` is only true for 0x222E0-0x222E9). With an empty RTLT league
  7777 is absent and the default opponent is a random normal team.
- **Two presses of A:** the first downloads the squad, then the screen picks jerseys; the second
  goes on.

### The coins

**With getConfig's CFGL empty, every reward is 0 coins.** The game works the reward out from it:

coins = completion + round(max(0, the other bonuses) x multiplier) + appreciation

- Bonus i = min(stat, CFGL[28+2i]) x CFGL[27+2i], for i = 0 completion (stat 1), 1 goals, 2 shots,
  3 team stat 36 (not named), 4 faceoffs, 5 time on attack, 6 power play % / 4, 7 passing % / 4,
  8 goals against, 9 penalty minutes, 10 icing, 11 offsides (8-11 are negative numbers).
- The multiplier is difficulty (CFGL[82..86] in tenths, Amateur to Legendary) x the teams' star
  rating difference x **REL / 100** (userReliabilityInfo: REL 0 zeroes it).
- CFGL[125] is the % chance that the starting goalie plays (0: the backup, a reading), CFGL[127]
  the most games a goalie stays tired. CFGL[138] is the appreciation; [139]-[142] a bonus-coin
  window, off when 0.
- The game holds a table of its own for demo mode (`83A5A8B0`). We don't copy it: `CONFIG` in
  hut.py has our own numbers, and a `config.json` beside the saves overrides them.

### The match's commands

**Live, b4, the whole match** (`captures\20261221-225950-hut-slice-b4-match`, server log
`captures\hut-slice\hut-slice-b4-match-server.log`, 23:17:35), all within 5 ms at the final goal:

| Sent | Members that hold something |
|---|---|
| playedGameReward | OID 1000002, RES 4 (the PGMR), SKIL 2 (Pro is 2 here), UID |
| playGame STAT 2 | CRED 150 (the coins earned), PGMR 4 (overtime loss), STGY (60 zeros); no ACID |
| matchRegisterFinish | ID (matchRegisterStart's), STAT 2, OT 1, SCHO 0 (the player's goals, though the player was away), SCAW 1, OTID -1, OTAB and OTNM empty, UWNG 0 |
| changePlayers | 27 cards: the 20 dressed and the 7 reserves |

150 is CFGL[27], the completion bonus: an idle team earned nothing else.

**changePlayers sends whole cards of zeros. Never merge them.** Every CardData member is in the
request, with 0 for DBID, RTNG, CDTP, USRE and the rest, and FTNS 50. Only CID, INJT, INJG, MORL, TRDR and
STAT mean anything. Our server merged every member and wiped 27 cards (fixed; the `hut-match`
golden sends the same zeros). For skaters STAT is games, goals, assists, plus-minus, penalty
minutes (the last a reading); the goalie's was [1, 0, 3641, 1, 6]: 3641 is the match's seconds, 1
the goals against. MORL came as 1 for all who played. The goalie also came back hurt: INJT 5, INJG 1.

Live (b3): SquadLoad went out with SQID 101 and UID 1000002, SELECT JERSEYS, STARTING LINEUPS (both
squads, the right players on the right lines) and GAME SETTINGS followed, and advancing sent, in
one go: matchRegisterStart {CLNT 0, GMID 1, ONL 0, TID 0, UID}, playGame STAT 1 {ACID: the 20
dressed cards; the rest 0}, census data 2 and rooms 0xA {UPDT 0} (both empty replies). Then the
loading screen, which waits for START.

- **Kickoff:** matchRegisterStart, then playGame STAT 1 with ACID, the 20 dressed card ids. The
  game doesn't wait for either.
- **After it:** playedGameReward (only against a downloaded squad), playGame STAT 2,
  matchRegisterFinish, sent together. playGame's success sends changePlayers;
  matchRegisterFinish's sends userReliabilityInfo.
- **playGame STAT 2 never fills SCHO, SCAW, OT, DISC, QUIT.** They come in matchRegisterFinish,
  whose STAT is 1 the player quit, 2 normal, 3 not a valid game.
- **PGMR:** 0 not valid, 1 win, 2 loss, 3 tournament won, 4 overtime loss, 5 out in the last round.
- **playGame's reply:** a VGEN other than -1 also stores CRED as the balance, at kickoff too, so
  STAT 1 needs the real balance. BNUS other than 0 announces a free gold pack, TRPH a trophy card.
  GTIC and PRES aren't read. The reward screen itself shows only the game's own numbers.
- **changePlayers** sends CID, INJT, INJG, MORL, TRDR, STAT and a constant FTNS of 50. Don't store
  that FTNS. It never sends USRE, so the server takes the game off the contracts (kickoff's ACID).
  Reply with the whole cards in PLRS: the game copies them over the squad's.

### Component 0x8D6

The news ticker, `OsdkTicker2Component` (name `82F29C00`, commands `82F29C10`): 2 Register, **3
GetMessages** {IDEN}, 4 UpdateFilters. It polls on a timer and has nothing to do with SELECT TEAMS.
An empty reply is no messages (live, b2). An error would do for 3 and 4 (a reading); for 2 the game
would retry every 5 s, so empty replies are the better answer.

## Names, logos and jerseys

Before this, both teams wore Anaheim's jerseys and the player's name was blank on the scoreboard (b4).
**All of it is live since b6** (`captures\20261221-232604-hut-slice-b6-match120`): Montreal in its away
whites against the player's Toronto blues, "Ultimate Team" on the menus, `MTL 0 HUT 0` on the
scoreboard, and the player's logo and both jerseys on HUT's menu (My Team Gear).

- **The player's name** on the scoreboard is GamerInfo's NAME (13 characters at most) and TMAB (3) from
  gamerGetInfo. The game saves them back as empty as it got them, so a blank gamerSetInfo must
  not overwrite a name (`82F82FA8` reads them, `82FA2AA8` stores them).
- **The opponent's jerseys** are in SquadLoad: JERH and JERA are the team (`exhibitionteams.index`),
  JEHA and JEAA that team's home and away jersey (`stockteamjerseys.jerseyindex`). The game's own pick
  for team N is the row with `teamid` N, `isdefault` 1 and `locstring` 0 (home) or 1 (away)
  (`82F72000`, `82F72070`). **The numbers differ by team**, so look them up in the loaded roster:
  the ROSTER save carries the table. LOGO is the team too (live, b3).
- **The player's logo and jerseys** are cards in SquadLoadActive's ACTV: SUB 13 a logo (STAT[0] the team,
  STAT[3] 1), SUB 11 a jersey (TMID the team, STAT[0] the jersey, STAT[3] 2 home or 3 away). With none
  the game uses 0, Anaheim's. **Five cards at most:** the game copies the list into room for five
  with no check (`82FC3C68`); the squad's players there ended HUT's entry on an error (a1).

`scripts/roster/hut-deck.py` writes the opponent's jerseys and the player's `team` into deck.json.

## Where this stands (2026-12-22)

**On the server inside the game, a player opens HUT, plays a match, is paid, and finds the same coins,
record and cards after a restart.** Three launches, no code change, all three left through EXIT GAME:

| Run | What | Result |
|---|---|---|
| `hut-in-c4`, 60 fps | c2's save after a restart; the gate; a match; the auction house; the cups | all as below |
| `hut-in-c5`, 120 fps | restart, then a match with the frame log | restart the same; match held 120 fps |
| `hut-in-c6`, 60 fps | restart; Old Barn again; the listing's end | the same |

- **Entry.** `HUT's login goes on`, from FEATURED and from PLAY. 1,521 coins, plus 100 for the day; 26 on
  the roster, 1 in the trade pile, L. Kveton on line 1, no tutorial in the store.
- **Matches, all lost.** 0-1 to Calgary (220 coins), 0-3 to Buffalo in the cup (244), 0-2 to Anaheim at
  120 fps (220). GAME AWARDS was seen after each, and its total is what the balance gained.
- **Coins:** 1,521, 1,621 (day 2), 1,841 (match), 1,741 (bought a card), 1,491 (cup fee), 1,735 (cup
  match), 1,955 (match). Record 0-3-0. Both restarts left the save's contents identical.
- **Cups.** Old Barn took its 250 once; after a restart it is still underway, and going in again is free.
  Frozen Pond is free; the loss gave "You have been eliminated", and it is no longer underway. Bronze Blades
  refused our squad.
- **Auction house.** A search, a buy now for 100 (the card is in the collection's deck in the save), and a
  listing at 50 for an hour. It outlived two restarts, ran out unsold and went back to Available Items.
- **120 fps.** From the opening face-off to the end no 5 s report fell under 118, intermissions included.
  The loading and pre-game scenes ran at 97 to 115. Nothing was compiling.

**Oddities.** The cup list shows the old balance after a fee until HUT's menu is opened (the eligibility reply
has no balance). The game says a sale is charged a small fee; we take none. The auction assistant's prices
are N/A. "Upcoming Tournament" says "Coming Soon!", as we send none. Not served, with no effect seen: clubs
0xA28 and 0x640, user sessions 0xC, census data 0x2, rooms 0xB and 0x96.

**Not seen:** a won match or cup, a second cup round, a bid, a listing that sells.

**Driving a match.** Never hold the stick and press A blindly: at the period's end the intermission menu opens,
the stick moves its cursor to GAME MANUAL (EXIT is the next line) and A opens it. c4 lost five minutes there.
A alone is safe (RESUME GAME is picked), or check the scoreboard in a shot before each input.

**Half done: the collection's team reward.** The page says "Team Collected Bonus: 1,000 Reward
Pack(s)", because `TTLS.RWRD` counts packs and we send coins. From the code (not run):
- There is no coins text. RWRD 0 shows none.
- `ULCK` is the time it was paid, in unix seconds; we send 0 or 1, which would show a 1970 date.
- The game sends SetSpecialReward 0x800 for a team whose counts equal its totals, 0 of 0 too, and
  ignores the reply. It sent one at every opening of the NHL page, likely for a team without cards.
- So send RWRD as a pack count, 0 for a team without cards. On 0x800 put the pack's cards in the new
  items, and store the time. `StickerBookStats2` and `TeamReward` should share one test for "complete".

## Runs

- **b5, b6 (W2-B, 6 of 16 used).** b6, 120 fps on the Python server: 0-0 after overtime, then a shootout
  that outlasted the route, so no reward screen. Its hub showed b4's 1,150 coins after the restart.
- **W2-A: 9 runs (a1-a9).** a7 ran without a server: a browser's outgoing connection held port
  5077, the server died at bind, and the game ran offline. The owner didn't count it.
  `scripts/hut-run.ps1` now handles this: it waits for the server's "listening" line, keeps its
  stderr in `<log>.stderr`, and binds 127.0.0.1 when another program's connection holds a port.
- **W2-B: 4 of 16 (b1-b4).** b3 stopped on the loading screen (it wants START, the route pressed A).
  b4 played a whole match; its route then pressed A into Instant Replay, so it was stopped there.
  b3 and b4 are recorded in `captures\hut-slice\<label>-rec`; `tools/hut_check.py` finds 0 errors in b4's.
- During a9, another lane's game copy (`rdc-wc-arch2`) started 13 s after a9's and ran alongside
  it. a9's results look normal.
