"""The contracts build.py writes, in the season's real dollars. A player gets, in this order:

1. his own, from contracts.json (looked up by hand: rosters/README.md);
2. an entry-level one, where his age and first professional season say he is still on it;
3. one worked out from the known contracts of the players nearest to him in overall and age: their
   median pay, and the seasons left of one of them. Nothing here is fitted to our ratings, so it
   holds when they change.

Then each club is brought between the league's floor and cap. Only contracts of the third kind move.
"""
from __future__ import annotations

import collections
import statistics
from dataclasses import dataclass

FLOOR, CAP = 77_000_000, 103_900_000  # 2026-27's 76.9 and 104.0, with room for rounding
MINIMUM = 850_000
ENTRY_LEVEL = 975_000
NEAREST = 9
STEP = 5_000  # the game stores dollars in these


@dataclass
class Contract:
    dollars: int
    seasons: int  # left, this one included
    kind: str     # "real", "entry" or "worked out"
    extension: tuple[int, int] | None = None  # dollars and seasons, from when this one ends


def seasons_between(first: int, last: int) -> int:
    """How many seasons from one to the other, both included: 20262027 to 20282029 is 3."""
    return last // 10000 - first // 10000 + 1


def real(entry: dict, season: int) -> Contract | None:
    """His contract in `season`, or None when what we know of has ended."""
    left, ext = seasons_between(season, entry["through"]), entry.get("extension")
    if left > 0:
        return Contract(entry["dollars"], left, "entry" if entry.get("entry_level") else "real",
                        ext and (ext["dollars"], seasons_between(entry["through"], ext["through"]) - 1))
    if ext and seasons_between(season, ext["through"]) > 0:
        return Contract(ext["dollars"], seasons_between(season, ext["through"]), "real")
    return None


def entry_level_seasons(facts: dict, season: int) -> int:
    """Seasons left on his entry-level contract, 0 if it's over. It runs from his first season in the
    NHL or AHL: three when signed at 21 or younger, two at 22 or 23, one at 24 (his age on
    September 15). A season as a teenager with fewer than 10 NHL games doesn't count, and a college
    player who turns pro in the spring signs that year, so his first season does."""
    year, month, day = map(int, facts["birth_date"].split("-"))
    games, college = collections.defaultdict(int), set()
    for s in facts["seasons"]:
        first = s["season"] // 10000
        if s["league"] in ("NHL", "AHL"):
            games[first] += (s.get("gp") or 0) if s["league"] == "NHL" else 0
        elif s["league"] == "NCAA":
            college.add(first)
    now = season // 10000
    for first in sorted(games):
        signed = first + (first in college)
        age = signed - year - ((month, day) > (9, 15))
        if age < 20 and games[first] < 10 and first < now:
            continue
        length = 3 if age <= 21 else 2 if age <= 23 else 1 if age == 24 else 0
        return max(0, first + length - now)
    return 0


def nearest(p, known: list) -> list[Contract]:
    """The contracts of the known players most like him; a point of overall counts as a year."""
    order = sorted(known, key=lambda k: (abs(k[0].level - p.level) + abs(k[0].age - p.age),
                                         k[0].facts["nhl_id"]))
    return [c for _, c in order[:NEAREST]]


def worked_out(p, known: list) -> Contract:
    like = nearest(p, known)
    return Contract(int(statistics.median(c.dollars for c in like)),
                    like[p.facts["nhl_id"] % len(like)].seasons, "worked out")


def fit(club: list[Contract]):
    """Moves the worked-out contracts together until the club is between the floor and the cap."""
    total = sum(c.dollars for c in club)
    above = sum(c.dollars - MINIMUM for c in club if c.kind == "worked out")
    if above and not FLOOR <= total <= CAP:
        k = max(0, 1 + (min(max(total, FLOOR), CAP) - total) / above)
        for c in club:
            if c.kind == "worked out":
                c.dollars = int(MINIMUM + (c.dollars - MINIMUM) * k)


def sign(clubs: dict, data: dict, season: int, report: list[str]) -> dict[int, Contract]:
    """nhl_id -> contract for every player of `clubs` (club -> its rated players)."""
    entries = {e["nhl_id"]: e for e in data["contracts"]}
    players = [p for ps in clubs.values() for p in ps]
    out, ended = {}, []
    for p in players:
        entry = entries.get(p.facts["nhl_id"])
        if entry:
            c = real(entry, season)
            if c:
                out[p.facts["nhl_id"]] = c
            else:
                ended.append(entry["name"])
    known = [(p, out[p.facts["nhl_id"]]) for p in players if p.facts["nhl_id"] in out
             and out[p.facts["nhl_id"]].kind == "real"]
    for p in players:
        if p.facts["nhl_id"] not in out:
            left = entry_level_seasons(p.facts, season)
            out[p.facts["nhl_id"]] = (Contract(ENTRY_LEVEL, left, "entry") if left
                                      else worked_out(p, known))
    miss = statistics.mean(abs(worked_out(p, [k for k in known if k[0] is not p]).dollars - c.dollars)
                           for p, c in known)
    kinds = collections.Counter(c.kind for c in out.values())
    report.append(f"contracts: {kinds['real']} real, {kinds['entry']} entry-level, "
                  f"{kinds['worked out']} worked out (the same way, the real ones "
                  f"come out {miss / 1e6:.1f} million off on average)" +
                  (f"; ended, look them up again: {', '.join(ended)}" if ended else ""))
    for name, ps in clubs.items():
        club = [out[p.facts["nhl_id"]] for p in ps]
        before = sum(c.dollars for c in club)
        fit(club)
        for c in club:
            c.dollars = c.dollars // STEP * STEP
        after = sum(c.dollars for c in club)
        if not FLOOR <= before <= CAP:
            report.append(f"payroll: {name} from {before / 1e6:.1f} to {after / 1e6:.1f} million")
    return out
