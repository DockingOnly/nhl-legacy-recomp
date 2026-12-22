"""Makes tests/hut/golden: sessions for the C++ codec's tests, from made-up requests.

    python tests/hut/make_golden.py            write the golden files
    python tests/hut/make_golden.py --check    fail if they differ from what the server makes now

Each session is built as a player's game would send it (a login, then HUT's opening: the member
lists come from the tour's request dumps, the values are made up: no EA content, no real player,
no card or player names), scrubbed of the identity (server/scrub.py), and replayed through
`nhl_server.py --replay` for the replies. Per session two files:

    NAME.jsonl   every request and reply, in the --record format
    NAME.dump    "== seq N" and the text tdf.dump prints for that packet's body

hut-match also has hut-match.deck.json, the made-up deck and opponent its server started with
(deck.json's format, scripts/roster/hut-deck.py): a replay without it answers differently.

tests/hut/main.cpp --golden reads both: it decodes every packet, encodes it again byte for byte,
and compares its Dump with the .dump file. When the server's replies change (a handler gets new
members), run this again and look at the diff before committing.
"""

from __future__ import annotations

import argparse
import asyncio
import json
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "server"))

import clock  # noqa: E402
import hut  # noqa: E402
import nhl_server  # noqa: E402
import scrub  # noqa: E402
from blaze import tdf  # noqa: E402
from blaze.tdf import INT, STRING, STRUCT, Field, blob, i, lst, mp, s, struct, union  # noqa: E402

GOLDEN = Path(__file__).parent / "golden"
CLOCK = 1767225600
REQUEST = 0

# The made-up player the "game" logs in as. scrub.py turns it into the fixed test identity.
RAW_XUID, RAW_GAMERTAG = 0x0009000012345678, "MadeUpPlayer"
USER_ID = 1000001  # the server's id for the player; every HUT request carries it as UID


def sort_fields(fields: list[Field]) -> list[Field]:
    """Members in tag order, as the game writes them (the C++ encoder does the same)."""
    out = []
    for f in sorted(fields, key=lambda f: f.tag.ljust(4)):
        if f.type == STRUCT and not isinstance(f.value, tuple) and f.value is not None:
            f = Field(f.tag, f.type, sort_fields(f.value), f.extra)
        elif f.type == tdf.LIST and f.extra == STRUCT and f.tag not in tdf.UNION_LISTS:
            f = Field(f.tag, f.type, [sort_fields(v) for v in f.value], f.extra)
        elif f.type == tdf.UNION and f.value is not None:
            f = Field(f.tag, f.type, sort_fields([f.value])[0], f.extra)
        out.append(f)
    return out


