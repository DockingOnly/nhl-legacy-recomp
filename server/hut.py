"""Hockey Ultimate Team (Blaze CardHouse, component 0x864) on the local server.

EA kept everything HUT has on its server: the coins, the cards, the squads. This module plays
that part and keeps each player's HUT in a JSON file on this PC (one entry per XUID), so the
progress is local.

Message layouts come from the game (tools/blaze_tdf.py, out/hut-spike/cardhouse.txt), command
numbers from its getCommandName (tools/blaze_commands.py 82FCDF90). What the game sends when
HUT opens, in order (run 30, 2026-12-14): login, SquadList, gamerGetInfo, deckInfo, createPack
(pack type 1), gamerSetInfo, getConfig, userReliabilityInfo, staffBonus, then
stickerBookSearch, SquadSave and SquadList.

List element types come from the game's constructors (tools/blaze_lists.py,
out/hut-spike/cardhouse-lists.txt). A member a reply leaves out keeps its default.
"""

from __future__ import annotations

import json
import logging
import threading
from pathlib import Path
from typing import Any, Callable

from blaze.tdf import INT, STRUCT, Field, i, lst, s, struct
from clock import now

log = logging.getLogger("nhl.hut")

CARD_HOUSE = 0x864
COMMANDS = {
    0x0001: "poke", 0x0002: "debugGetRandomCards", 0x0003: "debugCard",
    0x0004: "debugCreateCards", 0x0065: "login", 0x0066: "logout", 0x0067: "gamerSetInfo",
    0x0068: "gamerGetInfo", 0x0069: "webLogin", 0x006A: "getConfig", 0x006C: "resetUser",
    0x00CB: "timerEvent", 0x012D: "deckInfo", 0x012E: "updateCredits", 0x012F: "completion",
    0x0130: "moveCard", 0x0131: "playGame", 0x0132: "playedGameReward", 0x0133: "assignCards",
    0x0134: "storePlayAFriendGame", 0x0135: "getFriendHistory", 0x0136: "getFriendGameList",
    0x0137: "changePlayerInjury", 0x0138: "getPersistenceInfo", 0x0191: "createPack",
    0x0192: "viewCards", 0x0193: "discardCard", 0x0194: "consumeCard", 0x0195: "applyCard",
    0x0196: "changePlayers", 0x0197: "stickerBookCard", 0x0198: "staffBonus",
    0x0199: "applySalaryCap", 0x019A: "SetSpecialReward", 0x019B: "removeCard",
    0x02BD: "isStart", 0x02BE: "isSearch", 0x02BF: "isViewTrade", 0x02C0: "isOfferTrade",
    0x02C1: "isGetOffers", 0x02C2: "isAdminOffer", 0x02C3: "SquadLoad", 0x02C4: "SquadSave",
    0x02C5: "SquadList", 0x02C6: "SquadRename", 0x02C7: "SquadLoadActive",
    0x02C8: "SquadDelete", 0x02C9: "SquadSearch", 0x0320: "stickerBookStats2",
    0x0321: "stickerBookStats", 0x0322: "stickerBookSearch", 0x0323: "activateCard",
    0x0324: "isWatchList", 0x0325: "isWatchTrade", 0x0326: "isRemoveWatch",
    0x0327: "storeGetPackGroups", 0x0328: "storeGetPackTypes", 0x0329: "storeRefresh",
    0x032A: "storePackQuantities", 0x032B: "storeConsumePack", 0x032C: "isWatchRemoveGlow",
    0x032D: "storeCheckEntitlement", 0x032E: "cardsRefresh", 0x032F: "configRefresh",
    0x0330: "getHutUserInfo", 0x0331: "getDailyRewardsInfo", 0x0332: "storePackRewards",
    0x0385: "tournamentList", 0x0386: "tournamentRefresh", 0x0387: "tournamentSaveData",
    0x0388: "tournamentLoadData", 0x0389: "tournamentCreateTrophyCard", 0x038A: "trnmntsList",
    0x038B: "trnmntDetails", 0x038C: "trnmntEligibility", 0x038D: "trnmntGames",
    0x038E: "trnmntStart", 0x038F: "trnmntGamePlayed", 0x0390: "trnmntStatus",
    0x0391: "trnmntCategories", 0x0392: "trnmntEnter", 0x0393: "trnmntGameStarted",
    0x0394: "trnmntsUpcoming", 0x03E6: "debugChangeTournamentDB",
    0x03E7: "debugTournamentListDB", 0x03E8: "matchRegisterStart",
    0x03E9: "matchRegisterFinish", 0x03EA: "userReliabilityInfo", 0x03EB: "purchaseInfo",
    0x044D: "getGameRewards",
}

