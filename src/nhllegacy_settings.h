// nhllegacy - ReXGlue Recompiled Project
//
// The project's own settings (--nhllegacy.<name>) and the SDK defaults NHL Legacy needs.

#pragma once

#include <rex/result.h>
#include <rex/setting.h>
#include <rex/settings_registry.h>

namespace nhllegacy {

class Settings final : public rex::SettingOwner {
 public:
  Settings() : SettingOwner("nhllegacy") {}
  REX_SETTING(bool, freelist_lock, true,
              "Lock the game's lock-free free-lists so a pop can't take a node twice (ABA)");
};

/** The project's settings. Registered by ConfigureSettings. */
Settings& GetSettings();

/**
 * Registers the project's settings and sets title-layer defaults for SDK settings the game needs,
 * so it runs with no command-line flags. The config file, environment and command line still
 * override them. Call from the app's OnConfigure.
 */
[[nodiscard]] rex::Result<void> ConfigureSettings(rex::SettingsRegistry& registry);

}  // namespace nhllegacy
