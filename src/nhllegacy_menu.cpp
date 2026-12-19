// nhllegacy - the game's PC settings menu (F1, or hold Back and Start on a controller for 1 s).
//
// The SDK's settings overlay (F4, unbound by default) lists every setting the SDK has, a few
// hundred, by their internal names. This menu is the short list a player needs, in plain words,
// grouped as Display, Graphics, Performance, Audio, Controls, Keys and Diagnostics. Each row
// picks one of a few values; a value can set more than one setting (window mode sets
// ui.fullscreen and ui.fullscreen_exclusive). Changes apply at once where the SDK allows, are marked when they
// wait for the next start, and are saved to the config file (nhllegacy.toml) straight away.
// Window mode, display and window size ask to be kept, and go back by themselves after 15 s.
//
// The sheet itself is Dock UI's (thirdparty/dock-ui, dock::SettingsSheet), the settings menu our
// recomps share: this file says what the rows are and ties them to the SDK's settings. Mouse,
// keyboard (arrows, Tab, Enter, Esc) and controller (D-pad or left stick, LB/RB, A, B, Y) drive
// it the same way. While it shows, the game gets no input.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <xinput.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <imgui.h>
#include <rex/app/app.h>
#include <rex/hid/input_system.h>
#include <rex/logging/log_category.h>
#include <rex/settings_registry.h>
#include <rex/ui/ui_system.h>

#include <dock/dock_pad.h>
#include <dock/dock_settings.h>
#include <dock/dock_ui.h>
#include <dock/rex13/dock_achievements.h>
#include <dock/rex13/dock_keys.h>
#include <dock/rex13/dock_toasts.h>

#include "nhllegacy_settings.h"

#pragma comment(lib, "shell32.lib")

namespace nhllegacy {

void SetPerformanceOverlay(u32 mode);  // nhllegacy_perf.cpp
void UpdatePerformanceTarget();         // nhllegacy_perf.cpp

void RestoreRefreshRate();  // nhllegacy_display.cpp

// nhllegacy_prompts.cpp: the game's own button prompts.
enum class PromptStyle : u8 { kXbox, kPlayStation, kSwitch };
void SetPadPromptStyle(PromptStyle style);
PromptStyle CurrentPromptStyle();
void ApplyPromptSetting();

namespace {

constexpr std::string_view kOverlayName = "game_settings";

// --- The rows ------------------------------------------------------------------------------------

struct Choice {
  std::string label;
  std::vector<std::pair<std::string, std::string>> sets;  // setting name, text
  std::function<void()> then = nullptr;                   // after it applies
};

struct Row {
  const char* section;
  std::string label;
  std::string help;
  std::vector<Choice> choices;
  bool next_start = false;  // applied when the game next starts (beyond the SDK's own restart flag)
  bool confirm = false;     // can leave the screen unusable: kept only if the player says so
  std::string button;       // a button row instead of a choice: its text and what it does
  std::function<void()> action = nullptr;
  // With next_start: which changes (launch value -> now, as choice indexes) wait for the next
  // start; null: all of them (dock::SettingRow::restart_if).
  std::function<bool(int, int)> restart_if = nullptr;
};

rex::SettingBase* Find(std::string_view name) {
  auto found = rex::GetSettingsRegistry().Find(name);
  return found ? *found : nullptr;
}

std::string Text(std::string_view name) {
  rex::SettingBase* s = Find(name);
  return s ? s->GetText() : std::string();
}

Choice On(std::string_view name) { return {"On", {{std::string(name), "true"}}}; }
Choice Off(std::string_view name) { return {"Off", {{std::string(name), "false"}}}; }

// Numbers compare as numbers, so "1.0" from a file still matches "1".
bool Same(const std::string& a, const std::string& b) {
  if (a == b) return true;
  char* end_a = nullptr;
  char* end_b = nullptr;
  const double x = std::strtod(a.c_str(), &end_a);
  const double y = std::strtod(b.c_str(), &end_b);
  return end_a && !*end_a && end_b && !*end_b && !a.empty() && !b.empty() &&
         std::abs(x - y) < 1e-6;
}

int Current(const std::vector<Choice>& choices) {
  for (size_t i = 0; i < choices.size(); ++i) {
    bool all = true;
    for (const auto& [name, text] : choices[i].sets) all = all && Same(Text(name), text);
    if (all) return static_cast<int>(i);
  }
  return -1;
}

std::wstring Widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }

std::string Narrow(const wchar_t* w) {
  std::string out;
  for (; *w; ++w) out.push_back(*w < 128 ? static_cast<char>(*w) : '?');
  return out;
}

// ui.monitor's order: the primary display, then the others as EnumDisplayDevices lists them.
std::vector<Choice> MonitorChoices() {
  std::vector<Choice> out;
  for (int pass = 0; pass < 2; ++pass) {
    DISPLAY_DEVICEW dd = {sizeof(dd)};
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dd, 0); ++i, dd = {sizeof(dd)}) {
      if (!(dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
      const bool primary = dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE;
      if (primary != (pass == 0)) continue;
      DISPLAY_DEVICEW monitor = {sizeof(monitor)};
      std::string name = EnumDisplayDevicesW(dd.DeviceName, 0, &monitor, 0)
                             ? Narrow(monitor.DeviceString)
                             : Narrow(dd.DeviceName);
      DEVMODEW mode = {};
      mode.dmSize = sizeof(mode);
      if (EnumDisplaySettingsW(dd.DeviceName, ENUM_CURRENT_SETTINGS, &mode)) {
        name += std::format(", {}x{} {} Hz", mode.dmPelsWidth, mode.dmPelsHeight,
                            mode.dmDisplayFrequency);
      }
      const int index = static_cast<int>(out.size());
      out.push_back({std::format("{}{}: {}", index + 1, primary ? " (main)" : "", name),
                     {{"ui.monitor", std::to_string(index)}}});
    }
  }
  if (out.empty()) out.push_back({"1", {{"ui.monitor", "0"}}});
  return out;
}

std::vector<Choice> AudioDeviceChoices();  // after Sdl(), which it calls

// The largest desktop any attached display has: window sizes past it can't be seen whole.
std::pair<DWORD, DWORD> LargestDisplay() {
  DWORD w = 0, h = 0;
  DISPLAY_DEVICEW dd = {sizeof(dd)};
  for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dd, 0); ++i, dd = {sizeof(dd)}) {
    if (!(dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsW(dd.DeviceName, ENUM_CURRENT_SETTINGS, &mode)) {
      w = std::max(w, mode.dmPelsWidth);
      h = std::max(h, mode.dmPelsHeight);
    }
  }
  return {w ? w : 1920, h ? h : 1080};
}

