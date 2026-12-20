#!/usr/bin/env python3
"""NHL Legacy's language files (`fe/loc/nhl_<lang>.db` in `cacheboot.big`): read, edit, rebuild.

    loc.py FILE TEXT...    print the strings whose id or text contains any TEXT

Each is a TDB (see tdb.py) with one table, LanguageStrings: `hashid` (the game's hash of the
string id, the records sorted by it), `stringid` (type 13) and `sourcetext` (type 14). Types 13
and 14 are compressed text: the field holds a byte offset into the table's string area, which
follows the records. The area starts with a Huffman tree, 2 bytes a child (`node, char`; node 0
means a leaf holding char; node n's children are entries 2n for bit 0 and 2n + 1 for bit 1; node
0 is the root), then the strings in record order, then field order: each is its length in bytes
(u8 for type 13, u16 for type 14), then its UTF-8 bytes as Huffman codes, most significant bit
first, in bits / 8 + 1 bytes. A record with no string has offset 0xFFFFFFFF. The table header's
word at +16 is the area's size. After the area: zero padding to a multiple of 8, then the file's
CRC of the table's fields, records, area and padding (CRC-32/MPEG-2, as tdb.py's).

Only texts change here; ids and records stay as they are, so the hash order holds. A text that
needs a character the tree lacks is refused (no tree is rebuilt). Rebuilding a file unchanged
gives the game's file byte for byte (all eight languages checked).

The Huffman code is from the NBA JAM: On Fire Edition mod tools' tools/tdb.py (MIT, DockingOnly
and contributors), which reads the same family of EA databases.
"""
from __future__ import annotations

import struct
import sys

from tdb import crc32_mpeg2

TYPE_SHORT, TYPE_LONG = 13, 14
NO_STRING = 0xFFFFFFFF  # a compressed field's offset when the record has no string (None here)


class Huffman:
    """A table's Huffman tree: a list of (node, char) children, two per node."""

    def __init__(self, entries):
        self.entries = entries
        codes, stack = {}, [(0, 0, 0)]
        while stack:
            n, code, nbits = stack.pop()
            for bit in (0, 1):
                node, ch = entries[2 * n + bit]
                if node:
                    stack.append((node, (code << 1) | bit, nbits + 1))
                else:
                    codes[ch] = ((code << 1) | bit, nbits + 1)
        self.codes = codes

    @classmethod
    def parse(cls, data, pos):
        """The tree at pos; its size follows from the nodes reachable from the root."""
        entries, need, n = [], 1, 0
        while n < need:
            for k in range(2):
                node, ch = data[pos + 4 * n + 2 * k], data[pos + 4 * n + 2 * k + 1]
                entries.append((node, ch))
                if node:
                    need = max(need, node + 1)
            n += 1
        return cls(entries)

    def to_bytes(self) -> bytes:
        return bytes(b for e in self.entries for b in e)

    def decode(self, data, pos, count) -> bytes:
        out, entries, bit, node = bytearray(), self.entries, 0, 0
        while len(out) < count:
            b = (data[pos + (bit >> 3)] >> (7 - (bit & 7))) & 1
            bit += 1
            nxt, ch = entries[2 * node + b]
            if nxt:
                node = nxt
            else:
                out.append(ch)
                node = 0
        return bytes(out)

    def encode(self, raw: bytes) -> bytes:
        acc = nbits = 0
        for ch in raw:
            if ch not in self.codes:
                raise ValueError(f"the language file's tree has no code for byte {ch:#04x}")
            code, n = self.codes[ch]
            acc, nbits = (acc << n) | code, nbits + n
        # EA's encoder ends with the byte that would hold the next bit, so codes that fill whole
        # bytes get a zero byte more.
        pad = 8 - nbits % 8
        return (acc << pad).to_bytes((nbits + pad) // 8, "big")


class LanguageFile:
    def __init__(self, data: bytes):
        d = self.data = bytes(data)
        if d[:2] != b"DB":
            raise ValueError("not a TDB database")
        if struct.unpack_from(">I", d, 0x10)[0] != 1:
            raise ValueError("a language file has one table")
        self.index_end = 0x18 + 8
        t = self.table = self.index_end + struct.unpack_from(">4sI", d, 0x18)[1]
        self.record_size = struct.unpack_from(">I", d, t + 8)[0]
        self.capacity, self.count = struct.unpack_from(">HH", d, t + 20)
        self.fields = []  # (type, byte offset in the record, short name)
        p = t + 40
        for _ in range(d[t + 28]):
            type_, bit_offset, name, bits = struct.unpack_from(">II4sI", d, p)
            self.fields.append((type_, bit_offset // 8, name.decode("latin1")))
            p += 16
        self.records = p
        self.area = p + self.record_size * self.capacity
        self.tree = Huffman.parse(d, self.area)
        types = [f[0] for f in self.fields]
        self.id_at = self.fields[types.index(TYPE_SHORT)][1]
        self.text_at = self.fields[types.index(TYPE_LONG)][1]
        self.ids, self.texts = [], []
        for r in range(self.count):
            rec = self.records + r * self.record_size
            self.ids.append(self._string(struct.unpack_from(">I", d, rec + self.id_at)[0], 1))
            self.texts.append(self._string(struct.unpack_from(">I", d, rec + self.text_at)[0], 2))
        self.row_of = {s.lower(): r for r, s in enumerate(self.ids) if s is not None}

    def _string(self, offset, width) -> str | None:
        if offset == NO_STRING:
            return None
        p = self.area + offset
        n = int.from_bytes(self.data[p:p + width], "big")
        return self.tree.decode(self.data, p + width, n).decode("utf-8")

    def get(self, string_id: str) -> str | None:
        r = self.row_of.get(string_id.lower())
        return None if r is None else self.texts[r]

    def set(self, string_id: str, text: str):
        self.texts[self.row_of[string_id.lower()]] = text

    def to_bytes(self) -> bytes:
        """The file with the current texts: the records pointed at a new string area."""
        d = bytearray(self.data[:self.area])
        area = bytearray(self.tree.to_bytes())
        for r in range(self.count):
            rec = self.records + r * self.record_size
            for at, s, width in ((self.id_at, self.ids[r], 1), (self.text_at, self.texts[r], 2)):
                if s is None:
                    struct.pack_into(">I", d, rec + at, NO_STRING)
                    continue
                raw = s.encode("utf-8")
                if len(raw) >= 1 << (8 * width):
                    raise ValueError(f"string too long: {s[:40]!r}")
                struct.pack_into(">I", d, rec + at, len(area))
                area += len(raw).to_bytes(width, "big") + self.tree.encode(raw)
        struct.pack_into(">I", d, self.table + 16, len(area))
        d += area
        d += bytes(-len(d) % 8)
        d += crc32_mpeg2(d[self.table + 40:]).to_bytes(4, "big")
        struct.pack_into(">I", d, 0x08, len(d))
        struct.pack_into(">I", d, self.table + 36, crc32_mpeg2(d[self.table + 4:self.table + 36]))
        struct.pack_into(">I", d, 0x14, crc32_mpeg2(d[:0x14]))
        return bytes(d)


def main(argv):
    if len(argv) < 3:
        print(__doc__.split("\n\n")[1])
        return 2
    lf = LanguageFile(open(argv[1], "rb").read())
    words = [w.lower() for w in argv[2:]]
    for sid, text in zip(lf.ids, lf.texts):
        if any(w in (sid or "").lower() or w in (text or "").lower() for w in words):
            print(f"{sid}\t{text}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
