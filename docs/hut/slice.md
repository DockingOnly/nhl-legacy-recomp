# M7 slice: a hand-made deck and a CPU match (W2-A, W2-B)

The slice puts real cards into HUT and plays one match against the CPU, from HUT's PLAY GAME >
SINGLE PLAYER. This file covers what the dev server (`server/hut.py`) sends and what the game
did with it. It names fields, functions and addresses only. The deck's text and the server
logs stay in `out\` and `captures\`.

Status, 2026-12-21: **W2-A is done** (merged into m7). **W2-B is open**: the error baseline is
done, and the single-player flow reaches SELECT TEAMS with the deck's opponent, but no match has
started yet.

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

## Single player (W2-B, open)

Run b2 (`captures\20261221-130247-hut-slice-b2-single`) went:

1. PLAY GAME > SINGLE PLAYER opens the lines screen (a tutorial the first time).
2. Start gives "Your team is eligible to play in the game. Do you want to advance, or edit your
   lineup?". A is Advance.
3. Advance sends **SquadSearch** (CLNT 0, MAXN 3, NAME '', TOR 95, UID). It went out at the
   SELECT TEAMS screen.
4. SELECT TEAMS shows:
   - away: the player's squad, with OFF/DEF/GOA from its ratings;
   - home: SquadSearch's result (TMNM, ROFF/RDEF/RGK).
5. A on SELECT TEAMS, with the pad still in the middle, sent **SquadLoad** (UID = the opponent's
   OID, SQID). The screen stayed put. In the NHL modes, the pad has to go to a side before A
   starts the match.

What the replies had to hold, so far:

- **SquadSearch**: one RTLT result with OID, SQID, TMNM, TABR, RTNG, ROFF, RDEF, RGK. LOGO is 0,
  so both sides show logo 0's art; the logo isn't mapped yet.
- **SquadSearch's SQID came back cut to 8 bits.** The result said 9001 and SquadLoad asked for
  41 (9001 & 0xFF), though the layout says int32. The opponent's SQID is now 201. This hasn't
  been run yet. `squad_load` answers the opponent for any request that isn't the player's own
  squad.

One unexpected request: component **0x8D6** command 0x3 (IDEN = the user id) came between
SquadSearch and SquadLoad. It isn't named in COMPONENTS. It got an empty reply, and nothing broke
in that run.

**Still open:**

- Moving the pad to the away side (left) and pressing A. `scripts/routes/hut-slice-match.txt` is
  written for this but hasn't run.
- matchRegisterStart, playGame STAT 1 and 2, matchRegisterFinish, playedGameReward and
  changePlayers. They're handled and round-trip offline, but the game hasn't sent them yet.
- The CPU-opponent question. So far the opponent is the one SquadSearch/SquadLoad give, which is
  the downloaded-squad path. Whether an NHL team can be the opponent without them isn't known.
- The reward screen, the coins, and hut.json bringing them back after a restart.
- The period length for a full match, at 60 and 120 fps.

## Runs

- **W2-A: 9 runs (a1-a9).** a7 ran without a server: a browser's outgoing connection held port
  5077, the server died at bind, and the game ran offline. The owner didn't count it.
  `scripts/hut-run.ps1` now handles this: it waits for the server's "listening" line, keeps its
  stderr in `<log>.stderr`, and binds 127.0.0.1 when another program's connection holds a port.
- **W2-B: 2 of 16 (b1, b2).**
- During a9, another lane's game copy (`rdc-wc-arch2`) started 13 s after a9's and ran alongside
  it. a9's results look normal.
