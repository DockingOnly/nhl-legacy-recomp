// nhllegacy - the local HUT server: the save folder (save.h).
//
// <xuid>.hut is a player's save, <xuid>.hut.bak the one before it, <xuid>.hut.tmp the one being
// written. A commit writes and flushes the temp file, renames the save to .bak and the temp file
// to the save: whenever the process dies, the save or the .bak is whole. Nothing that can't be
// read is deleted or written over; it is renamed aside (.damaged-<date>).
//
// Log lines go into problem reports, so they never name a file, a path or a player.

#include "save.h"

#include <chrono>
#include <format>
#include <set>
#include <system_error>
#include <thread>

#include "save_format.h"
#include "save_import.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace nhllegacy::hut {
namespace {

namespace fs = std::filesystem;

// --- files -----------------------------------------------------------------------------------

// A virus scanner or the launcher can hold a file for a moment.
template <class F>
std::error_code Retried(F&& step) {
  std::error_code error;
  for (int tries = 0; tries < 5; ++tries) {
    error = step();
#ifdef _WIN32
    const bool busy = error.value() == ERROR_SHARING_VIOLATION || error.value() == ERROR_LOCK_VIOLATION ||
                      error.value() == ERROR_ACCESS_DENIED;
#else
    const bool busy = false;
#endif
    if (!busy) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(5 << tries));
  }
  return error;
}

#ifdef _WIN32
std::error_code LastError() { return {static_cast<int>(GetLastError()), std::system_category()}; }

// Replaces `to`.
std::error_code Rename(const fs::path& from, const fs::path& to) {
  return Retried([&] {
    return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
               ? std::error_code{}
               : LastError();
  });
}

std::error_code WriteFlushed(const fs::path& path, const tdf::Bytes& bytes) {
  HANDLE file = INVALID_HANDLE_VALUE;
  if (auto error = Retried([&] {
        file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        return file != INVALID_HANDLE_VALUE ? std::error_code{} : LastError();
      }))
    return error;
  DWORD written = 0;
  std::error_code error;
  if (!WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) || !FlushFileBuffers(file))
    error = LastError();
  else if (written != bytes.size())
    error = {ERROR_DISK_FULL, std::system_category()};
  CloseHandle(file);
  return error;
}

// False with no error: there is no such file.
bool ReadWhole(const fs::path& path, tdf::Bytes& out, std::error_code& error) {
  HANDLE file = INVALID_HANDLE_VALUE;
  error = Retried([&] {
    file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
    return file != INVALID_HANDLE_VALUE ? std::error_code{} : LastError();
  });
  if (error) {
    if (error.value() == ERROR_FILE_NOT_FOUND || error.value() == ERROR_PATH_NOT_FOUND) error = {};
    return false;
  }
  LARGE_INTEGER size{};
  DWORD read = 0;
  if (!GetFileSizeEx(file, &size)) error = LastError();
  else if (size.QuadPart > (256 << 20)) out.clear();  // no save is this big: damaged
  else {
    out.resize(static_cast<std::size_t>(size.QuadPart));
    if (!ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &read, nullptr)) error = LastError();
    else out.resize(read);
  }
  CloseHandle(file);
  return !error;
}
#else
std::error_code LastError() { return {errno, std::generic_category()}; }

std::error_code Rename(const fs::path& from, const fs::path& to) {
  std::error_code error;
  fs::rename(from, to, error);
  return error;
}

std::error_code WriteFlushed(const fs::path& path, const tdf::Bytes& bytes) {
  const int file = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (file < 0) return LastError();
  std::error_code error;
  if (write(file, bytes.data(), bytes.size()) != static_cast<ssize_t>(bytes.size()) || fsync(file) != 0)
    error = LastError();
  close(file);
  return error;
}

bool ReadWhole(const fs::path& path, tdf::Bytes& out, std::error_code& error) {
  const int file = open(path.c_str(), O_RDONLY);
  if (file < 0) {
    if (errno != ENOENT) error = LastError();
    return false;
  }
  out.clear();
  u8 chunk[1 << 16];
  ssize_t got;
  while ((got = read(file, chunk, sizeof chunk)) > 0) out.insert(out.end(), chunk, chunk + got);
  if (got < 0) error = LastError();
  close(file);
  return !error;
}
#endif

