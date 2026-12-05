# Recomp opportunities: master list

Built 2026-12-04 from RecompLauncher's live catalog (2,720 entries) and GitHub activity for the closest competitors. The full list of 258 titles is in [recomp-opportunities.csv](recomp-opportunities.csv).

## How it's scored

- **Demand (1–5):** my estimate of each game's popularity and cult following. This is a judgement call, not data. It is weighted steeply (5 counts about 3× more than 3).
- **Field gap (0–1):** how weak the best existing project is: its stars on a log scale, adjusted down for 0.x/alpha versions, stale repos (no push in 150+ days) and ended or paused projects. 1.0 means no project exists.
- **Penalties:** ×0.45 if the game already has an official PC release, ×0.45 Pokémon, ×0.65 current-gen Nintendo, ×0.8 recent Sony. A small bonus is added when 3+ weak projects split the field.
- **Effort** (feeds into the score): Low = N64/SNES/GBA (mature tooling); Med = GC/Wii/Xbox/PS1/DS; High = 360/PS2/PSP/3DS/Wii U/Switch; Very high = PS3/PS4/PS5/Xbox One.
- **Score** = demand × field gap × penalties × effort factor, out of 100.

Caveats: stars measure a project's visibility, not its quality. Almost every competing repo has been pushed in the last two months, so "weak" means early or small, not dead. Titles that already have an official PC release mostly sit near the bottom.

**Legend:** ⚠️ legal risk · 🏈 sports title

## Tier S: big game, open or nearly open field

| # | Score | Game | Platform | Effort | Projects / best existing | Notes |
|---|---|---|---|---|---|---|
| 1 | 90 | **Super Mario Galaxy 2** | Wii | Med | 0 / — none — | No project at all. Galaxy 1's only port (Nebula, 688★) is still in beta, so this is wide open. Same engine as Galaxy 1, so Nebula's work shows the way. |
| 2 | 76 | **Yoshi's Island** | SNES | Low | 3 / Super Mario World 2: Yoshi's Island (15★, v0.2.4) | Three small SNES recomps, best 15★ at v0.2. Super FX 2 chip makes it harder than a normal SNES game, which is likely why nobody has nailed it. |
| 3 | 75 | **NCAA Football 14** 🏈 | Xbox 360 | High | 0 / — none — | No project; the only NCAA football entry is a 3★ NCAA 06 Xbox recomp. Enormous, long-running fan demand. Xbox 360, so XenonRecomp-style tooling. EA is less aggressive than Nintendo. |
| 4 | 70 | **Advance Wars** | GBA | Low | 0 / — none — | Nothing for any game in the series (GBA, DS). GBA is low effort. |
| 5 | 70 | **Super Mario Kart** | SNES | Low | 1 / Super Mario Kart Recomp (6★, v0.2.1) | One 6★ SNES recomp at v0.2. Low effort (DSP-1 chip aside). |
| 6 | 70 | **Super Mario RPG (SNES)** | SNES | Low | 1 / SuperMarioRPGSNESRecomp (24★, v0.0.5) | SNES recomp at 24★, v0.0.5; Switch remake recomp at 53★. SA-1 chip. |
| 7 | 69 | **Metroid Prime (GC original)** | GameCube | Med | 1 / PrimedGun 2.0 (38★, v2.0.0-beta.9) | Only a 38★ GameCube beta; the 383★ project targets the Switch Remaster instead. The GC original (and Prime 2, see below) are open. |
| 8 | 69 | **Mario Kart: Double Dash!!** | GameCube | Med | 3 / MKDD-NX: Mario Kart: Double Dash!! (51★, v2.0.8) | Three projects, best 51★; the GameCube entries look like repackaged builds. No real native port of a top-5 Nintendo racer. |
| 9 | 65 | **Mario Party 1-3** | N64 | Low | 3 / Mario Party: Recompiled (52★, v0.2.51) | Three N64 projects, best 52★ at v0.2. N64Recomp tooling makes these low effort. |


## Tier A: strong opportunities

