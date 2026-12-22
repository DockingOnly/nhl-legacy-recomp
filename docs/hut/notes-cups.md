# Notes: HUT's cups and the auction house

From reading the recompiled code and the game's own menu scripts. Live (`hut-in-c4`, `hut-in-c6`): the lists, the bracket, a fee, a refused squad, a first-round loss; a search, a buy now, a listing that ran out. The rest hasn't been checked in the game. Marks: H read in the code, M a reading of it, L a guess.

## The cups

**Open question 6: the live family is `trnmnt*`.** Categories (0x391), list (0x38A), enter (0x392), eligibility (0x38C) and, on the hub, upcoming (0x394). The blob pair 0x387/0x388 is only named by a debug menu, and its serializer writes nothing in this build. Nothing was found that sends 0x385, 0x38B, 0x38D or 0x390. All eleven are answered.

**The order of things (H).** Pick a cup: `trnmntEnter`. The bracket loads: `trnmntEnter` again. Lineups: `trnmntEligibility`. The match: `matchRegisterStart` (TID), `playGame` STAT 1. After it: `playGame` STAT 2, then `matchRegisterFinish` without waiting for the first reply. Back at the bracket, unless the cup was won or lost: `trnmntEnter`. So entering is also the refresh, and changes nothing the second time.

**Who keeps what.** The server makes the whole bracket: opponents, the other games' results, the round. The game draws it, works out a win or loss itself, and adds the cup's prize to the coins it reports.

| Member | What it does | |
|---|---|---|
| TGT | 0 plays the CPU, 1 goes to matchmaking. Only 0 is sent | H |
| NGMS, TYPE | 15 games (16 teams) or 7 (8 teams). With 7, TYPE must be 0 or the game never sees the cup won | H |
| TPGS | the round being played, from 0 | H |
| TNGL | the games, round after round. The last one with the player in it (USRA or USRB = UID) is the next match, so the player is put in a round only once it is reached | H |
| TEMA, TEMB | `exhibitionteams.index`, -1 for "???". Never 0x222E0 or over: the game would build a HUT squad | H |
| DFLT | 0-3, the CPU's skill; the stars show 2 more | H, names M |
| PLEN | minutes a period; under 4 plays 5 | H, the unit M |
| TBNS | NMGM = round + 1, BNUS / 1000 times the match's coins, in place of the difficulty's own multiplier | H |
| PRZE | shown, and added by the game to `playGame`'s CRED when the cup is won | H |
| PRPK | shown only: the server would have to give the pack. 0 is sent | H |
| TPRS | PNME lines under the eligibility heading: 32 characters, four fit. The server judges them (ELBL) | H |
| LOCK | a fixed "locked" message; nothing is sent | H |
| DTST | a date in the trophy room, no meaning beyond that. Today's is sent | H |

The game finds the highlighted cup by its place in the last list without checking the bounds, so the list's order never changes while it runs.

`matchRegisterFinish`: TRID the cup, STAT 2 played, 1 quit, 3 not counted (TRID is 0 then), UWNG the game was won, UWNT the cup was won, SCHO the player's score and SCAW the other's.

**Rules of ours.** The fee is taken at the first eligibility check, not on entering, since looking at the bracket is entering. A loss ends the run. A quit match is played again (`quit_ends_run` changes that): the game itself doesn't treat it as a loss, and has no way to abandon a cup. The prize is paid once for each win, whichever of the two reports comes first.

**What ends online.** Seasons (Sports 0x815/0x816: it has left the hub before it asks, so it needs its clean end most; seen: "Error Loading Seasons Data", OK goes back, `hut-l2-team`), Play a Friend, the leaderboards and friend records (no match). Cups with TGT 1 are never sent, and playoffs are hidden by the game.

## The auction house

**The market** is made up: the day, the player's id and a listing's number decide a listing, so paging and polling see the same thing and nothing is saved until the player bids, buys or watches. A listing's trade id is 0x40000000 | day (14 bits) | number (14 bits), and the card keeps it as its CID for good, because the game finds the bought card by it. The saved copy of a trade wins over the made-up one.

**Coins.** A bid takes its coins at once and gives them back only if the deal falls through; whether someone else goes over a bid is decided by the listing (`bids`), and shows at once. A listing of the player's has its outcome decided when it is listed; the clock only reveals it. The sold card goes and the coins come in one commit.

**The clock.** When it moves back, everything running keeps the time it had left. A clock moved forward ends listings early, no more.

| Member | What it does | |
|---|---|---|
| request MYTR | 2 is the player's own listings, from HUT's menu and the trade pile; the filters beside it are leftovers (STYL is garbage). 0 is the market | H |
| CRED / RESV / HBID | buy now (0 none) / first bid / highest bid, or what it sold for | H |
| EXTM | seconds left, -1 when over | H |
| STAT | 1 up for sale, 3 ran out, 4 sold | H |
| YBID | 0, 1 outbid, 2 highest (the game then adds the bid to the coins it shows) | H |
| INBX | won: the game moves the card to the unassigned pile (`moveCard`, deck 6) and opens it | H |
| CID | must be the trade's in every reply, or the row stops changing | H |
| SELN | 63 characters at most: copied into 64 bytes unchecked | H |
| `isViewTrade` CRED | the player's balance, on every poll | H |
| `isOfferTrade` | a bid and buy now are the same command | H |
| `isRemoveWatch` | TIDL, not TID | H |

Errors: from `isSearch` on the search screen, `isViewTrade` and `isWatchTrade` (but for 33, the full list) they throw the player out of HUT, so those never give one.

**Not simulated:** cards offered for cards (none come; sending one is refused as closed), staff, training and other non-player cards on the market. **Filters without data:** nationality and playing style; the catalog doesn't have them, so such a search is empty.

## For the other handlers

| Handler | Must |
|---|---|
| `getConfig` | call `AddAuctionConfig(ctx.recipe, cfgl)`: with zeroes in CFGL 52-79 the price sliders don't move |
| `deckInfo` | call `AuctionTick` first and commit if it says so. ECDL: every available deck-5 card, listed ones too, every time, 30 at most; ECNT their number. UCDL 40 at most |
| `moveCard` | accept a card that is already where it goes, and send VER -1/-1/-1, so the next `deckInfo` looks new (M). To deck 5: refuse a 31st with 0x000F0864 |
| `moveCard`, `discardCard`, `applyCard`, `consumeCard`, `removeCard`, squad saves | refuse a card `AuctionHolds` with 0x00080864, asked before changing anything |
| `playGame` STAT 2 | `TakeTournamentPrize`: the match earned CRED - `claimed`; pay that (scaled as the recipe says) + `granted` |
| `matchRegisterFinish` | `TournamentMatchFinished`, once for each match id, then commit |