fs::path With(fs::path path, const char* suffix) {
  path += suffix;
  return path;
}

enum class Found { kMissing, kOk, kDamaged, kNewer, kUnreadable };

Found ReadSave(const fs::path& path, PlayerSave& save) {
  tdf::Bytes bytes;
  std::error_code error;
  if (!ReadWhole(path, bytes, error)) return error ? Found::kUnreadable : Found::kMissing;
  switch (DecodeSave(bytes, save)) {
    case SaveRead::kOk: return Found::kOk;
    case SaveRead::kNewer: return Found::kNewer;
    default: return Found::kDamaged;
  }
}

// Renames a file to <name>.<why>-<date>, a name nothing has yet.
bool MoveAside(const fs::path& path, const char* why) {
  const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
  const std::string stamp = std::format(".{}-{:%Y%m%d-%H%M%S}", why, now);
  fs::path to = With(path, stamp.c_str());
  std::error_code error;
  for (int n = 2; fs::exists(to, error); ++n) to = With(path, std::format("{}-{}", stamp, n).c_str());
  return !Rename(path, to);
}

// --- the store -------------------------------------------------------------------------------

// How long Ready waits for a file another program holds: login's answer waits with it.
constexpr std::chrono::milliseconds kReadyWait{2000};

class SaveFolder final : public SaveStore {
 public:
  SaveFolder(fs::path folder, LogFn log, NoticeFn notice)
      : folder_(std::move(folder)), log_(std::move(log)), notice_(std::move(notice)) {}
  ~SaveFolder() override {
    for (auto& [xuid, entry] : players_)
      if (entry.failing) Commit(xuid);
  }

  PlayerSave& Player(i64 xuid) override { return Get(xuid).save; }

  bool Commit(i64 xuid) override {
    Entry& entry = Get(xuid);
    if (entry.read_only) return false;  // said when it was loaded
    std::string what;
    std::error_code error;
    try {
      error = Write(entry, what);
    } catch (const std::exception& e) {
      what = e.what();
    }
    if (what.empty()) {
      if (entry.failing) Log(LogLevel::kInfo, "hut: the save is being written again");
      entry.failing = false;
      return true;
    }
    if (!entry.failing) {
      if (error) what += std::format(" (error {})", error.value());
      Log(LogLevel::kError, "hut: the save couldn't be written: " + what + "; it will be tried again");
      Notice("Your Ultimate Team can't be saved right now. Check that the disk isn't full.");
    }
    entry.failing = true;
    return false;
  }

  bool Ready(i64 xuid) override {
    Entry& entry = Get(xuid);
    const auto until = std::chrono::steady_clock::now() + kReadyWait;
    while (entry.read_only) {
      entry.read_only = false;
      entry.to_move.clear();
      Load(xuid, entry);
      if (!entry.read_only) {
        Log(LogLevel::kInfo, "hut: the save can be opened again");
      } else if (entry.newer || std::chrono::steady_clock::now() >= until) {
        Notice(entry.newer ? "Your Ultimate Team was saved by a newer version of the game. Update to play with it."
                           : "Your Ultimate Team save is in use by another program. Try again in a moment.");
        return false;
      }
    }
    return true;
  }

 private:
  struct Entry {
    PlayerSave save;
    fs::path path;
    std::vector<fs::path> to_move;  // damaged files still where the next commit would write
    bool read_only = false;         // a file here must stay as it is: play in memory
    bool newer = false;             // because a newer version wrote it
    bool said = false;
    bool failing = false;
  };

  Entry& Get(i64 xuid) {
    auto [at, made] = players_.try_emplace(xuid);
    if (made) Load(xuid, at->second);
    return at->second;
  }

