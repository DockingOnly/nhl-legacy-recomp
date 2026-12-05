// nhllegacy - ReXGlue Recompiled Project

#include "nhllegacy_settings.h"

#include <format>
#include <string_view>

namespace nhllegacy {

namespace {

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
  return rex::Ok();
}

}  // namespace nhllegacy
