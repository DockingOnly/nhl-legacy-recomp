// nhllegacy - the local HUT server: what is kept for a player.
//
// Handlers change the PlayerSave they get from the store and call Commit before they reply, so
// what the game shows is already on disk. Only the server's thread touches it.

#pragma once

#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "cards.h"
#include "common.h"
#include "squad.h"

namespace nhllegacy::hut {

// Balances and ids a new player starts with. Coins come from the recipe (hut_newplayer.cpp).
struct PlayerSave {
  i64 created = 0;     // 0 until SeedNewPlayer has run
  std::string roster;  // the roster version the cards were last matched to
  i64 credits = 0;
  // VersionInfo: the game asks again for what changed when these go up. VESC the escrow, VGEN the
  // general deck and coins, VUNA the unassigned cards.
  i64 version_escrow = 1, version_general = 1, version_unassigned = 1;
  Fields gamer_info;  // GamerInfo as the game last sent it (gamerSetInfo); empty = never
  std::vector<Card> cards;
  i64 next_card_id = 1;
  std::vector<Squad> squads;
  i64 next_squad_id = 1;
  i64 active_squad = 0;
  std::map<std::string, std::string> settings;  // Util's user settings (userSettingsSave)
  // Free-form state, one struct per part of the server, by name ("matches", "store",
  // "tournaments", "auction", ...). The file keeps any TDF fields as they are.
  std::map<std::string, Fields> sections;

  // Gives the card the next id and keeps it. The reference holds until the next Add.
  Card& AddCard(Card card) {
    card.cid = next_card_id++;
    cards.push_back(std::move(card));
    return cards.back();
  }
  Card* FindCard(i64 cid) {
    for (Card& c : cards)
      if (c.cid == cid) return &c;
    return nullptr;
  }
  Squad* FindSquad(i64 id) {
    for (Squad& s : squads)
      if (s.id == id) return &s;
    return nullptr;
  }
};

class SaveStore {
 public:
  virtual ~SaveStore() = default;
  // The player's save, loaded (or made empty, created == 0) on first use. The reference holds for
  // the store's life.
  virtual PlayerSave& Player(i64 xuid) = 0;
  // Writes the player's save out. False (and a log line) when it couldn't be written; the state in
  // memory stays.
  virtual bool Commit(i64 xuid) = 0;
  // False when the player has a file that can't be used now: another program holds it, or a newer
  // version wrote it. No new player may be started in its place. Each call tries the file again.
  virtual bool Ready(i64) { return true; }
};

// Keeps nothing on disk: tests, and a session whose folder can't be written.
class MemorySaveStore : public SaveStore {
 public:
  PlayerSave& Player(i64 xuid) override { return players_.try_emplace(xuid, fresh).first->second; }
  bool Commit(i64) override {
    ++commits;
    return true;
  }
  bool Ready(i64) override { return ready; }
  int commits = 0;
  bool ready = true;
  PlayerSave fresh;  // what a player starts with

 private:
  std::map<i64, PlayerSave> players_;
};

// One file per player in `folder` (save.cpp): temp file then rename, the last good copy kept, a
// format version inside.
// Destroying it tries once more to write what a commit couldn't. `notice` is told when progress isn't
// being saved.
std::unique_ptr<SaveStore> OpenSaveFolder(std::filesystem::path folder, LogFn log, NoticeFn notice = {});

// Keeps other copies of the game out of `folder` for as long as the result lives: each has the whole
// save in memory and would write over the other's. Null when another copy still has it after `wait`.
// A folder that can't be written to can't be held either; that isn't null, there is nothing to lose.
std::shared_ptr<void> HoldSaveFolder(const std::filesystem::path& folder, std::chrono::milliseconds wait);

}  // namespace nhllegacy::hut
