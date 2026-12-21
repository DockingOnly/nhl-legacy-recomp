"""Self-checks for tools/hut_check.py: plain asserts, synthetic layouts only (no EA data).

    python tests/hut/test_hut_check.py      or      python tools/hut_check.py --test
"""

import json
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import hut_check as hc  # noqa: E402
from blaze import tdf  # noqa: E402
from blaze.tdf import INT, STRING, STRUCT, Field, i, lst, mp, s, struct, union  # noqa: E402


def member(tag, kind, **extra):
    return {"tag": tag, "type": kind, "flags": 12, "offset": 8, **extra}


# A made-up component: an Item (a card), a Team (with a list of Items, a nested Stats struct, a map
# and a union) and a Reply that holds a Team.
CLASSES = {
    "Blaze::Toy::Item": [member("ID", "id32?"), member("NAME", "string", max_length=5),
                         member("SIZE", "uint8?")],
    "Blaze::Toy::Stats": [member("WINS", "int32?"), member("LOSS", "int32?")],
    "Blaze::Toy::Team": [member("ITMS", "list"), member("MAPP", "map?"), member("NUMS", "list"),
                         member("STAT", "struct"), member("TAGS", "list"), member("UNIO", "union")],
    "Blaze::Toy::Reply": [member("ERR", "int32?"), member("TEAM", "struct")],
    "Blaze::Toy::Other": [member("ZZ", "blob")],
}
LISTS = {("Blaze::Toy::Team", "ITMS"): "Blaze::Toy::Item",
         ("Blaze::Toy::Team", "NUMS"): "? vtable 82334474",
         ("Blaze::Toy::Team", "TAGS"): "? vtable 8233386C"}
NESTED_PATCH = {("Toy::Reply", "TEAM"): "Toy::Team", ("Toy::Team", "STAT"): "Toy::Stats"}
UNION_PATCH = {("Toy::Team", "UNIO", 0): "Toy::Item"}
MAP_PATCH = {("Toy::Team", "MAPP"): (STRING, INT)}
COMMANDS_PATCH = {(0x77, 1): hc.Entry(0x77, 1, "play", None, "Toy::Reply", "explicit"),
                  (0x77, 2): hc.Entry(0x77, 2, "mystery", None, None, "rule"),
                  (0x77, 3): hc.Entry(0x77, 3, "quit", None, hc.VOID, "rule")}


def team(**override):
    fields = {
        "ITMS": lst("ITMS", STRUCT, [[i("ID", 1), s("NAME", "ab"), i("SIZE", 3)],
                                     [i("ID", 2), s("NAME", "cd")]]),
        "MAPP": mp("MAPP", STRING, INT, [("a", 1), ("b", 2)]),
        "NUMS": lst("NUMS", INT, [1, 2, 3]),
        "STAT": struct("STAT", [i("LOSS", 1), i("WINS", 2)]),
        "TAGS": lst("TAGS", STRING, ["x", "y"]),
        "UNIO": union("UNIO", 0, struct("VALU", [i("ID", 4)])),
    }
    fields.update(override)
    return [fields[k] for k in sorted(fields)]


def reply(team_fields):
    return [i("ERR", 0), struct("TEAM", team_fields)]


class Case:
    def __init__(self):
        self.patches = [(hc.NESTED, NESTED_PATCH), (hc.UNION_MEMBERS, UNION_PATCH),
                        (hc.MAP_TYPES, MAP_PATCH)]

    def __enter__(self):
        self.saved = [dict(target) for target, _ in self.patches]
        for target, patch in self.patches:
            target.update(patch)
        return self

    def __exit__(self, *exc):
        for (target, _), saved in zip(self.patches, self.saved):
            target.clear()
            target.update(saved)

    def check(self, fields, type_=hc.REPLY, command=1, component=0x77, body=None):
        checker = hc.Checker(hc.Layouts(CLASSES, LISTS), dict(COMMANDS_PATCH), {0x77: "toy"})
        data = tdf.encode(fields) if body is None else body
        frame = tdf.encode_packet(component, command, data, type=type_)
        packet, _ = tdf.decode_packet(frame)
        checker.check_decoded(packet, "test")
        return checker.findings


def errors(findings):
    return [f for f in findings if f.severity == hc.ERROR]


def test_good():
    with Case() as c:
        assert c.check(reply(team())) == [], c.check(reply(team()))


def test_wrong_type():
    with Case() as c:
        found = errors(c.check(reply(team(STAT=struct("STAT", [s("LOSS", "x"), i("WINS", 2)])))))
        assert len(found) == 1 and found[0].path == "TEAM.STAT.LOSS", found
        assert "wire type string" in found[0].message
        found = errors(c.check([s("ERR", "no"), struct("TEAM", team())]))
        assert found and found[0].path == "ERR"


def test_unknown_tag():
    with Case() as c:
        found = errors(c.check(reply(team(STAT=struct("STAT", [i("LOSS", 1), i("WINS", 2), i("WINZ", 3)])))))
        assert len(found) == 1 and found[0].path == "TEAM.STAT.WINZ" and "not in" in found[0].message, found


def test_unordered():
    with Case() as c:
        found = errors(c.check(reply(team(STAT=struct("STAT", [i("WINS", 2), i("LOSS", 1)])))))
        assert len(found) == 1 and "tag order" in found[0].message, found
        found = errors(c.check([struct("TEAM", team()), i("ERR", 0)]))
        assert len(found) == 1 and "tag order" in found[0].message, found
        found = errors(c.check([i("ERR", 0), i("ERR", 1)]))
        assert len(found) == 1 and "twice" in found[0].message, found


