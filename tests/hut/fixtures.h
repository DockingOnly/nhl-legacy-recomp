// hut-tests: a server's insides with no game, no sockets and no disk, for the handlers' tests.
//
//   Fixture f;                       // a fixed clock and random seed, an empty save, a made-up
//   RegisterHutPacks(f.d, f.ctx);    // catalog of 60 players on 2 teams
//   f.SignIn();
//   Reply r = f.Call(0x864, 0x191, {tdf::I("PTYP", 1)});

#pragma once

#include <string>
#include <vector>

#include "context.h"
#include "dispatch.h"
#include "register.h"

namespace hut_test {

namespace hut = nhllegacy::hut;
namespace tdf = nhllegacy::hut::tdf;

inline constexpr hut::i64 kNow = 1767225600;     // 2026-01-01 00:00:00 UTC, the goldens' clock
inline constexpr hut::i64 kXuid = 0x0009000000000001;

// Made-up players: 10 at each position, ratings 55 to 91, on teams 0 and 1 (names "First1
// Last1", ...), and one opponent squad per team.
std::shared_ptr<const hut::Catalog> MakeTestCatalog();

struct Fixture {
  hut::MemorySaveStore save;
  hut::GameInfo game;
  std::vector<std::string> log;
  hut::i64 now = kNow;
  hut::HutContext ctx;
  hut::Dispatcher d;
  hut::Session session;

  Fixture();
  Fixture(const Fixture&) = delete;

  // Sets the session's XUID and gamertag as xboxLogin would.
  void SignIn();
  hut::PlayerSave& Player() { return save.Player(session.xuid); }
  // Gives the player a card of every catalog player, in the collection.
  void GiveEveryCard();

  // Sends the request through the dispatcher (as bytes) and reads the reply back. The frames'
  // notifications go to `notifications`.
  hut::Reply Call(hut::u16 component, hut::u16 command, hut::Fields request = {});
  std::vector<hut::blaze::Frame> notifications;
};

}  // namespace hut_test
