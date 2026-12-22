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

The deck (M7's slice, docs/hut/slice.md): when a `deck.json` sits beside the saves file
(scripts/roster/hut-deck.py writes it from the active roster on this PC), a new player starts
with its cards, and its opponent squad is what SquadSearch and SquadLoad hand out for a match
against the CPU. Cards are docs/hut/carddata.md's minimal card.
"""

from __future__ import annotations

import json
import logging
import threading
from pathlib import Path
from typing import Any, Callable

from blaze.tdf import INT, STRING, STRUCT, Field, i, lst, s, struct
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
# The opponent squad (deck.json's): a user id and squad id of its own, and card ids far from
# the player's.
# The opponent's SQID must be 1-127: the game cuts it to a signed 8 bits when it sends
# SquadLoad (extsb at 82FA31E0 and 82F9730C; run b2 got 9001 back as 41).
OPPONENT_UID, OPPONENT_SQUAD, OPPONENT_FIRST_CID = 1000002, 101, 900001
# getConfig's CFGL: 144 numbers the game works its coin rewards out with. With none, every
# reward is 0. These are our own numbers for the ones whose use is known (docs/hut/slice.md);
# the rest stay 0. A `config.json` beside the saves ({"cfgl": {"27": 100, ...}}) overrides them.
CONFIG_VALUES = 144
CONFIG = {
    # bonus i: coins each at 27+2i, the most that count at 28+2i
    27: 150, 28: 1, 29: 30, 30: 6, 31: 2, 32: 50, 33: 2, 34: 25, 35: 2, 36: 25, 37: 5, 38: 40,
    39: 5, 40: 40, 41: 3, 42: 60, 43: -20, 44: 6, 45: -2, 46: 25, 47: -4, 48: 20, 49: -4, 50: 20,
    # the difficulty multipliers in tenths, Amateur to Legendary
    82: 5, 83: 7, 84: 9, 85: 11, 86: 13,
    125: 100,  # % chance the starting goalie plays (0: always the backup, a reading)
    127: 10,   # the most games a goalie stays tired
}
# The player's team until the game saves a name: GamerInfo's NAME (13 characters at most) and TMAB
# (3). They name the player's side on the scoreboard, which was blank with both empty (run b4).
TEAM_NAME, TEAM_ABBR = "Ultimate Team", "HUT"
# The active items' cards (SquadLoadActive's ACTV) are numbered from here.
ACTIVE_FIRST_CID = 800000001
# A squad's LINE: 59 slots, each the PLRS index of its player (-1 empty), in the order of the
# squad the game built itself at HUT's entry (slice run a1): four forward lines (LW, C, RW),
# three pairs (LD, RD), two power-play units of five, two 4-on-5 power-play units, two 4-man and
# two 3-man penalty kills, the two goalies, two extra attackers, five shooters. The roster's
# line slots (exhibitionrostertable) without overtime's 12, in that order.
LINE_SLOTS = ([f"l{n}{p}" for n in range(1, 5) for p in ("lw", "c", "rw")]
              + [f"l{n}{p}" for n in range(1, 4) for p in ("ld", "rd")]
              + [f"pp{u}{p}" for u in (1, 2) for p in ("lw", "c", "rw", "ld", "rd")]
              + [f"pp4_{u}{p}" for u in (1, 2) for p in ("c", "lw", "ld", "rd")]
              + [f"pk4_{u}{p}" for u in (1, 2) for p in ("c", "lw", "ld", "rd")]
              + [f"pk3_{u}{p}" for u in (1, 2) for p in ("c", "ld", "rd")]
              + ["g1", "g2", "x1", "x2"] + [f"s{n}" for n in range(1, 6)])
assert len(LINE_SLOTS) == SQUAD_LINES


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
        # The hand-made deck (scripts/roster/hut-deck.py), beside the saves file.
        self.deck: dict[str, Any] = {}
        deck = path.parent / "deck.json"
        if deck.exists():
            self.deck = json.loads(deck.read_text(encoding="utf-8"))
            log.info("HUT deck: %s (%d cards, opponent %d cards)", deck,
                     len(self.deck.get("cards", [])),
                     len(self.deck.get("opponent", {}).get("cards", [])))

        self.config: dict[int, int] = {}
        config = path.parent / "config.json"
        if config.exists():
            cfgl = json.loads(config.read_text(encoding="utf-8"))["cfgl"]
            self.config = {int(k): int(v) for k, v in cfgl.items()}
            log.info("HUT config: %s (%d values)", config, len(self.config))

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
        user = users[key]
        if self.deck.get("cards") and not user.get("deck_seeded"):
            # A player with no deck yet gets the hand-made one's cards.
            for card in self.deck["cards"]:
                card = {k: v for k, v in card.items() if k in CARD_TAGS}
                card["CID"] = user["next_card_id"]
                # Straight into the collection (the sticker book). Sent as unassigned (UCDL),
                # HUT's entry showed them as an opened pack, put them in the sticker book
                # itself, built a squad and then ended on "An Error has occurred" every time
                # (slice runs a3, a4). Placed, the game builds its squad from stickerBookSearch.
                card["CDTP"] = STICKER_BOOK
                user["next_card_id"] += 1
                user["cards"].append(card)
            user["deck_seeded"] = self.deck.get("roster", True)
            log.info("HUT: player %s gets the deck's %d cards", key, len(self.deck["cards"]))
            if not user["squads"]:
                # With the cards placed and no squad, the game built one itself, but with no
                # defencemen and every line slot empty (LINE all -1, slice run a8). So the
                # player starts with a squad built here, the way the game builds its own.
                squad = starting_squad(user["cards"])
                squad["SQID"] = user["next_squad_id"]
                user["next_squad_id"] += 1
                user["squads"].append(squad)
                user["active_squad"] = squad["SQID"]
        user.setdefault("matches", [])
        user.setdefault("next_match_id", 1)
        return user

    def opponent(self) -> dict[str, Any] | None:
        """The deck's opponent squad, its cards numbered from OPPONENT_FIRST_CID."""
        opp = self.deck.get("opponent")
        if not opp or not opp.get("cards"):
            return None
        if "squad" not in opp:
            cards = []
            # PLRS entry n is dressed slot n: 18 skaters, then the 2 goalies. With a skater at
            # 18 or 19 SELECT TEAMS says the team "does not have a valid roster" (run b2).
            skaters = [c for c in opp["cards"] if c["POSI"] != 5][:18]
            goalies = [c for c in opp["cards"] if c["POSI"] == 5][:2]
            for n, card in enumerate(skaters + goalies):
                card = dict(card)
                card["CID"] = OPPONENT_FIRST_CID + n
                cards.append(card)
            lines = [NO_CARD] * SQUAD_LINES
            for n, card in enumerate(cards):
                for slot in card.get("slots", []):
                    if slot in LINE_SLOTS:
                        lines[LINE_SLOTS.index(slot)] = n
            rating = round(sum(c["RTNG"] for c in cards) / len(cards))
            opp["squad"] = {"cards": cards, "LINE": lines, "RTNG": rating}
        return opp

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
                0x131: self.play_game, 0x132: self.played_game_reward,
                0x137: self.change_player_injury,
                0x191: self.create_pack, 0x133: self.assign_cards, 0x196: self.change_players,
                0x198: self.staff_bonus,
                0x2C3: self.squad_load, 0x2C4: self.squad_save, 0x2C5: self.squad_list,
                0x2C7: self.squad_load_active, 0x2C9: self.squad_search,
                0x320: self.sticker_book_stats2, 0x321: self.sticker_book_stats,
                0x322: self.sticker_book_search,
                0x330: self.get_hut_user_info, 0x3E8: self.match_register_start,
                0x3E9: self.match_register_finish, 0x3EA: self.user_reliability_info}

    def cards_out(self, cards: list[dict[str, Any]]) -> list[list[Field]]:
        return [card_fields(c, self.user_id) for c in cards]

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
        return ordered([i("UID", self.user_id), i("CONS", 0),
                        struct("INFO", gamer_info_fields(self.gamer_info()))])

    def gamer_info(self) -> dict[str, Any]:
        """The saved GamerInfo, with a name when the game has sent none: it saves NAME and TMAB
        back as empty as it got them."""
        info = dict(self.user["gamer_info"] or {})
        info["NAME"] = info.get("NAME") or TEAM_NAME
        info["TMAB"] = info.get("TMAB") or TEAM_ABBR
        return info

    def gamer_set_info(self, request: list[Field]) -> list[Field]:
        info = field(request, "INFO")
        if info is not None:
            self.user["gamer_info"] = fields_to_json(info)
            self.store.save()
        return []

    def get_config(self, request: list[Field]) -> list[Field]:
        """GetConfigResponse: CFGL, 144 64-bit integers (CONFIG above)."""
        values = [0] * CONFIG_VALUES
        for index, value in {**CONFIG, **self.store.config}.items():
            values[index] = value
        return [lst("CFGL", INT, values)]

    def get_hut_user_info(self, request: list[Field]) -> list[Field]:
        info = self.gamer_info()
        return ordered([i("UID", self.user_id), s("TMNM", info["NAME"]), s("TMAB", info["TMAB"])])

    def user_reliability_info(self, request: list[Field]) -> list[Field]:
        """UserReliabilityInfoResponse: a player who never quits."""
        return ordered([i("UID", self.user_id), i("REL", 100), i("DISC", 0), i("MFI", 0),
                        i("MST", 0), i("OID", self.user_id)])

    def staff_bonus(self, request: list[Field]) -> list[Field]:
        return []

    # --- cards --------------------------------------------------------------------------

    def deck_info(self, request: list[Field]) -> list[Field]:
        """DeckInfoResponse: versions, coins (GEN.CRED) and the unassigned cards (UCDL).

        UCDL is only the cards not yet placed (CDTP 0 or 6): HUT's entry shows them as an
        opened pack and assigns them (assignCards, to the sticker book), and when the next
        deckInfo still listed them HUT's entry ended on "An Error has occurred" (slice run
        a3). Placed cards come back through stickerBookSearch and the squad."""
        user = self.user
        return ordered([i("UID", self.user_id), self.version_info(),
                        struct("GEN", [i("CRED", user["credits"])]),
                        lst("UCDL", STRUCT, self.cards_out(unassigned(user["cards"])))])

    def create_pack(self, request: list[Field]) -> list[Field]:
        """CreatePackResponse. No card catalog yet, so packs are empty, except for cards marked
        in_pack (none are now).

        Handing the deck's 30 cards out here, as the starter pack a new player asks for at
        entry (PTYP 1), crashed the game in the callback (sub_82FB0720's second pass over CDAT,
        a read through a bad pointer; slice run a5). The deck goes out through deckInfo's UCDL
        instead, which the game shows as an opened pack."""
        pack_type = field(request, "PTYP", 0)
        user = self.user
        user["packs_opened"].append(pack_type)
        cards = [c for c in user["cards"] if c.get("in_pack")]
        for card in cards:
            del card["in_pack"]
            card["CDTP"] = 6  # unassigned until the game places it
        self.bump("VGEN")
        self.store.save()
        log.info("HUT: pack type %d -> %d cards", pack_type, len(cards))
        return ordered([i("NUM", len(cards)), i("PKTY", pack_type), self.version_info(),
                        lst("CDAT", STRUCT, self.cards_out(cards))])

    def sticker_book_search(self, request: list[Field]) -> list[Field]:
        """StickerBookSearchResponse: the player's placed cards (SRES, CardData), NUMR at most,
        from STRT. TEAM (TMID), POS (POSI) and LEAG (0 is the NHL, the deck's only league)
        filter them when 0 or more; the other filters aren't applied yet."""
        start, count = field(request, "STRT", 0) or 0, field(request, "NUMR", 100) or 100
        team, pos, league = (field(request, tag, -1) for tag in ("TEAM", "POS", "LEAG"))
        placed = [c for c in self.user["cards"] if c.get("CDTP", 0) not in UNPLACED + (ESCROW,)
                  and (team is None or team < 0 or c.get("TMID") == team)
                  and (pos is None or pos < 0 or c.get("POSI") == pos)
                  and (league is None or league <= 0)]  # every deck card is an NHL player
        cards = placed[start:start + count]
        return [lst("SRES", STRUCT, self.cards_out(cards))]

    def sticker_book_stats(self, request: list[Field]) -> list[Field]:
        """StickerBookStatsResponse: STAT, a StickerBookStats of 19 int16 counts. The player
        counts (TPLY total, BPLY/SPLY/GPLY bronze/silver/gold) are the collection's; the rest 0."""
        placed = [c for c in self.user["cards"] if c.get("CDTP", 0) not in UNPLACED]
        level = [card_level(int(c.get("RTNG", 0))) for c in placed if c.get("SUB", 0) <= 5]
        counts = dict.fromkeys("BADG BALL BPLY FITN GOAL GPLY HEAD KITC LIVT MNGR OFFT ONLT "
                               "PHYS PLYT SPLY STAD STAF TPLY TROP".split(), 0)
        counts.update(TPLY=len(level), BPLY=level.count(1), SPLY=level.count(2),
                      GPLY=level.count(3))
        return [struct("STAT", ordered([i(k, v) for k, v in counts.items()]))]

    def sticker_book_stats2(self, request: list[Field]) -> list[Field]:
        """StickerBookStats2Response: STAT (StickerBookStatResult), TTLS (StickerBookStatTotals),
        ACHV, AHST lists. Their meaning isn't known; empty lists, as demo mode answers."""
        return [lst("STAT", STRUCT, []), lst("TTLS", STRUCT, [])]

    def change_players(self, request: list[Field]) -> list[Field]:
        """ChangePlayersRequest: cards the game changed (CARD, CardData); kept by CID. After a
        match only CID, INJT, INJG, MORL, TRDR and STAT hold anything: every other member is in
        the request too, as 0 (DBID, RTNG, CDTP, USRE...), and FTNS as a constant 50 (82FDC648,
        82FC7EE0). So only CHANGED_TAGS are kept: run b4 wiped 27 cards with the rest. The
        reply's PLRS are the whole cards: the game copies them over the squad's (82FB0B88)."""
        changed = field(request, "CARD", []) or []
        cards = {c["CID"]: c for c in self.user["cards"]}
        out = []
        for fields in changed:
            new = fields_to_json(fields)
            card = cards.get(new.get("CID"))
            if card is None:
                log.warning("HUT: changePlayers for a card we don't have: %s", new.get("CID"))
                continue
            card.update({k: v for k, v in new.items() if k in CHANGED_TAGS})
            out.append(card)
        self.store.save()
        log.info("HUT: changePlayers, %d cards", len(changed))
        return ordered([i("VAL", 0), lst("PLRS", STRUCT, self.cards_out(out))])

    def assign_cards(self, request: list[Field]) -> list[Field]:
        """AssignCardsRequest: LIST of {CID, DTYP (the deck, CDTP's values), DPOS, CSTT}.
        HUT's entry sends every card to DTYP 7 (the sticker book) for a new deck."""
        moves = [fields_to_json(m) for m in field(request, "LIST", []) or []]
        cards = {c["CID"]: c for c in self.user["cards"]}
        for move in moves:
            card = cards.get(move.get("CID"))
            if card is not None:
                card["CDTP"] = move.get("DTYP", card.get("CDTP", 0))
        self.bump("VGEN")
        self.store.save()
        log.info("HUT: assignCards, %d cards", len(moves))
        return [self.version_info()]

    def change_player_injury(self, request: list[Field]) -> list[Field]:
        log.info("HUT: changePlayerInjury %s", fields_to_json(request))
        return []

    # --- matches ------------------------------------------------------------------------

    def squad_search(self, request: list[Field]) -> list[Field]:
        """SquadSearchResponse: the deck's opponent squad as the one result (RTLT)."""
        opp = self.store.opponent()
        if opp is None:
            log.warning("HUT: SquadSearch with no deck opponent; empty result")
            return []
        squad = opp["squad"]
        cards = squad["cards"]

        def mean(positions) -> int:
            r = [c["RTNG"] for c in cards if c["POSI"] in positions]
            return round(sum(r) / len(r)) if r else 0

        result = ordered([i("OID", OPPONENT_UID), i("SQID", OPPONENT_SQUAD),
                          s("TMNM", opp.get("name", "")), s("TABR", opp.get("abbr", "")),
                          i("RTNG", squad["RTNG"]), i("ROFF", mean((0, 1, 2))),
                          i("RDEF", mean((3, 4))), i("RGK", mean((5,))),
                          i("LOGO", cards[0].get("TMID", 0)),
                          i("TOPT", 0)])
        return [lst("RTLT", STRUCT, [result])]

    def opponent_squad_fields(self) -> list[Field]:
        """SquadLoadResponse for the deck's opponent."""
        opp = self.store.opponent()
        if opp is None:
            return [i("UID", OPPONENT_UID)]
        squad = opp["squad"]
        team = squad["cards"][0].get("TMID", 0)
        home, away = opp.get("jerseys", (0, 0))
        return ordered([i("UID", OPPONENT_UID), i("SQID", OPPONENT_SQUAD),
                        # The jerseys: a team index and that team's stockteamjerseys.jerseyindex.
                        i("JERH", team), i("JEHA", home), i("JERA", team), i("JEAA", away),
                        s("NAME", opp.get("name", "")), s("TMAB", opp.get("abbr", "")),
                        i("RTNG", squad["RTNG"]), i("CHEM", 0), i("FORM", 0),
                        i("LOGO", team),
                        lst("LINE", INT, squad["LINE"]),
                        lst("PLRS", STRUCT, [card_fields(c, OPPONENT_UID)
                                             for c in squad["cards"]])])

    def match_register_start(self, request: list[Field]) -> list[Field]:
        """MatchRegisterStartResponse: a match id (the game sends it back at the finish)."""
        user = self.user
        match_id = user["next_match_id"]
        user["next_match_id"] += 1
        user["matches"].append({"ID": match_id, "start": fields_to_json(request),
                                "started": now()})
        self.store.save()
        log.info("HUT: match %d registered", match_id)
        return [i("ID", match_id)]

    def match_register_finish(self, request: list[Field]) -> list[Field]:
        finish = fields_to_json(request)
        user = self.user
        match = next((m for m in user["matches"] if m["ID"] == finish.get("ID")), None)
        if match is None:
            match = {"ID": finish.get("ID")}
            user["matches"].append(match)
        match["finish"], match["finished"] = finish, now()
        self.store.save()
        log.info("HUT: match %s finished %s-%s", finish.get("ID"), finish.get("SCHO"),
                 finish.get("SCAW"))
        return [i("NUM", 0)]

    def play_game(self, request: list[Field]) -> list[Field]:
        """PlayGameResponse. STAT 1 at kickoff, STAT 2 after the match with the coins the game
        worked out itself (CRED), which go on the balance; the reply's CRED is the balance."""
        game = fields_to_json(request)
        user = self.user
        stat = game.get("STAT", 0)
        if stat == 2:
            earned = int(game.get("CRED", 0) or 0)
            user["credits"] += earned
            self.bump("VGEN")
            log.info("HUT: playGame result %s, %d coins earned, balance %d", game.get("PGMR"),
                     earned, user["credits"])
            # The game never sends the contracts back, so the server takes a game off each
            # card that dressed (kickoff's ACID).
            dressed = set(user.pop("dressed", []))
            for card in user["cards"]:
                if card["CID"] in dressed:
                    card["USRE"] = max(0, int(card.get("USRE", 0)) - 1)
        else:
            user["dressed"] = list(game.get("ACID") or [])
            log.info("HUT: playGame STAT %s", stat)
        user.setdefault("games", []).append({"time": now(), **{k: v for k, v in game.items()
                                                               if k != "ACID"}})
        self.store.save()
        return ordered([self.version_info(), i("CRED", user["credits"]), i("BNUS", 0),
                        i("TRPH", 0)])

    def played_game_reward(self, request: list[Field]) -> list[Field]:
        log.info("HUT: playedGameReward %s", fields_to_json(request))
        return []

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
        """SquadLoadResponse. Only DownloadRosterHelper sends it (commands.md): the opponent
        SquadSearch named, or Team of the Week (UID 0, SQID 0), both the deck's opponent here.
        The player's own squad if the request names the player."""
        uid, squad_id = field(request, "UID", 0) or 0, field(request, "SQID", 0) or 0
        if uid == self.user_id and squad_id != OPPONENT_SQUAD:
            return self.squad_fields(squad_id or self.user["active_squad"])
        log.info("HUT: SquadLoad UID %d SQID %d -> the deck's opponent", uid, squad_id)
        return self.opponent_squad_fields()

    def squad_load_active(self, request: list[Field]) -> list[Field]:
        """SquadLoadActiveResponse: the active squad (SQAD, a SquadLoadResponse) and its cards."""
        user = self.user
        squad = self.squad(user["active_squad"])
        # ACTV isn't the squad's players: with them there, HUT's entry ended on "An Error has
        # occurred" as the game looked for a card background that doesn't exist (slice run a1).
        # It is the active items: the player's logo and jerseys (active_items).
        return ordered([i("TUID", field(request, "TUID", self.user_id) or self.user_id),
                        struct("SQAD", self.squad_fields(user["active_squad"])),
                        lst("ACTV", STRUCT, [card_fields(c, self.user_id)
                                             for c in active_items(self.store.deck.get("team"))])])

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
                        lst("PLRS", STRUCT, self.cards_out(self.squad_cards(q)))])


