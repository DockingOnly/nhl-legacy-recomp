// nhllegacy - ReXGlue Recompiled Project

#include <rex/app/title_app.h>

#include "generated/default/nhllegacy_init.h"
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
};

REX_TITLE_APP(NhllegacyApp)
