#!/usr/bin/env python3
"""Writes ROSTER saves: the file the game loads its rosters from.

    rostersave.py check SAVE                  check a ROSTER save (ours or the game's)
    rostersave.py compare OURS GAMES          compare two ROSTER saves' databases, table by table

At boot the game loads the newest `ROSTER <UTC time>` save on top of `nhlng.db`, so a roster
update is a new save named newer than the others. Library use (build.py, and later the importers):

    db = tdb.Database.load(...)                # the game's database, edited
    write_roster_save(content_dir, db, "NHL 2026-27")

What a ROSTER save is (checked against one the game wrote, CUSTOMIZE > Save/Load/Delete > Save >
Rosters; route scripts/routes/roster-save.txt):

- `gamesave.py`'s container: name "RosterFile", version 4, one section (id 1) holding the packed
  database. The section is exactly as long as the unpacked database.
- The database is a TDB with the 39 tables of the `rosters` save group, in the order and with the
  row capacities in ROSTER_LAYOUT (the game's own; the counts are the rows in use). Rows past the
  count are filled with 0xDB. The header's size word counts the file minus the trailing marker; the
  file ends with the last table's CRC and then "DB DB DB DB".
- Beside it, `Headers/<content type>/<name>.header`: 0x148 bytes, the SDK's content header (two
  words of 1, the display name in UTF-16BE from 0x08, the file name in ASCII from 0x108, then the
  profile XUID and the title id).
- The game fills in the growth fields (growthspeed, growthletter, growthtier) of the ratings
  tables itself when it loads, so a writer can leave them as the source had them.
"""
from __future__ import annotations

import datetime as dt
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from gamesave import GameSave, Section  # noqa: E402
from tdb import Database, crc32_mpeg2  # noqa: E402

TITLE_ID = 0x454109EC
SAVE_NAME = b"RosterFile"
SAVE_VERSION = 4
FILL = 0xDB
END_MARKER = b"\xDB" * 4
# Tables the save keeps an index for: header byte 29 is the index count, and a 16-byte descriptor
# follows the rows (the meta's index shortname, then fixed words), as the game writes them.
INDEX_TRAILERS = {"caBZ": bytes.fromhex("70724365010100000000000200000001")}

# The rosters save group as the game writes it: (table shortname, row capacity), in file order.
ROSTER_LAYOUT = [
    ("Iwiq", 1431), ("FxFG", 1), ("OEtS", 192), ("ttOk", 252), ("ajmx", 7331), ("yvSd", 7331),
    ("lVMf", 957), ("yuHm", 957), ("Vzjq", 180), ("cPbu", 7988), ("RBQQ", 510), ("sozv", 230),
    ("DlJk", 11), ("Njxh", 424), ("ihmS", 1291), ("wgjx", 749), ("inlv", 360), ("ulGe", 10879),
    ("caBZ", 9955), ("RzQW", 424), ("FSzD", 2713), ("byED", 1291), ("Jckz", 1879), ("QEoV", 1767),
    ("AJKN", 1180), ("nAUy", 876), ("LScw", 382), ("vuqu", 1684), ("LmeT", 424), ("kTZD", 852),
    ("uiEj", 740), ("ySfc", 672), ("xieT", 30), ("vbHh", 6000), ("oYeE", 252), ("vaHq", 1260),
    ("cTuP", 60), ("NDEo", 660), ("Roup", 20),
]


def roster_database(db: Database) -> bytes:
    """The rosters-group TDB, built from a whole-game database (the disc's, edited)."""
    by_short = {t.short: t for t in db.order}
    index, blobs = [], []
    offset = 0
    for short, capacity in ROSTER_LAYOUT:
        t = by_short[short]
        if t.count > capacity:
            raise ValueError(f"{t.name}: {t.count} rows, the roster save holds {capacity}")
        head = bytearray(db.data[t.offset:t.data_offset])  # 40-byte header + field descriptors
        struct.pack_into(">HH", head, 20, capacity, t.count)
        trailer = INDEX_TRAILERS.get(short, b"")
        head[29] = 1 if trailer else 0
        rows = bytes(db.data[t.data_offset:t.data_offset + t.record_size * t.count])
        blob = bytes(head) + rows + bytes([FILL]) * (t.record_size * (capacity - t.count)) + trailer
        index.append(struct.pack(">4sI", short.encode("latin1"), offset))
        blobs.append(blob)
        offset += len(blob)
    body = b"".join(index) + b"".join(blobs)
    total = 0x18 + len(body) + 4 + len(END_MARKER)
    head = bytearray(db.data[:0x18])
    struct.pack_into(">I", head, 0x08, total - len(END_MARKER))
    struct.pack_into(">I", head, 0x10, len(ROSTER_LAYOUT))
    out = bytearray(bytes(head) + body + bytes(4) + END_MARKER)
    _checksums(out)
    return bytes(out)


