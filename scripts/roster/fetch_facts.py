#!/usr/bin/env python3
"""Fetches the season's NHL rosters and the facts our ratings are built from, from the NHL's
public API, into a facts file we can ship (rule 2: facts from public sources, never EA's data).

    python scripts/roster/fetch_facts.py                       # rosters/2026-27/facts.json
    python scripts/roster/fetch_facts.py --season 20262027 --out rosters/2026-27/facts.json
    python scripts/roster/fetch_facts.py --offline             # rebuild from the cache only

Reads the 32 current rosters (api-web.nhle.com/v1/roster/<TEAM>/current) and each player's page
(/v1/player/<id>/landing): name, number, position, hand, height, weight, birth date and place,
draft, and regular-season totals per league for the last few seasons. Answers are cached under
out/roster-cache/<date>/ so a rerun the same day doesn't ask again; --offline uses the newest
cache. Standard library only.

The output holds facts and nothing else: no ratings (build.py computes those from these facts),
no photos, no EA ids. Every player keeps the NHL API id as its stable id.
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
ROSTER = "https://api-web.nhle.com/v1/roster/{team}/current"
LANDING = "https://api-web.nhle.com/v1/player/{pid}/landing"
NHL_TEAMS = ["ANA", "BOS", "BUF", "CGY", "CAR", "CHI", "COL", "CBJ", "DAL", "DET", "EDM",
             "FLA", "LAK", "MIN", "MTL", "NSH", "NJD", "NYI", "NYR", "OTT", "PHI", "PIT",
             "SJS", "SEA", "STL", "TBL", "TOR", "UTA", "VAN", "VGK", "WSH", "WPG"]
# National-team and showcase events: not club seasons, so not used for ratings.
TOURNAMENTS = {"WC", "OG", "OGQ", "4 Nations", "WJC-20", "WJC-18", "WJC-A", "International",
               "International-Jr", "EHT", "Hlinka Gretzky Cup", "Spengler Cup", "Champions HL",
               "Memorial Cup", "WJAC-19", "U17-Dev", "WHC-17", "U-18", "Five Nations", "CHL-Top"}
UA = {"User-Agent": "nhl-legacy-recomp-roster-tool"}
SKATER_KEYS = {"gamesPlayed": "gp", "goals": "g", "assists": "a", "points": "pts", "pim": "pim",
               "plusMinus": "pm", "shots": "shots", "powerPlayPoints": "ppp",
               "shorthandedPoints": "shp", "faceoffWinningPctg": "fo_pct", "avgToi": "toi"}
GOALIE_KEYS = {"gamesPlayed": "gp", "gamesStarted": "gs", "wins": "w", "losses": "l",
               "otLosses": "otl", "savePctg": "sv_pct", "goalsAgainstAvg": "gaa",
               "shutouts": "so", "shotsAgainst": "sa", "goalsAgainst": "ga", "timeOnIce": "toi"}


class Fetcher:
    def __init__(self, cache: Path, offline: bool, delay: float = 0.15):
        self.cache, self.offline, self.delay = cache, offline, delay

    def get(self, url: str, name: str):
        path = self.cache / name
        if path.exists():
            return json.loads(path.read_text(encoding="utf-8"))
        if self.offline:
            raise FileNotFoundError(f"not in the cache: {name}")
        for attempt in range(4):
            try:
                with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=30) as r:
                    data = json.load(r)
                break
            except (urllib.error.URLError, TimeoutError) as e:
                if attempt == 3:
                    raise
                time.sleep(2 + 3 * attempt)
                print(f"  retry {name}: {e}", file=sys.stderr)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
        time.sleep(self.delay)
        return data


def text(v):
    return (v or {}).get("default", "") if isinstance(v, dict) else (v or "")


def seasons(landing: dict, goalie: bool, first_season: int) -> list[dict]:
    keys = GOALIE_KEYS if goalie else SKATER_KEYS
    out = []
    for s in landing.get("seasonTotals", []):
        if s.get("gameTypeId") != 2 or s.get("season", 0) < first_season:
            continue
        if s.get("leagueAbbrev", "") in TOURNAMENTS:
            continue
        row = {"season": s["season"], "league": s.get("leagueAbbrev", ""),
               "team": text(s.get("teamName")) or text(s.get("teamCommonName"))}
        for k, short in keys.items():
            if s.get(k) is not None:
                v = s[k]
                row[short] = round(v, 4) if isinstance(v, float) else v
        out.append(row)
    return out


def player_facts(p: dict, team: str, landing: dict, first_season: int) -> dict:
    goalie = p.get("positionCode") == "G"
    draft = landing.get("draftDetails") or {}
    return {
        "nhl_id": p["id"],
        "first": text(p.get("firstName")),
        "last": text(p.get("lastName")),
        "team": team,
        "number": p.get("sweaterNumber"),
        "position": p.get("positionCode"),
        "shoots": p.get("shootsCatches"),
        "height_in": p.get("heightInInches"),
        "weight_lb": p.get("weightInPounds"),
        "birth_date": p.get("birthDate"),
        "birth_city": text(p.get("birthCity")),
        "birth_region": text(p.get("birthStateProvince")),
        "birth_country": p.get("birthCountry"),
        "draft": {k: draft[k] for k in ("year", "teamAbbrev", "round", "overallPick") if k in draft} or None,
        "nhl_career_gp": ((landing.get("careerTotals") or {}).get("regularSeason") or {}).get("gamesPlayed", 0),
        "nhl_first_season": min((s["season"] for s in landing.get("seasonTotals", [])
                                 if s.get("leagueAbbrev") == "NHL" and s.get("gameTypeId") == 2), default=None),
        "seasons": seasons(landing, goalie, first_season),
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--season", type=int, default=20262027, help="the season being built")
    ap.add_argument("--out", type=Path, default=REPO / "rosters" / "2026-27" / "facts.json")
    ap.add_argument("--history", type=int, default=3, help="earlier seasons of stats to keep")
    ap.add_argument("--offline", action="store_true", help="use the newest cache, no network")
    args = ap.parse_args()

    root = REPO / "out" / "roster-cache"
    if args.offline:
        days = sorted(p for p in root.glob("*") if p.is_dir())
        if not days:
            print("no cache under out/roster-cache", file=sys.stderr)
            return 1
        cache = days[-1]
    else:
        cache = root / dt.date.today().isoformat()
    f = Fetcher(cache, args.offline)
    start = args.season // 10000 - args.history
    first_season = start * 10000 + start + 1  # 20262027 with 3 seasons back -> 20232024

    players, problems = [], []
    for team in NHL_TEAMS:
        roster = f.get(ROSTER.format(team=team), f"roster-{team}.json")
        n = 0
        for group in ("forwards", "defensemen", "goalies"):
            for p in roster.get(group, []):
                try:
                    landing = f.get(LANDING.format(pid=p["id"]), f"landing/{p['id']}.json")
                except Exception as e:  # keep going; report at the end
                    problems.append(f"{team} {p.get('id')}: {e}")
                    landing = {}
                players.append(player_facts(p, team, landing, first_season))
                n += 1
        print(f"{team}: {n} players")

    out = {
        "season": args.season,
        "source": "NHL public API (api-web.nhle.com): rosters and player pages",
        "fetched": cache.name,
        "teams": NHL_TEAMS,
        "players": players,
    }
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(out, indent=1, ensure_ascii=False) + "\n", encoding="utf-8",
                        newline="\n")
    print(f"{len(players)} players -> {args.out}")
    for line in problems:
        print("PROBLEM " + line)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
