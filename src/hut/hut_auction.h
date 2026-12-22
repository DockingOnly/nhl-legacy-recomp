// nhllegacy - the local HUT server: what the rest of it must know about the auction house
// (docs/hut/notes-cups.md). A listed card stays the player's, in the escrow deck, until it sells.

#pragma once

#include <vector>

#include "context.h"

namespace nhllegacy::hut {

// Settles what the clock has decided since the last call: listings that sold or ran out, bids won
// or lost. deckInfo calls it before it reads the cards and coins (it adds and removes cards, so
// pointers to them don't outlive it). True when the save changed; the caller commits. Costs
// nothing when the player has no trades.
bool AuctionTick(HutContext& ctx, const Session& session);

// The card is up for sale: it can't be moved, discarded, applied or put in a squad (CardHouse's
// error for that is 0x00080864). Settles first, and commits what that changed, so ask before
// changing anything.
bool AuctionHolds(HutContext& ctx, const Session& session, i64 cid);

// Puts the auction screens' numbers in getConfig's CFGL (entries 52 to 79; the list grows to the
// 144 the game reads). With zeroes there the price sliders don't move.
void AddAuctionConfig(const Recipe& recipe, std::vector<i64>& cfgl);

}  // namespace nhllegacy::hut
