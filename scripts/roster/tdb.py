#!/usr/bin/env python3
"""NHL Legacy's game database (TDB, `db/nhlng.db` in `cacheboot.big`), read and edited in place.

    tdb.py DB META                      list the tables (real names from the meta XML)
    tdb.py DB META TABLE [FIELD=VALUE]  print the rows of TABLE matching every filter

The file: a 24-byte header ("DB", version 8), an index of (shortname, offset) pairs, then the
tables. Each table has a 40-byte header, 16-byte field descriptors and fixed-size records whose
fields are packed most significant bit first. Strings (type 0) are NUL-padded byte arrays.
Table and field names in the file are four-letter shortnames; `nhlng-meta.xml` gives the real
names, ranges and save groups.

Checksums are CRC-32/MPEG-2: the file header covers bytes 0-0x13; each table header covers its
own bytes 4-35; each table's first word covers the previous table's fields and records (the
first table's covers the index); the file's last four bytes cover the last table's.

Rows are edited in place: tables never grow here (sorted tables can't take inserts; new players
take over donor rows). Growing a table is M8's job (POST-1.0-PLAN.md).

Based on the 3 on 3 NHL port's tools/ea_tdb.py (MIT, DockingOnly and contributors).
"""
from __future__ import annotations

import struct
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

_CRC_TABLE = []
for _i in range(256):
    _c = _i << 24
    for _ in range(8):
        _c = ((_c << 1) ^ 0x04C11DB7) & 0xFFFFFFFF if _c & 0x80000000 else (_c << 1) & 0xFFFFFFFF
    _CRC_TABLE.append(_c)


def crc32_mpeg2(data, crc=0xFFFFFFFF):
    for b in data:
        crc = ((crc << 8) & 0xFFFFFFFF) ^ _CRC_TABLE[((crc >> 24) ^ b) & 0xFF]
    return crc


def crc32_bzip2(data):
    return crc32_mpeg2(data) ^ 0xFFFFFFFF


class Field:
    def __init__(self, short, type_, bit_offset, bits):
        self.short, self.type, self.bit_offset, self.bits = short, type_, bit_offset, bits
        self.name = short            # the real name, once a meta file is applied
        self.low = self.high = None  # the meta's range, if it gives one