| # | Score | Game | Platform | Effort | Projects / best existing | Notes |
|---|---|---|---|---|---|---|
| 10 | 63 | **Pikmin 2** | GameCube | Med | 0 / — none — | Nothing. Pikmin 1 (Open Nectar, 337★) shows the GC path. Pikmin 2 is the fan favourite of the series. |
| 11 | 63 | **Metroid Prime 2: Echoes** | GameCube | Med | 0 / — none — | Nothing. Pair with a proper GC Prime 1 port for a trilogy play. |
| 12 | 63 | **Wii Sports / Resort** 🏈 | Wii | Med | 0 / — none — | Nothing. Motion controls need a gyro/mouse scheme, but it's one of the best-selling games ever. |
| 13 | 63 | **ESPN NFL 2K5** 🏈 | Xbox | Med | 0 / — none — | Nothing. Cult-classic football game, still played on modded Xbox/PS2. Xbox = medium effort and fits your sports lane. |
| 14 | 63 | **NCAA Football (PS2/Xbox era)** 🏈 | Xbox | Med | 1 / NCAA Football 06 XBE Recomp (3★, v0.2.0-beta) | One 3★ Xbox recomp of NCAA 06. NCAA 2005-06 on Xbox is a medium-effort path to the same audience as NCAA 14. |
| 15 | 59 | **WWF No Mercy** 🏈 | N64 | Low | 1 / No Mercy Recomp (58★, v0.3.2) | One 58★ N64 recomp at v0.3. Still the most-loved wrestling game; N64 = low effort. |
| 16 | 58 | **God of War II** | PS2 | High | 2 / God of War II Recomp (HD) (117★, no release) | PS3 HD recomps at 117★ and 42★, both v0.1. The PS2 original is untouched; GoW 1 (PS2) already has a 299★ native port, a model to follow. |
| 17 | 58 | **Banjo-Tooie** | N64 | Low | 4 / Banjo-Tooie Port (115★, v0.1.0-alpha.5) | Four projects, best 115★ alpha; crashes from missing functions and Terrydactyland FPS issues. Banjo-Kazooie: Recompiled (2.2k★) proves the demand. |
| 18 | 55 | **Metal Gear Solid 4** | PS3 | Very high | 0 / — none — | No project. PS3 recomp is the hardest tier (Cell SPUs), so huge payoff, huge effort. Check whether Konami has announced an official PC release before starting. |
| 19 | 54 | **Skyward Sword** | Wii | Med | 2 / Skyward Recomp (52★, v0.8.6) | Switch HD recomp at 52★; the Wii original is untouched. |
| 20 | 53 | **Paper Mario: TTYD (GC)** | GameCube | Med | 1 / Paper Cut (196★, v0.6.0) | Paper Cut, 196★ v0.6.0, 28 open issues including crashes when a battle starts. |
| 21 | 53 | **Super Smash Bros. Brawl** | Wii | Med | 3 / Brawl Recompiled (252★, v0.5.3) | Brawl Recompiled 252★ v0.5.3, 41 open issues. The competitive community lives on Project+/Dolphin, so you'd need netplay to win them over. |
| 22 | 52 | **Animal Crossing: New Leaf** | 3DS | High | 0 / — none — | Nothing. The GC game and New Horizons are covered; New Leaf (best-selling 3DS game in Japan) isn't. |
| 23 | 52 | **Pikmin 3** | Wii U | High | 0 / — none — | Nothing (Wii U, also Switch Deluxe). |
| 24 | 52 | **Rock Band 2/3** | Xbox 360 | High | 0 / — none — | Only Beatles (27★) and Green Day (6★) editions exist. Needs instrument and DLC support, but the music-game crowd is huge. |
| 25 | 52 | **Metal Gear Solid: Peace Walker** | PSP | High | 0 / — none — | Nothing. PSP recomp tooling is maturing (several PSP entries exist). Check for an official PC release first. |
| 26 | 52 | **Fire Emblem Awakening** | 3DS | High | 1 / ExaltDS (24★, v0.1.6) | One 24★ 3DS recomp at v0.1.6. |
| 27 | 52 | **Mario Kart DS** | DS | Med | 2 / mkds-android (61★, v0.52) | Only an Android-focused build (61★). |
| 28 | 50 | **Super Mario World** | SNES | Low | 4 / Super Mario World (snesrev) (655★, v0.1) | The best port (snesrev, 655★) hasn't been pushed since January 2024; the others are small. Low effort. |
| 29 | 50 | **Mario Party 4-7** | GameCube | Med | 3 / Party Board (94★, v0.21.1) | Three projects, best 94★. GC. |
| 30 | 50 | **New Super Mario Bros. (DS)** | DS | Med | 1 / NSMB DS Vanilla+ (33★, vnative-v1.7) |  |
| 31 | 49 | **Donkey Kong Country 2** | SNES | Low | 3 / DKC2Recomp (207★, v0.0.8) | Three projects, best 207★ at v0.0.8. |
| 32 | 48 | **SSX 3** 🏈 | Xbox | Med | 4 / SSX3-recomp (117★, v0.2.8) | Four projects, best 117★ v0.2.8. |


## Tier B: worthwhile, but niche or with a real competitor