def active_items(team: dict[str, Any] | None) -> list[dict[str, Any]]:
    """The logo, home jersey and away jersey cards of deck.json's "team" (index, jerseys).

    With none the game takes logo 0 and jersey 0, Anaheim's. SUB is the item (13 logo, 11
    jersey), STAT[0] its number (the team's index; the team's stockteamjerseys.jerseyindex) and
    STAT[3] its place (1 logo, 2 home, 3 away). Five at most: the game copies the list into room
    for five without a check."""
    if not team:
        return []
    home, away = team["jerseys"]
    items = [(13, 100, team["index"], 1), (11, 101, home, 2), (11, 102, away, 3)]
    return [{"CID": ACTIVE_FIRST_CID + n, "DBID": ACTIVE_FIRST_CID + n & 0xFFFFFF, "SUB": sub,
             "CDST": cdst, "CDTP": 4, "GRAD": 1, "TMID": team["index"],
             "STAT": [number, 0, 0, place, 0]}
            for n, (sub, cdst, number, place) in enumerate(items)]


def gamer_info_fields(info: dict[str, Any]) -> list[Field]:
    """GamerInfo back from JSON: strings and integers, as the game sent them."""
    out = []
    for tag, value in info.items():
        out.append(s(tag, value) if isinstance(value, str) else i(tag, int(value)))
    return ordered(out)


