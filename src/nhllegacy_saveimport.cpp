// nhllegacy - ReXGlue Recompiled Project
//
// Xbox 360 save import (nhllegacy_saveimport.h). The STFS block and hash-table arithmetic follows
// the SDK's reader (src/filesystem/stfs.cpp in ReXGlue, from Xenia's stfs_container_device.cc),
// which is what mounts STFS content for the game.

#include "nhllegacy_saveimport.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <ctime>
#include <format>
#include <fstream>
#include <map>
#include <system_error>

namespace nhllegacy::saveimport {

namespace fs = std::filesystem;

namespace {

constexpr uint32_t kBlockSize = 0x1000;
constexpr uint32_t kPerLevel[3] = {170, 28900, 4913000};  // blocks one hash table covers, by level
constexpr uint32_t kEndOfChain = 0xFFFFFF;
constexpr uint32_t kMagicCon = 0x434F4E20;   // 'CON '
constexpr uint32_t kMagicLive = 0x4C495645;  // 'LIVE'
constexpr uint32_t kMagicPirs = 0x50495253;  // 'PIRS'
constexpr size_t kHeaderBytes = 0x971A;      // header and metadata, every package has them
constexpr size_t kMaxNameLength = 42;        // XCONTENT_DATA's file name

// ---- SHA-1 -----------------------------------------------------------------------------------

class Sha1 {
 public:
  static std::array<uint8_t, 20> Of(const uint8_t* data, size_t size) {
    Sha1 s;
    s.Update(data, size);
    return s.Final();
  }

 private:
  void Update(const uint8_t* data, size_t size) {
    for (size_t i = 0; i < size; ++i) {
      block_[used_++] = data[i];
      if (used_ == 64) Compress();
    }
    length_ += size;
  }

  std::array<uint8_t, 20> Final() {
    const uint64_t bits = length_ * 8;
    block_[used_++] = 0x80;
    if (used_ > 56) {
      while (used_ < 64) block_[used_++] = 0;
      Compress();
    }
    while (used_ < 56) block_[used_++] = 0;
    for (int i = 7; i >= 0; --i) block_[used_++] = static_cast<uint8_t>(bits >> (i * 8));
    Compress();
    std::array<uint8_t, 20> out;
    for (int i = 0; i < 5; ++i) {
      for (int j = 0; j < 4; ++j) out[i * 4 + j] = static_cast<uint8_t>(h_[i] >> (24 - j * 8));
    }
    return out;
  }

  static uint32_t Rol(uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }

  void Compress() {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) {
      w[i] = (uint32_t{block_[i * 4]} << 24) | (uint32_t{block_[i * 4 + 1]} << 16) |
             (uint32_t{block_[i * 4 + 2]} << 8) | block_[i * 4 + 3];
    }
    for (int i = 16; i < 80; ++i) w[i] = Rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4];
    for (int i = 0; i < 80; ++i) {
      uint32_t f, k;
      if (i < 20) {
        f = (b & c) | (~b & d), k = 0x5A827999;
      } else if (i < 40) {
        f = b ^ c ^ d, k = 0x6ED9EBA1;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDC;
      } else {
        f = b ^ c ^ d, k = 0xCA62C1D6;
      }
      const uint32_t t = Rol(a, 5) + f + e + k + w[i];
      e = d, d = c, c = Rol(b, 30), b = a, a = t;
    }
    h_[0] += a, h_[1] += b, h_[2] += c, h_[3] += d, h_[4] += e;
    used_ = 0;
  }

  uint32_t h_[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  uint8_t block_[64] = {};
  size_t used_ = 0;
  uint64_t length_ = 0;
};

// ---- Byte helpers ----------------------------------------------------------------------------

uint32_t Be16(const uint8_t* p) { return (uint32_t{p[0]} << 8) | p[1]; }
uint32_t Be32(const uint8_t* p) {
  return (uint32_t{p[0]} << 24) | (uint32_t{p[1]} << 16) | (uint32_t{p[2]} << 8) | p[3];
}
uint64_t Be64(const uint8_t* p) { return (uint64_t{Be32(p)} << 32) | Be32(p + 4); }
uint32_t Le24(const uint8_t* p) { return uint32_t{p[0]} | (uint32_t{p[1]} << 8) | (uint32_t{p[2]} << 16); }
void PutBe32(uint8_t* p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v >> 24), p[1] = static_cast<uint8_t>(v >> 16);
  p[2] = static_cast<uint8_t>(v >> 8), p[3] = static_cast<uint8_t>(v);
}
void PutBe64(uint8_t* p, uint64_t v) {
  PutBe32(p, static_cast<uint32_t>(v >> 32));
  PutBe32(p + 4, static_cast<uint32_t>(v));
}

std::string PathText(const fs::path& path) {
  const std::u8string text = path.u8string();
  return {reinterpret_cast<const char*>(text.data()), text.size()};
}