| # | Score | Game | Platform | Effort | Projects / best existing | Notes |
|---|---|---|---|---|---|---|
| 33 | 46 | **Super Metroid** | SNES | Low | 4 / Super Metroid Launcher (218★, v1.0.1) |  |
| 34 | 45 | **Pokémon FireRed/LeafGreen** ⚠️ Very high (Pokémon) | GBA | Low | 0 / — none — | Nothing, but expect a fast takedown. Pokémon carries the highest legal risk of anything here. |
| 35 | 45 | **NBA Street Vol. 2** 🏈 | PS2 | High | 1 / Streetball Revival (51★, v0.1.9-beta) | One 51★ beta; V3 at 40★. Your sports lane; PS2/Xbox/GC versions exist, so take the Xbox or GC route. |
| 36 | 44 | **EarthBound** | SNES | Low | 2 / Phase Distorter (160★, v0.5) |  |
| 37 | 44 | **Kirby 64** | N64 | Low | 0 / — none — |  |
| 38 | 44 | **Super Punch-Out!!** 🏈 | SNES | Low | 0 / — none — |  |
| 39 | 44 | **Golden Sun: The Lost Age** | GBA | Low | 0 / — none — |  |
| 40 | 44 | **Kirby Super Star** | SNES | Low | 1 / Kirby Super Star (5★, v0.1.7) |  |
| 41 | 44 | **Mario Golf (N64)** 🏈 | N64 | Low | 1 / Mario Golf Recomp (10★, v0.1.79) | One 10★ recomp at v0.1.79. |
| 42 | 44 | **NBA Hangtime** 🏈 | N64 | Low | 1 / HangtimeRecomp (11★, v0.1.1) | One 11★ N64 recomp at v0.1. Your lane, and close to NBA Jam. |
| 43 | 44 | **WarioWare (GBA)** | GBA | Low | 1 / WarioWare: Twisted! Recomp (31★, v0.0.2) |  |
| 44 | 44 | **Mario Tennis (N64)** 🏈 | N64 | Low | 1 / Mario Tennis: Recompiled (22★, v0.3.2) |  |
| 45 | 44 | **San Francisco Rush 2049** 🏈 | N64 | Low | 2 / San Francisco Rush 2049: Recompiled (22★, v0.1.82) |  |
| 46 | 43 | **Gears of War 3** | Xbox 360 | High | 4 / Gears of War 3 Recomp (89★, v0.3.1) | Four projects, best 89★ v0.3. Gears 2 is at 206★. Never on PC. |
| 47 | 43 | **Donkey Kong Country** | SNES | Low | 3 / DKC1 Recomp (314★, v0.0.17) |  |
| 48 | 43 | **Mega Man Legends** | PS1 | Med | 3 / Mega Man Legends Recompiled (20★, v0.3.8) |  |
| 49 | 42 | **Fire Emblem (GBA)** | GBA | Low | 2 / Fire Emblem: The Sacred Stones Recomp (33★, v0.1.20) |  |
| 50 | 41 | **F-Zero GX** | GameCube | Med | 1 / F-ZERO GLINUX (145★, v0.9.5) | One 145★ Linux-first build at v0.9.5. |
| 51 | 40 | **Pokémon Black/White (1&2)** ⚠️ Very high (Pokémon) | DS | Med | 0 / — none — | One 150★ project (Eidos) at v0.2. Pokémon legal risk. |
| 52 | 40 | **Pokémon HeartGold/SoulSilver** ⚠️ Very high (Pokémon) | DS | Med | 3 / SoulSilver Recomp (147★, v0.4.2) |  |
| 53 | 40 | **Pokémon Red/Blue/Yellow** ⚠️ Very high (Pokémon) | GBC | Low | 1 / Pokemon Yellow (0★, v1.0.1) |  |
| 54 | 40 | **SmackDown! Here Comes the Pain** 🏈 | PS2 | High | 1 / HCTP Recompiled (80★, v0.3.7) | One 80★ PS2 recomp at v0.3.7. |
| 55 | 40 | **Mario & Luigi: Bowser's Inside Story** | DS | Med | 0 / — none — |  |
| 56 | 40 | **Professor Layton (DS)** | DS | Med | 0 / — none — |  |
| 57 | 40 | **Mario Golf: Toadstool Tour** 🏈 | GameCube | Med | 0 / — none — | Nothing. |
| 58 | 40 | **Mario Superstar Baseball** 🏈 | GameCube | Med | 0 / — none — | Nothing. |
| 59 | 40 | **Star Fox Adventures** | GameCube | Med | 0 / — none — |  |
| 60 | 40 | **Viewtiful Joe** | GameCube | Med | 0 / — none — |  |
| 61 | 40 | **Muramasa** | Wii | Med | 0 / — none — |  |
| 62 | 40 | **GoldenEye 007 (Wii)** | Wii | Med | 0 / — none — |  |
| 63 | 40 | **NFL Street** 🏈 | Xbox | Med | 0 / — none — |  |
| 64 | 40 | **Digimon World** | PS1 | Med | 1 / Digimon World Recomp (6★, v0.7.0) |  |
| 65 | 40 | **MK Deception/Armageddon** | Xbox | Med | 1 / Mortal Kombat: Armageddon (13★, v0.2.1) |  |
| 66 | 40 | **MechAssault** | Xbox | Med | 2 / MechAssault 2 PC (21★, v0.1.0) |  |
| 67 | 40 | **Mario & Luigi: Superstar Saga** | GBA | Low | 1 / SuperSaga (11★, v1.7.1) |  |
| 68 | 39 | **NFL Blitz (N64/arcade)** 🏈 | GameCube | Med | 3 / NFL Blitz 2003 PC (8★, v1.1.1) | Three projects, all under 10★. Your lane. |
| 69 | 38 | **God of War (PS2)** | PS2 | High | 2 / God of War Native PC (299★, v0.6.1) |  |
| 70 | 38 | **Halo 5: Guardians** | Xbox One | Very high | 0 / — none — | Nothing, but Xbox One recomp tooling barely exists. Very high effort. |
| 71 | 38 | **LittleBigPlanet 1/2** | PS3 | Very high | 0 / — none — | Nothing (only LBP3 on PS4, 128★). Servers are gone, so a native port with user levels would be loved. PS3 = very high effort. |
| 72 | 38 | **Vagrant Story** | PS1 | Med | 2 / Vagrant Story Recompiled (32★, v0.1.11) |  |
| 73 | 38 | **Metroid: Zero Mission** | GBA | Low | 2 / MetroZero (24★, v1.6.1) |  |
| 74 | 37 | **SSX Tricky** 🏈 | Xbox | Med | 1 / OpenTricky (198★, v0.1.6) |  |
| 75 | 37 | **New Super Mario Bros. Wii** | Wii | Med | 3 / NSMB Wii Recompiled (263★, v0.5.0) |  |
| 76 | 37 | **Midnight Club 3** | Xbox | Med | 3 / Midnight Club 3 Android (52★, v0.2.0) |  |
| 77 | 37 | **Metroid Fusion** | GBA | Low | 2 / MetroFuse (26★, v1.10.1) |  |
| 78 | 36 | **Skate / Skate 2** 🏈 | Xbox 360 | High | 4 / Skate 2 Rust Port (164★, v0.3.6) |  |
| 79 | 36 | **Conker's Bad Fur Day** | N64 | Low | 5 / Conker's Bad Fur Day: Recompiled (357★, v0.1.7) | Five projects, best 357★ at v0.1.7. |
| 80 | 36 | **Mother 3** | GBA | Low | 1 / Mother 3 Recomp (138★, v1.0.8) |  |
| 81 | 36 | **NHL Hitz Pro** 🏈 | Xbox | Med | 1 / NHL Hitz Pro Recomp (8★, v1.1.2) | 8★, same dev as Hitz 20-03. Your lane. |
| 82 | 36 | **NHL Hitz 20-03** 🏈 | Xbox | Med | 1 / NHL Hitz 20-03 Recomp (9★, v1.0.3) | 9★, single-dev mass-port. Your lane. |
| 83 | 36 | **Punch-Out!! (Wii)** 🏈 | Wii | Med | 2 / Punch-Drunk: Punch-Out (Wii) Recomp (14★, v1.1.0) |  |
| 84 | 36 | **1080° Snowboarding** 🏈 | N64 | Low | 1 / 1080° Snowboarding: Recompiled (32★, v1.2.4) |  |
| 85 | 35 | **Spider-Man 2 (console)** | Xbox | Med | 2 / Spider-Man 2 Recomp (66★, no release) |  |


