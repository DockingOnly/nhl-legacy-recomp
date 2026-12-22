// nhllegacy - the local HUT server: what the session, squad, card and reward replies share
// (hut_session.cpp, hut_squads.cpp, hut_cards.cpp, hut_rewards.cpp).
//
// What each member means to the game, and how sure that is: docs/hut/notes-replies.md.

#pragma once

#include <vector>

#include "context.h"
#include "register.h"

namespace nhllegacy::hut {

inline constexpr u16 kCardHouse = 0x864;

// CardHouse's own errors: code << 16 | 0x864. None of these drops the connection.
inline constexpr u32 kErrNoPlayerInfo = 0x00010864;
inline constexpr u32 kErrNoCardExists = 0x00040864;
inline constexpr u32 kErrNotEnoughCredits = 0x00050864;
inline constexpr u32 kErrCardEscrowed = 0x00080864;
inline constexpr u32 kErrNoApplyingCard = 0x000A0864;
inline constexpr u32 kErrNoAppliedCard = 0x000B0864;
inline constexpr u32 kErrCardMismatch = 0x000E0864;
inline constexpr u32 kErrEscrowFull = 0x000F0864;
inline constexpr u32 kErrUnassignedFull = 0x00200864;
inline constexpr u32 kErrDeleteLastSquad = 0x00280864;
inline constexpr u32 kErrInvalidParam = 0x005A0864;
inline constexpr u32 kErrEmptyResult = 0x005B0864;
inline constexpr u32 kErrBusy = 0x00630864;

// The client's arrays for these piles (sub_82FA0CB0); it drops what is over.
inline constexpr int kMaxUnassigned = 40;
inline constexpr int kMaxEscrow = 30;

inline constexpr i64 kMaxCredits = 2'000'000'000;  // the game keeps 32 bits, signed

// --- versions and coins ------------------------------------------------------------------------

enum Changed : unsigned { kNothing = 0, kGeneral = 1, kUnassignedPile = 2, kEscrowPile = 4, kEverything = 7 };

// Raises the versions of what changed. The client empties its unassigned and escrow piles only when
// VUNA and VESC move, and takes a balance of 0 only when VGEN does (sub_82FB01B0), so every
// change to one of them has to come through here.
void Bump(PlayerSave& player, unsigned changed);

// VER: the versions in `sent`, -1 ("unchanged") for the others.
Field Version(const PlayerSave& player, unsigned sent = kEverything);

// Adds to the balance (or takes away), kept between 0 and kMaxCredits. Bumps VGEN if it changed.
void AddCredits(PlayerSave& player, i64 coins);

// --- cards ---------------------------------------------------------------------------------------

inline bool Unplaced(const Card& c) { return c.deck == kDeckNone || c.deck == kDeckUnassigned; }

// The version a deck belongs to.
unsigned ChangedBy(int deck);

// The player's card, or null: also null for a card whose player isn't in the roster, which the game
// was never told about.
Card* UsableCard(PlayerSave& player, i64 cid);

// Another card of the same player that is in the collection or on the team; 0 when none.
i64 OwnedCopy(const PlayerSave& player, const Card& card);

// Removes a card for good, from the squads too.
void DeleteCard(PlayerSave& player, i64 cid);

// Integers of a request's list member; none when it is missing.
std::vector<i64> IntsOf(const Fields& request, tdf::Tag tag);
// Structs of a request's list member.
std::vector<const Fields*> StructsOf(const Fields& request, tdf::Tag tag);

// Replaces the member with that tag, or adds it.
void SetField(Fields& fields, Field field);

// --- the collection (hut_cards.cpp) ----------------------------------------------------------------

// How much of a team is collected, for the collection's page and its reward.
struct TeamCollection {
  i64 have = 0, total = 0;  // of the players the catalog has on the team; 0 of 0 for a team without cards
  i64 paid = 0;             // when the reward was paid, 0 while it wasn't
  bool Complete() const { return total > 0 && have == total; }
};
TeamCollection CollectedOf(const HutContext& ctx, const PlayerSave& player, i64 team);

// --- squads (hut_squads.cpp) -----------------------------------------------------------------------

// Makes sure the player's active squad exists: with cards and no squad the client builds one itself
// and crashes past 28 cards (notes-store.md). True when the save changed; the caller commits.
bool EnsureActiveSquad(HutContext& ctx, PlayerSave& player);

// --- matches (hut_rewards.cpp) ---------------------------------------------------------------------

struct MatchRecord {
  i64 played = 0, won = 0, lost = 0, overtime = 0;
  i64 win_streak = 0, loss_streak = 0;
  i64 cups = 0;
  i64 started = 0, finished = 0;
};
MatchRecord LoadRecord(const PlayerSave& player);

// rewards.toml's [upkeep]: what a match wears down. All off unless the recipe says otherwise.
struct Upkeep {
  bool contracts, career, injuries, goalie_fatigue;
  int contract_games, career_games;
};
Upkeep LoadUpkeep(const Recipe& recipe);

}  // namespace nhllegacy::hut
