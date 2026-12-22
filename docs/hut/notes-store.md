# Packs, the store and a new player (M7 W4-A, W4-F)

Written 2026-12-21 by the store lane. Everything about the game here was read from its code (the
recompiled C++ and the front end's scripts) and from the dump of run a5; what has since run in the
game is at the end. *High*, *medium* and *guess* say how sure a reading is.

Code: `src/hut/hut_packs.cpp`, `hut_newplayer.cpp`, `store_packs.*`. Numbers:
`assets/hut/recipe/store.toml`. Tests: `tests/hut/unit_store*.cpp`.

## Why run a5 crashed: 28 player cards and no squad

*High; the dump's registers agree.* The number of cards in the reply was the cause, but not in the
reply's own code:

1. createPack's callback `sub_82FB0720` adds the cards to the client's card map, then tells the rest
   of HUT.
2. With **no active squad**, the client builds one (`sub_82FDB688`). It puts the id of every player
   card in the map in a stack array, at sp+96, with no check (`82FDB7A4`). The caller's saved
   registers start at sp+320, so 28 ids fit. Its sibling `sub_82FDC928` does check for 28
   (`82FDCA00`).
3. Card 29 landed on saved r21 and card 30 on saved r22. `sub_82FB0720` keeps a 0 in r22 and starts
   its second pass from it, so it read the card list at byte 0x1E: guest 0x9AC0AABA.

Runs a3 and a4 may be the same bug (*medium*). deckInfo's callback keeps its error code in r22,
so 30 unassigned cards and no squad would turn success into error 30, and an error popup.

| Limit | Why |
|---|---|
| **28 player cards in all, while there's no active squad** | The array above. It counts every card the client knows, not one reply's |
| **40 unassigned cards** | The pile's array; more are dropped without a word (`sub_82FA0CB0`). deckInfo's UCDL and createPack share it |
| 30 cards in escrow (deckInfo's ECDL) | Its array |
| 5 numbers in ATTR, STAT and TRNG | Copied with no check (`sub_82FAAC00`) |

So the server builds the squad before any card goes out, refuses a pack that wouldn't fit in the
pile or that comes with no active squad, and starts a player with 26 cards.

`DUPL` had no part in it. It's a list of `CardIdPair`: CID the new card, DCID the copy already
owned. For those cards the screen hides "send to club" and leaves them out of "send all".

## The store

- **storeGetPackTypes** comes once per visit. What a pack needs (*high* unless marked):
  - ID and PID are both our pack id. PID comes back as createPack's PTYP. Ids 1 to 86 are in the
    client's table of Microsoft offers and 777 is its own, so ours start at 101.
  - PTID 0 (no parent), JPID and OVID -1, SLTP 0 (no limit), STTE 1 (on sale), AVL 1 (coins only),
    ENT and RWD 0 (else the price is forced to 0), UOPD 0 (else it's free and opens at once).
  - NAME and DSCR are shown as we send them (*medium*: the text widget wasn't traced).
  - ASID is the front art (1-9; 0 is random) and ARTD the back (0-6). What each looks like isn't
    known.
  - FOLD must be a folder in FLDS that has packs. A folder's art is its id less 1.
- **Buying** is one request, createPack. The client checks its own copy of the coins first. The
  reply can't carry the new balance; the next deckInfo does.
- **Only PACK_LIMIT_REACHED (0x00240864) is a safe refusal.** After any other error, with
  NOT_ENOUGH_CREDITS and UNASSIGNED_FULL among them, the store waits for an event that never comes
  (*medium*). So every refusal is that one, and the log says why.
- After a pack the screen asks **viewCards** for the new cards and the owned copies of the
  duplicates. The pack doesn't open unless that succeeds. Then stickerBookCard, discardCard or
  moveCard for each card.
- storePackQuantities and storeConsumePack come only for packs limited in number. We have none.
  Nothing calls storeGetPackGroups, and no caller of storeCheckEntitlement was found.

## A new player's first visit

What picks the path (*high*): login is sent with CP 0. Error 0x00010864 (NO_PLAYER_INFO) makes the
game log in again with CP 1 and take its new-user screens. No member of the reply has a say.

**What we do: every player is a known one.** SeedNewPlayer gives coins, 26 cards placed in the
collection, a squad and a team name before login answers. The game then asks for:

1. `login` (CP 0): no error.
2. `SquadList`: the squad, and ACTV.
3. `gamerGetInfo`: INFO with NAME, TMAB and LOGU.
4. `deckInfo`: the coins; no unassigned cards.
5. `getConfig`, `userReliabilityInfo`, `staffBonus`: an error in any of them ends the visit.
6. `SquadLoadActive`, then HUT's hub.

createPack isn't sent, because of **LOGU**: 99 flags as '0' or '1', and flag 98 is "has had the
starter pack". The dev server sent LOGU back empty, so the flag never held and createPack came at
every entry. It still gets an empty pack if it comes. **It must never get an error**: the game sets
no handler for one, and waits for good.

The flag's whole life (*high*, every use of its address was looked at): gamerGetInfo for the player's
own id copies the record, LOGU with it, over the live one (`sub_82FA2AA8`, event 20).
`CheckStarterPack` tests the flag and sets it, gamerSetInfo sends it. A login with CP 1 and HUT's
start put all 99 back to '0'.

**Asking for a name** (`new_player.ask_name = true`; off until it has been tried in the game). The game
has Xbox Live check the typed name and short name (`sub_82FB7BB8`, then XStringVerify, a message to
app 0xFC that our SDK doesn't have). When the check fails the game drops the name and refuses
gamerSetInfo by itself, as profanity (0x001F0864), so the player couldn't leave the screen, and no
server reply can change that. `nhllegacy_online.cpp` overrides the check with HUT on: every name passes.

This is what should happen. Login
still succeeds, but gamerGetInfo answers error 0x00010864 while the team has no name. Then the game
shows its naming screen (*high*: the front end's script), sends gamerSetInfo, and goes on with
deckInfo, createPack (PTYP 1, answered empty) and gamerSetInfo again with the flag set. The name is
5 to 13 characters and the short name 3.

The game's own whole new-user path (login CP 0 refused, then CP 1) isn't used. It wants its starter
cards unassigned with no squad, which is the state that crashed. Its order, for reference: login,
login, gamerSetInfo, gamerGetInfo, createPack, gamerSetInfo, getConfig, userReliabilityInfo,
staffBonus, assignCards, deckInfo, SquadSave, SquadList, SquadLoadActive. Why demo mode stalled in it
wasn't proven; its blank cards are the likely reason (*guess*).

**resetUser**: afterwards the game logs out of HUT and goes to the main menu. The save is made anew
at once. The Util settings stay, and card ids and versions go on from the old ones.

## The daily reward

Login's DLRW opens a popup once. The popup asks for getDailyRewardsInfo (RWDS: up to seven 16-bit
numbers, one per day) and marks the first COND days as received. It sends no claim, so the server
pays by itself, at the first login or deckInfo of a day. The popup may show the numbers as another
currency than coins.

`sections["store"]` holds DAY, COND and DLRW. Asking for the list clears DLRW. When the clock goes
back a day or two nothing is paid until the last paid day has passed. When it goes back further, the
count starts from the new date, unpaid that day.

## The economy

There's no real money, so packs only have to be something to play for. A match is taken to pay
about **400 coins**: a guess, until the rewards are tuned and seen in the game.

| What | Coins | Matches | Why |
|---|---|---|---|
| Starting coins | 2,000 | 5 | A few Pond Packs, or one Farm Team Pack, on the first evening |
| Daily reward | 100 to 400, 1,300 a week | 3 a week | A thank-you, never better than playing |
| Pond Pack | 500 | 1 to 2 | Something to open after most matches |
| Farm Team Pack | 1,500 | 4 | An evening's play; replaces the bronze starters |
| Big Club Pack | 4,000 | 10 | The goal of a few evenings |
| Marquee Pack | 9,000 | 22 | For when the squad is nearly all gold |

What a pack's cards are worth, as a share of its price, on the two real rosters
(`catalog_of_the_users_rosters` draws 1,500 of each and fails when a pack pays for itself):

| Pack | Discarded | Sold at auction, at most | Has a player rated 90+ (disc / 2026-27) |
|---|---|---|---|
| Pond | 37% | 88% | 0% / 0% |
| Farm Team | 33% | 84% | 0% / 2% |
| Big Club | 27% | 83% | 2% / 15% |
| Marquee | 23 to 27% | 67 to 90% | 5% / 59% |

The first numbers failed this badly on 2026-12-21: sold at auction, a pack's cards were worth 5 to 30
times its price, because the market gave a 95 about 87,000 coins. The chance of a **rare** card
matters most: a rare gold is always among the best fifth of the golds.

What a pack holds on average, over 20,000 draws of each (a made-up catalog with one rare player in
five, before the rare chances went down):

| Pack | Cards | Bronze | Silver | Gold | Rare |
|---|---|---|---|---|---|
| Pond | 6 | 4.93 | 0.95 | 0.12 | 1.65 |
| Farm Team | 8 | 2.65 | 4.55 | 0.80 | 2.44 |
| Big Club | 8 | 0.81 | 3.56 | 3.63 | 2.87 |
| Marquee | 10 | 0 | 2.78 | 7.22 | 4.38 |

To tune:

- **A match pays more or less than 400:** scale the prices by the same factor.
- **Quick-sell and the market** (`cards.toml`) must keep a pack's cards worth less than its price, or
  packs pay for themselves. A bronze is worth about 20 at quick-sell, a silver 50 to 65, a gold 140 to
  1,400; at auction 45, 110 to 160, and 330 to 9,500.
- **Better cards are rarer** inside a tier: each point of rating makes a card about a seventh less likely
  (`falloff`), so a 90 comes about a tenth as often as a 75.
- **The starting squad** is 1 gold of 80 at most, 5 silver and 20 bronze, untradeable and worth
  nothing at quick sell, so it can't be turned into coins.

## Seen in the game, and not yet

Seen (2026-12-22):

- **A new player** goes straight to the hub with no createPack, and on the second entry too
  (`kit-m7-new`, `kit-m7-new2`).
- **The packs** show with name, text, price and art (`hut-in-c2`).
- **Buying a Pond Pack:** the six cards show; one went to the active roster, one to the trade pile, one
  was quick-sold and three went to the collection. 2,000 - 500 + 21 = 1,521 coins (`hut-in-c2`).
- **The daily popup** names Coins; on day 2 it had day 1 ticked and paid 100 (`hut-in-c4`).

Not seen:

1. `ask_name = true`: the naming screen comes, takes a typed name, and leads to the hub.
2. A purchase refused with PACK_LIMIT_REACHED leaves the store usable.
3. Daily rewards from day 3 on.
