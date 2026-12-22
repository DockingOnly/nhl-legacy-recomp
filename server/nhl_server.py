"""NHL Legacy local Blaze server: the HUT spike (2026-12-14). Logs everything, answers little.

Run it, then the game with --nhllegacy.online=true (src/nhllegacy_online.cpp): every EA lookup
the game makes (DNS, Xbox LIVE title servers) resolves to this PC. One handler serves every
port: a Redirector getServerInstance gets this server's Blaze port back; any other Blaze
request is decoded and logged, and answered by a handler below or with an empty reply and a
"no handler" line, so the log shows what the game asks for next. A connection whose first
bytes aren't Blaze (SSL/TLS, HTTP) is logged as such.

    python server/nhl_server.py [--log out/nhl-server.log] [--hut-saves out/hut/hut.json]

    python server/nhl_server.py --record DIR [--clock SECONDS]   write DIR/session.jsonl, one JSON
                                                                 line per packet, as framed
    python server/nhl_server.py --replay FILE --write FILE       feed a session's requests to the
                                                                 handlers, no game, no sockets

Hockey Ultimate Team (CardHouse) is answered by server/hut.py, which keeps each player's HUT in
the --hut-saves file, with their Util user settings. Times come from server/clock.py.

The login sequence and its replies come from DockingOnly/nbajam-recomp's server
(nbajam_server.py, MIT): same BlazeSDK 3.x family, same xbl2 platform, same OSDK layer. NHL
Legacy is BlazeSDK 3.19.09 to NBA Jam's 3.9.4.1, so member lists may differ: read them from
the game with tools/blaze_tags.py.
"""

from __future__ import annotations

import argparse
import asyncio
import json
import logging
import shutil
import tempfile
from pathlib import Path

import hut
from blaze import tdf
from blaze.tdf import INT, STRING, STRUCT, Field, blob, i, lst, mp, s, struct, union
import clock
from clock import now

# Ports the game might use: 5077 is where NHL Legacy connects after the title server lookup
# (2026-12-14); NBA Jam's redirector was 42124 (LSP title server), 42127 is EA's
# usual redirector port, 10041 is where we tell the game Blaze is.
PORTS = (5077, 8008, 42124, 42125, 42127, 42128, 10041)  # 8008: an HTTP fetch after login
BLAZE_PORT = 10041

REPLY, NOTIFY, ERROR_REPLY = 0x1000, 0x2000, 0x3000
AUTHENTICATION, GAME_MANAGER, REDIRECTOR, PLAYGROUPS, STATS, UTIL = 0x1, 0x4, 0x5, 0x6, 0x7, 0x9
USER_SESSIONS = 0x7802
OSDK_SETTINGS = 0x8C9
CARD_HOUSE = 0x864  # Hockey Ultimate Team
DYNAMIC_MESSAGING = 0x8CA

COMPONENTS = {AUTHENTICATION: "authentication", GAME_MANAGER: "game manager",
              REDIRECTOR: "redirector", PLAYGROUPS: "playgroups", STATS: "stats", UTIL: "util",
              0xA: "census data", 0xB: "clubs", 0xC: "game reporting (legacy)",
              0xF: "messaging", 0x15: "rooms", 0x19: "association lists",
              0x1C: "game reporting", USER_SESSIONS: "user sessions", OSDK_SETTINGS: "OSDK settings",
              # The rest of NHL Legacy's components, numbered from each one's getErrorName in
              # the executable (Blaze errors are code << 16 | component).
              0xE: "mail", 0x14: "locker", 0x18: "commerce info", 0x1B: "GPS content controller",
              0x815: "sports cups", 0x816: "sports seasons", CARD_HOUSE: "card house",
              0x88D: "NHL clubs", DYNAMIC_MESSAGING: "OSDK dynamic messaging", 0x8CB: "OSDK web offer survey",
              0x8CC: "OSDK arena", 0x8D1: "OSDK seasonal play", 0x8DC: "OSDK online pass",
              0x8DE: "OSDK digital download preview", 0x8DF: "OSDK tournaments"}

