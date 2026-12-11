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
  REX_SETTING(std::string, vp6_replace, "",
              "Test only: <text>=<path> plays <path> instead of the first movie whose path "
              "contains <text> (e.g. ealogo=fe/movies/ntsc/attract_eng.vp6), to check movies "
              "the offline game never plays (empty: off)");
  REX_SETTING(std::string, vp6_environment, "",
              "Test only: replace every arena clip the pre-game asks for with "
              "rendering/movies/environment_<id>_<half|full>.vp6, given as <id>_<half|full> "
              "(e.g. 514_half), to check clips no team plays (empty: off)");
  REX_SETTING(std::string, autoplay_dir, "",
              "Run the route in <dir>/steps.txt with a scripted pad, writing screenshots and "
              "steps.log to <dir>; needs --hid.drivers=autoplay (empty: off). For "
              "scripts/autoplay.ps1 -Background");
  REX_SETTING(bool, load_poll_fix, true,
              "Report a load request that finished without a result as failed, instead of "
              "crashing on its null handle (A on the Play Now loading screen, MTL at NYR)");
  REX_SETTING(bool, load_poll_log, false,
              "Log every change in the game's async request polls (sub_83697368), to study the "
              "loading-screen crash; the null-handle case is always logged");
  REX_SETTING(bool, game_print_log, true,
              "Copy the game's own printf output (sub_83076D88) to the log, such as its "
              "out-of-memory messages");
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
