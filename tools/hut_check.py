"""The reply checker: every reply and notification the local Blaze server sends, checked against
the game's own message layouts (M7 W2-D).

The layouts are out/hut-spike/blaze-tdf.json (tools/blaze_tdf.py reads them from the game; EA's
data, so it stays in out\\ and is never copied into the repo). The element types of lists come
from out/hut-spike/cardhouse-lists.txt (tools/blaze_lists.py). For every packet the server sends,
the checker looks up the reply (or notification) class of its component and command, decodes the
body with server/blaze/tdf.py, and reports:

- a tag the class doesn't have;
- a wire type that doesn't fit the member's type (int, string, blob, struct, list, map, union);
- a list whose element type, or a map whose key or value type, doesn't fit;
- members not in tag order (the game's decoder walks its member table in tag order), or a tag
  twice;
- nested structs (and list elements, and union members), checked against their own class;
- string members longer than their maximum, integers outside their width (warnings);
- a command with no known reply class (a warning: nothing to check against).

    python tools/hut_check.py --self-test            today's handlers, in process, no game
    python tools/hut_check.py out/rec/session.jsonl  a recording (nhl_server.py --record DIR)
    python tools/hut_check.py --test                 the checker's own tests
    python tools/hut_check.py --commands             the command -> class map

Options: --layouts FILE (default out/hut-spike/blaze-tdf.json, looked up in this checkout and,
failing that, in the main checkout), --lists FILE, --json, -v (notes too), --strict (warnings
fail too), --check-requests (also check the game's requests against their classes). The exit
code is 1 if there are errors.

A recording is session.jsonl, one JSON object per line: {"seq", "conn", "port", "dir": "in" or
"out", "hex": the packet as framed (12-byte header and body)}; HTTP lines have "http" instead of
"hex" and are skipped.

What the layout data can't say, and the tables below fill in (each one is a guess to be read as
one, and a wrong entry here gives a wrong finding, never a hidden one):
- the class of a nested struct, and of a union's member: NESTED, UNION_MEMBERS, else the one
  class in the same namespace whose members include every tag of the struct (a "note" says so);
- the element type of lists outside CardHouse, and of CardHouse lists the game builds from a
  shared vtable: ELEMENTS, VTABLE_ELEMENTS;
- the key and value types of maps: MAP_TYPES;
- the layout's "int?" is what a map member also reads as, so it takes an int or a map.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "server"))

from blaze import tdf  # noqa: E402
from blaze.tdf import (BLOB, FLOAT, INT, INT_LIST, LIST, MAP, OBJECT_ID, OBJECT_TYPE,  # noqa: E402
                       STRING, STRUCT, UNION)

LAYOUTS = Path("out/hut-spike/blaze-tdf.json")
LISTS = Path("out/hut-spike/cardhouse-lists.txt")
REPLY, NOTIFY, ERROR_REPLY = 0x1000, 0x2000, 0x3000
ERROR, WARNING, NOTE = "error", "warning", "note"
CARD_HOUSE = 0x864
VOID = "(empty)"  # a command whose reply has no members

# --- what the layout data leaves out -----------------------------------------------------------

# Layout type -> the wire types that fit. Every integer kind, bool, enum and bitfield is a TDF int.
INT_KINDS = {"int", "int?", "int8?", "uint8?", "int16?", "uint16?", "int32?", "uint32?", "enum",
             "bitfield", "bool", "uint64", "id32?", "id64?", "blazeid"}
WIRE_FITS = {
    **{k: {INT} for k in INT_KINDS},
    "int?": {INT, MAP},  # the game's member table reads a map member as type 0 too
    "string": {STRING}, "blob": {BLOB}, "struct": {STRUCT}, "list": {LIST, INT_LIST},
    "map?": {MAP}, "union": {UNION}, "objtype": {OBJECT_TYPE}, "objid": {OBJECT_ID},
    "variable": set(tdf.TYPE_NAMES), 13: set(tdf.TYPE_NAMES),
}
INT_BITS = {"int8?": 8, "uint8?": 8, "int16?": 16, "uint16?": 16, "int32?": 32, "uint32?": 32,
            "id32?": 32}

# (class, tag) -> the nested struct's class. A class is "Namespace::Name" without "Blaze::".
# None: a struct with no class of its own (its members are only checked for order).
NESTED = {
    ("CardHouse::AssignCardsResponse", "VER"): "CardHouse::VersionInfo",
    ("CardHouse::ConsumeCardResponse", "VER"): "CardHouse::VersionInfo",
    ("CardHouse::CreatePackResponse", "VER"): "CardHouse::VersionInfo",
    ("CardHouse::DeckInfoRequest", "VER"): "CardHouse::VersionInfo",
    ("CardHouse::DeckInfoResponse", "VER"): "CardHouse::VersionInfo",
    ("CardHouse::DiscardCardResponse", "VER"): "CardHouse::VersionInfo",
    ("CardHouse::MoveCardResponse", "VER"): "CardHouse::VersionInfo",
    ("CardHouse::PlayGameResponse", "VER"): "CardHouse::VersionInfo",
    ("CardHouse::StickerBookCardResponse", "VER"): "CardHouse::VersionInfo",
    ("CardHouse::DeckInfoResponse", "GEN"): "CardHouse::GeneralInfo",
    ("CardHouse::GamerGetInfoResponse", "INFO"): "CardHouse::GamerInfo",
    ("CardHouse::GamerSetInfoRequest", "INFO"): "CardHouse::GamerInfo",
    ("CardHouse::ISTradeInfo", "CDAT"): "CardHouse::CardData",
    ("CardHouse::SquadLoadActiveResponse", "SQAD"): "CardHouse::SquadLoadResponse",
    ("CardHouse::SquadLoadResponse", "MNGR"): "CardHouse::CardData",
    ("CardHouse::StaffBonusResponse", "SDAT"): "CardHouse::StaffBonusInfo",
    ("CardHouse::StickerBookStatsResponse", "STAT"): "CardHouse::StickerBookStats",
    ("Authentication::ConsoleLoginResponse", "SESS"): "Authentication::SessionInfo",
    ("Authentication::FullLoginResponse", "SESS"): "Authentication::SessionInfo",
    ("Authentication::ConsoleCreateAccountResponse", "SESS"): "Authentication::SessionInfo",
    ("Authentication::SessionInfo", "PDTL"): "Authentication::PersonaDetails",
    ("Util::PreAuthResponse", "CONF"): "Util::Config",  # {CONF: map<string,string>}
    ("Util::PreAuthResponse", "QOSS"): "QosConfigInfo",
    ("QosConfigInfo", "BWPS"): "QosPingSiteInfo",
    ("Util::PostAuthResponse", "PSS"): "Util::PssConfig",
    ("Util::PostAuthResponse", "TELE"): "Util::GetTelemetryServerResponse",
    ("Util::PostAuthResponse", "TICK"): "Util::GetTickerServerResponse",
    ("Util::PostAuthResponse", "UROP"): "Util::UserOptions",
    ("UserData", "EDAT"): "UserSessionExtendedData",
    ("UserData", "USER"): "UserIdentification",
    ("UserSessionExtendedData", "QDAT"): "Util::NetworkQosData",
    ("UserSessionExtendedDataUpdate", "DATA"): "UserSessionExtendedData",
}
# (class, tag, member) -> the class of a union's member.
UNION_MEMBERS = {
    ("Redirector::ServerInstanceInfo", "ADDR", 0): "Redirector::IpAddress",
    ("Redirector::ServerInstanceInfo", "ADDR", 1): "Redirector::XboxServerAddress",
}
# (class, tag) -> the element type of a list: "int", "string", "objid" or a struct class.
# These win over cardhouse-lists.txt.
ELEMENTS = {
    ("Util::PreAuthResponse", "CIDS"): "int",
    ("Util::PssConfig", "OIDS"): "string",
    ("UserSessionExtendedData", "PSLM"): "int",
    ("UserSessionExtendedData", "ULST"): "objid",
    ("OSDKSettings::FetchSettingsResponse", "LSIN"): "OSDKSettings::SettingInteger",
    ("OSDKSettings::FetchSettingsResponse", "LSST"): "OSDKSettings::SettingString",
    ("OSDKSettings::FetchSettingsGroupsResponse", "LGRP"): "OSDKSettings::SettingGroup",
    ("OSDKSettings::SettingGroup", "LSET"): "string",
    ("OSDKSettings::SettingGroup", "LVWS"): "OSDKSettings::SettingView",
    ("OSDKSettings::SettingView", "LVDS"): "OSDKSettings::SettingViewData",
    ("OsdkDynamicMessaging::MessageResponse", "MSGS"): "OsdkDynamicMessaging::MessageItem",
    ("OsdkDynamicMessaging::MessageItem", "TEXT"): "OsdkDynamicMessaging::MessagePart",
    ("OsdkDynamicMessaging::MessageItem", "IMGS"): "string",
}
# Lists the game builds from a shared vtable (cardhouse-lists.txt "list<? vtable X>"): what each
# holds, from docs/hut/carddata.md and docs/HUT-SPIKE.md. Others stay unchecked.
VTABLE_ELEMENTS = {"82334474": "int", "823347FC": "int", "8233E380": "int", "8233386C": "string"}
# (class, tag) -> (key wire type, value wire type) of a map; the layout doesn't say.
MAP_TYPES = {
    ("Util::Config", "CONF"): (STRING, STRING), ("Util::FetchConfigResponse", "CONF"): (STRING, STRING),
    ("Util::UserSettingsLoadAllResponse", "SMAP"): (STRING, STRING),
    ("UserSessionExtendedData", "CMAP"): (INT, INT), ("UserSessionExtendedData", "DMAP"): (INT, INT),
    ("QosConfigInfo", "LTPS"): (STRING, STRUCT),
    ("OSDKSettings::SettingInteger", "MPVL"): (INT, STRING),
}
# Classes the layout data doesn't have: what the server sends, from its own code (assumed).
SYNTHETIC = {
    "Util::Config": [{"tag": "CONF", "type": "map?"}],
    "Util::FetchConfigResponse": [{"tag": "CONF", "type": "map?"}],
    "UserSessionExtendedDataUpdate": [{"tag": "DATA", "type": "struct"}, {"tag": "USID", "type": "blazeid"}],
}

# (component, command) -> (request class, reply class). VOID: a reply with no members; None: not
# known. CardHouse is by rule (see build_commands) except what OVERRIDES says.
EXPLICIT = {
    (0x5, 0x1): ("Redirector::ServerInstanceRequest", "Redirector::ServerInstanceInfo"),
    (0x9, 0x1): ("Util::FetchClientConfigRequest", "Util::FetchConfigResponse"),
    (0x9, 0x2): (None, "Util::PingResponse"),
    (0x9, 0x3): ("Util::ClientData", VOID),
    (0x9, 0x4): ("Util::LocalizeStringsRequest", "Util::LocalizeStringsResponse"),
    (0x9, 0x5): ("Util::GetTelemetryServerRequest", "Util::GetTelemetryServerResponse"),
    (0x9, 0x6): (None, "Util::GetTickerServerResponse"),
    (0x9, 0x7): ("Util::PreAuthRequest", "Util::PreAuthResponse"),
    (0x9, 0x8): (None, "Util::PostAuthResponse"),
    (0x9, 0xA): ("Util::UserSettingsLoadRequest", "Util::UserSettingsResponse"),
    (0x9, 0xB): ("Util::UserSettingsSaveRequest", VOID),
    (0x9, 0xC): (None, "Util::UserSettingsLoadAllResponse"),
    (0x1, 0x28): (None, "Authentication::FullLoginResponse"),
    (0x1, 0x32): (None, "Authentication::FullLoginResponse"),
    (0x1, 0x3C): ("Authentication::ExpressLoginRequest", "Authentication::FullLoginResponse"),
    (0x1, 0x46): (None, VOID),
    (0x1, 0x96): ("Authentication::ConsoleCreateAccountRequest", "Authentication::ConsoleCreateAccountResponse"),
    (0x1, 0xA0): ("Authentication::ConsoleAssociateAccountRequest", "Authentication::ConsoleLoginResponse"),
    (0x1, 0xAA): ("Authentication::XboxLoginRequest", "Authentication::ConsoleLoginResponse"),
    (0x8CA, 0x1): ("OsdkDynamicMessaging::MessageRequest", "OsdkDynamicMessaging::MessageResponse"),
    (0x8CA, 0x2): (None, "OsdkDynamicMessaging::ConfigResponse"),
    (0x8C9, 0x1): (None, "OSDKSettings::FetchSettingsResponse"),
    (0x8C9, 0x2): (None, "OSDKSettings::FetchSettingsGroupsResponse"),
}
# CardHouse commands whose class doesn't follow "<Command>Request" -> "<Command>Response".
OVERRIDES = {
    "logout": "NumericResponse", "gamerSetInfo": "NumericResponse", "resetUser": "NumericResponse",
    "completion": "NumericResponse", "matchRegisterFinish": "NumericResponse",
    "purchaseInfo": "NumericResponse", "SquadRename": "SquadSaveResponse",
    "playedGameReward": VOID, "storePlayAFriendGame": VOID, "changePlayerInjury": VOID,
    "SquadDelete": VOID, "storeConsumePack": VOID, "debugResetUserBonusAwards": VOID,
}
# Names for commands nhl_server.py answers (its handlers table) but leaves out of COMMANDS.
EXTRA_NAMES = {(0x8CA, 0x1): "getMessages", (0x8CA, 0x2): "getConfig",
               (0x8C9, 0x1): "fetchSettings", (0x8C9, 0x2): "fetchSettingsGroups"}
# Notifications the server sends: (component, command) -> class.
NOTIFICATIONS = {
    (0x7802, 0x1): "UserSessionExtendedDataUpdate",
    (0x7802, 0x2): "UserData",
    (0x7802, 0x5): "UserStatus",
    (0x7802, 0x8): "UserSessionLoginInfo",
}
# Error replies (type 0x3000): the class of a command's error body; any other command's is empty.
ERROR_CLASSES = {
    (0x5, 0x1): "Redirector::ServerInstanceError",
    (0x8CA, 0x1): "OsdkDynamicMessaging::MessageError",
    (0x1, 0x96): "Authentication::FieldValidateErrorList",
}


# --- layouts -----------------------------------------------------------------------------------

def tag_key(tag: str) -> bytes:
    return tdf.encode_tag(tag)  # the table is sorted by the tag's 6-bit characters


class Layouts:
    """The game's classes (full "Blaze::..." names to member lists) and its list element types."""

    def __init__(self, classes: dict[str, list[dict]], lists: dict[tuple[str, str], str] | None = None):
        self.classes = dict(classes)
        for name, members in SYNTHETIC.items():
            self.classes.setdefault(self.full(name), members)
        self.lists = lists or {}  # (full class, tag) -> "Blaze::Class" or "? vtable X"
        self.members = {c: {m["tag"]: m for m in ms} for c, ms in self.classes.items()}

    @staticmethod
    def full(name: str) -> str:
        return name if name.startswith("Blaze::") else "Blaze::" + name

    @staticmethod
    def short(name: str) -> str:
        return name[len("Blaze::"):] if name.startswith("Blaze::") else name

    def has(self, name: str | None) -> bool:
        return name is not None and self.full(name) in self.classes

    def infer(self, tags: set[str], near: str | None) -> tuple[str | None, bool]:
        """The class a struct with these tags is, from its neighbours: (class, inferred). Only a
        unique class (in the same namespace, or outside any) whose members include every tag."""
        if not tags:
            return None, False
        space = self.short(near).split("::")[0] if near and "::" in self.short(near) else None
        found = [c for c, ms in self.members.items()
                 if tags <= set(ms) and (self.short(c).count("::") == 0 or
                                         self.short(c).split("::")[0] == space)]
        if len(found) > 1:
            exact = [c for c in found if set(self.members[c]) == tags]
            found = exact if len(exact) == 1 else found
        return (found[0], True) if len(found) == 1 else (None, False)


