#!/usr/bin/env python3
"""NHL Legacy's save files (ROSTER, SEASON, DYNASTY, ...): read, check and write.

    gamesave.py FILE                 show the sections and check every checksum
    gamesave.py FILE --db OUT.db     also write the database (section 1) out

A save file, big-endian:

    0x00  name, 16 bytes ("SeasonFile", "Dynasty", ...), NUL-padded
    0x10  CRC-32 (zlib's) of every byte from 0x1C to the end
    0x14  version (5; BUILDYOURAI is 4)
    0x18  0
    0x1C  sections, back to back: id, version, size, CRC-32/BZIP2 of the data, then the data

Section 1 is the database: a little-endian length, that many bytes of zlib stream (a TDB that
ends with "DB DB DB DB"), then zeros up to the section's size. The game checks a save's size
against what it computes for that kind of save, so a writer keeps every section's size as the
game made it (sizes come from a save the game wrote, or the caller's own rule). Other sections
(2: the profile settings block, 6, 11, 19, 21, 23) are copied through as they are.

This is the library the roster writer and, later, the importers call.
"""
from __future__ import annotations

import struct
import sys
import zlib
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tdb import crc32_bzip2  # noqa: E402


class SaveError(ValueError):
    pass


@dataclass
class Section:
    id: int
    version: int
    data: bytes

    def to_bytes(self) -> bytes:
        return struct.pack(">IIII", self.id, self.version, len(self.data), crc32_bzip2(self.data)) + self.data


@dataclass
class GameSave:
    name: bytes
    version: int
    sections: list[Section] = field(default_factory=list)
    reserved: int = 0

    @classmethod
    def parse(cls, data: bytes, check: bool = True) -> "GameSave":
        if len(data) < 0x1C:
            raise SaveError("too short for a save")
        name = data[:16]
        crc, version, reserved = struct.unpack_from(">III", data, 0x10)
        if check and zlib.crc32(data[0x1C:]) != crc:
            raise SaveError("file checksum (0x10) is wrong")
        save = cls(name, version, [], reserved)
        off = 0x1C
        while off < len(data):
            if off + 16 > len(data):
                raise SaveError(f"section header at {off:#x} runs past the end")
            sid, ver, size, scrc = struct.unpack_from(">IIII", data, off)
            body = data[off + 16:off + 16 + size]
            if len(body) != size:
                raise SaveError(f"section {sid} runs past the end")
            if check and crc32_bzip2(body) != scrc:
                raise SaveError(f"section {sid}'s checksum is wrong")
            save.sections.append(Section(sid, ver, bytes(body)))
            off += 16 + size
        return save

    @classmethod
    def load(cls, path, check: bool = True) -> "GameSave":
        return cls.parse(Path(path).read_bytes(), check)

    def section(self, sid: int) -> Section:
        for s in self.sections:
            if s.id == sid:
                return s
        raise KeyError(f"no section {sid}")

    def database(self) -> bytes:
        body = self.section(1).data
        clen = struct.unpack_from("<I", body, 0)[0]
        if 4 + clen > len(body):
            raise SaveError("the database stream is longer than its section")
        return zlib.decompress(body[4:4 + clen])

    def set_database(self, db: bytes, level: int = 9):
        """Puts a database (TDB bytes) into section 1, keeping the section's size."""
        s = self.section(1)
        packed = zlib.compress(db, level)
        if 4 + len(packed) > len(s.data):
            raise SaveError(f"the database packs to {len(packed)} bytes; section 1 holds "
                            f"{len(s.data) - 4}")
        s.data = struct.pack("<I", len(packed)) + packed + bytes(len(s.data) - 4 - len(packed))

    def to_bytes(self) -> bytes:
        body = b"".join(s.to_bytes() for s in self.sections)
        head = self.name.ljust(16, b"\0")[:16] + struct.pack(">III", zlib.crc32(body), self.version,
                                                             self.reserved)
        return head + body

    def save(self, path):
        Path(path).write_bytes(self.to_bytes())


def main(argv) -> int:
    if len(argv) < 2:
        print(__doc__)
        return 2
    data = Path(argv[1]).read_bytes()
    save = GameSave.parse(data)
    print(f"{save.name.rstrip(bytes(1)).decode('latin1')!r} version {save.version}, {len(data)} bytes, "
          f"checksums good")
    for s in save.sections:
        extra = ""
        if s.id == 1:
            db = save.database()
            extra = f"  database {len(db)} bytes, packed {struct.unpack_from('<I', s.data, 0)[0]}"
        print(f"  section {s.id:2d} v{s.version}: {len(s.data):8d} bytes{extra}")
    print("rebuilds byte for byte:", save.to_bytes() == data)
    if "--db" in argv:
        out = argv[argv.index("--db") + 1]
        Path(out).write_bytes(save.database())
        print("database ->", out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
