// nhllegacy - ReXGlue Recompiled Project
//
// The mods folder (M5): files in mods\ take the place of the game's own, without touching the
// player's copy of the game.
//
// Where: mods beside the game folder (title.game_root), as boot-art is: game\mods in a source
// checkout. When the game runs from a disc image, mods beside nhllegacy.exe, wherever the disc
// image is (BesideGameFolder). --nhllegacy.mods_folder names another; --nhllegacy.mods=false
// turns them all off.
//
// A mod is a folder in mods\. Its files mirror the game's folder:
// - A file at a game file's path replaces that file whole (mods\MyMod\options.viv).
// - A folder named after an archive holds files that replace that archive's entries, at their
//   names in it, which have folders
//   (mods\MyMod\cacherender.big\rendering\icesurface\centerlogo_27_cm.rx2).
// - An entry that is itself a BIGF archive (most .big entries in cache.big, cacheboot.big and
//   nocache.big: menus, APT movies) is a folder too, its files by their names in it
//   (mods\MyMod\cache.big\fe\ion\artassets\teamlogoswide\w27.big\42). They go in as they are;
//   when the game's file was RefPack-packed, the new one is stored in a RefPack stream of
//   literals, so the game's unpacker still reads it.
// Only files the game already has can be replaced: a name it doesn't have is logged and left out.
// scripts/nhl-assets.py lists the archives and extracts their files with these same paths.
//
// mods\load-order.txt lists the mods, one folder name a line, '#' for a comment. Lower in the list
// wins where two mods replace the same file (the log says which). A mod folder the list doesn't
// name is added at the end, so a new mod is on as soon as it's dropped in; a mod is turned off by
// putting '#' before its line. The file is written when it's missing.
//
// Two folders have fixed slots after every listed mod (POST-1.0-PLAN.md, "Ready for the
// importers"): mods\imported (what the importers write from the player's other EA games; "Remove
// imported content" deletes it and nothing else), then mods\my (the player's own edits, last, so
// they win over everything). They aren't added to load-order.txt; a "# imported" line there turns
// one off, and naming one puts it at that line instead.
//
// Scale (the importers write thousands of files): a mod's file is opened only while it's read, so
// no number of replaced files runs out of the C runtime's open streams (512 by default); a BIGF's
// entries are looked up by name in a map; and the log lists the first kListedPerArchive
// replacements of each archive, then counts the rest.
//
// How: SDK patch 0029 (rex/filesystem/file_overlay.h) asks this file about every game file the
// title opens for reading. For an archive with replaced entries, the title gets the original cut
// at each replaced entry: the new file in its place, and every entry after it moved by how much
// the new files before it grew (rounded to the archive's alignment), its table entry with it. The
// entries keep their order and the gaps between them, because the title reads some archives front
// to back and skips each gap by reading it into a 4 KB buffer on its stack (sub_82821CF8): new
// files put after the archive's end made it skip the whole archive there and overrun the stack.
// The original's bytes are read as they are, so nothing is copied and its data isn't touched. A
// nested BIGF with replaced files is rebuilt the same way in memory (its files 64-byte aligned)
// and goes in as a replaced entry. The new layout is built once, the first time the title opens
// the archive, from the original as the title sees it (a folder or a disc image alike).
//
// The archives (scripts/vp6-check.py, exitmenu-check.py):
// - EA "EB" v3, all fields big-endian: count at +4, offset shift at +10, name table at +12 (size
//   +16), a name's length at +20, a folder name's at +21, the folder count at +22 (u16), the
//   archive's size at +28. Entries from 0x30, 16 bytes each: offset >> shift, 0, size, a hash of
//   the name. Each name is a u16 folder index and the file name; the folder names follow, 16-byte
//   aligned. A file's name in the archive is its folder, '/', and its name ("rendering/jersey/
//   jersey_0_0_2_0_0_0.rx2"): file names alone repeat (cacherender.big has 94 twice or more).
//   The hash isn't any common hash of the name or the data; names don't change here, so it's
//   kept.
// - BIGF: 'BIGF', the size little-endian at +4, the count and the table's end (big-endian) at +8
//   and +12; entries from +16: offset, size (big-endian), name and a NUL. Then "L288" and 4 more
//   bytes, then the files, each 64-byte aligned.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>
#include <rex/types.h>

#if __has_include(<rex/filesystem/file_overlay.h>)
#include <rex/filesystem/file_overlay.h>
#endif

#include "nhllegacy_settings.h"

