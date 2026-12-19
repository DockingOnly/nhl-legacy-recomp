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

#include "generated/default/nhllegacy_init.h"
#include "nhllegacy_autoplay.h"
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
}

// Developer: NHLLEGACY_PIX_CAPTURER names PIX's WinPixGpuCapturer.dll, loaded here before anything
// makes a D3D12 device, so the autoplay route's pixcapture step can take GPU captures.
static const bool g_pix_capturer = [] {
  wchar_t path[MAX_PATH];
  const DWORD n = GetEnvironmentVariableW(L"NHLLEGACY_PIX_CAPTURER", path, MAX_PATH);
  return n > 0 && n < MAX_PATH && LoadLibraryW(path) != nullptr;
}();

class NhllegacyApp : public rex::app::TitleApp {
 public:
  NhllegacyApp() : TitleApp("nhllegacy", kPPCImageConfig) {}

 protected:
  // Before the config file, environment and command line apply: registers --nhllegacy.* and sets
  // the defaults the game needs, so it runs with no flags.
  rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    if (auto result = TitleApp::OnConfigure(settings); !result) {
      return result;
    }
    return nhllegacy::ConfigureSettings(settings);
  }

  rex::Result<void> OnInit() override {
    nhllegacy::LogStartup();
    if (auto result = TitleApp::OnInit(); !result) {
      return result;
    }
    if (rex::ui::IUISystem* ui = FindUI(); ui && !ui->IsHeadless()) {
      nhllegacy::ShowSplash(*ui);
      nhllegacy::InstallSettingsMenu(*ui, GetInput());
      nhllegacy::InstallPerformanceOverlay(*ui);
    }
    return rex::Ok();
  }

  // A launch that found no game files says where to put them.
  void ReportError(std::string_view message) override {
    if (message.find("game_data_root") != std::string_view::npos) {
      TitleApp::ReportError(std::format("{}\n\n{}", message, nhllegacy::GameFilesHelp()));
      return;
    }
    TitleApp::ReportError(message);
  }

  // The "autoplay" input driver, selected with --hid.drivers=autoplay.
  void OnRegisterModules(std::vector<rex::IModule*>& modules) override {
    TitleApp::OnRegisterModules(modules);
    modules.push_back(&nhllegacy::GetAutoplayModule());
  }

  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    if (auto result = TitleApp::OnTitleLaunch(title); !result) {
      return result;
    }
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
    return rex::Ok();
  }

  // The route reads guest memory, so it stops before TitleApp::OnStop frees it.
  void OnStop() override {
    StopAudioLog();
    nhllegacy::StopVblankLock();
    nhllegacy::SetMovieHeap(nullptr);
    nhllegacy::StopFrameTime();
    nhllegacy::StopAutoplay();
    TitleApp::OnStop();
  }

  void OnShutdown() override {
    nhllegacy::UninstallPerformanceOverlay();
    nhllegacy::UninstallSettingsMenu();
    TitleApp::OnShutdown();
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