# Components we don't serve get a Blaze error for every command instead of an empty reply
# (docs/hut/inside-design.md, section 6, option A). An empty reply from Sports Seasons and Sports
# Cups crashes HUT ONLINE SEASONS (docs/hut/tour.md). The framework's errors, from the game's
# getErrorName (sub_824D04A8): ERR_SYSTEM 0x40010000, ERR_COMPONENT_NOT_FOUND 0x40020000,
# ERR_COMMAND_NOT_FOUND 0x40030000, ERR_TIMEOUT 0x40050000, ERR_DISCONNECTED 0x40060000; the
# SDK's own are 0x8001xxxx and up. ERR_SYSTEM and ERR_TIMEOUT are on CardHouse's list of errors
# that drop the connection (sub_82F8F368), so the error sent is ERR_COMPONENT_NOT_FOUND. The
# packet header holds an error's upper 16 bits (code << 16 | component).
UNSERVED_COMPONENTS = {0x815, 0x816}  # sports cups, sports seasons
ERR_COMPONENT_NOT_FOUND = 0x40020000
UNSERVED_ERROR = ERR_COMPONENT_NOT_FOUND >> 16

# OSDK settings: every O_* name in the executable (integer settings), and the groups the game
# names (O_SG_*). Which setting belongs to which group isn't in the game; the ticker's (O_TK*,
# O_TF_*) go in O_SG_TCKR, the rest in O_SG_USER. EA's values aren't in the game either: 0
# unless listed.
OSDK_SETTINGS_ALL = """
O_ARNA O_CLUB_GAMEMODE O_CLUB_MY_ID O_CP O_DDP_FULL O_DNF O_DSR O_EGstat O_FWD_EMAIL O_GEO O_GM
O_HM O_HV O_JS O_L3_FDWNLS O_L3_FNAME O_L3_FRATNG O_L3_FUDATE O_LN O_MAX O_MIN O_MYPT O_MYT O_NT
O_OPPT O_OPT O_OP_DND O_OP_LAST_PT O_PM O_PR O_PRS O_RK O_RTP O_SD O_SPAMEA O_SPNS O_SS
O_TELEMETRY O_TF_AFL O_TF_BUSCH O_TF_CLUBS O_TF_F1 O_TF_F_CONCAC O_TF_F_CONFED O_TF_F_CONMEB
O_TF_F_ENGLAN O_TF_F_EN_FAC O_TF_F_EN_LOW O_TF_F_EN_WOR O_TF_F_FRANCE O_TF_F_FRIEND
O_TF_F_GERMAN O_TF_F_HOLLAN O_TF_F_ITALY O_TF_F_MEXICO O_TF_F_MLS O_TF_F_SAMERI O_TF_F_SCOTLA
O_TF_F_SC_LOW O_TF_F_SPAIN O_TF_F_WORLDC O_TF_GAMES O_TF_GOLF O_TF_MLB O_TF_NASCAR O_TF_NBA
O_TF_NCAAFBAL O_TF_NFL O_TF_NHL O_TF_NHRA O_TF_N_FIFA O_TF_N_GEN O_TF_N_GOLF O_TF_N_MLB
O_TF_N_NBA O_TF_N_NBBALL O_TF_N_NFBALL O_TF_N_NFL O_TF_N_NHL O_TF_TRUCK O_TF_TWITTER
O_TF_UEFA_CHA O_TF_UEFA_CUP O_TKfilter O_TKfriend O_TKsport O_TT O_V_ROOM O_WO_NEWS
""".split()
# The ticker's three. The game makes a 64-byte object from a small pool for each setting in
# the group, and the ~60 O_TF_* feeds as well run the pool out (a null write, sub_82E621E0).
OSDK_SERVER_SETTINGS = ["O_TKfilter", "O_TKfriend", "O_TKsport", "O_SPAMEA", "O_SPAMPART"]
OSDK_SETTING_VALUES: dict[str, int] = {}
# Views in a group: view id -> the settings it shows. The account screen's email opt-ins
# (sub_82EC4C58 reads O_SG_USER / UACCT / O_SPAMEA and O_SPAMPART).
OSDK_SETTING_VIEWS: dict[str, dict[str, list[str]]] = {
    "O_SG_USER": {"UACCT": ["O_SPAMEA", "O_SPAMPART"]},
}
OSDK_SETTING_GROUPS: dict[str, list[str]] = {
    "O_SG_TCKR": ["O_TKfilter", "O_TKfriend", "O_TKsport"],
    "O_SG_USER": ["O_SPAMEA", "O_SPAMPART"],
    "O_SG_LCKR": [], "O_SG_NRAD": [], "O_SG_QMSG": [], "O_SG_SYSS": [],
}

