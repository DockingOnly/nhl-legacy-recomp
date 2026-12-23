// nhllegacy - ReXGlue Recompiled Project

#include <chrono>
#include <condition_variable>
#include <format>
#include <string_view>
#include <mutex>
#include <thread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <rex/apu/audio_system.h>
#include <rex/app/title_app.h>
#include <rex/hid/input_system.h>
#include <rex/kernel/heap.h>
#include <rex/kernel/title_runtime.h>
#include <rex/ui/ui_system.h>
#include <rex/logging/log_category.h>
#include <rex/platform/process.h>

#include <dock/rex13/dock_app.h>

#include "generated/default/nhllegacy_init.h"
#include "nhllegacy_autoplay.h"
#include "nhllegacy_crash.h"
#include "nhllegacy_hut.h"
#include "nhllegacy_settings.h"

namespace nhllegacy {
void StartSampler();  // nhllegacy_sampler.cpp, --nhllegacy.sample_seconds
void StartFrameTime();  // nhllegacy_frametime.cpp, --nhllegacy.frame_log
void StopFrameTime();
void ApplyRefreshRate();  // nhllegacy_display.cpp, --nhllegacy.refresh_rate
void RestoreRefreshRate();
void StartVblankLock(void* window);  // nhllegacy_vblank.cpp, --nhllegacy.vblank_lock
void SetAspectWindow(void* window);  // nhllegacy_aspect.cpp, --nhllegacy.widescreen
void InstallHudSqueeze();
void StopVblankLock();
void SetMovieHeap(rex::kernel::ISystemHeap* heap);  // nhllegacy_vp6.cpp, 60 fps movies
void InstallSettingsMenu(rex::ui::IUISystem& ui, rex::hid::IInputSystem& input);  // nhllegacy_menu.cpp
void UninstallSettingsMenu();
void ShowSplash(rex::ui::IUISystem& ui);  // nhllegacy_bootart.cpp, --nhllegacy.boot_art
void InstallPerformanceOverlay(rex::ui::IUISystem& ui);  // nhllegacy_perf.cpp, F9
void UninstallPerformanceOverlay();
void InstallShaderFixes();  // nhllegacy_shaderfix.cpp, --nhllegacy.star_fill_fix
void InstallPromptTextures();  // nhllegacy_prompts.cpp: the stick labels (SDK patch 0022)
void InstallScreenshotKey(rex::ui::IUISystem& ui);  // nhllegacy_screenshot.cpp, F12
void InstallMods();  // nhllegacy_mods.cpp: mods\ (SDK patch 0029)
void UninstallScreenshotKey();
void RunPendingImport();  // nhllegacy_saveimport_menu.cpp: saves picked in F1 > Saves
void StopSaveImport();
// nhllegacy_shaders.cpp: the shader cache's shaders from the disc, before the GPU opens it.
void BuildShaderCache(rex::kernel::TitleRuntime& title, u32 image_base, u32 image_data_end);
void StartBootArtBuild(rex::kernel::TitleRuntime& title);  // nhllegacy_artbuild.cpp
}

// Developer: NHLLEGACY_PIX_CAPTURER names PIX's WinPixGpuCapturer.dll, loaded here before anything
// makes a D3D12 device, so the autoplay route's pixcapture step can take GPU captures.
static const bool g_pix_capturer = [] {
  wchar_t path[MAX_PATH];
  const DWORD n = GetEnvironmentVariableW(L"NHLLEGACY_PIX_CAPTURER", path, MAX_PATH);
  return n > 0 && n < MAX_PATH && LoadLibraryW(path) != nullptr;
}();