STARTING_CREDITS = 1000  # EA's starting coins aren't in the game; a placeholder
# Util user settings a new player starts with (userSettingsLoad/Save, keyed by name).
DEFAULT_UTIL_SETTINGS = {"FirstTimeFlag": "0"}
SQUAD_PLAYERS, SQUAD_LINES = 20, 59  # SquadSave's PLRS and LINE lengths (run 30)
NO_CARD = -1


def fields_to_json(fields: list[Field]) -> dict[str, Any]:
    """A decoded request as plain JSON: structs become objects, struct lists lists of them."""
    out: dict[str, Any] = {}
    for f in fields:
        if f.type == STRUCT and isinstance(f.value, list):
            out[f.tag] = fields_to_json(f.value)
        elif isinstance(f.value, list) and f.value and isinstance(f.value[0], list):
            out[f.tag] = [fields_to_json(v) for v in f.value]
        else:
            out[f.tag] = f.value
    return out


def field(fields: list[Field], tag: str, default=None):
    for f in fields:
        if f.tag == tag:
            return f.value
    return default


def ordered(fields: list[Field]) -> list[Field]:
    """Members in tag order: the game's decoder walks its member table in that order."""
    return sorted(fields, key=lambda f: f.tag)


def xuid_key(xuid: int) -> str:
    """A player's key in the saves: the XUID in hex (the request's XUID is signed)."""
    return f"{xuid & 0xFFFFFFFFFFFFFFFF:016X}"


class Store:
    """Every player's HUT, keyed by XUID, in one JSON file written after each change.

    Util's user settings (userSettingsSave/Load, outside HUT: the tutorial's "never show
    again", for one) are kept here too, under "util_settings", so they last between runs.
    """

    def __init__(self, path: Path):
        self.path = path
        self.lock = threading.Lock()
        self.data: dict[str, Any] = {"version": 1, "users": {}}
        if path.exists():
            self.data = json.loads(path.read_text(encoding="utf-8"))
            log.info("HUT saves: %s (%d players)", path, len(self.data["users"]))

    def user(self, xuid: int) -> dict[str, Any]:
        users = self.data["users"]
        key = xuid_key(xuid)
        if key not in users:
            users[key] = {
                "created": now(),
                "credits": STARTING_CREDITS,
                "versions": {"VGEN": 1, "VESC": 1, "VUNA": 1},
                "gamer_info": None,     # GamerInfo as the game last sent it (gamerSetInfo)
                "cards": [],            # CardData members as JSON
                "next_card_id": 1,
                "squads": [],           # SquadSave requests as JSON, with their SQID
                "next_squad_id": 1,
                "active_squad": 0,
                "packs_opened": [],     # pack types createPack gave out
            }
            log.info("HUT: new player %s", key)
        return users[key]

    def util_settings(self, xuid: int) -> dict[str, str]:
        """The player's Util user settings (name -> text), made from the defaults if new."""
        every = self.data.setdefault("util_settings", {})
        return every.setdefault(xuid_key(xuid), dict(DEFAULT_UTIL_SETTINGS))

    def save(self) -> None:
        with self.lock:
            self.path.parent.mkdir(parents=True, exist_ok=True)
            tmp = self.path.with_suffix(".tmp")
            tmp.write_text(json.dumps(self.data, indent=1), encoding="utf-8")
            tmp.replace(self.path)


