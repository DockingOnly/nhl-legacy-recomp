// nhllegacy - the local HUT server: what a played match means to the single-player cups
// (docs/hut/notes-cups.md). The match's own commands are hut_rewards.cpp's, which calls these.
// Both change the player's save and leave the Commit to the caller.

#pragma once

#include "context.h"

namespace nhllegacy::hut {

// matchRegisterFinish (0x3E9), once per request: a win moves the cup on (or wins it), a loss ends
// the run. Anything that isn't a cup match, or wasn't counted, changes nothing.
void TournamentMatchFinished(HutContext& ctx, const Session& session, const Fields& request);

// playGame (0x131) with STAT 2: the game has already added a won cup's prize to CRED.
struct TournamentPrize {
  i64 claimed = 0;  // the part of CRED that is the prize; 0 for any other match
  i64 granted = 0;  // what to pay of it: `claimed` the first time a cup win is reported, else 0
};
// So the match itself earned CRED - claimed (the part a recipe may scale or cap), and the balance
// goes up by that plus `granted`.
TournamentPrize TakeTournamentPrize(HutContext& ctx, const Session& session, const Fields& request);

}  // namespace nhllegacy::hut
