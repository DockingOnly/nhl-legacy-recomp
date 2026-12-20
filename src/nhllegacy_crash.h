// nhllegacy - crash dumps: on a crash that ends the game, a minidump beside the log, then a box
// that says where both are and how to send them (nhllegacy_crash.cpp).

#pragma once

#include <filesystem>
#include <string_view>

namespace rex::ui {
class IUISystem;
}

namespace nhllegacy {

/**
 * Chains the game's crash handler onto the SDK's crash reporter. Call once the log file is open
 * and the settings are read (OnInit): the SDK installs its reporter in rex::Init, before, and this
 * goes on top of it.
 *
 * @param log_root app.log_root, the folder the SDK opened the log in.
 * @param app_name The app's name, which names the log file (nhllegacy_<run>.log).
 * @param box Show the box after a crash (not in autoplay runs, nor without a window).
 * @return False when the handler couldn't be installed; the SDK's reporter still logs crashes.
 */
bool InstallCrashHandler(const std::filesystem::path& log_root, std::string_view app_name, bool box);

/** Starts --nhllegacy.test_crash, if set. Call from OnTitleLaunch. The UI runs the main thread's. */
void StartTestCrash(rex::ui::IUISystem* ui);

/** The guest render thread's VdSwap: crashes there when --nhllegacy.test_crash=guest is due. */
void TestCrashOnGuestSwap();

}  // namespace nhllegacy