# Config sections the game fetches (Util fetchClientConfig, CFID), from NBA Jam's server: OSDK
# compares ROSTER_VER and the custom data file's CRC with its own and offers a download on a
# mismatch ("New Tuner Set Available"). 4294967295 is the disc's.
CLIENT_CONFIG: dict[str, dict[str, str]] = {
    # sub_82F23D80 reads the key names from OSDK_CORE (ROSTER_URL, ROSTER_VER, ROSTER_CSUM;
    # defaults "URL", "CRC" and none), then their values from OSDK_ROSTER. The roster is
    # current (sub_831E74F8 returns 1) when the version equals the local roster's version
    # string, which sub_82A08100 builds in base 62 from the roster database. This is the disc
    # roster's, logged with --nhllegacy.online ("local roster version"); edited or downloaded
    # rosters would have their own.
    "OSDK_ROSTER": {"CRC": "34MbVi3Cn22f0H2Y7K2fSUql4BtuKH2v7P3A2uNP5t48SYOI1S1Tv3"},
    # The tuner files' 64-bit CRCs, compared with each file's own (sub_831443E8); a mismatch
    # shows "New Tuner Set Available". These are the disc's, logged with --nhllegacy.online.
    "OSDK_CUSTOM_DATA": {"OSDK_CUSTOMDATAFILE_CRC_1": "16906773452154923379",
                         "OSDK_CUSTOMDATAFILE_CRC_4": "2011949121255525806"},
}

# Named, but not in COMPONENTS (preAuth's CIDS lists those): the news ticker (82F29C00). The game
# polls its GetMessages {IDEN: the user} on a timer; an empty reply is no messages.
OTHER_COMPONENTS = {0x8D6: "OSDK ticker 2"}

COMMANDS = {
    (0x8D6, 0x2): "Register", (0x8D6, 0x3): "GetMessages", (0x8D6, 0x4): "UpdateFilters",
    # CardHouse (HUT), from its getCommandName (tools/blaze_commands.py 82FCDF90).
    **{(CARD_HOUSE, command): name for command, name in hut.COMMANDS.items()},
    (REDIRECTOR, 0x1): "getServerInstance",
    (UTIL, 0x1): "fetchClientConfig", (UTIL, 0x2): "ping", (UTIL, 0x3): "setClientData",
    (UTIL, 0x4): "localizeStrings", (UTIL, 0x5): "getTelemetryServer",
    (UTIL, 0x6): "getTickerServer", (UTIL, 0x7): "preAuth", (UTIL, 0x8): "postAuth",
    (UTIL, 0xA): "userSettingsLoad", (UTIL, 0xB): "userSettingsSave",
    (UTIL, 0xC): "userSettingsLoadAll",
    (AUTHENTICATION, 0x28): "login", (AUTHENTICATION, 0x32): "silentLogin",
    (AUTHENTICATION, 0x3C): "expressLogin", (AUTHENTICATION, 0x46): "logout",
    (AUTHENTICATION, 0x96): "xboxCreateAccount", (AUTHENTICATION, 0xA0): "xboxAssociateAccount",
    (AUTHENTICATION, 0xAA): "xboxLogin",
}

USER_EXTENDED_DATA_UPDATE, USER_ADDED, USER_UPDATED = 0x1, 0x2, 0x5
USER_AUTHENTICATED = 0x8  # BlazeSDK 3.19 (not in NBA Jam's): UserSessionLoginInfo
EXTERNAL_REF_XBOX, PERSONA_ACTIVE = 1, 1
SERVICE_NAME = "nhl-2016-xbl2"
USER_ID = 1000001

log = logging.getLogger("nhl")


def component_name(component: int) -> str:
    return (COMPONENTS.get(component) or OTHER_COMPONENTS.get(component)
            or f"component {component:#x}")


def describe(packet: tdf.Packet) -> str:
    command = COMMANDS.get((packet.component, packet.command), f"command {packet.command:#x}")
    return (f"{component_name(packet.component)} {command} "
            f"(type {packet.type:#x}, id {packet.id}, error {packet.error:#x})")


def field(fields: list[Field], tag: str, default=None):
    for f in fields:
        if f.tag == tag:
            return f.value
    return default


def first_bytes(data: bytes) -> str:
    if len(data) >= 3 and data[1] == 0x03 and 0x14 <= data[0] <= 0x17:
        return f"SSL/TLS record type {data[0]:#x}, version 3.{data[2]}"
    if data[:4] in (b"GET ", b"POST", b"HTTP"):
        return "HTTP: " + data[:160].split(b"\r")[0].decode(errors="replace")
    return "raw: " + data[:64].hex(" ")


