// nhllegacy - the local HUT server: the player's club, the NHL team whose logo and jerseys his team
// wears.
//
// The save keeps only the team, in sections["club"]: TEAM, its exhibitionteams.index. The jersey
// numbers are the loaded roster's.

#pragma once

#include <vector>

#include "context.h"

namespace nhllegacy::hut {

// The active items, for SquadLoadActive's ACTV: the club's logo, home jersey and away jersey. Empty
// without a club, or when the roster doesn't have its team; then the game uses its own team 0.
// Never more than five: the game copies them into room for five without a check.
std::vector<Card> ClubItems(const HutContext& ctx, const PlayerSave& player);

// Gives a player without a club one: the recipe's store.new_player.club_team, else any NHL club.
// True when the save changed; the caller commits it.
bool PickClub(HutContext& ctx, PlayerSave& player);

}  // namespace nhllegacy::hut