def load_layouts(path: Path, lists_path: Path | None = None) -> Layouts:
    classes = json.loads(path.read_text(encoding="utf-8"))
    lists: dict[tuple[str, str], str] = {}
    if lists_path and lists_path.exists():
        for line in lists_path.read_text(encoding="utf-8", errors="replace").splitlines():
            m = re.match(r"(Blaze::\S+)\.(\w+): list<(.*?)>", line)
            if m:
                lists[(m[1], m[2])] = m[3]
    return Layouts(classes, lists)


def find_file(given: Path | None, default: Path) -> Path | None:
    """The file named, or the default here, or in the main checkout (git-ignored out\\ lives there)."""
    if given:
        return given
    here = ROOT
    while True:
        if (here / default).exists():
            return here / default
        # a worktree is <main>/.claude/worktrees/<name>: the main checkout holds out\
        if here.parent.name == "worktrees" and here.parent.parent.name == ".claude":
            here = here.parent.parent.parent
        else:
            return None


# --- the command -> class map ------------------------------------------------------------------

@dataclass
class Entry:
    component: int
    command: int
    name: str
    request: str | None   # class name, or None
    reply: str | None     # class name, VOID, or None (unknown)
    how: str              # "rule", "explicit", "override"
    kind: str = "reply"


def cap(name: str) -> str:
    return "IS" + name[2:] if name.startswith("is") and name[2:3].isupper() else name[0].upper() + name[1:]