class Recorder:
    """Writes every packet to session.jsonl, one JSON line each (tests/hut/golden has examples):

        {"seq": 1, "conn": 1, "port": 10041, "dir": "in", "hex": "<header and body as framed>"}

    `dir` is "in" (to the server) or "out"; `seq` counts from 1 over the whole session; `conn`
    numbers connections from 1 in the order they connected; `port` is the local port. An HTTP
    message has "http": "<the whole message as text>" in place of "hex".
    """

    def __init__(self, directory: Path, name: str = "session.jsonl"):
        directory.mkdir(parents=True, exist_ok=True)
        self.path = directory / name
        self.file = open(self.path, "w", encoding="utf-8", newline="\n")
        self.seq = 0
        self.connections = 0

    def new_connection(self) -> int:
        self.connections += 1
        return self.connections

    def packet(self, conn: int, port: int, direction: str, data: bytes) -> None:
        self._line(conn, port, direction, "hex", data.hex())

    def http(self, conn: int, port: int, direction: str, data: bytes) -> None:
        self._line(conn, port, direction, "http", data.decode("latin-1"))

    def _line(self, conn: int, port: int, direction: str, key: str, value: str) -> None:
        self.seq += 1
        self.file.write(json.dumps({"seq": self.seq, "conn": conn, "port": port, "dir": direction,
                                    key: value}) + "\n")
        self.file.flush()

    def close(self) -> None:
        self.file.close()


HTTP_OK = b"HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"


