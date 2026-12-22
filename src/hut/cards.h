// nhllegacy - the local HUT server: a card, and its CardData on the wire.
//
// Member meanings: docs/hut/carddata.md. A player card is a roster player: dbid's low 24 bits
// are his game_id, and the match plays his roster ratings. The rest is what the card shows.

#pragma once

#include <array>
#include <string>
#include <utility>
#include <vector>

#include "common.h"

namespace nhllegacy::hut {

// CardData's CDTP: the deck a card is in (the game's enum table, 0x8210C700).
enum Deck : int {
  kDeckNone = 0,
  kDeckSquad = 1,
  kDeckTraining = 2,
  kDeckGameplay = 3,
  kDeckActive = 4,
  kDeckEscrow = 5,       // held by the auction house
  kDeckUnassigned = 6,   // new, not placed yet: deckInfo's UCDL
  kDeckStickerBook = 7,  // the collection: stickerBookSearch
  kDeckInbox = 8,
  kDeckGeneral = 9,
};

// Positions (POSI, and SUB for a player card).
enum Position : int { kCenter = 0, kLeftWing, kRightWing, kLeftDefense, kRightDefense, kGoalie };
inline constexpr int kLastPlayerSub = 5;  // SUB 0-5 is a player card

struct Card {
  i64 cid = 0;    // the card's own id, unique in the save, over 0
  i32 dbid = 0;   // the asset: a player card's game_id
  int deck = kDeckUnassigned;  // CDTP
  int sub = 0;       // SUB: the position for a player card, else the kind of card
  int position = 0;  // POSI
  int rating = 0;    // RTNG
  int level = 0;     // GRAD: 1 bronze, 2 silver, 3 gold; 0 = from the rating when sent
  bool rare = false;
  bool free = false;  // FREE: untradeable, worth nothing at quick sell
  bool totw = false;  // CAID
  int team = 0;           // TMID: exhibitionteams.index
  int original_team = 0;  // PTID
  int jersey = 0;         // JERS
  int captaincy = 0;      // CTCY: 1 captain, 2 alternate
  int contract = 0;       // USRE: games left
  int career = 0;         // FTNS: career length in games (what shows is this - stats[0])
  int injury_type = 0;    // INJT
  int injury_games = 0;   // INJG
  int form = 0;           // FORM
  int training_slots = 0;     // MORL
  int training_used = 0;      // TRUD
  int training_duration = 0;  // TRDR
  int state = 1;   // CDST: the trade pile shows only 1; 101 and 102 are the active kits
  int price = 0;   // PRIC: the quick-sell value
  int salary = 0;  // SCAP (0: the game works it out from attributes)
  int owners = 0;  // OWNR
  i64 issued = 0;  // TIME
  std::array<int, 5> attributes{};  // ATTR
  std::array<int, 5> stats{};       // STAT; [0] games played with the card
  std::array<int, 5> training{};    // TRNG
  std::vector<std::pair<int, int>> boosts;  // AIAT: rating id (ATID 0-35), boost (ABVL)
  std::vector<std::string> strings;         // STRD: first and last name for a player

  // Never sent: who the player is, so a card finds him again in another roster (names are in
  // strings). 0 when not known.
  int birth_month = 0;  // 1-12
  int birth_day = 0;    // 1-31
  // Never sent: false while the card's player isn't in the active roster. Such a card stays in the
  // save and is left out of every reply (the user's rule, 2026-12-20). Set by RefreshCatalog.
  bool available = true;
  // Never sent: what the roster last said, as original_team is for the team. Where the card still
  // says the same it follows the roster; where the player changed it, his change stays. -1 when not
  // known.
  int roster_position = -1, roster_jersey = -1, roster_captaincy = -1;

  bool IsPlayer() const { return sub <= kLastPlayerSub; }
  int GameId() const { return dbid & 0xFFFFFF; }
};

// The game's tiers: 1 bronze (64 or less), 2 silver (65-74), 3 gold.
int CardLevel(int rating);

// CardData, every member, with `uid` as the owner.
Fields CardFields(const Card& card, i64 uid);
// A list of CardData.
Field CardList(tdf::Tag tag, const std::vector<const Card*>& cards, i64 uid);

// Puts the members a CardData request holds on the card (changePlayers); the others keep their
// values. UID and CID are not taken.
void UpdateCard(Card& card, const Fields& data);

}  // namespace nhllegacy::hut
