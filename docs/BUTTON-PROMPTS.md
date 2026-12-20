# Button prompts: what the game shows, and the test list

M4 item "The game's own button prompts match the pad" ([ROADMAP.md](../ROADMAP.md)). Found
2026-12-16 by walking the screens below with `--nhllegacy.button_prompts=playstation` and
looking at every shot.

## How the game draws a prompt

1. **Button icons (almost all of them).** One small APT movie per button in `boot.big`: `a`, `b`,
   `x`, `y`, `lb`, `rb`, `lt`, `rt`, `lbrb`, `ltrt`, `start`, `select`, `hud` (Guide), `l3`,
   `r3`, `las*` and `ras*` (the sticks and their directions), `dpad*`. Each holds one 32x32 to
   64x64 DXT5 texture. Every other movie imports them: help bars, menus, popups, the on-screen
   keyboard, the pause menu, lineups and the fight HUD. `cache.big` has the same copies.
   - Covered: `scripts/button_prompts.py` redraws them (PlayStation: 31 textures, Switch: 11). It
     keeps the game's outline and fills in our own glyph: shapes, L1/R1/L2/R2, L/R for the
     sticks, the OPTIONS, Create and Home marks. Switch letters follow position (the bottom
     button is B).
   - Built from the player's disc by setup into `game\boot-art\prompts-*.bin`, never shipped.
   - `src/nhllegacy_prompts.cpp` swaps the texels as the game loads each texture. It rewrites
     them in place when the pad changes, and the texture cache reloads them on the next frame.
2. **Words in the game's strings.** Only one was seen naming a button: `PressStart` ("Press
   START"), the footer of the What's New and Starting Lineups loading screens. On those pads it
   reads "Press OPTIONS" or "Press +". It changes the next time the screen shows.
3. **Pictures with a button's name in them.** `scripts/prompt_pictures.py` draws these; they go
   into the same `prompts-*.bin` files and are swapped the same way (2026-12-17).
   - **The title's "PRESS START"** is a picture the title movie loads
     (`artAssets/pressStart/xenon_<lang>.swf`: `cache.big` `xenon_<lang>.big`, one 512x64 DXT5
     each), not a string. It now reads "PRESS OPTIONS" or "PRESS +" in all seven languages. The
     word is built from the game's own letters (the PS3 build's `ps3_<lang>.big` pictures in
     `cacheboot.big`), scaled to the line, and the glow is drawn again around it.
   - **The controller picture** on Select Teams and Select Jerseys (`boot.big`
     `stdcontroller.big`, file 26). PlayStation: the PS3 pad picture from the same movie
     (file 19), resized into the Xbox one's rectangle. Switch: the Xbox pad's own shape recoloured
     dark grey with light lines, in the look of a Pro Controller.
   - **"LS" and "RS"** under the stick dials on the practice rink. These are RenderWare textures
     (`cacherender.big` `rendering/controllervis/texlib_0.rx2`, LZX-packed: `scripts/lzx.py`),
     which the engine streams itself, so no APT hook sees them. SDK patch 0022 lets the title look
     at each texture as the GPU loads it, and the two labels are swapped there. PlayStation reads
     "L" and "R" (the game's own letters, moved to the middle), as its stick buttons do. Switch
     keeps "LS" and "RS", as its stick buttons do.

4. **The Game Manual's controls pages** (2026-12-18). Each page is one 1024x1024 DXT5 picture
   (`nocache.big` `fe/ion/artassets/ingamemanual/<language>/xenon/igm_NN.big`, 28 pages in 7
   languages) with the Xbox icons drawn in: black with white letters in the tables, white with
   blue letters in the blue notes. `scripts/manual_prompts.py` finds them (solid blobs of icon
   size, compared with the game's own icons on the English pages; the sticks, the D-pad and bold
   letters in the text are left alone) and redraws each one in place: the cross, circle, square
   and triangle, L1/R1/L2/R2 and the Create mark (Switch: the game's own B/A/Y/X letters swapped by
   place, L/R/ZL/ZR and -), the word "BACK" under the Back icon erased. 520 icons on 13 pages in
   every language (igm_03-igm_15, and igm_22/23, two feature pages the manual's page cycle doesn't
   show). A page is 1 MB, so its entries are sparse: only the 16-byte chunks that change, with
   the game's bytes beside them (about 300 KB in each boot-art file for all 91 pages).

## The test list

The **Route** column gives the walk that reached each screen.

| Screen | What shows | Route | PlayStation (2026-12-16) |
|---|---|---|---|
| Title | "PRESS START" picture | `boot-to-title.txt` | "PRESS OPTIONS" (2026-12-17; Switch: "PRESS +") |
| Autosave popup | A on Okay | `prompts.txt` | Cross |
| Main menu, PLAY menu | Back (Game Manual), LT/RT, RS (Scroll Text), X (Redeem Coins) | `prompts.txt` | Create, L2/R2, R, square |
| Select Teams, Select Jerseys | Help, Advance, Random Team / League, RB (Custom AI), LS (Change Jerseys / Select Sides), Back | `prompts.txt` | All PlayStation. The controller picture is a DualShock (2026-12-17; Switch: a dark Pro-style pad) |
| Game settings, View Lines | Help, Advance, Back, Restore Defaults | `mode-create-pro.txt` | PlayStation |
| Loading: What's New, Starting Lineups | LT/RT, "Press START" | `prompts.txt`, `mode-training.txt` | L2/R2, "Press OPTIONS" |
| Pause menu | A, LT/RT, LB/RB, B (Game Stats) | `prompts.txt` | PlayStation |
| Be a GM: team pick, popups, calendar, hub | A, B, X, Y, LB/RB, LT/RT, Help, Use Phone | `mode-be-a-gm.txt` | PlayStation |
| On-screen keyboard | B Esc, Y Caps, LB Shift, RT Space, Back, Start (Done), R3 (Clear) | `mode-be-a-gm.txt`, `mode-create-pro.txt` | PlayStation |
| Create Pro / Be a Pro: bio, editor, expectations, growth, coach, hub | Help, Advance, Apply, RB Rotate, Y, LT/RT, Expand | `mode-create-pro.txt` | PlayStation |
| Practice: menus, player pick | Help, Y (Randomize), L3 (Sort) | `mode-training.txt` | PlayStation |
| Practice rink | "LS" / "RS" under the stick dials | `mode-training.txt` | L / R (2026-12-17) |
| Fight HUD | LS (Push/Pull), RT (Dodge/Lean Back), RS (Punch) | `fight.txt` | L, R2, R |
| Live play | No prompts seen | `match.txt`, `fight.txt` | |
| The other modes: menus, saves, keyboard, calendar, hub, settings, Select Team(s), View Lines | Help, Advance, Back, Substitute / Swap Teams, Begin Mode, Toggle Pools, Change Scenario / Venue, Download Moment, Play/Simulate, Restore Defaults, Refresh | `modes.ps1` (live-the-life, season, playoffs, tournament, battle-cup, nhl94, winter-classic, moments-live) | PlayStation (2026-12-18) |
| Modes' Starting Lineups | Position Lock, Reset To Defaults, R3 (Strategies), LB / RB lines, the controller picture | `modes.ps1` (season) | PlayStation; the picture was an Xbox pad (its own copy, `cache.big` `nhlcontrollers.big` 16), a DualShock since 2026-12-18 |
| Instant Replay (pause menu) | LT/RT, A, LB/RB (Free Roam Cam), sticks, B (Save), Back (Hide), X (Set Marker), Y (Edit Clip), L3 (Take Photo) | `prompts-replay.txt` | PlayStation (2026-12-18) |
| Post-game: Game Awards, Game Stats, Rematch, post-game menu | Help, Advance, Game Stats, A | `match-full-end.txt` | PlayStation (2026-12-18) |
| Game Manual | Help bar: Help, Back, LT/RT (Page Filter), A (Table of Contents); the controls pages' icons | `prompts-manual.txt`, `prompts-manual-styles.txt` | All PlayStation (help bar 2026-12-18; the pages' icons redrawn 2026-12-18, switched live Xbox / PlayStation / Switch on pages 3-15) |
| Shootouts | Not reached offline: the only route is online | | Not checked |

