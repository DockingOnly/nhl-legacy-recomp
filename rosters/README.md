# Rosters

Current NHL rosters for NHL Legacy, built from public facts. M5 in [ROADMAP.md](../ROADMAP.md).

- `2026-27/facts.json`: the 2026-27 rosters as the NHL's public API gives them. For every player
  there's the NHL API id (the stable id later imports attach to), name, number, position, hand,
  height, weight, birth date and place, draft, career NHL games, and regular-season totals per
  club league since 2023-24. These are facts only: no ratings, no photos, nothing of EA's.
- `2026-27/letters.json`: each club's captain and alternates (NHL id and name), which the NHL's API
  doesn't have. Taken from Wikipedia's list of current captains and alternates, every name matched
  to a player of the same club in `facts.json`. Update it by hand when a club names a captain or
  trades one; `build.py` reads it from beside `facts.json`.
- `2026-27/contracts.json`: the contracts of 213 players, the best known and 43 others (NHL id, name, dollars a year, last season, an
  extension already signed), which the NHL's API doesn't have either. Looked up by hand in club announcements and the news, two
  links each; never copy from a contract site (CapWages, PuckPedia, Spotrac). Update it by hand when one of them signs.
  `scripts/roster/contracts.py` works out everyone else's from these. `build.py` doesn't use them yet: that comes with M8
  ([notes](../docs/m8/notes-contracts.md)).
- The roster itself is built on the player's PC, from their own copy of the game:
  `scripts/roster/build.py` writes a ROSTER save, which the game loads at start.

## Build and load it

```powershell
python scripts/roster/build.py
```

That writes `ROSTER <time>` into the saves folder (`%APPDATA%\NHLLegacyRecomp`), named newer than
any roster saved before, so the game loads it at its next start. Close the game first.

It also writes the mod `NHL 2026-27` into the mods folder (`game\mods` in a source checkout,
`mods` beside `nhllegacy.exe` in a package): your own copy of the game's language files, with
the clubs' new names. The roster save names a club on some screens (the team lists' order), the
language files on the rest (Team Rosters' label, scores, menus). It's built from your copy too,
so it never ships.

The game's own menu switches rosters: CUSTOMIZE > Save/Load/Delete > Load > Rosters lists every
roster save by name ("NHL 2026-27" for this one). Pick one, then press Up to **Proceed** (the
question starts on Cancel). To go back to the game's own rosters for good, delete ours in
Save/Load/Delete > Delete, and turn the names mod off: put `#` before `NHL 2026-27` in
`mods\load-order.txt`.

A roster of your own (a fantasy league, another season) is a facts file in the same format:
`python scripts/roster/build.py --facts my-league.json --name "My League"`.

`--saves DIR` and `--mods DIR` write into other folders (tests use copies in `out\roster-saves`
and `out\roster-mods`, and start the game with `--nhllegacy.mods_folder`);
`--dry-run` only reports. `scripts/roster/show.py <save> PIT` prints a team with its lines and checks
every team.

Beside the saves, `rosters\<save>.ids.json` lists every player's NHL API id with his `game_id` (the
game's own id for him, under `row`) and, for players the game already had, his EA id. Later imports
(faces, roster updates) find players by it.

A rebuild keeps ids: after a trade or a call-up each new player keeps the `game_id` he had, so a
Hockey Ultimate Team card still shows the same player. The build reads the newest ids file made with
the same `--name` (`--ids FILE` names another, `--fresh-ids` starts over), so don't delete it. A
player who leaves the facts stays in the file (`retired_ids`) and his id is held for him, unless
there's no other left for a new player. Until he's back, that id is the 2015 player it came from.

## Refresh the facts

```powershell
python scripts/roster/fetch_facts.py
```

Reads the 32 current rosters and each player's page (about 830 requests, a few minutes; answers are
cached under `out\roster-cache\<date>`). Commit the new `facts.json`. A traded captain or
alternate also needs `letters.json`: a lettered player who left the club is left out, and the
build fills the letter as if the club had no list.

## How the roster is made

- **Ratings are ours** (`scripts/roster/ratings.py`): points per game scaled to NHL equivalents and
  weighted to recent seasons, NHL ice time, size, penalty minutes, faceoffs and age. Goalies: save
  percentage (other leagues' adjusted to the NHL) and share of starts. The game works out its own
  overall from the attributes; ours are set so it lands within about 2 of our level (a few goalies
  up to 5). M8 replaces the level with the game's own overall formula.
- **Players already in the game** (272 of 800, matched by birth date and last name) keep their face,
  name call and photo. New players get a generic face, no name call and no photo.
- **Teams:** the 30 NHL teams get 22 or 23 players each, 20 dressed, with lines, power play,
  penalty kill, overtime and shootout set from our ratings. The letters are the clubs' own
  (`letters.json`), one C and two A's a club because the game's own data always has that: a club
  without a captain (Columbus, Detroit, Vancouver in 2026-27) gives the C to its alternate with
  the most NHL games, and a club that rotates more than two alternates keeps the two with the
  most. Letters still missing (a club with no list, a lettered player it has no room for) go to
  the most NHL games among its best ten. The All-Star teams are the best of each conference.
- **Seattle and Vegas** have no team in the 30-team game until M9, so their players are free
  agents, as are players a team has no room for. **Utah** takes Arizona's slot under its own name,
  with the Coyotes' logo, jerseys, arena and name call until M10. Team names ship as text; logos
  are only ever built on the player's PC (decision 3 in [POST-1.0-PLAN.md](../docs/POST-1.0-PLAN.md)).
- **Dates:** the game's calendar is still 2015-16 (M8 moves it), so dates are moved back 11 years
  (`--year-shift`): ages, contracts and the draft work, but birth years show 11 years early.
- **Contracts** are a placeholder by rating and age, kept under the game's 2015 cap, until the
  contracts decision.