class Hut:
    """CardHouse handlers for one connection: request fields in, reply fields out."""

    def __init__(self, store: Store, user_id: int, who: Callable[[], tuple[int, str]]):
        self.store, self.user_id, self.who = store, user_id, who

    def handlers(self) -> dict[int, Callable[[list[Field]], list[Field]]]:
        return {0x65: self.login, 0x66: self.logout, 0x67: self.gamer_set_info,
                0x68: self.gamer_get_info, 0x6A: self.get_config, 0x12D: self.deck_info,
                0x191: self.create_pack, 0x198: self.staff_bonus, 0x2C3: self.squad_load,
                0x2C4: self.squad_save, 0x2C5: self.squad_list,
                0x2C7: self.squad_load_active, 0x322: self.sticker_book_search,
                0x330: self.get_hut_user_info, 0x3EA: self.user_reliability_info}

    @property
    def user(self) -> dict[str, Any]:
        return self.store.user(self.who()[0])

    def version_info(self, tag: str = "VER") -> Field:
        v = self.user["versions"]
        return struct(tag, [i("VESC", v["VESC"]), i("VGEN", v["VGEN"]), i("VUNA", v["VUNA"])])

    def bump(self, *which: str) -> None:
        for name in which or ("VGEN",):
            self.user["versions"][name] += 1

    # --- session ------------------------------------------------------------------------

    def login(self, request: list[Field]) -> list[Field]:
        """LoginResponse: the user's id (every later request carries it), name and the time."""
        xuid, gamertag = self.who()
        user = self.user
        info = user["gamer_info"] or {}
        self.store.save()
        return ordered([i("UID", self.user_id), s("NAME", gamertag),
                        s("ABBR", info.get("TMAB", "")), i("TNOW", now()),
                        i("BNUS", 0), i("CONS", 0), i("RWRD", 0)])

    def logout(self, request: list[Field]) -> list[Field]:
        return []

    def gamer_get_info(self, request: list[Field]) -> list[Field]:
        """GamerGetInfoResponse: the GamerInfo the game saved last (empty for a new player)."""
        info = self.user["gamer_info"]
        reply = [i("UID", self.user_id), i("CONS", 0)]
        if info:
            reply.append(struct("INFO", gamer_info_fields(info)))
        return ordered(reply)

    def gamer_set_info(self, request: list[Field]) -> list[Field]:
        info = field(request, "INFO")
        if info is not None:
            self.user["gamer_info"] = fields_to_json(info)
            self.store.save()
        return []

    def get_config(self, request: list[Field]) -> list[Field]:
        """GetConfigResponse: CFGL is a list of 64-bit integers whose meaning isn't known yet."""
        return []

    def get_hut_user_info(self, request: list[Field]) -> list[Field]:
        info = self.user["gamer_info"] or {}
        return ordered([i("UID", self.user_id), s("TMNM", info.get("NAME", "")),
                        s("TMAB", info.get("TMAB", ""))])

    def user_reliability_info(self, request: list[Field]) -> list[Field]:
        """UserReliabilityInfoResponse: a player who never quits."""
        return ordered([i("UID", self.user_id), i("REL", 100), i("DISC", 0), i("MFI", 0),
                        i("MST", 0), i("OID", self.user_id)])

    def staff_bonus(self, request: list[Field]) -> list[Field]:
        return []

    # --- cards --------------------------------------------------------------------------

    def deck_info(self, request: list[Field]) -> list[Field]:
        """DeckInfoResponse: versions, coins (GEN.CRED) and the player's cards (UCDL)."""
        user = self.user
        return ordered([i("UID", self.user_id), self.version_info(),
                        struct("GEN", [i("CRED", user["credits"])]),
                        lst("UCDL", STRUCT, [card_fields(c) for c in user["cards"]])])

    def create_pack(self, request: list[Field]) -> list[Field]:
        """CreatePackResponse. No card catalog yet, so the pack is empty."""
        pack_type = field(request, "PTYP", 0)
        user = self.user
        user["packs_opened"].append(pack_type)
        cards: list[dict[str, Any]] = []
        self.bump("VGEN")
        self.store.save()
        log.info("HUT: pack type %d -> %d cards", pack_type, len(cards))
        return ordered([i("NUM", len(cards)), i("PKTY", pack_type), self.version_info(),
                        lst("CDAT", STRUCT, [card_fields(c) for c in cards])])

    def sticker_book_search(self, request: list[Field]) -> list[Field]:
        """StickerBookSearchResponse: the player's cards (SRES, CardData), NUMR at most.

        Filters (position, team, league, ...) aren't applied yet.
        """
        start, count = field(request, "STRT", 0) or 0, field(request, "NUMR", 100) or 100
        cards = self.user["cards"][start:start + count]
        return [lst("SRES", STRUCT, [card_fields(c) for c in cards])]

    # --- squads -------------------------------------------------------------------------

    def squad_list(self, request: list[Field]) -> list[Field]:
        """SquadListResponse: SquadInfo per squad and the active one."""
        user = self.user
        squads = [ordered([i("SQID", q["SQID"]), s("SQNM", q.get("NAME", "")),
                           i("RTNG", q.get("RTNG", 0)), i("CHEM", q.get("CHEM", 0)),
                           i("FORM", q.get("FORM", 0))]) for q in user["squads"]]
        return ordered([lst("SQDS", STRUCT, squads), i("ACTV", user["active_squad"])])

    def squad_save(self, request: list[Field]) -> list[Field]:
        """SquadSave: SQID 0 makes a new squad (the first becomes active); else replaces it."""
        user = self.user
        squad = fields_to_json(request)
        squad_id = squad.get("SQID", 0)
        existing = next((q for q in user["squads"] if q["SQID"] == squad_id), None)
        if squad_id == 0 or existing is None or squad.get("COPY"):
            squad_id = user["next_squad_id"]
            user["next_squad_id"] += 1
            squad["SQID"] = squad_id
            user["squads"].append(squad)
        else:
            squad["SQID"] = squad_id
            existing.clear()
            existing.update(squad)
        if not user["active_squad"]:
            user["active_squad"] = squad_id
        self.store.save()
        log.info("HUT: squad %d saved (%d squads)", squad_id, len(user["squads"]))
        return [i("SQID", squad_id)]

    def squad_load(self, request: list[Field]) -> list[Field]:
        """SquadLoadResponse for the squad asked for (or the active one)."""
        return self.squad_fields(field(request, "SQID", 0) or self.user["active_squad"])

    def squad_load_active(self, request: list[Field]) -> list[Field]:
        """SquadLoadActiveResponse: the active squad (SQAD, a SquadLoadResponse) and its cards."""
        user = self.user
        squad = self.squad(user["active_squad"])
        return ordered([i("TUID", field(request, "TUID", self.user_id) or self.user_id),
                        struct("SQAD", self.squad_fields(user["active_squad"])),
                        lst("ACTV", STRUCT, [card_fields(c) for c in self.squad_cards(squad)])])

    def squad(self, squad_id: int) -> dict[str, Any] | None:
        return next((q for q in self.user["squads"] if q["SQID"] == squad_id), None)

    def squad_cards(self, squad: dict[str, Any] | None) -> list[dict[str, Any]]:
        """The squad's cards (PLRS holds card ids; empty slots are junk such as 0xBEBE...)."""
        if not squad:
            return []
        cards = {c["CID"]: c for c in self.user["cards"]}
        return [cards[cid] for cid in squad.get("PLRS", []) if cid in cards]

    def squad_fields(self, squad_id: int) -> list[Field]:
        """SquadLoadResponse: name, ratings, lines and the players' CardData (PLRS)."""
        q = self.squad(squad_id)
        if q is None:
            return [i("UID", self.user_id)]
        return ordered([i("UID", self.user_id), i("SQID", q["SQID"]), s("NAME", q.get("NAME", "")),
                        i("RTNG", q.get("RTNG", 0)), i("CHEM", q.get("CHEM", 0)),
                        i("FORM", q.get("FORM", 0)), i("ROFF", q.get("ROFF", 0)),
                        i("RDEF", q.get("RDEF", 0)), i("RGK", q.get("RGK", 0)),
                        lst("LINE", INT, q.get("LINE", [NO_CARD] * SQUAD_LINES)),
                        lst("PLRS", STRUCT, [card_fields(c) for c in self.squad_cards(q)])])


def gamer_info_fields(info: dict[str, Any]) -> list[Field]:
    """GamerInfo back from JSON: strings and integers, as the game sent them."""
    out = []
    for tag, value in info.items():
        out.append(s(tag, value) if isinstance(value, str) else i(tag, int(value)))
    return ordered(out)


CARD_INT_TAGS = ("ARTI CAID CDST CDTP CID CTCY DBID FORM FREE FTNS GRAD HAND INJG INJT JERO "
                 "JERS MORL OWNR POSI PRIC PTID RARE RTNG SCAP STYL SUB TIME TMID TRDR TRUD UID "
                 "USRE").split()


def card_fields(card: dict[str, Any]) -> list[Field]:
    """CardData from JSON: its integer members (its lists come later)."""
    return ordered([i(tag, int(card[tag])) for tag in CARD_INT_TAGS if tag in card])