def build_commands(layouts: Layouts, names: dict[tuple[int, int], str]) -> dict[tuple[int, int], Entry]:
    """Every (component, command) in names, with its request and reply class."""
    out: dict[tuple[int, int], Entry] = {}
    for (component, command), name in names.items():
        if (component, command) in EXPLICIT:
            req, rep = EXPLICIT[(component, command)]
            out[(component, command)] = Entry(component, command, name, req, rep, "explicit")
        elif component == CARD_HOUSE:
            base = "CardHouse::" + cap(name)
            req = base + "Request" if layouts.has(base + "Request") else None
            if name in OVERRIDES:
                rep, how = OVERRIDES[name], "override"
                rep = rep if rep == VOID else "CardHouse::" + rep
            elif layouts.has(base + "Response"):
                rep, how = base + "Response", "rule"
            elif req:  # a request class and no reply class: the game expects an empty reply
                rep, how = VOID, "rule"
            else:
                rep, how = None, "rule"
            out[(component, command)] = Entry(component, command, name, req, rep, how)
        else:
            out[(component, command)] = Entry(component, command, name, None, None, "rule")
    return out


def server_names() -> dict[tuple[int, int], str]:
    import nhl_server
    names = dict(nhl_server.COMMANDS)
    for key, name in EXTRA_NAMES.items():  # components nhl_server.py answers but doesn't name
        names.setdefault(key, name)
    return names