namespace nhllegacy {

namespace {

namespace fs = std::filesystem;

std::string Lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

// A path or entry name as the lookups compare it: lower case, backslashes.
std::string Key(std::string_view text) {
  std::string out = Lower(text);
  std::replace(out.begin(), out.end(), '/', '\\');
  return out;
}

std::string Utf8(const fs::path& path) {
  const std::u8string text = path.u8string();
  return std::string(text.begin(), text.end());
}

// A file of a mod, and where it came from.
struct ModFile {
  std::string mod;
  fs::path path;
  u64 size = 0;
};

// What the mods put in place under one game path: the whole file, or files inside it when the
// game file is an archive (keys are paths inside it, Key()'d).
struct Target {
  std::optional<ModFile> whole;
  std::map<std::string, ModFile> inside;
};

// Built by InstallMods before the title runs; read only after.
std::map<std::string, Target> g_targets;
fs::path g_folder;

u32 Be32(const u8* p) {
  return (u32{p[0]} << 24) | (u32{p[1]} << 16) | (u32{p[2]} << 8) | u32{p[3]};
}

void PutBe32(u8* p, u32 v) {
  p[0] = static_cast<u8>(v >> 24);
  p[1] = static_cast<u8>(v >> 16);
  p[2] = static_cast<u8>(v >> 8);
  p[3] = static_cast<u8>(v);
}

u64 AlignUp(u64 value, u64 alignment) {
  return (value + alignment - 1) / alignment * alignment;
}

// The mods folder: --nhllegacy.mods_folder, else mods beside the game (BesideGameFolder).
fs::path ModsFolder() {
  const std::string& named = GetSettings().mods_folder.Get();
  if (!named.empty()) return fs::path(std::u8string(named.begin(), named.end()));
  const fs::path beside = BesideGameFolder();
  return beside.empty() ? fs::path() : beside / "mods";
}

// The folders with fixed slots, in their order after the listed mods.
constexpr std::string_view kSlotFolders[] = {"imported", "my"};

bool IsSlotFolder(std::string_view name) {
  const std::string lower = Lower(name);
  return std::find(std::begin(kSlotFolders), std::end(kSlotFolders), lower) !=
         std::end(kSlotFolders);
}

// The mods in load order (first loses), from load-order.txt, adding any folder it doesn't name,
// then the slot folders it doesn't name.
std::vector<std::string> LoadOrder(const fs::path& folder) {
  std::error_code ec;
  std::vector<std::string> folders;
  for (const auto& entry : fs::directory_iterator(folder, ec)) {
    if (entry.is_directory(ec)) folders.push_back(Utf8(entry.path().filename()));
  }
  std::sort(folders.begin(), folders.end(),
            [](const std::string& a, const std::string& b) { return Lower(a) < Lower(b); });

  const fs::path list = folder / "load-order.txt";
  std::vector<std::string> order;
  std::set<std::string> named;  // Lower(), commented out ones too
  bool exists = false;
  if (std::ifstream in(list); in) {
    exists = true;
    std::string line;
    while (std::getline(in, line)) {
      while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
        line.pop_back();
      }
      const size_t start = line.find_first_not_of(" \t");
      if (start == std::string::npos) continue;
      std::string_view text = std::string_view(line).substr(start);
      const bool off = text.starts_with('#');
      if (off) {
        text.remove_prefix(1);
        const size_t name_start = text.find_first_not_of(" \t");
        if (name_start == std::string_view::npos) continue;
        text.remove_prefix(name_start);
      }
      const std::string name(text);
      named.insert(Lower(name));
      if (off) continue;
      if (std::find_if(folders.begin(), folders.end(), [&](const std::string& f) {
            return Lower(f) == Lower(name);
          }) == folders.end()) {
        REXLOG_WARN("nhllegacy: mods: load-order.txt names '{}', which isn't a folder in {}",
                    name, Utf8(folder));
        continue;
      }
      order.push_back(name);
    }
  }
  std::vector<std::string> added;
  for (const std::string& f : folders) {
    if (!named.contains(Lower(f)) && !IsSlotFolder(f)) added.push_back(f);
  }
  if (!exists || !added.empty()) {
    std::ofstream out(list, std::ios::app);
    if (!exists) {
      out << "# The mods in this folder, in the order they load: lower in the list wins where two\n"
             "# replace the same file. Put # before a mod to turn it off. A new mod folder is added\n"
             "# at the end the next time the game starts.\n"
             "# Two folders load after all of these without being listed: imported (content the\n"
             "# importers bring from your other EA games), then my (your own edits). A line\n"
             "# \"# imported\" turns it off; naming it here puts it at that line instead.\n";
    }
    for (const std::string& f : added) {
      out << f << "\n";
      order.push_back(f);
    }
    if (exists) {
      REXLOG_INFO("nhllegacy: mods: added to load-order.txt: {}", [&] {
        std::string names;
        for (const std::string& f : added) names += (names.empty() ? "" : ", ") + f;
        return names;
      }());
    }
  }
  for (const std::string_view slot : kSlotFolders) {
    const auto found = std::find_if(folders.begin(), folders.end(),
                                    [&](const std::string& f) { return Lower(f) == slot; });
    if (found != folders.end() && !named.contains(std::string(slot))) order.push_back(*found);
  }
  return order;
}

// How many replacements of one archive the log lists by name; the rest are counted.
constexpr size_t kListedPerArchive = 40;

struct ListBudget {
  size_t listed = 0, unlisted = 0;
  bool Take() {
    if (listed < kListedPerArchive) {
      ++listed;
      return true;
    }
    ++unlisted;
    return false;
  }
};

// Files a later mod took over from an earlier one: listed up to kListedPerArchive, then counted.
ListBudget g_overrides;

// The first bytes (up to 5) of a file, enough for IsRefPack; empty if it can't be read.
std::vector<u8> ReadLead(const fs::path& path, u64 size) {
  std::vector<u8> lead(static_cast<size_t>(std::min<u64>(size, 5)));
  std::ifstream in(path, std::ios::binary);
  in.read(reinterpret_cast<char*>(lead.data()), static_cast<std::streamsize>(lead.size()));
  if (!in || in.gcount() != static_cast<std::streamsize>(lead.size())) lead.clear();
  return lead;
}

// The first bytes of the files that replace a nested archive's (a path with a .big folder after the
// game file's), read on worker threads from InstallMods: a nested archive's layout needs them
// (whether a file is RefPack packed), and opening thousands of files one after another takes about
// a second on Windows, on the loader thread when the game first opens the archive.
struct Leads {
  std::map<fs::path, size_t> index;  // built before the workers start; read only after
  std::vector<std::vector<u8>> bytes;
  std::shared_future<void> ready;
};
Leads g_leads;

void PrefetchLeads(const std::vector<std::pair<fs::path, u64>>& files) {
  for (const auto& [path, size] : files) {
    if (g_leads.index.emplace(path, g_leads.bytes.size()).second) g_leads.bytes.emplace_back();
  }
  std::vector<std::pair<fs::path, u64>> unique(g_leads.bytes.size());
  for (const auto& [path, size] : files) unique[g_leads.index[path]] = {path, size};
  g_leads.ready = std::async(std::launch::async, [unique = std::move(unique)] {
                    std::atomic<size_t> next{0};
                    auto work = [&] {
                      for (size_t k; (k = next++) < unique.size();) {
                        g_leads.bytes[k] = ReadLead(unique[k].first, unique[k].second);
                      }
                    };
                    const unsigned count = std::clamp(std::thread::hardware_concurrency(), 1u, 8u);
                    std::vector<std::thread> workers;
                    for (unsigned k = 1; k < count; ++k) workers.emplace_back(work);
                    work();
                    for (std::thread& t : workers) t.join();
                  }).share();
}

// A mod file's first bytes: prefetched, or read now.
std::vector<u8> Lead(const ModFile& file) {
  if (const auto found = g_leads.index.find(file.path); found != g_leads.index.end()) {
    g_leads.ready.wait();
    return g_leads.bytes[found->second];
  }
  return ReadLead(file.path, file.size);
}

// Every file of one mod, by its path in the mod (parts).
void ScanMod(const fs::path& folder, const std::string& mod, size_t& files,
             std::vector<std::pair<fs::path, u64>>& nested) {
  std::error_code ec;
  const fs::path root = folder / fs::path(std::u8string(mod.begin(), mod.end()));
  for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::end(it);
       it.increment(ec)) {
    if (!it->is_regular_file(ec)) continue;
    const fs::path relative = it->path().lexically_relative(root);
    std::vector<std::string> parts;
    for (const fs::path& part : relative) parts.push_back(Utf8(part));
    if (parts.empty()) continue;
    if (parts.size() == 1 && Lower(parts[0]).ends_with(".txt")) continue;  // a mod's readme
    ModFile file{mod, it->path(), static_cast<u64>(it->file_size(ec))};
    ++files;
    for (size_t k = 1; k + 1 < parts.size(); ++k) {
      if (Lower(parts[k]).ends_with(".big")) {
        nested.emplace_back(file.path, file.size);
        break;
      }
    }
    // Every split is a candidate: the game opens only real files, so only the split at an
    // archive it has (or the whole path) is ever asked for.
    std::string whole;
    for (size_t k = 0; k < parts.size(); ++k) whole += (k ? "\\" : "") + Key(parts[k]);
    std::optional<ModFile>& slot = g_targets[whole].whole;
    if (slot && slot->mod != mod && g_overrides.Take()) {
      REXLOG_INFO("nhllegacy: mods: {} replaces {}'s {}", mod, slot->mod, whole);
    }
    slot = file;
    std::string archive;
    for (size_t k = 0; k + 1 < parts.size(); ++k) {
      archive += (k ? "\\" : "") + Key(parts[k]);
      std::string inner;
      for (size_t j = k + 1; j < parts.size(); ++j) inner += (j > k + 1 ? "\\" : "") + Key(parts[j]);
      g_targets[archive].inside[inner] = file;
    }
  }
}

