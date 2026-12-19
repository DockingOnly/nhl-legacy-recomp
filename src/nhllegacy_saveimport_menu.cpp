// nhllegacy - Xbox 360 save import from the settings menu (F1 > Saves).
//
// The importer (nhllegacy_saveimport.cpp, also nhllegacy-import.exe) can't write into the save
// folder while the game runs: the game holds its profile in memory and its next autosave would
// write the old one back over the import. So the menu only picks the source and checks it (a dry
// run, which reads and verifies every package), notes it in <save folder>\save-import-pending.txt
// and restarts the game. At the next start, before the title runs, RunPendingImport imports it
// and a toast says how it went.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shobjidl.h>

#include <atomic>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>
#include <rex/ui/ui_system.h>

#include <dock/dock_settings.h>
#include <dock/rex13/dock_settings_menu.h>
#include <dock/rex13/dock_toasts.h>

#include "nhllegacy_saveimport.h"
#include "nhllegacy_settings.h"

#pragma comment(lib, "ole32.lib")

namespace nhllegacy {

namespace fs = std::filesystem;
namespace si = saveimport;

namespace {

constexpr const char* kPendingFile = "save-import-pending.txt";

fs::path UserRoot() {
  auto found = rex::GetSettingsRegistry().Find("app.user_root");
  return found && *found ? fs::path((*found)->GetText()) : fs::path();
}

std::string Utf8(const fs::path& p) {
  const std::u8string s = p.u8string();
  return std::string(s.begin(), s.end());
}

std::string Saves(int n) { return std::format("{} save{}", n, n == 1 ? "" : "s"); }

// The Windows picker, on its own thread (the UI thread keeps drawing the game meanwhile). Owned
// by the game's window, so it opens in front of it.
std::optional<fs::path> Pick(bool folder, HWND owner) {
  std::optional<fs::path> picked;
  if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
    return picked;
  }
  IFileOpenDialog* dialog = nullptr;
  if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_PPV_ARGS(&dialog)))) {
    FILEOPENDIALOGOPTIONS options = 0;
    dialog->GetOptions(&options);
    options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
    options |= folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST;
    dialog->SetOptions(options);
    dialog->SetTitle(folder ? L"Import Xbox 360 saves: pick a folder (a USB drive's Content folder)"
                            : L"Import Xbox 360 saves: pick a save package");
    if (SUCCEEDED(dialog->Show(owner))) {
      IShellItem* item = nullptr;
      if (SUCCEEDED(dialog->GetResult(&item))) {
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
          picked = fs::path(path);
          CoTaskMemFree(path);
        }
        item->Release();
      }
    }
    dialog->Release();
  }
  CoUninitialize();
  return picked;
}

std::atomic<bool> g_busy{false};
std::thread g_worker;

// Worker thread: picks (or takes the test's path), checks with a dry run, and restarts the game
// to import it.
void PickAndCheck(bool folder, HWND owner) {
  std::optional<fs::path> source;
  if (const std::string test = GetSettings().save_import_pick.Get(); !test.empty()) {
    source = fs::path(test);
  } else {
    source = Pick(folder, owner);
  }
  if (!source) {
    REXLOG_INFO("nhllegacy: save import: nothing picked");
    g_busy = false;
    return;
  }
  const fs::path user_root = UserRoot();
  REXLOG_INFO("nhllegacy: save import: checking {} (save folder {})", Utf8(*source),
              Utf8(user_root));
  si::Options options{.source = *source, .user_root = user_root, .dry_run = true};
  options.log = [](std::string_view line) { REXLOG_INFO("nhllegacy: save import: {}", line); };
  const si::Report report = si::Import(options);
  const std::string name = Utf8(source->filename().empty() ? *source : source->filename());
  if (report.needs_profile_choice) {
    dock::rex13::ShowNotice(
        {.caption = "Saves of several profiles",
         .text = "That folder holds saves of more than one Xbox profile. Pick one profile's "
                 "folder instead (Content\\<profile ID>)."});
  } else if (report.failed) {
    dock::rex13::ShowNotice(
        {.caption = "Saves not imported",
         .text = std::format("{} of the saves in {} can't be read (damaged or not a save). "
                             "Nothing was changed.",
                             report.failed, name)});
  } else if (report.imported == 0 && report.achievements == 0) {
    dock::rex13::ShowNotice({.caption = "No saves found",
                             .text = std::format("{} has no NHL Legacy saves.", name)});
  } else {
    std::ofstream out(user_root / kPendingFile, std::ios::binary | std::ios::trunc);
    out << Utf8(*source);
    out.close();
    if (!out) {
      dock::rex13::ShowNotice({.caption = "Saves not imported",
                               .text = "Couldn't write to the save folder."});
    } else {
      REXLOG_INFO("nhllegacy: save import: {} ready; restarting to import", Saves(report.imported));
      // A test (save_import_pick) stops here: the restarted game would run the same test steps
      // and pick again. It checks the import at start on its own, with the pending file left.
      if (!GetSettings().save_import_pick.Get().empty()) {
        REXLOG_INFO("nhllegacy: save import: test pick, so no restart");
        dock::rex13::ShowNotice({.caption = "Restart to import (test)", .text = Saves(report.imported)});
        g_busy = false;
        return;
      }
      dock::rex13::RestartGame();
      return;  // busy until the game goes
    }
  }
  g_busy = false;
}