# --- findings ----------------------------------------------------------------------------------

@dataclass
class Finding:
    severity: str
    where: str      # "seq 12" or "handler name [scenario]"
    command: str    # "card house login reply"
    path: str       # tag path, "" for the body
    message: str
    layout: str = ""  # what the layout says

    def line(self) -> str:
        text = f"{self.severity.upper():7} {self.where} | {self.command} | {self.path or '(body)'}: {self.message}"
        return text + (f" [layout: {self.layout}]" if self.layout else "")

    def as_dict(self) -> dict:
        return dict(severity=self.severity, where=self.where, command=self.command,
                    path=self.path, message=self.message, layout=self.layout)


def describe_member(m: dict) -> str:
    return str(m["type"]) + (f" (max {m['max_length']})" if "max_length" in m else "")


class Checker:
    def __init__(self, layouts: Layouts, commands: dict[tuple[int, int], Entry] | None = None,
                 components: dict[int, str] | None = None):
        self.layouts, self.commands = layouts, commands or {}
        self.components = components or {}
        self.findings: list[Finding] = []
        self.where = self.command = ""
        self.checked = 0

    # -- reporting
    def add(self, severity: str, path: str, message: str, layout: str = "") -> None:
        self.findings.append(Finding(severity, self.where, self.command, path, message, layout))

    # -- one packet
    def name(self, component: int, command: int, kind: str) -> str:
        entry = self.commands.get((component, command))
        comp = self.components.get(component, f"component {component:#x}")
        return f"{comp} {entry.name if entry else f'command {command:#x}'} {kind}"

    def check_packet(self, data: bytes, where: str) -> None:
        """One framed packet the server sent (header and body)."""
        self.where = where
        try:
            packet, rest = tdf.decode_packet(data)
        except ValueError as error:
            self.command = "?"
            self.add(ERROR, "", f"does not decode: {error}")
            return
        if packet is None or rest:
            self.command = "?"
            self.add(ERROR, "", "not one whole packet (the header's length doesn't match the bytes)")
            return
        self.check_decoded(packet, where)

    def check_decoded(self, packet: tdf.Packet, where: str, request: bool = False) -> None:
        self.where = where
        component, command = packet.component, packet.command
        kind = {REPLY: "reply", NOTIFY: "notification", ERROR_REPLY: "error"}.get(packet.type, f"type {packet.type:#x}")
        if request:
            kind = "request"
        self.command = self.name(component, command, kind)
        self.checked += 1
        key = (component, command)
        entry = self.commands.get(key)
        if request:
            cls = entry.request if entry else None
            if cls is None:
                self.add(WARNING, "", "no request class known for this command; not checked")
                return
            self.check_fields(packet.fields, cls, "")
            return
        if packet.type == NOTIFY:
            cls = NOTIFICATIONS.get(key)
            if cls is None:
                self.add(WARNING, "", "no notification class known for this command; not checked")
                return
        elif packet.type == ERROR_REPLY:
            cls = ERROR_CLASSES.get(key)
            if cls is None:
                if packet.body:
                    self.add(ERROR, "", f"error reply with a body of {len(packet.body)} bytes; "
                                        "this command has no error class, so it should be empty")
                return
        elif packet.type == REPLY:
            cls = entry.reply if entry else None
            if cls is None:
                self.add(WARNING, "", "no reply class known for this command; not checked")
                return
            if cls == VOID:
                if packet.body:
                    self.add(WARNING, "", f"the game has no reply members for this command, but the "
                                          f"reply has {len(packet.fields)}: " +
                             ", ".join(f.tag for f in packet.fields))
                return
        else:
            self.add(WARNING, "", f"packet type {packet.type:#x} is not a reply, notification or error")
            return
        if not self.layouts.has(cls):
            self.add(WARNING, "", f"class {cls} is not in the layouts; not checked")
            return
        self.check_fields(packet.fields, cls, "")

    # -- the members of one struct
    def check_fields(self, fields: list[tdf.Field], cls: str | None, path: str) -> None:
        last = None
        seen: set[str] = set()
        for f in fields:
            here = f"{path}.{f.tag}" if path else f.tag
            if f.tag in seen:
                self.add(ERROR, here, "tag appears twice in this struct")
            elif last is not None and tag_key(f.tag) < tag_key(last):
                self.add(ERROR, here, f"not in tag order: {f.tag} comes after {last} "
                                    "(the decoder walks its members in tag order)")
            seen.add(f.tag)
            last = f.tag if last is None or tag_key(f.tag) >= tag_key(last) else last
        if cls is None:
            return
        full = self.layouts.full(cls)
        members = self.layouts.members.get(full)
        if members is None:
            return
        for f in fields:
            here = f"{path}.{f.tag}" if path else f.tag
            m = members.get(f.tag)
            if m is None:
                self.add(ERROR, here, f"tag {f.tag} is not in {cls}",
                         "has " + " ".join(sorted(members)))
                continue
            self.check_value(f, m, cls, here)

    def check_value(self, f: tdf.Field, m: dict, cls: str, path: str) -> None:
        wire = tdf.TYPE_NAMES.get(f.type, str(f.type))
        fits = WIRE_FITS.get(m["type"])
        if fits is None:
            self.add(NOTE, path, f"layout type {m['type']!r} is not known to the checker")
            return
        if f.type not in fits:
            self.add(ERROR, path, f"wire type {wire}, but the member is {m['type']}", describe_member(m))
            return
        if f.type == INT:
            self.check_int(f, m, path)
        elif f.type == STRING:
            limit = m.get("max_length")
            if limit and len(f.value.encode("utf-8")) + 1 > limit:
                self.add(WARNING, path, f"string of {len(f.value.encode('utf-8'))} bytes; the "
                                        f"member holds {limit} with its end byte", describe_member(m))
        elif f.type == STRUCT:
            self.check_struct_member(f, cls, path)
        elif f.type == LIST:
            self.check_list(f, cls, path)
        elif f.type == MAP:
            self.check_map(f, cls, path)
        elif f.type == UNION:
            self.check_union(f, cls, path)

    def check_int(self, f: tdf.Field, m: dict, path: str) -> None:
        bits = INT_BITS.get(m["type"])
        if bits and not -(1 << (bits - 1)) <= f.value < (1 << bits):
            self.add(WARNING, path, f"{f.value} is outside {bits} bits", describe_member(m))
        elif m["type"] == "bool" and f.value not in (0, 1):
            self.add(WARNING, path, f"bool member holds {f.value}", describe_member(m))

    # -- nested things
    def nested_class(self, cls: str, tag: str, fields: list[tdf.Field]) -> str | None:
        short = self.layouts.short(cls)
        if (short, tag) in NESTED:
            return NESTED[(short, tag)]
        found, inferred = self.layouts.infer({x.tag for x in fields}, cls)
        if found:
            self.add(NOTE, tag, f"{tag} in {short} taken to be a {self.layouts.short(found)} "
                                "(the only class that has these members)")
            return self.layouts.short(found)
        self.add(NOTE, tag, f"class of {tag} in {short} not known; its members aren't checked")
        return None

    def check_struct_member(self, f: tdf.Field, cls: str, path: str) -> None:
        inner = self.nested_class(cls, f.tag, f.value)
        if inner is not None and not self.layouts.has(inner):
            self.add(WARNING, path, f"nested class {inner} is not in the layouts; not checked")
            inner = None
        self.check_fields(f.value, inner, path)

    def element_spec(self, cls: str, tag: str) -> tuple[str, str | None] | None:
        """("int"|"string"|"objid"|"struct", class) for a list's elements; None if not known."""
        short = self.layouts.short(cls)
        spec = ELEMENTS.get((short, tag))
        if spec is None:
            spec = self.layouts.lists.get((self.layouts.full(cls), tag))
            if spec is not None and spec.startswith("?"):
                spec = VTABLE_ELEMENTS.get(spec.split()[-1])
            elif spec is not None:
                spec = self.layouts.short(spec)
        if spec is None:
            return None
        if spec in ("int", "string", "objid"):
            return spec, None
        return "struct", spec

    def check_list(self, f: tdf.Field, cls: str, path: str) -> None:
        if f.type == INT_LIST:
            return
        wire = {"int": INT, "string": STRING, "objid": OBJECT_ID, "struct": STRUCT}
        spec = self.element_spec(cls, f.tag)
        element = f.extra
        if spec is None:
            self.add(NOTE, path, f"element type of {self.layouts.short(cls)}.{f.tag} not known; "
                                 f"elements ({tdf.TYPE_NAMES.get(element, element)}) aren't checked")
            if element == STRUCT:
                for n, item in enumerate(f.value):
                    if isinstance(item, tuple):
                        item = item[1] or []
                    inner, _ = self.layouts.infer({x.tag for x in item}, cls)
                    self.check_fields(item, self.layouts.short(inner) if inner else None, f"{path}[{n}]")
            return
        kind, inner = spec
        if element != wire[kind]:
            self.add(ERROR, path, f"list of {tdf.TYPE_NAMES.get(element, element)}, but the "
                                  f"elements are {kind}" + (f" ({inner})" if inner else ""),
                     f"list<{inner or kind}>")
            return
        if kind == "struct":
            if not self.layouts.has(inner):
                self.add(WARNING, path, f"element class {inner} is not in the layouts; not checked")
                inner = None
            for n, item in enumerate(f.value):
                if isinstance(item, tuple):  # a union element (tdf.UNION_LISTS)
                    item = item[1] or []
                self.check_fields(item, inner, f"{path}[{n}]")

    def check_map(self, f: tdf.Field, cls: str, path: str) -> None:
        want = MAP_TYPES.get((self.layouts.short(cls), f.tag))
        if want is None:
            self.add(NOTE, path, "key and value types of this map not known; not checked")
            return
        if tuple(f.extra) != want:
            n = tdf.TYPE_NAMES
            self.add(ERROR, path, f"map of {n.get(f.extra[0])} to {n.get(f.extra[1])}, but it is "
                                  f"{n.get(want[0])} to {n.get(want[1])}", f"map<{n.get(want[0])}, {n.get(want[1])}>")

    def check_union(self, f: tdf.Field, cls: str, path: str) -> None:
        if f.value is None:  # unset
            return
        inner = UNION_MEMBERS.get((self.layouts.short(cls), f.tag, f.extra))
        value = f.value
        here = f"{path}<{f.extra}>"
        if inner is None:
            self.add(NOTE, path, f"union member {f.extra} of {self.layouts.short(cls)}.{f.tag} has no known class; "
                                 "its members aren't checked")
            if value.type == STRUCT:
                self.check_fields(value.value, None, here)
            return
        if value.type != STRUCT:
            self.add(ERROR, here, f"wire type {tdf.TYPE_NAMES.get(value.type)}, but union member "
                                  f"{f.extra} is a struct ({inner})")
            return
        self.check_fields(value.value, inner, here)


