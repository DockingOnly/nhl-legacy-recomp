#!/usr/bin/env python3
"""Writes deck.json: the hand-made HUT deck of M7's slice, from the ACTIVE roster on this PC.

    python scripts/roster/hut-deck.py --saves SAVES --out out/hut-slice/deck.json
        [--roster SAVE] [--meta nhlng-meta.xml] [--opponent MTL] [--cards 30] [--game DIR]

The local server (server/hut.py) reads deck.json from beside its --hut-saves file. It seeds a
new player's cards from it, and it is the opponent squad that SquadSearch and SquadLoad hand
out. It holds the roster's names and ratings, which are EA's (or the player's own roster
build's), so it is written under out\\ and never committed (M7-PLAN.md, "Rules").

The roster read is the save the game loads at start: the newest `ROSTER <time>` in the saves'
content folder (--roster names another). With none, there is nothing to read: the game then
plays the disc's roster, which this script doesn't open.

Each card is the minimal card of docs/hut/carddata.md:
- DBID = the player's exhibitionplayers.playerid (= game_id; bits 24-31 = 0, a normal card);
- SUB = POSI = his card position (0 C, 1 LW, 2 RW, 3 LD, 4 RD, 5 G; a defenceman goes left or
  right by the hand he shoots with);
- TMID = PTID = his team's exhibitionteams.index;
- RTNG = his overall (c_overall + 36), JERS = his number, STRD = [first name, last name];
- ATTR = five of his ratings, shown on the card only (ours: skaters speed, offensive awareness,
  passing, defensive awareness, checking; goalies positioning, rebound control, five hole,
  glove high, breakaway);
- GRAD = the card level by overall (1 bronze, 2 silver, 3 gold): it picks the card's art;
- USRE (contract games) and FTNS (career games) above 0, STAT and TRNG five zeros.
CID and UID are the server's to give.

The player's cards: --cards cards (default 30) of NHL players not on the opponent's team, by
position 6 C, 6 LW, 6 RW, 4 LD, 4 RD, 4 G for 30 (scaled for other counts), taken at even steps
down each position's list by overall so the deck has bronze, silver and gold cards.

The opponent: the 20 players --opponent's team dresses, with the roster's line slots (the
server turns them into SquadSave's LINE), and the team's home and away jersey.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(HERE))
from gamesave import GameSave  # noqa: E402
from tdb import Database  # noqa: E402

TITLE_FOLDER = ("454109EC", "00000001")
CARD_POSITIONS = ["C", "LW", "RW", "LD", "RD", "G"]
SHARE = {0: 6, 1: 6, 2: 6, 3: 4, 4: 4, 5: 4}  # cards per card position in a 30-card deck
CONTRACT_GAMES, CAREER_GAMES = 20, 500
# The roster's line slots (exhibitionrostertable's one-bit fields), in the game's order.
SLOTS = ([f"l{i}{s}" for i in range(1, 5) for s in ("c", "lw", "rw")]
         + [f"l{i}{s}" for i in range(1, 4) for s in ("ld", "rd")] + ["g1", "g2"]
         + [f"pp{u}{s}" for u in (1, 2) for s in ("c", "lw", "rw", "ld", "rd")]
         + [f"pp4_{u}{s}" for u in (1, 2) for s in ("c", "lw", "ld", "rd")]
         + [f"pk4_{u}{s}" for u in (1, 2) for s in ("c", "lw", "ld", "rd")]
         + [f"pk3_{u}{s}" for u in (1, 2) for s in ("c", "ld", "rd")]
         + [f"ot_{u}{s}" for u in (1, 2, 3) for s in ("c", "lw", "ld", "rd")]
         + [f"s{i}" for i in range(1, 6)] + ["x1", "x2"])
SKATER_ATTR = ("c_speed", "c_offawareness", "c_passing", "c_defawareness", "c_bodychecking")
GOALIE_ATTR = ("c_positioning", "c_reboundcontrol", "c_5hole", "c_gsh", "c_breakaway")


def card_level(overall: int) -> int:
    """GRAD, the card level (CARD_LEVEL): 1 bronze, 2 silver, 3 gold, by the game's own tiers
    (sub_82F98EA8). The card's background art is common_<level> or rare_<level>; with 0 the game
    looks for a common_0 that doesn't exist and HUT's entry ends on an error (slice runs a1-a2)."""
    return 1 if overall <= 64 else 2 if overall <= 74 else 3


def newest_roster(saves: Path) -> Path:
    """The ROSTER save the game loads: the newest by its name's time, in any profile folder."""
    found = sorted(p for p in saves.glob(f"*/{TITLE_FOLDER[0]}/{TITLE_FOLDER[1]}/ROSTER */ROSTER *")
                   if p.is_file())
    if not found:
        raise SystemExit(f"no ROSTER save under {saves}: the game plays the disc's roster")
    return max(found, key=lambda p: p.name)


