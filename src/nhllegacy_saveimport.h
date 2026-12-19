// nhllegacy - ReXGlue Recompiled Project
//
// Imports Xbox 360 saves: STFS (CON) save packages, as a console or a USB drive keeps them, into
// the folder the game reads its saves from. No SDK dependency, so the standalone importer
// (tools/save-import.cpp, nhllegacy-import.exe) links it without the runtime.

#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace nhllegacy::saveimport {

inline constexpr uint32_t kTitleId = 0x454109EC;
// The profile the SDK signs in (rex::xam::UserProfile). Every save the game makes lives under it.
inline constexpr uint64_t kLocalXuid = 0xB13EBABEBABEBABEull;
inline constexpr uint32_t kSavedGameType = 0x00000001;
inline constexpr uint32_t kProfileType = 0x00010000;  // an Xbox 360 gamer profile
inline constexpr uint32_t kDashboardTitleId = 0xFFFE07D1;

// What an STFS package says about itself, from its first 0xA000 bytes.
struct PackageHeader {
  uint32_t magic = 0;  // 'CON ', 'LIVE' or 'PIRS'
  uint32_t content_type = 0;
  uint32_t title_id = 0;
  uint64_t profile_id = 0;      // the console profile that owns it, 0 for shared content
  std::u16string display_name;  // English, else the first language that has one
};

// Reads the header of a package file. Empty, with *error set, when it isn't an STFS package.
std::optional<PackageHeader> ReadPackageHeader(const std::filesystem::path& path,
                                               std::string* error);

struct StfsEntry {
  std::string path;  // '/' between folders
  bool directory = false;
  uint32_t size = 0;
  uint32_t start_block = 0;
};

// An STFS package read into memory, its file table parsed. Every block read is checked against
// the package's hash tree (the SHA-1 of each data block, and of each hash table up to the top
// hash in the header), unless verify is off.
class StfsPackage {
 public:
  static std::optional<StfsPackage> Open(const std::filesystem::path& path, bool verify,
                                         std::string* error);

  const PackageHeader& header() const { return header_; }
  const std::vector<StfsEntry>& entries() const { return entries_; }
  bool ReadFile(const StfsEntry& entry, std::vector<uint8_t>* out, std::string* error) const;

 private:
  uint64_t BlockToOffset(uint64_t block) const;
  uint32_t HashBlockNumber(uint32_t block, int level) const;
  const uint8_t* HashEntry(uint32_t block, std::string* error) const;
  const uint8_t* DataBlock(uint32_t block, std::string* error) const;
  bool ParseFileTable(uint32_t first_block, uint32_t block_count, std::string* error);

  PackageHeader header_;
  std::vector<uint8_t> data_;
  std::vector<StfsEntry> entries_;
  uint64_t data_start_ = 0;
  uint32_t total_blocks_ = 0;
  uint32_t tables_per_level_ = 1;  // 1 for a read-only package, 2 (active and backup) otherwise
  bool root_secondary_ = false;
  uint8_t top_hash_[20] = {};
  uint32_t block_step_[2] = {};
  bool verify_ = true;
  mutable std::set<uint64_t> verified_tables_;
};

struct Options {
  std::filesystem::path source;     // a package, or a folder searched for them (a USB drive's
                                    // Content folder, or another emulator's content folder)
  std::filesystem::path user_root;  // the game's save folder (app.user_root)
  std::optional<uint64_t> profile;  // which console profile's saves, when the source has several
  bool dry_run = false;
  bool verify = true;
  std::function<void(std::string_view)> log;
};

struct Report {
  int imported = 0;
  int skipped = 0;
  int failed = 0;
  int achievements = 0;               // unlocks added from a gamer profile
  std::filesystem::path backup;       // where replaced saves went, empty when none were
  bool needs_profile_choice = false;  // several console profiles, and no Options::profile
};

Report Import(const Options& options);

// "PROFILE 20131105120000" -> "PROFILE". The game keeps one save of these kinds and writes it
// under a new name each time, so an import replaces every save of the kind.
std::string_view SaveKind(std::string_view name);
bool IsSingletonKind(std::string_view kind);

}  // namespace nhllegacy::saveimport