CARD_INT_TAGS = ("ARTI CAID CDST CDTP CID CTCY DBID FORM FREE FTNS GRAD HAND INJG INJT JERO "
                 "JERS MORL OWNR POSI PRIC PTID RARE RTNG SCAP STYL SUB TIME TMID TRDR TRUD UID "
                 "USRE").split()
# CardData's lists and their element types (docs/hut/carddata.md): ATTR, STAT and TRNG are
# 32-bit integers, STRD strings, AIAT AiBoostPair structs {ATID, ABVL}.
CARD_LIST_TAGS = {"ATTR": INT, "STAT": INT, "TRNG": INT, "STRD": STRING, "AIAT": STRUCT}
CARD_TAGS = set(CARD_INT_TAGS) | set(CARD_LIST_TAGS)
CHANGED_TAGS = {"INJT", "INJG", "MORL", "TRDR", "STAT"}  # what changePlayers really brings


# CDTP, the deck a card is in (enum table 0x8210C700): 1 squad, 5 escrow, 6 unassigned, 7 the
# sticker book (the collection). The deck's cards start at 0, not placed yet.
UNPLACED, ESCROW, STICKER_BOOK = (0, 6), 5, 7
SQUAD_CARDS = 31  # the game's own SquadSave: 20 dressed, then up to 7 reserves, then 0s