class Game:
    """Builds a session's requests: connections, and the requests on them in order."""

    def __init__(self) -> None:
        self.lines: list[dict] = []
        self.ids: dict[int, int] = {}

    def request(self, conn: int, port: int, component: int, command: int,
                fields: list[Field] | None = None) -> None:
        self.ids[conn] = self.ids.get(conn, 0) + 1
        body = tdf.encode(sort_fields(fields or []))
        frame = tdf.encode_packet(component, command, body, type=REQUEST, id=self.ids[conn])
        self.lines.append({"seq": len(self.lines) + 1, "conn": conn, "port": port, "dir": "in",
                           "hex": frame.hex()})

    # --- the login, on two connections: the redirector, then Blaze ---------------------------

    def login(self) -> None:
        self.request(1, 42124, 0x5, 0x1, [
            s("BSDK", "3.19.09.0"), s("BTIM", "Oct 1 2015 00:00:00"), s("CLNT", "NHL16"),
            i("CLTP", 0), i("CPLT", 1), s("CSKU", "73051"), s("CVER", "1.00"),
            s("DSDK", "false"), s("ENV", "prod"),
            union("FPID", 1, struct("VALU", [s("GTAG", RAW_GAMERTAG), i("XUID", RAW_XUID)])),
            i("LOC", 1701730906), s("NAME", "nhl-2016-xbl2"), s("PLAT", "Xenon"),
            s("PROF", "xbox360Secure_v3")])
        c, p = 2, 10041
        self.request(c, p, 0x9, 0x7, [
            struct("CDAT", [i("IITO", 0), i("LANG", 1701729619), s("SVCN", "nhl-2016-xbl2"),
                            i("TYPE", 0)]),
            struct("CINF", [s("BSDK", "3.19.09.0"), s("BTIM", "Oct 1 2015 00:00:00"),
                            s("CLNT", "NHL16"), i("CPFT", 0), s("CSKU", "73051"), s("CVER", "1.00"),
                            s("DSDK", "false"), s("ENV", "prod"), s("HWID", ""), i("LOC", 1701730906),
                            s("MAC", "")]),
            struct("FCCR", [s("CFID", "BlazeSDK")])])
        self.request(c, p, 0x9, 0x2)
        for name in ("OSDK_CORE", "OSDK_CLIENT", "OSDK_NUCLEUS", "OSDK_WEBOFFER",
                     "OSDK_XMS_ABUSE_REPORTING", "OSDK_SOCIAL_NETWORKS", "OSDK_TOLLBOOTH",
                     "NHL_CUSTOM", "OSDK_CUSTOM_DATA", "OSDK_TICKER", "OSDK_ABUSE_REPORTING",
                     "OSDK_SPONSORED_EVENT", "OSDK_ARENA", "OSDK_ROSTER"):
            self.request(c, p, 0x9, 0x1, [s("CFID", name)])
        self.request(c, p, 0x7802, 0x14, [
            union("ADDR", 0, struct("VALU", [blob("XDDR", bytes(range(8, 40))),
                                             i("XUID", RAW_XUID)])),
            struct("NQOS", [i("DBPS", 0), i("NATT", 2), i("UBPS", 0)])])
        self.request(c, p, 0x1, 0xAA, [s("GTAG", RAW_GAMERTAG), s("PASS", ""), i("XUID", RAW_XUID)])
        self.request(c, p, 0x9, 0x8)
        self.request(c, p, 0x9, 0x5, [s("CMAC", ""), s("SNAM", "nhl-2016-xbl2")])
        self.request(c, p, 0x9, 0xA, [s("KEY", "FirstTimeFlag"), i("UID", USER_ID)])
        self.request(c, p, 0x7802, 0x8, [i("HWFG", 0)])
        self.request(c, p, 0x1, 0x1E)
        self.request(c, p, 0x15, 0xA, [i("UPDT", 1)])
        self.request(c, p, 0xF, 0x2, [
            i("FLAG", 0), i("MGID", 0), i("PIDX", 0), i("PSIZ", 50), i("SMSK", 0), i("SORT", 0),
            Field("SRCE", tdf.OBJECT_ID, (30722, 1, USER_ID)), i("STAT", 0),
            Field("TARG", tdf.OBJECT_ID, (30722, 1, USER_ID)), i("TYPE", 0)])
        self.request(c, p, 0xA, 0x1)
        self.request(c, p, 0x19, 0x6, [
            lst("ALST", STRUCT, [[i("BOID", 0), i("FLGS", 0),
                                  struct("LID", [s("LNM", name), i("TYPE", 1)]),
                                  i("LMS", 0), i("PRID", 0)] for name in ("friendList", "recentPlayers", "blockList")]),
            i("MXRC", 100), i("OFRC", 0)])
        self.request(c, p, 0x8C9, 0x1)
        self.request(c, p, 0x8C9, 0x2)
        self.request(c, p, 0x9, 0xC)
        self.request(c, p, 0x7, 0xF)
        self.request(c, p, 0x7, 0x3)
        self.request(c, p, 0x8DC, 0x3)
        self.request(c, p, 0x8CB, 0x70, [i("DOLO", 0), i("LOC", 1701730906), i("USRF", 0)])

    # --- the HUT hub: the main menu's messages, then the opening requests ------------------------

    def hut_opening(self) -> None:
        c, p = 2, 10041
        self.request(c, p, 0x8CA, 0x1, [i("EXCL", 0), s("LCAL", "en"), s("MODE", "MAINMENU"),
                                        s("TITL", "NHL"), s("TOKN", "")])
        self.request(c, p, 0x8CA, 0x2)
        self.request(c, p, 0x8CA, 0x1, [i("EXCL", 0), s("LCAL", "en"), s("MODE", "HUT_GAMEHUB"),
                                        s("TITL", "NHL"), s("TOKN", "")])
        self.request(c, p, 0x864, 0x65, [i("CLNT", 0), i("CP", 0), i("LANG", 0),
                                         s("PERS", RAW_GAMERTAG), i("PUR", 0), i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x2C5, [i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x68, [i("CLNT", 0), i("TUID", USER_ID), i("UID", USER_ID)])
        self.deck_info()
        self.request(c, p, 0x864, 0x191, [i("CLNT", 0), i("DCID", 0), i("ENT", 0), i("FVTM", 0),
                                          i("PROM", 0), i("PTYP", 90001), i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x67, [i("CLNT", 0), struct("INFO", [
            i("FORM", 0), s("LINE", ",$0" * 18), s("LOGU", ""), s("NAME", "My Team"), i("PLYQ", 0),
            i("PLYW", 0), i("PWON", 0), s("QTAC", ",0" * 5), i("SPBT", 0), i("STKT", 0), s("TMAB", "MYT"),
            s("TOUR", ",0" * 3), i("TPPL", 0), s("TROP", ",0" * 100), i("TWON", 0)]), i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x6A, [i("CLNT", 0), i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x3EA, [i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x198, [i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x322, [
            i("AHSD", 0), i("BASE", 0), i("COLL", 0), i("COUN", 0), i("CTCY", 0), i("CTYP", 0),
            i("FORM", 0), i("LEAG", 0), i("LEV", 0), i("NAT", 0), i("NUMR", 100), i("POS", 0),
            i("STAT", 0), i("STRT", 0), i("TEAM", 0), i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x2C4, [
            i("CHEM", 0), i("COPY", 0), i("FORM", 0), Field("LINE", tdf.LIST, [-1] * 59, INT),
            i("MNGR", -1), s("NAME", "Squad 1"), Field("PLRS", tdf.LIST, [-1] * 20, INT),
            i("PTNT", 0), i("RDEF", 0), i("RGK", 0), i("ROFF", 0), i("RTNG", 0), i("SLRY", 0),
            i("SQID", 0), i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x2C5, [i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x2C7, [i("TUID", USER_ID), i("UID", USER_ID)])
        self.deck_info()
        self.request(c, p, 0x864, 0x6A, [i("CLNT", 0), i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x2C7, [i("TUID", USER_ID), i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x394, [i("NUMT", 10), i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x2BE, [
            i("CAT", 0), i("CTYP", 0), i("FORM", 0), i("IRET", 0), i("LEAG", 0), i("LEV", 0),
            i("MACR", 0), i("MAXB", 0), i("MICR", 0), i("MINB", 0), i("MYTR", 0), i("NAT", 0),
            i("NOAC", 0), i("NUMR", 25), i("PLRT", 0), i("POS", 0), i("RTNG", 0), i("STRT", 0),
            i("STYL", 0), i("TEAM", 0), i("UID", USER_ID), i("ZONE", 0)])
        self.deck_info()
        self.request(c, p, 0x864, 0x324, [i("NUM", 25), i("SRT", 0), i("ST", 0), i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x3EA, [i("UID", USER_ID)])

    # --- a match against the CPU: Advance, SELECT TEAMS, kickoff, the end, back to the menu ---------

    def match(self) -> None:
        c, p = 2, 10041
        dressed = list(range(1, 21))
        self.request(c, p, 0x864, 0x2C9, [i("CLNT", 0), i("MAXN", 3), s("NAME", ""), i("TOR", 80),
                                          i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x2C3, [i("SQID", 101), i("UID", 1000002)])
        self.request(c, p, 0x8D6, 0x3, [i("IDEN", USER_ID)])
        self.request(c, p, 0x864, 0x3E8, [i("CLNT", 0), i("GMID", 1), i("ONL", 0), i("TID", 0),
                                          i("UID", USER_ID)])
        self.play_game(1, ACID=dressed)
        self.request(c, p, 0x864, 0x132, [i("CLNT", 0), i("OID", 1000002), i("RES", 1), i("SKIL", 1),
                                          i("UID", USER_ID)])
        self.play_game(2, CRED=321, PGMR=1, STGY=[0] * 60)
        self.request(c, p, 0x864, 0x3E9, [
            i("CLNT", 0), i("DISC", 0), i("ID", 1), i("OT", 0), s("OTAB", ""), i("OTID", -1),
            s("OTNM", ""), i("QTSF", 0), i("QUIT", 0), i("SCAW", 3), i("SCHO", 2),
            i("STAT", 2), i("TRID", 0), i("UID", USER_ID), i("UWNG", 1), i("UWNT", 0)])
        self.request(c, p, 0x864, 0x196, [
            # Every member is there, as 0: a server that keeps them all wipes the cards.
            lst("CARD", STRUCT, [
                sorted([i(tag, {"CID": cid, "FTNS": 50, "MORL": 1}.get(tag, 0))
                        for tag in hut.CARD_INT_TAGS] + [lst("STAT", INT, [1, 0, 0, -1, 0])],
                       key=lambda f: f.tag)
                for cid in dressed]),
            i("UID", USER_ID)])
        self.request(c, p, 0x864, 0x3EA, [i("UID", USER_ID)])
        self.deck_info()
        self.request(c, p, 0x864, 0x2C7, [i("TUID", USER_ID), i("UID", USER_ID)])

    def play_game(self, stat: int, CRED: int = 0, PGMR: int = 0, ACID=(), STGY=()) -> None:
        self.request(2, 10041, 0x864, 0x131, [
            *([lst("ACID", INT, list(ACID))] if ACID else []),  # empty lists aren't sent
            i("CLNT", 0), i("CRED", CRED), i("DISC", 0), i("OT", 0), i("PGMR", PGMR), i("QUIT", 0),
            i("SCAW", 0), i("SCHO", 0), i("STAT", stat),
            *([lst("STGY", INT, list(STGY))] if STGY else []), i("TID", 0), i("TTYP", 0),
            i("UID", USER_ID)])

    def deck_info(self) -> None:
        self.request(2, 10041, 0x864, 0x12D, [
            i("ACID", 0), i("AHSD", 0), s("PERS", ""), i("UID", USER_ID),
            struct("VER", [i("VESC", 0), i("VGEN", 0), i("VUNA", 0)])])


def card_struct(n: int) -> list[Field]:
    """A made-up CardData: numbered, with made-up ids and names, nothing from the game. Its four
    strings (STRD, 96 characters at most each) make a few hundred cards pass 64 KB."""
    return [i("CID", n), i("DBID", 900000 + n), i("POSI", n % 6), i("RTNG", 60 + n % 30),
            lst("STRD", STRING, [f"made-up card {n}".ljust(90, "a"), "b" * 90, "c" * 90,
                                 "d" * 90]),
            i("SUB", n % 6), i("TMID", n % 30), i("PTID", n % 30), i("UID", USER_ID)]


def made_up_deck() -> dict:
    """A deck.json of numbered cards: 30 for the player, 20 for the opponent with their line slots."""
    def card(n: int, position: int, team: int) -> dict:
        rating = 88 - n
        return {"DBID": 900000 + n, "SUB": position, "POSI": position, "TMID": team, "PTID": team,
                "RTNG": rating, "ATTR": [rating] * 5, "JERS": n, "STRD": [f"First{n}", f"Last{n}"],
                "USRE": 20, "FTNS": 500, "STAT": [0] * 5, "TRNG": [0] * 5}

    mine = [card(n + 1, position, 0) for n, position in enumerate(
        [position for position, count in enumerate((6, 6, 6, 4, 4, 4)) for _ in range(count)])]
    slots: list[tuple[int, list[str]]] = []
    for n in range(1, 5):
        slots += [(1, [f"l{n}lw"]), (0, [f"l{n}c"]), (2, [f"l{n}rw"])]
    for n in range(1, 4):
        slots += [(3, [f"l{n}ld"]), (4, [f"l{n}rd"])]
    slots += [(5, ["g1"]), (5, ["g2"])]
    theirs = [dict(card(n + 40, position, 1), RTNG=70, slots=lines)
              for n, (position, lines) in enumerate(slots)]
    return {"roster": "made up", "team": {"index": 0, "jerseys": [4, 5]}, "cards": mine,
            "opponent": {"name": "Test Team B", "abbr": "TTB", "jerseys": [2, 3], "cards": theirs}}


def big_session() -> list[dict]:
    """A deckInfo reply of 200 made-up cards, past the 16-bit frame length (the extended
    header), then a short notification after it. A codec and framing test only: the server
    doesn't make this reply from these requests (no catalog), so a dispatcher test skips it."""
    request = tdf.encode_packet(0x864, 0x12D, tdf.encode(sort_fields([
        i("ACID", 0), i("AHSD", 0), s("PERS", ""), i("UID", USER_ID),
        struct("VER", [i("VESC", 0), i("VGEN", 0), i("VUNA", 0)])])), type=REQUEST, id=1)
    cards = [sort_fields(card_struct(n)) for n in range(1, 201)]
    body = tdf.encode(sort_fields([
        i("UID", USER_ID), struct("GEN", [i("CRED", 1000)]), lst("UCDL", STRUCT, cards),
        struct("VER", [i("VESC", 1), i("VGEN", 1), i("VUNA", 1)])]))
    reply = tdf.encode_packet(0x864, 0x12D, body, type=nhl_server.REPLY, id=1)
    assert len(body) > 0xFFFF
    notify = tdf.encode_packet(nhl_server.USER_SESSIONS, nhl_server.USER_UPDATED,
                               tdf.encode([i("FLGS", 3), i("ID", USER_ID)]),
                               type=nhl_server.NOTIFY)
    return [{"seq": 1, "conn": 1, "port": 10041, "dir": "in", "hex": request.hex()},
            {"seq": 2, "conn": 1, "port": 10041, "dir": "out", "hex": reply.hex()},
            {"seq": 3, "conn": 1, "port": 10041, "dir": "out", "hex": notify.hex()}]


def dump_text(lines: list[dict]) -> str:
    out = []
    for line in lines:
        if "hex" not in line:
            continue
        packet, _ = tdf.decode_packet(bytes.fromhex(line["hex"]))
        out.append(f"== seq {line['seq']}\n{tdf.dump(packet.fields)}\n")
    return "".join(out)


def jsonl(lines: list[dict]) -> str:
    return "".join(json.dumps(line) + "\n" for line in lines)


def make_session(requests: list[dict], deck: dict | None = None) -> list[dict]:
    """Scrub the requests, replay them, and read back the session the server makes."""
    scrubbed, _ = scrub.scrub(requests)
    with tempfile.TemporaryDirectory() as folder:
        source, target = Path(folder) / "in.jsonl", Path(folder) / "out.jsonl"
        source.write_text(jsonl(scrubbed), encoding="utf-8", newline="\n")
        clock.set_fixed(CLOCK)
        deck_file = Path(folder) / "made-up-deck.json" if deck else None
        if deck_file:
            deck_file.write_text(json.dumps(deck), encoding="utf-8")
        asyncio.run(nhl_server.replay(source, target, "127.0.0.1", deck_file))
        return [json.loads(line) for line in target.read_text(encoding="utf-8").splitlines()]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--check", action="store_true", help="compare, don't write")
    args = parser.parse_args()

    login = Game()
    login.login()
    opening = Game()
    opening.login()
    opening.hut_opening()
    match = Game()
    match.login()
    match.hut_opening()
    match.match()
    deck = made_up_deck()
    files: dict[str, str] = {"hut-match.deck.json": json.dumps(deck, indent=1) + "\n"}
    sessions = {"login": make_session(login.lines), "hut-opening": make_session(opening.lines),
                "hut-match": make_session(match.lines, deck), "big-reply": big_session()}
    for name, lines in sessions.items():
        files[f"{name}.jsonl"] = jsonl(lines)
        files[f"{name}.dump"] = dump_text(lines)

    GOLDEN.mkdir(exist_ok=True)
    stale = 0
    for name, text in files.items():
        path = GOLDEN / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"differs: {path}")
                stale += 1
        else:
            path.write_text(text, encoding="utf-8", newline="\n")
    if args.check:
        print("golden files are current" if not stale else f"{stale} golden files differ")
        return 1 if stale else 0
    for name, lines in sessions.items():
        print(f"{name}: {len(lines)} packets")
    return 0


if __name__ == "__main__":
    sys.exit(main())