std::vector<Choice> Percent(std::string_view name, std::initializer_list<int> percents,
                            double scale) {
  std::vector<Choice> out;
  for (int p : percents) {
    out.push_back({std::format("{}%", p), {{std::string(name), std::format("{}", p * scale)}}});
  }
  return out;
}

std::filesystem::path ExeFolder() {
  wchar_t path[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return std::filesystem::path(path).parent_path();
}

std::vector<Row> BuildRows(rex::ui::IUISystem& ui) {
  std::vector<Row> rows;
  const char* s = "Display";
  rows.push_back({s, "Window mode",
                  "Fullscreen covers the display and lets the game set its refresh rate. "
                  "Exclusive fullscreen hands the display to the game alone. Window runs in a "
                  "normal window.",
                  {{"Fullscreen", {{"ui.fullscreen", "true"}, {"ui.fullscreen_exclusive", "false"}}},
                   {"Exclusive fullscreen",
                    {{"ui.fullscreen", "true"}, {"ui.fullscreen_exclusive", "true"}}},
                   // Leaving fullscreen: put the display's own refresh rate back now.
                   {"Window",
                    {{"ui.fullscreen", "false"}, {"ui.fullscreen_exclusive", "false"}},
                    [] { RestoreRefreshRate(); }}},
                  false,
                  true});
  rows.push_back({s, "Display", "Which display the game opens on.", MonitorChoices(), false, true});
  {
    // The display's own size first (the SDK's 0 x 0, its default), then the common sizes
    // that fit on the largest display, and the size in the config file if it is none of these,
    // so the row always shows a real value and a change can always be put back.
    const auto [max_w, max_h] = LargestDisplay();
    std::vector<Choice> sizes = {
        {"The display's size", {{"ui.window_width", "0"}, {"ui.window_height", "0"}}}};
    for (auto [w, h] : {std::pair{1280, 720}, {1600, 900}, {1920, 1080}, {1920, 1200},
                        {2560, 1080}, {2560, 1440}, {2560, 1600}, {3440, 1440}, {3840, 1600},
                        {3840, 2160}, {5120, 1440}}) {
      if (w == 1280 || (DWORD(w) <= max_w && DWORD(h) <= max_h)) {
        sizes.push_back({std::format("{} x {}", w, h),
                         {{"ui.window_width", std::to_string(w)},
                          {"ui.window_height", std::to_string(h)}}});
      }
    }
    if (Current(sizes) < 0) {
      const std::string w = Text("ui.window_width"), h = Text("ui.window_height");
      sizes.push_back({std::format("{} x {}", w, h), {{"ui.window_width", w}, {"ui.window_height", h}}});
    }
    rows.push_back({s, "Window size", "The window's size when Window mode is Window.", sizes,
                    false, true});
  }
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
  rows.push_back({s, "Performance overlay",
                  "The frame rate in the corner, or a small window with a frame-time graph and "
                  "pacing. Its details add input latency and the graphics card's time per frame. "
                  "F9 cycles them in game.",
                  {{"Off", {{"nhllegacy.performance_overlay", "0"}}, [] { SetPerformanceOverlay(0); }},
                   {"Frame counter", {{"nhllegacy.performance_overlay", "1"}},
                    [] { SetPerformanceOverlay(1); }},
                   {"Window", {{"nhllegacy.performance_overlay", "2"}},
                    [] { SetPerformanceOverlay(2); }},
                   {"Window and details", {{"nhllegacy.performance_overlay", "3"}},
                    [] { SetPerformanceOverlay(3); }}}});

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
  rows.push_back({s, "Anti-aliasing",
                  "Smooths jagged edges after the game draws. FXAA costs very little.",
                  {{"Off", {{"gpu.xenos.swap_post_effect", "none"}}},
                   {"FXAA", {{"gpu.xenos.swap_post_effect", "fxaa"}}},
                   {"FXAA (strong)", {{"gpu.xenos.swap_post_effect", "fxaa_extreme"}}}}});
  rows.push_back({s, "Sharpening and upscaling",
                  "Sharpens the picture on its way to your screen. CAS brings back detail lost "
                  "to blur, and scales the picture up more sharply than plain filtering. FSR 1 "
                  "is made for a render resolution below your screen's, such as 1440p on a 4K "
                  "screen; at your screen's own resolution it works as CAS. Off scales with "
                  "plain filtering.",
                  {{"Off", {{"gpu.xenos.present_effect", "bilinear"}}},
                   {"CAS", {{"gpu.xenos.present_effect", "cas"},
                            {"gpu.xenos.present_cas_additional_sharpness", "0"}}},
                   {"CAS (strong)", {{"gpu.xenos.present_effect", "cas"},
                                     {"gpu.xenos.present_cas_additional_sharpness", "0.5"}}},
                   {"FSR 1", {{"gpu.xenos.present_effect", "fsr"},
                              {"gpu.xenos.present_cas_additional_sharpness", "0"},
                              {"gpu.xenos.present_fsr_sharpness_reduction", "0.2"}}}}});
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
  rows.push_back({s, "Prepare shaders in the background",
                  "On, a new effect can be missing for a moment the first time it shows. Off, "
                  "the game pauses briefly instead. Shaders are kept, so either happens once.",
                  {On("gpu.xenos.async_shader_compilation"),
                   Off("gpu.xenos.async_shader_compilation")}});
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
  rows.push_back({s, "Volume", "The game's overall volume.",
                  Percent("apu.gain", {0, 10, 25, 50, 75, 100, 125, 150, 200}, 0.01)});
  rows.push_back({s, "Check volume",
                  "How loud body checks are, against the game's own level. Only checks change: "
                  "boards, puck, skates and the crowd stay as they are.",
                  Percent("nhllegacy.check_volume", {100, 125, 150, 200, 250, 300}, 1), true});
  rows.push_back({s, "Output device",
                  "Where the sound plays. System default follows the device Windows picks. "
                  "Music, commentary, effects and crowd have their own levels in the game's "
                  "own Settings menu.",
                  AudioDeviceChoices()});
  rows.push_back({s, "Mute", "Silence the game.", {Off("apu.mute"), On("apu.mute")}});
  rows.push_back({s, "Mute in the background",
                  "Silence the game while another window is in front.",
                  {Off("apu.mute_unfocused"), On("apu.mute_unfocused")}});

  s = "Controls";
  rows.push_back({s, "Vibration", "Controller rumble.", {On("hid.vibration"), Off("hid.vibration")}});
  rows.push_back({s, "Left stick dead zone",
                  "How far the stick must move before the game sees it. Raise it if players "
                  "drift with the stick let go.",
                  Percent("hid.left_stick_deadzone", {0, 5, 10, 15, 20, 25, 30}, 0.01)});
  rows.push_back({s, "Right stick dead zone", "The same for the right stick.",
                  Percent("hid.right_stick_deadzone", {0, 5, 10, 15, 20, 25, 30}, 0.01)});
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
  rows.push_back({s, "Controller in the background",
                  "Keep the controller working while another window is in front.",
                  {Off("hid.sdl.background_events"), On("hid.sdl.background_events")}});
  rows.push_back({s, "Keyboard as a controller",
                  "Play with the keyboard: WASD is the left stick, arrows the right stick, Space "
                  "is A, Enter is Start. Change the keys under Keys.",
                  {Off("hid.mnk_mode"), On("hid.mnk_mode")}});
  rows.push_back({s, "Mouse as the right stick", "With Keyboard as a controller on.",
                  {Off("hid.mnk_mouse"), On("hid.mnk_mouse")}});

  s = "Diagnostics";
  rows.push_back({s, "Frame timing in the log",
                  "Every 5 s the log records the frame rate and how evenly frames reached the "
                  "screen, so a shared log shows how smooth the game ran.",
                  {On("nhllegacy.frame_log"), Off("nhllegacy.frame_log")},
                  true});
  rows.push_back({s, "Open the logs folder", "The game's logs, for a bug report.", {}, false, false,
                  "Open", [] {
                    const std::string logs = Text("app.log_root");
                    ShellExecuteW(nullptr, L"open", Widen(logs).c_str(), nullptr, nullptr,
                                  SW_SHOWNORMAL);
                  }});
  if (std::filesystem::exists(ExeFolder() / "Share Logs.cmd")) {
    rows.push_back({s, "Share logs", "Makes a zip of the latest logs to send with a bug report.",
                    {}, false, false, "Open", [] {
                      const std::wstring cmd = (ExeFolder() / "Share Logs.cmd").wstring();
                      ShellExecuteW(nullptr, L"open", cmd.c_str(), nullptr,
                                    ExeFolder().wstring().c_str(), SW_SHOWNORMAL);
                    }});
  }
  // A setting whose driver isn't loaded (hid.sdl.* with another input driver) has no row.
  std::erase_if(rows, [](const Row& row) {
    for (const Choice& c : row.choices) {
      for (const auto& [name, text] : c.sets) {
        if (!Find(name)) return true;
      }
    }
    return false;
  });
  return rows;
}

// --- Saving --------------------------------------------------------------------------------------

// Returns an empty string, or what went wrong (the sheet shows it).
std::string Save() {
  const std::string file = Text("app.config_file");
  if (file.empty()) return {};
  if (auto result = rex::GetSettingsRegistry().Save(std::filesystem::path(file)); !result) {
    const std::string problem = "Couldn't save the settings: " + result.error().message;
    REXLOG_WARN("nhllegacy: settings menu: {}", problem);
    // The menu's footer says so too, but a save from elsewhere (the game's own menus) has none.
    dock::rex13::ShowNotice({.caption = "Settings not saved", .text = result.error().message});
    return problem;
  }
  return {};
}

std::string Apply(const std::string& label, const Choice& choice) {
  for (const auto& [name, text] : choice.sets) {
    rex::SettingBase* setting = Find(name);
    if (!setting) continue;
    if (auto result = setting->SetText(rex::SettingLayer::kRuntime, text); !result) {
      const std::string problem = std::format("{}: {}", label, result.error().message);
      REXLOG_WARN("nhllegacy: settings menu: {}", problem);
      return problem;
    }
  }
  REXLOG_INFO("nhllegacy: settings menu: {} = {}", label, choice.label);
  if (choice.then) choice.then();
  return Save();
}

bool WaitsForRestart(const Row& row) {
  if (row.next_start) return true;
  for (const Choice& c : row.choices) {
    for (const auto& [name, text] : c.sets) {
      rex::SettingBase* s = Find(name);
      if (s && (s->GetConstraints().mode == rex::SettingMode::kRequiresRestart ||
                s->GetConstraints().mode == rex::SettingMode::kInitOnly)) {
        return true;
      }
    }
  }
  return false;
}

// Set at the command line, by the environment or locked by code: the menu can't change it.
// (The runtime layer the menu writes sits above the command line in the SDK's order, so a
// command-line value is "held" by being the top layer, not by being above the runtime one.)
bool HeldAbove(const std::vector<Choice>& choices) {
  for (const Choice& c : choices) {
    for (const auto& [name, text] : c.sets) {
      rex::SettingBase* s = Find(name);
      if (!s) continue;
      const rex::SettingLayer layer = s->GetLayer();
      if (layer == rex::SettingLayer::kEnvironment || layer == rex::SettingLayer::kCommandLine ||
          layer == rex::SettingLayer::kLock) {
        return true;
      }
    }
  }
  return false;
}

// The rows as Dock UI's sheet takes them: each reads and writes its SDK settings.
std::vector<dock::SettingRow> SheetRows(rex::ui::IUISystem& ui) {
  std::vector<dock::SettingRow> out;
  for (Row& row : BuildRows(ui)) {
    dock::SettingRow r;
    r.section = row.section;
    r.label = row.label;
    r.help = row.help;
    if (row.action) {
      r.button = row.button;
      r.press = row.action;
      out.push_back(std::move(r));
      continue;
    }
    r.next_start = WaitsForRestart(row);
    r.restart_if = row.restart_if;
    r.confirm = row.confirm;
    auto choices = std::make_shared<std::vector<Choice>>(std::move(row.choices));
    for (const Choice& c : *choices) r.choices.push_back(c.label);
    r.current = [choices] { return Current(*choices); };
    r.choose = [choices, label = row.label](int i) { return Apply(label, (*choices)[i]); };
    r.locked = [choices] { return HeldAbove(*choices); };
    out.push_back(std::move(r));
  }
  return out;
}

// The Keys tab: the menus' keys, then the keyboard as a controller (dock::rex13::KeyRows).
dock::rex13::KeyRowsOptions KeyOptions() {
  return {.section = "Keys",
          .overlay_keys = {{"game_settings", "Settings menu", "Opens this menu."},
                           {"achievements", "Achievements", "Opens the achievements list."},
                           {"performance", "Performance overlay",
                            "Shows the frame counter, then the performance window, then nothing."},
                           {"screenshot", "Screenshot",
                            "Saves what's on screen to Pictures\\NHL Legacy."}},
          .controller_keys = true,
          .save = [] { return Save(); }};
}

// Every setting the rows touch, back to its default (those the command line holds stay).
std::string RestoreDefaults(rex::ui::IUISystem& ui) {
  std::set<std::string> names;
  for (const std::string& name : dock::rex13::KeyRowSettings(KeyOptions())) names.insert(name);
  for (const Row& row : BuildRows(ui)) {
    for (const Choice& c : row.choices) {
      for (const auto& [name, text] : c.sets) names.insert(name);
    }
  }
  for (const std::string& name : names) {
    if (rex::SettingBase* s = Find(name); s && s->GetLayer() == rex::SettingLayer::kRuntime) {
      (void)s->Reset();
    }
  }
  REXLOG_INFO("nhllegacy: settings menu: defaults restored");
  return Save();
}

// --- Controller ----------------------------------------------------------------------------------

rex::ui::IUISystem* g_ui = nullptr;

// The SDK hides pads from the game while a menu shows, and gives ImGui none, so the menu reads the
// pad itself. Through SDL first: the SDK's input driver is SDL's, which has every pad open
// (Xbox, DualSense, DualShock, Switch Pro), and SDL says what kind each is, for the button names.
// XInput is the fallback (an input driver without SDL). SDL is called on the UI thread only, where
// the SDK pumps its events. Never through the SDK: its GetState can wait on the UI thread while it
// holds the input lock, and deadlocked when called from here (from this thread at exit, from the
// UI thread against a game thread holding the lock).

// A pad as the menu sees it: XInput's button bits and axes (up is positive), and whose names its
// buttons go by.
struct Pad {
  bool connected = false;
  WORD buttons = 0;
  SHORT lx = 0, ly = 0, rx = 0, ry = 0;
  BYTE lt = 0, rt = 0;
  dock::PadStyle glyphs = dock::PadStyle::kXbox;
};

// SDL, through the DLL the SDK already loaded: its window's cursor and the pads it opened.
struct SdlApi {
  bool (*hide_cursor)() = nullptr;
  bool (*show_cursor)() = nullptr;
  bool (*cursor_visible)() = nullptr;
  u32* (*get_gamepads)(int*) = nullptr;
  void* (*gamepad_from_id)(u32) = nullptr;
  int (*gamepad_type)(void*) = nullptr;
  bool (*gamepad_button)(void*, int) = nullptr;
  i16 (*gamepad_axis)(void*, int) = nullptr;
  void (*free)(void*) = nullptr;
  u32* (*audio_devices)(int*) = nullptr;
  const char* (*audio_device_name)(u32) = nullptr;
  const char* (*gamepad_name_for_id)(u32) = nullptr;

  bool HasCursor() const { return hide_cursor && show_cursor && cursor_visible; }
  bool HasPads() const {
    return get_gamepads && gamepad_from_id && gamepad_type && gamepad_button && gamepad_axis &&
           free;
  }
};

template <typename Fn>
void Load(HMODULE m, Fn& fn, const char* name) {
  fn = reinterpret_cast<Fn>(GetProcAddress(m, name));
}

const SdlApi& Sdl() {
  static const SdlApi sdl = [] {
    SdlApi api;
    for (const wchar_t* dll : {L"SDL3rd.dll", L"SDL3.dll", L"SDL3d.dll"}) {
      if (HMODULE m = GetModuleHandleW(dll)) {
        Load(m, api.hide_cursor, "SDL_HideCursor");
        Load(m, api.show_cursor, "SDL_ShowCursor");
        Load(m, api.cursor_visible, "SDL_CursorVisible");
        Load(m, api.get_gamepads, "SDL_GetGamepads");
        Load(m, api.gamepad_from_id, "SDL_GetGamepadFromID");
        Load(m, api.gamepad_type, "SDL_GetGamepadType");
        Load(m, api.gamepad_button, "SDL_GetGamepadButton");
        Load(m, api.gamepad_axis, "SDL_GetGamepadAxis");
        Load(m, api.free, "SDL_free");
        Load(m, api.audio_devices, "SDL_GetAudioPlaybackDevices");
        Load(m, api.audio_device_name, "SDL_GetAudioDeviceName");
        Load(m, api.gamepad_name_for_id, "SDL_GetGamepadNameForID");
        break;
      }
    }
    if (!api.HasCursor()) REXLOG_WARN("nhllegacy: SDL cursor calls not found; it won't hide");
    if (!api.HasPads()) REXLOG_WARN("nhllegacy: SDL pad calls not found; the menu reads XInput");
    return api;
  }();
  return sdl;
}

// apu.device's choices: the system default, then SDL's playback devices by name (the SDK opens
// the one whose name matches), and the saved name if it isn't connected, so the row shows it.
std::vector<Choice> AudioDeviceChoices() {
  std::vector<Choice> out = {{"System default", {{"apu.device", ""}}}};
  const SdlApi& sdl = Sdl();
  if (sdl.audio_devices && sdl.audio_device_name && sdl.free) {
    int count = 0;
    if (u32* ids = sdl.audio_devices(&count)) {
      for (int i = 0; i < count; ++i) {
        const char* name = sdl.audio_device_name(ids[i]);
        if (!name || !*name) continue;
        const bool seen = std::any_of(out.begin(), out.end(), [&](const Choice& c) {
          return c.sets[0].second == name;
        });
        if (!seen) out.push_back({name, {{"apu.device", name}}});
      }
      sdl.free(ids);
    }
  }
  const std::string saved = Text("apu.device");
  if (!saved.empty() && std::none_of(out.begin(), out.end(), [&](const Choice& c) {
        return c.sets[0].second == saved;
      })) {
    out.push_back({saved + " (not connected)", {{"apu.device", saved}}});
  }
  return out;
}

// SDL_GamepadType, SDL_GamepadButton and SDL_GamepadAxis values (SDL3's SDL_gamepad.h).
enum : int {
  kSdlPs3 = 4, kSdlPs4 = 5, kSdlPs5 = 6, kSdlSwitchPro = 7, kSdlJoyConLeft = 8,
  kSdlJoyConRight = 9, kSdlJoyConPair = 10,
};
enum : int {
  kSdlSouth, kSdlEast, kSdlWest, kSdlNorth, kSdlBack, kSdlGuide, kSdlStart, kSdlLeftStick,
  kSdlRightStick, kSdlLeftShoulder, kSdlRightShoulder, kSdlDpadUp, kSdlDpadDown, kSdlDpadLeft,
  kSdlDpadRight,
};
enum : int { kSdlLeftX, kSdlLeftY, kSdlRightX, kSdlRightY, kSdlLeftTrigger, kSdlRightTrigger };

dock::PadStyle GlyphsFor(int sdl_type) {
  switch (sdl_type) {
    case kSdlPs3:
    case kSdlPs4:
    case kSdlPs5:
      return dock::PadStyle::kPlayStation;
    case kSdlSwitchPro:
    case kSdlJoyConLeft:
    case kSdlJoyConRight:
    case kSdlJoyConPair:
      return dock::PadStyle::kNintendo;
    default:
      return dock::PadStyle::kXbox;
  }
}

const char* GlyphsName(dock::PadStyle glyphs) {
  switch (glyphs) {
    case dock::PadStyle::kPlayStation: return "PlayStation";
    case dock::PadStyle::kNintendo: return "Nintendo";
    default: return "Xbox";
  }
}

constexpr int kStickActive = 12000;  // past XInput's suggested dead zones (7849 left, 8689 right)
constexpr int kTriggerActive = 60;

bool Active(const Pad& p) {
  const auto past = [](SHORT v) { return std::abs(int(v)) > kStickActive; };
  return p.buttons != 0 || past(p.lx) || past(p.ly) || past(p.rx) || past(p.ry) ||
         p.lt > kTriggerActive || p.rt > kTriggerActive;
}

// UI thread. The pad in use: the first one with anything held, else the first one.
Pad ReadSdlPad() {
  const SdlApi& sdl = Sdl();
  Pad best;
  if (!sdl.HasPads()) return best;
  int count = 0;
  u32* ids = sdl.get_gamepads(&count);
  if (!ids) return best;
  static constexpr std::pair<int, WORD> kButtons[] = {
      {kSdlSouth, XINPUT_GAMEPAD_A},
      {kSdlEast, XINPUT_GAMEPAD_B},
      {kSdlWest, XINPUT_GAMEPAD_X},
      {kSdlNorth, XINPUT_GAMEPAD_Y},
      {kSdlBack, XINPUT_GAMEPAD_BACK},
      {kSdlStart, XINPUT_GAMEPAD_START},
      {kSdlLeftStick, XINPUT_GAMEPAD_LEFT_THUMB},
      {kSdlRightStick, XINPUT_GAMEPAD_RIGHT_THUMB},
      {kSdlLeftShoulder, XINPUT_GAMEPAD_LEFT_SHOULDER},
      {kSdlRightShoulder, XINPUT_GAMEPAD_RIGHT_SHOULDER},
      {kSdlDpadUp, XINPUT_GAMEPAD_DPAD_UP},
      {kSdlDpadDown, XINPUT_GAMEPAD_DPAD_DOWN},
      {kSdlDpadLeft, XINPUT_GAMEPAD_DPAD_LEFT},
      {kSdlDpadRight, XINPUT_GAMEPAD_DPAD_RIGHT},
  };
  // SDL's sticks go -32768..32767 with down positive; XInput's have up positive.
  const auto up = [](i16 v) { return SHORT(std::clamp(-int(v), -32767, 32767)); };
  const auto trigger = [](i16 v) { return BYTE(std::clamp(int(v), 0, 32767) * 255 / 32767); };
  for (int i = 0; i < count; ++i) {
    void* gp = sdl.gamepad_from_id(ids[i]);
    if (!gp) continue;  // not opened (yet) by the SDK's driver
    Pad p;
    p.connected = true;
    for (const auto& [button, bit] : kButtons) {
      if (sdl.gamepad_button(gp, button)) p.buttons |= bit;
    }
    p.lx = SHORT(std::max(int(sdl.gamepad_axis(gp, kSdlLeftX)), -32767));
    p.ly = up(sdl.gamepad_axis(gp, kSdlLeftY));
    p.rx = SHORT(std::max(int(sdl.gamepad_axis(gp, kSdlRightX)), -32767));
    p.ry = up(sdl.gamepad_axis(gp, kSdlRightY));
    p.lt = trigger(sdl.gamepad_axis(gp, kSdlLeftTrigger));
    p.rt = trigger(sdl.gamepad_axis(gp, kSdlRightTrigger));
    p.glyphs = GlyphsFor(sdl.gamepad_type(gp));
    if (!best.connected || (Active(p) && !Active(best))) best = p;
  }
  sdl.free(ids);
  return best;
}

using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

XInputGetStateFn LoadXInput() {
  static XInputGetStateFn fn = [] {
    for (const wchar_t* dll : {L"xinput1_4.dll", L"xinput9_1_0.dll"}) {
      if (HMODULE m = LoadLibraryW(dll)) {
        return reinterpret_cast<XInputGetStateFn>(GetProcAddress(m, "XInputGetState"));
      }
    }
    return static_cast<XInputGetStateFn>(nullptr);
  }();
  return fn;
}

// The first connected XInput pad.
Pad ReadXInputPad() {
  Pad p;
  XInputGetStateFn get = LoadXInput();
  if (!get) return p;
  for (DWORD i = 0; i < 4; ++i) {
    XINPUT_STATE state = {};
    if (get(i, &state) == ERROR_SUCCESS) {
      const XINPUT_GAMEPAD& g = state.Gamepad;
      p.connected = true;
      p.buttons = g.wButtons;
      p.lx = g.sThumbLX;
      p.ly = g.sThumbLY;
      p.rx = g.sThumbRX;
      p.ry = g.sThumbRY;
      p.lt = g.bLeftTrigger;
      p.rt = g.bRightTrigger;
      break;
    }
  }
  return p;
}

// UI thread.
Pad ReadAnyPad() {
  Pad p = ReadSdlPad();
  return p.connected ? p : ReadXInputPad();
}

dock::PadState ToPadState(const Pad& p) {
  dock::PadState pad;
  pad.connected = p.connected;
  pad.buttons = p.buttons;  // XInput's bits, as dock::PadState uses
  pad.left_x = p.lx;
  pad.left_y = p.ly;
  return pad;
}

// --- What the player used last: the controller, or the keyboard and mouse ------------------------

// While the controller is in use the mouse cursor hides, and comes back when the mouse moves; the
// menu opens with the hints for what was used last, in that pad's button names (it switches by
// itself after that). The SDK still owns the cursor otherwise: one its pointer mode hides stays
// hidden.
std::atomic<bool> g_pad_last{false};
bool g_pad_noted = false;  // a pad was used since the start; UI thread
std::atomic<dock::PadStyle> g_pad_glyphs{dock::PadStyle::kXbox};
bool g_cursor_hidden = false;  // by us, not by the SDK; UI thread
rex::hid::IInputSystem* g_input = nullptr;

// A new press, or a stick or trigger pushed past its dead zone. Ignores the stick drift a resting
// pad reports.
bool PadUsed(const Pad& p) {
  static WORD last_buttons = 0;
  const bool pressed = (p.buttons & ~last_buttons) != 0;
  last_buttons = p.buttons;
  return pressed || Active(Pad{.connected = true, .lx = p.lx, .ly = p.ly, .rx = p.rx, .ry = p.ry,
                               .lt = p.lt, .rt = p.rt});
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

// UI thread: the controller was used. Hides the cursor (again, if the SDK showed it since).
void NotePad(dock::PadStyle glyphs) {
  g_pad_last = true;
  if (g_pad_glyphs.exchange(glyphs) != glyphs) {
    REXLOG_INFO("nhllegacy: controller in use: {} buttons", GlyphsName(glyphs));
  }
  // The game's own prompts follow the pad too (nhllegacy_prompts.cpp), and Dock UI's (the
  // settings sheet's hints), in its names, unless Button prompts names one style for both.
  SetPadPromptStyle(ToPromptStyle(glyphs));
  dock::SetPadStyle(ToPadStyle(CurrentPromptStyle()));
  const SdlApi& sdl = Sdl();
  if (sdl.HasCursor() && sdl.cursor_visible()) {
    sdl.hide_cursor();
    if (!g_cursor_hidden) REXLOG_INFO("nhllegacy: cursor hidden: controller in use");
    g_cursor_hidden = true;
  }
}

// UI thread: a key, or the mouse (`mouse`). The mouse brings back a cursor we hid, unless the
// SDK's pointer mode hides it now.
void NoteKeyboardMouse(bool mouse) {
  g_pad_last = false;
  // Keys play the game only as a controller (Keyboard as a controller): then its prompts are
  // Xbox's, as the keys stand in for an Xbox pad. The mouse and other keys (F1) leave them.
  if (!mouse) {
    if (rex::SettingBase* mnk = Find("hid.mnk_mode"); mnk && mnk->GetText() == "true") {
      SetPadPromptStyle(PromptStyle::kXbox);
    }
  }
  if (!mouse || !g_cursor_hidden) return;
  g_cursor_hidden = false;
  if (g_input && g_input->GetPointerModeToApply() != rex::PointerMode::kFree) return;
  if (const SdlApi& sdl = Sdl(); sdl.HasCursor()) {
    sdl.show_cursor();
    REXLOG_INFO("nhllegacy: cursor shown: the mouse moved");
  }
}

class InputWatch final : public rex::ui::IUIEventListener {
 public:
  void OnUIEvent(const rex::ui::UIEvent&) override {}
  void OnInputEvent(rex::InputEvent& event) override {
    using T = rex::InputEvent::Type;
    switch (event.type) {
      case T::kMotion: {
        // Hiding or showing the cursor makes Windows send a move to where it already is: only
        // a move that goes somewhere counts.
        const bool moved = std::abs(event.x - last_x_) + std::abs(event.y - last_y_) > 2.0f;
        last_x_ = event.x;
        last_y_ = event.y;
        if (moved) NoteKeyboardMouse(true);
        break;
      }
      case T::kButtonDown:
      case T::kWheel:
        NoteKeyboardMouse(true);
        break;
      case T::kKeyDown:
        NoteKeyboardMouse(false);
        break;
      default:
        break;
    }
  }

 private:
  float last_x_ = 0.0f, last_y_ = 0.0f;
};

InputWatch g_input_watch;
std::optional<rex::ScopeGuard> g_input_watch_guard;

// --- menu_script: pad presses for a test, handed to the sheet ------------------------------------

std::mutex g_script_mutex;
std::deque<dock::SheetInput> g_script_keys;

// --- Leaving ---------------------------------------------------------------------------------------

// The window goes at once, so the few seconds the title takes to stop aren't spent looking at a
// frozen picture.
void HideWindow(rex::ui::IUISystem& ui) {
  if (auto window = ui.GetNativeWindow();
      window && window->type == rex::NativeWindow::Type::kWin32 && window->window) {
    ShowWindow(static_cast<HWND>(window->window), SW_HIDE);
  }
}

// A change that waits for the next start (render resolution, refresh rate), applied now: the
// game closes as Exit does and the SDK starts it again with the same command line once it has
// stopped (rex::app::RequestRestart). Settings are already saved.
void RestartGame(rex::ui::IUISystem& ui) {
  REXLOG_INFO("nhllegacy: settings menu: restart to apply changes");
  HideWindow(ui);
  RestoreRefreshRate();
  rex::app::RequestRestart();
}

// --- The overlay -----------------------------------------------------------------------------------

// The menu closed with changes that wait for the next start: a toast, so it isn't forgotten.
void SayRestartPending() {
  const size_t n = rex::GetSettingsRegistry().GetRestartPending().size();
  if (n == 0) return;
  REXLOG_INFO("nhllegacy: settings menu: closed with {} change(s) waiting for a restart", n);
  dock::rex13::ShowNotice({.caption = "Restart to apply",
                           .text = std::format("{} change{} wait{} for the next start. F1 has "
                                               "Restart now.",
                                               n, n == 1 ? "" : "s", n == 1 ? "s" : "")});
}

class SettingsMenu final : public rex::ui::DialogBase {
 public:
  explicit SettingsMenu(rex::ui::IUISystem& ui)
      : ui_(ui),
        sheet_({.restore_defaults = [&ui] { return RestoreDefaults(ui); },
                .on_close = [] { SayRestartPending(); },
                .restart = [&ui] { RestartGame(ui); }}) {}

  bool Draw(ImGuiIO& io) override {
    if (!opened_) {
      std::vector<dock::SettingRow> rows = SheetRows(ui_);  // rebuilt each time: displays change
      AddKeyRows(rows);
      rows.push_back(AchievementsRow());
      rows.push_back(ExitRow());
      sheet_.SetRows(std::move(rows));
      sheet_.Open();
      sheet_.SetPadHints(g_pad_last);
      exit_armed_ = {};
      opened_ = true;
      hiding_ = false;
    }
    // Frosted glass: with an SDK that has the overlay backdrop blur (Dock UI's SDK patch, ported
    // to this SDK), the sheet lays a blurred copy of the game under itself. Drawing with it is
    // what asks the SDK for it, so it costs nothing while the menu is closed.
#if defined(REX_UI_HAS_BACKDROP_BLUR)
    dock::SetBackdrop(static_cast<ImTextureID>(rex::ui::kOverlayBackdropTexture),
                      ui_.IsOverlayBackdropAvailable());
#endif
    {
      std::lock_guard lock(g_script_mutex);
      while (!g_script_keys.empty()) {
        sheet_.Send(g_script_keys.front());
        g_script_keys.pop_front();
      }
    }
    if (!(io.BackendFlags & ImGuiBackendFlags_HasGamepad)) sheet_.SetPad(ToPadState(ReadAnyPad()));
    // The menu holds the mouse while it shows, so the listener below doesn't see it move.
    if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) NoteKeyboardMouse(true);
    // The sheet has closed and faded: hide the overlay (once).
    if (!hiding_ && !sheet_.Draw(io)) {
      hiding_ = true;
      ui_.PostTask([&ui = ui_] { ui.ShowOverlay(kOverlayName, false); });
    }
    return true;
  }

  bool WantsExclusiveInput() const override { return true; }

  void OnShow() override { opened_ = false; }

 private:
  // Exit game: its own tab, last. The first press asks, a second within 5 s closes the game the
  // way closing the window does (the title stops, the display's refresh rate goes back, settings
  // are already saved). The window hides at once, so the few seconds the title takes to stop
  // aren't spent looking at a frozen picture.
  dock::SettingRow ExitRow() {
    dock::SettingRow r;
    r.section = "Exit";
    r.label = "Exit game";
    r.help = "Closes the game and goes back to the desktop. Progress the game hasn't saved is "
             "lost, as on the console.";
    r.button = "Exit";
    r.press = [this] {
      const auto now = std::chrono::steady_clock::now();
      if (exit_armed_ == std::chrono::steady_clock::time_point{} ||
          now - exit_armed_ > std::chrono::seconds(5)) {
        exit_armed_ = now;
        sheet_.SetStatus("Press Exit again to close the game.");
        return;
      }
      REXLOG_INFO("nhllegacy: settings menu: exit game");
      HideWindow(ui_);
      RestoreRefreshRate();
      rex::app::RequestShutdown(0);
    };
    return r;
  }

  // The Keys tab, after Controls.
  void AddKeyRows(std::vector<dock::SettingRow>& rows) {
    if (!g_input) return;
    std::vector<dock::SettingRow> keys = dock::rex13::KeyRows(*g_input, KeyOptions());
    auto at = rows.end();
    for (auto it = rows.begin(); it != rows.end(); ++it) {
      if (it->section == "Controls") at = it + 1;
    }
    rows.insert(at, std::make_move_iterator(keys.begin()), std::make_move_iterator(keys.end()));
  }

  // Achievements: the panel (F7), from the menu. The menu closes first.
  dock::SettingRow AchievementsRow() {
    dock::SettingRow r;
    r.section = "Achievements";
    r.label = "Achievements";
    r.help = "The game's achievements: the ones you have, and what the others ask. Also on F7.";
    r.button = "Open";
    r.press = [this] {
      REXLOG_INFO("nhllegacy: settings menu: achievements");
      sheet_.Close();
      dock::rex13::ShowAchievements(true, g_pad_last);
    };
    return r;
  }

  std::chrono::steady_clock::time_point exit_armed_{};
  rex::ui::IUISystem& ui_;
  dock::SettingsSheet sheet_;
  bool opened_ = false;
  bool hiding_ = false;
};

std::unique_ptr<rex::ui::IDialog> CreateMenu(rex::ui::IUISystem& ui) {
  return std::make_unique<SettingsMenu>(ui);
}

// The pads are polled on the UI thread (SDL's calls belong there) 20 times a second, posted from
// this thread: Back and Start held together for a second open the menu (the sheet closes on the
// same chord, pressed again), and any use of the controller hides the cursor.
std::atomic<bool> g_stop{false};
std::atomic<bool> g_poll_posted{false};
std::thread g_chord_thread;

// UI thread. A toast when a controller is plugged in or goes, by name (SDL's list; XInput's slots
// without SDL). The ones there at launch are only logged.
void WatchPadList() {
  static bool first = true;
  static std::vector<std::pair<u32, std::string>> known;
  std::vector<std::pair<u32, std::string>> now;
  const SdlApi& sdl = Sdl();
  if (sdl.HasPads()) {
    int count = 0;
    if (u32* ids = sdl.get_gamepads(&count)) {
      for (int i = 0; i < count; ++i) {
        const char* name = sdl.gamepad_name_for_id ? sdl.gamepad_name_for_id(ids[i]) : nullptr;
        now.emplace_back(ids[i], name && *name ? name : "Controller");
      }
      sdl.free(ids);
    }
  } else if (XInputGetStateFn get = LoadXInput()) {
    for (DWORD i = 0; i < 4; ++i) {
      XINPUT_STATE state = {};
      if (get(i, &state) == ERROR_SUCCESS) now.emplace_back(i, "Xbox controller");
    }
  }
  const auto has = [](const auto& list, u32 id) {
    return std::ranges::any_of(list, [id](const auto& p) { return p.first == id; });
  };
  for (const auto& [id, name] : now) {
    if (has(known, id)) continue;
    REXLOG_INFO("nhllegacy: controller connected: {}", name);
    if (!first) dock::rex13::ShowNotice({.caption = "Controller connected", .text = name});
  }
  for (const auto& [id, name] : known) {
    if (has(now, id)) continue;
    REXLOG_INFO("nhllegacy: controller disconnected: {}", name);
    dock::rex13::ShowNotice({.caption = "Controller disconnected", .text = name});
  }
  known = std::move(now);
  first = false;
}

// UI thread.
void PollPads() {
  using clock = std::chrono::steady_clock;
  static clock::time_point held_since{};
  static bool fired = false;
  g_poll_posted = false;
  if (!g_ui) return;
  static int list_ticks = 0;
  if (list_ticks++ % 10 == 0) WatchPadList();  // twice a second
  const Pad pad = ReadAnyPad();
  static int seen = -1;  // the pad kind last logged, or 0 for none
  if (const int now = pad.connected ? 1 + int(pad.glyphs) : 0; now != seen) {
    seen = now;
    if (pad.connected) {
      REXLOG_INFO("nhllegacy: menu reads a controller with {} buttons", GlyphsName(pad.glyphs));
    } else {
      REXLOG_INFO("nhllegacy: menu sees no controller");
    }
  }
  if (pad.connected && PadUsed(pad)) {
    NotePad(pad.glyphs);
    g_pad_noted = true;
  } else if (pad.connected && !g_pad_noted) {
    // Nothing pressed yet: the game's prompts start as the pad that's there.
    SetPadPromptStyle(ToPromptStyle(pad.glyphs));
  }
  const bool both = pad.connected && (pad.buttons & XINPUT_GAMEPAD_BACK) &&
                    (pad.buttons & XINPUT_GAMEPAD_START);
  if (!both) {
    held_since = {};
    fired = false;
    return;
  }
  if (held_since == clock::time_point{}) held_since = clock::now();
  if (!fired && clock::now() - held_since > std::chrono::seconds(1)) {
    fired = true;
    g_ui->ShowOverlay(kOverlayName, true);
  }
}

void WatchChord() {
  while (!g_stop) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    // One poll waiting at a time: a busy UI thread doesn't collect a queue of them.
    if (g_ui && !g_poll_posted.exchange(true)) g_ui->PostTask(PollPads);
  }
}