## Tier C: crowded or weaker demand

| # | Score | Game | Platform | Effort | Projects / best existing | Notes |
|---|---|---|---|---|---|---|
| 86 | 34 | **Pokémon X/Y** ⚠️ Very high (Pokémon) | 3DS | High | 0 / — none — | Nothing. Pokémon legal risk. |
| 87 | 34 | **MLB The Show** ⚠️ Elevated (recent Sony) 🏈 | Switch | High | 1 / Fastball: MLB The Show 26 for PC (62★, v0.2.1) |  |
| 88 | 34 | **Splatoon 3** ⚠️ High (current Nintendo) | Switch | High | 0 / — none — |  |
| 89 | 34 | **Fire Emblem: Three Houses** ⚠️ High (current Nintendo) | Switch | High | 1 / FE3H Recomp (5★, v0.2.9) |  |
| 90 | 34 | **Mario Party Superstars** ⚠️ High (current Nintendo) | Switch | High | 2 / MPS Recomp (17★, v0.2.4) |  |
| 91 | 33 | **Jet Set Radio Future** | Xbox | Med | 3 / JSRF Unleashed (336★, v0.6.10) | Three projects, best 336★ v0.6.10. |
| 92 | 33 | **Tomodachi Life (3DS)** | 3DS | High | 0 / — none — |  |
| 93 | 33 | **Bravely Default** | 3DS | High | 0 / — none — |  |
| 94 | 33 | **Super Mario Maker (Wii U)** | Wii U | High | 0 / — none — |  |
| 95 | 33 | **SOCOM II** | PS2 | High | 0 / — none — |  |
| 96 | 33 | **Battlefield: Bad Company** | Xbox 360 | High | 1 / Bad Company Recomp (33★, no release) |  |
| 97 | 32 | **Super Smash Bros. Melee** | GameCube | Med | 3 / melee-pc (623★, v0.4.2) |  |
| 98 | 32 | **Pokémon Diamond/Pearl/Platinum** ⚠️ Very high (Pokémon) | DS | Med | 1 / Lake Trio (32★, v2.5.1-B) |  |
| 99 | 32 | **TimeSplitters 2** | PS2 | High | 3 / TimeSplitters 2 Native PC Port (105★, v1.5.0) |  |
| 100 | 32 | **Tekken 3** | PS1 | Med | 3 / Tekken 3 Expanded (173★, v1.5.1) |  |
| 101 | 32 | **Kirby Air Ride** | GameCube | Med | 1 / Kirby Air Ride: Recompiled (31★, v1.3.1) |  |
| 102 | 31 | **The Wind Waker (GC)** | GameCube | Med | 1 / BlueWake (706★, v0.13.0) |  |
| 103 | 31 | **Gears of War 2** | Xbox 360 | High | 2 / Gears of War 2 PC Port (206★, v0.4.13) |  |
| 104 | 31 | **Splatoon 2** ⚠️ High (current Nintendo) | Switch | High | 1 / Sploon2recomp (15★, v1.0.5) |  |
| 105 | 31 | **Ape Escape** | PS1 | Med | 3 / ApeEscapeRecomp (111★, v0.5.11) |  |
| 106 | 31 | **Star Fox (SNES)** | SNES | Low | 1 / Star Fox Enhanced (161★, v0.0.8.8.3) |  |
| 107 | 30 | **Pokémon Sword/Shield** ⚠️ Very high (Pokémon) | Switch | High | 1 / SwSh Recomp (17★, v1.0.1) |  |
| 108 | 30 | **Dark Cloud 2** | PS2 | High | 1 / Chronicle Two (61★, no release) |  |
| 109 | 30 | **Luigi's Mansion: Dark Moon** | 3DS | High | 1 / Luigi's Mansion 2 Recompiled (17★, v1.0.6) |  |
| 110 | 30 | **Guitar Hero: Warriors of Rock** | Xbox 360 | High | 4 / Guitar Hero: Warriors of Rock Recomp (57★, v1.1.0) |  |
| 111 | 30 | **Crimson Skies: High Road** | Xbox | Med | 3 / Crimson Skies High Road to Revenge (54★, v1.18.1) |  |
| 112 | 29 | **Super Smash Bros. Ultimate** ⚠️ High (current Nintendo) | Switch | High | 4 / OpenSmash Ultimate (645★, vruntime-6de107) |  |
| 113 | 29 | **GoldenEye 007 (N64)** | N64 | Low | 5 / Project Midas (466★, v1.0.2b) |  |
| 114 | 29 | **Mario Kart 7** | 3DS | High | 1 / Mario Kart 7 Recompiled (113★, v1.1.3) |  |
| 115 | 29 | **Wave Race 64** 🏈 | N64 | Low | 5 / Wave Race 64: Recompiled (182★, v0.4.0-macos.3) |  |
| 116 | 28 | **Ratchet & Clank (PS2 trilogy)** | PS2 | High | 7 / rac-rs (308★, v0.5.1) |  |
| 117 | 28 | **GTA: Liberty City Stories** | PSP | High | 5 / LCS Recomp (320★, v0.1.6) |  |
| 118 | 28 | **Xenogears** | PS1 | Med | 6 / Weltall (237★, v1.0.5) |  |
| 119 | 28 | **Diddy Kong Racing** | N64 | Low | 3 / DKR-R (279★, vVersion1.0.17) |  |
| 120 | 28 | **Twisted Metal: Black** | PS2 | High | 1 / TMB_Recomp (54★, v0.8.1) |  |
| 121 | 28 | **Fight Night Round 3** 🏈 | Xbox 360 | High | 2 / Fight Night Round 3 Recomp (24★, v1.0.5) |  |
| 122 | 28 | **Parasite Eve** | PS1 | Med | 6 / Parasite Eve HD Remaster (206★, no release) |  |
| 123 | 28 | **Metroid Prime 3: Corruption** | Wii | Med | 1 / Metroid Prime 3: Corruption PC (114★, v0.1.8) |  |
| 124 | 28 | **Burnout 2** | Xbox | Med | 1 / Burnout 2: Point of Impact — Static Recompilation (53★, v1.16.0) |  |
| 125 | 27 | **Pokémon Scarlet/Violet** ⚠️ Very high (Pokémon) | Switch | High | 2 / PokiNative (71★, v0.4.7) |  |
| 126 | 27 | **Syphon Filter** | PS1 | Med | 4 / Syphon Filter PC (162★, v0.2.0-beta.4) |  |
| 127 | 27 | **Golden Sun** | GBA | Low | 1 / GSRecomp (177★, v0.9.3) |  |
| 128 | 26 | **Mario Kart 8 Deluxe** ⚠️ High (current Nintendo) | Switch | High | 3 / MK8-online (345★, v0.6.5) |  |
| 129 | 26 | **A Link Between Worlds** | 3DS | High | 2 / A Link Between Worlds PC Port (315★, v0.2.27) |  |
| 130 | 26 | **Sly Cooper trilogy** | PS2 | High | 4 / Project Cane (412★, vdecompilation) |  |
| 131 | 26 | **Gran Turismo 1/2** | PS1 | Med | 2 / Gran Turismo 2 PC, VR & Browser (229★, v1.1.1) |  |
| 132 | 26 | **Monster Hunter Freedom Unite** | PSP | High | 4 / MHForever (111★, v0.13.2) |  |
| 133 | 26 | **Phantom Hourglass / Spirit Tracks** | DS | Med | 2 / Phantom Hourglass Recomp (144★, v0.4.7) |  |
| 134 | 26 | **Monster Hunter Tri** | Wii | Med | 2 / OceanTri Recomp (66★, v1.6.5) |  |
| 135 | 26 | **Jet Force Gemini** | N64 | Low | 2 / Jet Force Gemini Recomp (96★, v1.5.1) |  |
| 136 | 25 | **Super Mario 3D Land** | 3DS | High | 1 / Super Mario 3D Land Recompiled (171★, v1.1.10) |  |
| 137 | 25 | **Kid Icarus: Uprising** | 3DS | High | 3 / Kid Icarus: Uprising Recompiled (122★, v0.3.6) |  |
| 138 | 24 | **Luigi's Mansion 3** ⚠️ High (current Nintendo) | Switch | High | 1 / Hotel Luigi (119★, v0.2.24) |  |
| 139 | 24 | **Kirby and the Forgotten Land** ⚠️ High (current Nintendo) | Switch 2 | High | 2 / Inhale (115★, v0.8.2) |  |
| 140 | 24 | **Def Jam: Fight for NY** | Xbox | Med | 3 / Def Jam FFNY Recomp (298★, v1.3.1) |  |
| 141 | 24 | **Perfect Dark** | N64 | Low | 5 / Perfect Dark Port (2129★, vci-dev-build) |  |
| 142 | 24 | **Heavenly Sword** | PS3 | Very high | 0 / — none — |  |
| 143 | 24 | **MotorStorm** | PS3 | Very high | 0 / — none — |  |
| 144 | 24 | **Donkey Kong Country Returns** | Switch | High | 1 / Country-Box (49★, v1.0.5) |  |
| 145 | 24 | **Kirby's Return to Dream Land** | Wii | Med | 2 / Kirby Wii Recomp (190★, vkirby) |  |
| 146 | 23 | **Pokémon Ruby/Sapphire/Emerald** ⚠️ Very high (Pokémon) | GBA | Low | 1 / Bravely Emerald (138★, v1.0.3) |  |
| 147 | 23 | **Pokémon Sun/Moon/Ultra** ⚠️ Very high (Pokémon) | 3DS | High | 0 / — none — |  |
| 148 | 23 | **Pokémon ORAS** ⚠️ Very high (Pokémon) | 3DS | High | 0 / — none — |  |
| 149 | 23 | **Super Mario 3D World + Bowser's Fury** ⚠️ High (current Nintendo) | Switch | High | 3 / Super3D (170★, v0.4.1) |  |
| 150 | 23 | **Dissidia Final Fantasy** | PSP | High | 1 / Dissidia012-PC (117★, v0.9.1) |  |
| 151 | 23 | **F-Zero (SNES)** | SNES | Low | 2 / FZeroSNESRecomp (128★, v2.1.2) |  |
| 152 | 23 | **Excitebike 64** 🏈 | N64 | Low | 0 / — none — |  |
| 153 | 23 | **Ready 2 Rumble Boxing** 🏈 | N64 | Low | 0 / — none — |  |
| 154 | 22 | **Xenoblade Chronicles (1)** | Switch | High | 3 / Monado (248★, v20.0.0) |  |
| 155 | 22 | **Halo 2 (original Xbox)** | Xbox | Med | 2 / Halo 2 Decomp (114★, no release) |  |
| 156 | 22 | **Burnout 3: Takedown** | Xbox | Med | 4 / Takedawn (681★, v0.3.1) | Takedawn 682★ but v0.3.1 with 76 open issues (rendering bugs, damage-model bugs). |
| 157 | 22 | **Pikmin** | GameCube | Med | 1 / Open Nectar (337★, v1.4) |  |
| 158 | 22 | **Pikmin 4** ⚠️ High (current Nintendo) | Switch | High | 0 / — none — |  |
| 159 | 22 | **Ring Fit Adventure** ⚠️ High (current Nintendo) | Switch | High | 0 / — none — |  |
| 160 | 22 | **Mario Strikers: Battle League** ⚠️ High (current Nintendo) 🏈 | Switch | High | 1 / Strikers Recomp (17★, v0.2.3) |  |
| 161 | 22 | **Dragon Quest VIII** | PS2 | High | 2 / DQ8 Recompiled (150★, v469d3cf) |  |
| 162 | 22 | **Crackdown** | Xbox 360 | High | 2 / Crackdown Recompiled (151★, v0.6.2) |  |
| 163 | 22 | **Eternal Darkness** | GameCube | Med | 1 / Eternal Darkness Recomp (228★, v0.9.6) |  |


