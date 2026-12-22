// nhllegacy - ReXGlue Recompiled Project
//
// Hockey Ultimate Team: the local server (src/hut) joined to the game. main.cpp starts and stops
// it, nhllegacy_online.cpp's hooks send the game to it and publish what it needs to know.

#pragma once

#include <string>

#include <rex/types.h>

#include "hut/game_info.h"

namespace nhllegacy {

// --nhllegacy.hut: player 1 is signed in to a LIVE that is only this PC.
bool HutOn();

// Where every EA lookup resolves to, as a host-order IPv4 address: 127.0.0.1, or the Python
// server's that --nhllegacy.hut_server names.
u32 HutServerIp();

// The port to connect to instead of one of the game's fixed ports; 0: leave it (not one of them, or
// no server inside the game). Set before any guest code runs, so any thread may ask.
u16 HutPort(u16 game_port);

// What the hooks publish for the server's thread. Lives as long as the process.
hut::GameInfo& HutGameInfo();

// Copies the roster out of the game, for the catalog. On the game's main thread, after its own
// roster check; `version` is the string that check made.
void PublishHutRoster(const u8* guest_base, const std::string& version);

// On the UI thread, before the title runs: listens, then starts the server's thread. Does nothing
// with HUT off, with a server of its own (hut_server), or when it runs already (a title restart).
void StartHutServer();
// On the UI thread, after the title stopped. Takes about 50 ms, 3 s at the most.
void StopHutServer();

// Forgets the last title's sign-in (nhllegacy_online.cpp): a restarted one gets its own notices.
void ResetLiveSignIn();

}  // namespace nhllegacy
