#!/usr/bin/env python3
"""Our ratings: every attribute computed from public facts (facts.json), never from EA's numbers.

    ratings.py [FACTS]        print each team's players with their level, style and key ratings

This is M5's model, deliberately simple and readable. M8 replaces the level with the game's own
OVR formula (worth2.brk) solved from the same stats (docs/POST-1.0-PLAN.md).

1. Production: regular-season points per game in each league, scaled to NHL-equivalents (LEAGUE),
   weighted toward recent seasons (RECENCY), and pulled toward a baseline by PRIOR_GAMES of
   replacement-level play so a 10-game sample can't make a star.
2. Usage: average NHL ice time (the coaches' own rating of a player), NHL games recently played.
3. Level: a score from those two, ranked within forwards, defence and goalies; the percentile
   maps to a level of 72 (fringe: above the disc's AHL players) to 97 (best in the league).
   Goalies use save percentage (pulled toward .900 by 600 shots; other leagues' numbers less
   what today's NHL goalies did there above the NHL) and their share of starts; a goalie with
   few NHL starts is capped below the established starters.
4. Attributes: the level, tilted by what kind of player the facts say this is: offence vs.
   defence (production rank vs. level), size (weight), penalty minutes (aggression, fighting,
   discipline), faceoff percentage, age (skating), workload (endurance, durability).
"""
from __future__ import annotations

import json
import math
import statistics as st
import sys
from dataclasses import dataclass, field
from datetime import date
from pathlib import Path

# NHL-equivalent scoring of other leagues (points in one league ~ points in the NHL × factor).
LEAGUE = {
    "NHL": 1.0, "KHL": 0.74, "SHL": 0.58, "Liiga": 0.52, "NL": 0.50, "DEL": 0.48, "Czechia": 0.48,
    "Slovakia": 0.38, "AHL": 0.44, "HockeyAllsvenskan": 0.36, "VHL": 0.34, "ICEHL": 0.36,
    "NCAA": 0.38, "OHL": 0.27, "WHL": 0.27, "QMJHL": 0.24, "USHL": 0.22, "ECHL": 0.22,
    "J20 Nationell": 0.17, "MHL": 0.16, "U20 SM-sarja": 0.16, "NTDP": 0.18, "USDP": 0.18,
}
OTHER_LEAGUE = 0.15
RECENCY = [1.0, 0.85, 0.6, 0.4]  # this season, last season, two ago, three ago (per game)
NON_NHL_SHOTS = 0.5      # a goalie's shots outside the NHL count half
DEFAULT_SV_GAP = 0.020   # for leagues with too few shots to measure
# A goalie who hasn't started in the NHL can't rate as an established starter: his level is at
# most UNPROVEN_CAP, rising to no cap at PROVEN_STARTS recent (weighted) NHL starts.
UNPROVEN_CAP, PROVEN_STARTS = 76.0, 60.0
PRIOR_GAMES = 30
BASELINE_PPG = {"F": 0.22, "D": 0.12}
BASELINE_TOI = {"F": 11.0, "D": 15.0}
STYLE_NAMES = {5: "grinder", 6: "playmaker", 7: "sniper", 8: "power forward", 9: "two-way",
               10: "enforcer", 1: "defensive", 2: "offensive", 3: "enforcer D", 4: "two-way D"}

SKATER_OFFENCE = ["c_offawareness", "c_passing", "c_handeye", "c_puckcontrol", "c_deking",
                  "c_wristaccuracy", "c_wristshotpower", "c_slapaccuracy", "c_slapshotpower"]
SKATER_DEFENCE = ["c_defawareness", "c_stickchecking", "c_shotblocking"]
STYLE_TILT = {
    7: {"c_wristaccuracy": 5, "c_wristshotpower": 4, "c_slapaccuracy": 4, "c_slapshotpower": 3,
        "c_passing": -3},
    6: {"c_passing": 5, "c_offawareness": 4, "c_handeye": 3, "c_puckcontrol": 3,
        "c_wristshotpower": -2, "c_slapshotpower": -2},
    5: {"c_bodychecking": 4, "c_stickchecking": 2, "c_deking": -3, "c_handeye": -2},
    8: {"c_strength": 4, "c_bodychecking": 5, "c_puckcontrol": 1, "c_balance": 3},
    9: {"c_defawareness": 2, "c_stickchecking": 1},
    10: {"c_strength": 5, "c_bodychecking": 4, "c_deking": -5, "c_handeye": -4},
    1: {"c_defawareness": 3, "c_shotblocking": 4, "c_stickchecking": 2, "c_passing": -2,
        "c_deking": -3},
    2: {"c_passing": 4, "c_offawareness": 4, "c_slapshotpower": 3, "c_defawareness": -2},
    3: {"c_strength": 5, "c_bodychecking": 5, "c_deking": -4},
    4: {},
}
# The game works out a player's overall from his attributes (the stored c_overall isn't read), and
# its scale is steeper than the attributes': measured on our first build, game overall ~
# 98 - 1.57 x (95 - attribute base) for skaters. Attributes are set around the base that gives the
# overall we mean. M8 replaces this with the game's formula itself (worth2.brk).
SKATER_CAL = (95.0, 98.0, 1.57)


