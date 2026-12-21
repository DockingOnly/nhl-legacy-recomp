"""Scrubs a recorded session of the player's identity, so it can be kept and shared.

    python server/scrub.py IN.jsonl OUT.jsonl [--xuid N] [--gamertag NAME]
                           [--new-xuid N] [--new-gamertag NAME]

IN is a session.jsonl from `nhl_server.py --record`. OUT gets its requests only ("in" lines, as the
game sent them, renumbered from 1) with the XUID and gamertag replaced by fixed values in every
integer, string and 8-byte blob, the TDF re-encoded. The XUID and gamertag are read from the
session's xboxLogin request (XUID and GTAG) unless given. Replies are not kept: replay the scrubbed
requests (`nhl_server.py --replay OUT.jsonl --write ...`) to get replies made for the new identity.

What this does not do: it knows nothing else about the player. A session from a real player's
game also holds what they typed, their cards and squad names. Read it before sharing.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from blaze import tdf
from blaze.tdf import BLOB, INT, LIST, MAP, STRING, STRUCT, UNION, Field

NEW_XUID = 0x0009000000000001
NEW_GAMERTAG = "TestUser"
AUTHENTICATION, XBOX_LOGIN = 0x1, 0xAA


class Scrubber:
    def __init__(self, xuid: int, gamertag: str, new_xuid: int, new_gamertag: str):
        self.xuid, self.gamertag = xuid, gamertag
        self.new_xuid, self.new_gamertag = new_xuid, new_gamertag
        self.old_blob = xuid.to_bytes(8, "big")
        self.new_blob = new_xuid.to_bytes(8, "big")
        self.changes = 0

    def scalar(self, kind: int, value):
        if kind == INT and value == self.xuid:
            self.changes += 1
            return self.new_xuid
        if kind == STRING and self.gamertag and self.gamertag in value:
            self.changes += 1
            return value.replace(self.gamertag, self.new_gamertag)
        if kind == STRING and value == str(self.xuid):
            self.changes += 1
            return str(self.new_xuid)
        if kind == BLOB and self.old_blob in value:
            self.changes += 1
            return value.replace(self.old_blob, self.new_blob)
        return value

    def value(self, kind: int, value, extra, tag: str = ""):
        if kind == STRUCT:
            if isinstance(value, tuple):  # an element of a union list
                member, fields = value
                return member, None if fields is None else self.fields(fields)
            return self.fields(value)
        if kind == LIST:
            return [self.value(extra, v, None, tag) for v in value]
        if kind == MAP:
            key_type, value_type = extra
            return [(self.value(key_type, k, None), self.value(value_type, v, None))
                    for k, v in value]
        if kind == UNION:
            return None if value is None else self.field(value)
        if kind == tdf.INT_LIST:
            return [self.scalar(INT, v) for v in value]
        if kind in (tdf.OBJECT_TYPE, tdf.OBJECT_ID):
            return value
        return self.scalar(kind, value)

    def field(self, f: Field) -> Field:
        return Field(f.tag, f.type, self.value(f.type, f.value, f.extra, f.tag), f.extra)

    def fields(self, fields: list[Field]) -> list[Field]:
        return [self.field(f) for f in fields]


def find_identity(requests: list[bytes]) -> tuple[int, str]:
    """The XUID and gamertag of the first xboxLogin request."""
    for frame in requests:
        packet, _ = tdf.decode_packet(frame)
        if packet and (packet.component, packet.command) == (AUTHENTICATION, XBOX_LOGIN):
            xuid = next((f.value for f in packet.fields if f.tag == "XUID"), 0)
            gamertag = next((f.value for f in packet.fields if f.tag == "GTAG"), "")
            return xuid, gamertag
    return 0, ""


def scrub(lines: list[dict], xuid: int | None = None, gamertag: str | None = None,
          new_xuid: int = NEW_XUID, new_gamertag: str = NEW_GAMERTAG) -> tuple[list[dict], Scrubber]:
    requests = [bytes.fromhex(line["hex"]) for line in lines if line["dir"] == "in" and "hex" in line]
    found_xuid, found_gamertag = find_identity(requests)
    scrubber = Scrubber(xuid if xuid is not None else found_xuid,
                        gamertag if gamertag is not None else found_gamertag,
                        new_xuid, new_gamertag)
    out = []
    for line in lines:
        if line["dir"] != "in" or "hex" not in line:
            continue  # replies are made again by replaying; HTTP carries nothing of the player's
        packet, rest = tdf.decode_packet(bytes.fromhex(line["hex"]))
        if packet is None or rest:
            raise ValueError(f"seq {line['seq']}: not exactly one whole frame")
        body = tdf.encode(scrubber.fields(packet.fields))
        frame = tdf.encode_packet(packet.component, packet.command, body, error=packet.error,
                                  type=packet.type, id=packet.id, extended=packet.extended)
        out.append({"seq": len(out) + 1, "conn": line["conn"], "port": line["port"], "dir": "in",
                    "hex": frame.hex()})
    return out, scrubber


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("source", type=Path)
    parser.add_argument("target", type=Path)
    parser.add_argument("--xuid", type=lambda v: int(v, 0))
    parser.add_argument("--gamertag")
    parser.add_argument("--new-xuid", type=lambda v: int(v, 0), default=NEW_XUID)
    parser.add_argument("--new-gamertag", default=NEW_GAMERTAG)
    args = parser.parse_args()
    lines = [json.loads(line) for line in args.source.read_text(encoding="utf-8").splitlines() if line]
    out, scrubber = scrub(lines, args.xuid, args.gamertag, args.new_xuid, args.new_gamertag)
    if not scrubber.xuid:
        sys.exit("no xboxLogin request to read the XUID from: give --xuid")
    args.target.parent.mkdir(parents=True, exist_ok=True)
    with open(args.target, "w", encoding="utf-8", newline="\n") as f:
        for line in out:
            f.write(json.dumps(line) + "\n")
    print(f"{len(out)} requests, {scrubber.changes} values replaced "
          f"(xuid {scrubber.xuid:#x} -> {scrubber.new_xuid:#x}, gamertag {scrubber.gamertag!r} "
          f"-> {scrubber.new_gamertag!r})")


if __name__ == "__main__":
    main()