std::string Utf8(std::u16string_view text) {
  std::string out;
  for (size_t i = 0; i < text.size(); ++i) {
    uint32_t c = text[i];
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < text.size() && text[i + 1] >= 0xDC00 &&
        text[i + 1] < 0xE000) {
      c = 0x10000 + ((c - 0xD800) << 10) + (text[++i] - 0xDC00);
    }
    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += static_cast<char>(0xC0 | (c >> 6));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      out += static_cast<char>(0xE0 | (c >> 12));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (c >> 18));
      out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return out;
}

std::u16string ReadUtf16Be(const uint8_t* p, size_t max_chars) {
  std::u16string out;
  for (size_t i = 0; i < max_chars; ++i) {
    const char16_t c = static_cast<char16_t>(Be16(p + i * 2));
    if (c == 0) break;
    out += c;
  }
  return out;
}

bool ReadBytes(const fs::path& path, size_t max_bytes, std::vector<uint8_t>* out,
               std::string* error) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    *error = "can't open it";
    return false;
  }
  std::error_code ec;
  const uintmax_t size = fs::file_size(path, ec);
  if (ec) {
    *error = std::format("can't read its size ({})", ec.message());
    return false;
  }
  out->resize(static_cast<size_t>(std::min<uintmax_t>(size, max_bytes)));
  if (!file.read(reinterpret_cast<char*>(out->data()), static_cast<std::streamsize>(out->size()))) {
    *error = "reading it failed";
    return false;
  }
  return true;
}

bool WriteBytes(const fs::path& path, const uint8_t* data, size_t size) {
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  if (!file) return false;
  file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
  return static_cast<bool>(file);
}

std::optional<PackageHeader> ParseHeader(const std::vector<uint8_t>& bytes, std::string* error) {
  if (bytes.size() < 4) {
    *error = "it's too short to be a package";
    return std::nullopt;
  }
  PackageHeader header;
  header.magic = Be32(bytes.data());
  if (header.magic != kMagicCon && header.magic != kMagicLive && header.magic != kMagicPirs) {
    *error = "it isn't an Xbox 360 package (no CON, LIVE or PIRS mark)";
    return std::nullopt;
  }
  if (bytes.size() < kHeaderBytes) {
    *error = "its header is cut short";
    return std::nullopt;
  }
  const uint8_t* p = bytes.data();
  header.content_type = Be32(p + 0x344);
  header.title_id = Be32(p + 0x360);
  header.profile_id = Be64(p + 0x371);
  // Display names: 9 languages of 128 characters from 0x411, English first.
  for (int language = 0; language < 9 && header.display_name.empty(); ++language) {
    header.display_name = ReadUtf16Be(p + 0x411 + language * 0x100, 0x80);
  }
  return header;
}

// A save or a folder name from a package: no path parts, nothing Windows can't store.
bool IsSafeName(std::string_view name) {
  if (name.empty() || name == "." || name == "..") return false;
  for (const char c : name) {
    const auto u = static_cast<unsigned char>(c);
    if (u < 0x20 || u >= 0x7F || std::strchr("<>:\"/\\|?*", c)) return false;
  }
  return name.back() != '.' && name.back() != ' ';
}

std::string Hex16(uint64_t v) { return std::format("{:016X}", v); }

std::string Upper(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return out;
}

std::optional<uint64_t> ParseXuid(std::string_view text) {
  if (text.size() != 16) return std::nullopt;
  uint64_t v = 0;
  for (const char c : text) {
    v <<= 4;
    if (c >= '0' && c <= '9') {
      v |= static_cast<uint64_t>(c - '0');
    } else if (c >= 'A' && c <= 'F') {
      v |= static_cast<uint64_t>(c - 'A' + 10);
    } else if (c >= 'a' && c <= 'f') {
      v |= static_cast<uint64_t>(c - 'a' + 10);
    } else {
      return std::nullopt;
    }
  }
  return v;
}

}  // namespace

// ---- STFS -------------------------------------------------------------------------------------

std::optional<PackageHeader> ReadPackageHeader(const fs::path& path, std::string* error) {
  std::vector<uint8_t> bytes;
  if (!ReadBytes(path, kHeaderBytes, &bytes, error)) return std::nullopt;
  return ParseHeader(bytes, error);
}

