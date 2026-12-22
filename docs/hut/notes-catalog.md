# Notes: the catalog

How the loaded roster becomes HUT's cards. Addresses are in the retail xex. Read statically unless
a line says otherwise: nothing here has been seen in the running game yet.

## The path

1. **Main thread, at the roster check:** `PublishRoster` (`roster.cpp`) walks from `0x83D93ADC` to
   the six tables it needs and copies them into a `RosterSnapshot`. It reads each pointer through
   `GuestMemory`, which refuses anything outside `0x10000`-`0xDFFFFFFF` or on a page that isn't
   there, and it looks at the busy byte before and after. When it refuses, the last snapshot stays.
2. **Server thread, at a login or deck request:** `RefreshCatalog` builds the catalog when the
   version changed, then matches the save's cards to it.

`roster_tdb.cpp` decodes the tables and doesn't care where they are, so the tests run it on
`db/nhlng.db`, on a roster save and on made-up tables. Decoding takes about 4 ms and a catalog about
3 ms (5,395 players, on the development PC).

## The overall (RTNG)

- **`gCardOverallWeights_*` are dead in retail.** All 15 values are 1.0 and nothing reads them. The
  live copies are at `0x83A5F55C` (goalie), `0x83A5F570` (forward) and `0x83A5F584` (defense). The
  client shows `RTNG` as it was sent.
- **The roster's stored overall is stale**, so we don't use it.
- **The game computes an overall** from `ResourceKernel::Worth2`. `W = be32(0x83BD8464)` is 0 until
  it's made. The table count is at `W+0xCC`, the tables at `be32(W+0xD4)`, 12 bytes each: `s16`
  column count, then pointers at +4 (`s16` column starts) and +8 (`s16` cells). Table 9 is for
  forwards, 6 for defensemen, 13 for goalies.
- **Columns**, with N groups (6 for a skater, 3 for a goalie): 0 to N-1 are weights, N holds each
  group's low and high, N+1 to 2N are rating ids (0 = none), 2N+1 holds the groups' shares.
- **Formula**, all in integers, ratings on the 36-99 scale. For a group: `W` = its weights summed,
  `S` = weight x rating summed and held between `low*W` and `high*W`, and
  `group = clamp((S - low*W) * 1000 / (high*W - low*W), 0, 999)`. The overall is
  `clamp(sum(share * group) / 100 / 10, 36, 99)`.
- We read the tables from the player's own game at run time. The numbers are EA's and aren't in the
  repo. If they aren't loaded or look odd, `RTNG` is our own fit (1.75 x the mean of the five
  `ATTR`, less 66), the log says so, and the next roster check tries again.

## The five attributes (ATTR)

- **Order**, from the string-id tables at `0x83A5A874` (skaters) and `0x83A5A860` (goalies):
  Skating, Shooting, Hands, Checking, Defense; High, Low, Quickness, Positioning, Rebound Control.
- The client shows `clamp(ATTR + TRNG, 36, 99)`.
- **Which ratings go into each is our choice.** No formula was found. The lists are in
  `assets/hut/recipe/cards.toml`.

## Rating ids

The order the overall tables use, and (a guess) what `AIAT`'s `ATID` means, which was open
question 5 in [carddata.md](carddata.md):

- **Skaters, 0-25:** overall, acceleration, aggression, agility, balance, bodychecking,
  defawareness, deking, discipline, durability, endurance, faceoffs, fightingskill, handeye,
  offawareness, passing, poise, puckcontrol, shotblocking, slapaccuracy, slapshotpower, speed,
  stickchecking, strength, wristaccuracy, wristshotpower.
- **Goalies, 0-19:** overall, aggression, agility, positioning, breakaway, durability, endurance,
  5hole, gsh, gsl, passing, poise, pokecheck, puckplayfrequency, reboundcontrol, shotrecover, speed,
  ssh, ssl, vision.

## Who gets a card, and which team

- One card for each active bio row with an `exhibitionplayers` entry in table 0 and a ratings row.
  That leaves out the empty spare rows and the EASHL stand-ins.
- **Team:** his NHL club when he's on one, else the team in his bio row. National and All-Star
  teams don't count for a man who has a club. A few NHL players' bio rows name a Winter Classic
  team, which is why the club goes first.
- **No team:** `TMID` 255. No team row has it. `sub_82F72570` (league) and `sub_82F727C0` (art)
  both fall back to defaults when the row is missing: league 11, and Custom Team 00's art.
- **Defense:** right-handed shots are RD, the rest LD.
- **Opponents:** each NHL club's 20 dressed players in the roster's own lines, squad id = team
  index + 1. A club without a full lineup gets `BuildSquad`'s lines, or is left out.

## Jerseys, and the player's club

- **A team's own jerseys** are `stockteamjerseys` (`wgjx`) rows with `teamid` (`gXCm`) = the team,
  `isdefault` (`MSFy`) 1 and `locstring` (`gZuU`) 0 for home, 1 for away; the number is `jerseyindex`
  (`xnYt`). They go on `RosterTeam`, `CatalogTeam` and `CatalogOpponent`.
- **`teamid` is `exhibitionteams.index`**, a reading: `sub_82F72000`'s caller looks the jersey up with
  the same number it stores as the team. The rosters can't tell, since row and index are equal in
  all of them. In the game, Calgary's and Edmonton's came out right (`hut-in-c4`), and Florida's on
  HUT's hub (`kit-m7-new`).
- **`jerseyindex` counts within a team.** In the disc roster and the 2026-27 one all 30 clubs have
  two numbers, but only 7 different pairs between them, so a number means nothing without its team.
- **The table is optional.** Missing or odd, every team has 0 and 0, the log says so, and the rest of
  the catalog stands. The four Winter Classic teams have only a home or only an away row; the other
  side is 0.
- **The player's club** (`club_items.*`) is an NHL team picked once: `club_team` in `store.toml`, or
  any of the 30. The save keeps only its index, in `sections["club"]` as `TEAM`. `ClubItems` makes the
  logo and the two jerseys from the current catalog each time, for SquadLoadActive's `ACTV`. A save
  without a club gets one at the next login, and starting over picks again.

## Matching cards to people

- Same birth month and day, same last name, and the same first name. A different first name counts
  only when the `game_id` is the same (Alex and Alexander). Capitals, accents and punctuation don't
  count.
- When several fit: the one with the same first name, then the card's own `game_id`, then the only
  one at his position, then the only goalie or non-goalie. If two still fit, the card waits as
  `available = false`: a wrong person is worse than a missing one.
- A match updates the card's `dbid`, team, ratings, jersey and quick-sell price. The contract,
  training, injury, stats, rare flag, and a team or position that a card changed all stay.
- `available` turns true again when a roster has him.