  void Load(i64 xuid, Entry& entry) {
    const std::string name = std::format("{:016X}.hut", static_cast<u64>(xuid));
    entry.path = folder_ / name;
    const fs::path bak = With(entry.path, ".bak"), tmp = With(entry.path, ".tmp");

    const Found main_found = ReadSave(entry.path, entry.save);
    PlayerSave older;
    const Found bak_found = ReadSave(bak, older);
    PlayerSave unused;
    const Found tmp_found = ReadSave(tmp, unused);

    if (main_found == Found::kNewer || main_found == Found::kUnreadable ||
        (main_found != Found::kOk && (bak_found == Found::kNewer || bak_found == Found::kUnreadable))) {
      entry.read_only = true;
      entry.newer = main_found == Found::kNewer || (main_found != Found::kUnreadable && bak_found == Found::kNewer);
      if (!entry.said)
        Log(LogLevel::kWarning, std::string("hut: the save ") +
                                    (entry.newer ? "was written by a newer version" : "can't be opened") +
                                    "; it is left as it is, and HUT stays closed until it can be read");
      entry.said = true;
      entry.save = PlayerSave{};
      return;
    }

    // Damaged files, and a newer version's where a commit would write over them.
    const auto aside = [&](const fs::path& path, Found found) {
      if (found != Found::kDamaged && found != Found::kNewer) return;
      if (!MoveAside(path, found == Found::kNewer ? "newer" : "damaged")) entry.to_move.push_back(path);
    };
    if (main_found == Found::kDamaged) aside(entry.path, main_found);
    if (bak_found == Found::kDamaged || bak_found == Found::kNewer) aside(bak, bak_found);
    if (tmp_found == Found::kNewer) aside(tmp, tmp_found);

    if (main_found == Found::kOk) return;
    if (bak_found == Found::kOk) {
      entry.save = std::move(older);
      Log(LogLevel::kWarning, main_found == Found::kDamaged
                                  ? "hut: the save is damaged (kept aside); the one before it is loaded"
                                  : "hut: the save is missing; the one before it is loaded");
      return;
    }
    entry.save = PlayerSave{};
    if (main_found == Found::kDamaged || bak_found == Found::kDamaged) {
      Log(LogLevel::kError, "hut: no save can be read; the damaged files are kept in the hut folder, "
                            "and a new save is started");
      return;
    }
    if (ImportPythonSave(folder_, xuid, entry.save)) Log(LogLevel::kInfo, "hut: brought over the save in hut.json");
  }

  // `what` stays empty when the save was written.
  std::error_code Write(Entry& entry, std::string& what) {
    const tdf::Bytes bytes = EncodeSave(entry.save);
    std::error_code error;
    fs::create_directories(folder_, error);
    if (error) return what = "no folder", error;
    while (!entry.to_move.empty()) {
      if (fs::exists(entry.to_move.back(), error) && !MoveAside(entry.to_move.back(), "damaged"))
        return what = "a damaged file is in the way", error;
      entry.to_move.pop_back();
    }
    const fs::path tmp = With(entry.path, ".tmp");
    if ((error = WriteFlushed(tmp, bytes))) return what = "writing the temporary file", error;
    if (fs::exists(entry.path, error) && (error = Rename(entry.path, With(entry.path, ".bak"))))
      return what = "keeping the last copy", error;
    if ((error = Rename(tmp, entry.path))) return what = "replacing the save", error;
    return {};
  }

  void Log(LogLevel level, std::string_view text) const {
    if (log_) log_(level, text);
  }
  void Notice(std::string_view text) const {
    if (notice_) notice_(text);
  }

  fs::path folder_;
  LogFn log_;
  NoticeFn notice_;
  std::map<i64, Entry> players_;
};

}  // namespace

std::unique_ptr<SaveStore> OpenSaveFolder(std::filesystem::path folder, LogFn log, NoticeFn notice) {
  return std::make_unique<SaveFolder>(std::move(folder), std::move(log), std::move(notice));
}

std::shared_ptr<void> HoldSaveFolder(const fs::path& folder, std::chrono::milliseconds wait) {
#ifdef _WIN32
  std::error_code error;
  fs::create_directories(folder, error);
  const auto until = std::chrono::steady_clock::now() + wait;  // a copy that is closing lets go soon
  for (;;) {
    // Windows closes it with the process, however that ends.
    const HANDLE file = CreateFileW((folder / "in-use.lock").c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) return {file, [](void* held) { CloseHandle(held); }};
    if (GetLastError() != ERROR_SHARING_VIOLATION) break;
    if (std::chrono::steady_clock::now() >= until) return nullptr;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
#endif
  return std::make_shared<int>(0);
}

}  // namespace nhllegacy::hut
