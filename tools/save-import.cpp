// nhllegacy-import: copies Xbox 360 saves of NHL Legacy into the folder the PC port reads them
// from. Give it a save package (a CON file from a console or USB drive), or a folder to search
// (a USB drive's Content folder, or another emulator's content folder). Dropping one onto the exe
// works too. The import itself is src/nhllegacy_saveimport.cpp.

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tlhelp32.h>
#endif

#include "../src/nhllegacy_saveimport.h"

namespace fs = std::filesystem;
namespace si = nhllegacy::saveimport;

namespace {

constexpr std::string_view kUsage =
    "Imports your Xbox 360 NHL Legacy saves (and the achievements in your gamer profile) into "
    "the PC port.\n"
    "\n"
    "  nhllegacy-import <save package or folder> [options]\n"
    "\n"
    "Give it a save package copied off a console or a USB drive (a file such as\n"
    "\"PROFILE 20131105120000\"), or a folder to search: a USB drive's Content folder, or\n"
    "another emulator's content folder. Or drop the file or folder onto nhllegacy-import.exe.\n"
    "\n"
    "Options:\n"
    "  --user-root <folder>  The game's save folder. By default the one the game uses:\n"
    "                        its own \"user\" folder when portable.txt is next to it, else\n"
    "                        %APPDATA%\\NHLLegacyRecomp.\n"
    "  --profile <XUID>      Which Xbox profile's saves, when the source has several.\n"
    "  --dry-run             Say what would happen; change nothing.\n"
    "  --no-verify           Don't check the packages' hashes (for a damaged package).\n"
    "\n"
    "Your PROFILE, BUILDYOURAI (Be a Pro) and HOCKEYCARD saves are replaced by the imported\n"
    "ones; other saves are added beside yours. Anything replaced is moved, not deleted, to\n"
    "<save folder>\\save-backups\\<date and time>.\n";

void Print(std::string_view text) {
  std::fwrite(text.data(), 1, text.size(), stdout);
  std::fflush(stdout);
}

std::string Utf8(const fs::path& path) {
  const std::u8string text = path.u8string();
  return {reinterpret_cast<const char*>(text.data()), text.size()};
}

fs::path ExeFolder() {
#ifdef _WIN32
  std::wstring buffer(MAX_PATH, L'\0');
  for (;;) {
    const DWORD n = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (n < buffer.size()) {
      buffer.resize(n);
      break;
    }
    buffer.resize(buffer.size() * 2);
  }
  return fs::path(buffer).parent_path();
#else
  std::error_code ec;
  return fs::read_symlink("/proc/self/exe", ec).parent_path();
#endif
}

// The same folder the game picks (src/nhllegacy_settings.cpp): <exe>/user when portable,
// else the per-user folder.
fs::path DefaultUserRoot() {
  const fs::path exe = ExeFolder();
  std::error_code ec;
  if (fs::exists(exe / "portable.txt", ec)) return exe / "user";
#ifdef _WIN32
  PWSTR appdata = nullptr;
  fs::path root;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata))) {
    root = fs::path(appdata) / "NHLLegacyRecomp";
  }
  CoTaskMemFree(appdata);
  return root;
#else
  if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
    return fs::path(xdg) / "NHLLegacyRecomp";
  }
  if (const char* home = std::getenv("HOME"); home && *home) {
    return fs::path(home) / ".local" / "share" / "NHLLegacyRecomp";
  }
  return {};
#endif
}

bool GameIsRunning() {
#ifdef _WIN32
  HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snapshot == INVALID_HANDLE_VALUE) return false;
  PROCESSENTRY32W entry{};
  entry.dwSize = sizeof(entry);
  bool found = false;
  for (BOOL ok = Process32FirstW(snapshot, &entry); ok && !found;
       ok = Process32NextW(snapshot, &entry)) {
    found = _wcsicmp(entry.szExeFile, L"nhllegacy.exe") == 0;
  }
  CloseHandle(snapshot);
  return found;
#else
  return false;
#endif
}

// Started by a double-click or a drop on the exe: the window closes when it ends, so wait.
bool OwnsConsole() {
#ifdef _WIN32
  DWORD ids[2];
  return GetConsoleProcessList(ids, 2) == 1;
#else
  return false;
#endif
}

std::vector<fs::path> Arguments(int argc, char** argv) {
  std::vector<fs::path> args;
#ifdef _WIN32
  (void)argc, (void)argv;
  int count = 0;
  LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count);
  for (int i = 1; wide && i < count; ++i) args.emplace_back(wide[i]);
  LocalFree(wide);
#else
  for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
#endif
  return args;
}

std::optional<uint64_t> ParseXuid(const std::string& text) {
  if (text.size() != 16) return std::nullopt;
  char* end = nullptr;
  const uint64_t value = std::strtoull(text.c_str(), &end, 16);
  if (end != text.c_str() + text.size()) return std::nullopt;
  return value;
}

int Run(int argc, char** argv) {
  const std::vector<fs::path> args = Arguments(argc, argv);
  si::Options options;
  bool user_root_given = false;
  for (size_t i = 0; i < args.size(); ++i) {
    const std::string arg = Utf8(args[i]);
    if (arg == "--help" || arg == "-h" || arg == "/?") {
      Print(kUsage);
      return 0;
    } else if (arg == "--dry-run") {
      options.dry_run = true;
    } else if (arg == "--no-verify") {
      options.verify = false;
    } else if (arg == "--user-root" && i + 1 < args.size()) {
      options.user_root = args[++i];
      user_root_given = true;
    } else if (arg == "--profile" && i + 1 < args.size()) {
      options.profile = ParseXuid(Utf8(args[++i]));
      if (!options.profile) {
        Print("--profile takes the 16 hex digits of an Xbox profile, as listed by the import.\n");
        return 1;
      }
    } else if (arg.starts_with("--")) {
      Print(std::format("Unknown option {}.\n\n{}", arg, kUsage));
      return 1;
    } else if (options.source.empty()) {
      options.source = args[i];
    } else {
      Print("Give one package or folder at a time.\n");
      return 1;
    }
  }
  if (options.source.empty()) {
    Print(kUsage);
    return 1;
  }
  if (options.user_root.empty()) options.user_root = DefaultUserRoot();
  if (options.user_root.empty()) {
    Print("No per-user folder on this system; give the save folder with --user-root.\n");
    return 1;
  }
  if (GameIsRunning()) {
    if (!user_root_given) {
      Print("NHL Legacy is running. Close it first: it keeps its saves open and would write over "
            "the imported ones.\n");
      return 1;
    }
    Print("Note: NHL Legacy is running. If it uses this save folder, close it and import again.\n");
  }

  Print(std::format("Save folder: {}\n", Utf8(options.user_root)));
  options.log = [](std::string_view line) { Print(std::format("{}\n", line)); };
  const si::Report report = si::Import(options);

  Print("\n");
  if (options.dry_run) Print("Dry run: nothing was changed.\n");
  Print(std::format("{} {} imported, {} skipped, {} failed.", report.imported,
                    report.imported == 1 ? "save" : "saves", report.skipped, report.failed));
  if (report.achievements) Print(std::format(" {} achievements added.", report.achievements));
  Print("\n");
  if (!report.backup.empty() && !options.dry_run) {
    Print(std::format("Replaced saves are in {}\n", Utf8(report.backup)));
  }
  if (report.needs_profile_choice) return 2;
  if (report.failed) return 1;
  return report.imported || report.achievements ? 0 : 3;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
#endif
  const int code = Run(argc, argv);
  if (OwnsConsole()) {
    Print("\nPress Enter to close.");
    std::getchar();
  }
  return code;
}
