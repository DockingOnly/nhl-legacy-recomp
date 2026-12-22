#!/usr/bin/env python3
"""Builds the 2026-27 rosters into a ROSTER save, on the player's PC, from their own copy of the
game and our facts file (rosters/2026-27/facts.json). Nothing of EA's leaves the PC: the save is
the game's own database with our facts and ratings written into it (POST-1.0-PLAN.md, rule 2).

    python scripts/roster/build.py                     # into the per-user saves (the game reads it)
    python scripts/roster/build.py --saves out/roster-saves --mods out/roster-mods   # copies (tests)
    python scripts/roster/build.py --dry-run           # report only, write nothing

Options: --game (the extracted game, default game/extracted), --mods (the mods folder, default
beside the game folder, where the game looks), --facts, --name (the save's name in the game's
lists, and the mod's), --year-shift (see below), --report FILE, --ids FILE and --fresh-ids (see
below).

Beside the save it writes <saves>/rosters/<save>.ids.json: each NHL API id with the player's
game_id (the game's own id for him, under "row") and, where the game already had him, his EA id.
Later imports (faces, updates) use it.

A rebuild keeps ids, as Hockey Ultimate Team cards point at players by game_id. The newest
ids.json made with the same --name (or --ids FILE) gives each new player his last game_id back,
while it's still free for him. Players who have left the facts stay in the file under
"retired_ids", and their ids go to someone else only when no other is left, so one who comes back
gets his own again. --fresh-ids ignores earlier builds.

In the mods folder it writes the mod <name> (mods/NHL 2026-27): the game's own language files
with the renamed clubs' names (TEAM_TEXTS). The roster save names a club for some screens, the
language files for the rest (Team Rosters' label, scores). Playing the game's 2015 rosters, turn
the mod off with a # before its line in mods/load-order.txt.

What it does:
- Players already in the game's database (same birth date and last name) keep their row, face,
  name call and photo; everyone gets our facts and our ratings (ratings.py).
- New players take over the rows of players who are no longer in the NHL and belong to no other
  roster (2015's veterans and unsigned players), with a generic face, no name call and no photo.
- The 30 NHL teams and the two All-Star teams are rebuilt in the same 722 rows: 22 or 23 players a
  team, 20 dressed (12 forwards, 6 defence, 2 goalies), lines, power play, penalty kill, overtime
  and shootout by our ratings. The letters are the clubs' own (rosters/2026-27/letters.json, as
  public as the rosters; the NHL's API doesn't have them), one C and two A's a club as the game's
  data always has: a club without a captain gives the C to its alternate with the most NHL games,
  one that rotates more than two alternates keeps the two with the most, and a lettered player
  the club has no room for is replaced by the most NHL games among its best ten (as are all the
  letters without the file). The All-Star teams are the best 20 of each conference.
- Seattle and Vegas have no team in the 30-team game (M9 adds them): their players are free
  agents, as are the players a team has no room for. Utah takes Arizona's slot under its own
  name (decision 3, 2026-12-20: team names ship, logos are only ever built on the player's PC),
  with Arizona's logo, jerseys, arena and name call until M10.
- A player who moved from a junior, European or AHL roster to the NHL leaves a gap there; a
  2015 player no longer in use fills it, so no team is short.
- The game's calendar is still 2015-16 (M8 moves it), so every date (birth, draft, debut,
  contract) is moved back --year-shift years (default 11: 2026 -> 2015). Ages, contracts and the
  draft then work as they should in the game; birth years show 11 years early until M8.
- Contracts are a placeholder (by rating and age, scaled to the game's 2015 cap) until the
  contracts decision (plan, decision 2).
"""
from __future__ import annotations

import argparse
import collections
import hashlib
import json
import mmap
import os
import sys
import unicodedata
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(HERE))
from ratings import Player, rate_facts  # noqa: E402
from rostersave import write_roster_save, roster_database  # noqa: E402
from loc import LanguageFile  # noqa: E402
from tdb import Database  # noqa: E402

TITLE_FOLDER = "454109EC"
CONTENT_TYPE = "00000001"
GAME_SEASON_START = 2015  # the game's own calendar: the 2015-16 season
CAP_2015 = 71_400_000     # the game's salary cap for 2015-16; teams are kept under PAYROLL_MAX
PAYROLL_MAX = 69_000_000
MIN_SALARY = 575_000

# NHL API team -> the game's team row (exhibitionteams). Atlanta's row is Winnipeg's.
NHL_TO_ROW = {"ANA": 0, "WPG": 1, "BOS": 2, "BUF": 3, "CGY": 4, "CAR": 5, "CHI": 6, "COL": 7,
              "CBJ": 8, "DAL": 9, "DET": 10, "EDM": 11, "FLA": 12, "LAK": 13, "MIN": 14,
              "MTL": 15, "NSH": 16, "NJD": 17, "NYI": 18, "NYR": 19, "OTT": 20, "PHI": 21,
              "UTA": 22, "PIT": 23, "STL": 24, "SJS": 25, "TBL": 26, "TOR": 27, "VAN": 28,
              "WSH": 29}