// The opens of this thread see the game's own files (ReadOriginalFiles).
thread_local bool t_original_files = false;

#if defined(REX_FILESYSTEM_HAS_FILE_OVERLAY)

using rex::filesystem::FileOverlay;
using rex::filesystem::FileOverlayBase;

constexpr std::string_view kGameMount = "\\Device\\Harddisk0\\Partition1";

// Reads exactly buffer.size() bytes of the original, or fails.
bool ReadAll(FileOverlayBase& base, std::span<u8> buffer, u64 offset) {
  while (!buffer.empty()) {
    const i64 read = base.Read(buffer, offset);
    if (read <= 0) return false;
    buffer = buffer.subspan(static_cast<size_t>(read));
    offset += static_cast<u64>(read);
  }
  return true;
}

// Bytes an overlay serves: a mod's file on disk, or a buffer built here.
class Source {
 public:
  virtual ~Source() = default;
  virtual u64 Size() const = 0;
  // Fills buffer from offset (within Size()); false on an error. base: the game's file, for sources
  // that serve some of its bytes.
  virtual bool Read(std::span<u8> buffer, u64 offset, FileOverlayBase& base) = 0;
};

// A mod's file, opened only for each read: an archive can have thousands replaced, more than the C
// runtime's open streams (512 by default), and the game reads each a few times at most.
class FileSource final : public Source {
 public:
  explicit FileSource(const ModFile& file) : path_(file.path), size_(file.size) {}
  u64 Size() const override { return size_; }
  bool Read(std::span<u8> buffer, u64 offset, FileOverlayBase&) override {
    static const bool log_reads = GetSettings().read_log.Get();
    const auto start = log_reads ? std::chrono::steady_clock::now()
                                 : std::chrono::steady_clock::time_point{};
    std::ifstream in(path_, std::ios::binary);
    if (in) {
      in.seekg(static_cast<std::streamoff>(offset));
      in.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));
      if (in.gcount() == static_cast<std::streamsize>(buffer.size())) {
        if (log_reads) {  // --nhllegacy.read_log: every read of a mod's file, to see when they come
          REXLOG_INFO("nhllegacy: mods: read {} at {}, {} bytes, {:.2f} ms", Utf8(path_), offset,
                      buffer.size(),
                      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                                start)
                          .count());
        }
        return true;
      }
    }
    REXLOG_ERROR("nhllegacy: mods: couldn't read {} (changed while the game runs?)", Utf8(path_));
    return false;
  }

 private:
  fs::path path_;
  u64 size_;
};

