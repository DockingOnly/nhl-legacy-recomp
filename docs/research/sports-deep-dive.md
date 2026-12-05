# Sports recomps: deep-dive

Researched 2026-12-04. Sources: RecompLauncher's live catalog (about 175 sports entries), GitHub searches for projects that aren't in the catalog, and community and emulator checks.

## Your stack decides this

The two DockingOnly projects in the catalog, **3 on 3 NHL Arcade Recomp** and **NBA Jam OFE+**, match your `3on3NHL-recomp` and `nbajam-recomp` folders. Both are **Xbox 360 games built with the ReXGlue SDK**. That makes **Xbox 360 EA and 2K sports games** your cheapest wins: same toolchain, same kind of engines, and in hockey's case the same sport.

Two things changed from the master list:

1. **The catalog undercounts.** Several sports titles that looked empty there have small projects that only show up on GitHub (NCAA 14, NHL 14, College Hoops 2K8, NCAA Basketball 10, NBA Street Homecourt, NFL Street 2). They are mostly early, solo and low-visibility, but they exist.
2. **EA's Xbox 360 games recompile well.** Skate 3 (1.8k★), NFS Most Wanted (735★), Fight Night Champion (FNC Reborn, 136★) and NHL Legacy (74★) are all public ReXGlue or XenonRecomp ports, still up and listed.

---

## Ranked picks

### 1. EA NHL 14 / NHL 09–13 (Xbox 360): best fit, lowest risk
- **Competition:** NHL Legacy Recomp (74★, v0.6.0, 3k downloads) **hasn't been pushed since Jul 22** and has 15 open issues. An NHL 14 recomp (3★) is one push from Aug 26 with no release, though its README says it plays full games and runs Be a GM. NHL 09–13 have nothing anywhere.
- **Why you:** it's hockey on 360 with ReXGlue, and you've already done current rosters for 3 on 3 NHL.
- **What "better" looks like:** NHL 14, or NHL 09/13, which fans still argue about, with current 2026-27 rosters, real draft classes, 4K/high-fps, and controller-first menus. Then get it into RecompLauncher, since neither existing project is a polished release.
- **Effort:** High (a full AAA 360 game), but nothing new to learn.

### 2. Fight Night Round 4 (Xbox 360): completely open
- **Competition:** none, in the catalog or on GitHub. Round 3 (24★) and Champion (136★, v1.0) both have ports, and Champion's shows this engine family recompiles.
- **Why:** many boxing fans rate Round 4 as the peak of the series, and it never came to PC.
- **Effort:** Medium–high. Online modes are dead, so it's offline only, which keeps scope down.

### 3. NCAA Football 14 (Xbox 360): biggest prize, biggest risk
- **Competition:** LegendaryDoors' NCAA Football 14 Recompiled (ReXGlue, 7★, v0.1.1, 650 downloads). It's **not in the catalog and has been quiet since Sep 13.** Its launcher already installs College Football Revamped.
- **Alternative players use today:** RPCS3 (PS3) with the CFB Revamped mod. Guides warn it isn't fully stable, and there's an RPCS3 online-dynasty scene.
- **What "better" looks like:** a stable native build that runs CFB Revamped, takes roster and dynasty tooling, and ideally supports online dynasty.
- **Risks:** EA is shipping College Football 25/26 right now, so this is the title most likely to draw a takedown. NCAA 14 is also a large, complex game.
- **Before starting:** check whether LegendaryDoors has stopped. Joining or forking their project may beat starting over.