class Connection:
    def __init__(self, server: "Server", writer: asyncio.StreamWriter, peer: str, port: int):
        self.server, self.writer, self.peer, self.port = server, writer, peer, port
        self.after_reply: list[tuple[int, int, list[Field]]] = []
        self.xuid, self.gamertag = 0, "Player"
        self.handlers = {
            (REDIRECTOR, 0x1): self.get_server_instance,
            (UTIL, 0x7): self.pre_auth,
            (UTIL, 0x1): self.fetch_client_config,
            (UTIL, 0x2): self.ping,
            (UTIL, 0x8): self.post_auth,
            (UTIL, 0xA): self.user_settings_load,
            (UTIL, 0xB): self.user_settings_save,
            (UTIL, 0xC): self.user_settings_load_all,
            (AUTHENTICATION, 0xAA): self.xbox_login,
            (DYNAMIC_MESSAGING, 0x1): self.get_messages,
            (DYNAMIC_MESSAGING, 0x2): self.get_message_config,
            (OSDK_SETTINGS, 0x1): self.fetch_settings,
            (OSDK_SETTINGS, 0x2): self.fetch_settings_groups,
        }
        self.hut = hut.Hut(server.hut_store, USER_ID, lambda: (self.xuid, self.gamertag))
        self.handlers.update({(CARD_HOUSE, command): handler
                              for command, handler in self.hut.handlers().items()})

    def send(self, component: int, command: int, fields: list[Field], *, type: int = REPLY,
             id: int = 0, error: int = 0) -> None:
        data = tdf.encode_packet(component, command, tdf.encode(fields), error=error, type=type,
                                 id=id)
        self.writer.write(data)
        if self.server.recorder:
            self.server.recorder.packet(getattr(self, "conn_id", 0), self.port, "out", data)
        kind = {REPLY: "reply", NOTIFY: "notification", ERROR_REPLY: "error"}.get(type, hex(type))
        what = COMMANDS.get((component, command), f"command {command:#x}")
        log.info("%s -> %s %s %s", self.peer, component_name(component), what, kind)

    def notify(self, component: int, command: int, fields: list[Field]) -> None:
        self.after_reply.append((component, command, fields))

    async def handle(self, packet: tdf.Packet) -> None:
        log.info("%s <- %s\n%s", self.peer, describe(packet), tdf.dump(packet.fields))
        key = (packet.component, packet.command)
        handler = self.handlers.get(key)
        if handler is None and packet.component in UNSERVED_COMPONENTS:
            self.server.unhandled[key] = self.server.unhandled.get(key, 0) + 1
            log.warning("%s: %s isn't served; error %#x", self.peer, describe(packet),
                        UNSERVED_ERROR << 16)
            self.send(packet.component, packet.command, [], type=ERROR_REPLY, id=packet.id,
                      error=UNSERVED_ERROR)
        elif handler is None:
            self.server.unhandled[key] = self.server.unhandled.get(key, 0) + 1
            log.warning("%s: no handler for %s; empty reply", self.peer, describe(packet))
            self.send(packet.component, packet.command, [], id=packet.id)
        else:
            self.send(packet.component, packet.command, handler(packet.fields), id=packet.id)
        for component, command, fields in self.after_reply:
            self.send(component, command, fields, type=NOTIFY)
        self.after_reply.clear()
        await self.writer.drain()

    # --- redirector ---------------------------------------------------------------------

    def get_server_instance(self, request: list[Field]) -> list[Field]:
        """Redirector::ServerInstanceInfo: an IpAddress (ServerAddress union member 0)."""
        host, ip = self.server.host, self.server.ip
        log.info("%s: redirector -> Blaze at %s:%d", self.peer, host, BLAZE_PORT)
        return [union("ADDR", 0, struct("VALU", [s("HOST", host), i("IP", ip),
                                                 i("PORT", BLAZE_PORT)])),
                i("SECU", 0), i("XDNS", 0)]

    # --- util ---------------------------------------------------------------------------

    def pre_auth(self, request: list[Field]) -> list[Field]:
        """Util::PreAuthResponse; no QoS sites (NBA Jam: one makes the login wait 30 s)."""
        return [
            s("ASRC", "303107"),
            lst("CIDS", INT, sorted(set(COMPONENTS) | self.server.extra_components)),
            struct("CONF", [mp("CONF", STRING, STRING, [])]),
            s("INST", SERVICE_NAME),
            s("NASP", "cem_ea_id"),
            s("PILD", ""),
            s("PLAT", "xbl2"),
            struct("QOSS", [struct("BWPS", [s("PSA", ""), i("PSP", 0), s("SNA", "")]),
                            i("LNP", 10), mp("LTPS", STRING, STRUCT, []), i("SVID", 0x45410805)]),
            s("RSRC", "303107"),
            s("SVER", "Blaze 3.19.09 (NHL Legacy local)"),
        ]

    def get_messages(self, request: list[Field]) -> list[Field]:
        """OsdkDynamicMessaging::MessageResponse for a screen (MODE, e.g. MAINMENU).

        The game shows the first message without checking there is one (sub_82F00388 passes a
        null to sub_82ED1FC8 on an empty list), so there is always one.
        """
        text = "Playing on a local server."
        item = [s("DATA", ""), i("FMAT", 0), s("HINT", ""), lst("IMGS", STRING, []),
                i("MUID", 1), lst("TEXT", STRUCT, [[s("DATA", text), i("DURN", 10)]]),
                s("TITL", "NHL Legacy"), i("TYPE", 0)]
        return [i("ENUM", 0), lst("MSGS", STRUCT, [item])]

    def get_message_config(self, request: list[Field]) -> list[Field]:
        """OsdkDynamicMessaging::ConfigResponse (EA's values aren't in the game)."""
        return [i("CDRD", 10), i("CERD", 60), i("CMDI", 10), i("CMMC", 1), i("CMRI", 600)]

    def fetch_settings(self, request: list[Field]) -> list[Field]:
        """OSDKSettings::FetchSettingsResponse: integer (LSIN) and string (LSST) settings.

        Only the ticker's (O_TK*, O_TF_*): the game looks them up through their group and calls
        through a missing one (sub_82F298E0, O_TKfilter in O_SG_TCKR). The game defines others
        itself (O_GM, O_SD, O_MAX with their value lists, sub_831ED048), and a server integer of
        the same name replaces that and crashes it.
        """
        integers = [sorted([s("HLAB", ""), s("ID", name), s("LABL", ""), i("LOCF", 0),
                            mp("MPVL", INT, STRING, []), i("TOGG", 0),
                            i("DEF", OSDK_SETTING_VALUES.get(name, 0))], key=lambda f: f.tag)
                    for name in OSDK_SERVER_SETTINGS]
        return [lst("LSIN", STRUCT, integers), lst("LSST", STRUCT, [])]

    def fetch_settings_groups(self, request: list[Field]) -> list[Field]:
        """OSDKSettings::FetchSettingsGroupsResponse: SettingGroup {ID, LSET ids, LVWS views}."""
        def view(view_id: str, members: list[str]) -> list[Field]:
            # SettingView {ID, LVDS: SettingViewData {DEFS, HLAB, ID, TOGG, VAL}}
            data = [[s("DEFS", str(OSDK_SETTING_VALUES.get(m, 0))), s("HLAB", ""), s("ID", m),
                     i("TOGG", 0), s("VAL", str(OSDK_SETTING_VALUES.get(m, 0)))]
                    for m in members]
            return [s("ID", view_id), lst("LVDS", STRUCT, data)]

        groups = [[s("ID", group), lst("LSET", STRING, members),
                   lst("LVWS", STRUCT, [view(v, m) for v, m in
                                        OSDK_SETTING_VIEWS.get(group, {}).items()])]
                  for group, members in OSDK_SETTING_GROUPS.items()]
        return [lst("LGRP", STRUCT, groups)]

    def fetch_client_config(self, request: list[Field]) -> list[Field]:
        """Util::FetchConfigResponse: the config section named in CFID (OSDK_CORE, ...)."""
        section = field(request, "CFID", "")
        values = CLIENT_CONFIG.get(section, {})
        log.info("%s: client config %r: %d values", self.peer, section, len(values))
        return [mp("CONF", STRING, STRING, sorted(values.items()))]

    def ping(self, request: list[Field]) -> list[Field]:
        return [i("STIM", now())]

    def post_auth(self, request: list[Field]) -> list[Field]:
        return [
            struct("PSS", [s("ADRS", ""), blob("CSIG", b""), lst("OIDS", STRING, []),
                           s("PJID", ""), i("PORT", 0), i("RPRT", 0), i("TIID", 0)]),
            struct("TELE", [s("ADRS", ""), i("ANON", 0), s("DISA", ""), s("FILT", ""),
                            i("LOC", 0x656E5553), s("NOOK", ""), i("PORT", 0), i("SDLY", 0),
                            s("SESS", ""), s("SKEY", ""), i("SPCT", 0)]),
            struct("TICK", [s("ADRS", ""), i("PORT", 0), s("SKEY", "")]),
            struct("UROP", [i("TMOP", 0)]),
        ]

    @property
    def settings(self) -> dict[str, str]:
        """The signed-in player's Util user settings, kept in the HUT saves file."""
        return self.server.hut_store.util_settings(self.xuid)

    def user_settings_load(self, request: list[Field]) -> list[Field]:
        key = field(request, "KEY", "")
        return [s("DATA", self.settings.get(key, "")), s("KEY", key)]

    def user_settings_save(self, request: list[Field]) -> list[Field]:
        self.settings[field(request, "KEY", "")] = field(request, "DATA", "")
        self.server.hut_store.save()
        return []

    def user_settings_load_all(self, request: list[Field]) -> list[Field]:
        return [mp("SMAP", STRING, STRING, sorted(self.settings.items()))]

    # --- authentication -----------------------------------------------------------------

    def user_identification(self) -> list[Field]:
        # Blaze::UserIdentification (3.19 adds ORIG, the originating persona's XUID).
        return [i("AID", USER_ID), i("ALOC", 0x656E5553), blob("EXBB", b""),
                i("EXID", self.xuid), i("ID", USER_ID), s("NAME", self.gamertag),
                i("ORIG", self.xuid)]

    def extended_data(self) -> list[Field]:
        return [union("ADDR", tdf.UNION_UNSET, None), s("BPS", "nhl-legacy"),
                mp("CMAP", INT, INT, []), s("CTY", ""), Field("CVAR", tdf.INT_LIST, []),
                mp("DMAP", INT, INT, []), i("HWFG", 0), lst("PSLM", INT, [10]),
                struct("QDAT", [i("DBPS", 0), i("NATT", 0), i("UBPS", 0)]), i("UATT", 0),
                lst("ULST", tdf.OBJECT_ID, [])]

    def xbox_login(self, request: list[Field]) -> list[Field]:
        """Authentication::ConsoleLoginResponse, the XUID and gamertag taken on trust."""
        self.xuid = field(request, "XUID", 0) or 0
        self.gamertag = field(request, "GTAG", "Player") or "Player"
        log.info("%s: signed in as %s (%016x)", self.peer, self.gamertag, self.xuid)
        # Blaze::UserSessionLoginInfo: the SDK takes the local user from this notice.
        stamp = now()
        self.notify(USER_SESSIONS, USER_AUTHENTICATED,
                    [i("ALOC", 0x656E5553), i("BUID", USER_ID), s("DSNM", self.gamertag),
                     i("FRST", 0), s("KEY", "local-session"), i("LAST", stamp), i("LLOG", stamp),
                     s("MAIL", ""), i("PID", USER_ID), i("UID", USER_ID), i("XREF", self.xuid)])
        # Blaze::UserData in 3.19: EDAT, FLGS, USER (NBA Jam's older SDK sends DATA, USER).
        self.notify(USER_SESSIONS, USER_ADDED, [struct("EDAT", self.extended_data()),
                                                i("FLGS", 3),
                                                struct("USER", self.user_identification())])
        self.notify(USER_SESSIONS, USER_UPDATED, [i("FLGS", 3), i("ID", USER_ID)])
        self.notify(USER_SESSIONS, USER_EXTENDED_DATA_UPDATE,
                    [struct("DATA", self.extended_data()), i("USID", USER_ID)])
        # Blaze::Authentication::ConsoleLoginResponse in 3.19: AGUP ANON NTOS SESS SPAM UNDR.
        return [i("AGUP", 0), i("ANON", 0), i("NTOS", 0),
                struct("SESS", [i("BUID", USER_ID), i("FRST", 0), s("KEY", "local-session"),
                                i("LLOG", stamp), s("MAIL", ""),
                                struct("PDTL", [s("DSNM", self.gamertag), i("LAST", stamp),
                                                i("PID", USER_ID), i("STAS", PERSONA_ACTIVE),
                                                i("XREF", self.xuid)]),
                                i("UID", USER_ID)]),
                i("SPAM", 0), i("UNDR", 0)]