def find_meta(args) -> Path:
    for p in (args.meta, REPO / "out" / "roster-build" / "nhlng-meta.xml"):
        if p and Path(p).exists():
            return Path(p)
    # Out of the player's own game files, as build.py does.
    sys.path.insert(0, str(HERE))
    from importlib import import_module
    build = import_module("build")
    meta = build.eb_file(args.game / "cacheboot.big", "db/nhlng-meta.xml")
    out = REPO / "out" / "roster-build" / "nhlng-meta.xml"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(meta)
    return out


class Roster:
    def __init__(self, db: Database):
        self.db = db
        self.bio, self.teams = db["exhibitionplayerbiotable"], db["exhibitionteams"]
        self.ros, self.pl = db["exhibitionrostertable"], db["exhibitionplayers"]
        sk, gk = db["exhibitionskaterai"], db["exhibitiongoalieai"]
        self.skater = {sk.get(r, "game_id"): r for r in range(sk.count)}
        self.goalie = {gk.get(r, "game_id"): r for r in range(gk.count)}
        self.sk, self.gk = sk, gk
        self.bio_row = {self.bio.get(r, "game_id"): r for r in range(self.bio.count)}
        # game_id of each exhibitionplayers.index, for players of table 0 (the roster's own)
        self.gid_of = {self.pl.get(r, "index"): self.pl.get(r, "playerid")
                       for r in range(self.pl.count) if self.pl.get(r, "table") == 0}

    def team_index(self, row: int) -> int:
        return self.teams.get(row, "index")

    def team_row(self, abbr: str) -> int:
        for t in range(30):
            if self.teams.get(t, "abbrname").upper() == abbr.upper():
                return t
        raise SystemExit(f"no NHL team {abbr!r} in the roster")

    def card(self, gid: int, team_row: int, jersey: int | None = None) -> dict | None:
        b = self.bio_row.get(gid)
        if b is None:
            return None
        pos = self.bio.get(b, "position")
        if pos == 4:
            r = self.goalie.get(gid)
            if r is None:
                return None
            ratings, names, card_pos = self.gk, GOALIE_ATTR, 5
        else:
            r = self.skater.get(gid)
            if r is None:
                return None
            ratings, names = self.sk, SKATER_ATTR
            card_pos = pos if pos < 3 else (4 if self.bio.get(b, "handedness") else 3)
        team = self.team_index(team_row)
        return {
            "DBID": gid & 0xFFFFFF, "SUB": card_pos, "POSI": card_pos, "TMID": team, "PTID": team,
            "RTNG": ratings.get(r, "c_overall") + 36,
            "JERS": jersey if jersey is not None else self.bio.get(b, "jersey"),
            "STRD": [self.bio.get(b, "firstname"), self.bio.get(b, "lastname")],
            "ATTR": [ratings.get(r, n) + 36 for n in names],
            "GRAD": card_level(ratings.get(r, "c_overall") + 36),
            "USRE": CONTRACT_GAMES, "FTNS": CAREER_GAMES,
            "STAT": [0] * 5, "TRNG": [0] * 5,
        }

    def jerseys(self, team: int) -> list[int]:
        """The team's [home, away] jersey: stockteamjerseys.jerseyindex of its default rows with
        locstring 0 and 1, the rows the game itself picks. SquadLoad's JEHA and JEAA."""
        table = self.db["stockteamjerseys"]
        slots = {table.get(r, "locstring"): table.get(r, "jerseyindex") for r in range(table.count)
                 if table.get(r, "teamid") == team and table.get(r, "isdefault")}
        return [slots.get(0, 0), slots.get(1, slots.get(0, 0))]

    def nhl_rows(self) -> list[dict]:
        """Roster rows of the 30 NHL teams, with the row's team."""
        return [self.ros.row(r) for r in range(self.ros.count) if self.ros.get(r, "team") < 30]