### 4. All-Pro Football 2K8 (Xbox 360): the 2K football crowd, on your stack
- **Competition:** a 0★ decomp started in July, plus active mod tools (cruuz's editors cover both 2K5 and APF 2K8). Nothing in the catalog.
- **Why:** it's the 360 successor to NFL 2K5, without the NFL license. The 2K football modding community is small but devoted.

### 5. ESPN NFL 2K5 (original Xbox): higher demand, new toolchain
- **Competition:** no port. The mod scene is busy: 2K5Remade (36★), the NFL 2K25 mod, and SOFTDRINK 2K28 for 2026 rosters.
- **Catch:** it's original Xbox, which uses x86 XBE lifting (the toolchain behind the NHL Hitz ports), not ReXGlue. A native port that loads these mods would become the default way to play.

### 6. NBA Street Homecourt (Xbox 360)
- **Competition:** one project (XenonRecomp, 0★) started Nov 17, a playtest beta with 5 downloads, still active.
- **Why:** NBA Street fans and an arcade feel close to NBA Jam. The project is very early, but someone is already on it.

### 7. College basketball: NCAA Basketball 10 and College Hoops 2K8 (Xbox 360)
- **Competition:** NCAA BB Forever (ReXGlue, Linux only, 0★, playable work in progress) and CH2K8-recomp (6★, Windows beta, 160 downloads). Both are solo developers and both are active.
- **Why:** a cult audience with no PC option. Second-tier demand, and each already has a developer.

### 8. NBA Live 09/10 (Xbox 360)
- Nothing anywhere apart from an RPCS3 roster mod for Live 10. Moderate demand; Live 10 is the one people remember.

---

## Your other lane: Midway-style arcade sports

These fields are weak, but so is the demand.

| Game | Platform | Existing | Note |
|---|---|---|---|
| NHL Hitz 20-03 / Pro | Xbox | 9★ / 8★ (dalves408, x86 XBE lift, active) | Same developer has about 14 quick ports. A polished Hitz could overtake both. |
| Blitz: The League I / II | 360 | 10★ each (nacholuver1, active) | ReXGlue fit, but already taken. |
| NFL Blitz 2000 / 2003 | N64 / GC | 4★ / 8★ | Weak field, low demand. |
| NBA Hangtime | N64 | 11★, v0.1 | Close to NBA Jam. |
| NBA Showtime | Arcade | 1★ | |
| NFL Street 2 | GC | Matching decomp (10★, 158 issues, active) + recomp (2★) | Covered. NFL Street 1 has nothing. |

## Mario sports (GameCube)

- **Mario Superstar Baseball:** a dtk decomp is in progress (16★, last push July). **Project Rio**, a custom Dolphin build with ranked netplay and stat tracking, owns the online community. A native port would need to match Rio's netplay to matter, so collaborate with Rio rather than compete.
- **Mario Golf: Toadstool Tour:** no native port. There's an old 2023 mapping project and a Dolphin mod. Medium demand.
- **Mario Power Tennis:** a 1★ native build of the Wii New Play Control! version exists.

## Already crowded on 360 (skip)

- Wrestling: SmackDown vs. Raw 2007–2011 and WWE '12 through 2K17, many projects each.
- Skate 1–3 (Skate 3 at 1.8k★).
- Def Jam: Fight for NY (298★), SSX Tricky and SSX 3, FIFA Street, PES, Top Spin 4.
- UFC Undisputed 3 has two projects (44★, 36★). UFC 2010 has nothing, but demand is lower.

## Recommendation

1. **Start with NHL 14 (or 09/13).** It's your sport, your toolchain, and the competition is stalled.
2. **Fight Night Round 4** next: no competition anywhere.
3. **NCAA 14** if you'll accept the takedown risk. Check in with LegendaryDoors first.

## Sources

- [RecompLauncher](https://recomplauncher.com) catalog data (checked directly)
- GitHub: [rexglue/rexglue-sdk](https://github.com/rexglue/rexglue-sdk), [LegendaryDoors/NCAAFootball14Recomp](https://github.com/LegendaryDoors/NCAAFootball14Recomp), [tpalko420-tech/nhl14-recomp](https://github.com/tpalko420-tech/nhl14-recomp), [puckhead73/nhl-legacy-recomp](https://github.com/puckhead73/nhl-legacy-recomp), [kima1810/CH2K8-recomp](https://github.com/kima1810/CH2K8-recomp), [dcmpbass/ncaabb_forever](https://github.com/dcmpbass/ncaabb_forever), [JTMBoxing/nba-street-homecourt-pc](https://github.com/JTMBoxing/nba-street-homecourt-pc), [mitsevox/nflstreet2](https://github.com/mitsevox/nflstreet2), [roeming/mssb-dtk](https://github.com/roeming/mssb-dtk), [cruuz/2k-football-mod-tools](https://github.com/cruuz/2k-football-mod-tools), [chipelway/apf](https://github.com/chipelway/apf)
- [How to play NCAA 14 on PC (Digital Citizen)](https://www.digitalcitizen.life/how-to-play-ncaa-14-on-pc/)
- [College Football Revamped update (Operation Sports)](https://operationsports.com/college-football-revamped-ncaa-football-14-mod-gets-major-update-on-console-and-pc)
- [r/MarioBaseball, Project Rio posts](https://pol1.lr.ggtyler.dev/r/MarioBaseball)