def starting_squad(cards: list[dict[str, Any]]) -> dict[str, Any]:
    """A SquadSave (as JSON) from the player's cards, in the layout the game's own has (slice
    run a4): PLRS holds card ids, the 20 dressed first (4 C, LW, RW; 3 LD, RD; 2 G, best
    first) and up to 7 reserves; LINE indexes PLRS by LINE_SLOTS. The first line's forwards
    and the first pair go on PP1, the second's on PP2; the C, RW and pair of the first two
    units kill penalties and play 4 on 4; the first line's LW and C are the extra attackers
    and they, the RW and the first pair shoot."""
    by_pos: dict[int, list[dict[str, Any]]] = {}
    for card in sorted(cards, key=lambda c: -int(c.get("RTNG", 0))):
        if card.get("SUB", 0) <= 5:
            by_pos.setdefault(card.get("POSI", 0), []).append(card)
    pick = {pos: by_pos.get(pos, []) for pos in range(6)}
    C, LW, RW, LD, RD, G = range(6)
    dressed = {C: 4, LW: 4, RW: 4, LD: 3, RD: 3, G: 2}
    order: list[dict[str, Any]] = []
    index: dict[str, int] = {}

    def put(slot: str, card: dict[str, Any] | None) -> None:
        if card is None:
            return
        if card not in order:
            order.append(card)
        index[slot] = order.index(card)

    def nth(pos: int, n: int) -> dict[str, Any] | None:
        return pick[pos][n] if n < len(pick[pos]) and n < dressed[pos] else None

    for n in range(4):
        put(f"l{n + 1}lw", nth(LW, n)); put(f"l{n + 1}c", nth(C, n)); put(f"l{n + 1}rw", nth(RW, n))
    for n in range(3):
        put(f"l{n + 1}ld", nth(LD, n)); put(f"l{n + 1}rd", nth(RD, n))
    put("g1", nth(G, 0)); put("g2", nth(G, 1))
    for u in (1, 2):
        lw, c, rw, ld, rd = (nth(LW, u - 1), nth(C, u - 1), nth(RW, u - 1), nth(LD, u - 1),
                             nth(RD, u - 1))
        for slot, card in (("lw", lw), ("c", c), ("rw", rw), ("ld", ld), ("rd", rd)):
            put(f"pp{u}{slot}", card)
        for unit in ("pp4_", "pk4_"):
            for slot, card in (("c", c), ("lw", rw), ("ld", ld), ("rd", rd)):
                put(f"{unit}{u}{slot}", card)
        for slot, card in (("c", c), ("ld", ld), ("rd", rd)):
            put(f"pk3_{u}{slot}", card)
    for slot, card in (("x1", nth(LW, 0)), ("x2", nth(C, 0)), ("s1", nth(LW, 0)),
                       ("s2", nth(C, 0)), ("s3", nth(RW, 0)), ("s4", nth(LD, 0)),
                       ("s5", nth(RD, 0))):
        put(slot, card)
    reserves = [c for pos in range(6) for c in pick[pos][dressed[pos]:] if pos != G]
    plrs = [c["CID"] for c in order] + [c["CID"] for c in reserves[:SQUAD_CARDS - 24]]
    plrs = (plrs + [0] * SQUAD_CARDS)[:SQUAD_CARDS]
    lines = [index.get(slot, NO_CARD) for slot in LINE_SLOTS]

    def mean(group: list[dict[str, Any]]) -> int:
        return round(sum(int(c.get("RTNG", 0)) for c in group) / len(group)) if group else 0

    skaters = [c for c in order if c.get("POSI") != G]
    return {"CHEM": 0, "COPY": 0, "FORM": 0, "LINE": lines, "MNGR": 0, "NAME": "",
            "PLRS": plrs, "PTNT": 0, "RTNG": mean(order),
            "ROFF": mean([c for c in skaters if c.get("POSI") in (C, LW, RW)]),
            "RDEF": mean([c for c in skaters if c.get("POSI") in (LD, RD)]),
            "RGK": mean([c for c in order if c.get("POSI") == G]), "SLRY": 0}