Captures: `20261216-034459-prompts-ps`, `-034950-mode-be-a-gm`, `-035727-mode-create-pro`,
`-040718-mode-training`, `-041218-prompts-fight`, `-044205-mode-training` (Press OPTIONS).
The pictures: `20261217-160435-title-playstation`, `-160544-title-switch`,
`-160712-teams-playstation`, `-160933-teams-switch`, `-162007-mode-training` (L / R),
`-165554-sticks-switch` (on the rink, switched PlayStation, Switch, PlayStation, Xbox: 12 textures
rewritten each time, the labels followed). 2026-12-18: `20261218-110424` to `-114812`
(`mode-*`, the eight modes), `-115311-prompts-replays-ps`, `-120415-prompts-endgame-ps`,
`-125414-prompts-replayhelp-ps` (Instant Replay), `-133208-mode-season` (the lineup pad, fixed),
`-134235-prompts-manual2-ps` (the manual pages), and `-130646-prompts-live-title-teams` (switched
live on the title and Select Teams: both followed). 2026-12-18, later (branch `claude/m4-pad-prompts-85bd4a`): `20261218-215328-manual-styles` (the manual's pages 3-15 switched Xbox, PlayStation, Switch and back on each, and pages loaded with a style set), and a Switch walk: `-215931-prompts-switch`, `-221335-prompts-replay-switch`, `-221813-mode-be-a-gm`, `-222550-mode-create-pro`, `-223541-mode-training` (all Switch; `-220357-prompts-fight-switch` had no fight). Not checked yet: the title in the other
languages in the game (checked in the preview sheet only). Not reachable offline: shootouts, and
the online lobby, whose `room.big` has its own Xbox pad picture.

By hand, 2026-12-19 (the user, a DualSense and an Xbox pad, Button prompts on Automatic): the
prompts followed whichever pad was pressed on the title, the front end, loading, pause and the
Game Manual, right after leaving a screen too, with no crash (15 switches). One switch found a
texture the game had unloaded and skipped it ("14 textures rewritten, 1 unloaded"), the path
behind the 12-16 crash. Switch Pro: no pad here; the check is in M6.

## Checking it again

```powershell
.\scripts\autoplay.ps1 -StepsFile scripts\routes\prompts.txt -Label prompts-ps -Background -Extra '--nhllegacy.button_prompts=playstation'
```

```powershell
pwsh -NoProfile -Command "& .\scripts\modes.ps1 -Modes be-a-gm,create-pro,training -Extra '--nhllegacy.button_prompts=playstation'"
```

The manual's pages, each style in turn (no flag: the route sets the style itself):

```powershell
.\scripts\autoplay.ps1 -StepsFile scripts\routes\prompts-manual-styles.txt -Label manual-styles -Background -Visible
```

```powershell
python scripts\manual_prompts.py --preview out\manual-preview
```

Live switching without a pad: `--nhllegacy.menu_script='wait 60;pad ps;wait 10;pad switch;wait 10;pad'`
switches as if that pad was used. The log says `button prompts: PlayStation (N textures
rewritten, M unloaded)` at each switch.
