# CardData: what each member means (M7, W1-A)

`Blaze::CardHouse::CardData` is the card the server sends (37 members, member table `0x83A62FE8`).
This is what the game does with each member, read from the recompiled code. Static work only; no
run was made. Addresses are guest addresses (`sub_XXXXXXXX` in `generated/default`).

**How sure:** *high* = read straight from the code that uses it; *medium* = one use read, the
meaning taken from the name of the screen property it feeds; *guess* = said so.

Scratch: `out/hut-w1a/` (a capstone listing of the code, `disf.txt`, with each line tagged by
its function; `fn.sh ADDR` prints a function; `w1a_hash.py` turns the game's database hashes into
table and field names, after W1-C's `dghash.py`).

## The short answer

- **A card is a roster player.** `DBID & 0xFFFFFF` is `exhibitionplayers.playerid`. The match
  looks the player up by it and plays him with **his roster ratings**, plus the card's
  per-rating boosts (`AIAT`). `ATTR`, `RTNG` and the names are only what the card screens show.
- **`PTID` and `TMID` are team indexes** (`exhibitionteams.index`): `TMID` the team now,
  `PTID` the original team. Neither is a player id.
- **`SUB` is what kind of card it is.** For a player card it is his position (0-5), the same
  code as `POSI`.
- **`CDTP` is not the card kind.** It is the deck the card is in (squad, unassigned, ...).

## The path a card takes

1. **CardData to a flat record** (0x260 bytes): `sub_82FAAC00` (full copy) and `sub_82FAA548`
   (update). Every response handler that carries cards calls it (`sub_82FAB248`,
   `sub_82FACC40`, `sub_82FB01B0`, ...).
2. **Record to a card struct** (0x340 bytes): `sub_82F991C8`. It splits `DBID`, works out the
   card's category from `SUB` (`sub_82FCA9C0`) and copies the members that category uses.
   A card whose `CID` is 0 or less is left empty.
3. **Struct to a card object:** the card deck (`CardDeck`, at HUT manager `+0x1C6C`, vtable
   `0x82103028`) makes one per card, keyed by `CID` (`sub_82FB7728`). A player card is a
   0x360-byte object (constructor `sub_82F9E0D0`, vtable `0x821017E0`) holding the struct at
   `+8`. Its post-create method (`sub_82FAD918`) looks the player up in the roster.
4. **Card object to screens:** the property builders (`sub_82F83690`, `sub_82F78EA0`,
   `sub_82F79110`, `sub_82F7D8A8`) read the object through small accessors (listed per member
   below).
5. **Card object to a match player:** see "How a card becomes a match player".

## Members

Offsets are in the CardData object (vtable at 0). "Struct" is the 0x340-byte card struct; "obj"
is the player card object (struct + 8).

| Tag | Off | Type | Meaning | Roster source | How sure | Evidence |
| --- | --- | --- | --- | --- | --- | --- |
| `UID` | +8 | id (64-bit) | The owner's user id. The client doesn't keep it (the record's copy is zeroed). | - | medium | `sub_82FAAC00` stores 0 at record+8 |
| `CID` | +16 | id (64-bit) | The card's own unique id. Key of the card deck and of squads/lineups. Must be > 0, or the card is dropped. | - | high | `sub_82F991C8` (`ble` on CID), `sub_82F74AA8` (UUID_LOWER/UPPER), lineup copy `sub_82FCB168` |
| `CDTP` | +24 | enum | The deck the card is in: 0 invalid, 1 squad, 2 training, 3 gameplay, 4 active, 5 escrow, 6 unassigned, 7 sticker book, 8 inbox, 9 general (enum table `0x8210C700`). Kept in the record (+0x18), not in the card struct. | - | high (values), guess (use) | enum table; `sub_82FAAC00` |
| `DBID` | +28 | int32 | The card's asset id. Bits 0-23: the player's id. Bits 24-27: a sub-version (struct +0x4E, use not found). Bits 28-30: special edition (struct +0x4C): 0 normal, 1 three-star, 2 legend, 3 all-star, 4 winter classic, 5 Stanley Cup, 6 Movember, 7 Hockey Fights Cancer (the `*_CARD` and `REVISION_TYPE` properties). Non-player cards use their own asset ids. | `exhibitionplayers.playerid` = `DBID & 0xFFFFFF` | high | `sub_82F991C8`; `sub_82F98DC8` (ASSET_ID); `sub_82B19F50` (select `index` from `exhibitionplayers` where `playerid` = it) |
| `TIME` | +32 | int32 | When the card was issued (a time stamp; the card's DATE_ISSUED). | - | medium | struct +0x27C, `sub_82F98F08` -> `sub_82F7D8A8` |
| `SUB` | +36 | uint16 | Card subtype, which picks the category (`sub_82FCA9C0`). 0-5: player card, the value is his position. 6, 7, 8, 9, 10: categories 2, 3, 10, 5, 4. 11-14: custom (7). 30-31 and 145-148: trophy (9). 240: golden ticket (15). 51-62, 71-83, 201-222, 241: development/consumables (6). Anything else: none. | position for players | high (mapping), medium (class names) | `sub_82FCA9C0`, `sub_82FB7728` (class per category) |
| `OWNR` | +38 | uint8 | How many owners the card has had (NUM_OWNERS). | - | medium | struct +0x20, obj +0x28, `sub_82ECDA08` -> `sub_82F7D8A8` |
| `PRIC` | +40 | uint16 | Quick-sell value (DISCARD_CREDITS). Forced to 0 when `FREE` is set. | - | high | struct +0x84; player card vtable slot 3 = `sub_82F997E8`; `sub_82F78EA0` |
| `FREE` | +42 | uint8 | A free (untradeable) card: IS_TRADEABLE = not FREE; also zeroes `PRIC`. | - | high | `sub_83463130`, `sub_82F991C8` |
| `GRAD` | +43 | uint8 | Card level (CARD_LEVEL). | - | medium | struct +0x22, `sub_83463108` |
| `CDST` | +44 | uint8 | Card state, used by consumable categories (struct +0x280; `sub_82FDFD00` tests it on category 5). Demo code also filters on 100-150. | - | unknown (no player use found) | `sub_82F991C8`, `sub_82F732A8` |
| `SCAP` | +46 | uint16 | Salary. When 0, the salary is worked out from the five `ATTR` values. | - | high | struct +0x2EC, `sub_82FA4D28` (SALARY) |
| `MORL` | +48 | uint8 | Training slots available (TRAINING_SLOTS_AVAILABLE). FIFA's "morale" tag, reused. | - | high | struct +0x2F0, `sub_82727570` |
| `FTNS` | +52 | uint32 | Career length in games: CAREER_REMAINING = FTNS - STAT[0]. FIFA's "fitness" tag, reused. | - | high (formula), medium (name) | struct +0x2F4, `sub_82FA4CF0`, `sub_82FCA9B0` |
| `INJT` | +56 | uint8 | Injury type: 0 none, 1 torso, 2 arms, 3 legs, 5 fatigued (4 has no text). | - | high | struct +0x314, `sub_82F99888`, `sub_82F83690` |
| `INJG` | +57 | uint8 | Injury games remaining (INJURY_DURATION). In a match it lowers a goalie's ratings (tweak-scaled). | - | high (UI), medium (match) | struct +0x315, `sub_82F99890`, `sub_82F82668` |
| `FORM` | +58 | uint8 | Copied (struct +0x316); no reader found. FIFA's "form". | - | unknown | `sub_82F991C8` |
| `POSI` | +59 | uint8 | Position: 0 C, 1 LW, 2 RW, 3 LD, 4 RD, 5 G. Sets the match slot type (5 = goalie). | the roster position code | high | struct +0x318, `sub_82F99868`, `sub_82F7C708` (abbreviation switch), `sub_82F82668` |
| `CTCY` | +60 | uint8 | Captaincy: 1 captain, 2 alternate (IS_CAPTAIN, IS_ASSISTANT_CAPTAIN). In a match it becomes the C/A letter. | - | high | obj +0x3C in `sub_82F83690`; `sub_82F82DE0` maps 1->4, 2->3 |
| `STAT` | +64 | list<int32> | Five card stats; [0] is games played with the card (counts against `FTNS`). [1]-[4] not identified. | - | high ([0]), unknown (rest) | `sub_82FAAC00` (5 words to record +0x38), `sub_82FA4CF0` |
| `TRNG` | +92 | list<int32> | Five training boosts, one per `ATTR` category, kept as signed bytes. | - | high | record +0x53, struct +0x2F8; `sub_82FB21B8` adds them to `ATTR` |
| `TRUD` | +120 | uint8 | Training slots used (TRAINING_SLOTS_USED). | - | high | struct +0x58, `sub_82F99880` |
| `AIAT` | +124 | list<AiBoostPair> | Per-rating boosts for the match: each pair adds `ABVL` to rating `ATID` (0-35). | - | high | `sub_82FAAC00` (36-byte table at record +0x59), `sub_82F82668` |
| `ARTI` | +172 | int32 | Not read by the client's card conversion. An art id by its name (guess). | - | unused (client) | `sub_82FAAC00`, `sub_82FAA548` skip it |
| `JERS` | +176 | uint8 | Jersey number. Used for the player in a match. | the roster number fits (our choice) | high | struct +0x50; `sub_82FAD918` copies it to obj +0x350; `sub_82F82DE0`/`sub_82F82668` |
| `JERO` | +177 | uint8 | Copied (struct +0x51); no reader found. Jersey-related by its name (guess). | - | unknown | `sub_82FAAC00` |
| `STYL` | +178 | uint8 | Not read by the client's card conversion. Player style by its name (guess). | - | unused (client) | `sub_82FAAC00` |
| `HAND` | +179 | uint8 | Not read by the client's card conversion. Handedness by its name (guess). | - | unused (client) | `sub_82FAAC00` |
| `USRE` | +180 | uint8 | Contract: games remaining (CONTRACT_REMAINING). | - | medium | struct +0x80, `sub_82E9B318` |
| `ATTR` | +184 | list<int32> | Five rating categories shown on the card. The client keeps the first five only. Salary is their sum when `SCAP` is 0; tweaks `gCardOverallWeights_{Forwards,Defense,Goalie}` hold five weights each. **Not used for match ratings.** | - | high | `sub_82FAA548` (stops at 5), struct +0x2D8, `sub_82FA4D28` |
| `TMID` | +212 | uint32 | The player's team now (TEAM_ID; its league = `exhibitionteams.league`). A change-team card can change it (guess). | `exhibitionteams.index` | high | struct +0x31C, `sub_82F998A8`, `sub_82F72570` |
| `PTID` | +216 | uint32 | The player's original team (ORIGINAL_TEAM_ID, its logo = `exhibitionteams.artid`, its abbreviation). | `exhibitionteams.index` | high | struct +0x320, `sub_82F998B0`, `sub_82F727C0` |
| `RTNG` | +220 | uint8 | Overall rating on the card (OVERALL_RATING). Also sets the tier: 64 or less bronze, 65-74 silver, 75-99 gold. | the roster overall fits (our choice) | high | struct +0xA4, `sub_82F99878`, `sub_82F98EA8` |
| `RARE` | +221 | bool | Rare: the card's rarity becomes 3 (else 1). | - | high | `sub_82F991C8`, `sub_82F98E08`/`sub_82F98E20` |
| `STRD` | +224 | list<string> | Strings, up to 4 kept, 96 chars each. For a player: [0] first name, [1] last name. Other categories use them for their own text. | the roster's names | high (layout), medium (what screens show) | `sub_82FAAC00`, `sub_82F991C8`, demo `sub_82F89A80` |
| `TRDR` | +252 | uint8 | Training duration (TRAINING_DURATION; shown as 1 when training slots are used and this is 0). | - | medium | struct +0x226 and +0x31A, `sub_82F83690` |
| `CAID` | +253 | uint8 | Team-of-the-week flag: non-zero sets IS_TOTW. | - | medium | struct +0x52, obj +0x5A in `sub_82F83690` |

## The lists' element types

| List | Element | Evidence |
| --- | --- | --- |
| `ATTR` | 32-bit integers (list vtable `0x8233E380`; read with `lwz`) | `sub_82FAA548` |
| `STAT` | 32-bit integers (vtable `0x82334474`) | constructor `sub_82FE73A0` |
| `TRNG` | 32-bit integers (vtable `0x82334474`), values used as signed bytes | `sub_82FAAC00` |
| `AIAT` | `AiBoostPair` (12 bytes): `ATID` uint8 +8 rating id 0-35, `ABVL` int8 +9 boost | `sub_82FAAC00` |
| `STRD` | TDF strings (12-byte elements, vtable `0x8233386C`) | `sub_82F89A80` (builds them with `sub_824C54C8`) |

## How a card becomes a match player

**Answer: by the roster.** The match plays the roster player whose `exhibitionplayers.playerid`
is `DBID & 0xFFFFFF`, with his own roster ratings plus `AIAT`. High confidence for the user's
squad (each step read).

1. The FE game team is set up as usual (`sub_829D93C8`, `FeGameTeam::GameTeam`), then, in HUT,
   `sub_82F86FC0` hands each side to `sub_82F82FA8`.
2. `sub_82F82FA8`: for the local user's side (or -1), it copies the user's lineup (20 slots,
   `CID` first, from the user card manager +0x1B0 by `sub_82FCB168`) and calls `sub_82F82DE0`.
   For the other side it copies 20 stored entries from HUT manager +0xDA8 +0x14C
   (`sub_82F82F48`). It also sets the team names and 60 line bytes.
3. `sub_82F82DE0` turns each lineup slot into a 0x78-byte entry: it finds the card by `CID`
   in the card deck, then takes:
   - +0x00 asset id (`DBID & 0xFFFFFF`, `sub_82F98DC8`);
   - +0x10 `POSI` (`sub_82F99868`);
   - +0x76 `JERS` (obj +0x350);
   - +0x70 letter (`CTCY` 1 -> 4, 2 -> 3);
   - +0x72 `INJG`;
   - +0x34 five `ATTR` training deltas (not read later);
   - +0x48 the 36-byte `AIAT` table.
   A slot whose card isn't in the deck gets asset id -1, and `sub_82F82668` leaves it empty.
4. `sub_82F82668` builds each of the 20 match players:
   - finds the row: `sub_82B19F50` (select `index` from `exhibitionplayers` where
     `playerid` = asset id), or the cache in `sub_82B07F68` (32,768 pairs, `table` = 0);
   - loads that player's ratings from the roster into a buffer (`sub_82B387A8`);
   - adds the 36 boosts (28 for a goalie) to the ratings at buffer +0x122, clamped to 1-63. A
     goalie with `INJG` > 0 also loses a tweak-scaled amount;
   - puts him in slot i with `POSI`'s slot type (`sub_829E0028`), and sets the index, the
     jersey and the C/A letter.

**The CPU side.** `sub_82F86FC0` skips the HUT build for a side that isn't the local user's
when that side's team value is below 0x222E0. So a CPU opponent that is a normal NHL team keeps
its normal roster (medium). A HUT-squad opponent comes from the HUT manager +0xDA8 block; what
fills that block wasn't found.

**What this means for the plan.**
- A card needs a valid `exhibitionplayers.playerid` of the **active** roster. If the lookup
  fails, the slot gets index -1 (behaviour not checked).
- A player that the 2026-27 roster added plays if his row has a `playerid` with `table` = 0
  (W1-C).
- `ATTR`, `RTNG` and `STRD` can't change how he plays. Only `AIAT` and `POSI` do. So the catalog
  can take ratings from the roster and only has to agree with it for display.

## The demo's card (what EA's own local cards held)

`sub_82F89A80` fills a CardData from a row of the demo table (picked by `sub_82F82948`, rows
grouped by position, no more than 3 goalies):

| Column | Member |
| --- | --- |
| card id (`carddbid`) | `DBID` |
| first name, last name | `STRD` [0], [1] |
| rating | `RTNG` |
| rare (1 = rare) | `RARE` |
| team id | `TMID` and `PTID` |
| attributes 1-8 | all eight to `ATTR` (the client keeps 1-5); 7 also to `MORL`, 8 to `FTNS` |
| preferred position | `POSI` and `SUB` |

It also sets `CID` (a running number), `USRE` (random 6-9), `TRDR` 1, `CTCY` 0, `TRUD` 0, and five
zeros in `STAT` and `TRNG`. It leaves `CDTP` 0 and `AIAT` empty. One extra card
(`sub_82F73518`: `SUB` 145, trophy category) carries `OWNR` 1, `USRE` 1 and `CDST` 1.

## The minimal card

To show in MY COLLECTION and play in a match. Values marked *guess* aren't checked against a
screen.

| Member | Value |
| --- | --- |
| `UID` | the user's id |
| `CID` | unique, > 0 |
| `DBID` | `exhibitionplayers.playerid` (bits 24-31 = 0: a normal card) |
| `SUB` | the position, 0-5 |
| `POSI` | the same position |
| `RTNG` | his overall (from the roster) |
| `ATTR` | five category values (from the roster's ratings; our formula) |
| `TMID`, `PTID` | his team's `exhibitionteams.index` |
| `STRD` | [first name, last name] |
| `JERS` | his number |
| `USRE` | games left on the contract, > 0 (guess: 0 may keep him off the ice) |
| `CDTP` | 6 (unassigned) in the collection, 1 (squad) for squad cards (guess) |
| `FREE` | 1 for starter cards (untradeable), else 0 |
| `RARE` | 0 or 1 |
| `FTNS` | career length in games, > `STAT[0]` (guess: keeps CAREER_REMAINING positive) |
| `STAT`, `TRNG` | five zeros each |
| `AIAT` | empty |
| everything else | 0 |

## Open questions

1. **Which `CDTP` each screen lists.** The deck stays in the flat record (+0x18). No reader was
   found in this pass. W1-B's command map (`deckInfo`, `SquadLoadActive`) may settle it.
2. **Names on screens.** The card struct keeps `STRD`, but the FE player info (`sub_82AA7508`)
   also looks the player up by asset id. Which names MY COLLECTION shows isn't settled.
3. **`USRE` = 0, `INJT`/`INJG` set.** Whether they bar a player from the lineup wasn't followed.
4. **The opponent's 20 entries** at HUT manager +0xDA8 +0x14C: their writer wasn't found. It
   only matters for HUT-squad opponents; NHL-team opponents skip it.
5. **`AIAT` rating ids:** which of the 36 (skater) / 28 (goalie) match ratings each `ATID` is.
   They are the buffer order at +0x122 in `sub_82B387A8`'s output.
6. **The `ATTR` categories' names** (`sub_82F81280` makes ATTRIBUTE_NAME), `STAT[1-4]`, and
   `DBID` bits 24-27.
7. **Unread members:** `ARTI`, `STYL`, `HAND` (not converted at all), `FORM`, `JERO`, `CDST`
   (copied, reader not found). Send 0.
8. **`sub_82B387A8`'s buffer:** that it holds the roster's ratings is read from how it's used
   (the index from the `playerid` lookup goes in, ratings come out at +0x122). Its database
   reads are one level deeper (`sub_82B36CA0`, `sub_82B385E0`).