# --- inputs ------------------------------------------------------------------------------------

def check_recording(checker: Checker, path: Path, requests: bool = False) -> int:
    """Every packet the server sent in a session.jsonl (and, with requests, the game's)."""
    count = 0
    for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        if not line.strip():
            continue
        try:
            row = json.loads(line)
        except ValueError:
            checker.where, checker.command = f"{path.name}:{lineno}", "?"
            checker.add(ERROR, "", "line is not JSON")
            continue
        if "hex" not in row:  # HTTP
            continue
        where = f"seq {row.get('seq', lineno)} conn {row.get('conn', '?')}"
        data = bytes.fromhex(row["hex"])
        if row.get("dir") == "out":
            count += 1
            checker.check_packet(data, where)
        elif requests and row.get("dir") == "in":
            try:
                packet, _ = tdf.decode_packet(data)
            except ValueError as error:
                checker.where, checker.command = where, "?"
                checker.add(ERROR, "", f"request does not decode: {error}")
                continue
            if packet is not None:
                checker.check_decoded(packet, where, request=True)
    return count


class _Writer:
    """Stands in for asyncio.StreamWriter: collects what a connection writes."""

    def __init__(self):
        self.data = b""

    def write(self, data: bytes) -> None:
        self.data += data

    async def drain(self) -> None:
        pass

    def get_extra_info(self, name: str):
        return ("127.0.0.1", 1)

    def close(self) -> None:
        pass