def unassigned(cards: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """Cards not placed yet, without those still waiting in the starter pack."""
    return [c for c in cards if c.get("CDTP", 0) in UNPLACED and not c.get("in_pack")]


def card_level(rating: int) -> int:
    """GRAD for a player card: 1 bronze, 2 silver, 3 gold (the game's tiers, sub_82F98EA8)."""
    return 1 if rating <= 64 else 2 if rating <= 74 else 3


def card_fields(card: dict[str, Any], uid: int | None = None) -> list[Field]:
    """CardData from JSON: integer members and lists; UID is the owner's when given.

    A player card (SUB 0-5) needs GRAD 1-3: the card's art is player_backgrounds/common_<GRAD>
    (or rare_), and with 0 the game finds no art and HUT's entry ends on "An Error has
    occurred" (slice runs a1, a2). It is worked out from RTNG when a card has none."""
    if card.get("SUB", 0) <= 5 and not card.get("GRAD") and card.get("RTNG"):
        card = dict(card, GRAD=card_level(int(card["RTNG"])))
    out = [i(tag, int(card[tag])) for tag in CARD_INT_TAGS if tag in card and tag != "UID"]
    if uid is not None or "UID" in card:
        out.append(i("UID", uid if uid is not None else int(card["UID"])))
    for tag, element in CARD_LIST_TAGS.items():
        values = card.get(tag)
        if values is None:
            continue
        if element == STRUCT:
            values = [ordered([i("ABVL", int(v.get("ABVL", 0))), i("ATID", int(v.get("ATID", 0)))])
                      for v in values]
        elif element == STRING:
            values = [str(v) for v in values]
        else:
            values = [int(v) for v in values]
        out.append(lst(tag, element, values))
    return ordered(out)