std::optional<StfsPackage> StfsPackage::Open(const fs::path& path, bool verify,
                                             std::string* error) {
  StfsPackage package;
  if (!ReadBytes(path, SIZE_MAX, &package.data_, error)) return std::nullopt;
  auto header = ParseHeader(package.data_, error);
  if (!header) return std::nullopt;
  package.header_ = *header;
  package.verify_ = verify;

  const uint8_t* p = package.data_.data();
  if (Be32(p + 0x3A9) != 0) {
    *error = "it's an SVOD package (a game or a large download), not a save";
    return std::nullopt;
  }
  const uint8_t* descriptor = p + 0x379;
  if (descriptor[0] != 0x24) {
    *error = std::format("its volume descriptor is {} bytes, not 36", descriptor[0]);
    return std::nullopt;
  }
  const uint8_t flags = descriptor[2];
  package.tables_per_level_ = (flags & 1) ? 1 : 2;
  package.root_secondary_ = (flags & 2) != 0;
  const uint32_t table_blocks = uint32_t{descriptor[3]} | (uint32_t{descriptor[4]} << 8);
  const uint32_t table_first = Le24(descriptor + 5);
  std::memcpy(package.top_hash_, descriptor + 8, 20);
  package.total_blocks_ = Be32(descriptor + 0x1C);
  const uint32_t header_size = Be32(p + 0x340);
  package.data_start_ = (uint64_t{header_size} + kBlockSize - 1) / kBlockSize * kBlockSize;
  if (package.data_start_ == 0) package.data_start_ = kBlockSize;
  package.block_step_[0] = kPerLevel[0] + package.tables_per_level_;
  package.block_step_[1] = kPerLevel[1] + (kPerLevel[0] + 1) * package.tables_per_level_;

  if (!package.ParseFileTable(table_first, table_blocks, error)) return std::nullopt;
  return package;
}

uint64_t StfsPackage::BlockToOffset(uint64_t block_index) const {
  uint64_t base = kPerLevel[0];
  uint64_t block = block_index;
  for (int level = 0; level < 3; ++level) {
    block += ((block_index + base) / base) * tables_per_level_;
    if (block_index < base) break;
    base *= kPerLevel[0];
  }
  return data_start_ + block * kBlockSize;
}

uint32_t StfsPackage::HashBlockNumber(uint32_t block, int level) const {
  if (level == 0) {
    if (block < kPerLevel[0]) return 0;
    uint32_t number = (block / kPerLevel[0]) * block_step_[0];
    number += ((block / kPerLevel[1]) + 1) * tables_per_level_;
    return block < kPerLevel[1] ? number : number + tables_per_level_;
  }
  if (level == 1) {
    if (block < kPerLevel[1]) return block_step_[0];
    return (block / kPerLevel[1]) * block_step_[1] + tables_per_level_;
  }
  return block_step_[1];
}

// The level 0 hash entry of a block (its SHA-1, then the next block of its chain). Walks down from
// the top table: in a package with two copies of each table, the level above says which is live.
const uint8_t* StfsPackage::HashEntry(uint32_t block, std::string* error) const {
  const int top = total_blocks_ > kPerLevel[1] ? 2 : total_blocks_ > kPerLevel[0] ? 1 : 0;
  bool secondary = tables_per_level_ == 2 && root_secondary_;
  const uint8_t* expected = top_hash_;
  for (int level = top; level >= 0; --level) {
    const uint64_t offset =
        data_start_ + uint64_t{HashBlockNumber(block, level)} * kBlockSize +
        (secondary ? kBlockSize : 0);
    if (offset + kBlockSize > data_.size()) {
      *error = std::format("a hash table of block {} is past the end of the package", block);
      return nullptr;
    }
    const uint8_t* table = data_.data() + offset;
    if (verify_ && !verified_tables_.contains(offset)) {
      if (std::memcmp(Sha1::Of(table, kBlockSize).data(), expected, 20) != 0) {
        *error = std::format("the level {} hash table of block {} doesn't match its hash", level,
                             block);
        return nullptr;
      }
      verified_tables_.insert(offset);
    }
    const uint32_t index = level == 0   ? block % kPerLevel[0]
                           : level == 1 ? (block / kPerLevel[0]) % kPerLevel[0]
                                        : (block / kPerLevel[1]) % kPerLevel[0];
    const uint8_t* entry = table + index * 0x18;
    if (level == 0) return entry;
    expected = entry;
    secondary = tables_per_level_ == 2 && (Be32(entry + 0x14) & 0x40000000) != 0;
  }
  return nullptr;
}

const uint8_t* StfsPackage::DataBlock(uint32_t block, std::string* error) const {
  if (block >= total_blocks_) {
    *error = std::format("block {} is past the package's {} blocks", block, total_blocks_);
    return nullptr;
  }
  const uint64_t offset = BlockToOffset(block);
  if (offset + kBlockSize > data_.size()) {
    *error = std::format("block {} is past the end of the file", block);
    return nullptr;
  }
  return data_.data() + offset;
}

