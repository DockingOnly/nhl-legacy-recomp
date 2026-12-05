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
  shows `free-list lock on`. Not checked yet: the readback default in a match.
- **Settings:** the SDK only knows a project setting once its owner is registered with
  `SettingsRegistry::Register`. Its docs say to do that in `OnConfigure`, which runs before the
  config file, environment and command line apply.
- **Scripts:**
  - `run-spike.ps1` is now `run-session.ps1`. Its `-RtPath default` uses the game's default.
  - `autoplay.ps1` and `run-matrix.ps1` no longer pass the memory and render-path flags unless
    asked (`-TitleMemoryMb`, `-RtPath`).

### Open for M1

- **Full matches:** `match-long.txt` drifts into Instant Replay at the first intermission. It
  needs a way back to play, then a route for a whole game. M1 is done after five full games in a
  row with no crash.
- **Flashing players:** needs a video or a person watching, then a cause.
- **Checks still to do:** net transparency, jersey numbers, goalie pads, and helmet colours
  against Xenia Canary screenshots.
- **Saves:** they still go next to the exe (`app.user_root` defaults to `{app.root}/user`). Move
  them to `%APPDATA%\NHLLegacyRecomp`.
- **Frame-rate cost** of `readback_resolve=full` against `fast`, measured with PresentMon.
- **Other atomics:** the game has 802 `lwarx`/`ldarx` sites. Only one free-list pop was ABA-prone
  by its pattern, but the same class of bug could hide in other lock-free code. If new crashes
  appear in live play, check there first.
