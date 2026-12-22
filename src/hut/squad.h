// nhllegacy - the local HUT server: a squad and its lines.
//
// The layout is the game's own SquadSave (docs/hut/slice.md, runs a1 and a4): `players` (PLRS) is 31
// card ids, the 20 dressed first, then up to 7 reserves, then 0s; `lines` (LINE) is 59 slots,
// each the index into `players` of who plays there, -1 empty. The dressed go by their place: 0-17
// skaters, 18 and 19 the goalies (run b2). A place nobody has holds a 0; the others never move up.

#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "cards.h"

namespace nhllegacy::hut {

inline constexpr int kSquadPlayers = 31;
inline constexpr int kSquadDressed = 20;
inline constexpr int kSquadSkaters = 18;  // the first of the dressed; the goalies follow
inline constexpr int kSquadLines = 59;
inline constexpr i64 kNoCard = -1;

struct Squad {
  i64 id = 0;  // SQID; the game keeps a signed 8 bits of an opponent's, so 1 to 127 there
  std::string name;
  std::vector<i64> players = std::vector<i64>(kSquadPlayers, 0);     // PLRS
  std::vector<i64> lines = std::vector<i64>(kSquadLines, kNoCard);   // LINE
  int rating = 0;     // RTNG
  int offense = 0;    // ROFF
  int defense = 0;    // RDEF
  int goalie = 0;     // RGK
  int chemistry = 0;  // CHEM
  int formation = 0;  // FORM
  i64 manager = 0;    // MNGR
  i64 patent = 0;     // PTNT
  i64 salary = 0;     // SLRY
};

// The 59 line slots by name, in LINE's order: l1lw l1c l1rw ... l3ld l3rd, pp1lw ..., pp4_1c ...,
// pk4_1c ..., pk3_1c ..., g1 g2, x1 x2, s1-s5 (hut.py's LINE_SLOTS). -1 when there is no such slot.
int LineSlot(std::string_view name);
std::string_view LineSlotName(int slot);

// A squad from the best of `cards` by position, with every line filled the way the game fills its
// own (hut.py's starting_squad). Cards that aren't players, or aren't available, are passed over.
// Short of players at a position, the best skaters left over fill in.
Squad BuildSquad(const std::vector<Card>& cards);

// Puts a squad right whatever it holds: the full number of places and line slots, nobody twice,
// goalies at 18 and 19 and nowhere else among the dressed, lines that point at someone who can
// play there. Players keep their places otherwise. `find` gives an id's card, null to empty the
// place.
void ArrangeSquad(Squad& squad, const std::function<const Card*(i64)>& find);

// The ratings (rating, offense, defense, goalie) from the dressed cards.
void RateSquad(Squad& squad, const std::vector<const Card*>& dressed);

}  // namespace nhllegacy::hut