bool StfsPackage::ParseFileTable(uint32_t first_block, uint32_t block_count, std::string* error) {
  uint32_t block = first_block;
  for (uint32_t n = 0; n < block_count; ++n) {
    const uint8_t* table = DataBlock(block, error);
    if (!table) return false;
    const uint8_t* hash = HashEntry(block, error);
    if (!hash) return false;
    if (verify_ && std::memcmp(Sha1::Of(table, kBlockSize).data(), hash, 20) != 0) {
      *error = std::format("file table block {} doesn't match its hash", block);
      return false;
    }
    for (uint32_t m = 0; m < kBlockSize / 0x40; ++m) {
      const uint8_t* e = table + m * 0x40;
      if (e[0] == 0) break;
      const uint8_t flags = e[0x28];
      const std::string name(reinterpret_cast<const char*>(e),
                             std::min<size_t>(flags & 0x3F, 40));
      const uint32_t parent = Be16(e + 0x32);  // the parent's index in the table, 0xFFFF: root
      StfsEntry entry;
      entry.directory = (flags & 0x80) != 0;
      entry.start_block = Le24(e + 0x2F);
      entry.size = Be32(e + 0x34);
      if (!IsSafeName(name)) {
        *error = std::format("it holds a file with an unusable name ('{}')", name);
        return false;
      }
      if (parent != 0xFFFF && (parent >= entries_.size() || !entries_[parent].directory)) {
        *error = std::format("'{}' names a folder that isn't one before it", name);
        return false;
      }
      entry.path = parent == 0xFFFF ? name : entries_[parent].path + "/" + name;
      entries_.push_back(std::move(entry));
    }
    if (n + 1 < block_count) {
      block = Be32(hash + 0x14) & kEndOfChain;
      if (block == kEndOfChain) break;
    }
  }
  return true;
}

bool StfsPackage::ReadFile(const StfsEntry& entry, std::vector<uint8_t>* out,
                           std::string* error) const {
  out->clear();
  out->reserve(entry.size);
  uint32_t block = entry.start_block;
  uint32_t remaining = entry.size;
  while (remaining > 0) {
    if (block == kEndOfChain) {
      *error = std::format("'{}' ends {} bytes early", entry.path, remaining);
      return false;
    }
    const uint8_t* data = DataBlock(block, error);
    if (!data) return false;
    const uint8_t* hash = HashEntry(block, error);
    if (!hash) return false;
    if (verify_ && std::memcmp(Sha1::Of(data, kBlockSize).data(), hash, 20) != 0) {
      *error = std::format("block {} of '{}' doesn't match its hash", block, entry.path);
      return false;
    }
    const uint32_t length = std::min(remaining, kBlockSize);
    out->insert(out->end(), data, data + length);
    remaining -= length;
    block = Be32(hash + 0x14) & kEndOfChain;
  }
  return true;
}

// ---- Import -----------------------------------------------------------------------------------

std::string_view SaveKind(std::string_view name) {
  const size_t space = name.find(' ');
  return space == std::string_view::npos ? name : name.substr(0, space);
}

bool IsSingletonKind(std::string_view kind) {
  return kind == "PROFILE" || kind == "BUILDYOURAI" || kind == "HOCKEYCARD";
}

namespace {

// One save found in the source: an STFS package, or a folder another emulator extracted.
struct Candidate {
  fs::path path;
  bool folder = false;
  uint64_t profile_id = 0;
  std::string name;  // the save's name, as the game gave it (its folder and file name)
  std::u16string display_name;
};

// A gamer profile package (Content/<XUID>/FFFE07D1/00010000/<XUID>).
struct ProfileCandidate {
  fs::path path;
  uint64_t profile_id = 0;
};

class Importer {
 public:
  explicit Importer(const Options& options) : options_(options) {}

  Report Run() {
    std::error_code ec;
    if (!fs::exists(options_.source, ec)) {
      Log(std::format("Nothing to import: {} doesn't exist.", PathText(options_.source)));
      ++report_.failed;
      return report_;
    }
    if (IsInside(options_.source, options_.user_root)) {
      Log("The source is inside the game's own save folder; point at the package or USB folder.");
      ++report_.failed;
      return report_;
    }
    Log(std::format("Looking for saves in {}", PathText(options_.source)));
    if (fs::is_directory(options_.source, ec)) {
      Scan(options_.source);
    } else {
      Consider(options_.source, /*named=*/true);
    }

    if (!ChooseProfile()) return report_;
    PickSingletons();
    for (const Candidate& save : saves_) Install(save);
    for (const ProfileCandidate& profile : profiles_) {
      if (!chosen_profile_ || profile.profile_id == *chosen_profile_) {
        ImportAchievements(profile);
      } else {
        Log(std::format("Skipped gamer profile {}: the saves are profile {}'s.",
                        Hex16(profile.profile_id), Hex16(*chosen_profile_)));
        ++report_.skipped;
      }
    }
    if (report_.imported == 0 && report_.achievements == 0 && report_.failed == 0) {
      Log("No NHL Legacy saves found there.");
    }
    return report_;
  }

 private:
  void Log(std::string_view line) const {
    if (options_.log) options_.log(line);
  }

  static bool IsInside(const fs::path& inner, const fs::path& outer) {
    std::error_code ec;
    const fs::path a = fs::weakly_canonical(inner, ec);
    const fs::path b = fs::weakly_canonical(outer, ec);
    if (b.empty()) return false;
    auto [end_b, end_a] = std::mismatch(b.begin(), b.end(), a.begin(), a.end());
    return end_b == b.end();
  }

  void Scan(const fs::path& root) {
    std::error_code ec;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
      const fs::directory_entry& entry = *it;
      std::error_code type_ec;
      if (entry.is_directory(type_ec)) {
        if (IsExtractedSave(entry.path())) {
          ConsiderFolder(entry.path());
          it.disable_recursion_pending();
        }
        continue;
      }
      if (entry.is_regular_file(type_ec)) Consider(entry.path(), /*named=*/false);
    }
    if (ec) Log(std::format("  (stopped looking at {}: {})", PathText(root), ec.message()));
  }

