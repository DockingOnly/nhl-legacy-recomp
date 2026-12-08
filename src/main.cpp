// nhllegacy - ReXGlue Recompiled Project

#include <rex/app/title_app.h>

#include "generated/default/nhllegacy_init.h"
#include "nhllegacy_autoplay.h"
#include "nhllegacy_settings.h"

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

  // The "autoplay" input driver, selected with --hid.drivers=autoplay.
  void OnRegisterModules(std::vector<rex::IModule*>& modules) override {
    TitleApp::OnRegisterModules(modules);
    modules.push_back(&nhllegacy::GetAutoplayModule());
  }

  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& title) override {
    if (auto result = TitleApp::OnTitleLaunch(title); !result) {
      return result;
    }
    nhllegacy::StartAutoplay();
    return rex::Ok();
  }

  // The route reads guest memory, so it stops before TitleApp::OnStop frees it.
  void OnStop() override {
    nhllegacy::StopAutoplay();
    TitleApp::OnStop();
  }
};

REX_TITLE_APP(NhllegacyApp)