## Sports lane (all sports titles, ranked)

Midway-style arcade sports and the big licensed sports games, pulled out separately. Most have no project or only a single-digit-star one.

| # | Score | Game | Platform | Effort | Projects / best existing | Notes |
|---|---|---|---|---|---|---|
| 3 | 75 | **NCAA Football 14** 🏈 | Xbox 360 | High | 0 / — none — | No project; the only NCAA football entry is a 3★ NCAA 06 Xbox recomp. Enormous, long-running fan demand. Xbox 360, so XenonRecomp-style tooling. EA is less aggressive than Nintendo. |
| 12 | 63 | **Wii Sports / Resort** 🏈 | Wii | Med | 0 / — none — | Nothing. Motion controls need a gyro/mouse scheme, but it's one of the best-selling games ever. |
| 13 | 63 | **ESPN NFL 2K5** 🏈 | Xbox | Med | 0 / — none — | Nothing. Cult-classic football game, still played on modded Xbox/PS2. Xbox = medium effort and fits your sports lane. |
| 14 | 63 | **NCAA Football (PS2/Xbox era)** 🏈 | Xbox | Med | 1 / NCAA Football 06 XBE Recomp (3★, v0.2.0-beta) | One 3★ Xbox recomp of NCAA 06. NCAA 2005-06 on Xbox is a medium-effort path to the same audience as NCAA 14. |
| 15 | 59 | **WWF No Mercy** 🏈 | N64 | Low | 1 / No Mercy Recomp (58★, v0.3.2) | One 58★ N64 recomp at v0.3. Still the most-loved wrestling game; N64 = low effort. |
| 32 | 48 | **SSX 3** 🏈 | Xbox | Med | 4 / SSX3-recomp (117★, v0.2.8) | Four projects, best 117★ v0.2.8. |
| 35 | 45 | **NBA Street Vol. 2** 🏈 | PS2 | High | 1 / Streetball Revival (51★, v0.1.9-beta) | One 51★ beta; V3 at 40★. Your sports lane; PS2/Xbox/GC versions exist, so take the Xbox or GC route. |
| 38 | 44 | **Super Punch-Out!!** 🏈 | SNES | Low | 0 / — none — |  |
| 41 | 44 | **Mario Golf (N64)** 🏈 | N64 | Low | 1 / Mario Golf Recomp (10★, v0.1.79) | One 10★ recomp at v0.1.79. |
| 42 | 44 | **NBA Hangtime** 🏈 | N64 | Low | 1 / HangtimeRecomp (11★, v0.1.1) | One 11★ N64 recomp at v0.1. Your lane, and close to NBA Jam. |
| 44 | 44 | **Mario Tennis (N64)** 🏈 | N64 | Low | 1 / Mario Tennis: Recompiled (22★, v0.3.2) |  |
| 45 | 44 | **San Francisco Rush 2049** 🏈 | N64 | Low | 2 / San Francisco Rush 2049: Recompiled (22★, v0.1.82) |  |
| 54 | 40 | **SmackDown! Here Comes the Pain** 🏈 | PS2 | High | 1 / HCTP Recompiled (80★, v0.3.7) | One 80★ PS2 recomp at v0.3.7. |
| 57 | 40 | **Mario Golf: Toadstool Tour** 🏈 | GameCube | Med | 0 / — none — | Nothing. |
| 58 | 40 | **Mario Superstar Baseball** 🏈 | GameCube | Med | 0 / — none — | Nothing. |
| 63 | 40 | **NFL Street** 🏈 | Xbox | Med | 0 / — none — |  |
| 68 | 39 | **NFL Blitz (N64/arcade)** 🏈 | GameCube | Med | 3 / NFL Blitz 2003 PC (8★, v1.1.1) | Three projects, all under 10★. Your lane. |
| 74 | 37 | **SSX Tricky** 🏈 | Xbox | Med | 1 / OpenTricky (198★, v0.1.6) |  |
| 78 | 36 | **Skate / Skate 2** 🏈 | Xbox 360 | High | 4 / Skate 2 Rust Port (164★, v0.3.6) |  |
| 81 | 36 | **NHL Hitz Pro** 🏈 | Xbox | Med | 1 / NHL Hitz Pro Recomp (8★, v1.1.2) | 8★, same dev as Hitz 20-03. Your lane. |
| 82 | 36 | **NHL Hitz 20-03** 🏈 | Xbox | Med | 1 / NHL Hitz 20-03 Recomp (9★, v1.0.3) | 9★, single-dev mass-port. Your lane. |
| 83 | 36 | **Punch-Out!! (Wii)** 🏈 | Wii | Med | 2 / Punch-Drunk: Punch-Out (Wii) Recomp (14★, v1.1.0) |  |
| 84 | 36 | **1080° Snowboarding** 🏈 | N64 | Low | 1 / 1080° Snowboarding: Recompiled (32★, v1.2.4) |  |
| 87 | 34 | **MLB The Show** ⚠️ Elevated (recent Sony) 🏈 | Switch | High | 1 / Fastball: MLB The Show 26 for PC (62★, v0.2.1) |  |
| 115 | 29 | **Wave Race 64** 🏈 | N64 | Low | 5 / Wave Race 64: Recompiled (182★, v0.4.0-macos.3) |  |
| 121 | 28 | **Fight Night Round 3** 🏈 | Xbox 360 | High | 2 / Fight Night Round 3 Recomp (24★, v1.0.5) |  |
| 152 | 23 | **Excitebike 64** 🏈 | N64 | Low | 0 / — none — |  |
| 153 | 23 | **Ready 2 Rumble Boxing** 🏈 | N64 | Low | 0 / — none — |  |
| 160 | 22 | **Mario Strikers: Battle League** ⚠️ High (current Nintendo) 🏈 | Switch | High | 1 / Strikers Recomp (17★, v0.2.3) |  |
| 167 | 21 | **Sega Soccer Slam** 🏈 | GameCube | Med | 0 / — none — |  |
| 186 | 17 | **Fight Night Champion** 🏈 | Xbox 360 | High | 1 / FNC Reborn (136★, v1.0) |  |
| 202 | 16 | **Mario Strikers Charged** 🏈 | Wii | Med | 1 / Recharged (243★, v1.2.2) |  |
| 220 | 13 | **Super Mario Strikers** 🏈 | GameCube | Med | 3 / Strikers (441★, v2.0.0) |  |
| 226 | 11 | **Mario Golf: Super Rush** ⚠️ High (current Nintendo) 🏈 | Switch | High | 0 / — none — |  |
| 258 | 0 | **Skate 3** 🏈 | Xbox 360 | High | 3 / Skate 3 Recomp (1861★, v2.1.0) |  |


