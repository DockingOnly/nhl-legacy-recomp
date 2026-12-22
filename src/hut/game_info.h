// nhllegacy - the local HUT server: what the game's hooks publish for the server's thread.
//
// Hooks on guest threads write, the server's thread reads copies. Neither waits for the other
// beyond the copy itself, and the server never reads guest memory.

#pragma once

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "common.h"

namespace nhllegacy::hut {

struct RosterSnapshot;  // roster.h

class GameInfo {
 public:
  void SetRoster(std::shared_ptr<const RosterSnapshot> roster) {
    std::lock_guard lock(mutex_);
    roster_ = std::move(roster);
  }
  // The last roster copied out of the game; null before the first.
  std::shared_ptr<const RosterSnapshot> Roster() const {
    std::lock_guard lock(mutex_);
    return roster_;
  }

  void SetRosterVersion(std::string version) {
    std::lock_guard lock(mutex_);
    roster_version_ = std::move(version);
  }
  // The game's own roster version string, "" until a hook saw one.
  std::string RosterVersion() const {
    std::lock_guard lock(mutex_);
    return roster_version_;
  }

  void SetTunerCrc(int slot, u64 crc) {
    std::lock_guard lock(mutex_);
    tuner_crcs_[slot] = crc;
  }
  std::map<int, u64> TunerCrcs() const {
    std::lock_guard lock(mutex_);
    return tuner_crcs_;
  }

 private:
  mutable std::mutex mutex_;
  std::shared_ptr<const RosterSnapshot> roster_;
  std::string roster_version_;
  std::map<int, u64> tuner_crcs_;
};

}  // namespace nhllegacy::hut