def build_deck(roster: Roster, opponent: str, count: int, team: str) -> dict:
    opp_row = roster.team_row(opponent)
    rows = roster.nhl_rows()
    # The opponent: his team's dressed players, with their slots.
    opp_cards = []
    for row in sorted((r for r in rows if r["team"] == opp_row and r["rosterstatus"]),
                      key=lambda r: r["key"]):
        gid = roster.gid_of.get(row["playerindex"])
        card = roster.card(gid, opp_row, row["jersey"]) if gid is not None else None
        if card is None:
            continue
        card["CTCY"] = row["captain"]
        card["slots"] = [s for s in SLOTS if row.get(s)]
        opp_cards.append(card)
    # The player's cards: every other NHL player by position, at even steps by overall.
    pool: dict[int, list[dict]] = {p: [] for p in range(6)}
    for row in rows:
        if row["team"] == opp_row:
            continue
        gid = roster.gid_of.get(row["playerindex"])
        card = roster.card(gid, row["team"], row["jersey"]) if gid is not None else None
        if card:
            pool[card["POSI"]].append(card)
    cards = []
    for pos, share in SHARE.items():
        want = max(1, round(share * count / 30))
        ranked = sorted(pool[pos], key=lambda c: (-c["RTNG"], c["DBID"]))
        step = max(1, len(ranked) // want)
        cards += ranked[::step][:want]
    teams = roster.teams
    own = roster.team_index(roster.team_row(team))
    return {
        "opponent": {"abbr": teams.get(opp_row, "abbrname"), "name": teams.get(opp_row, "fullname"),
                     "team_index": roster.team_index(opp_row),
                     "jerseys": roster.jerseys(roster.team_index(opp_row)), "cards": opp_cards},
        "team": {"index": own, "jerseys": roster.jerseys(own)},
        "cards": cards,
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--saves", type=Path, required=True, help="the saves folder (--app.user_root)")
    ap.add_argument("--roster", type=Path, help="a ROSTER save (default: the newest in --saves)")
    ap.add_argument("--meta", type=Path, help="nhlng-meta.xml (default: out/roster-build's, or "
                                              "read from --game)")
    ap.add_argument("--game", type=Path, default=REPO / "game" / "extracted")
    ap.add_argument("--opponent", default="MTL", help="the opponent squad's NHL team")
    ap.add_argument("--team", default="TOR", help="the NHL team whose logo and jerseys the player has")
    ap.add_argument("--cards", type=int, default=30)
    ap.add_argument("--out", type=Path, default=REPO / "out" / "hut-slice" / "deck.json")
    args = ap.parse_args()
    save = args.roster or newest_roster(args.saves)
    db = Database(GameSave.load(save).database(), find_meta(args))
    deck = build_deck(Roster(db), args.opponent, args.cards, args.team)
    deck["roster"] = save.name
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(deck, indent=1, ensure_ascii=False), encoding="utf-8")
    by_pos = {p: sum(c["POSI"] == i for c in deck["cards"]) for i, p in enumerate(CARD_POSITIONS)}
    print(f"{args.out}: {len(deck['cards'])} cards {by_pos}, opponent "
          f"{len(deck['opponent']['cards'])} cards, from {save.name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
