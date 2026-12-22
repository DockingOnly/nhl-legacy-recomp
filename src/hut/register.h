// nhllegacy - the local HUT server: every part's entry point.
//
// The HutContext outlives the Dispatcher; handlers keep a reference to it.

#pragma once

#include "context.h"
#include "dispatch.h"

namespace nhllegacy::hut {

// Everything but HUT.
void RegisterRedirector(Dispatcher& d, HutContext& ctx);  // core_redirector.cpp
void RegisterUtil(Dispatcher& d, HutContext& ctx);        // core_util.cpp
void RegisterAuth(Dispatcher& d, HutContext& ctx);        // core_auth.cpp
void RegisterOsdk(Dispatcher& d, HutContext& ctx);        // core_osdk.cpp
void RegisterUnserved(Dispatcher& d, HutContext& ctx);    // unserved.cpp: the fallback

// HUT (CardHouse, 0x864). Each file owns the commands listed in docs/hut/lanes.md.
void RegisterHutSession(Dispatcher& d, HutContext& ctx);      // hut_session.cpp
void RegisterHutSquads(Dispatcher& d, HutContext& ctx);       // hut_squads.cpp
void RegisterHutCards(Dispatcher& d, HutContext& ctx);        // hut_cards.cpp
void RegisterHutRewards(Dispatcher& d, HutContext& ctx);      // hut_rewards.cpp
void RegisterHutPacks(Dispatcher& d, HutContext& ctx);        // hut_packs.cpp
void RegisterHutNewPlayer(Dispatcher& d, HutContext& ctx);    // hut_newplayer.cpp
void RegisterHutTournaments(Dispatcher& d, HutContext& ctx);  // hut_tournaments.cpp
void RegisterHutAuction(Dispatcher& d, HutContext& ctx);      // hut_auction.cpp

// All of the above (register.cpp).
void RegisterAll(Dispatcher& d, HutContext& ctx);

// Brings ctx.catalog up to the roster in ctx.game, and matches the player's cards to it (Card's
// dbid, team and `available`; a card whose person is missing stays, unavailable). Cheap when nothing
// changed. HUT's login and deckInfo call it (hut_session.cpp). In catalog_refresh.cpp.
void RefreshCatalog(HutContext& ctx, const Session& session);

// Gives a new player (PlayerSave::created == 0) coins, starter cards and a squad, once there is a
// catalog to make them from; else does nothing. HUT's login and deckInfo call it after
// RefreshCatalog (hut_session.cpp). In hut_newplayer.cpp.
void SeedNewPlayer(HutContext& ctx, const Session& session);

}  // namespace nhllegacy::hut