def self_test(checker: Checker, verbose: bool = False) -> list[str]:
    """Run every handler nhl_server.Connection and hut.Hut register, in process, and check what
    comes back (replies and notifications, as encoded and decoded again). Returns the handlers run."""
    import asyncio
    import tempfile

    import clock
    import hut
    import nhl_server
    from blaze.tdf import Field, i, lst, s, struct

    clock.set_fixed(1_800_000_000)
    ran: list[str] = []
    try:
        with tempfile.TemporaryDirectory() as tmp:
            for scenario in ("empty", "populated"):
                server = nhl_server.Server("127.0.0.1", Path(tmp) / f"hut-{scenario}.json")
                writer = _Writer()
                conn = nhl_server.Connection(server, writer, "self-test", 10041)
                requests = minimal_requests(scenario)
                if scenario == "populated":
                    seed_store(server, hut)
                order = sorted(conn.handlers, key=lambda k: (k != (nhl_server.AUTHENTICATION, 0xAA), k))
                for key in order:
                    component, command = key
                    for n, request in enumerate(requests.get(key, [[]])):
                        writer.data = b""
                        body = tdf.encode(request)
                        frame = tdf.encode_packet(component, command, body, id=n + 1)
                        packet, _ = tdf.decode_packet(frame)
                        asyncio.run(conn.handle(packet))
                        name = nhl_server.COMMANDS.get(key, f"command {command:#x}")
                        label = f"handler {name} [{scenario}{'' if n == 0 else f' #{n + 1}'}]"
                        ran.append(label)
                        data = writer.data
                        while data:
                            sent, data = tdf.decode_packet(data)
                            if sent is None:
                                break
                            checker.check_decoded(sent, label)
    finally:
        clock.set_fixed(None)
    return ran