class MemorySource final : public Source {
 public:
  explicit MemorySource(std::vector<u8> bytes) : bytes_(std::move(bytes)) {}
  u64 Size() const override { return bytes_.size(); }
  bool Read(std::span<u8> buffer, u64 offset, FileOverlayBase&) override {
    std::memcpy(buffer.data(), bytes_.data() + offset, buffer.size());
    return true;
  }

 private:
  std::vector<u8> bytes_;
};

// A whole file in place of the game's.
class WholeOverlay final : public FileOverlay {
 public:
  explicit WholeOverlay(std::shared_ptr<Source> source) : source_(std::move(source)) {}
  u64 Size() const override { return source_->Size(); }
  i64 Read(std::span<u8> buffer, u64 offset, FileOverlayBase& base) override {
    return source_->Read(buffer, offset, base) ? static_cast<i64>(buffer.size()) : -1;
  }

 private:
  std::shared_ptr<Source> source_;
};

// The original, cut where entries are replaced: runs of its own bytes (each moved by a delta),
// the new files and the patched table (sources), and zeros between them.
class SpliceOverlay final : public FileOverlay {
 public:
  struct Segment {
    u64 start, end;                  // in the new file
    std::shared_ptr<Source> source;  // null: the original's bytes, or zeros if !original
    bool original = false;
    i64 delta = 0;                   // the original's offset = new offset - delta
  };

  SpliceOverlay(std::vector<Segment> segments, u64 size)
      : segments_(std::move(segments)), size_(size) {}

  u64 Size() const override { return size_; }

  i64 Read(std::span<u8> buffer, u64 offset, FileOverlayBase& base) override {
    const size_t total = buffer.size();
    // The segment holding offset: the last that starts at or before it.
    auto at = std::upper_bound(segments_.begin(), segments_.end(), offset,
                               [](u64 o, const Segment& s) { return o < s.start; });
    if (at == segments_.begin()) return -1;
    --at;
    while (!buffer.empty() && at != segments_.end()) {
      if (offset >= at->end) {
        ++at;
        continue;
      }
      const size_t n = static_cast<size_t>(std::min<u64>(buffer.size(), at->end - offset));
      if (at->source) {
        if (!at->source->Read(buffer.first(n), offset - at->start, base)) return -1;
      } else if (at->original) {
        if (!ReadAll(base, buffer.first(n), static_cast<u64>(static_cast<i64>(offset) - at->delta))) {
          return -1;
        }
      } else {
        std::memset(buffer.data(), 0, n);
      }
      buffer = buffer.subspan(n);
      offset += n;
    }
    std::memset(buffer.data(), 0, buffer.size());  // past the end: the caller clips to Size()
    return static_cast<i64>(total);
  }

 private:
  std::vector<Segment> segments_;
  u64 size_;
};

// An overlay as one source: a nested archive inside an EB entry.
class OverlaySource final : public Source {
 public:
  explicit OverlaySource(std::shared_ptr<FileOverlay> overlay) : overlay_(std::move(overlay)) {}
  u64 Size() const override { return overlay_->Size(); }
  bool Read(std::span<u8> buffer, u64 offset, FileOverlayBase& base) override {
    return overlay_->Read(buffer, offset, base) == static_cast<i64>(buffer.size());
  }

 private:
  std::shared_ptr<FileOverlay> overlay_;
};

// A file as a RefPack stream of literals only, which the game's unpacker reads like any other,
// made as it's read: the header (5 bytes, 6 from 16 MB), runs of 112 bytes each after a control
// byte (0xE0 + (n - 4) / 4; the last run shorter, a multiple of 4), then 0xFC + the 0-3 bytes left
// and those bytes.
class RefPackStoredSource final : public Source {
 public:
  explicit RefPackStoredSource(std::shared_ptr<Source> inner)
      : inner_(std::move(inner)),
        n_(inner_->Size()),
        header_(n_ >= (u64{1} << 24) ? 6 : 5),
        full_(n_ & ~u64{3}),
        runs_((full_ + 111) / 112) {}
  u64 Size() const override { return header_ + n_ + runs_ + 1; }
  bool Read(std::span<u8> buffer, u64 offset, FileOverlayBase& base) override {
    const u64 lo = Before(offset), hi = Before(offset + buffer.size());
    std::vector<u8> inner(static_cast<size_t>(hi - lo));
    if (!inner.empty() && !inner_->Read(inner, lo, base)) return false;
    for (size_t k = 0; k < buffer.size(); ++k) buffer[k] = At(offset + k, inner, lo);
    return true;
  }