def _checksums(d: bytearray):
    """TDB checksums for a database that ends with a CRC and then END_MARKER."""
    sub = Database(bytes(d))
    crc_at = len(d) - 4 - len(END_MARKER)
    ends = [t.offset for t in sub.order[1:]] + [crc_at]  # a table runs to the next (index trailer too)
    struct.pack_into(">I", d, 0x14, crc32_mpeg2(d[:0x14]))
    previous = d[0x18:sub.index_end]
    for t, end in zip(sub.order, ends):
        struct.pack_into(">I", d, t.offset, crc32_mpeg2(previous))
        struct.pack_into(">I", d, t.offset + 36, crc32_mpeg2(d[t.offset + 4:t.offset + 36]))
        previous = d[t.offset + 40:end]
    struct.pack_into(">I", d, crc_at, crc32_mpeg2(previous))


def roster_save_bytes(tdb_bytes: bytes) -> bytes:
    save = GameSave(SAVE_NAME, SAVE_VERSION, [Section(1, 1, bytes(len(tdb_bytes)))])
    save.set_database(tdb_bytes)
    return save.to_bytes()


def content_header(display_name: str, file_name: str, xuid: int, title_id: int = TITLE_ID) -> bytes:
    h = bytearray(0x148)
    struct.pack_into(">II", h, 0, 1, 1)
    name = display_name.encode("utf-16-be")[:0x100 - 2]
    h[0x08:0x08 + len(name)] = name
    fname = file_name.encode("ascii")[:0x2F]
    h[0x108:0x108 + len(fname)] = fname
    struct.pack_into(">QI", h, 0x138, xuid, title_id)
    return bytes(h)


def game_running() -> bool:
    try:
        out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq nhllegacy.exe", "/NH"],
                             capture_output=True, text=True, timeout=20).stdout
    except (OSError, subprocess.SubprocessError):
        return False
    return "nhllegacy.exe" in out.lower()


def write_roster_save(content_dir: Path, db: Database, display_name: str,
                      when: dt.datetime | None = None) -> Path:
    """Writes a ROSTER save into a profile's content folder (…/<XUID>/454109EC/00000001), named
    so it's newer than every ROSTER save already there. Returns the save's folder."""
    content_dir = Path(content_dir)
    if game_running():
        raise RuntimeError("the game is running: close it first (it keeps its saves open)")
    xuid = int(content_dir.parent.parent.name, 16)
    when = when or dt.datetime.now(dt.timezone.utc)
    newest = max((p.name for p in content_dir.glob("ROSTER *")), default="")
    stamp = when.strftime("%Y%m%d%H%M%S")
    while f"ROSTER {stamp}" <= newest:  # stay the newest even if a clock disagrees
        when += dt.timedelta(seconds=1)
        stamp = when.strftime("%Y%m%d%H%M%S")
    name = f"ROSTER {stamp}"
    data = roster_save_bytes(roster_database(db))
    folder = content_dir / name
    folder.mkdir(parents=True)
    (folder / name).write_bytes(data)
    headers = content_dir.parent / "Headers" / content_dir.name
    headers.mkdir(parents=True, exist_ok=True)
    (headers / f"{name}.header").write_bytes(content_header(display_name, name, xuid))
    return folder


def main(argv) -> int:
    if len(argv) >= 3 and argv[1] == "check":
        save = GameSave.load(argv[2])
        db = Database(save.database())
        if save.name.rstrip(b"\0") != SAVE_NAME or [(t.short, t.capacity) for t in db.order] != ROSTER_LAYOUT:
            print("not laid out as the game's ROSTER saves are")
            return 1
        print(f"good: {len(db.order)} tables, checksums and layout as the game's")
        return 0
    if len(argv) >= 4 and argv[1] == "compare":
        a = Database(GameSave.load(argv[2]).database())
        b = Database(GameSave.load(argv[3]).database())
        for ta, tb in zip(a.order, b.order):
            ra = a.data[ta.data_offset:ta.end()]
            rb = b.data[tb.data_offset:tb.end()]
            if (ta.short, ta.count) != (tb.short, tb.count) or ra != rb:
                rows = sum(1 for r in range(min(ta.count, tb.count)) if ta.raw_row(r) != tb.raw_row(r))
                print(f"{ta.short}: rows {ta.count} vs {tb.count}, {rows} differ")
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