DRAFT_TEAM_ROW = dict(NHL_TO_ROW, ATL=1, PHX=22, ARI=22, LA=13, NJ=17, SJ=25, TB=26)
# Team names that changed since 2015, as text (decision 3). The art key (artabbr) stays, so the
# club keeps its old logo and jerseys until M10's logo tool builds new ones on the player's PC.
# No (R) mark: the game's own names carry one, but we don't claim a registration we can't check.
TEAM_NAMES = {22: {"shortname": "Utah", "fullname": "Utah Mammoth", "abbrname": "UTA"}}
# The same clubs in the language files: the string ids that name them, and the text swaps, in
# order, for every language (Russian spells the city; lng_lg is the game's upper-case one). Logo
# names (Logo46 "Arizona Coyotes", Logo64 "Arizona Vintage") stay: they name the art, still
# Arizona's until M10.
TEAM_TEXTS = [
    (["NHLCityName_22", "NHLCityName_PHX", "CITYLINE1_22", "TEAMLINE1_PHX",
      "NHLTeamName_22", "NHLTeamName_PHX", "NICKLINE2_22", "NICKLINE2_PHX",
      "TEAMLINE2_PHX", "TEAMLINE2_ARZ", "TXT_NICKNAME_PHX", "TXT_NICKNAME_ALT_PHX",
      "NHLTeamName_Abbr3_22", "NHLTeamName_Abbr3_PHX", "X_XLA_TEAM_PHX"],
     [("Arizona Coyotes®", "Utah Mammoth"), ("PHOENIX COYOTES®", "UTAH MAMMOTH"),
      ("Arizona", "Utah"), ("Аризона", "Юта"), ("PHOENIX", "UTAH"),
      ("Coyotes®", "Mammoth"), ("COYOTES®", "MAMMOTH"), ("'Yotes", "Mammoth"),
      ("Yotes", "Mammoth"), ("Coyotes", "Mammoth"), ("ARZ", "UTA"), ("PHX", "UTA")]),
]
EAST = {"BOS", "BUF", "DET", "FLA", "MTL", "OTT", "TBL", "TOR", "CAR", "CBJ", "NJD", "NYI", "NYR",
        "PHI", "PIT", "WSH"}
NHL_ROWS = range(30)
ALL_STAR_ROWS = (30, 31)  # RED (East), BLU (West)
BLOCK_ROWS = 722          # the NHL and All-Star teams' rows at the top of exhibitionrostertable
ALL_STAR_SIZE = 20
# exhibitionteams.league of rosters kept as they are: national teams, the Winter Classic
# throwback teams, EASHL.
KEPT_LEAGUES = {8, 14, 15}

POS_CODE = {"C": 0, "L": 1, "R": 2, "D": 3, "G": 4}
# The game's place codes (bio state / intlcountry): Canada and its provinces, the USA and its
# states (with DC), then countries; 127 = unknown.
CAN_PROV = ["AB", "BC", "MB", "NB", "NL", "NT", "NS", "NU", "ON", "PE", "QC", "SK", "YT"]
US_STATES = ["AL", "AK", "AZ", "AR", "CA", "CO", "CT", "DE", "DC", "FL", "GA", "HI", "ID", "IL",
             "IN", "IA", "KS", "KY", "LA", "ME", "MD", "MA", "MI", "MN", "MS", "MO", "MT", "NE",
             "NV", "NH", "NJ", "NM", "NY", "NC", "ND", "OH", "OK", "OR", "PA", "RI", "SC", "SD",
             "TN", "TX", "UT", "VT", "VA", "WA", "WV", "WI", "WY"]
COUNTRY = {"CAN": 0, "USA": 14, "DNK": 66, "FIN": 67, "NOR": 68, "SWE": 69, "BLR": 70, "EST": 71,
           "KAZ": 72, "LVA": 74, "LTU": 75, "RUS": 76, "UKR": 77, "AUT": 78, "HRV": 81, "CZE": 82,
           "GBR": 83, "FRA": 84, "DEU": 85, "HUN": 86, "ITA": 87, "NLD": 89, "POL": 91, "ROU": 92,
           "SVK": 95, "SVN": 96, "CHE": 97, "JPN": 109}
UNKNOWN_PLACE = 127


# --- the game's files ------------------------------------------------------------------------------

