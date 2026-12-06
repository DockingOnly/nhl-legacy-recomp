# Development log

Newest last. The M0 spike's log, from setup through the free-list fix, is in [SPIKE.md](SPIKE.md).

## 2026-12-05: M1 starts

The spike closed with a Go. The work now follows M1 (Playable) in [ROADMAP.md](../ROADMAP.md).

- **The game runs with no flags.** `NhllegacyApp::OnConfigure` (`src\main.cpp`) calls
  `nhllegacy::ConfigureSettings` (`src\nhllegacy_settings.cpp`). That registers the project's
  `--nhllegacy.*` settings and sets title-layer defaults:
  - `runtime.title_memory_mb=0`, because the SDK's 480 MiB budget hangs the game at boot.
  - `gpu.xenos.readback_resolve=full`, the equipment colours fix.
  - `gpu.d3d12.render_target_path=rtv`.

  The player's config file, the environment and the command line still override these. Checked:
  a boot with only `--game_data_root` and window options reaches the title screen, and the log
  shows `free-list lock on`. The readback default was then used in the five full games below.
- **Settings:** the SDK only knows a project setting once its owner is registered with
  `SettingsRegistry::Register`. Its docs say to do that in `OnConfigure`, which runs before the
  config file, environment and command line apply.
- **Scripts:**
  - `run-spike.ps1` is now `run-session.ps1`. Its `-RtPath default` uses the game's default.
  - `autoplay.ps1` and `run-matrix.ps1` no longer pass the memory and render-path flags unless
    asked (`-TitleMemoryMb`, `-RtPath`).

### Open for M1

- **Flashing players:** needs a video or a person watching, then a cause.
- **Checks still to do:** net transparency, jersey numbers, goalie pads, and helmet colours
  against Xenia Canary screenshots.
- **Saves:** they still go next to the exe (`app.user_root` defaults to `{app.root}/user`). Move
  them to `%APPDATA%\NHLLegacyRecomp`.
- **Frame-rate cost** of `readback_resolve=full` against `fast`, measured with PresentMon.
- **Other atomics:** the game has 802 `lwarx`/`ldarx` sites. Only one free-list pop was ABA-prone
  by its pattern, but the same class of bug could hide in other lock-free code. If new crashes
  appear in live play, check there first.

## 2026-12-05: five full games, no crash

- **Route:** `scripts/routes/match-full.txt` follows `match.txt` into play, then presses only A
  every 5 s. The AI plays both teams. A resumes each intermission because the intermission menu's
  cursor starts on RESUME GAME (stick input had drifted it into Instant Replay).
- **Result:** `scripts/matrix/full-game.psd1` ran five games back to back on the defaults (no flags
  but `--game_data_root`). All five reached the final whistle and the end-of-game summary, with no
  crash report and no `Call to invalid` in any log. Scores (MTL-CAR): 0-1, 0-5, 0-2, 0-2, 0-3.
  Index: `captures/20261205-155541-matrix-full-game.md` (game 5 is missing from it because the
  matrix was stopped during its post-game screens, after its game had ended).
  With full-game-1 earlier that day, six full games without a crash.
- **Post-game screens:** not a hang, as first thought. After the game the menu starts on REMATCH;
  A opens "Rematch Game?" with the cursor on No, and A on No closes it again, back to the menu on
  REMATCH. The route's trailing A presses toggled between the two for the rest of the run.
  Up and down move the dialog's cursor; B, X, Y and Start do nothing there.

### Open

- **Route end:** the game's length varies (it ended between the route's 34th and 38th A cycles),
  so the route can't count presses to the end. It needs a step that waits for a screen, or a
  fixed exit (cursor down to EXIT, then A) checked from both the menu and the dialog.

## 2026-12-05: saves in a per-user folder

