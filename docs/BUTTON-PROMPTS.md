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
| Shootouts | Not reached offline: the only route is online | | Not checked |

Captures: `20261216-034459-prompts-ps`, `-034950-mode-be-a-gm`, `-035727-mode-create-pro`,
`-040718-mode-training`, `-041218-prompts-fight`, `-044205-mode-training` (Press OPTIONS).
The pictures: `20261217-160435-title-playstation`, `-160544-title-switch`,
`-160712-teams-playstation`, `-160933-teams-switch`, `-162007-mode-training` (L / R),
`-165554-sticks-switch` (on the rink, switched PlayStation, Switch, PlayStation, Xbox: 12 textures
rewritten each time, the labels followed). Not checked yet: a switch while the title or the
Select Teams pad is on screen, and the title in the other languages in the game (they were
checked in the preview sheet only).

## Checking it again

```powershell
.\scripts\autoplay.ps1 -StepsFile scripts\routes\prompts.txt -Label prompts-ps -Background -Extra '--nhllegacy.button_prompts=playstation'
```

```powershell
pwsh -NoProfile -Command "& .\scripts\modes.ps1 -Modes be-a-gm,create-pro,training -Extra '--nhllegacy.button_prompts=playstation'"
```

Live switching without a pad: `--nhllegacy.menu_script='wait 60;pad ps;wait 10;pad switch;wait 10;pad'`
switches as if that pad was used. The log says `button prompts: PlayStation (N textures
rewritten, M unloaded)` at each switch.
