#!/usr/bin/env python3
"""Shows and checks the rosters in a ROSTER save (ours or the game's).

    show.py SAVE                 check every NHL team, then list the free agents' count
    show.py SAVE PIT [EDM ...]   also print those teams with their lines (game abbreviations)

The checks: every NHL roster row is a player whose bio says that team; nobody is on two NHL
teams; each team dresses 12 forwards, 6 defence and 2 goalies, fills every line, power play,
penalty kill and overtime slot exactly once, and has one captain and two alternates; no free
agent is on an NHL team.
"""
from __future__ import annotations

import collections
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from gamesave import GameSave  # noqa: E402
from tdb import Database  # noqa: E402

POS = ["C", "LW", "RW", "D", "G"]
SLOTS = ([f"l{i}{s}" for i in range(1, 5) for s in ("c", "lw", "rw")]
         + [f"l{i}{s}" for i in range(1, 4) for s in ("ld", "rd")] + ["g1", "g2"]
         + [f"pp{u}{s}" for u in (1, 2) for s in ("c", "lw", "rw", "ld", "rd")]
         + [f"pp4_{u}{s}" for u in (1, 2) for s in ("c", "lw", "ld", "rd")]
         + [f"pk4_{u}{s}" for u in (1, 2) for s in ("c", "lw", "ld", "rd")]
         + [f"pk3_{u}{s}" for u in (1, 2) for s in ("c", "ld", "rd")]
         + [f"ot_{u}{s}" for u in (1, 2, 3) for s in ("c", "lw", "ld", "rd")]
         + [f"s{i}" for i in range(1, 6)] + ["x1", "x2"])


def load(path: Path) -> Database:
    meta = Path(__file__).resolve().parents[2] / "out" / "roster-build" / "nhlng-meta.xml"
    if not meta.exists():
        raise SystemExit("run build.py once first (it saves the game's meta file to out/roster-build)")
    return Database(GameSave.load(path).database(), meta)


def main(argv) -> int:
    if len(argv) < 2:
        print(__doc__)
        return 2
    db = load(Path(argv[1]))
    bio, ros, pl, fa, teams = (db[n] for n in ("exhibitionplayerbiotable", "exhibitionrostertable",
                                               "exhibitionplayers", "exhibitionfreeagents",
                                               "exhibitionteams"))
    sk = {db["exhibitionskaterai"].get(r, "game_id"): r for r in range(db["exhibitionskaterai"].count)}
    gk = {db["exhibitiongoalieai"].get(r, "game_id"): r for r in range(db["exhibitiongoalieai"].count)}
    gid_of = {pl.get(r, "index"): pl.get(r, "playerid") for r in range(pl.count)}
    brow = {bio.get(r, "game_id"): r for r in range(bio.count)}
    rows = collections.defaultdict(list)
    for r in range(ros.count):
        if ros.get(r, "team") < 30:
            rows[ros.get(r, "team")].append(ros.row(r))
    problems = []
    seen = {}
    for t in range(30):
        name = teams.get(t, "abbrname")
        dressed = collections.Counter()
        fill = collections.Counter()
        letters = collections.Counter()
        for row in rows[t]:
            gid = gid_of.get(row["playerindex"])
            b = brow.get(gid)
            if b is None:
                problems.append(f"{name}: a row points at no player")
                continue
            if bio.get(b, "team") != t + 1:
                problems.append(f"{name}: {bio.get(b, 'lastname')}'s bio says team {bio.get(b, 'team') - 1}")
            if gid in seen:
                problems.append(f"{bio.get(b, 'lastname')} is on {seen[gid]} and {name}")
            seen[gid] = name
            pos = bio.get(b, "position")
            if row["rosterstatus"]:
                dressed["G" if pos == 4 else "D" if pos == 3 else "F"] += 1
            for s in SLOTS:
                fill[s] += row.get(s, 0)
            letters[row["captain"]] += 1
        if (dressed["F"], dressed["D"], dressed["G"]) != (12, 6, 2):
            problems.append(f"{name}: dresses {dressed['F']} F, {dressed['D']} D, {dressed['G']} G")
        bad = [s for s in SLOTS if fill[s] != 1]
        if bad:
            problems.append(f"{name}: slots filled other than once: {' '.join(bad)}")
        if letters[1] != 1 or letters[2] != 2:
            problems.append(f"{name}: {letters[1]} captain(s), {letters[2]} alternate(s)")
    on_team = set(seen)
    for r in range(fa.count):
        gid = gid_of.get(fa.get(r, "playerindex"))
        if gid in on_team:
            problems.append(f"free agent {bio.get(brow[gid], 'lastname')} is on {seen[gid]}")
    print(f"30 teams, {sum(len(v) for v in rows.values())} players, {fa.count} free agents")
    print("\n".join(problems) if problems else "all checks pass")

    wanted = {a.upper() for a in argv[2:]}
    for t in range(30):
        if teams.get(t, "abbrname").upper() not in wanted:
            continue
        print(f"\n== {teams.get(t, 'fullname')} ({len(rows[t])})")
        for row in sorted(rows[t], key=lambda x: (-x["rosterstatus"], x["key"])):
            gid = gid_of[row["playerindex"]]
            b = brow[gid]
            pos = bio.get(b, "position")
            if pos == 4:
                ovr = db["exhibitiongoalieai"].get(gk[gid], "c_overall") + 36
            else:
                ovr = db["exhibitionskaterai"].get(sk[gid], "c_overall") + 36
            flags = [s for s in SLOTS if row.get(s)]
            letter = {1: "C", 2: "A"}.get(row["captain"], " ")
            name = f"{bio.get(b, 'firstname')} {bio.get(b, 'lastname')}"
            print(f"  #{row['jersey']:<2d} {POS[pos]:2s} {letter} {name:26s} {ovr:2d} "
                  f"{'dressed' if row['rosterstatus'] else 'spare  '} {' '.join(flags)}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