def attribute_base(level: float) -> float:
    at, game, slope = SKATER_CAL
    return at - (game - level) / slope


# Goalies, measured the same way: all 60 dressed goalies read in Team Rosters on two builds
# (2026-12-20) fit game overall ~ 1.755 x attribute level - 69.0, within about 1.5.
GOALIE_CAL = (1.755, -69.0)


def goalie_attribute_base(level: float) -> float:
    slope, offset = GOALIE_CAL
    return (level - offset) / slope


AI_BIAS = {  # (off_defbias, shoot_passbias, pass_carrybias), 0-15: our own reading of the names
    5: (7, 8, 7), 6: (11, 4, 9), 7: (12, 12, 7), 8: (10, 9, 8), 9: (9, 8, 8), 10: (6, 8, 6),
    1: (4, 7, 6), 2: (11, 9, 9), 3: (5, 7, 6), 4: (8, 8, 7),
}


def group_of(position: str) -> str:
    return "G" if position == "G" else "D" if position == "D" else "F"


def toi_minutes(v) -> float | None:
    if not v or not isinstance(v, str) or ":" not in v:
        return None
    m, s = v.split(":")[:2]
    return int(m) + int(s) / 60


def clamp(v, lo, hi):
    return max(lo, min(hi, v))


@dataclass
class Player:
    facts: dict
    group: str
    age: float
    ppg: float = 0.0          # NHL-equivalent points per game
    toi: float = 0.0          # NHL minutes per game
    nhl_gp: float = 0.0       # weighted recent NHL games
    pim_pg: float = 0.0
    goals_share: float = 0.5
    fo_pct: float | None = None
    svp: float = 0.900
    gs_share: float = 0.0
    level: float = 0.0
    off_rank: float = 0.5
    style: int = 9
    attrs: dict = field(default_factory=dict)
    ai: dict = field(default_factory=dict)


def save_pct_gaps(all_facts: list[dict]) -> dict[str, float]:
    """How much better than in the NHL today's NHL goalies stopped shots in each other league
    (shots faced by them there vs. in the NHL), for leagues with 1,000 shots or more."""
    totals: dict[str, list[float]] = {}
    for f in all_facts:
        if f.get("position") != "G":
            continue
        for s in f.get("seasons", []):
            if s.get("sa"):
                t = totals.setdefault(s["league"], [0.0, 0.0])
                t[0] += s["sa"]
                t[1] += s.get("ga") or 0
    if "NHL" not in totals:
        return {}
    nhl = 1 - totals["NHL"][1] / totals["NHL"][0]
    return {k: max(0.0, (1 - ga / sa) - nhl) for k, (sa, ga) in totals.items()
            if k != "NHL" and sa >= 1000}