// Dock UI (thirdparty/dock-ui) gives the game its PC side: the theme (the launcher's accent when it
// saved one) and fonts, toasts, the achievements panel (F7) and unlock toasts. The settings menu
// (F1) and the performance overlay (F9) are the game's own, on Dock UI's pieces.
class NhllegacyApp : public dock::rex13::App {
 public:
  NhllegacyApp()
      : App("nhllegacy", kPPCImageConfig,
            {.product = "NHL Legacy", .accent = ImVec4(1.0f, 0.34f, 0.36f, 1.0f)},
            {// Not on the black window before the game's first frame.
             .ready = [] { return nhllegacy::GuestHasSwapped(); },
             // Kept out of autoplay runs, so their shots show the game alone.
             .toasts_enabled =
                 [] {
                   return !nhllegacy::AutoplayRunning() ||
                          nhllegacy::GetSettings().test_toasts.Get();
                 },
             .achievements_options = {.log_name = "nhllegacy"}}) {}

 protected:
  // Before the config file, environment and command line apply: registers --nhllegacy.* and sets
  // the defaults the game needs, so it runs with no flags.
  rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    if (auto result = App::OnConfigure(settings); !result) {
      return result;
    }
    return nhllegacy::ConfigureSettings(settings);
  }

  rex::Result<void> OnInit() override {
    nhllegacy::LogStartup();
    // From here a crash leaves a dump beside the log, then a box that says where both are. The
    // log is open (it names the folder) and the settings are read. The game's box replaces the
    // SDK's, which only says the log has the details.
    {
      rex::ui::IUISystem* ui = FindUI();
      const bool box = nhllegacy::GetSettings().crash_box.Get() &&
                       !nhllegacy::AutoplayRunning() && ui && !ui->IsHeadless();
      if (nhllegacy::InstallCrashHandler(log_root.Get(), GetName(), box)) {
        rex::platform::CrashReporterOptions sdk = GetCrashOptions();
        sdk.show_dialog = false;
        (void)rex::platform::InstallCrashReporter(sdk);
      }
    }
    // The settings are read now: the panel's test steps.
    dock_options().achievements_options.script = nhllegacy::GetSettings().achievements_script.Get();
    if (auto result = App::OnInit(); !result) {
      return result;
    }
    // Before the title runs and reads its saves; after Dock UI's toasts exist, for the result.
    nhllegacy::RunPendingImport();
    // Before the title opens its first file.
    nhllegacy::InstallMods();
    if (rex::ui::IUISystem* ui = FindUI(); ui && !ui->IsHeadless()) {
      nhllegacy::ShowSplash(*ui);
      nhllegacy::InstallSettingsMenu(*ui, GetInput());
      nhllegacy::InstallPerformanceOverlay(*ui);
      nhllegacy::InstallScreenshotKey(*ui);
    }
    return rex::Ok();
  }

  // The SDK's crash reporter, until OnInit hands the box to the game's crash handler
  // (nhllegacy_crash.cpp): its box never shows in autoplay runs or with crash_box off.
  rex::platform::CrashReporterOptions GetCrashOptions() override {
    rex::platform::CrashReporterOptions options = App::GetCrashOptions();
    options.show_dialog = options.show_dialog && nhllegacy::GetSettings().crash_box.Get() &&
                          !nhllegacy::AutoplayRunning();
    return options;
  }

  // A launch that found no game files says where to put them.
  void ReportError(std::string_view message) override {
    if (message.find("game_data_root") != std::string_view::npos) {
      App::ReportError(std::format("{}\n\n{}", message, nhllegacy::GameFilesHelp()));
      return;
    }
    App::ReportError(message);
  }

  // The "autoplay" input driver, selected with --hid.drivers=autoplay.
  void OnRegisterModules(std::vector<rex::IModule*>& modules) override {
    App::OnRegisterModules(modules);
    modules.push_back(&nhllegacy::GetAutoplayModule());
  }

  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    if (auto result = App::OnTitleLaunch(title); !result) {
      return result;
    }
    // The disc is mounted and the image loaded; the GPU reads its shader cache in title.Launch,
    // after this.
    nhllegacy::BuildShaderCache(title, static_cast<u32>(kPPCImageConfig.image_base),
                                static_cast<u32>(kPPCImageConfig.code_base));
    // The boot art that holds the game's pixels, from the disc, when it's missing: on a thread
    // of its own; the boot-art folder's first read waits for it.
    nhllegacy::StartBootArtBuild(title);
    // HUT's server listens before the game's first instruction: the first connect comes half a
    // second in.
    nhllegacy::StartHutServer();
    nhllegacy::InstallShaderFixes();
    nhllegacy::InstallHudSqueeze();
    nhllegacy::InstallPromptTextures();
    nhllegacy::ApplyRefreshRate();
    nhllegacy::SetMovieHeap(&title.GetGuestHeap());
    {
      void* window = nullptr;
      if (rex::ui::IUISystem* ui = FindUI(); ui && !ui->IsHeadless()) {
        if (auto native = ui->GetNativeWindow();
            native && native->type == rex::NativeWindow::Type::kWin32) {
          window = native->window;
        }
      }
      nhllegacy::SetAspectWindow(window);
      nhllegacy::StartVblankLock(window);
    }
    nhllegacy::StartAutoplay();
    if (nhllegacy::GetSettings().audio_log.Get()) StartAudioLog();
    nhllegacy::StartSampler();
    nhllegacy::StartFrameTime();
    nhllegacy::StartTestCrash(FindUI());
    // Windows favours the program in front: with every core busy and another window in front, the
    // game fell from 120 fps to 45-60 at normal priority.
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
    return rex::Ok();
  }

  // The route reads guest memory, so it stops before App::OnStop (TitleApp's) frees it.
  void OnStop() override {
    StopAudioLog();
    nhllegacy::StopVblankLock();
    nhllegacy::SetMovieHeap(nullptr);
    nhllegacy::StopFrameTime();
    nhllegacy::StopAutoplay();
    App::OnStop();
    // The guest threads are stopped, so nothing connects any more.
    nhllegacy::StopHutServer();
  }

  // The game's overlays go first, then Dock UI's panel and toasts (App::OnShutdown), before the
  // SDK's drawers.
  void OnShutdown() override {
    nhllegacy::UninstallScreenshotKey();
    nhllegacy::UninstallPerformanceOverlay();
    nhllegacy::UninstallSettingsMenu();
    nhllegacy::StopSaveImport();
    App::OnShutdown();
    nhllegacy::RestoreRefreshRate();
  }

 private:
  // --nhllegacy.audio_log: the mix's stats, every 5 s while the sound runs dry, else every 30 s.
  // An underrun is a period in which an open stream had no frame queued, so the mix played
  // silence for it (a gap or a click).
  void StartAudioLog() {
    audio_log_stop_ = false;
    audio_log_ = std::thread([this] {
      rex::apu::IAudioSystem& audio = GetAudio();
      u64 last_underruns = audio.GetStats().underruns;
      int quiet = 0;
      std::unique_lock lock(audio_log_mutex_);
      while (!audio_log_wake_.wait_for(lock, std::chrono::seconds(5),
                                       [this] { return audio_log_stop_; })) {
        const rex::apu::AudioStats stats = audio.GetStats();
        if (stats.underruns == last_underruns && ++quiet < 6) continue;
        quiet = 0;
        REXLOG_INFO("nhllegacy: audio: {} streams, {} frames queued, {} underruns in 5 s ({} "
                    "in all), latency {:.1f} ms",
                    stats.open_streams, stats.queued_frames, stats.underruns - last_underruns,
                    stats.underruns, stats.latency_us / 1000.0);
        last_underruns = stats.underruns;
      }
    });
  }

  void StopAudioLog() {
    if (!audio_log_.joinable()) return;
    {
      std::lock_guard lock(audio_log_mutex_);
      audio_log_stop_ = true;
    }
    audio_log_wake_.notify_all();
    audio_log_.join();
  }

  std::thread audio_log_;
  std::mutex audio_log_mutex_;
  std::condition_variable audio_log_wake_;
  bool audio_log_stop_ = false;
};

REX_TITLE_APP(NhllegacyApp)
