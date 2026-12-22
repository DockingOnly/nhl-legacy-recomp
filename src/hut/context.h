// nhllegacy - the local HUT server: what every handler can reach. One per server, used only on the
// server's thread.

#pragma once

#include <memory>
#include <random>
#include <string>

#include "catalog.h"
#include "common.h"
#include "game_info.h"
#include "recipe.h"
#include "save.h"
#include "session.h"

namespace nhllegacy::hut {

struct HutContext {
  SaveStore& save;
  GameInfo& game;
  Recipe recipe;
  Clock now;
  LogFn log;
  std::mt19937_64 random;  // packs, opponents, the market; seeded by the server, fixed in tests

  // Where the redirector sends the game for Blaze.
  std::string blaze_host = "127.0.0.1";
  u32 blaze_ip = 0x7F000001;
  u16 blaze_port = 0;

  // The catalog of the active roster; null until HUT's roster check has published one. Kept
  // current by RefreshCatalog (register.h).
  std::shared_ptr<const Catalog> catalog;

  PlayerSave& Player(const Session& session) { return save.Player(session.xuid); }
  bool Commit(const Session& session) { return save.Commit(session.xuid); }
  void Log(LogLevel level, std::string_view text) const {
    if (log) log(level, text);
  }
};

}  // namespace nhllegacy::hut
