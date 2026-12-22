# Notes: HUT's session, squad, card and reward replies

From the recompiled code, unless a line says "live" (slice.md, run b4). Marks: H read in the code, M a reading of it, L a guess. Code: `src/hut/hut_session.cpp`, `hut_squads.cpp`, `hut_cards.cpp`, `hut_rewards.cpp`, `replies.*`. Numbers: `assets/hut/recipe/rewards.toml`.

## getConfig's 144 numbers

The game keeps them at module +0x1CD20 and reads them through vtable +0x1E8 (`82F902D0`). With zeroes nothing pays and the auction's sliders don't move. For 55 places no reader was found; they are sent as 0. `[config]` in rewards.toml sets any place by its number.

| Places | What | Read by | |
|---|---|---|---|
| 27-50 | the reward's twelve lines, two each: coins for one, and the most that count. In order: finish, goals, shots, hits, faceoffs won, attack time, power play (% / 4), passing (% / 4), goals against, penalty minutes, icing, offsides | `82FEB640`, `82FEAA28`, `82FCC3F0`, `82FEA7B8` | H, 27 live |
| 52-79 | the auction screens' price wheels (hut_auction.cpp fills them) | `82F8C9D8` | H |
| 82-86 | the difficulties' multipliers, in tenths | `82FE8718` | H |
| 97 | the most players hurt at once | `82FCF640` | H |
| 98, 99 | a rule we couldn't name; 0 | | L |
| 100-102, 130, 132, 133 | leaving online matches; 0 | | M |
| 103, 104 | how many consumables the collection shows room for | `82F72BC8` | M |
| 124 | the hub's news, ms for each | `82F81958` | M |
| 125 | % chance that the goalie picked starts; 0 is always the backup | `82FCF050` | M |
| 126, 127, 129 | tired goalies: starts in a row before it shows, the most, rating lost | `82F71798` | M |
| 136, 137 | the roster download; 0 | | M |
| 138, 139-142 | coins for the crowd, and a bonus for a while | `82FE9808` | M |
| 143 | extra category bits | | L |

A match's coins = finish + round(max(0, the other lines) x difficulty x the opponent's stars x REL / 100) + the crowd's (H). So **REL 0 (userReliabilityInfo) would pay only the finish**; it is 100.

## A match

At the face-off: `matchRegisterStart` and `playGame` STAT 1, in either order. At the end, within 5 ms (live): `playedGameReward`, `playGame` STAT 2, `matchRegisterFinish`, `changePlayers`.

- `playGame` has no match id: STAT 1 and 2 belong to the newest match. **One payment for each match**, whichever of the two ends comes first. The reply's CRED is the balance at both, since the game shows what it gets (H).
- PGMR: 0 no result, 1 won, 2 lost, 3 won and with it a cup, 4 lost in overtime, 5 lost and out of the cup (4 live; a first-round loss sent 2, `hut-in-c4`). `matchRegisterFinish` STAT: 1 quit (a loss), 2 played, 3 doesn't count.
- The record is GEN's STAT in deckInfo (15 places): 0-2 packs bought, 3 games, 4 cups, 5 and 6 the win and loss streak, 7 when the team was made, 8-10 won, lost, lost in overtime, 11 and 12 tournaments and playoffs, 13 and 14 cards bought and sold (M). login's DRRW, DRRL and DRRO are something else: how others did with a downloaded copy of the squad, so they aren't sent.
- `changePlayers`: only INJT, INJG, TRDR and STAT are kept. **MORL isn't**: `82FD0688` writes "he played" (1 or 0) and `82F98048` copies it to the request, while a card's MORL is its training places. STAT[3] is plus-minus for a skater and can be under 0. Totals that go down are a stale copy and are left alone.
- A card's career left is FTNS less STAT[0], the games played. With careers off, FTNS goes up with the games, so what is left stays.

## Cards

- `moveCard`, `assignCards`: decks are CDTP's values. The game has room for 40 unassigned and 30 in the trade pile; more is refused (errors 32 and 15).
- The game empties its unassigned list only when VUNA changes and the trade pile only when VESC does (`82FB01B0`), so whoever changes a pile must raise its version.
- `activateCard` ATYP and `assignCards` CSTT: 100 the badge, 101 and 102 the kits, 103 the puck, 104 the arena. One of each at a time (M).
- `applyCard` by the used card's SUB: 201 and 202 contracts (STAT 1-3 by the target's level), 51-62 training, 71-78 positions, 79 and 80 letters, 81 team, 82 training length, 83 number, 211-214 healing, 241 coins. 219-222 (fitness, morale) are refused: no meaning found. All targets or none.
- `stickerBookSearch`: CTYP is the kind of card, LEV 10 any level, STAT 255 only cards in use, -1 any for the rest. The roster has no nationalities, so NAT over 0 finds nobody.
- `stickerBookStats2`: the collection's pages (CONT 1-5). The row numbers are a reading (M); a wrong one drops the rows after it. `collection.counts = false` sends none.
- **A team's reward** (`82FBF510`, H). TTLS's RWRD is a number of packs, and 0 shows no bonus. ULCK is when it was paid, in unix seconds. With RWRD over 0, ULCK 0 and all three counts equal to TCTP, TCTJ and TCTL (0 of 0 too), the page sends `SetSpecialReward` 0x800, PARM the team, and shows nothing of the reply. It sends one at a time, so a second whole team waits for the next opening.
- So the server puts the pack (`collection.team_pack`) in the unassigned pile, raises VUNA and stores the time. With no room for all of it nothing is paid, ULCK stays 0, and the game asks again when the league's page is next opened. The cards show at the next `deckInfo`, which HUT's menu sends each time.

## Squads

- PLRS goes by the place: 0-17 skaters, 18 and 19 the goalies, 20-30 reserves. A gap goes out as a card with CID 0 (L), never closed up.
- Someone whose player isn't in the roster, or whose card is in the trade pile, keeps his place in the save; the reply has the best player left instead.
- The game's first save has every line slot at -1 and ratings of 0 (live, a8): both are worked out here.
- 19 squads at most. SQID is 1-127 for an opponent: the game keeps 8 bits, signed.
- `SquadLoad` with the player's own UID is him choosing that squad.

## Defaults, and why

- **About 400 coins for an average match on Pro**, which is what the store's prices assume. An idle loss pays the finish, 220.
- **Contracts, careers, injuries and tired goalies are off.** Packs hold only players, so nothing could renew a contract or heal anyone, and the team would only get worse. The code for all four is there (`[upkeep]`).
- A whole team collected: a Big Club Pack, once; a scenario 100 for each difficulty; the other modes 1,000 at most at once.

## Seen in the game, and not yet

Seen (2026-12-22):

- **A whole team** (`hut-l2-team`, Anaheim 29/29): "Team Collected Bonus: 1 Reward Pack", then "Team
  Completed: 22/12/2026", one Big Club Pack in the log, and 8 new items. Reopening the page paid nothing
  more.
- **The record** (GEN's STAT) in HUT's header: 0-3-0 (`hut-l2-team`), 0-1-0 after a restart
  (`kit-m7-new2`).

Not seen:

1. The coins of a match that was really played, against 400. The idle losses paid 220, 244 (cup) and 220.
2. A squad with a gap, and the stand-in for a missing player.
3. The record on the Stats screens.
4. login's TRBS 1 ("last year's team is dealt with"): hut.py doesn't send it.
5. SquadSearch with no opponents (no roster loaded): does the screen let go?
6. New squad, copy squad and deleting one, from the menu.
7. With `[upkeep]` on: a contract of 0, and an injured player in the lines.