def eb_names(path: Path) -> list[str]:
    """The full names of the files in an EB archive."""
    with open(path, "rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        count = int.from_bytes(m[4:8], "big")
        names_at, name_len, folder_len = int.from_bytes(m[12:16], "big"), m[20], m[21]
        folders_at = (names_at + count * name_len + 15) & ~15
        folders = [bytes(m[folders_at + i * folder_len:folders_at + (i + 1) * folder_len])
                   .split(b"\0")[0].decode("latin1") for i in range(int.from_bytes(m[22:24], "big"))]
        names = []
        for k in range(count):
            at = names_at + k * name_len
            folder = folders[int.from_bytes(m[at:at + 2], "big")]
            name = bytes(m[at + 2:at + name_len]).split(b"\0")[0].decode("latin1")
            names.append(f"{folder}/{name}" if folder else name)
        return names


def eb_file(path: Path, wanted: str) -> bytes:
    """One file out of an EB archive (the game folder's .big), by its full name."""
    with open(path, "rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as m:
        if m[:2] != b"EB":
            raise SystemExit(f"{path}: not an EB archive")
        count, shift = int.from_bytes(m[4:8], "big"), m[10]
        names_at, name_len, folder_len = int.from_bytes(m[12:16], "big"), m[20], m[21]
        folder_count = int.from_bytes(m[22:24], "big")
        folders_at = (names_at + count * name_len + 15) & ~15
        folders = [bytes(m[folders_at + i * folder_len:folders_at + (i + 1) * folder_len])
                   .split(b"\0")[0].decode("latin1") for i in range(folder_count)]
        for k in range(count):
            at = names_at + k * name_len
            folder = folders[int.from_bytes(m[at:at + 2], "big")]
            name = bytes(m[at + 2:at + name_len]).split(b"\0")[0].decode("latin1")
            if (f"{folder}/{name}" if folder else name).lower() == wanted.lower():
                e = 0x30 + 16 * k
                off = int.from_bytes(m[e:e + 4], "big") << shift
                return bytes(m[off:off + int.from_bytes(m[e + 8:e + 12], "big")])
    raise SystemExit(f"{wanted} is not in {path}")


def load_game_db(game: Path) -> Database:
    big = game / "cacheboot.big"
    db = Database(eb_file(big, "db/nhlng.db"))
    meta = eb_file(big, "db/nhlng-meta.xml")
    tmp = REPO / "out" / "roster-build" / "nhlng-meta.xml"
    tmp.parent.mkdir(parents=True, exist_ok=True)
    tmp.write_bytes(meta)
    db.apply_meta(tmp)
    return db


# --- helpers --------------------------------------------------------------------------------------

def fold(text: str) -> str:
    return "".join(c for c in unicodedata.normalize("NFKD", text) if not unicodedata.combining(c))


def name_key(text: str) -> str:
    return fold(text).lower().replace("-", " ").replace(".", "").replace("'", "").strip()


def stable_pick(seq, key: str):
    """The same choice every build for the same player."""
    h = int.from_bytes(hashlib.sha1(key.encode()).digest()[:4], "big")
    return seq[h % len(seq)]


def pick_number(wanted, taken: set, key: str) -> int:
    """A player's own number when his team has it free, else a free one (the same every build).
    Numbers on a team are unique, as on the disc; 0 and 99 aren't worn in the NHL."""
    if wanted and 1 <= wanted <= 98 and wanted not in taken:
        return wanted
    free = [n for n in range(2, 99) if n not in taken]
    return stable_pick(free, key) if free else (wanted or 0)


class Builder:
    def __init__(self, db: Database, facts: dict, year_shift: int, report: list[str],
                 letters: dict | None = None):
        self.db, self.facts, self.shift, self.report = db, facts, year_shift, report
        self.letters = (letters or {}).get("teams", {})  # club -> {"captain", "alternates"}
        self.letters_filled = 0  # lettered players a club had no room for
        self.letters_used: set[str] = set()
        self.season = facts["season"]
        self.bio = db["exhibitionplayerbiotable"]
        self.sk = db["exhibitionskaterai"]
        self.gk = db["exhibitiongoalieai"]
        self.ros = db["exhibitionrostertable"]
        self.pl = db["exhibitionplayers"]
        self.fa = db["exhibitionfreeagents"]
        self.teams = db["exhibitionteams"]
        b = self.bio
        self.bio_row = {b.get(r, "game_id"): r for r in range(b.count)}
        self.sk_row = {self.sk.get(r, "game_id"): r for r in range(self.sk.count)}
        self.gk_row = {self.gk.get(r, "game_id"): r for r in range(self.gk.count)}
        self.index_of = {}
        for r in range(self.pl.count):
            if self.pl.get(r, "table") == 0:
                self.index_of[self.pl.get(r, "playerid")] = self.pl.get(r, "index")
        self.id_of_index = {v: k for k, v in self.index_of.items()}
        self.members = collections.defaultdict(set)  # game_id -> team rows
        for r in range(self.ros.count):
            gid = self.id_of_index.get(self.ros.get(r, "playerindex"))
            if gid is not None:
                self.members[gid].add(self.ros.get(r, "team"))
        self.league_of = {r: self.teams.get(r, "league") for r in range(self.teams.count)}
        chars = set()
        for r in range(b.count):
            for f in ("firstname", "lastname", "birthplace"):
                chars.update(b.get(r, f))
        self.charset = chars
        self.generic_heads = collections.defaultdict(list)
        for r in range(b.count):
            if b.get(r, "headid") >= 60000:
                self.generic_heads[b.get(r, "skincolor")].append(b.get(r, "headid"))
        for k in self.generic_heads:
            self.generic_heads[k] = sorted(set(self.generic_heads[k]))

    def text(self, s: str, limit: int) -> str:
        out = "".join(c if c in self.charset else fold(c) for c in s)
        out = "".join(c for c in out if c in self.charset or c == " ")
        while len(out.encode("utf-8")) > limit:
            out = out[:-1]
        return out

    # --- who is who ---------------------------------------------------------------------------

    def match(self, players: list[Player]) -> dict[int, int]:
        """nhl_id -> game_id for players already in the game's database."""
        by_date = collections.defaultdict(list)
        b = self.bio
        for r in range(b.count):
            if not b.get(r, "active"):
                continue
            by_date[(b.get(r, "year") + 1900, b.get(r, "month") + 1, b.get(r, "day") + 1)].append(r)
        found, used = {}, set()
        for p in players:
            f = p.facts
            if not f.get("birth_date"):
                continue
            y, m, d = map(int, f["birth_date"].split("-"))
            goalie = p.group == "G"
            hits = [r for r in by_date.get((y, m, d), [])
                    if name_key(b.get(r, "lastname")) == name_key(f["last"])
                    and (b.get(r, "position") == 4) == goalie]
            if len(hits) > 1:
                hits = [r for r in hits if name_key(b.get(r, "firstname"))[:1] == name_key(f["first"])[:1]] or hits
            gid = b.get(hits[0], "game_id") if hits else None
            if gid is not None and gid not in used and gid in self.index_of:
                found[f["nhl_id"]] = gid
                used.add(gid)
        return found

    def donors(self, matched: set[int], goalie: bool) -> list[int]:
        """Rows new players can take: not matched, not on any roster we don't rebuild."""
        rebuilt = set(NHL_ROWS) | set(ALL_STAR_ROWS)
        out = []
        for gid, r in self.bio_row.items():
            b = self.bio
            if gid in matched or not b.get(r, "active") or gid not in self.index_of:
                continue
            if (gid in self.gk_row) != goalie or (not goalie and gid not in self.sk_row):
                continue
            if not self.members.get(gid, set()) <= rebuilt:
                continue
            out.append(gid)
        # The oldest first: 2015's veterans before anyone who might still be playing somewhere.
        out.sort(key=lambda g: (self.bio.get(self.bio_row[g], "year"), g))
        return out

    # --- writing a player -----------------------------------------------------------------------

    def write_player(self, p: Player, gid: int, new: bool, team_row: int | None):
        f, b, r = p.facts, self.bio, self.bio_row[gid]
        s = self.shift
        b.set(r, "firstname", self.text(f["first"], 24))
        b.set(r, "lastname", self.text(f["last"], 24))
        number = getattr(p, "jersey", None) or pick_number(f.get("number"), set(), str(f["nhl_id"]))
        b.set(r, "jersey", number)
        b.set(r, "position", POS_CODE.get(f.get("position") or "C", 0))
        b.set(r, "handedness", 1 if f.get("shoots") == "R" else 0)
        b.set(r, "height", max(0, min(31, (f.get("height_in") or 72) - 54)))
        b.set(r, "weight", max(0, min(255, (f.get("weight_lb") or 195) - 120)))
        y, m, d = map(int, f["birth_date"].split("-"))
        b.set(r, "year", y - 1900 - s)
        b.set(r, "month", m - 1)
        b.set(r, "day", d - 1)
        country = f.get("birth_country") or ""
        intl = COUNTRY.get(country, UNKNOWN_PLACE)
        region = f.get("birth_region") or ""
        if country == "CAN" and region in CAN_PROV:
            state = 1 + CAN_PROV.index(region)
        elif country == "USA" and region in US_STATES:
            state = 15 + US_STATES.index(region)
        else:
            state = intl
        b.set(r, "intlcountry", intl)
        b.set(r, "state", state)
        b.set(r, "birthplace", self.text(f.get("birth_city") or "", 39))
        team = 0 if team_row is None else team_row + 1
        b.set(r, "team", team)
        b.set(r, "proteam", team)
        b.set(r, "active", 1)
        b.set(r, "isdraftable", 0)
        draft = f.get("draft") or {}
        if draft.get("year"):
            b.set(r, "draftyear", draft["year"] - 1900 - s)
            b.set(r, "draftround", min(15, draft.get("round") or 0))
            b.set(r, "draftposition", min(511, draft.get("overallPick") or 0))
            row = DRAFT_TEAM_ROW.get(draft.get("teamAbbrev") or "")
            b.set(r, "draftteam", 0 if row is None else row + 1)
        else:
            b.set(r, "draftyear", 255)
            b.set(r, "draftround", 0)
            b.set(r, "draftposition", 0)
            b.set(r, "draftteam", 0)
        # Games: the NHL's regular seasons before this one.
        by_season = collections.Counter()
        pro = 0
        for x in f.get("seasons", []):
            if x["league"] == "NHL":
                by_season[x["season"]] += x.get("gp") or 0
            if x["league"] in ("NHL", "AHL", "KHL", "SHL", "Liiga", "NL", "DEL"):
                pro += x.get("gp") or 0
        last = self.season - 10001
        b.set(r, "nhlgamesplayedlastseason", min(127, by_season[last]))
        b.set(r, "nhlgamesplayedtwoseasonsago", min(127, by_season[last - 10001]))
        b.set(r, "nhlgamesplayedthreeseasonsago", min(127, by_season[last - 20002]))
        career = f.get("nhl_career_gp") or 0
        b.set(r, "nhlgamesplayedcareer", min(4095, career))
        b.set(r, "progamesplayedcareer", min(4095, max(career, pro)))
        b.set(r, "nhlgamesmissedinjurylastseason", 0)
        b.set(r, "rookie", 1 if career < 25 and p.age < 26 else 0)
        for k in ("rookieahl", "rookiechl", "juniorleague", "juniorteam", "retainedsalarytrades",
                  "extensionlength", "extensiondollars", "extensionis2way"):
            b.set(r, k, 0)
        first = f.get("nhl_first_season")
        debut = (first % 10000 if first else self.season % 10000) - 1900 - s
        b.set(r, "yearprodebut", debut)
        b.set(r, "yearfirstsigned", debut)
        b.set(r, "yearwaivereligible", debut + 3)
        self.contract(p, r, team_row)
        if new:
            heads = self.generic_heads.get(b.get(r, "skincolor")) or self.generic_heads[1]
            b.set(r, "headid", stable_pick(heads, str(f["nhl_id"])))
            b.set(r, "artid", 0)
            b.set(r, "audioid", 0)
            b.set(r, "hasportrait", 0)
        self.write_ratings(p, gid)

    def contract(self, p: Player, r: int, team_row: int | None):
        b = self.bio
        if team_row is None:
            for k in ("contractdollars", "contractlength", "contractstatus", "contractismultiyear",
                      "contractis2way", "contractneedsentrylevel"):
                b.set(r, k, 0)
            b.set(r, "yearufa", GAME_SEASON_START - 1900)
            return
        x = max(0.0, (p.level - 70) / 25)
        dollars = MIN_SALARY + 9_000_000 * x ** 2.6  # a placeholder (decision 2), 2015's cap
        years = 2 if p.age < 23 else 3 if p.age < 26 else 4 if p.age < 31 else 2 if p.age < 34 else 1
        b.set(r, "contractdollars", min(8191, int(dollars / 5000)))
        b.set(r, "contractlength", years)
        b.set(r, "contractstatus", 1)
        b.set(r, "contractismultiyear", 1 if years > 1 else 0)
        b.set(r, "contractis2way", 1 if p.level < 74 and p.age < 25 else 0)
        b.set(r, "contractneedsentrylevel", 0)
        b.set(r, "yearufa", GAME_SEASON_START + years - 1900)

    def fit_payrolls(self):
        """Scales each team's placeholder contracts down to fit under the game's 2015 cap."""
        b = self.bio
        by_team = collections.defaultdict(list)
        for r in range(b.count):
            if 1 <= b.get(r, "team") <= 30 and b.get(r, "contractstatus"):
                by_team[b.get(r, "team")].append(r)
        for t, rows in by_team.items():
            total = sum(b.get(r, "contractdollars") * 5000 for r in rows)
            if total <= PAYROLL_MAX:
                continue
            k = (PAYROLL_MAX - MIN_SALARY * len(rows)) / max(1, total - MIN_SALARY * len(rows))
            for r in rows:
                d = b.get(r, "contractdollars") * 5000
                b.set(r, "contractdollars", int((MIN_SALARY + (d - MIN_SALARY) * k) / 5000))

    def write_ratings(self, p: Player, gid: int):
        t, row = (self.gk, self.gk_row[gid]) if p.group == "G" else (self.sk, self.sk_row[gid])
        for k, v in p.attrs.items():
            if k in t.fields:  # 6-bit ratings are stored less 36 (36-99); the rest as they are
                f = t.fields[k]
                t.set(row, k, v - 36 if f.bits == 6 and k != "c_potential" else v)
        for k, v in p.ai.items():
            if k in t.fields:
                t.set(row, k, v)
        if p.new_row:  # the row's old owner's traits aren't this player's
            for k in (f"trait{i}" for i in range(32)):
                if k in t.fields:
                    t.set(row, k, 0)

    # --- rosters -------------------------------------------------------------------------------

    def club_letters(self, ps: list[Player]) -> dict[int, int]:
        """One C (1) and two A's (2), by id(player): the club's own (letters.json), filled by the
        most NHL games among its best ten where the club has no list or no room for a player."""
        gp = lambda p: p.facts.get("nhl_career_gp") or 0
        clubs = {p.facts.get("team") for p in ps}
        club = clubs.pop() if len(clubs) == 1 else None  # not the All-Stars
        real = self.letters.get(club)
        if real:
            self.letters_used.add(club)
        here = {p.facts["nhl_id"]: p for p in ps}
        c, alts = None, []
        if real:
            c = here.get(real["captain"][0]) if real.get("captain") else None
            alts = sorted((here[i] for i, _ in real["alternates"] if i in here), key=gp, reverse=True)
            if c is None and alts:
                c = alts.pop(0)  # the game gives every club a captain
            wanted = (1 if real.get("captain") else 0) + len(real["alternates"])
            self.letters_filled += max(0, min(wanted, 3) - (c is not None) - min(len(alts), 2))
        for q in sorted(sorted(ps, key=lambda p: -p.level)[:10], key=lambda p: -gp(p)):
            if c is None:
                c = q
            elif len(alts) < 2 and q is not c and q not in alts:
                alts.append(q)
        out = {id(c): 1} if c else {}
        for q in alts[:2]:
            out[id(q)] = 2
        return out

    def roster_rows(self, team_row: int, ps: list[Player], gid_of: dict[int, int]) -> list[dict]:
        """The rows of one team: 20 dressed with their lines, the rest spares."""
        F = sorted((p for p in ps if p.group == "F"), key=lambda p: -p.level)
        D = sorted((p for p in ps if p.group == "D"), key=lambda p: -p.level)
        G = sorted((p for p in ps if p.group == "G"), key=lambda p: -p.level)
        dressed_f, dressed_d, dressed_g = F[:12], D[:6], G[:2]
        flags = collections.defaultdict(set)

        # Forward lines: the best centre left, then the best left and right wings left.
        pool = list(dressed_f)

        # Off position costs a little (a winger at centre more), so a much better player still
        # moves up: the best player for each slot, line by line.
        cost = {"c": {"C": 0, "L": 6, "R": 6}, "lw": {"L": 0, "R": 3, "C": 4},
                "rw": {"R": 0, "L": 3, "C": 4}}

        def take(slot):
            if not pool:
                return None
            q = max(pool, key=lambda q: q.level - cost[slot].get(q.facts.get("position"), 6))
            pool.remove(q)
            return q
        lines = []
        for i in range(1, 5):
            c, lw, rw = take("c"), take("lw"), take("rw")
            lines.append((c, lw, rw))
            for q, slot in ((c, "c"), (lw, "lw"), (rw, "rw")):
                if q:
                    flags[id(q)].add(f"l{i}{slot}")
        dpool = list(dressed_d)
        pairs = []
        for i in range(1, 4):
            ld = next((q for q in dpool if q.facts.get("shoots") != "R"), dpool[0] if dpool else None)
            if ld:
                dpool.remove(ld)
            rd = next((q for q in dpool if q.facts.get("shoots") == "R"), dpool[0] if dpool else None)
            if rd:
                dpool.remove(rd)
            pairs.append((ld, rd))
            for q, slot in ((ld, "ld"), (rd, "rd")):
                if q:
                    flags[id(q)].add(f"l{i}{slot}")
        for i, g in enumerate(dressed_g, 1):
            flags[id(g)].add(f"g{i}")

        def by(key, seq):
            return sorted((q for q in seq if q), key=key, reverse=True)
        off = lambda q: q.ppg
        dfn = lambda q: q.level - (q.off_rank - 0.5) * 24  # defence first: the PK isn't the PP
        # Power play: the two best offensive forward trios and D pairs.
        fw_off = by(off, dressed_f)
        d_off = by(off, dressed_d)
        for unit, fw, ds in ((1, fw_off[:3], d_off[:2]), (2, fw_off[3:6], d_off[2:4])):
            cs = sorted(fw, key=lambda q: q.facts.get("position") != "C")
            for q, slot in zip(cs, ("c", "lw", "rw")):
                flags[id(q)].add(f"pp{unit}{slot}")
            for q, slot in zip(ds, ("ld", "rd")):
                flags[id(q)].add(f"pp{unit}{slot}")
            for q, slot in zip(cs[:2], ("c", "lw")):
                flags[id(q)].add(f"pp4_{unit}{slot}")
            for q, slot in zip(ds, ("ld", "rd")):
                flags[id(q)].add(f"pp4_{unit}{slot}")
        # Penalty kill: the best defensive forwards and D.
        fw_def = by(dfn, dressed_f)
        d_def = by(dfn, dressed_d)
        for unit, fw, ds in ((1, fw_def[:2], d_def[:2]), (2, fw_def[2:4], d_def[2:4])):
            cs = sorted(fw, key=lambda q: q.facts.get("position") != "C")
            for q, slot in zip(cs, ("c", "lw")):
                flags[id(q)].add(f"pk4_{unit}{slot}")
            if cs:
                flags[id(cs[0])].add(f"pk3_{unit}c")
            for q, slot in zip(ds, ("ld", "rd")):
                flags[id(q)].add(f"pk4_{unit}{slot}")
                flags[id(q)].add(f"pk3_{unit}{slot}")
        # Overtime 3-on-3 units: a centre, a wing, a D pair.
        for i in range(3):
            c, lw, rw = lines[i]
            ld, rd = pairs[i]
            wing = max((q for q in (lw, rw) if q), key=lambda q: q.level, default=None)
            for q, slot in ((c, "c"), (wing, "lw"), (ld, "ld"), (rd, "rd")):
                if q:
                    flags[id(q)].add(f"ot_{i + 1}{slot}")
        for i, q in enumerate(by(off, dressed_f + dressed_d)[:5], 1):
            flags[id(q)].add(f"s{i}")
        for i, q in enumerate(fw_off[:2], 1):
            flags[id(q)].add(f"x{i}")
        captain = self.club_letters(ps)

        numbers, taken = {}, set()
        for p in sorted(ps, key=lambda p: -p.level):  # the better player keeps his number
            n = pick_number(p.facts.get("number"), taken, f"{p.facts['nhl_id']}/{team_row}")
            numbers[id(p)] = n
            taken.add(n)
            if team_row in NHL_ROWS:
                p.jersey = n  # his club number, for the bio too

        dressed = set(map(id, dressed_f + dressed_d + dressed_g))
        order = sorted(ps, key=lambda p: (id(p) not in dressed, -p.level))
        rows = []
        for p in order:
            gid = gid_of[p.facts["nhl_id"]]
            rows.append({"team": team_row, "playerindex": self.index_of[gid],
                         "jersey": numbers[id(p)], "playerstyle": p.style,
                         "rosterstatus": 1 if id(p) in dressed else 0,
                         "captain": captain.get(id(p), 0), "flags": flags[id(p)]})
        return rows

    def write_block(self, team_rows: dict[int, list[dict]]):
        """Rewrites the NHL and All-Star block (keys in team·40 order)."""
        bits = [f.name for f in self.ros.fields.values() if f.bits == 1 and f.name != "rosterstatus"]
        r = 0
        for team in sorted(team_rows):
            for slot, row in enumerate(team_rows[team]):
                if r >= BLOCK_ROWS:
                    raise RuntimeError("more NHL and All-Star players than the block holds")
                self.ros.set_raw_row(r, bytes(self.ros.record_size))
                self.ros.set(r, "key", team * 40 + slot)
                for k in ("team", "playerindex", "jersey", "playerstyle", "rosterstatus", "captain"):
                    self.ros.set(r, k, row[k])
                for k in bits:
                    if k in row["flags"]:
                        self.ros.set(r, k, 1)
                r += 1
        if r != BLOCK_ROWS:
            raise RuntimeError(f"the block has {BLOCK_ROWS} rows, {r} were written")


def team_sizes(counts: dict[int, int], total: int) -> dict[int, int]:
    """Spreads `total` rows over the teams: 22 each, then 23 for the teams with the most players."""
    sizes = {t: 22 for t in counts}
    extra = total - 22 * len(counts)
    for t in sorted(counts, key=lambda t: -counts[t])[:max(0, extra)]:
        sizes[t] = 23
    return sizes


def choose(ps: list[Player], size: int) -> tuple[list[Player], list[Player]]:
    """A team's roster of `size`: at least 2 goalies, 7 defence and 13 forwards when it has them."""
    by_level = sorted(ps, key=lambda p: -p.level)
    G = [p for p in by_level if p.group == "G"]
    D = [p for p in by_level if p.group == "D"]
    F = [p for p in by_level if p.group == "F"]
    keep = G[:2] + D[:7] + F[:13]
    rest = [p for p in by_level if p not in keep and p.group != "G"] + G[2:]
    while len(keep) < size and rest:
        keep.append(rest.pop(0))
    while len(keep) > size:  # too few rows: drop the weakest spare skater
        spare = min((p for p in keep if p.group != "G"), key=lambda p: p.level)
        keep.remove(spare)
        rest.insert(0, spare)
    return keep, rest


def assign_rows(players: list[Player], matched: dict[int, int], pools: dict[bool, list[int]],
                previous: dict[int, int], report: list[str]) -> dict[int, int]:
    """nhl_id -> game_id for everyone there's a row for: the matched keep theirs, and new players
    take rows out of `pools`, their last build's (`previous`) where they can."""
    gid_of = dict(matched)
    new = [p for p in players if p.facts["nhl_id"] not in matched]
    # All the ids to be kept come out first, before anyone else draws one.
    for p in new:
        gid, pool = previous.get(p.facts["nhl_id"]), pools[p.group == "G"]
        if gid in pool:
            pool.remove(gid)
            gid_of[p.facts["nhl_id"]] = gid
            p.new_row = True
    kept = sum(p.new_row for p in new)
    lost = sum(p.facts["nhl_id"] in previous and not p.new_row for p in new)
    # Ids of players who have left, the longest gone first: used only when no other is left.
    here = {p.facts["nhl_id"] for p in players}
    held = dict.fromkeys(gid for nhl_id, gid in previous.items() if nhl_id not in here)
    for p in new:
        if p.new_row:
            continue
        pool = pools[p.group == "G"]
        if not pool:
            report.append(f"NO ROOM for {p.facts['first']} {p.facts['last']} ({p.facts['team']}): "
                          f"no free {'goalie' if p.group == 'G' else 'skater'} row")
            continue
        gid = next((g for g in pool if g not in held), None)
        if gid is None:
            gid = next(g for g in held if g in pool)
        pool.remove(gid)
        gid_of[p.facts["nhl_id"]] = gid
        p.new_row = True
    report.append(f"game_ids of new players: {kept} kept from the last build, "
                  f"{len(new) - kept - lost} new, {lost} couldn't keep theirs")
    return gid_of


def build(db: Database, facts: dict, year_shift: int, letters: dict | None = None,
          previous: dict[int, int] | None = None) -> tuple[Database, list[str], list[dict]]:
    """`previous` is the last build's nhl_id -> game_id, retired players' too."""
    report: list[str] = []
    bd = Builder(db, facts, year_shift, report, letters)
    players = rate_facts(facts)
    for p in players:
        p.new_row = False
    matched = bd.match(players)
    report.append(f"{len(players)} players: {len(matched)} already in the game, "
                  f"{len(players) - len(matched)} new")

    # Rows for the new players.
    pools = {True: bd.donors(set(matched.values()), True), False: bd.donors(set(matched.values()), False)}
    gid_of = assign_rows(players, matched, pools, previous or {}, report)
    players = [p for p in players if p.facts["nhl_id"] in gid_of]

    # Teams.
    by_team = collections.defaultdict(list)
    free = []
    for p in players:
        row = NHL_TO_ROW.get(p.facts["team"])
        (by_team[row].append(p) if row is not None else free.append(p))
    sizes = team_sizes({t: len(by_team[t]) for t in NHL_ROWS}, BLOCK_ROWS - ALL_STAR_SIZE * 2)
    team_rows, team_of = {}, {}
    for t in NHL_ROWS:
        keep, rest = choose(by_team[t], sizes[t])
        free.extend(rest)
        for p in keep:
            team_of[p.facts["nhl_id"]] = t
        team_rows[t] = bd.roster_rows(t, keep, gid_of)
    for t, east in zip(ALL_STAR_ROWS, (True, False)):
        conf = [p for p in players if p.facts["nhl_id"] in team_of
                and (p.facts["team"] in EAST) == east]
        conf.sort(key=lambda p: -p.level)
        stars = ([p for p in conf if p.group == "F"][:12] + [p for p in conf if p.group == "D"][:6]
                 + [p for p in conf if p.group == "G"][:2])
        team_rows[t] = bd.roster_rows(t, stars, gid_of)
    report.append(f"letters: {len(bd.letters_used)} clubs' own" + (
        f", {bd.letters_filled} lettered players without a place filled by NHL games"
        if bd.letters_filled else "") if bd.letters else "letters: by NHL games (no letters file)")

    # Bio and ratings for everyone.
    for p in players:
        bd.write_player(p, gid_of[p.facts["nhl_id"]], p.new_row, team_of.get(p.facts["nhl_id"]))
    bd.write_block(team_rows)
    for row, names in TEAM_NAMES.items():
        for field, name in names.items():
            bd.teams.set(row, field, name)
    bd.fit_payrolls()

    # Gaps on other rosters: players who moved to the NHL (or are free agents now) leave a
    # junior, European or AHL roster; a 2015 player not in use takes the place.
    in_use = set(gid_of.values())
    spare = {True: [g for g in pools[True]], False: [g for g in pools[False]]}
    filled = moved_left = 0
    taken = collections.defaultdict(set)
    for r in range(BLOCK_ROWS, bd.ros.count):
        taken[bd.ros.get(r, "team")].add(bd.ros.get(r, "jersey"))
    for r in range(BLOCK_ROWS, bd.ros.count):
        t = bd.ros.get(r, "team")
        gid = bd.id_of_index.get(bd.ros.get(r, "playerindex"))
        if gid not in in_use or bd.league_of.get(t) in KEPT_LEAGUES:
            continue
        goalie = gid in bd.gk_row
        if spare[goalie]:
            new = spare[goalie].pop(0)
            bd.ros.set(r, "playerindex", bd.index_of[new])
            taken[t].discard(bd.ros.get(r, "jersey"))
            n = pick_number(bd.bio.get(bd.bio_row[new], "jersey"), taken[t], f"{new}/{t}")
            taken[t].add(n)
            bd.ros.set(r, "jersey", n)
            bd.bio.set(bd.bio_row[new], "team", t + 1)
            bd.bio.set(bd.bio_row[new], "proteam", 0)
            filled += 1
        else:
            moved_left += 1
    report.append(f"other rosters: {filled} places left by players now in the NHL refilled"
                  + (f", {moved_left} left as they were (no spare players)" if moved_left else ""))

    # Free agents: the players without an NHL team, then the 2015 players nobody uses any more.
    leftover = spare[True] + spare[False]
    for gid in leftover:
        r = bd.bio_row[gid]
        bd.bio.set(r, "team", 0)
        bd.bio.set(r, "proteam", 0)
        bd.bio.set(r, "contractstatus", 0)
    old_fa = [bd.id_of_index.get(bd.fa.get(r, "playerindex")) for r in range(bd.fa.count)]
    fa_ids = [gid_of[p.facts["nhl_id"]] for p in free]
    fa_ids += [g for g in old_fa if g is not None and g not in in_use and g not in fa_ids]
    fa_ids += [g for g in leftover if g not in fa_ids]
    fa_idx = sorted({bd.index_of[g] for g in fa_ids})
    if len(fa_idx) > bd.fa.capacity:
        fa_idx = fa_idx[:bd.fa.capacity]
    bd.fa.set_count(len(fa_idx))  # a ROSTER save's table can be shorter or longer than the disc's
    for r, idx in enumerate(fa_idx):
        bd.fa.set(r, "playerindex", idx)
    report.append(f"free agents: {len(fa_idx)}, of them {len(free)} current players without an NHL "
                  f"team (Seattle, Vegas, and those a team had no room for)")

    for t in NHL_ROWS:
        rows = team_rows[t]
        report.append(f"{bd.teams.get(t, 'abbrname'):4s} {len(rows)} players")
    # Stable ids (POST-1.0-PLAN.md, "Ready for the importers"): each NHL player's game_id (as
    # "row"), and his EA id where the game already had him. Later imports find players by these.
    ids = [{"nhl_id": p.facts["nhl_id"], "row": gid_of[p.facts["nhl_id"]],
            "ea_id": matched.get(p.facts["nhl_id"]), "team": p.facts["team"]}
           for p in sorted(players, key=lambda p: p.facts["nhl_id"])]
    return db, report, ids


def team_texts(game: Path) -> dict[str, bytes]:
    """The game's language files with TEAM_TEXTS applied: {name in cacheboot.big: new file}."""
    big = game / "cacheboot.big"
    out = {}
    for name in eb_names(big):
        if not (name.lower().startswith("fe/loc/") and name.lower().endswith(".db")):
            continue
        lf = LanguageFile(eb_file(big, name))
        for ids, swaps in TEAM_TEXTS:
            for sid in ids:
                text = lf.get(sid)
                if text is None:
                    continue
                for old, new in swaps:
                    text = text.replace(old, new)
                lf.set(sid, text)
        out[name] = lf.to_bytes()
    if not out:
        raise SystemExit(f"no language files (fe/loc/*.db) in {big}")
    return out


def write_mod(mods: Path, name: str, files: dict[str, bytes]) -> Path:
    """A mod folder of cacheboot.big entries; the game adds it to load-order.txt when it starts."""
    mod = mods / name
    for entry, data in files.items():
        path = mod / "cacheboot.big" / Path(entry)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    return mod


def default_content_dir(saves: Path) -> Path:
    profiles = sorted(p for p in saves.iterdir() if p.is_dir() and (p / TITLE_FOLDER).is_dir())
    if not profiles:
        raise SystemExit(f"no profile with NHL Legacy saves under {saves}: start the game once first")
    return profiles[0] / TITLE_FOLDER / CONTENT_TYPE


def read_ids(path: Path) -> tuple[str, list[dict]]:
    """An ids.json's save name and its players, the retired ones first (the longest gone first)."""
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    entries = data.get("retired_ids", []) + data["players"]
    if not all(type(e["nhl_id"]) is int and type(e["row"]) is int for e in entries):
        raise ValueError("an id that isn't a number")
    return data["name"], entries


def previous_ids(saves: Path, name: str, wanted: Path | None) -> tuple[list[dict], list[str]]:
    """The last build's ids, from `wanted` or the newest ids.json of the same name, and what to
    report about it. A file that can't be read is passed over."""
    files = [wanted] if wanted else sorted((saves / "rosters").glob("ROSTER *.ids.json"),
                                           key=lambda p: p.name, reverse=True)
    report = []
    for path in files:
        try:
            made_as, entries = read_ids(path)
        except (OSError, ValueError, KeyError, TypeError, AttributeError) as e:
            report.append(f"previous ids: can't read {path.name} ({type(e).__name__}), left out")
            continue
        if wanted or made_as == name:
            return entries, report + [f"previous ids: {path.name}"]
    return [], report + ["previous ids: none, new players get fresh game_ids"]


def retired_ids(before: list[dict], ids: list[dict]) -> list[dict]:
    """The earlier entries to carry on: players not in this build whose id nobody has taken."""
    players, rows = {i["nhl_id"] for i in ids}, {i["row"] for i in ids}
    return list({e["nhl_id"]: e for e in before
                 if e["nhl_id"] not in players and e["row"] not in rows}.values())


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--game", type=Path, default=REPO / "game" / "extracted")
    ap.add_argument("--facts", type=Path, default=REPO / "rosters" / "2026-27" / "facts.json")
    ap.add_argument("--letters", type=Path,
                    help="the clubs' captains and alternates (default: letters.json beside --facts)")
    ap.add_argument("--saves", type=Path, default=Path(os.environ.get("APPDATA", "")) / "NHLLegacyRecomp")
    ap.add_argument("--mods", type=Path, help="the mods folder (default: mods beside the game folder)")
    ap.add_argument("--name", default="NHL 2026-27")
    ap.add_argument("--year-shift", type=int, default=11)
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--report", type=Path)
    earlier = ap.add_mutually_exclusive_group()
    earlier.add_argument("--ids", type=Path, help="keep the game_ids in this ids.json (default: "
                         "the newest of the same --name)")
    earlier.add_argument("--fresh-ids", action="store_true", help="ignore earlier builds' ids")
    args = ap.parse_args()

    facts = json.loads(args.facts.read_text(encoding="utf-8"))
    letters_file = args.letters or args.facts.with_name("letters.json")
    letters = json.loads(letters_file.read_text(encoding="utf-8")) if letters_file.exists() else None
    db = load_game_db(args.game)
    before, about_ids = (([], []) if args.fresh_ids
                         else previous_ids(args.saves, args.name, args.ids))
    db, report, ids = build(db, facts, args.year_shift, letters,
                            {e["nhl_id"]: e["row"] for e in before})
    report = about_ids + report
    roster_database(db)  # checks every table still fits the save
    texts = team_texts(args.game)
    report.append(f"team names: {len(texts)} language files")
    for line in report:
        print(line)
    if args.report:
        args.report.write_text("\n".join(report) + "\n", encoding="utf-8")
    if args.dry_run:
        return 0
    folder = write_roster_save(default_content_dir(args.saves), db, args.name)
    # The ids sit beside the saves, not in them (the game only reads its own files there).
    id_file = args.saves / "rosters" / f"{folder.name}.ids.json"
    id_file.parent.mkdir(parents=True, exist_ok=True)
    head = json.dumps({"name": args.name, "season": facts["season"],
                       "facts_fetched": facts.get("fetched")})[:-1]
    rows = ",\n  ".join(json.dumps(i) for i in ids)  # one player a line
    retired = ",\n  ".join(json.dumps(i) for i in retired_ids(before, ids))
    tail = f', "retired_ids": [\n  {retired}\n]' if retired else ""
    id_file.write_text(f'{head}, "players": [\n  {rows}\n]{tail}}}\n', encoding="utf-8")
    mod = write_mod(args.mods or args.game.resolve().parent / "mods", args.name, texts)
    print(f"wrote {folder}")
    print(f"wrote {id_file}")
    print(f"wrote {mod} ({len(texts)} language files)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