 private:
  // The inner bytes before position o of the stream.
  u64 Before(u64 o) const {
    if (o <= header_) return 0;
    const u64 q = o - header_;
    if (q <= full_ + runs_) return std::min(full_, q / 113 * 112 + (q % 113 ? q % 113 - 1 : 0));
    return std::min(n_, full_ + (q - full_ - runs_ - 1));
  }
  // The byte at position o; inner holds the inner bytes from lo on that the read covers.
  u8 At(u64 o, const std::vector<u8>& inner, u64 lo) const {
    if (o < header_) {
      const u8 h[6] = {static_cast<u8>(header_ == 6 ? 0x90 : 0x10), 0xFB,
                       static_cast<u8>(n_ >> 24), static_cast<u8>(n_ >> 16),
                       static_cast<u8>(n_ >> 8), static_cast<u8>(n_)};
      return header_ == 6 ? h[o] : (o < 2 ? h[o] : h[o + 1]);
    }
    const u64 q = o - header_;
    if (q < full_ + runs_) {
      const u64 run = q / 113, within = q % 113;
      if (within == 0) return static_cast<u8>(0xE0 + ((std::min<u64>(full_ - run * 112, 112) - 4) >> 2));
      return inner[static_cast<size_t>(run * 112 + within - 1 - lo)];
    }
    if (q == full_ + runs_) return static_cast<u8>(0xFC + (n_ - full_));
    return inner[static_cast<size_t>(full_ + (q - full_ - runs_ - 1) - lo)];
  }

  std::shared_ptr<Source> inner_;
  u64 n_, header_, full_, runs_;
};

bool IsRefPack(std::span<const u8> data) {
  return data.size() >= 5 && data[1] == 0xFB && (data[0] & 0x3E) == 0x10;
}