def summarise(facts: dict, season: int, today: date, sv_gap: dict[str, float]) -> Player:
    group = group_of(facts.get("position") or "")
    born = date.fromisoformat(facts["birth_date"]) if facts.get("birth_date") else today
    age = (date(season // 10000, 10, 1) - born).days / 365.25
    p = Player(facts, group, age)
    weight_of = {season - 10001 * k: w for k, w in enumerate(RECENCY)}
    if group == "G":
        sa = saves = gs = 0.0
        for s in facts.get("seasons", []):
            w = weight_of.get(s["season"])
            if w is None or not s.get("sa"):
                continue
            nhl = s["league"] == "NHL"
            lw = w * (1.0 if nhl else NON_NHL_SHOTS)
            sv = 1 - (s.get("ga") or 0) / s["sa"]
            if not nhl:  # in NHL terms: less what these goalies did there above the NHL
                sv -= sv_gap.get(s["league"], DEFAULT_SV_GAP)
            sa += lw * s["sa"]
            saves += lw * s["sa"] * sv
            if nhl:
                gs += w * (s.get("gs") or s.get("gp") or 0)
        prior = 600
        p.svp = (saves + prior * 0.900) / (sa + prior)
        p.gs_share = gs / max(1.0, sum(w * 82 for w in RECENCY[:3]))
        p.nhl_gp = gs
        return p
    pts = raw_pts = gp = toi_w = toi_gp = nhl_gp = pim = goals = fo_w = fo_n = 0.0
    for s in facts.get("seasons", []):
        w = weight_of.get(s["season"])
        if w is None or not s.get("gp"):
            continue
        e = LEAGUE.get(s["league"], OTHER_LEAGUE)
        g = s["gp"]
        pts += w * (s.get("pts") or 0) * e
        raw_pts += w * (s.get("pts") or 0)
        gp += w * g
        goals += w * (s.get("g") or 0)
        pim += w * (s.get("pim") or 0) * (1.0 if s["league"] == "NHL" else 0.7)
        if s["league"] == "NHL":
            nhl_gp += w * g
            t = toi_minutes(s.get("toi"))
            if t:
                toi_w += w * g * t
                toi_gp += w * g
            if s.get("fo_pct") is not None:
                fo_w += w * g * s["fo_pct"]
                fo_n += w * g
    base = BASELINE_PPG[group]
    p.ppg = (pts + PRIOR_GAMES * base) / (gp + PRIOR_GAMES)
    p.toi = (toi_w + 20 * BASELINE_TOI[group]) / (toi_gp + 20)
    p.nhl_gp = nhl_gp
    p.pim_pg = (pim + 10 * 0.4) / (gp + 10)
    p.goals_share = (goals + 3) / (raw_pts + 6)
    p.fo_pct = fo_w / fo_n if fo_n >= 20 else None
    return p


def zscores(values):
    m = st.mean(values)
    sd = st.pstdev(values) or 1.0
    return [(v - m) / sd for v in values]


def percentiles(values):
    order = sorted(range(len(values)), key=lambda i: values[i])
    out = [0.0] * len(values)
    for rank, i in enumerate(order):
        out[i] = rank / max(1, len(values) - 1)
    return out


def rate(players: list[Player]):
    """Levels, styles and attributes for everyone, ranked within their group."""
    for group in ("F", "D", "G"):
        ps = [p for p in players if p.group == group]
        if not ps:
            continue
        if group == "G":
            z1 = zscores([p.svp for p in ps])
            z2 = zscores([p.gs_share for p in ps])
            score = [0.6 * a + 0.4 * b for a, b in zip(z1, z2)]
            for p, pct in zip(ps, percentiles(score)):
                p.level = 70 + 24 * pct ** 1.5
                cap = UNPROVEN_CAP + (94 - UNPROVEN_CAP) * min(1.0, p.nhl_gp / PROVEN_STARTS)
                p.level = min(p.level, cap)
                goalie_attrs(p)
            continue
        zp = zscores([math.log(p.ppg + 0.05) for p in ps])
        zt = zscores([p.toi for p in ps])
        ze = zscores([math.log1p(p.nhl_gp) for p in ps])
        wp, wt = (0.55, 0.35) if group == "F" else (0.35, 0.55)
        score = [wp * a + wt * b + 0.10 * c for a, b, c in zip(zp, zt, ze)]
        off = percentiles(zp)
        weights = [p.facts.get("weight_lb") or 195 for p in ps]
        zw = zscores(weights)
        zpim = zscores([p.pim_pg for p in ps])
        for p, pct, o, w, pm, t in zip(ps, percentiles(score), off, zw, zpim, zt):
            p.level = 72 + 25 * pct ** 1.85
            p.off_rank = o
            skater_attrs(p, pct, clamp(w, -2.5, 2.5), clamp(pm, -2, 3.5), clamp(t, -2.5, 2.5))


def skater_style(p: Player, o: float, w: float, pm: float) -> int:
    if p.group == "D":
        if pm > 2.5 and o < 0.4:
            return 3
        if o > 0.68:
            return 2
        if o < 0.35:
            return 1
        return 4
    if pm > 2.0 and o < 0.35:
        return 10
    if w > 0.9 and o > 0.45:
        return 8
    if o > 0.5 and p.goals_share > 0.47:
        return 7
    if o > 0.5 and p.goals_share < 0.38:
        return 6
    if o < 0.3:
        return 5
    return 9


def skater_attrs(p: Player, pct: float, w: float, pm: float, t: float):
    L, o = attribute_base(p.level), p.off_rank
    tilt_off = (o - pct) * 14
    tilt_def = -tilt_off * 0.6 if p.group == "F" else (pct - o) * 8
    age = p.age
    skate = 3 if age < 24 else 1 if age < 27 else 0 if age < 30 else -2 if age < 33 else -5
    p.style = skater_style(p, o, w, pm)
    a = {}
    for k in SKATER_OFFENCE:
        a[k] = L + tilt_off
    for k in SKATER_DEFENCE:
        a[k] = L + tilt_def
    if p.group == "D":
        a["c_slapshotpower"] += 3
        a["c_shotblocking"] += 3
        a["c_deking"] -= 4
    a["c_speed"] = L + skate - 1.5 * w
    a["c_acceleration"] = L + skate - 1.0 * w
    a["c_agility"] = L + skate - 1.5 * w
    a["c_balance"] = L - 2 + 3 * w
    a["c_endurance"] = L + 2 * t
    a["c_strength"] = L - 4 + 5 * w
    a["c_bodychecking"] = L - 6 + 4 * w + 3 * pm
    a["c_aggression"] = 66 + 8 * pm + 3 * w
    a["c_fightingskill"] = 55 + 10 * pm + 6 * w
    a["c_discipline"] = 80 - 7 * pm
    a["c_durability"] = 72 + 12 * min(1.0, p.nhl_gp / 150)
    a["c_poise"] = L - 2 + 3 * min(1.0, p.nhl_gp / 200)
    if p.facts.get("position") == "C":
        fo = p.fo_pct if p.fo_pct is not None else 0.47
        a["c_faceoffs"] = 50 + (fo - 0.40) * 220
    else:
        a["c_faceoffs"] = L - 16
    for k, v in STYLE_TILT.get(p.style, {}).items():
        a[k] = a.get(k, L) + v
    p.attrs = {k: int(round(clamp(v, 40, 99))) for k, v in a.items()}
    p.attrs["c_fighting"] = 3 if pm > 2 and w > 0.5 else 2 if pm > 1 else 1 if pm > 0 else 0
    p.attrs["c_overall"] = int(round(clamp(p.level, 40, 99)))
    p.attrs["c_potential"] = 5
    off_def, shoot_pass, pass_carry = AI_BIAS[p.style]
    p.ai = {"off_defbias": off_def, "shoot_passbias": shoot_pass, "pass_carrybias": pass_carry,
            "playerstyle": p.style, "growthage": 0, "growthmod": 16}


def goalie_attrs(p: Player):
    L = goalie_attribute_base(p.level)
    reflex = (p.svp - 0.905) * 400  # +-8 across the league
    big = 2 if (p.facts.get("height_in") or 74) >= 76 else 0
    a = {k: L + reflex for k in ("c_gsh", "c_gsl", "c_ssh", "c_ssl", "c_5hole", "c_breakaway",
                                 "c_shotrecover")}
    a["c_agility"] = L + reflex - big
    a["c_speed"] = L - 3 + reflex - big
    for k in ("c_positioning", "c_reboundcontrol", "c_vision", "c_consistency", "c_poise"):
        a[k] = L + 2 * p.gs_share - (2 if p.age < 24 else 0)
    a["c_endurance"] = 70 + 25 * p.gs_share
    a["c_durability"] = 74 + 15 * p.gs_share
    a["c_pokecheck"] = L - 10
    a["c_passing"] = L - 12
    a["c_puckplayfrequency"] = 50
    a["c_aggression"] = 60
    p.attrs = {k: int(round(clamp(v, 40, 99))) for k, v in a.items()}
    p.attrs.update({"c_overall": int(round(clamp(p.level, 40, 99))), "c_potential": 5, "c_fighting": 0,
                    "c_paddledown": 1})
    p.style = 1
    p.ai = {"playerstyle": 1, "growthage": 0, "growthmod": 16}


def rate_facts(facts: dict, today: date | None = None) -> list[Player]:
    today = today or date.today()
    gaps = save_pct_gaps(facts["players"])
    players = [summarise(f, facts["season"], today, gaps) for f in facts["players"]]
    rate(players)
    return players


def main(argv) -> int:
    path = Path(argv[1]) if len(argv) > 1 else Path(__file__).resolve().parents[2] / "rosters" / "2026-27" / "facts.json"
    facts = json.loads(path.read_text(encoding="utf-8"))
    players = rate_facts(facts)
    for team in facts["teams"]:
        ps = sorted((p for p in players if p.facts["team"] == team), key=lambda p: -p.level)
        print(f"== {team}")
        for p in ps:
            f = p.facts
            extra = (f"sv {p.svp:.3f} starts {p.gs_share:.2f}" if p.group == "G" else
                     f"ppg {p.ppg:.2f} toi {p.toi:4.1f} pim {p.pim_pg:.2f} {STYLE_NAMES[p.style]}")
            print(f"  {p.level:4.1f} {f['position']:2s} {f['first']} {f['last']:18s} {p.age:4.1f}  {extra}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