def test_list_elements():
    with Case() as c:
        found = errors(c.check(reply(team(NUMS=lst("NUMS", STRING, ["a"])))))
        assert len(found) == 1 and found[0].path == "TEAM.NUMS", found
        found = errors(c.check(reply(team(ITMS=lst("ITMS", INT, [1, 2])))))
        assert len(found) == 1 and found[0].path == "TEAM.ITMS", found
        found = errors(c.check(reply(team(ITMS=lst("ITMS", STRUCT, [[i("ID", 1)], [i("ID", 2), i("NOPE", 1)]])))))
        assert len(found) == 1 and found[0].path == "TEAM.ITMS[1].NOPE", found
        found = errors(c.check(reply(team(TAGS=lst("TAGS", INT, [1])))))
        assert len(found) == 1 and found[0].path == "TEAM.TAGS", found


def test_map_and_union():
    with Case() as c:
        found = errors(c.check(reply(team(MAPP=mp("MAPP", INT, INT, [(1, 2)])))))
        assert len(found) == 1 and found[0].path == "TEAM.MAPP", found
        found = errors(c.check(reply(team(UNIO=union("UNIO", 0, struct("VALU", [i("NOPE", 4)]))))))
        assert len(found) == 1 and found[0].path == "TEAM.UNIO<0>.NOPE", found
        assert c.check(reply(team(UNIO=union("UNIO", tdf.UNION_UNSET, None)))) == []


def test_warnings():
    with Case() as c:
        long = c.check(reply(team(ITMS=lst("ITMS", STRUCT, [[s("NAME", "abcde")]]))))
        assert [f.severity for f in long] == [hc.WARNING], long  # 5 bytes + end byte > 5
        wide = c.check(reply(team(ITMS=lst("ITMS", STRUCT, [[i("SIZE", 300)]]))))
        assert [f.severity for f in wide] == [hc.WARNING], wide
        unknown = c.check([], command=2)
        assert [f.severity for f in unknown] == [hc.WARNING], unknown
        assert c.check([], command=3) == []
        assert [f.severity for f in c.check([i("X", 1)], command=3)] == [hc.WARNING]


def test_errors_and_notifications():
    with Case() as c:
        assert c.check([], type_=hc.ERROR_REPLY) == []
        assert errors(c.check([i("ERR", 1)], type_=hc.ERROR_REPLY))
        # No notification class for this command: a warning, nothing more.
        assert [f.severity for f in c.check([], type_=hc.NOTIFY)] == [hc.WARNING]


def test_command_map():
    assert hc.cap("isSearch") == "ISSearch" and hc.cap("SquadLoad") == "SquadLoad"
    assert hc.cap("trnmntsUpcoming") == "TrnmntsUpcoming" and hc.cap("island") == "Island"
    classes = {"Blaze::CardHouse::" + n: [] for n in
               ("ISSearchRequest", "ISSearchResponse", "LogoutRequest", "NumericResponse",
                "PokeRequest", "SquadSaveResponse", "SquadRenameRequest")}
    layouts = hc.Layouts(classes)
    names = {(0x864, 0x2BE): "isSearch", (0x864, 0x66): "logout", (0x864, 1): "poke",
             (0x864, 0x2C6): "SquadRename", (0x864, 9): "unheardOf"}
    got = hc.build_commands(layouts, names)
    assert got[(0x864, 0x2BE)].reply == "CardHouse::ISSearchResponse"
    assert got[(0x864, 0x66)].reply == "CardHouse::NumericResponse"
    assert got[(0x864, 1)].reply == hc.VOID  # a request class, no reply class
    assert got[(0x864, 0x2C6)].reply == "CardHouse::SquadSaveResponse"
    assert got[(0x864, 9)].reply is None


def test_recording():
    with Case() as c, tempfile.TemporaryDirectory() as tmp:
        good = tdf.encode_packet(0x77, 1, tdf.encode(reply(team())), type=hc.REPLY, id=1)
        bad = tdf.encode_packet(0x77, 1, tdf.encode([s("ERR", "x")]), type=hc.REPLY, id=2)
        rows = [{"seq": 1, "conn": 1, "port": 10041, "dir": "in",
                 "hex": tdf.encode_packet(0x77, 1, b"", id=1).hex()},
                {"seq": 2, "conn": 1, "port": 10041, "dir": "out", "hex": good.hex()},
                {"seq": 3, "conn": 1, "port": 8008, "dir": "out", "http": "HTTP/1.1 200 OK"},
                {"seq": 4, "conn": 1, "port": 10041, "dir": "out", "hex": bad.hex()},
                {"seq": 5, "conn": 1, "port": 10041, "dir": "out", "hex": good.hex()[:-4]}]
        path = Path(tmp) / "session.jsonl"
        path.write_text("\n".join(json.dumps(r) for r in rows), encoding="utf-8")
        checker = hc.Checker(hc.Layouts(CLASSES, LISTS), dict(COMMANDS_PATCH), {0x77: "toy"})
        assert hc.check_recording(checker, path) == 3
        found = errors(checker.findings)
        assert [f.where.split()[:2] for f in found] == [["seq", "4"], ["seq", "5"]], found
        assert "wire type string" in found[0].message


TESTS = [v for k, v in sorted(globals().items()) if k.startswith("test_")]


def run() -> int:
    failed = 0
    for test in TESTS:
        try:
            test()
            print(f"ok    {test.__name__}")
        except AssertionError as error:
            failed += 1
            print(f"FAIL  {test.__name__}: {error}")
    print(f"{len(TESTS) - failed} of {len(TESTS)} passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(run())