- **Where:** `app.user_root` now defaults (title layer, `src/nhllegacy_settings.cpp`) to
  `%APPDATA%\NHLLegacyRecomp` on Windows (the SDK's `GetUserConfigFolder`), Application Support
  on macOS, and `~/.local/share/NHLLegacyRecomp` (XDG data home) elsewhere. The player's config
  file and command line still override it.
- **Shader cache:** `app.cache_root` is `{app.root}/cache`, next to the exe. Caches are per
  machine and rebuildable, so they stay out of the roaming profile.
- **Old saves:** on the first run, if the per-user folder doesn't exist yet, the contents of
  `<exe>/user` are copied there (and `<exe>/user/cache` to `<exe>/cache`). The old folder is
  left as it was and can be deleted by hand.
- **Checked:** a boot logged the copy and wrote the shader cache to `<exe>/cache`. Then, with
  `<exe>/user` renamed away, a run to the PLAY menu loaded the profile and autosaved
  BUILDYOURAI into `%APPDATA%\NHLLegacyRecomp`; no `<exe>/user` was created.
  (The `no mount covers 'cache:'` errors in the log were there before this change.)

## 2026-12-05: controller session, render checks

A tester played Play Now with a controller on the defaults (capture
`captures/20261205-183846-flash-controller`).

- **Flashing players:** none seen. The spike saw them in `20261204-204151-match-rtv`, before
  `readback_resolve=full` and the free-list lock. Whether one of those fixed it isn't known; if
  it comes back, the record step below can catch it on video.
- **Looks right:** the net is a see-through mesh, jersey numbers show and are correct, goalie
  pads and gloves are correct, and helmet colours are correct.
- **Still to do:** a side-by-side with Xenia Canary screenshots of the same scenes (M1's
  done-when). This was a by-eye check.
- **Log:** no crash, clean exit. On closing the window, a guest thread was still running after
  2 s and the GPU logged `indirect buffer failed to execute a packet` twice. This happens only on
  shutdown (scripted runs are killed, so they never get there). Minor; look at it if quitting ever
  hangs or crashes.
- **Tooling:** `autoplay.ps1` has a `record <name> <secs> [fps]` step that records the window with
  ffmpeg's `ddagrab` while later steps run. Its first run failed on the space in the capture
  path (fixed); it hasn't produced a video yet.

## 2026-12-05: M1 closed

- **Xenia Canary reference:** a tester played Play Now (MTL at CAR) in Canary while
  `scripts/capture-window.ps1` screenshotted its window every 3 s
  (`captures/20261205-185003-canary-reference`). Side-by-sides in
  `captures/20261205-canary-vs-recomp`:
  - Faceoff close-up and goalie close-up: Canary draws helmets, gloves and goalie pads black;
    the recomp draws them in team colours. Canary's config has `readback_resolve = "none"` by
    default, the same readback the recomp turned on, so Canary isn't a reference for equipment.
  - Net: a see-through mesh in both. One recomp shot has the green goal-judge light lit behind
    the net; that shot is at a stoppage (no scoreboard), and the light is off in live play.
- **Vulkan `fbo`** (`--gpu.driver=vulkan --gpu.vulkan.render_target_path=fbo`, first try,
  `captures/20261205-185616-vulkan-fbo2`): menus, lineups and the match all render, no crash.
  Bug: the ice is flat white, with no arena-light reflections and no player shadows (see
  `6-rtv-vs-fbo.png`). Equipment colours and the net are fine. Nothing Vulkan-specific in the log
  (the invalid texture fetch constant warnings appear on `rtv` too). Moved to M2.
- **`record` step works:** 40 s of live play, 1280x720, 2400 frames at 60 fps
  (`06-play.mp4` in the Vulkan capture).
- **Passing `-Extra` with more than one flag:** `pwsh -File` joins the array into one argument.
  Use `pwsh -Command "& ./scripts/autoplay.ps1 ... -Extra 'a','b'"`.
- **M1 done:** five full games on `rtv` with no crash, render checks passed by a tester and
  against Canary, saves in a per-user folder.