class Server:
    def __init__(self, host: str, hut_saves: Path, recorder: Recorder | None = None,
                 deterministic: bool = False):
        self.host = host
        self.recorder = recorder
        # Recording and replaying keep preAuth's component list fixed (it would otherwise grow
        # with the components the game asks for), so the same requests get the same replies.
        self.deterministic = deterministic
        self.hut_store = hut.Store(hut_saves)
        self.ip = int.from_bytes(bytes(int(p) for p in host.split(".")), "big")
        self.unhandled: dict[tuple[int, int], int] = {}
        # Components the game's own requests named (added to preAuth's list once seen).
        self.extra_components: set[int] = set()

    async def serve(self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter,
                    port: int) -> None:
        address, remote = writer.get_extra_info("peername")[:2]
        peer = f"{address}:{remote}>{port}"
        log.info("%s connected", peer)
        connection = Connection(self, writer, peer, port)
        connection.conn_id = self.recorder.new_connection() if self.recorder else 0
        buffer, first = b"", True
        try:
            while chunk := await reader.read(65536):
                buffer += chunk
                if first:
                    first = False
                    if self.recorder and buffer[:4] in (b"GET ", b"POST"):
                        self.recorder.http(connection.conn_id, port, "in", buffer)
                    log.info("%s first bytes: %s", peer, first_bytes(buffer))
                    if buffer[:4] in (b"GET ", b"POST"):
                        # An HTTP service the game polls (port 5077 at boot): an empty 200.
                        log.info("%s HTTP request:\n%s", peer,
                                 buffer[:2000].decode(errors="replace"))
                        writer.write(HTTP_OK)
                        if self.recorder:
                            self.recorder.http(connection.conn_id, port, "out", HTTP_OK)
                        await writer.drain()
                        break
                    if not first_bytes(buffer).startswith("raw"):
                        log.warning("%s: not Blaze; closing", peer)
                        break
                while True:
                    if self.recorder:
                        frame, _ = tdf.split_frame(buffer)
                        if frame is not None:
                            self.recorder.packet(connection.conn_id, port, "in", frame)
                    packet, buffer = tdf.decode_packet(buffer)
                    if packet is None:
                        break
                    if packet.component not in COMPONENTS and not self.deterministic:
                        self.extra_components.add(packet.component)
                    await connection.handle(packet)
        except (ConnectionError, ValueError) as error:
            log.info("%s: %s", peer, error)
        except Exception:
            log.exception("%s: error handling a request", peer)
        finally:
            log.info("%s closed", peer)
            writer.close()