  // <...>/454109EC/00000001/<save>/ holding files: a save another emulator (Xenia) extracted.
  static bool IsExtractedSave(const fs::path& path) {
    const fs::path type = path.parent_path();
    const fs::path title = type.parent_path();
    if (Upper(PathText(type.filename())) != "00000001" ||
        Upper(PathText(title.filename())) != "454109EC") {
      return false;
    }
    std::error_code ec;
    for (const fs::directory_entry& e : fs::directory_iterator(path, ec)) {
      if (e.is_regular_file(ec)) return true;
    }
    return false;
  }

  void ConsiderFolder(const fs::path& path) {
    Candidate save;
    save.path = path;
    save.folder = true;
    save.name = PathText(path.filename());
    const fs::path title = path.parent_path().parent_path();
    save.profile_id = ParseXuid(PathText(title.parent_path().filename())).value_or(0);
    // Its display name, when the emulator kept the header file next to it.
    const fs::path header = title / "Headers" / "00000001" / (save.name + ".header");
    std::vector<uint8_t> bytes;
    std::string error;
    if (ReadBytes(header, 0x148, &bytes, &error) && bytes.size() >= 0x108) {
      save.display_name = ReadUtf16Be(bytes.data() + 8, 0x80);
    }
    if (!IsSafeName(save.name) || save.name.size() > kMaxNameLength) {
      Log(std::format("Skipped {}: not a usable save name.", PathText(path)));
      ++report_.skipped;
      return;
    }
    Log(std::format("Found extracted save '{}' (profile {})", save.name, Hex16(save.profile_id)));
    saves_.push_back(std::move(save));
  }

  // A file: a package of this game's saves, a gamer profile, or something to pass over. Files
  // the user named are reported whatever they are; files found in a folder only when they're
  // packages.
  void Consider(const fs::path& path, bool named) {
    std::string error;
    auto header = ReadPackageHeader(path, &error);
    if (!header) {
      if (named) {
        Log(std::format("Can't import {}: {}.", PathText(path), error));
        ++report_.failed;
      }
      return;
    }
    const std::string file = PathText(path.filename());
    if (header->content_type == kProfileType) {
      Log(std::format("Found gamer profile {} ({})", Hex16(header->profile_id), file));
      profiles_.push_back({path, header->profile_id});
      return;
    }
    if (header->title_id != kTitleId) {
      Log(std::format("Skipped {}: it's for another game (title {:08X}).", file,
                      header->title_id));
      ++report_.skipped;
      return;
    }
    if (header->content_type != kSavedGameType) {
      Log(std::format("Skipped {}: NHL Legacy content of type {:08X}, not a save.", file,
                      header->content_type));
      ++report_.skipped;
      return;
    }
    Candidate save;
    save.path = path;
    save.profile_id = header->profile_id;
    save.display_name = header->display_name;
    save.name = file;
    saves_.push_back(std::move(save));
    Log(std::format("Found save {} \"{}\" (profile {})", file, Utf8(header->display_name),
                    Hex16(header->profile_id)));
  }

  // Saves from more than one console profile can't all go into the one profile here.
  bool ChooseProfile() {
    std::map<uint64_t, int> counts;
    for (const Candidate& save : saves_) ++counts[save.profile_id];
    if (options_.profile) {
      chosen_profile_ = options_.profile;
      if (!counts.contains(*options_.profile) &&
          std::none_of(profiles_.begin(), profiles_.end(), [&](const ProfileCandidate& p) {
            return p.profile_id == *options_.profile;
          })) {
        Log(std::format("Nothing from profile {} there.", Hex16(*options_.profile)));
        ++report_.failed;
        return false;
      }
    } else if (counts.size() > 1) {
      Log("These saves come from more than one Xbox profile. Choose one with --profile:");
      for (const auto& [id, count] : counts) {
        Log(std::format("  --profile {}   ({} saves)", Hex16(id), count));
      }
      report_.needs_profile_choice = true;
      ++report_.failed;
      return false;
    } else if (counts.size() == 1) {
      chosen_profile_ = counts.begin()->first;
    } else if (profiles_.size() > 1) {
      Log("More than one gamer profile there. Choose one with --profile:");
      for (const ProfileCandidate& p : profiles_) Log(std::format("  --profile {}", Hex16(p.profile_id)));
      report_.needs_profile_choice = true;
      ++report_.failed;
      return false;
    }
    if (chosen_profile_) {
      std::erase_if(saves_, [&](const Candidate& s) { return s.profile_id != *chosen_profile_; });
    }
    return true;
  }

