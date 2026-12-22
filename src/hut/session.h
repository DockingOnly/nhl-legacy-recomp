// nhllegacy - the local HUT server: one connection's state.

#pragma once

#include <string>
#include <utility>
#include <vector>

#include "common.h"

namespace nhllegacy::hut {

struct Notification {
  u16 component = 0;
  u16 command = 0;
  Fields fields;
};

struct Session {
  u32 connection = 0;  // counts from 1, for the log
  i64 xuid = 0;        // from xboxLogin; 0 before it
  std::string gamertag = "Player";
  std::vector<Notification> notifications;  // sent after the reply being made, in order

  void Notify(u16 component, u16 command, Fields fields) {
    notifications.push_back({component, command, std::move(fields)});
  }
};

}  // namespace nhllegacy::hut