// A BIGF archive (an EB entry of `size` bytes at `at` in the game's file) with some of its files
// replaced (by Key()'d name), or nothing when it isn't one; null when none of its files are. Only
// its table is read here: the rest is served as the game reads it, from the original and the mods'
// files, so thousands of them cost no time at boot and no memory.
std::optional<std::shared_ptr<Source>> PlanBigf(FileOverlayBase& base, u64 at, u64 size,
                                                const std::string& where,
                                                const std::map<std::string, ModFile>& files,
                                                std::set<std::string>& used, ListBudget& budget) {
  // Its start in one read: the table (to its end at +12, and further if the entries run past it)
  // and, in a small archive, the files' first bytes too.
  if (size < 16) return std::nullopt;
  std::vector<u8> head(static_cast<size_t>(std::min<u64>(size, 8192)));
  if (!ReadAll(base, head, at) || std::memcmp(head.data(), "BIGF", 4) != 0) return std::nullopt;
  const u32 count = Be32(head.data() + 8);
  u8 header[16];
  std::memcpy(header, head.data(), sizeof(header));
  auto have = [&](size_t n) {
    if (n <= head.size()) return true;
    if (n > size) return false;
    const size_t old = head.size();
    head.resize(static_cast<size_t>(std::min<u64>(size, std::max<size_t>(n, old * 2))));
    return ReadAll(base, std::span<u8>(head).subspan(old), at + old);
  };
  struct Entry {
    size_t at;  // of its offset field
    u32 offset, size;
    std::string name;
  };
  std::vector<Entry> entries;
  size_t p = 16;
  for (u32 k = 0; k < count; ++k) {
    if (!have(p + 9)) return std::nullopt;
    Entry e{p, Be32(head.data() + p), Be32(head.data() + p + 4), {}};
    p += 8;
    auto end = std::find(head.begin() + static_cast<std::ptrdiff_t>(p), head.end(), u8{0});
    while (end == head.end()) {
      const size_t seen = head.size();
      if (!have(seen + 1)) return std::nullopt;
      end = std::find(head.begin() + static_cast<std::ptrdiff_t>(seen), head.end(), u8{0});
    }
    e.name.assign(head.begin() + static_cast<std::ptrdiff_t>(p), end);
    p = static_cast<size_t>(end - head.begin()) + 1;
    if (u64{e.offset} + e.size > size) return std::nullopt;
    entries.push_back(std::move(e));
  }
  // The new files, by entry; a packed original's replacement is packed too (stored RefPack).
  std::map<std::string, size_t> by_name;  // Key()'d name -> entry (the first, as a lookup finds)
  for (size_t k = 0; k < entries.size(); ++k) by_name.emplace(Key(entries[k].name), k);
  std::map<size_t, std::shared_ptr<Source>> replaced;
  for (const auto& [name, file] : files) {
    const auto found = by_name.find(name);
    if (found == by_name.end()) continue;
    const Entry& entry = entries[found->second];
    std::shared_ptr<Source> source = std::make_shared<FileSource>(file);
    std::vector<u8> old(std::min<size_t>(entry.size, 5));
    if (u64{entry.offset} + old.size() <= head.size()) {
      std::memcpy(old.data(), head.data() + entry.offset, old.size());
    } else if (!old.empty() && !ReadAll(base, old, at + entry.offset)) {
      old.clear();
    }
    const bool packed = IsRefPack(old);
    if (packed && !IsRefPack(Lead(file))) {
      source = std::make_shared<RefPackStoredSource>(std::move(source));
    }
    if (budget.Take()) {
      REXLOG_INFO("nhllegacy: mods: {} {}\\{} ({} bytes{})", file.mod, where, entry.name,
                  source->Size(), packed ? ", packed as stored RefPack" : "");
    }
    replaced[found->second] = std::move(source);
    used.insert(name);
  }
  if (replaced.empty()) return std::shared_ptr<Source>();
  head.resize(p);  // what follows the table is served from the original

  // The files in their order in the original, each where it was plus the growth of the replaced
  // ones before it (a multiple of 64, the files' alignment), so the gaps between them stay.
  std::vector<size_t> order(entries.size());
  for (size_t k = 0; k < order.size(); ++k) order[k] = k;
  std::stable_sort(order.begin(), order.end(),
                   [&](size_t a, size_t b) { return entries[a].offset < entries[b].offset; });
  const u32 old_size = std::min<u32>(static_cast<u32>(size), [&] {
    u32 v;
    std::memcpy(&v, header + 4, 4);  // little-endian
    return v;
  }());
  std::vector<SpliceOverlay::Segment> segments;
  u64 out = head.size();  // the new archive's length so far; the table comes first
  auto original = [&](u64 from, u64 to) {  // the original's [from, to) next
    if (to <= from) return;
    const i64 delta = static_cast<i64>(out) - static_cast<i64>(at + from);
    if (!segments.empty() && segments.back().original && segments.back().delta == delta &&
        segments.back().end == out) {
      segments.back().end += to - from;
    } else {
      segments.push_back({out, out + (to - from), nullptr, true, delta});
    }
    out += to - from;
  };
  u64 cursor = head.size();  // in the original
  for (const size_t k : order) {
    Entry& e = entries[k];
    original(cursor, e.offset);
    cursor = std::max<u64>(cursor, e.offset);
    const u64 new_offset = out;
    const auto r = replaced.find(k);
    if (r == replaced.end()) {
      original(e.offset, u64{e.offset} + e.size);
      cursor = std::max<u64>(cursor, u64{e.offset} + e.size);
    } else {
      const u64 n = r->second->Size();
      segments.push_back({out, out + n, r->second});
      out += n;
      if (AlignUp(out, 64) > out) segments.push_back({out, AlignUp(out, 64), nullptr});
      out = AlignUp(out, 64);
      cursor = std::max<u64>(cursor, AlignUp(u64{e.offset} + e.size, 64));
      if (n > 0xFFFFFFFFull) return std::nullopt;
      e.size = static_cast<u32>(n);
    }
    if (new_offset > 0xFFFFFFFFull || out > 0xFFFFFFFFull) return std::nullopt;
    e.offset = static_cast<u32>(new_offset);
    PutBe32(head.data() + e.at, e.offset);
    PutBe32(head.data() + e.at + 4, e.size);
  }
  original(cursor, old_size);
  const u32 length = static_cast<u32>(out);
  std::memcpy(head.data() + 4, &length, 4);  // little-endian, as the game's
  if (AlignUp(out, 16) > out) segments.push_back({out, AlignUp(out, 16), nullptr});
  out = AlignUp(out, 16);
  const u64 head_size = head.size();
  segments.insert(segments.begin(), SpliceOverlay::Segment{
                                        0, head_size, std::make_shared<MemorySource>(std::move(head))});
  return std::make_shared<OverlaySource>(std::make_shared<SpliceOverlay>(std::move(segments), out));
}