## Tier D: already well served or already on PC

Not worth competing with unless you can clearly do better on quality: Animal Crossing: New Horizons (ACNHRecomp), Monster Hunter 4 Ultimate (Monster Hunter 4 Ultimate), Project Gotham Racing 2 (PGR2 Recomp), Sega Soccer Slam, A Link to the Past (Zelda3), Gran Turismo 7 (RyGT7), Luigi's Mansion (GC) (Luigi's Mansion Recomp), Forza Motorsport 2-4 (Forza Motorsport 4 Recompiled), Asura's Wrath (Asura's Wrath Recompiled), Harvest Moon 64 (Harvest Moon 64 Recomp), Pokémon Gold/Silver/Crystal (Gen2Recomped), Crash Team Racing (original) (CTR Native), God Hand (God Hand: Rearmed), Midnight Club: Los Angeles (mcla-recomp), Conker: Live & Reloaded (Conker: Recomped & Reloaded), Super Mario Sunshine (SMS Launcher), Silent Hill (PS1) (Silent Hill Decomp), Splatoon (Wii U) (SplatPC), Mortal Kombat: Shaolin Monks (OpenShao), Mario Kart Wii (Mario Kart WiiCompiled), Super Mario Galaxy (Nebula), Super Smash Bros. (N64) (BattleShip), Fight Night Champion (FNC Reborn), Pokémon Mystery Dungeon (SkyRecompiled), Super Paper Mario (New Super Paper Bros), Soulcalibur II (Ring Out), The Minish Cap (Project Picori), Panzer Dragoon Orta (Orta Recomp), Mystical Ninja Goemon (Goemon64 Recomp), Gran Turismo 5/6 (Gran Turismo 6 PC), Super Mario Maker 2 (SMM2 Recomp), Dragon Ball Z: Budokai Tenkaichi 3 (Tenkaichi 3 Decomp), GTA: Vice City Stories (Grand Theft Auto Vice City Stories), Metroid Prime Remastered (PrimeRecomp), Donkey Kong 64 (Donkey Kong 64: Recompiled), Paper Mario (N64) (PaperBoat), Resistance trilogy (Resistance: Fall of Man Recomp), Resident Evil Outbreak (RE: Outbreak), Mario Strikers Charged (Recharged), Blast Corps (Blast Corps: Recompiled), Mercenaries (Mercenaries Recompiled), God of War: Chains/Ghost (PSP) (God of War PSP), MediEvil (MediEvil Recomp), Pokémon Stadium (SS Anne), F-Zero X (G-Diffuser), Demon's Souls (PS3) (Soulbrandt), Metroid Dread (Metroid Dread Recomp), Legend of Dragoon (Severed Chains), Killzone 2/3 (Project Helghast), Ratchet Future series (RACiT), Star Wars Rogue Leader (Red Two), Super Mario 64 (Ghostship), Forza Horizon (1) (Pinyon Shift), Pokémon Legends: Arceus (Arceuszada), Tekken 5 (T5DR Online), Project Gotham Racing 4 (PGR4 Recomp), Super Mario Strikers (Strikers), Demon's Souls (PS5) (Regaliant), Super Mario Bros. Wonder (SuperWonders), Ico (ICO PC), Twisted Metal 2 (OpenTM2), Black (BLACK XBE Recomp), Mario Golf: Super Rush, Gran Turismo 3/4 (GT4 Recomp), Xenoblade Chronicles 2/3 (XC2 Recomp), Pokémon Colosseum / XD (Colosseum Launcher), Pokémon Snap (Snap 64 Recomp), Mario Kart 64 (SpaghettiKart), inFAMOUS 1/2 (inFAMOUS Reborn), Fable II (Fable 2 Recomp), Gravity Rush 1/2 (Gravity Rush Remastered Native PC Port), Super Mario Odyssey (Super Odyssey PC Recomp), Star Fox 64 (Starship), Castlevania: Symphony of the Night (Symphony Recomp), Breath of the Wild (Savage Wind Recomp), Donkey Kong Bananza (Donkey Kong Bananza PC Recomp), Uncharted 1-3 (uncharted_pc), Majora's Mask (Zelda 64: Recompiled), Driveclub (Driveclub Recomp), Shadow of the Colossus (Shadow of the Colossus PC), Mario Kart World (MKW Recomp), The Last Guardian (The Last Guardian PC), Blue Dragon (re:Blue), Lost Odyssey (Lost Odyssey Recomp), Tears of the Kingdom (TotK Recomp), Jak & Daxter trilogy (OpenGOAL), Sonic Unleashed (Unleashed Recompiled), Astro Bot (AstroHybrid), Animal Crossing (GC) (Animal Crossing PC Port), inFAMOUS Second Son (inFAMOUS Second Son PC), Ocarina of Time (Ship of Harkinian), Twilight Princess (Dusklight), Bloodborne (Bloodborne PC), Banjo-Kazooie (Banjo: Recompiled), Skate 3 (Skate 3 Recomp).