class ReplayWriter:
    """Stands in for a socket's writer while replaying: keeps nothing, the Recorder has it all."""

    def write(self, data: bytes) -> None:
        pass

    async def drain(self) -> None:
        pass

    def close(self) -> None:
        pass


REPLAY_CLOCK = 1767225600  # 2026-01-01 00:00:00 UTC, unless --clock says another


async def replay(session: Path, output: Path, host: str, deck: Path | None = None) -> int:
    """Feeds a recorded session's requests to the handlers, in recorded order, and writes the
    session they make (requests and replies and notifications) to `output`, as session.jsonl.
    The saves file starts empty, in a temp folder, with `deck` (a deck.json) beside it if given.
    Returns the number of requests."""
    lines = [json.loads(line) for line in session.read_text(encoding="utf-8").splitlines() if line]
    requests = sorted((line for line in lines if line["dir"] == "in"), key=lambda line: line["seq"])
    recorder = Recorder(output.parent, output.name)
    connections: dict[int, Connection] = {}
    with tempfile.TemporaryDirectory() as folder:
        if deck:
            shutil.copyfile(deck, Path(folder) / "deck.json")
        server = Server(host, Path(folder) / "hut.json", recorder, deterministic=True)
        for line in requests:
            conn_id, port = line["conn"], line["port"]
            if conn_id not in connections:
                connection = Connection(server, ReplayWriter(), f"replay:{conn_id}>{port}", port)
                connection.conn_id = conn_id
                connections[conn_id] = connection
            connection = connections[conn_id]
            if "http" in line:
                recorder.http(conn_id, port, "in", line["http"].encode("latin-1"))
                recorder.http(conn_id, port, "out", HTTP_OK)
                continue
            frame = bytes.fromhex(line["hex"])
            recorder.packet(conn_id, port, "in", frame)
            packet, rest = tdf.decode_packet(frame)
            if packet is None or rest:
                raise ValueError(f"seq {line['seq']}: not exactly one whole frame")
            await connection.handle(packet)
    recorder.close()
    return len(requests)


