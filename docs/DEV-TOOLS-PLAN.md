# Plan: EA's own dev tools, put to work in testing and HUT

Written 2026-12-20, after a look through the executable and the archives for what EA left in. The
user's call: use them in the testing routine and in the HUT work (M7). This is the plan. Items are
in [ROADMAP.md](../ROADMAP.md) (the "Dev tools from the game" track and M7).

## What's there

The retail `default.xex` still carries EA's dev tools. Unpacked (AES with the public retail key,
then LZX; `scripts/lzx.py` does it in 4 s), it has about 125,000 strings.

- **Tweak settings.** About 12,000 of them, each registered at boot with a name, a description
  and a menu path (`AI/...`, `HUT/...`, `FE/...`, `Render/...`). The registration functions,
  one per type:

  | Type | Function | Registrations found |
  |---|---|---|
  | int | `sub_8256A7D0` | 1,399 |
  | bool | `sub_8256A580` | 1,075 |
  | float | `sub_8256AA58` | 78 |
  | enum | `sub_8256B3F8`, `sub_8256B150` | 33 |
  | string | `sub_8256AF38` | 2 |

  Those 2,590 calls were matched by their `g...` names. The rest register in other ways (other
  name prefixes, tables), to be found in step 1. Arguments: `r3` the setting's object, `r4` the
  menu path, `r5` the name, `r6` the description, then the default. A bool's value is the byte
  at `+29`, and small getter functions read it.
- **Settings that are still read by the game's code** (checked in the recompiled code):
  - `gHutDemoMode` (`HUT/Demo`) at `0x83BFC440`, `gHutArcadeMode` (`HUT/Arcade`) at
    `0x83BFC9A4`, `gIsKioskDemo` (`FE/Demo`) at `0x83BDDE04`. Each has a getter. All off by
    default.
- **Front-end bypass**: commands in a table at `0x839BDE04`, `{handler, name, 0, 0}`:
  - `EnableFEBypass` and its `_Path`, `_Generic`, `_PracticeDetailed`, `_Practice` and `_Tutorial`
    forms, plus `FEBypassAdjust`, `FEBypassAdjustTime`, `SetFrontEnd`, `EnableMemcardAutomation`.
  - The handlers are live code. `EnableFEBypass_Practice` (`sub_8298C3A0`) reads one argument,
    then sets "bypass on" and mode 7 in globals near `0x83BCE498`.
  - They look like remote commands (EA's GameTalk link: `SetTunableValue`,
    `SetGameTalkServerIP`). We'd call the handlers ourselves.
- **Input record and replay** (`SaveInputs`): settings `gSavedInputsMode`, `gSI_SessionName`,
  `gSI_ReplayToFrame`, `gSI_ReplayToTick`, `gSI_ReplayAbortFrame`, `gSI_ResumeSaving`, and
  commands `SaveInputs_SaveMode`, `_LoadMode`, `_LoadModeSpecific`, `_ReplayToTick`. Its log lines
  ("SavedInputs: SetSessionName to (%s)") are referenced in the code. Whether it still writes a
  file in a retail build isn't known yet.
- **HUT debug commands** on the Blaze side, already named in `server/hut.py`:
  `debugGetRandomCards` (0x1), `debugCard` (0x3), `debugCreateCards` (0x4),
  `debugChangeTournamentDB` (0x3E6), `debugTournamentListDB` (0x3E7).
- **Debug screens** in `cache.big`: `fe/ion/game/screens/cards/debug/viewcardsscreen.big` (a card
  viewer), `fe/ion/game/debug/screens/debughub.big`, the debug menu
  (`fe/ion/external/ion_sports07/debug/menu/debugmenu.big`, items in
  `fe/ion/game/menus/debugmenuitems.big`, including "HUT STUFF").
- **Render debug** (`Render/DebugCamera`, `Render/Debug`): a fixed debug camera, "Disable NIS
  scripts", "Disable Crowd Culling", player ID labels.

Nothing in this list has been turned on yet.

## Ground rules

- **Developer use only in 1.0.** Every switch is off by default and set from the command line or
  `nhllegacy.toml`. Players see none of it unless the user decides otherwise (an open decision,
  for after 1.0: some tuning settings could become league options in M8-M12).
- **Nothing of the game's goes in git.** The settings dump (step 1) holds EA's names and
  descriptions, so it's written to the log folder and stays local, like the smoke tests' reference
  shots. Code refers to settings by name.
