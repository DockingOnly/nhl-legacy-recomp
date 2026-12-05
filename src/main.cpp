// nhllegacy - ReXGlue Recompiled Project

#include <rex/app/title_app.h>

#include "generated/default/nhllegacy_init.h"

class NhllegacyApp : public rex::app::TitleApp {
 public:
  NhllegacyApp() : TitleApp("nhllegacy", kPPCImageConfig) {}
};

REX_TITLE_APP(NhllegacyApp)