def minimal_requests(scenario: str) -> dict[tuple[int, int], list[list[tdf.Field]]]:
    """A few plausible requests per handler (every handler also gets an empty one first)."""
    from blaze.tdf import i, lst, s, struct
    sign_in = [i("XUID", 0xE000123456789ABC), s("GTAG", "SelfTest")]
    card = [i("CID", 7), i("RTNG", 80)]
    gamer = [struct("INFO", [s("NAME", "Self Test"), s("TMAB", "SLF"), i("PLYQ", 3)])]
    squad = [s("NAME", "First"), i("RTNG", 80), lst("LINE", tdf.INT, [-1] * 59),
             lst("PLRS", tdf.INT, [1, 2])]
    out: dict[tuple[int, int], list[list[tdf.Field]]] = {
        (0x1, 0xAA): [sign_in] if scenario == "populated" else [[]],
        (0x9, 0x1): [[s("CFID", "OSDK_ROSTER")], [s("CFID", "OSDK_CUSTOM_DATA")], [s("CFID", "none")]],
        (0x9, 0xA): [[s("KEY", "FirstTimeFlag")]],
        (0x9, 0xB): [[s("KEY", "k"), s("DATA", "v")]],
        (0x8CA, 0x1): [[s("MODE", "MAINMENU")]],
        (CARD_HOUSE, 0x67): [gamer],
        (CARD_HOUSE, 0x191): [[i("PTYP", 1)]],
        (CARD_HOUSE, 0x2C4): [squad, squad],
        (CARD_HOUSE, 0x2C3): [[i("SQID", 1)], [i("SQID", 99)]],
        (CARD_HOUSE, 0x322): [[i("STRT", 0), i("NUMR", 10)]],
    }
    return out


