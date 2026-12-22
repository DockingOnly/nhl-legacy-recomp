// nhllegacy - the local HUT server: EA's TDB tables, as they are in the game's memory and in its
// database files (docs/hut/roster-source.md; scripts/roster/tdb.py reads the same format).
//
// Finding the tables (a walk through guest memory, or a file's index) is apart from decoding
// them, so tests run the decoder on files.

#pragma once

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "common.h"
#include "roster.h"

namespace nhllegacy::hut {

// A table's or field's four-letter name, as its big-endian bytes read.
constexpr u32 TdbName(std::string_view name) {
  u32 out = 0;
  for (std::size_t k = 0; k < 4; ++k) out = out << 8 | (k < name.size() ? static_cast<u8>(name[k]) : 0);
  return out;
}

struct TdbField {
  u32 name = 0;
  u32 type = 0;  // 0 text, 2 signed, 3 unsigned
  u32 bit_offset = 0;
  u32 bits = 0;
};

// A table whose records are somewhere in host memory for as long as it's used.
struct TdbTable {
  u32 name = 0;
  const u8* records = nullptr;
  u32 record_size = 0;
  u32 count = 0;        // rows in use
  u32 deleted_bit = 0;  // the bit of a record that says the row is deleted
  std::vector<TdbField> fields;

  const TdbField* Find(u32 field) const;
  bool Live(u32 row) const;
  i64 Number(u32 row, const TdbField& field) const;
  std::string Text(u32 row, const TdbField& field) const;
};

// "" or what is wrong with the table's own numbers (a field outside the record and the like).
std::string CheckTable(const TdbTable& table);

// The tables of a database file. "" or what is wrong; `file` has to outlive the tables.
std::string ReadTdbFile(std::span<const u8> file, std::vector<TdbTable>& out);

// The snapshot of the roster in `tables` (which may hold others too). Null and `why` when a table
// or field a card needs is missing. The jersey table isn't one: without it the teams' jerseys are 0.
// `overall` is left empty.
std::shared_ptr<RosterSnapshot> DecodeRoster(std::span<const TdbTable> tables,
                                             std::string_view version, std::string& why);

// Guest memory, read with care: null for a range that can't be read.
class GuestMemory {
 public:
  virtual ~GuestMemory() = default;
  virtual const u8* At(u32 address, u32 size) const = 0;
};

// The game's memory. A range is refused when any page of it isn't there.
class LiveGuestMemory : public GuestMemory {
 public:
  explicit LiveGuestMemory(const u8* base) : base_(base) {}
  const u8* At(u32 address, u32 size) const override;

 private:
  const u8* base_;
};

// The loaded roster: the walk from the fixed address, then DecodeRoster. Null and `why` when it
// can't be read now.
std::shared_ptr<RosterSnapshot> ReadGuestRoster(const GuestMemory& memory, std::string_view version,
                                                std::string& why);

// The game's overall tables (ResourceKernel::Worth2); empty when they aren't loaded or don't look
// right.
std::optional<OverallTables> ReadGuestOverall(const GuestMemory& memory);
// One of them out of its columns: `data` and where each column starts in it, for a table of
// `parts` groups of ratings.
std::optional<OverallTable> MakeOverallTable(std::span<const int> data, std::span<const int> starts,
                                             int parts);

}  // namespace nhllegacy::hut
