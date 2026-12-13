// nhllegacy - the game's PC settings menu (F1, or hold Back and Start on a controller for 1 s).
//
// The SDK's settings overlay (F4) lists every setting the SDK has, a few hundred, by their
// internal names. This menu is the short list a player needs, in plain words, grouped as
// Display, Graphics, Performance, Audio, Controls and Diagnostics. Each row picks one of a few
// values; a value can set more than one setting (window mode sets ui.fullscreen and
// ui.fullscreen_exclusive). Changes apply at once where the SDK allows, are marked when they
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

#include <dock/dock_settings.h>
#include <dock/dock_ui.h>

#include "nhllegacy_settings.h"

#pragma comment(lib, "shell32.lib")

namespace nhllegacy {

void RestoreRefreshRate();  // nhllegacy_display.cpp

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
    // The display's own size first (the SDK's 0 x 0, its default), then the common 16:9 sizes
    // that fit on the largest display, and the size in the config file if it is none of these,
    // so the row always shows a real value and a change can always be put back.
    const auto [max_w, max_h] = LargestDisplay();
    std::vector<Choice> sizes = {
        {"The display's size", {{"ui.window_width", "0"}, {"ui.window_height", "0"}}}};
    for (auto [w, h] : {std::pair{1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440},
                        {3840, 2160}}) {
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
  rows.push_back({s, "Picture shape",
                  "Keep 16:9 adds black bars on wider or taller displays, so nothing is "
                  "stretched. Fill stretches the picture to the whole screen.",
                  {{"Keep 16:9", {{"gpu.xenos.present_letterbox", "true"}}},
                   {"Fill the screen", {{"gpu.xenos.present_letterbox", "false"}}}}});
  rows.push_back({s, "Refresh rate (fullscreen)",
                  "The game makes 60 or 30 frames a second. Automatic switches a 144 or 165 Hz "
                  "display to 120 Hz while the game runs, so every frame shows for the same "
                  "time, unless G-Sync or FreeSync already does that. Leave as is keeps your "
                  "display's rate.",
                  {{"Automatic", {{"nhllegacy.refresh_rate", "auto"}}},
                   {"Leave as is", {{"nhllegacy.refresh_rate", "off"}}},
                   {"120 Hz", {{"nhllegacy.refresh_rate", "120"}}},
                   {"60 Hz", {{"nhllegacy.refresh_rate", "60"}}}},
                  true});
  rows.push_back({s, "Frame rate",
                  "The game plays at 60 frames a second but drops to 30 in menus, replays and "
                  "cutscenes, as on the console. 60 everywhere keeps those at 60 too; they play "
                  "at the same speed, only smoother. A scene too heavy to keep 60 goes back to a "
                  "steady 30 until it ends, unless 60 always is chosen.",
                  {{"60 everywhere",
                    {{"nhllegacy.force_60fps", "true"}, {"nhllegacy.force_60fps_fallback", "true"}}},
                   {"60 always (even if uneven)",
                    {{"nhllegacy.force_60fps", "true"}, {"nhllegacy.force_60fps_fallback", "false"}}},
                   {"Game's choice (30 in cutscenes)", {{"nhllegacy.force_60fps", "false"}}}}});
  rows.push_back({s, "Movie smoothing",
                  "The full-screen movies (the logos at start-up, the intro before a match) are "
                  "made at 30 frames a second. Smoothing adds a frame between each two, built "
                  "from the motion between them, so they play at 60 like the rest of the game. "
                  "Needs Frame rate at 60 everywhere.",
                  {{"On (60)", {{"nhllegacy.movie_interpolation", "true"}}},
                   {"Off (30, as made)", {{"nhllegacy.movie_interpolation", "false"}}}}});
  rows.push_back({s, "Show frame rate",
                  "The frame rate and a frame-time graph in the corner (also F3).",
                  {}, false, false, "Show / hide",
                  [&ui] { ui.ToggleOverlay("debug"); }});

  s = "Graphics";
  rows.push_back({s, "Render resolution",
                  "The game draws at 1280x720, as on the console. Higher draws more pixels for a "
                  "sharper picture and costs more of the graphics card: 1440p suits an RTX "
                  "3070 or 4070 class card, 2160p an RTX 4080 class one.",
                  {{"720p (console)",
                    {{"gpu.resolution_scale_x", "1"}, {"gpu.resolution_scale_y", "1"}}},
                   {"1440p (2x)", {{"gpu.resolution_scale_x", "2"}, {"gpu.resolution_scale_y", "2"}}},
                   {"2160p (3x)", {{"gpu.resolution_scale_x", "3"}, {"gpu.resolution_scale_y", "3"}}}}});
  rows.push_back({s, "Anti-aliasing",
                  "Smooths jagged edges after the game draws. FXAA costs very little.",
                  {{"Off", {{"gpu.xenos.swap_post_effect", "none"}}},
                   {"FXAA", {{"gpu.xenos.swap_post_effect", "fxaa"}}},
                   {"FXAA (strong)", {{"gpu.xenos.swap_post_effect", "fxaa_extreme"}}}}});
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
                  {On("nhllegacy.gpu_wait_sleep"), Off("nhllegacy.gpu_wait_sleep")}});

  s = "Audio";
  rows.push_back({s, "Volume", "The game's overall volume.",
                  Percent("apu.gain", {0, 10, 25, 50, 75, 100, 125, 150, 200}, 0.01)});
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
  rows.push_back({s, "Controller in the background",
                  "Keep the controller working while another window is in front.",
                  {Off("hid.sdl.background_events"), On("hid.sdl.background_events")}});
  rows.push_back({s, "Keyboard as a controller",
                  "Play with the keyboard: WASD is the left stick, arrows the right stick, Space "
                  "is A, Enter is Start. Keys can be changed in the full settings (F4), under hid.",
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

// Every setting the rows touch, back to its default (those the command line holds stay).
std::string RestoreDefaults(rex::ui::IUISystem& ui) {
  std::set<std::string> names;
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

// The SDK hides pads from the game while a menu shows, and gives ImGui none, so the menu reads
// the first XInput pad itself and hands it to the sheet.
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

dock::PadState ReadPad() {
  dock::PadState pad;
  XInputGetStateFn get = LoadXInput();
  if (!get) return pad;
  for (DWORD i = 0; i < 4; ++i) {
    XINPUT_STATE state = {};
    if (get(i, &state) == ERROR_SUCCESS) {
      pad.connected = true;
      pad.buttons = state.Gamepad.wButtons;  // XInput's bits, as dock::PadState uses
      pad.left_x = state.Gamepad.sThumbLX;
      pad.left_y = state.Gamepad.sThumbLY;
      break;
    }
  }
  return pad;
}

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

class SettingsMenu final : public rex::ui::DialogBase {
 public:
  explicit SettingsMenu(rex::ui::IUISystem& ui)
      : ui_(ui),
        sheet_({.restore_defaults = [&ui] { return RestoreDefaults(ui); },
                .restart = [&ui] { RestartGame(ui); },
                .key_hints = {{"F4", "Every setting"}}}) {}

  bool Draw(ImGuiIO& io) override {
    if (!opened_) {
      std::vector<dock::SettingRow> rows = SheetRows(ui_);  // rebuilt each time: displays change
      rows.push_back(ExitRow());
      sheet_.SetRows(std::move(rows));
      sheet_.Open();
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
    if (!(io.BackendFlags & ImGuiBackendFlags_HasGamepad)) sheet_.SetPad(ReadPad());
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

  std::chrono::steady_clock::time_point exit_armed_{};
  rex::ui::IUISystem& ui_;
  dock::SettingsSheet sheet_;
  bool opened_ = false;
  bool hiding_ = false;
};

rex::ui::IUISystem* g_ui = nullptr;

std::unique_ptr<rex::ui::IDialog> CreateMenu(rex::ui::IUISystem& ui) {
  return std::make_unique<SettingsMenu>(ui);
}

// Back and Start held together for a second opens the menu. (The sheet closes on the same
// chord, pressed again.)
//
// The pads are read through XInput, as the sheet reads them, not through the SDK: the SDK's
// GetState can wait on the UI thread (the SDL driver pumps its events there) while it holds the
// input lock. Called from this thread, that deadlocked on exit, the UI thread joining this thread
// with its loop already over; called from the UI thread, it deadlocked against a game thread
// holding the lock.
std::atomic<bool> g_stop{false};
std::thread g_chord_thread;

void WatchChord() {
  using clock = std::chrono::steady_clock;
  clock::time_point held_since{};
  bool fired = false;
  while (!g_stop) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    const dock::PadState pad = ReadPad();
    const bool both = pad.connected && (pad.buttons & dock::PadState::kBack) &&
                      (pad.buttons & dock::PadState::kStart);
    if (!both) {
      held_since = {};
      fired = false;
      continue;
    }
    if (held_since == clock::time_point{}) held_since = clock::now();
    if (!fired && clock::now() - held_since > std::chrono::seconds(1) && g_ui) {
      fired = true;
      g_ui->PostTask([] {
        if (g_ui) g_ui->ShowOverlay(kOverlayName, true);
      });
    }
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
    } else if (step == "open" || step == "close") {
      const bool show = step == "open";
      g_ui->PostTask([show] { g_ui->ShowOverlay(kOverlayName, show); });
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
    } else {
      using I = dock::SheetInput;
      static const std::pair<const char*, I> kKeys[] = {
          {"up", I::kUp},         {"down", I::kDown},       {"left", I::kLeft},
          {"right", I::kRight},   {"a", I::kAccept},        {"b", I::kClose},
          {"y", I::kDefaults},    {"lb", I::kPrevSection},  {"rb", I::kNextSection}};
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

void InstallSettingsMenu(rex::ui::IUISystem& ui, [[maybe_unused]] rex::hid::IInputSystem& input) {
  g_ui = &ui;
  // Dock UI: the shared liquid-glass look (thirdparty/dock-ui). Its fonts go into the SDK's atlas
  // on the UI thread; they reach the renderer with the next frame.
  dock::SetTheme({.product = "NHL Legacy", .accent = ImVec4(1.0f, 0.34f, 0.36f, 1.0f)});
  ui.PostTask([&ui] { dock::AddFonts(&ui.GetFonts()); });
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
  g_ui = nullptr;
}

}  // namespace nhllegacy
