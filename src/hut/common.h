// nhllegacy - the local HUT server: what every file in src/hut shares.
//
// Shared headers (this one, cards.h, squad.h, save.h, recipe.h, catalog.h, game_info.h, session.h,
// dispatch.h, context.h, register.h) are the contract between the server's parts. Change them
// only with every user in view.
//
// Plain C++23, no SDK headers.

#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "tdf.h"

namespace nhllegacy::hut {

using tdf::Field;
using tdf::Fields;
using tdf::i64;
using tdf::u32;
using tdf::u8;
using i32 = std::int32_t;
using u16 = std::uint16_t;
using u64 = std::uint64_t;

// Seconds since 1970 (UTC). Every time in a reply or the save comes from one of these, so tests
// and recordings can fix it.
using Clock = std::function<i64()>;

enum class LogLevel { kInfo, kWarning, kError };
// One line for the game's log, without a trailing newline. Callable from the server's thread.
using LogFn = std::function<void(LogLevel, std::string_view)>;
// Tells the player something, over the game. Callable from the server's thread.
using NoticeFn = std::function<void(std::string_view)>;

// The player's Blaze user id (every HUT request carries it as UID), and the one CPU opponents
// have. The same as server/nhl_server.py and hut.py.
inline constexpr i64 kUserId = 1000001;
inline constexpr i64 kOpponentUserId = 1000002;

}  // namespace nhllegacy::hut
