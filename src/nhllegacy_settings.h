// nhllegacy - ReXGlue Recompiled Project
//
// The project's own settings (--nhllegacy.<name>) and the SDK defaults NHL Legacy needs.

#pragma once

#include <filesystem>
#include <string>

#include <rex/result.h>
#include <rex/setting.h>
#include <rex/settings_registry.h>

namespace nhllegacy {

class Settings final : public rex::SettingOwner {
 public:
  Settings() : SettingOwner("nhllegacy") {}
  REX_SETTING(bool, freelist_lock, true,
              "Lock the game's lock-free free-lists so a pop can't take a node twice (ABA)");
  REX_SETTING(std::string, vp6_dump_dir, "",
              "Write every VP6 movie frame the game decodes to <dir> as .y4m files, for "
              "scripts/vp6-check.py (empty: off)");
  REX_SETTING(std::string, vp6_replace, "",
              "Test only: <text>=<path> plays <path> instead of the first movie whose path "
              "contains <text> (e.g. ealogo=fe/movies/ntsc/attract_eng.vp6), to check movies "
              "the offline game never plays (empty: off)");
  REX_SETTING(std::string, vp6_rdcapture, "",
              "Test only: <w>x<h>:<n>,<n>,... asks RenderDoc (when attached) for a capture of the "
              "next frame when a movie of that size decodes one of those frame numbers, at most "
              "6 a run, into the autoplay dir (e.g. 1024x512:20,24,44,47 for the alpha wipes' "
              "white; empty: off)");
  REX_SETTING(std::string, vp6_environment, "",
              "Test only: replace every arena clip the pre-game asks for with "
              "rendering/movies/environment_<id>_<half|full>.vp6, given as <id>_<half|full> "
              "(e.g. 514_half), to check clips no team plays (empty: off)");
  REX_SETTING(std::string, autoplay_dir, "",
              "Run the route in <dir>/steps.txt with a scripted pad, writing screenshots and "
              "steps.log to <dir>; needs --hid.drivers=autoplay (empty: off). For "
              "scripts/autoplay.ps1 -Background");
  REX_SETTING(bool, load_poll_fix, true,
              "Report a load request that finished without a result as failed, instead of "
              "crashing on its null handle (A on the Play Now loading screen, MTL at NYR)");
  REX_SETTING(bool, load_poll_log, false,
              "Log every change in the game's async request polls (sub_83697368), to study the "
              "loading-screen crash; the null-handle case is always logged");
  REX_SETTING(bool, game_print_log, true,
              "Copy the game's own printf output (sub_83076D88) to the log, such as its "
              "out-of-memory messages");
  REX_SETTING(u32, read_mbps, 60,
              "Limit the game's file reads (NtReadFile, NtReadFileScatter) to this many MB/s in "
              "total, like the console's drive; unlimited reads fill GlobalPP during loads and "
              "crash Winter Classic (0: off)");
  REX_SETTING(u32, read_burst_mb, 16,
              "How far the read limit may run ahead after a pause, in MB: that much is read at "
              "once, the rest at read_mbps (0: every read waits its turn)");
  REX_SETTING(bool, vblank_lock, true,
              "Lock the guest vblank (what the game paces its frames on) to the display's own "
              "refreshes on a display at a multiple of the frame rate (60, 120, 144, 240 Hz), so "
              "every frame reaches the screen at the next refresh; off: the SDK's free-running "
              "timer");
  REX_SETTING(u32, frame_rate, 60,
              "Frames a second in live play: 60 (as on the console), 120 (the guest vblank runs "
              "at 120; needs a display at 120 Hz or faster, or VRR, else 60) or 144 (needs a "
              "display at a multiple of 144 Hz, or VRR at 144 Hz or faster, else as 120). Scenes "
              "the game made for 30 follow force_60fps at the same rate");
  REX_SETTING(bool, force_60fps, true,
              "Show every scene at 60 frames a second: the game asks for 30 (a swap every second "
              "vblank) in replays, cutscenes and menus; this makes those swaps wait for one "
              "vblank, as in live play");
  REX_SETTING(bool, movie_interpolation, true,
              "Play full-screen movies (the boot logos, the pre-match intro) at 60 with "
              "force_60fps: a motion-compensated frame goes between each two of the movie's 30 "
              "a second. Off: those movies play at the game's 30");
  REX_SETTING(bool, read_log, false,
              "Log the game's file reads every 5 s by thread: count, bytes, largest read and "
              "the time the read throttle held them, and every read of a mod's file "
              "(diagnostic)");
  REX_SETTING(bool, heap_log, false,
              "Track the game's VideoNL and GlobalPP heaps: log their live totals every few "
              "seconds and, at each new 16 MB high and when an allocation fails, the live "
              "blocks by category and by name and caller");
  REX_SETTING(bool, swap_log, false,
              "Log the game's blocking swaps (sub_827F0F38 with no front buffer), their "
              "interrupt callback (sub_827F0D88) and the vblank handler's queue (sub_827F0C58)");
  REX_SETTING(bool, smooth_cutscene_camera, true,
              "Cutscene cameras and players move only when the game logic steps (about 30 times a "
              "second); blend what is drawn between steps so pans and skaters move on every drawn "
              "frame (about 40 ms behind the game, which a cutscene can't feel)");
  REX_SETTING(u32, sample_seconds, 0,
              "Sample every thread's stack 500 times a second and log the most frequent guest "
              "call chains per thread every this many seconds (diagnostic; 0: off)");
  REX_SETTING(std::string, sample_threads, "",
              "With sample_seconds: sample only threads whose name contains one of these "
              "comma-separated parts (such as \"GPU Commands,XThread\"), 1000 times a second");
  REX_SETTING(bool, sample_host, false,
              "With sample_seconds: also log each sampled thread's hottest host functions in any "
              "module (the SDK, the driver, Windows), by self time and by time inside them");
  REX_SETTING(u32, check_volume, 200,
              "Body checks' volume in percent of the game's own level: scales the five impact "
              "voices of its mixer's body-collision bus (ch_hardImpact_v and the rest, each up "
              "to the mixer's cap); other effects are not changed. The game sets them at boot, "
              "so a change applies at the next start");
  REX_SETTING(bool, mixer_log, false,
              "Log every level the game sets in its audio mixer (sub_82D6D670), by name");
  REX_SETTING(bool, createpro_fix, true,
              "Fix Create Pro stalling after \"Apply Changes and Continue\": drop the idle Create "
              "Player camera's \"not ready\" message that, arriving a frame late, leaves the "
              "player's hockey card screenshot waiting forever");
  REX_SETTING(bool, star_fill_fix, true,
              "Fix the NHL 94 Anniversary star's fill drawing as stripes: its pixel shader floors "
              "a vertex colour's alpha of 1.0 that the host GPU interpolates to 0.99999994 on "
              "some rows; the fix tests it for above 0 instead (needs SDK patch 0008)");
  REX_SETTING(bool, shadow_detail, true,
              "Smooth, detailed shadows above 1x render resolution: the game's 16-tap shadow "
              "filter weights its taps by the pixel's place within a shadow map texel, from the "
              "map's size (768) in a float constant; the GPU scales that constant with the map, "
              "so the weights follow the larger map's texels. Off, 2x shadows band (SDK patches "
              "0008 and 0012; gpu.d3d12.draw_resolution_guest_texel_offsets gives the console's "
              "coarser shape instead)");
  REX_SETTING(bool, createpro_log, false,
              "Log the UI's native calls by name, ION_CreatePlayer's calls, and the hockey card "
              "pictures Create Pro takes after Apply (stages, commands, camera messages)");
  REX_SETTING(std::string, refresh_rate, "auto",
              "In fullscreen, the display refresh rate while the game runs: auto watches the "
              "first frames and, unless VRR (G-Sync/FreeSync) already shows them evenly, "
              "switches a rate that isn't a multiple of 60 (144, 165 Hz) to the highest one "
              "below it that is (120 Hz); a number switches to that rate at once; off leaves "
              "the display alone");
  REX_SETTING(bool, flip_queue, true,
              "Let the emulated GPU work on the next frame while the last one waits for its "
              "display flip. The game's D3D stalls the GPU after every swap until the flip; here "
              "that stall moves to just before the next swap, so flips still land on the vblank "
              "the game asked for but the GPU isn't idle meanwhile (nhllegacy_hooks.cpp)");
  REX_SETTING(bool, low_latency, true,
              "Hold the game's render thread after each swap until the emulated GPU has reached "
              "it, so the game doesn't run a frame ahead of the GPU: what the player presses "
              "shows a frame sooner (8 ms at 120 fps, 16 at 60). Off, it runs as far ahead as "
              "its command buffers allow (nhllegacy_hooks.cpp)");
  REX_SETTING(bool, gpu_wait_sleep, true,
              "Let the game's render thread sleep while it waits for the GPU (D3D's spin helper "
              "sub_827E2BC8) instead of spinning a whole CPU core");
  REX_SETTING(std::string, menu_script, "",
              "Test the settings menu without a person: steps separated by ';', each 'wait <s>', "
              "'open', 'close', 'pad' / 'pad ps' / 'pad switch' (as if that controller was used) or a pad "
              "key ('up', 'down', 'left', "
              "'right', 'a', 'b', 'x', 'y', 'lb', 'rb'), or 'notice <caption>|<text>' (a toast), "
              "run in order from the start (nhllegacy_menu.cpp)",
              rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(std::string, achievements_script, "",
              "Test the achievements panel without a person: steps separated by ';', each "
              "'wait <s>', 'open', 'close', 'next' / 'prev' (tabs), 'down' / 'up' or 'unlock <id>' "
              "(its toast only; nothing is unlocked), run in order from the start (Dock UI)",
              rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(std::string, save_import_pick, "",
              "Test the settings menu's save import without a person: the package or folder its "
              "Import rows take instead of opening the file picker (nhllegacy_saveimport_menu.cpp)",
              rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(bool, test_toasts, false,
              "Show Dock UI's toasts in autoplay runs too (they're kept quiet there, so shots "
              "show the game alone)",
              rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(bool, crash_box, true,
              "After a crash, show a box that says where the log and the crash dump are and how "
              "to send them (never in autoplay runs or without a window; the dump is written "
              "either way, nhllegacy_crash.cpp)");
  REX_SETTING(std::string, test_crash, "",
              "Test: crash on purpose, to check the crash dump and box: main (the main thread), "
              "worker (a host thread), guest (the game's render thread, in VdSwap), stack (a "
              "stack overflow on a host thread), abort (std::abort) or throw (an uncaught C++ "
              "exception), 10 s after the game's first "
              "frame or <kind>:<seconds> after it (empty: off)",
              rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(u32, crash_dump_flags, 0,
              "The crash dump's MINIDUMP_TYPE flags (0: the default, 0x21860, every thread's "
              "stack and registers, the memory the stacks point to, the module and memory region "
              "lists, about 1 MB; 0x21861 adds the modules' globals, +40 MB; 2 is the whole "
              "process, gigabytes)",
              rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(u32, ui_busy_test_ms, 0,
              "Test: 3 s into the boot splash, keep the UI thread busy this many ms (as a message "
              "another program is slow to answer does); with SDK patch 0023 the picture keeps "
              "going (nhllegacy_bootart.cpp)",
              rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(bool, dump_settings, false,
              "Log every setting at startup with its value, default, help, range and allowed "
              "values, then carry on", rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(u32, performance_overlay, 0,
              "What the performance overlay shows (F9 cycles it, and keeps the choice): 0 nothing, "
              "1 the frame counter, 2 the performance window (frame rate, frame-time graph, "
              "pacing), 3 the window with its details open (jitter, input latency, GPU time)");
  REX_SETTING(bool, frame_log, false,
              "Log frame timing every 5 s: the game's frames (its swaps), the guest vblank, the "
              "host presents, and how evenly new game frames reached the screen");
  REX_SETTING(std::string, frame_csv, "",
              "Also write every swap, vblank and present to this CSV file, for "
              "analysis outside the game (empty: off)");
  REX_SETTING(bool, audio_log, false,
              "Log the audio mix every 5 s: open streams, queued frames, underruns (periods a "
              "stream had nothing queued, heard as gaps or crackle) and latency");
  REX_SETTING(bool, online, false,
              "HUT spike: present player 1 as signed in to Xbox LIVE with a working network, "
              "and send every EA server lookup (DNS, LIVE title servers) to online_server, where "
              "server/nhl_server.py answers; nothing reaches EA");
  REX_SETTING(std::string, online_server, "127.0.0.1",
              "IPv4 address of the local Blaze server that every lookup resolves to when "
              "online is on");
  REX_SETTING(bool, online_keep_xuid, false,
              "Online, keep the profile's own XUID instead of an online-style one (0x0009...): "
              "the saves are tied to it");
  REX_SETTING(bool, net_log, false,
              "Log the game's DNS lookups and connects even with online off (online logs them "
              "always)");
  REX_SETTING(std::string, button_prompts, "auto",
              "The game's own button prompts: auto (the pad used last: PlayStation art on a "
              "DualSense or DualShock, Switch letters on a Switch pad, Xbox on anything else or "
              "the keyboard), xbox, playstation or switch. The PlayStation and Switch art is built "
              "from the disc by setup into the boot-art folder");
  REX_SETTING(bool, widescreen, true,
              "On a screen wider or taller than 16:9 with gpu.xenos.present_letterbox off, widen "
              "the game's cameras to the screen's shape (more at the sides on 21:9 and 32:9, more "
              "above and below on 16:10) and keep the HUD and menus 16:9 in the centre, so "
              "nothing is stretched");
  REX_SETTING(std::string, hud_shaders, "",
              "More vertex shaders (microcode hashes in hex, comma separated) to keep 16:9 in the "
              "centre with widescreen, as the HUD's are (testing)");
  REX_SETTING(bool, aspect_log, false,
              "Log the game's camera views (projection matrices) every 3 s, for the widescreen "
              "work (diagnostic)");
  REX_SETTING(bool, boot_art, true,
              "Show the PC splash at launch and the PC background on the language select "
              "(off: the game's own boot)");
  REX_SETTING(bool, boot_art_build, true,
              "At launch, build the boot art that holds the game's own pixels (the new logo on the "
              "game's pictures and in the intro, the PlayStation and Switch button prompts) from "
              "the disc when it's missing (nhllegacy_artbuild.cpp, nhllegacy_promptbuild.cpp)");
  REX_SETTING(std::string, boot_art_folder, "",
              "Developer: the boot-art folder (empty: boot-art beside the game folder or disc "
              "image)",
              rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(std::string, boot_art_dump, "",
              "Developer: write the boot art built at launch to this folder before it's encoded, "
              "as raw RGBA (for comparing with make-boot-art.py)",
              rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(bool, mods, true,
              "Load the mods in the mods folder, in the order of its load-order.txt "
              "(nhllegacy_mods.cpp)");
  REX_SETTING(std::string, mods_folder, "",
              "The mods folder (empty: mods beside the game folder or disc image)");
  REX_SETTING(bool, shader_cache_from_disc, true,
              "At launch, add the shaders the shader cache lacks from the disc, with the "
              "pipelines this PC's matches used, so a first match draws everything from its "
              "first frame (nhllegacy_shaders.cpp)");
  REX_SETTING(std::string, shader_list, "",
              "Developer: write the shader list (assets/shaders/454109EC.shaders) to this file "
              "from the shader cache in use, as the game starts (scripts/shader-list.ps1)",
              rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(std::string, tweaks, "",
              "Developer: set the game's own tweak settings by name, as name=value pairs, comma "
              "separated (e.g. gHutDemoMode=1,gSomeFloat=0.5); bool, int and float settings "
              "only. Each is logged as it's set (nhllegacy_tweaks.cpp; empty: off)",
              rex::kDebugOnly);
  REX_SETTING(std::string, tweak_dump, "",
              "Developer: write every tweak setting the game registered (type, name, menu path, "
              "value, default, range, description) to this tab-separated file, 30 s and 120 s "
              "after launch. It holds the game's text: keep it out of git (empty: off)",
              rex::kNoSave, rex::kDebugOnly);
  REX_SETTING(std::string, fe_bypass, "",
              "Developer: EA's front-end bypass, from boot into play with no menu presses: "
              "match:HOME,AWAY[,X0,X1] (a match), practice:DRILL[,HOME,AWAY,X0,X1], "
              "tutorial:LESSON, mode:N, path:N; @TICK after it moves the start step "
              "(nhllegacy_bypass.cpp; empty: off)",
              rex::kNoSave, rex::kDebugOnly);
};

/** The project's settings. Registered by ConfigureSettings. */
Settings& GetSettings();

/**
 * Registers the project's settings and sets title-layer defaults for SDK settings the game needs,
 * so it runs with no command-line flags. The config file, environment and command line still
 * override them. Call from the app's OnConfigure.
 */
[[nodiscard]] rex::Result<void> ConfigureSettings(rex::SettingsRegistry& registry);

/**
 * Logs which build this is (build-id.txt next to the exe, written by scripts/package.ps1),
 * whether it runs portable, and where ConfigureSettings looked for the game. Call once the log
 * is open (OnInit).
 */
void LogStartup();

/** What to tell a player whose game files weren't found, for the launch error. */
std::string GameFilesHelp();

/**
 * The folder the player's own folders beside the game sit in (mods\, boot-art\): beside the
 * game folder title.game_root names (game\mods in a source checkout), or the exe's folder when
 * the game runs from a disc image. The launcher points the game at the player's .iso wherever
 * it is (title.game_root in nhllegacy.toml), and their mods belong next to the game, not the disc.
 * Empty before the game root is known.
 */
std::filesystem::path BesideGameFolder();

}  // namespace nhllegacy