async def main() -> None:
    parser = argparse.ArgumentParser(description="NHL Legacy local Blaze server (HUT spike)")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--log", type=Path, help="also write the log to this file")
    parser.add_argument("--hut-saves", type=Path, default=Path("out/hut/hut.json"),
                        help="each player's Hockey Ultimate Team (JSON)")
    parser.add_argument("--ports", type=lambda v: [int(x) for x in v.split(",")],
                        default=list(PORTS), help="comma-separated ports to listen on")
    parser.add_argument("--roster-version",
                        help="the roster version to report as current (OSDK_ROSTER), for a game "
                             "whose roster isn't the disc's: copy it from the game log's "
                             "'local roster version' line (default: the disc's)")
    parser.add_argument("--record", type=Path, metavar="DIR",
                        help="write every packet to DIR/session.jsonl (one JSON line each)")
    parser.add_argument("--clock", type=int, metavar="SECONDS",
                        help="answer with this time (seconds since 1970) instead of the real one")
    parser.add_argument("--replay", type=Path, metavar="FILE",
                        help="feed FILE's recorded requests to the handlers (no game, no sockets) "
                             "and write the session they make to --write")
    parser.add_argument("--deck", type=Path, metavar="FILE", help="the deck.json a --replay starts with")
    parser.add_argument("--write", type=Path, metavar="FILE", help="where --replay writes")
    args = parser.parse_args()
    if args.clock is not None:
        clock.set_fixed(args.clock)
    if args.roster_version:
        CLIENT_CONFIG["OSDK_ROSTER"]["CRC"] = args.roster_version
    handlers: list[logging.Handler] = [logging.StreamHandler()]
    if args.log:
        args.log.parent.mkdir(parents=True, exist_ok=True)
        handlers.append(logging.FileHandler(args.log, encoding="utf-8"))
    logging.basicConfig(level=logging.INFO, handlers=handlers,
                        format="%(asctime)s %(levelname)s %(message)s")
    if args.replay:
        if not args.write:
            parser.error("--replay needs --write")
        if args.clock is None:
            clock.set_fixed(REPLAY_CLOCK)
        count = await replay(args.replay, args.write, args.host, args.deck)
        log.info("replayed %d requests from %s into %s", count, args.replay, args.write)
        return
    recorder = Recorder(args.record) if args.record else None
    server = Server(args.host, args.hut_saves, recorder, deterministic=recorder is not None)
    if recorder:
        log.info("recording to %s", recorder.path)
    servers = []
    for port in args.ports:
        servers.append(await asyncio.start_server(
            lambda r, w, p=port: server.serve(r, w, p), "0.0.0.0", port))
    log.info("listening on %s (host %s)", ", ".join(map(str, args.ports)), args.host)
    try:
        await asyncio.gather(*(s.serve_forever() for s in servers))
    finally:
        for (component, command), count in sorted(server.unhandled.items()):
            log.info("unhandled: %s command %#x x%d", component_name(component), command, count)
        if recorder:
            recorder.close()


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
