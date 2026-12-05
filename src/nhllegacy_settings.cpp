// nhllegacy - ReXGlue Recompiled Project

#include "nhllegacy_settings.h"

#include <filesystem>
#include <format>
#include <string>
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
    {"gpu.xenos.readback_resolve", "full",
     "helmets, gloves and goalie pads are black with green blotches without GPU readback"},
    {"gpu.d3d12.render_target_path", "rtv",
     "the fast host render-target path, the one the project makes correct"},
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

// app.user_root goes in the per-user folder. app.cache_root stays next to the exe: shader caches
// are machine-specific and rebuildable, so they don't belong in the (roaming) per-user folder.
rex::Result<void> SetPathDefaults(rex::SettingsRegistry& registry) {
  const fs::path user_root = UserDataFolder();
  if (user_root.empty()) {
    REXLOG_WARN("nhllegacy: no per-user folder on this host; saves stay next to the exe");
    return rex::Ok();
  }
  if (auto result =
          registry.SetText(rex::SettingLayer::kTitle, "app.user_root", PathText(user_root));
      !result) {
    return result;
  }
  if (auto result =
          registry.SetText(rex::SettingLayer::kTitle, "app.cache_root", "{app.root}/cache");
      !result) {
    return result;
  }
  CopyOldUserData(user_root, rex::platform::GetExecutableFolder() / "cache");
  return rex::Ok();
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
  return SetPathDefaults(registry);
}

}  // namespace nhllegacy