// An EB archive with entries (or files in its BIGF entries) replaced.
std::shared_ptr<FileOverlay> BuildArchive(const std::string& key, const Target& target, u64 size,
                                          FileOverlayBase& base) {
  const auto start = std::chrono::steady_clock::now();
  u8 header[0x30];
  if (size < sizeof(header) || !ReadAll(base, header, 0) || header[0] != 'E' ||
      header[1] != 'B') {
    REXLOG_WARN("nhllegacy: mods: {} isn't an EB archive; its folder in the mods is left out", key);
    return nullptr;
  }
  const u32 count = Be32(header + 4);
  const u32 shift = header[10];
  const u32 names_at = Be32(header + 12);
  const u32 name_len = header[20];
  const u32 folder_len = header[21];
  const u32 folder_count = (u32{header[22]} << 8) | header[23];
  const u64 table_end = 0x30 + u64{count} * 16;
  const u64 folders_at = AlignUp(u64{names_at} + u64{count} * name_len, 16);
  if (table_end > size || folders_at + u64{folder_count} * folder_len > size || shift > 16 ||
      name_len < 3) {
    REXLOG_WARN("nhllegacy: mods: {}'s table doesn't fit the file; left as it is", key);
    return nullptr;
  }
  std::vector<u8> head(static_cast<size_t>(table_end));
  std::vector<u8> table(static_cast<size_t>(u64{count} * name_len));
  std::vector<u8> folder_table(static_cast<size_t>(u64{folder_count} * folder_len));
  if (!ReadAll(base, head, 0) || !ReadAll(base, table, names_at) ||
      !ReadAll(base, folder_table, folders_at)) {
    return nullptr;
  }
  auto text = [](const u8* p, size_t len) {
    const char* c = reinterpret_cast<const char*>(p);
    return std::string(c, strnlen(c, len));
  };
  // Each entry's name in the archive: its folder, '/', its name.
  std::vector<std::string> names(count);
  std::map<std::string, u32> index;  // Key()'d name -> entry
  for (u32 k = 0; k < count; ++k) {
    const u8* at = table.data() + size_t{k} * name_len;
    const u32 folder = (u32{at[0]} << 8) | at[1];
    const std::string file = text(at + 2, name_len - 2);
    const std::string dir =
        folder < folder_count ? text(folder_table.data() + size_t{folder} * folder_len, folder_len)
                              : std::string();
    names[k] = dir.empty() ? file : dir + "/" + file;
    index.emplace(Key(names[k]), k);
  }

  // Each replaced entry: the mod's file, or its BIGF rebuilt.
  std::map<u32, std::pair<std::shared_ptr<Source>, std::string>> replaced;  // entry -> source, mod
  std::map<u32, std::map<std::string, ModFile>> nested;
  std::set<std::string> used;
  ListBudget budget;
  for (const auto& [path, file] : target.inside) {
    if (auto found = index.find(path); found != index.end()) {
      replaced[found->second] = {std::make_shared<FileSource>(file), file.mod};
      used.insert(path);
      continue;
    }
    // The longest leading part that names an entry, then the rest inside it.
    for (size_t cut = path.rfind('\\'); cut != std::string::npos && cut > 0;
         cut = path.rfind('\\', cut - 1)) {
      if (auto found = index.find(path.substr(0, cut)); found != index.end()) {
        nested[found->second][path.substr(cut + 1)] = file;
        break;
      }
    }
  }
  for (const auto& [entry, files] : nested) {
    if (replaced.contains(entry)) continue;  // the whole entry wins
    const u8* e = head.data() + 0x30 + size_t{entry} * 16;
    const u64 offset = u64{Be32(e)} << shift, entry_size = Be32(e + 8);
    if (offset + entry_size > size) continue;
    const std::string where = std::format("{}\\{}", key, names[entry]);
    std::set<std::string> inner_used;
    auto planned = PlanBigf(base, offset, entry_size, where, files, inner_used, budget);
    if (!planned) {
      REXLOG_WARN("nhllegacy: mods: {} isn't a BIGF archive; the files for it are left out",
                  where);
      continue;
    }
    for (const auto& [inner, file] : files) {
      if (inner_used.contains(inner)) used.insert(Key(names[entry]) + "\\" + inner);
    }
    if (*planned) replaced[entry] = {std::move(*planned), {}};
  }
  for (const auto& [path, file] : target.inside) {
    if (!used.contains(path)) {
      REXLOG_WARN("nhllegacy: mods: {}: {} has no {}; left out (only files the game has can be "
                  "replaced)",
                  file.mod, key, path);
    }
  }
  if (replaced.empty()) return nullptr;

  // The entries in their order (the archives keep them in table order, each at the alignment after
  // the one before), each where it was plus the growth of the replaced ones before it: the game
  // reads some archives front to back, skipping the gaps (sub_82821CF8, through a 4 KB buffer on
  // the stack), so the entries keep their order and their gaps.
  const u64 alignment = u64{1} << shift;
  std::vector<u32> order(count);
  for (u32 k = 0; k < count; ++k) order[k] = k;
  auto entry_offset = [&](u32 k) { return u64{Be32(head.data() + 0x30 + size_t{k} * 16)} << shift; };
  auto entry_size = [&](u32 k) { return u64{Be32(head.data() + 0x30 + size_t{k} * 16 + 8)}; };
  std::stable_sort(order.begin(), order.end(),
                   [&](u32 a, u32 b) { return entry_offset(a) < entry_offset(b); });
  std::vector<SpliceOverlay::Segment> segments;
  auto original = [&](u64 from, u64 to, i64 delta) {  // the original's [from, to), moved by delta
    if (to <= from) return;
    const u64 start = static_cast<u64>(static_cast<i64>(from) + delta);
    if (!segments.empty() && segments.back().original && segments.back().delta == delta &&
        segments.back().end == start) {
      segments.back().end += to - from;
    } else {
      segments.push_back({start, start + (to - from), nullptr, true, delta});
    }
  };
  i64 delta = 0;
  u64 cursor = head.size();  // in the original; the table before it is the patched head
  for (const u32 k : order) {
    const auto r = replaced.find(k);
    if (r == replaced.end()) continue;
    const u64 offset = entry_offset(k), old_size = entry_size(k);
    const u64 new_size = r->second.first->Size();
    if (offset < cursor) return nullptr;  // overlapping entries: not an archive this knows
    original(cursor, offset, delta);
    const u64 start = static_cast<u64>(static_cast<i64>(offset) + delta);
    segments.push_back({start, start + new_size, r->second.first});
    const i64 grown = static_cast<i64>(AlignUp(new_size, alignment)) -
                      static_cast<i64>(AlignUp(old_size, alignment));
    if (AlignUp(new_size, alignment) > new_size) {
      segments.push_back({start + new_size, start + AlignUp(new_size, alignment), nullptr});
    }
    delta += grown;
    cursor = offset + AlignUp(old_size, alignment);
    if (!r->second.second.empty() && budget.Take()) {
      REXLOG_INFO("nhllegacy: mods: {} {}\\{} ({} bytes)", r->second.second, key, names[k],
                  new_size);
    }
  }
  original(cursor, size, delta);
  const u64 new_size = static_cast<u64>(static_cast<i64>(size) + delta);
  // The table: every entry after a replaced one moves.
  i64 moved = 0;
  for (const u32 k : order) {
    u8* e = head.data() + 0x30 + size_t{k} * 16;
    const u64 offset = entry_offset(k), old_size = entry_size(k);
    const u64 now = static_cast<u64>(static_cast<i64>(offset) + moved);
    if ((now >> shift) > 0xFFFFFFFFull) return nullptr;
    PutBe32(e, static_cast<u32>(now >> shift));
    if (const auto r = replaced.find(k); r != replaced.end()) {
      const u64 n = r->second.first->Size();
      PutBe32(e + 8, static_cast<u32>(n));
      moved += static_cast<i64>(AlignUp(n, alignment)) - static_cast<i64>(AlignUp(old_size, alignment));
    }
  }
  if (Be32(head.data() + 28) == size && new_size <= 0xFFFFFFFFull) {
    PutBe32(head.data() + 28, static_cast<u32>(new_size));
  }
  const u64 head_size = head.size();
  segments.insert(segments.begin(), SpliceOverlay::Segment{
                                        0, head_size, std::make_shared<MemorySource>(std::move(head))});
  REXLOG_INFO("nhllegacy: mods: {}: {} entries replaced, {} bytes more, built in {:.0f} ms{}", key,
              replaced.size(), static_cast<i64>(new_size) - static_cast<i64>(size),
              std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                  .count(),
              budget.unlisted ? std::format(" ({} more files not listed above)", budget.unlisted)
                              : std::string());
  return std::make_shared<SpliceOverlay>(std::move(segments), new_size);
}