  // The game keeps one PROFILE, BUILDYOURAI and HOCKEYCARD. If the source has two of a kind, the
  // newest (the name ends in its date and time) wins.
  void PickSingletons() {
    // The same save twice (a package and an extracted copy, say): the first found goes in.
    std::set<std::string> seen;
    std::erase_if(saves_, [&](const Candidate& s) {
      if (seen.insert(s.name).second) return false;
      Log(std::format("Skipped {}: {} is already being imported.", PathText(s.path), s.name));
      ++report_.skipped;
      return true;
    });
    std::map<std::string, std::string> newest;
    for (const Candidate& save : saves_) {
      const std::string kind(SaveKind(save.name));
      if (IsSingletonKind(kind) && save.name > newest[kind]) newest[kind] = save.name;
    }
    std::erase_if(saves_, [&](const Candidate& s) {
      const std::string kind(SaveKind(s.name));
      if (!IsSingletonKind(kind) || s.name == newest[kind]) return false;
      Log(std::format("Skipped {}: an older {} than {}.", s.name, kind, newest[kind]));
      ++report_.skipped;
      return true;
    });
  }

  fs::path ContentRoot() const {
    return options_.user_root / Hex16(kLocalXuid) / std::format("{:08X}", kTitleId);
  }
  fs::path SaveFolder(std::string_view name) const {
    return ContentRoot() / "00000001" / fs::path(std::u8string(name.begin(), name.end()));
  }
  fs::path HeaderFile(std::string_view name) const {
    std::string file(name);
    file += ".header";
    return ContentRoot() / "Headers" / "00000001" / fs::path(std::u8string(file.begin(), file.end()));
  }

