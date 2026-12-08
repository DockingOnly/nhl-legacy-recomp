// nhllegacy - ReXGlue Recompiled Project
//
// The project's own settings (--nhllegacy.<name>) and the SDK defaults NHL Legacy needs.

#pragma once

#include <string>

#include <rex/result.h>
#include <rex/setting.h>
#include <rex/settings_registry.h>

namespace nhllegacy {

class Settings final : public rex::SettingOwner {
 public:
  Settings() : SettingOwner("nhllegacy") {}
  REX_SETTING(bool, freelist_lock, true,
              "Lock the game's lock-free free-lists so a pop can't take a node twice (ABA)");
  REX_SETTING(std::string, vp6_dump_dir, "",
              "Write every VP6 movie frame the game decodes to <dir> as .y4m files, for "
              "scripts/vp6-check.py (empty: off)");
  REX_SETTING(std::string, autoplay_dir, "",
              "Run the route in <dir>/steps.txt with a scripted pad, writing screenshots and "
              "steps.log to <dir>; needs --hid.drivers=autoplay (empty: off). For "
              "scripts/autoplay.ps1 -Background");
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
