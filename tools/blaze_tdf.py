"""Lists the TDF members of NHL Legacy's Blaze classes (BlazeSDK 3.19), from the game's own
member tables (HUT spike, 2026-12-14).

NBA Jam's BlazeSDK 3.9 visits members in code (tools/blaze_tags.py reads that); 3.19 keeps them
as data. Each TDF class's vtable holds, in order: ..., getName, getFullName, ?, ?, getMemberInfo,
where each of the three is a tiny generated function (lis/addi/blr) that returns a string or the
class's member table. A member table is an array of entries, alphabetical by tag:

    tag (4 bytes: 3-byte TDF tag, 0), info (type byte, flags byte, member offset u16), then
    (flags >> 2) - 2 more words: the default, a string's maximum length, an enum's value table.

The last entry has a flags byte of 0.

    python tools/blaze_tdf.py [--json out/blaze-tdf.json] [Blaze::CardHouse:: ...]

Needs out/guest-image.bin (docs/LOG.md: the decrypted image read from a running game) and
generated/default. Prints every class whose full name starts with one of the arguments
(default: all).
"""

from __future__ import annotations

import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
IMAGE = ROOT / "out" / "guest-image.bin"
GENERATED = ROOT / "generated" / "default"
BASE = 0x82000000

# Info type bytes, named from the members that use them (ConsoleLoginResponse's bools, XUIDs,
# enums such as FieldValidationError.ERR, blobs such as TICK, unions such as ADDR). Every
# integer kind, bool, enum and bitfield goes on the wire as a TDF int; "?" marks a guess.
TYPES = {0x00: "int?", 0x01: "list", 0x02: "map?", 0x03: "enum", 0x04: "string",
         0x06: "variable", 0x07: "bitfield", 0x08: "blob", 0x09: "union", 0x0A: "struct",
         0x0B: "objtype", 0x0C: "objid", 0x0E: "int", 0x0F: "bool", 0x10: "int8?",
         0x11: "uint8?", 0x12: "int16?", 0x13: "uint16?", 0x14: "int32?", 0x15: "uint32?",
         0x16: "id32?", 0x17: "uint64", 0x18: "blazeid", 0x1B: "id64?"}
# Entry size in words: the flags byte >> 2 (2 for unions and bitfields, which have no default;
# 4 for strings and 64-bit defaults; 5 for enums, which add a pointer to their value table). A
# flags byte of 0 marks a table's last entry.

TINY = re.compile(r"DEFINE_REX_FUNC\(sub_([0-9A-F]{8})\) \{\n(.*?)\n\}\n", re.S)


def tiny_functions() -> dict[int, int]:
    """Functions that only return a constant address: address -> value."""
    out = {}
    for path in sorted(GENERATED.glob("nhllegacy_recomp.*.cpp")):
        for m in TINY.finditer(path.read_text(errors="replace")):
            ins = [l.strip()[3:] for l in m.group(2).splitlines() if l.strip().startswith("// ")]
            if len(ins) != 3 or not ins[2].startswith("blr"):
                continue
            a = re.fullmatch(r"lis (r\d+),(-?\d+)", ins[0])
            b = re.fullmatch(r"addi r3,(r\d+),(-?\d+)", ins[1])
            if a and b and a.group(1) == b.group(1):
                out[int(m.group(1), 16)] = ((int(a.group(2)) << 16) + int(b.group(2))) & 0xFFFFFFFF
    return out


def decode_tag(word: int) -> str:
    v = word >> 8
    return "".join(chr(((v >> s) & 0x3F) + 0x20) for s in (18, 12, 6, 0)).rstrip()


def is_tag(word: int) -> bool:
    if word & 0xFF or word < 0x00800000:
        return False
    tag = decode_tag(word)
    return bool(tag) and all(c.isupper() or c.isdigit() or c == "_" for c in tag)


class Image:
    def __init__(self, path: Path):
        self.data = path.read_bytes()

    def word(self, address: int) -> int:
        o = address - BASE
        return int.from_bytes(self.data[o:o + 4], "big") if 0 <= o <= len(self.data) - 4 else 0

    def string(self, address: int) -> str | None:
        o = address - BASE
        if not 0 <= o < len(self.data):
            return None
        end = self.data.find(b"\0", o)
        raw = self.data[o:end]
        return raw.decode() if 0 < len(raw) < 120 and all(32 <= c < 127 for c in raw) else None


def classes(image: Image, tiny: dict[int, int]) -> dict[str, int]:
    """Full class name -> member table address."""
    out = {}
    data = image.data
    for o in range(0, len(data) - 20, 4):
        f = int.from_bytes(data[o:o + 4], "big")
        if f not in tiny:
            continue
        full = image.string(tiny[f])
        if not full or not full.startswith("Blaze::"):
            continue
        table_fn = int.from_bytes(data[o + 12:o + 16], "big")
        if table_fn in tiny and is_tag(image.word(tiny[table_fn])):
            out.setdefault(full, tiny[table_fn])
    return out


def members(image: Image, table: int, starts: set[int]) -> list[dict]:
    out = []
    a = table
    previous = ""
    while True:
        word = image.word(a)
        if not is_tag(word) or (a != table and a in starts):
            break
        tag = decode_tag(word)
        if previous and tag <= previous:
            break  # a new, unnamed table (alphabetical order restarts)
        info, default = image.word(a + 4), image.word(a + 8)
        kind = info >> 24
        entry = {"tag": tag, "type": TYPES.get(kind, kind), "flags": (info >> 16) & 0xFF,
                 "offset": info & 0xFFFF}
        flags = (info >> 16) & 0xFF
        size = 4 * (flags >> 2)
        if kind == 0x04:
            entry["default"] = image.string(default) or ""
            entry["max_length"] = image.word(a + 12)
        elif size > 8 and default:
            entry["default"] = default
        out.append(entry)
        if not flags:
            break
        previous = tag
        a += size
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("prefixes", nargs="*", default=["Blaze::"])
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    image = Image(IMAGE)
    found = classes(image, tiny_functions())
    starts = set(found.values())
    result = {name: members(image, table, starts) for name, table in sorted(found.items())}
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(result, indent=1))
    for name, fields in result.items():
        if not any(name.startswith(p) for p in args.prefixes):
            continue
        print(f"{name} (table {found[name]:08X}):")
        for f in fields:
            extra = ""
            if "max_length" in f:
                extra = f" max {f['max_length']}"
            elif "default" in f:
                extra = f" default {f['default']:#x}"
            print(f"  {f['tag']:<4}  {str(f['type']):<7} +{f['offset']:<4}{extra}")


if __name__ == "__main__":
    main()
