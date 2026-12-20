// nhllegacy - ReXGlue Recompiled Project

#include "nhllegacy_settings.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <vector>
#include <string_view>
#include <system_error>

#include <rex/logging/log_category.h>
#include <rex/platform/file.h>

namespace nhllegacy {

namespace {

namespace fs = std::filesystem;

struct TitleDefault {
  std::string_view name;
  std::string_view value;
  std::string_view why;
};

// Defaults at the title layer: below the player's config file, the environment and the command
// line. Each was found by testing; see docs/SPIKE.md and docs/LOG.md.
constexpr TitleDefault kTitleDefaults[] = {
    {"runtime.title_memory_mb", "0",
     "with the SDK's 480 MiB budget a thread fails to start about a second after boot and the "
     "game hangs"},
    {"gpu.xenos.readback_resolve", "fast",
     "helmets, gloves and goalie pads are black with green blotches without GPU readback; "
     "'fast' colours them as 'full' does, and live play runs at 128 fps uncapped against 79 "
     "with 'full' (docs/LOG.md 2026-12-12)"},
    {"gpu.d3d12.render_target_path", "rtv",
     "the fast host render-target path, the one the project makes correct"},
    {"gpu.d3d12.draw_resolution_scaled_texture_offsets", "false",
     "the game's only fetch offsets are its 16-tap shadow filter (+-0.5 and +-1.5 texels of the "
     "shadow map, 63 pixel shaders); scaling them shrank the filter to half its size at 2x render "
     "resolution, squeezing the shadow edges' steps into a dither-like pattern (docs/LOG.md "
     "2026-12-13 night)"},
    {"gpu.xenos.clear_memory_page_state", "false",
     "on, every page the CPU wrote was uploaded to the GPU again each frame, about 3 times what "
     "the CPU changes: 0.5 ms of GPU copies a frame and 13% of a core on the GPU thread at 120 "
     "fps. CPU writes through all three physical views are watched, so the GPU copy stays "
     "current without it (docs/LOG.md 2026-12-14)"},
    {"gpu.xenos.present_letterbox", "false",
     "the picture fills the window: with nhllegacy.widescreen (on) a window wider or taller "
     "than 16:9 gets a widened camera and a 16:9 HUD in the centre, not a stretch (Display > "
     "Picture shape: Widen)"},
    {"ui.cursor_timeout", "3",
     "the game has no mouse control, so an idle cursor shouldn't sit over the rink; the "
     "controller hides it at once (nhllegacy_menu.cpp)"},
};

// Saves and profiles live in a per-user folder, never next to the game files.
constexpr std::string_view kUserFolderName = "NHLLegacyRecomp";

// %APPDATA%/NHLLegacyRecomp on Windows, Application Support on macOS, the XDG data home
// (~/.local/share/NHLLegacyRecomp) elsewhere. Empty when the host reports no folder.
fs::path UserDataFolder() {
#if defined(_WIN32) || defined(__APPLE__)
  return rex::platform::GetUserConfigFolder(kUserFolderName);
#else
  fs::path base = rex::platform::GetUserFolder();
  return base.empty() ? base : base / kUserFolderName;
#endif
}

std::string PathText(const fs::path& path) {
  const std::u8string text = path.generic_u8string();
  return {reinterpret_cast<const char*>(text.data()), text.size()};
}

void CopyTree(const fs::path& from, const fs::path& to) {
  std::error_code ec;
  fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::skip_existing, ec);
  if (ec) {
    REXLOG_WARN("nhllegacy: copying {} to {} failed: {}", PathText(from), PathText(to),
                ec.message());
  } else {
    REXLOG_INFO("nhllegacy: copied {} to {}", PathText(from), PathText(to));
  }
}

// Builds before the per-user folder kept saves in <exe>/user and caches in <exe>/user/cache.
// Copies them, once, to where they live now. The old folder is left as it was.
void CopyOldUserData(const fs::path& user_root, const fs::path& cache_root) {
  const fs::path old_root = rex::platform::GetExecutableFolder() / "user";
  std::error_code ec;
  if (!fs::is_directory(old_root, ec)) {
    return;
  }
  if (!fs::exists(user_root, ec)) {
    fs::create_directories(user_root, ec);
    for (const fs::directory_entry& entry : fs::directory_iterator(old_root, ec)) {
      if (entry.path().filename() != "cache") {
        CopyTree(entry.path(), user_root / entry.path().filename());
      }
    }
  }
  const fs::path old_cache = old_root / "cache";
  if (fs::is_directory(old_cache, ec) && !fs::exists(cache_root, ec)) {
    CopyTree(old_cache, cache_root);
  }
}

// Set by ConfigureSettings, logged by LogStartup once the log is open.
bool g_portable = false;
std::string g_user_root_note;
std::string g_game_root_note;

// A portable copy (portable.txt next to the exe, as in the test package) keeps everything in its
// own folder: saves in <exe>/user (the SDK default), caches in <exe>/cache, logs in <exe>/logs.
bool PortableMode() {
  std::error_code ec;
  return fs::exists(rex::platform::GetExecutableFolder() / "portable.txt", ec);
}

// app.user_root goes in the per-user folder, unless portable. app.cache_root stays next to the
// exe: shader caches are machine-specific and rebuildable, so they don't belong in the (roaming)
// per-user folder.
rex::Result<void> SetPathDefaults(rex::SettingsRegistry& registry) {
  if (auto result =
          registry.SetText(rex::SettingLayer::kTitle, "app.cache_root", "{app.root}/cache");
      !result) {
    return result;
  }
  if (g_portable) {
    g_user_root_note = "saves in the exe's user folder (portable.txt)";
    return rex::Ok();
  }
  const fs::path user_root = UserDataFolder();
  if (user_root.empty()) {
    g_user_root_note = "no per-user folder on this host; saves stay next to the exe";
    return rex::Ok();
  }
  if (auto result =
          registry.SetText(rex::SettingLayer::kTitle, "app.user_root", PathText(user_root));
      !result) {
    return result;
  }
  g_user_root_note = std::format("saves in {}", PathText(user_root));
  CopyOldUserData(user_root, rex::platform::GetExecutableFolder() / "cache");
  return rex::Ok();
}

bool IsIso(const fs::path& path) {
  std::string ext = PathText(path.extension());
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext == ".iso";
}

// The disc images in a folder, sorted by name.
std::vector<fs::path> IsosIn(const fs::path& folder) {
  std::vector<fs::path> isos;
  std::error_code ec;
  for (const fs::directory_entry& entry : fs::directory_iterator(folder, ec)) {
    if (entry.is_regular_file(ec) && IsIso(entry.path())) isos.push_back(entry.path());
  }
  std::sort(isos.begin(), isos.end());
  return isos;
}

// With no --game_data_root (or title.game_root in nhllegacy.toml, where the launcher names the
// player's disc image; both override this; a top-level game_data_root there is an old name the
// SDK drops), look
// next to the exe: a "game" folder holding the extracted disc (default.xex), or one disc image
// (.iso) in the exe's folder or in "game".
rex::Result<void> SetGameRootDefault(rex::SettingsRegistry& registry) {
  const fs::path exe = rex::platform::GetExecutableFolder();
  std::error_code ec;
  fs::path found;
  if (fs::is_regular_file(exe / "game" / "default.xex", ec)) {
    found = exe / "game";
  } else {
    std::vector<fs::path> isos = IsosIn(exe);
    if (isos.empty()) isos = IsosIn(exe / "game");
    if (isos.size() > 1) {
      g_game_root_note = std::format("{} disc images next to the exe; using the first, {}",
                                     isos.size(), PathText(isos.front().filename()));
    }
    if (!isos.empty()) found = isos.front();
  }
  if (found.empty()) {
    g_game_root_note = "no game folder or disc image next to the exe";
    return rex::Ok();
  }
  if (g_game_root_note.empty()) g_game_root_note = std::format("found {}", PathText(found));
  return registry.SetText(rex::SettingLayer::kTitle, "title.game_root", PathText(found));
}

}  // namespace