  fs::path BackupRoot() {
    if (report_.backup.empty()) {
      const std::time_t now = std::time(nullptr);
      std::tm local{};
#ifdef _WIN32
      localtime_s(&local, &now);
#else
      localtime_r(&now, &local);
#endif
      char stamp[32];
      std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local);
      report_.backup = options_.user_root / "save-backups" / stamp;
    }
    return report_.backup;
  }

  // Moves a save (its folder and header) into the backup, keeping its path under the save root.
  bool BackUp(std::string_view name) {
    for (const fs::path& from : {SaveFolder(name), HeaderFile(name)}) {
      std::error_code ec;
      if (!fs::exists(from, ec)) continue;
      const fs::path to = BackupRoot() / fs::relative(from, options_.user_root, ec);
      if (options_.dry_run) continue;
      fs::create_directories(to.parent_path(), ec);
      fs::rename(from, to, ec);
      if (ec) {
        Log(std::format("  Can't move {} into the backup: {}", PathText(from), ec.message()));
        return false;
      }
    }
    return true;
  }

  // The saves of the game here this import replaces: the same name, and for a PROFILE,
  // BUILDYOURAI or HOCKEYCARD every save of that kind.
  std::vector<std::string> Replaced(std::string_view name) const {
    std::vector<std::string> names;
    const std::string_view kind = SaveKind(name);
    std::error_code ec;
    for (const fs::directory_entry& e : fs::directory_iterator(ContentRoot() / "00000001", ec)) {
      const std::string existing = PathText(e.path().filename());
      if (existing == name || (IsSingletonKind(kind) && SaveKind(existing) == kind)) {
        names.push_back(existing);
      }
    }
    // A header left without its folder.
    if (std::find(names.begin(), names.end(), name) == names.end() &&
        fs::exists(HeaderFile(name), ec)) {
      names.emplace_back(name);
    }
    return names;
  }

  // Reads the save's files: from the package (checked against its hashes) or the folder.
  bool ReadSave(const Candidate& save, std::vector<std::pair<std::string, std::vector<uint8_t>>>* files,
                std::vector<std::string>* folders, std::string* error) {
    if (save.folder) {
      std::error_code ec;
      for (fs::recursive_directory_iterator it(save.path, ec), end; !ec && it != end;
           it.increment(ec)) {
        const std::u8string generic = fs::relative(it->path(), save.path, ec).generic_u8string();
        const std::string relative(generic.begin(), generic.end());
        if (it->is_directory(ec)) {
          folders->push_back(relative);
        } else {
          std::vector<uint8_t> bytes;
          if (!ReadBytes(it->path(), SIZE_MAX, &bytes, error)) return false;
          files->emplace_back(relative, std::move(bytes));
        }
      }
      if (ec) *error = ec.message();
      return !ec;
    }
    auto package = StfsPackage::Open(save.path, options_.verify, error);
    if (!package) return false;
    for (const StfsEntry& entry : package->entries()) {
      if (entry.directory) {
        folders->push_back(entry.path);
        continue;
      }
      std::vector<uint8_t> bytes;
      if (!package->ReadFile(entry, &bytes, error)) return false;
      files->emplace_back(entry.path, std::move(bytes));
    }
    return true;
  }

  void Install(Candidate save) {
    std::vector<std::pair<std::string, std::vector<uint8_t>>> files;
    std::vector<std::string> folders;
    std::string error;
    if (!ReadSave(save, &files, &folders, &error)) {
      Log(std::format("Can't import {}: {}.", PathText(save.path.filename()), error));
      ++report_.failed;
      return;
    }
    // The game names a save's one file after the save. A renamed package keeps the name inside.
    std::vector<const std::string*> root_files;
    for (const auto& [path, bytes] : files) {
      if (path.find('/') == std::string::npos) root_files.push_back(&path);
    }
    if (root_files.size() == 1 && *root_files[0] != save.name) {
      Log(std::format("  {} holds '{}'; importing it under that name.", save.name, *root_files[0]));
      save.name = *root_files[0];
    }
    if (!IsSafeName(save.name) || save.name.size() > kMaxNameLength) {
      Log(std::format("Can't import {}: '{}' isn't a name the game can use (42 characters at "
                      "most).", PathText(save.path.filename()), save.name));
      ++report_.failed;
      return;
    }
    if (save.display_name.empty()) save.display_name = std::u16string(save.name.begin(), save.name.end());

    const std::vector<std::string> replaced = Replaced(save.name);
    for (const std::string& old : replaced) {
      Log(std::format("  {} replaces {} (kept in the backup)", save.name, old));
    }
    if (options_.dry_run) {
      Log(std::format("Would import {} ({} files)", save.name, files.size()));
      ++report_.imported;
      return;
    }

    // Written to a staging folder first (outside the content folder, where the game would list
    // it), so a failure leaves the old save in place.
    const fs::path target = SaveFolder(save.name);
    const fs::path staging =
        options_.user_root / "save-import-staging" / fs::path(std::u8string(save.name.begin(), save.name.end()));
    std::error_code ec;
    fs::remove_all(staging, ec);
    fs::create_directories(staging, ec);
    bool ok = !ec;
    for (const std::string& folder : folders) {
      fs::create_directories(staging / fs::path(std::u8string(folder.begin(), folder.end())), ec);
      ok = ok && !ec;
    }
    for (const auto& [path, bytes] : files) {
      const fs::path out = staging / fs::path(std::u8string(path.begin(), path.end()));
      fs::create_directories(out.parent_path(), ec);
      ok = ok && WriteBytes(out, bytes.data(), bytes.size());
    }
    if (!ok) {
      fs::remove_all(staging, ec);
      Log(std::format("Can't import {}: writing to {} failed.", save.name, PathText(staging)));
      ++report_.failed;
      return;
    }
    for (const std::string& old : replaced) {
      if (!BackUp(old)) {
        fs::remove_all(staging, ec);
        ++report_.failed;
        return;
      }
    }
    fs::create_directories(target.parent_path(), ec);
    fs::rename(staging, target, ec);
    const std::error_code moved = ec;
    if (moved) fs::remove_all(staging, ec);
    fs::remove(staging.parent_path(), ec);  // only once it's empty
    if (moved) {
      Log(std::format("Can't import {}: {}.", save.name, moved.message()));
      ++report_.failed;
      return;
    }
    if (!WriteHeader(save)) {
      Log(std::format("  Warning: couldn't write {}; the game will list the save by its file name.",
                      PathText(HeaderFile(save.name))));
    }
    Log(std::format("Imported {} ({} files)", save.name, files.size()));
    ++report_.imported;
  }

  // The SDK's content header (XCONTENT_AGGREGATE_DATA, big-endian, 0x148 bytes): the name the
  // game's save list shows.
  bool WriteHeader(const Candidate& save) const {
    std::array<uint8_t, 0x148> h{};
    PutBe32(h.data(), 1);  // device: the hard drive
    PutBe32(h.data() + 4, kSavedGameType);
    for (size_t i = 0; i < std::min<size_t>(save.display_name.size(), 127); ++i) {
      h[8 + i * 2] = static_cast<uint8_t>(save.display_name[i] >> 8);
      h[9 + i * 2] = static_cast<uint8_t>(save.display_name[i]);
    }
    std::memcpy(h.data() + 0x108, save.name.data(), std::min(save.name.size(), kMaxNameLength));
    PutBe64(h.data() + 0x138, kLocalXuid);
    PutBe32(h.data() + 0x140, kTitleId);
    std::error_code ec;
    const fs::path path = HeaderFile(save.name);
    fs::create_directories(path.parent_path(), ec);
    return WriteBytes(path, h.data(), h.size());
  }

  // ---- Achievements from a gamer profile --------------------------------------------------

  // The profile package holds a GPD (an XDBF database) per title played; NHL Legacy's lists its
  // achievements, the unlocked ones flagged with the time they were earned.
  void ImportAchievements(const ProfileCandidate& profile) {
    std::string error;
    auto package = StfsPackage::Open(profile.path, options_.verify, &error);
    if (!package) {
      Log(std::format("Can't read gamer profile {}: {}.", Hex16(profile.profile_id), error));
      ++report_.failed;
      return;
    }
    const std::string gpd_name = std::format("{:08X}.GPD", kTitleId);
    const StfsEntry* gpd = nullptr;
    for (const StfsEntry& e : package->entries()) {
      if (Upper(e.path) == gpd_name) gpd = &e;
    }
    if (!gpd) {
      Log(std::format("Gamer profile {} has no NHL Legacy achievements.", Hex16(profile.profile_id)));
      return;
    }
    std::vector<uint8_t> bytes;
    if (!package->ReadFile(*gpd, &bytes, &error)) {
      Log(std::format("Can't read the achievements in profile {}: {}.", Hex16(profile.profile_id),
                      error));
      ++report_.failed;
      return;
    }
    std::map<uint32_t, uint64_t> unlocked;
    if (!ParseGpdUnlocks(bytes, &unlocked, &error)) {
      Log(std::format("Can't read the achievements in profile {}: {}.", Hex16(profile.profile_id),
                      error));
      ++report_.failed;
      return;
    }
    MergeUnlocks(unlocked);
  }

  static bool ParseGpdUnlocks(const std::vector<uint8_t>& gpd, std::map<uint32_t, uint64_t>* out,
                              std::string* error) {
    if (gpd.size() < 0x18 || Be32(gpd.data()) != 0x58444246) {  // 'XDBF'
      *error = "its title database has no XDBF mark";
      return false;
    }
    const uint32_t entry_table = Be32(gpd.data() + 8);
    const uint32_t entry_count = Be32(gpd.data() + 12);
    const uint32_t free_table = Be32(gpd.data() + 16);
    const uint64_t data_start = 0x18 + uint64_t{entry_table} * 18 + uint64_t{free_table} * 8;
    if (entry_count > entry_table || data_start > gpd.size()) {
      *error = "its title database's tables don't fit";
      return false;
    }
    for (uint32_t i = 0; i < entry_count; ++i) {
      const uint8_t* e = gpd.data() + 0x18 + i * 18;
      const uint32_t ns = Be16(e);
      const uint64_t id = Be64(e + 2);
      const uint64_t offset = data_start + Be32(e + 10);
      const uint32_t length = Be32(e + 14);
      if (ns != 1 || id >= 0x100000000ull) continue;  // achievements, not the sync records
      if (length < 0x1C || offset + length > gpd.size()) continue;
      const uint8_t* a = gpd.data() + offset;
      const uint32_t flags = Be32(a + 16);
      if ((flags & 0x00030000) == 0) continue;  // earned (offline 0x20000, online 0x10000)
      (*out)[Be32(a + 4)] = Be64(a + 20);
    }
    return true;
  }

  // Adds the unlocks to the SDK's local record (<user root>/achievements/454109EC.toml), in its
  // own format. Unlocks already there keep their time.
  void MergeUnlocks(const std::map<uint32_t, uint64_t>& unlocked) {
    const fs::path path = options_.user_root / "achievements" / std::format("{:08X}.toml", kTitleId);
    std::map<uint32_t, uint64_t> merged;
    std::string error;
    std::vector<uint8_t> bytes;
    std::error_code ec;
    const bool existed = fs::exists(path, ec);
    if (existed && ReadBytes(path, SIZE_MAX, &bytes, &error)) {
      std::string text(bytes.begin(), bytes.end());
      uint32_t current = 0;
      size_t pos = 0;
      while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.starts_with("[unlocked.") && line.ends_with("]")) {
          current = static_cast<uint32_t>(std::strtoul(line.c_str() + 10, nullptr, 10));
          merged[current] = 0;
        } else if (current && line.starts_with("filetime")) {
          const size_t eq = line.find('=');
          if (eq != std::string::npos) merged[current] = std::strtoull(line.c_str() + eq + 1, nullptr, 10);
        }
      }
    }
    int added = 0;
    for (const auto& [id, time] : unlocked) {
      if (id == 0 || merged.contains(id)) continue;
      merged[id] = time;
      ++added;
    }
    Log(std::format("Achievements: {} earned on the console, {} new here", unlocked.size(), added));
    report_.achievements += added;
    if (added == 0 || options_.dry_run) return;
    if (existed) {
      const fs::path to = BackupRoot() / fs::relative(path, options_.user_root, ec);
      fs::create_directories(to.parent_path(), ec);
      fs::copy_file(path, to, fs::copy_options::overwrite_existing, ec);
      if (ec) {
        Log(std::format("  Can't back up {}: {}; achievements not imported.", PathText(path),
                        ec.message()));
        ++report_.failed;
        report_.achievements -= added;
        return;
      }
    }
    std::string content = "# Achievement unlock state managed by the ReXGlue runtime\n\n";
    for (const auto& [id, time] : merged) {
      content += std::format("[unlocked.{}]\nfiletime = {}\n\n", id, time);
    }
    fs::create_directories(path.parent_path(), ec);
    if (!WriteBytes(path, reinterpret_cast<const uint8_t*>(content.data()), content.size())) {
      Log(std::format("  Can't write {}.", PathText(path)));
      ++report_.failed;
      report_.achievements -= added;
    }
  }

  const Options& options_;
  Report report_;
  std::vector<Candidate> saves_;
  std::vector<ProfileCandidate> profiles_;
  std::optional<uint64_t> chosen_profile_;
};

}  // namespace

Report Import(const Options& options) { return Importer(options).Run(); }

}  // namespace nhllegacy::saveimport