rex::ui::IUISystem* g_ui = nullptr;

dock::SettingRow ImportRow(bool folder) {
  dock::SettingRow r;
  r.section = "Saves";
  if (folder) {
    r.label = "Import from a folder";
    r.help = "Every NHL Legacy save in a folder: a USB drive's Content folder from an Xbox 360, "
             "or another emulator's content folder. The game restarts to bring them in. Your "
             "profile, Be a Pro and hockey card are kept in save-backups first.";
  } else {
    r.label = "Import a save";
    r.help = "One Xbox 360 save package, as an Xbox 360 copies it to a USB drive. The game "
             "restarts to bring it in. Your profile, Be a Pro and hockey card are kept in "
             "save-backups first.";
  }
  r.button = "Pick";
  r.press = [folder] {  // UI thread
    if (g_busy.exchange(true)) return;  // a picker is open, or a check is running
    if (g_worker.joinable()) g_worker.join();
    HWND owner = nullptr;
    if (g_ui) {
      if (auto window = g_ui->GetNativeWindow();
          window && window->type == rex::NativeWindow::Type::kWin32) {
        owner = static_cast<HWND>(window->window);
      }
    }
    g_worker = std::thread(PickAndCheck, folder, owner);
  };
  return r;
}

}  // namespace

std::vector<dock::SettingRow> SaveImportRows(rex::ui::IUISystem& ui) {
  g_ui = &ui;
  return {ImportRow(false), ImportRow(true)};
}

// At start, before the title runs: imports what the menu picked before it restarted the game.
void RunPendingImport() {
  const fs::path user_root = UserRoot();
  if (user_root.empty()) return;
  const fs::path pending = user_root / kPendingFile;
  std::error_code ec;
  if (!fs::exists(pending, ec)) return;
  std::ifstream in(pending, std::ios::binary);
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  in.close();
  fs::remove(pending, ec);  // once only, whatever happens
  const fs::path source = fs::path(std::u8string(text.begin(), text.end()));
  REXLOG_INFO("nhllegacy: save import: importing {}", Utf8(source));
  si::Options options{.source = source, .user_root = user_root};
  options.log = [](std::string_view line) { REXLOG_INFO("nhllegacy: save import: {}", line); };
  const si::Report report = si::Import(options);
  REXLOG_INFO("nhllegacy: save import: {} imported, {} skipped, {} failed, {} achievements",
              report.imported, report.skipped, report.failed, report.achievements);
  if (report.imported == 0 && report.achievements == 0) {
    dock::rex13::ShowNotice(
        {.caption = "Saves not imported",
         .text = std::format("{} couldn't be read now. Nothing was changed.",
                             Utf8(source.filename()))});
    return;
  }
  std::string text_out = std::format("{} from your Xbox 360.", Saves(report.imported));
  if (report.achievements) text_out += std::format(" {} achievements.", report.achievements);
  if (!report.backup.empty()) text_out += " Your earlier ones are in save-backups.";
  dock::rex13::ShowNotice({.caption = "Saves imported", .text = text_out});
}

// Before the UI system goes: a picker still open is the player's to close.
void StopSaveImport() {
  if (g_worker.joinable()) g_worker.join();
  g_ui = nullptr;
}

}  // namespace nhllegacy
