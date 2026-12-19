// nhllegacy - ReXGlue Recompiled Project
//
// Autoplay inside the game, for runs that don't need the screen (scripts/autoplay.ps1
// -Background). With --nhllegacy.autoplay_dir=<dir> the game runs the route in <dir>/steps.txt:
// the pad is an input driver named "autoplay" (--hid.drivers=autoplay), and screenshots are read
// from the guest's frontbuffer at each VdSwap, so the window can be minimized or covered.

#pragma once

#include <rex/module.h>

namespace nhllegacy {

/** The module that serves the "autoplay" input driver. Register it in OnRegisterModules. */
rex::IModule& GetAutoplayModule();

/** Starts the route when autoplay_dir is set. Call from OnTitleLaunch. */
void StartAutoplay();

/** Stops the route. Call before guest memory is freed (OnStop, before TitleApp::OnStop). */
void StopAutoplay();

/** Whether a route runs (autoplay_dir is set). */
bool AutoplayRunning();

/** The game's first frame went to the GPU (its first VdSwap). Toasts wait for it. Any thread. */
bool GuestHasSwapped();
void NoteGuestSwap();

}  // namespace nhllegacy