Settings& GetSettings() {
  static Settings settings;
  return settings;
}

rex::Result<void> ConfigureSettings(rex::SettingsRegistry& registry) {
  if (auto result = registry.Register(GetSettings()); !result) {
    return result;
  }
  for (const TitleDefault& d : kTitleDefaults) {
    if (auto result = registry.SetText(rex::SettingLayer::kTitle, d.name, d.value); !result) {
      return rex::Err(rex::Error(result.error().category,
                                 std::format("title default {}={} ({}): {}", d.name, d.value,
                                             d.why, result.error().GetDescription())));
    }
  }
  g_portable = PortableMode();
  if (auto result = SetPathDefaults(registry); !result) {
    return result;
  }
  return SetGameRootDefault(registry);
}

void LogStartup() {
  const fs::path exe = rex::platform::GetExecutableFolder();
  std::string build = "development build";
  if (std::ifstream file(exe / "build-id.txt"); file) {
    std::getline(file, build);
  }
  REXLOG_INFO("nhllegacy: {}{}", build, g_portable ? ", portable" : "");
  // A command line or config file app.user_root (modes.ps1 runs on a copy of the saves) wins.
  if (auto user_root = rex::GetSettingsRegistry().Find("app.user_root");
      user_root && (*user_root)->GetLayer() > rex::SettingLayer::kTitle) {
    REXLOG_INFO("nhllegacy: saves in {} (app.user_root is set)", (*user_root)->GetText());
  } else {
    REXLOG_INFO("nhllegacy: {}", g_user_root_note);
  }
  // A command line or nhllegacy.toml title.game_root (the launcher names the disc image there) wins.
  if (auto game_root = rex::GetSettingsRegistry().Find("title.game_root");
      game_root && (*game_root)->GetLayer() > rex::SettingLayer::kTitle) {
    REXLOG_INFO("nhllegacy: game files: {} (title.game_root is set)", (*game_root)->GetText());
  } else {
    REXLOG_INFO("nhllegacy: game files: {}", g_game_root_note);
  }
  // What a tester's report needs to read the frame timing: the display and pacing settings.
  auto text = [](std::string_view name) {
    auto found = rex::GetSettingsRegistry().Find(name);
    return found ? (*found)->GetText() : std::string("?");
  };
  REXLOG_INFO("nhllegacy: display settings: fullscreen {} (exclusive {}), monitor {}, vsync {}, "
              "frame_limit {}, refresh_rate {}; overlay keys: settings {}, debug (fps) {}",
              text("ui.fullscreen"), text("ui.fullscreen_exclusive"), text("ui.monitor"),
              text("gpu.vsync"), text("gpu.frame_limit"), text("nhllegacy.refresh_rate"),
              text("ui.bind.settings"), text("ui.bind.debug"));
  REXLOG_INFO("nhllegacy: gpu settings: async_shader_compilation {}, readback_resolve {}, "
              "resolution_scale {}x{}, gpu_wait_sleep {}",
              text("gpu.xenos.async_shader_compilation"), text("gpu.xenos.readback_resolve"),
              text("gpu.resolution_scale_x"), text("gpu.resolution_scale_y"),
              text("nhllegacy.gpu_wait_sleep"));
  // Every GPU setting that isn't the SDK's default, so a report shows what the game ran with.
  if (GetSettings().dump_settings.Get()) {
    for (rex::SettingBase* setting : rex::GetSettingsRegistry().Enumerate()) {
      const rex::SettingConstraints& c = setting->GetConstraints();
      std::string extra;
      if (c.min || c.max) extra += std::format(" range {}..{}", c.min.value_or(0), c.max.value_or(0));
      if (!c.allowed.empty()) {
        extra += " allowed";
        for (const std::string& a : c.allowed) extra += " " + a;
      }
      if (c.mode == rex::SettingMode::kRequiresRestart) extra += " restart";
      if (c.mode == rex::SettingMode::kInitOnly) extra += " init-only";
      if (c.mode == rex::SettingMode::kLockedInGame) extra += " locked-in-game";
      if (c.debug_only) extra += " debug";
      if (c.no_save) extra += " nosave";
      REXLOG_INFO("nhllegacy: setting {} = {} (default {}){} | {}", setting->GetName(),
                  setting->GetText(), setting->GetDefaultText(), extra, setting->GetHelp());
    }
  }
  // Readback settings are always listed: they decide how often the CPU waits for the GPU.
  std::string changed;
  for (rex::SettingBase* setting : rex::GetSettingsRegistry().Enumerate("gpu")) {
    if (setting->GetText() == setting->GetDefaultText() &&
        setting->GetName().find("readback") == std::string::npos) {
      continue;
    }
    changed += std::format("{}{}={}", changed.empty() ? "" : ", ", setting->GetName(),
                           setting->GetText());
  }
  REXLOG_INFO("nhllegacy: gpu settings (readback, and any not at the SDK default): {}",
              changed.empty() ? "none" : changed);
}

std::filesystem::path BesideGameFolder() {
  auto found = rex::GetSettingsRegistry().Find("title.game_root");
  if (!found) return {};
  const std::string text = (*found)->GetText();  // UTF-8
  if (text.empty()) return {};
  fs::path root = fs::path(std::u8string(text.begin(), text.end())).lexically_normal();
  if (!root.has_filename()) root = root.parent_path();  // "game/extracted/"
  std::error_code ec;
  if (fs::is_regular_file(root, ec)) return rex::platform::GetExecutableFolder();  // a disc image
  return root.parent_path();
}

std::string GameFilesHelp() {
  return "NHL Legacy needs your own copy of the game. Put your disc image (.iso) next to "
         "nhllegacy.exe, or your extracted disc (the folder with default.xex) in a folder named "
         "\"game\" next to it. Or name it at the top of nhllegacy.toml: "
         "title.game_root = \"D:/Games/NHL Legacy.iso\" (forward slashes).";
}

}  // namespace nhllegacy