- **The menus are still tested.** Bypass and replay make some runs faster and repeatable. The
  menu routes (`smoke` boot, `modes.ps1`, the matrices) stay as they are, since players go
  through the menus.
- **Check at 60 and 120 fps** for anything about motion or timing, as always.

## Steps

### 1. Setting the game's settings (the shared piece), 1-2 days

**Done 2026-12-20** (`src/nhllegacy_tweaks.cpp`, LOG "The game's own tweak settings, set by
name"). 12,397 settings registered; bool, int and float can be set (`--nhllegacy.tweaks`), all
are dumped (`--nhllegacy.tweak_dump=<file>`, a path rather than `logs\tweaks.tsv`). The value
fields came from each class's reset-to-default method; setting `sShowFramerate=1` shows the
game's own frame-time readout. What follows is the plan as written.


Everything else builds on this.

- **Hooks on the registration functions** (`REX_HOOK_RAW`, as in `nhllegacy_hooks.cpp`). Each one
  calls the original, then records the name, type, path, description, default and the object's
  address in a table.
- **`--nhllegacy.tweaks`**: `name=value` pairs, comma-separated (also in `nhllegacy.toml`). A value
  is written as the setting registers, and logged ("tweak gHutDemoMode = 1, was 0"). An unknown
  name is logged once at the end of boot, so a typo isn't silent.
- **`--nhllegacy.tweak_dump`**: writes every registered setting to `logs\tweaks.tsv` (name, type,
  path, description, default). This becomes our local catalog.
- **Find the rest:** the dump shows which names registered through these six functions. Names
  in the strings that never show up point to other registration paths, to hook as needed.
- **Find where int and float values sit** in their objects (bool is `+29`); the getters show it.
- **Check:** set `Render/Profile` "Show Framerate" and see the counter. Then set a HUT switch and
  see its getter return 1 (a log line in a temporary hook).
- **Risk:** some code may read a setting once before ours is written, or the game may overwrite
  it later (a demo flag set from the build type, say). The log shows a value changing after we
  wrote it. Writing again after boot (a second pass when the main menu appears) covers the second
  case.

### 2. The HUT switches, before M7's replies (half a day, timeboxed)

**Done 2026-12-20** ([LOG.md](LOG.md), "HUT's demo and arcade switches"). Demo mode opens HUT with
no server and no sign-in and sends no HUT request, but its card tables are empty in the retail
game, it saves nothing, and the first pack stalls on a loading screen. Arcade mode only sets a
`CLNT` field. So: no change to M7's plan, except one option for its last item (answer HUT inside
the game through demo mode's local paths). The kiosk and E3 flags weren't run.

Run first in M7, since the answer could shrink the milestone.

- **Runs:** `gHutDemoMode`, `gHutArcadeMode`, and both, each with `--nhllegacy.online` (now `--nhllegacy.hut`) on (the
  local server, which logs every command) and off. Route: `online-hut-menu.txt`.
- **What to note:** does HUT open without the server? Which commands does it still send? Does it
  have cards, a squad, a store, a match?
- **Outcomes:**
  - HUT runs offline with content it has → M7's replies and catalog get smaller. Rewrite M7's
    items around that mode.
  - Fewer commands → drop the ones it no longer sends from `m7.replies`.
  - No change → note it in LOG.md and go on. Half a day lost at most.
- Kiosk and E3 demo flags: one run each, to see what they lock or unlock. Curiosity, low
  priority.

### 3. The menu bypass: a match with no menu presses, 1-2 days

**Done 2026-12-20** ([LOG.md](LOG.md), "EA's front-end bypass from the command line"). The
handlers only write globals, so `--nhllegacy.fe_bypass` writes the same ones in front end init
instead of calling a handler. EA's own script then presses Start and A at the title and starts
the match 6 s after Press Start. `match-direct` smoke test and `bench-match-direct.txt` added.
Practice, the tutorial and the path script are untried.

- **Learn the commands:** read the handlers for `EnableFEBypass`, `_Generic`, `_Path` and
  `_Practice`, and the arguments each reads. Find what the game does with the globals they set
  (which code reads them at boot).
- **`--nhllegacy.fe_bypass=<kind>[:args]`**: calls the handler at the point the game would have
  run the command (early boot, before the front end starts).
- **Check:** boot into live play with no input. Compare the match against the `match` smoke
  shots.
- **Use:**
  - **`match-direct` smoke test**: the match test without the menus. The main menu's delay,
    which grows with the number of saves, no longer moves the shots (that broke the boot smoke
    on 2026-12-13).
  - **Bench runs:** `bench-match.txt` starts at live play, not after 65 s of menus and fixed
    waits.
- **Limit:** practice and the tutorial may not have stoppages or camera cuts. Those routes
  (`stoppages`, `cinematic`) stay on the menus until replay (step 4) or a full-match bypass
  covers them.

### 4. Input record and replay, 2-3 days, the least certain

- **Make it record:**
  - set `gSavedInputsMode` to save, with a session name;
  - find where it writes (file opens are logged; the SDK maps `game:` and the user folder);
  - play a match.
- **Make it replay** to a given tick (`gSI_ReplayToTick`), then stop.
- **Is it repeatable?** Replay the same recording twice, then at 60 and 120 fps. Compare the
  score, shots, the time of each stoppage and camera cut (`frame_csv`'s `cut` events), and a
  shot at the same tick. EA built it to reproduce bugs, so it probably records the random seed,
  but the recomp's timing (vblank lock, readback defer) could break that.
- **If repeatable:**
  - **Replay A/B runs** replace the timed button routes for motion, cut and perf comparisons
    (`cinematic`, `stoppages`, `bench-match`): the same match, a change on and off, at 60 and
    120;
  - a recording travels with a bug report, so a tester's crash can be replayed here.
- **If not:** keep it as a way to get to a given moment faster, and log the drift found.
- **Recordings stay local** (they come from playing the game), next to the smoke references.

### 5. HUT's debug tools, inside M7's catalog step

- **`debugCreateCards` and `debugCard`:** find what calls them in the game, the debug menu's "HUT
  STUFF" items most likely. Trigger one against the local server and read the request. It's the
  game describing a card in its own fields, which is the first open question of `m7.catalog`
  (what `DBID`, `CDTP` and `ATTR` mean).
- **The server answers the debug commands** (`server/hut.py`, later the in-game server): grant
  cards, coins and tournament data on demand. That gives HUT tests a known starting point instead
  of opening packs.
- **The card viewer screen** (`viewcardsscreen.big`): open it, by the debug menu or by asking the
  front end for the screen. Use it to check the catalog the server sends.
- **HUT test runs:**
  - a HUT route on a fixed starting deck (from the debug commands);
  - a replay of one HUT match (step 4) for the done-when: open HUT, play, reward, restart,
    cards and coins still there.

### 6. The debug menu itself, optional, 1 day timeboxed

- **Find what opens it:** `debugMenuCallback`, `SetDebugMenu`, `Handle_ShowDebugMenuTesting`.
  Probably a pad combination checked behind a build flag.
- **If it opens:** steps 3 and 5 get easier (the menu has the bypass, the overlays and HUT
  STUFF), and a menu key goes in a dev setting.
- **If not:** skip it. Steps 1, 3 and 5 don't need it.

## Testing routine, once these land

| When | What | Change |
|---|---|---|
| Every build | `smoke.ps1`: boot, match, match-direct | `match-direct` added (step 3, 2026-12-20) |
| A change to motion, timing or rendering | A/B at 60 and 120 | Replays (step 4) instead of timed routes, if repeatable |
| A perf change | `bench-match-direct` with the bypass flag | No menus before live play (step 3, 2026-12-20) |
| HUT work | `online-hut` routes | A fixed starting deck (step 5) and a replayed HUT match |
| Before a release | `modes.ps1`, the matrices, the menu routes | None: the menus are still tested |
| A tester's bug | Their logs and dump | Their input recording too, if step 4 works |

## Order and estimate

1. Step 1, the shared piece. It's C++ in `src/`, apart from the launcher's C# work, so it can run
   alongside what's left of M6.
2. Step 2 at the start of M7, before `m7.replies`.
3. Step 3, then step 4.
4. Step 5 inside `m7.catalog` and the M7 done-when.
5. Step 6 only if steps 3 and 5 need it.

About 5-8 days in all by this plan, less at the pace so far. Step 2's answer may shorten M7 by
more than that.

## Open questions for the user

- Does any of this reach players after 1.0, such as tuning settings as league options in
  M8-M12? Off and developer-only until then.
- Should a tester's input recording go in the launcher's problem report (step 4)? Only if replay
  turns out to be repeatable.