def seed_store(server, hut) -> None:
    """A player with cards and a squad, so the replies with CardData and squads aren't empty."""
    user = server.hut_store.user(0xE000123456789ABC)
    user["gamer_info"] = {"NAME": "Self Test", "TMAB": "SLF", "PLYQ": 3}
    user["cards"] = [{tag: 1 for tag in hut.CARD_INT_TAGS} for n in range(3)]
    for c, card in enumerate(user["cards"]):
        card["CID"] = c + 1
    user["squads"] = [{"SQID": 1, "NAME": "First", "RTNG": 80, "CHEM": 5, "FORM": 3,
                       "LINE": [1] * 59, "PLRS": [1, 2, 3]}]
    user["next_squad_id"], user["active_squad"] = 2, 1


# --- main --------------------------------------------------------------------------------------

def components_names() -> dict[int, str]:
    import nhl_server
    return dict(nhl_server.COMPONENTS)


def print_commands(commands: dict[tuple[int, int], Entry], layouts: Layouts) -> None:
    for (component, command), e in sorted(commands.items()):
        rep = e.reply or "NOT KNOWN"
        print(f"{component:#06x} {command:#06x} {e.name:24} {e.request or '-':42} -> {rep} ({e.how})")


def coverage(commands: dict[tuple[int, int], Entry]) -> str:
    mapped = [e for e in commands.values() if e.reply is not None]
    missing = [e for e in commands.values() if e.reply is None]
    text = f"command map: {len(mapped)} of {len(commands)} commands have a reply class"
    if missing:
        text += "; none for " + ", ".join(f"{e.name} ({e.component:#x}/{e.command:#x})" for e in missing)
    return text


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Check the server's replies against the game's layouts")
    ap.add_argument("recording", nargs="*", type=Path, help="session.jsonl files (nhl_server.py --record)")
    ap.add_argument("--self-test", action="store_true", help="run today's handlers in process and check them")
    ap.add_argument("--test", action="store_true", help="run the checker's own tests")
    ap.add_argument("--commands", action="store_true", help="print the command -> class map")
    ap.add_argument("--layouts", type=Path, help="blaze-tdf.json (default out/hut-spike/blaze-tdf.json)")
    ap.add_argument("--lists", type=Path, help="cardhouse-lists.txt (default out/hut-spike/cardhouse-lists.txt)")
    ap.add_argument("--json", action="store_true", help="machine output")
    ap.add_argument("--strict", action="store_true", help="warnings fail too")
    ap.add_argument("--check-requests", action="store_true", help="also check the game's requests")
    ap.add_argument("-v", "--verbose", action="store_true", help="show notes too")
    args = ap.parse_args(argv)

    if args.test:
        sys.path.insert(0, str(ROOT / "tests" / "hut"))
        import test_hut_check
        return test_hut_check.run()
    if not (args.recording or args.self_test or args.commands):
        ap.error("give a session.jsonl, --self-test, --commands or --test")

    layouts_path = find_file(args.layouts, LAYOUTS)
    if layouts_path is None or not layouts_path.exists():
        print(f"hut_check: no layouts file ({LAYOUTS}); run tools/blaze_tdf.py --json or give --layouts",
              file=sys.stderr)
        return 2
    lists_path = find_file(args.lists, LISTS)
    layouts = load_layouts(layouts_path, lists_path)
    names = server_names()
    commands = build_commands(layouts, names)
    if args.commands:
        print_commands(commands, layouts)
        print(coverage(commands))
        return 0

    checker = Checker(layouts, commands, components_names())
    ran: list[str] = []
    for path in args.recording:
        check_recording(checker, path, args.check_requests)
    if args.self_test:
        ran = self_test(checker, args.verbose)

    shown = [f for f in checker.findings if args.verbose or f.severity != NOTE]
    counts = {s: sum(1 for f in checker.findings if f.severity == s) for s in (ERROR, WARNING, NOTE)}
    failed = counts[ERROR] > 0 or (args.strict and counts[WARNING] > 0)
    summary = (f"{checker.checked} packets checked: {counts[ERROR]} errors, {counts[WARNING]} warnings, "
               f"{counts[NOTE]} notes")
    if args.json:
        print(json.dumps({"summary": dict(checked=checker.checked, **counts), "handlers": ran,
                          "findings": [f.as_dict() for f in shown]}, indent=1))
    else:
        for f in shown:
            print(f.line())
        if args.verbose and ran:
            print(f"handlers run: {len(ran)}: " + ", ".join(ran))
        print(summary + ("" if args.verbose or not counts[NOTE] else " (-v shows notes)"))
        print(coverage(commands))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