std::mutex g_mutex;
std::map<std::string, std::shared_ptr<FileOverlay>> g_built;  // by key; null: nothing to do

std::shared_ptr<FileOverlay> Resolve(std::string_view mount, std::string_view path, u64 size,
                                     FileOverlayBase& base) {
  if (mount != kGameMount || t_original_files) return nullptr;
  const std::string key = Key(path);
  const auto target = g_targets.find(key);
  if (target == g_targets.end()) return nullptr;
  std::lock_guard lock(g_mutex);
  if (auto built = g_built.find(key); built != g_built.end()) return built->second;
  std::shared_ptr<FileOverlay> overlay;
  if (target->second.whole) {
    const ModFile& file = *target->second.whole;
    REXLOG_INFO("nhllegacy: mods: {} {} ({} bytes, the whole file)", file.mod, key, file.size);
    overlay = std::make_shared<WholeOverlay>(std::make_shared<FileSource>(file));
  } else if (!target->second.inside.empty()) {
    overlay = BuildArchive(key, target->second, size, base);
  }
  g_built.emplace(key, overlay);
  return overlay;
}

#endif  // REX_FILESYSTEM_HAS_FILE_OVERLAY

}  // namespace

void InstallMods() {
  if (!GetSettings().mods.Get()) {
    REXLOG_INFO("nhllegacy: mods: off (--nhllegacy.mods=false)");
    return;
  }
  g_folder = ModsFolder();
  std::error_code ec;
  if (g_folder.empty() || !fs::is_directory(g_folder, ec)) {
    REXLOG_INFO("nhllegacy: mods: no mods folder ({})", Utf8(g_folder));
    return;
  }
#if defined(REX_FILESYSTEM_HAS_FILE_OVERLAY)
  const std::vector<std::string> order = LoadOrder(g_folder);
  size_t files = 0;
  std::vector<std::pair<fs::path, u64>> nested;
  for (const std::string& mod : order) ScanMod(g_folder, mod, files, nested);
  if (!nested.empty()) PrefetchLeads(nested);
  std::string names;
  for (const std::string& mod : order) names += (names.empty() ? "" : ", ") + mod;
  REXLOG_INFO("nhllegacy: mods: {} in {}, in load order: {} ({} files)", order.size(),
              Utf8(g_folder), names.empty() ? "none" : names, files);
  if (g_overrides.unlisted) {
    REXLOG_INFO("nhllegacy: mods: {} more files replace an earlier mod's (not listed)",
                g_overrides.unlisted);
  }
  if (files) rex::filesystem::SetFileOverlayResolver(&Resolve);
#else
  REXLOG_WARN("nhllegacy: mods: this build's SDK has no file overlays (patch 0029); mods are off");
#endif
}

// The files this thread opens next are the game's own, mods or not: the shader cache is built from
// the disc as it is (nhllegacy_shaders.cpp). The overlay is chosen when a file is opened.
void ReadOriginalFiles(bool on) { t_original_files = on; }

}  // namespace nhllegacy