void RunScript(std::string script) {
  std::stringstream steps(script);
  std::string step;
  while (!g_stop && std::getline(steps, step, ';')) {
    step.erase(0, step.find_first_not_of(' '));
    step.erase(step.find_last_not_of(' ') + 1);
    REXLOG_INFO("nhllegacy: menu_script: {}", step);
    if (step.rfind("wait ", 0) == 0) {
      const double seconds = std::atof(step.c_str() + 5);
      const auto until = std::chrono::steady_clock::now() +
                         std::chrono::milliseconds(static_cast<int>(seconds * 1000));
      while (!g_stop && std::chrono::steady_clock::now() < until) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
    } else if (step == "pad" || step == "pad ps" || step == "pad switch") {
      // As if the controller (an Xbox pad, a DualSense, a Switch Pro) was used: hides the cursor,
      // and the menu opens with that pad's hints.
      const dock::PadStyle glyphs = step == "pad ps"       ? dock::PadStyle::kPlayStation
                                     : step == "pad switch" ? dock::PadStyle::kNintendo
                                                            : dock::PadStyle::kXbox;
      g_ui->PostTask([glyphs] { NotePad(glyphs); });
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
    } else if (step.rfind("notice ", 0) == 0) {
      // A toast, to see one in a winshot: 'notice <caption>|<text>'.
      const std::string text = step.substr(7);
      const size_t bar = text.find('|');
      dock::rex13::ShowNotice({.caption = text.substr(0, bar),
                               .text = bar == std::string::npos ? "" : text.substr(bar + 1)});
    } else if (step == "open") {
      g_ui->PostTask([] { g_ui->ShowOverlay(kOverlayName, true); });
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
    } else if (step == "close") {
      // As the menu's own close (B, Esc, F1): the sheet closes and fades, then the overlay hides.
      // Hiding the overlay directly left the sheet drawn (2026-12-18).
      {
        std::lock_guard lock(g_script_mutex);
        g_script_keys.push_back(dock::SheetInput::kClose);
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
    } else {
      using I = dock::SheetInput;
      static const std::pair<const char*, I> kKeys[] = {
          {"up", I::kUp},         {"down", I::kDown},       {"left", I::kLeft},
          {"right", I::kRight},   {"a", I::kAccept},        {"b", I::kClose},
          {"y", I::kDefaults},    {"lb", I::kPrevSection},  {"rb", I::kNextSection},
          {"x", I::kRestart}};
      for (const auto& [name, key] : kKeys) {
        if (step == name) {
          std::lock_guard lock(g_script_mutex);
          g_script_keys.push_back(key);
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
  }
}

std::thread g_script_thread;

}  // namespace

// Exit Game in the game's own main menu (nhllegacy_exitmenu.cpp): called on a guest thread once
// the player confirmed. Quits as the Exit tab does, on the UI thread.
void ExitGameFromGame() {
  REXLOG_INFO("nhllegacy: exit game from the game's menu");
  if (!g_ui) {
    rex::app::RequestShutdown(0);
    return;
  }
  g_ui->PostTask([] {
    if (g_ui) HideWindow(*g_ui);
    RestoreRefreshRate();
    rex::app::RequestShutdown(0);
  });
}

std::string SaveSettingsFile() { return Save(); }

void InstallSettingsMenu(rex::ui::IUISystem& ui, rex::hid::IInputSystem& input) {
  g_ui = &ui;
  g_input = &input;
  g_input_watch_guard.emplace(ui.AddEventListener(g_input_watch));
  // Dock UI's theme and fonts are set by dock::rex13::App (main.cpp).
  // The SDK's list of every setting (F4) is for developers now: unbound unless the config file or
  // the command line binds it. Its rows (the keyboard's keys) are in this menu's Keys tab.
  if (rex::SettingBase* f4 = Find("ui.bind.settings"); f4 && f4->GetLayer() <= rex::SettingLayer::kTitle) {
    (void)f4->SetText(rex::SettingLayer::kTitle, "");
  }
  const rex::ui::OverlayConfig config[] = {
      {kOverlayName, rex::KeyChord{rex::VirtualKey::kF1, rex::KeyModifiers::kNone}, &CreateMenu}};
  if (auto result = ui.AddOverlays(config); !result) {
    REXLOG_WARN("nhllegacy: settings menu not added: {}", result.error().message);
    return;
  }
  g_stop = false;
  g_chord_thread = std::thread(WatchChord);
  if (const std::string script = GetSettings().menu_script.Get(); !script.empty()) {
    g_script_thread = std::thread(RunScript, script);
  }
  REXLOG_INFO("nhllegacy: settings menu: F1, or hold Back and Start on a controller for 1 s");
}

void UninstallSettingsMenu() {
  g_stop = true;
  if (g_chord_thread.joinable()) g_chord_thread.join();
  if (g_script_thread.joinable()) g_script_thread.join();
  g_input_watch_guard.reset();
  g_ui = nullptr;
  g_input = nullptr;
}

}  // namespace nhllegacy