class Table:
    def __init__(self, db: "Database", short: str, offset: int):
        d = db.data
        self.db, self.short, self.name, self.offset = db, short, short, offset
        self.record_size = struct.unpack_from(">I", d, offset + 8)[0]
        self.capacity, self.count = struct.unpack_from(">HH", d, offset + 20)
        self.fields: dict[str, Field] = {}
        self.save_groups: list[str] = []
        p = offset + 40
        for _ in range(d[offset + 28]):
            type_, bit_offset, name, bits = struct.unpack_from(">II4sI", d, p)
            f = Field(name.decode("latin1"), type_, bit_offset, bits)
            self.fields[f.short] = f
            p += 16
        self.data_offset = p

    def end(self):
        return self.data_offset + self.record_size * self.capacity

    def field(self, name: str) -> Field:
        f = self.fields.get(name)
        if f is None:
            raise KeyError(f"{self.name} has no field {name!r}")
        return f

    def get(self, row: int, name: str):
        f = self.field(name)
        start = self.data_offset + row * self.record_size
        d = self.db.data
        if f.type == 0:
            raw = bytes(d[start + f.bit_offset // 8:start + (f.bit_offset + f.bits) // 8])
            return raw.split(b"\0")[0].decode("utf-8", "replace")
        record = int.from_bytes(d[start:start + self.record_size], "big")
        value = (record >> (self.record_size * 8 - f.bit_offset - f.bits)) & ((1 << f.bits) - 1)
        if f.type == 2 and value >> (f.bits - 1):
            value -= 1 << f.bits
        return value

    def set(self, row: int, name: str, value):
        f = self.field(name)
        start = self.data_offset + row * self.record_size
        d = self.db.data
        if f.type == 0:
            raw = str(value).encode("utf-8")
            size = f.bits // 8
            if len(raw) >= size:
                raise ValueError(f"{self.name}.{name}: {value!r} is longer than {size - 1} bytes")
            at = start + f.bit_offset // 8
            d[at:at + size] = raw + bytes(size - len(raw))
            return
        value = int(value)
        # Unsigned fields with a negative meta range are stored biased (growthmod: 16 means 0), so
        # the meta's range only checks fields stored as they read.
        if f.low is not None and f.low >= 0 and not f.low <= value <= f.high:
            raise ValueError(f"{self.name}.{name}: {value} is outside {f.low}..{f.high}")
        if not 0 <= value < (1 << f.bits):
            if f.type == 2 and -(1 << (f.bits - 1)) <= value < 0:
                value += 1 << f.bits
            else:
                raise ValueError(f"{self.name}.{name}: {value} does not fit in {f.bits} bits")
        shift = self.record_size * 8 - f.bit_offset - f.bits
        record = int.from_bytes(d[start:start + self.record_size], "big")
        record = (record & ~(((1 << f.bits) - 1) << shift)) | (value << shift)
        d[start:start + self.record_size] = record.to_bytes(self.record_size, "big")

    def set_count(self, count: int):
        """Rows in use (up to the capacity); rows past it are ignored by readers."""
        if not 0 <= count <= self.capacity:
            raise ValueError(f"{self.name}: {count} rows, capacity {self.capacity}")
        self.count = count
        struct.pack_into(">H", self.db.data, self.offset + 22, count)

    def row(self, row: int) -> dict:
        return {f.name: self.get(row, f.name) for f in self.fields.values()}

    def rows(self) -> list[dict]:
        return [self.row(r) for r in range(self.count)]

    def raw_row(self, row: int) -> bytes:
        start = self.data_offset + row * self.record_size
        return bytes(self.db.data[start:start + self.record_size])

    def set_raw_row(self, row: int, raw: bytes):
        if len(raw) != self.record_size:
            raise ValueError(f"{self.name}: a row is {self.record_size} bytes, not {len(raw)}")
        start = self.data_offset + row * self.record_size
        self.db.data[start:start + self.record_size] = raw


class Database:
    def __init__(self, data: bytes, meta: str | Path | None = None):
        self.data = bytearray(data)
        if self.data[:2] != b"DB":
            raise ValueError("not a TDB database")
        count = struct.unpack_from(">I", self.data, 0x10)[0]
        self.index_end = 0x18 + 8 * count
        self.tables: dict[str, Table] = {}
        self.order: list[Table] = []
        for i in range(count):
            name, offset = struct.unpack_from(">4sI", self.data, 0x18 + 8 * i)
            table = Table(self, name.decode("latin1"), self.index_end + offset)
            self.tables[table.short] = table
            self.order.append(table)
        if meta is not None:
            self.apply_meta(meta)

    @classmethod
    def load(cls, path, meta=None):
        return cls(Path(path).read_bytes(), meta)

    def apply_meta(self, meta):
        """Give tables and fields their real names (and ranges) from the meta XML."""
        root = ET.parse(meta).getroot()
        for t in root.iter("table"):
            table = self.tables.get(t.get("shortname"))
            if table is None:
                continue
            table.name = t.get("name")
            table.save_groups = [g for g in (t.get("savegroups") or "").split(",") if g]
            byshort = {f.short: f for f in table.fields.values()}
            for fe in t.iter("field"):
                f = byshort.get(fe.get("shortname"))
                if f is None:
                    continue
                f.name = fe.get("name")
                if fe.get("type") == "FIELDTYPE_INTEGER" and fe.get("rangelow") is not None:
                    f.low, f.high = int(fe.get("rangelow")), int(fe.get("rangehigh"))
            table.fields = {f.name: f for f in table.fields.values()}
        self.tables = {t.name: t for t in self.order}

    def __getitem__(self, name) -> Table:
        return self.tables[name]

    def update_checksums(self):
        d = self.data
        struct.pack_into(">I", d, 0x14, crc32_mpeg2(d[:0x14]))
        previous = d[0x18:self.index_end]
        for table in self.order:
            struct.pack_into(">I", d, table.offset, crc32_mpeg2(previous))
            struct.pack_into(">I", d, table.offset + 36, crc32_mpeg2(d[table.offset + 4:table.offset + 36]))
            previous = d[table.offset + 40:table.end()]
        struct.pack_into(">I", d, len(d) - 4, crc32_mpeg2(previous))

    def to_bytes(self) -> bytes:
        self.update_checksums()
        return bytes(self.data)

    def save(self, path):
        Path(path).write_bytes(self.to_bytes())


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    db = Database.load(argv[1], argv[2])
    if len(argv) == 3:
        for t in db.order:
            print(f"{t.short} {t.name:34s} {t.count:5d}/{t.capacity:<5d} {t.record_size:4d} B  "
                  f"groups {','.join(t.save_groups)}")
        return 0
    table = db[argv[3]]
    filters = [a.split("=", 1) for a in argv[4:]]
    for r in range(table.count):
        row = table.row(r)
        if all(str(row.get(k)) == v for k, v in filters):
            print(r, row)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
