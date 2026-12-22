// nhllegacy - the game's PC settings menu (F1, or hold Back and Start on a controller for 1 s).
//
// The menu is Dock UI's (thirdparty/dock-ui, dock::rex13::InstallSettingsMenu), the settings menu
// our SDK 0.13 recomps share: the SDK's rows in plain words (Display, Graphics, Performance,
// Audio, Controls), the Keys tab, Diagnostics, Achievements and Exit, the controller, saving to
// nhllegacy.toml, restart and exit. This file adds NHL Legacy's own rows (frame rate, refresh
// rate, widescreen, check volume, button prompts...), its words where the SDK's rows say
// something about this game, and ties the game's button prompts to the pad in use.

#include <format>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include <rex/hid/input_system.h>
#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>
#include <rex/ui/ui_system.h>

#include <dock/dock_pad.h>
#include <dock/dock_settings.h>
#include <dock/dock_ui.h>
#include <dock/rex13/dock_settings_menu.h>

#include "nhllegacy_settings.h"

namespace nhllegacy {

void UpdatePerformanceTarget();  // nhllegacy_perf.cpp
void RestoreRefreshRate();       // nhllegacy_display.cpp

// nhllegacy_prompts.cpp: the game's own button prompts.
enum class PromptStyle : u8 { kXbox, kPlayStation, kSwitch };
void SetPadPromptStyle(PromptStyle style);
PromptStyle CurrentPromptStyle();
void ApplyPromptSetting();

// nhllegacy_saveimport_menu.cpp: the Saves tab (Xbox 360 save import).
std::vector<dock::SettingRow> SaveImportRows(rex::ui::IUISystem& ui);

namespace {

std::string Text(std::string_view name) {
  auto found = rex::GetSettingsRegistry().Find(name);
  return found && *found ? (*found)->GetText() : std::string();
}

dock::SdkChoice On(std::string_view name) { return {"On", {{std::string(name), "true"}}}; }
dock::SdkChoice Off(std::string_view name) { return {"Off", {{std::string(name), "false"}}}; }

std::vector<dock::SdkChoice> Percent(std::string_view name, std::initializer_list<int> percents,
                                     double scale) {
  std::vector<dock::SdkChoice> out;
  for (int p : percents) {
    out.push_back({std::format("{}%", p), {{std::string(name), std::format("{}", p * scale)}}});
  }
  return out;
}

// NHL Legacy's rows. A row with the section and label of one of the SDK's (Dock UI's
// SdkSettings) takes its place; the others join their section at its end, or after the row
// their `after` names.
std::vector<dock::SdkSetting> GameRows() {
  std::vector<dock::SdkSetting> rows;
  const char* s = "Display";
  // The SDK's row, with the display's own refresh rate put back on leaving fullscreen.
  rows.push_back({s, "Window mode",
                  "Fullscreen covers the display and lets the game set its refresh rate. "
                  "Exclusive fullscreen hands the display to the game alone. Window runs in a "
                  "normal window.",
                  {{"Fullscreen", {{"ui.fullscreen", "true"}, {"ui.fullscreen_exclusive", "false"}}},
                   {"Exclusive fullscreen",
                    {{"ui.fullscreen", "true"}, {"ui.fullscreen_exclusive", "true"}}},
                   {"Window",
                    {{"ui.fullscreen", "false"}, {"ui.fullscreen_exclusive", "false"}},
                    [] { RestoreRefreshRate(); }}},
                  false,
                  true});
  // Keep 16:9 sets only the letterbox, which wins over widening, so a config file from before
  // widening (letterbox on) still shows as Keep 16:9.
  rows.push_back({s, "Picture shape",
                  "For displays wider or taller than 16:9 (21:9, 32:9, 16:10). Widen shows "
                  "more of the rink at the sides (or above and below on 16:10) and keeps the "
                  "scoreboard and menus 16:9 in the centre; movies keep 16:9 with bars. Keep 16:9 "
                  "adds black bars instead. Stretch fills the screen with the 16:9 picture. On a "
                  "16:9 display all three look the same.",
                  {{"Widen", {{"gpu.xenos.present_letterbox", "false"}, {"nhllegacy.widescreen", "true"}}},
                   {"Keep 16:9", {{"gpu.xenos.present_letterbox", "true"}}},
                   {"Stretch", {{"gpu.xenos.present_letterbox", "false"}, {"nhllegacy.widescreen", "false"}}}}});
  rows.push_back({s, "Refresh rate (fullscreen)",
                  "The game makes 60 or 30 frames a second. Automatic switches a 144 or 165 Hz "
                  "display to 120 Hz while the game runs, so every frame shows for the same "
                  "time, unless G-Sync or FreeSync already does that. With Frame rate 144 it "
                  "keeps a 144 Hz display as it is and switches a 165 or 240 Hz one to 144 Hz if "
                  "it can. Leave as is keeps your display's rate.",
                  {{"Automatic", {{"nhllegacy.refresh_rate", "auto"}}},
                   {"Leave as is", {{"nhllegacy.refresh_rate", "off"}}},
                   {"120 Hz", {{"nhllegacy.refresh_rate", "120"}}},
                   {"60 Hz", {{"nhllegacy.refresh_rate", "60"}}}},
                  true});
  rows.push_back({s, "Frame rate",
                  "60 is the console's rate. 120 needs a display at 120 Hz or faster (in "
                  "fullscreen, Refresh rate Automatic switches a 144 or 165 Hz display to 120) and "
                  "a fast PC. 144 needs a 144 Hz display, or G-Sync or FreeSync at 144 Hz or "
                  "faster, and a faster PC; elsewhere it runs at 120. In fullscreen, a change to "
                  "or from 144 picks the display's rate at the next start. At 120 or 144, keep "
                  "Render resolution at 1440p or lower: 2160p can't keep up in replays and "
                  "close-ups, even on an RTX 4080.",
                  {{"60", {{"nhllegacy.frame_rate", "60"}}, [] { UpdatePerformanceTarget(); }},
                   {"120", {{"nhllegacy.frame_rate", "120"}}, [] { UpdatePerformanceTarget(); }},
                   {"144", {{"nhllegacy.frame_rate", "144"}}, [] { UpdatePerformanceTarget(); }}},
                  true});
  // The rate itself applies at once (nhllegacy_vblank.cpp reads it every frame); what waits is
  // the display's refresh rate, which ApplyRefreshRate picks at launch from it in fullscreen:
  // a multiple of 144 with 144, of 60 otherwise. So only a change to or from 144 waits, and
  // only in fullscreen with Refresh rate not left as is.
  rows.back().restart_if = [](int launch, int now) {
    constexpr int k144 = 2;
    return (launch == k144) != (now == k144) && Text("ui.fullscreen") == "true" &&
           Text("nhllegacy.refresh_rate") != "off";
  };
  rows.push_back({s, "Menus and cutscenes",
                  "The game shows menus, replays and cutscenes at half its frame rate, as on the "
                  "console. Full rate shows them at 60 (or 120 or 144) too: they play at the same "
                  "speed, only smoother.",
                  {{"Full rate", {{"nhllegacy.force_60fps", "true"}}},
                   {"Half (as on the console)", {{"nhllegacy.force_60fps", "false"}}}}});
  rows.push_back({s, "Movie smoothing",
                  "The full-screen movies (the logos at start-up, the intro before a match) are "
                  "made at 30 frames a second. Smoothing adds a frame between each two, built "
                  "from the motion between them, so they play at 60 like the rest of the game. "
                  "Needs Menus and cutscenes at Full rate.",
                  {{"On (60)", {{"nhllegacy.movie_interpolation", "true"}}},
                   {"Off (30, as made)", {{"nhllegacy.movie_interpolation", "false"}}}}});

  s = "Graphics";
  rows.push_back({s, "Render resolution",
                  "The game draws at 1280x720, as on the console. Higher draws more pixels for a "
                  "sharper picture and costs more of the graphics card. 1440p suits an RTX "
                  "3070 or 4070 class card, and an RTX 4080 class one holds 120 or 144 with it. "
                  "2160p needs an RTX 4080 class card and is for 60: at 120 or 144, replays, "
                  "close-ups and the penalty-box split screen can't keep up and turn choppy.",
                  {{"720p (console)",
                    {{"gpu.resolution_scale_x", "1"}, {"gpu.resolution_scale_y", "1"}}},
                   {"1440p (2x)", {{"gpu.resolution_scale_x", "2"}, {"gpu.resolution_scale_y", "2"}}},
                   {"2160p (3x)", {{"gpu.resolution_scale_x", "3"}, {"gpu.resolution_scale_y", "3"}}}}});
  rows.push_back({s, "Texture filtering",
                  "Keeps the ice, boards and crowd sharp at an angle. Costs very little.",
                  {{"Game's choice", {{"gpu.anisotropic_override", "-1"}}},
                   {"2x", {{"gpu.anisotropic_override", "2"}}},
                   {"4x", {{"gpu.anisotropic_override", "3"}}},
                   {"8x", {{"gpu.anisotropic_override", "4"}}},
                   {"16x", {{"gpu.anisotropic_override", "5"}}}}});

  s = "Performance";
  rows.push_back({s, "Graphics readback",
                  "How the game reads pictures back from the graphics card (team colours on "
                  "helmets, gloves and pads). Fast doesn't wait for the card. Accurate waits "
                  "every time and is much slower; use it only if something looks wrong.",
                  {{"Fast (recommended)", {{"gpu.xenos.readback_resolve", "fast"}}},
                   {"Accurate (slower)", {{"gpu.xenos.readback_resolve", "full"}}}}});
  rows.push_back({s, "Rest the CPU while waiting",
                  "Lets the game's render thread sleep while it waits for the graphics card, "
                  "instead of keeping a CPU core busy.",
                  {On("nhllegacy.gpu_wait_sleep"), Off("nhllegacy.gpu_wait_sleep")},
                  true});  // read once (nhllegacy_hooks.cpp: GpuWaitSleepEnabled)
  rows.push_back({s, "Low latency",
                  "Keeps the game from running a frame ahead of the graphics card, so what you "
                  "press shows a frame sooner: 8 ms sooner at 120 frames a second, 16 at 60. Turn "
                  "it off if the game stutters on a slower PC.",
                  {On("nhllegacy.low_latency"), Off("nhllegacy.low_latency")}});

  s = "Audio";
  rows.push_back({s, "Volume",
                  "The game's overall volume. Music, commentary, effects and crowd have their own "
                  "levels in the game's own Settings menu.",
                  Percent("apu.gain", {0, 10, 25, 50, 75, 100, 125, 150, 200}, 0.01)});
  rows.push_back({s, "Check volume",
                  "How loud body checks are, against the game's own level. Only checks change: "
                  "boards, puck, skates and the crowd stay as they are.",
                  Percent("nhllegacy.check_volume", {100, 125, 150, 200, 250, 300}, 1), true});
  rows.back().after = "Volume";

  s = "Controls";
  rows.push_back({s, "Button prompts",
                  "The buttons the game shows in its menus and help. Automatic follows the "
                  "controller used last: PlayStation shapes on a DualSense or DualShock, Switch "
                  "letters on a Switch controller (by position: the bottom button is B), Xbox on "
                  "any other. The PlayStation and Switch art is made from your disc by setup.",
                  {{"Automatic", {{"nhllegacy.button_prompts", "auto"}}, [] { ApplyPromptSetting(); }},
                   {"Xbox", {{"nhllegacy.button_prompts", "xbox"}}, [] { ApplyPromptSetting(); }},
                   {"PlayStation", {{"nhllegacy.button_prompts", "playstation"}},
                    [] { ApplyPromptSetting(); }},
                   {"Switch", {{"nhllegacy.button_prompts", "switch"}},
                    [] { ApplyPromptSetting(); }}}});
  rows.back().after = "Right stick dead zone";

  s = "Ultimate Team";
  rows.push_back({s, "Ultimate Team",
                  "Hockey Ultimate Team, single player. Works offline: your team is saved on this "
                  "PC.",
                  {Off("nhllegacy.hut"), On("nhllegacy.hut")},
                  true});  // read once (nhllegacy_hut.cpp: HutOn)

  s = "Diagnostics";
  rows.push_back({s, "Frame timing in the log",
                  "Every 5 s the log records the frame rate and how evenly frames reached the "
                  "screen, so a shared log shows how smooth the game ran.",
                  {On("nhllegacy.frame_log"), Off("nhllegacy.frame_log")},
                  true});
  return rows;
}

PromptStyle ToPromptStyle(dock::PadStyle glyphs) {
  switch (glyphs) {
    case dock::PadStyle::kPlayStation: return PromptStyle::kPlayStation;
    case dock::PadStyle::kNintendo: return PromptStyle::kSwitch;
    default: return PromptStyle::kXbox;
  }
}

dock::PadStyle ToPadStyle(PromptStyle style) {
  switch (style) {
    case PromptStyle::kPlayStation: return dock::PadStyle::kPlayStation;
    case PromptStyle::kSwitch: return dock::PadStyle::kNintendo;
    default: return dock::PadStyle::kXbox;
  }
}

}  // namespace

// Exit Game in the game's own main menu (nhllegacy_exitmenu.cpp): called on a guest thread once
// the player confirmed. Quits as the Exit tab does, on the UI thread.
void ExitGameFromGame() {
  REXLOG_INFO("nhllegacy: exit game from the game's menu");
  dock::rex13::ExitGame();
}

std::string SaveSettingsFile() { return dock::rex13::SaveSettings(); }

void InstallSettingsMenu(rex::ui::IUISystem& ui, rex::hid::IInputSystem& input) {
  // Dock UI's theme and fonts are set by dock::rex13::App (main.cpp).
  dock::rex13::InstallSettingsMenu(
      ui, &input,
      {.settings = GameRows(),
       .key_rows = dock::rex13::KeyRowsOptions{
           .overlay_keys = {{"game_settings", "Settings menu", "Opens this menu."},
                            {"achievements", "Achievements", "Opens the achievements list."},
                            {"performance", "Performance overlay",
                             "Shows the frame counter, then the performance window, then nothing."},
                            {"screenshot", "Screenshot",
                             "Saves what's on screen to Pictures\\NHL Legacy."}}},
       .unbind_sdk_settings = true,
       .rows = [&ui] { return SaveImportRows(ui); },
       // The game's own prompts follow the pad too (nhllegacy_prompts.cpp), and Dock UI's (the
       // settings sheet's hints), in its names, unless Button prompts names one style for both.
       .on_pad =
           [](dock::PadStyle glyphs) {
             SetPadPromptStyle(ToPromptStyle(glyphs));
             dock::SetPadStyle(ToPadStyle(CurrentPromptStyle()));
           },
       // Keys play the game only as a controller (Keyboard as a controller): then its prompts are
       // Xbox's, as the keys stand in for an Xbox pad. Other keys (F1) leave them.
       .on_keyboard =
           [] {
             if (Text("hid.mnk_mode") == "true") SetPadPromptStyle(PromptStyle::kXbox);
           },
       .before_leaving = [] { RestoreRefreshRate(); },
       .script = GetSettings().menu_script.Get(),
       .log_name = "nhllegacy"});
}

void UninstallSettingsMenu() { dock::rex13::UninstallSettingsMenu(); }

}  // namespace nhllegacy
