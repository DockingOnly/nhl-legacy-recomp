// hut-tests: a small made-up roster in the game's table format, as a database file and as guest
// memory. Nobody in it exists.

#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "roster_tdb.h"

namespace hut_test {

namespace hut = nhllegacy::hut;
using hut::u32;
using hut::u8;

struct FakeRow {
  std::map<std::string, std::string> text;
  std::map<std::string, int> number;
  bool deleted = false;
};

struct FakeTable {
  std::string name;
  std::vector<std::pair<std::string, u32>> text, number;  // field, bits
  std::vector<FakeRow> rows;
  u32 spare_rows = 3;  // past the count, filled with 0xDB as the game's are

  FakeRow& Add() { return rows.emplace_back(); }
  u32 RecordSize() const;
  std::vector<u8> Fields() const;   // the 16-byte descriptors
  std::vector<u8> Records() const;  // spare rows too
};

// Two NHL clubs (indexes 0 and 1) of 21, a club in league 1 (index 40), a national team
// (index 41) and an inactive one (index 42). Row numbers and indexes are the same up to 1 and
// differ after it. game_ids: club 0 has 100-120, club 1 200-220, league 1's man is 300, a man on
// the national team only 301, a free agent 302. 303 is retired, 304's row is deleted, 305 isn't in
// exhibitionplayers and 306 has no ratings.
//
// Jerseys, home and away: club 0 has 4 and 5, club 1 has 9 and 10, index 40 has 2 and none, and
// index 41 has no row.
struct FakeRoster {
  FakeTable bio, skater, goalie, index, spot, team, jersey;

  FakeRoster();
  // Adds a player with every rating at `rating`. `team_row` -1: none.
  void Player(int game_id, int position, int rating, int team_row);
  void Spot(int team_row, int game_id, const std::vector<std::string>& lines, bool dressed = true);
  std::vector<FakeTable*> Tables() { return {&bio, &skater, &goalie, &index, &spot, &team, &jersey}; }
  void Jersey(int team_index, int slot, int number, bool is_default = true);
  FakeRow& Bio(int game_id);

  std::vector<u8> File();
  std::shared_ptr<hut::RosterSnapshot> Snapshot(std::string_view version = "v1");
};

// Guest memory in pieces; anything between them can't be read.
class FakeGuest : public hut::GuestMemory {
 public:
  const u8* At(u32 address, u32 size) const override;
  void Put(u32 address, std::vector<u8> bytes) { blocks_[address] = std::move(bytes); }
  void Set32(u32 address, u32 value);  // in a block already there
  void Set8(u32 address, u8 value);
  const std::map<u32, std::vector<u8>>& blocks() const { return blocks_; }

 private:
  std::map<u32, std::vector<u8>> blocks_;
};

// The roster in guest memory, reached from the game's own fixed address.
inline constexpr u32 kFakeTdb = 0x40004000;
FakeGuest PutInGuest(FakeRoster& roster);
// Overall tables of made-up numbers beside it, where the game keeps its own.
void PutOverall(FakeGuest& guest);
hut::OverallTables FakeOverall();

}  // namespace hut_test
