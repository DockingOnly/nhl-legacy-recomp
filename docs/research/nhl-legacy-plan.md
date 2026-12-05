# NHL Legacy (Xbox 360): can we beat the existing recomp?

Assessed 2026-12-04 against [puckhead73/nhl-legacy-recomp](https://github.com/puckhead73/nhl-legacy-recomp).

**Short answer: yes, with one caveat.** The existing port's problems mostly come from the renderer path it chose on an old SDK, and the SDK has moved six versions since. The caveat: its developer burned months fighting the Xbox 360's EDRAM rendering model. We'd face the same wall, so the plan starts with a cheap spike to see how much of it the current SDK handles out of the box.

## State of the existing project

| | |
|---|---|
| Last release | v0.6.0, 2026-07-22 (3,013 downloads; about 3.9k across all releases) |
| Last push | 2026-07-22. **Maintainer inactive for 4½ months.** |
| SDK | ReXGlue **0.8.1-dev**, built from source with local patches. Current SDK is **0.13.0** (released today). |
| License | **None.** We can't legally reuse its code. Writing our own from scratch is the clean path. |
| Unmerged community PRs | 3 from TannerHollis (Nov 26): VS 2026 build fixes, a fix for the black scene on the host-render-target path, and a **native Linux / Steam Deck port with performance work** (+2.6k lines). Nobody is reviewing them. |
| Docs | Over 60 AI-agent handoff and prompt files. The renderer was rewritten several times (custom "high-cut" path at about 3 fps, a D3D12 takeover, then the SDK's Vulkan FSI path). |

## What players are complaining about (open issues)

| Problem | Issues | Likely root cause (from their docs and issues) |
|---|---|---|
| **Frame pacing: "60 fps doesn't feel like 60"** | #14 (6 comments), #10, #15, #2 | The in-game stats show **30 fps while external overlays show about 90 with a jagged frametime graph**. The guest simulation and the host presents are out of sync. RPCS3 runs the PS3 version smoothly, and players notice the difference. |
| **Black screen once a match starts** | #9 | The renderer **requires Vulkan Fragment Shader Interlock (FSI)**. GPUs without it (many iGPUs, some others) get a black 3D scene. The other render-target paths render black too. That's what Tanner's PR #18 fixes. |
| Low fps on mid-range and laptop GPUs | #15, #10, #2 | FSI emulates EDRAM per pixel, which is the most expensive way to render. |
| Fonts render differently every launch | #16 | Probably a texture-cache or upload race. |
| VP6 movies corrupt | #6 | The recompiled VP6 decoder has an arithmetic bug. They worked around it by shipping `ffmpeg.exe` instead of fixing the instruction bug. |
| Crash after tutorial step 1 | #3 | Never investigated. |
| No ultrawide; resolution option hidden behind F1 | #13, #11 | Missing features. |
| **Updated 2026-27 rosters** | #12 (+2 requests) | Missing feature. You've already built this for 3 on 3 NHL. |
| RecompLauncher wants an in-folder build | #21 | Packaging. |

## Why we can do better

1. **Current SDK.** ReXGlue 0.9 through 0.13 added many GPU fixes (texture formats, unclipped draws, Vulkan on macOS) that the old port hand-patched or never got.
2. **Same toolchain as your 3 on 3 NHL and NBA Jam OFE+ ports,** so the setup and launcher work carry over.
3. **Different renderer choice.** Make the fast path (host render targets) work for this game, handling the 720p 2×MSAA scene the game draws as two 640-wide tiles. Keep FSI as an accuracy fallback. That fixes the black screen, the GPU support gap and most of the performance complaints in one move.
4. **Treat frame pacing as a headline feature.** A flat frametime graph is what players say they're missing.
5. **Rosters and launcher integration,** which nobody else offers.

## Plan

### Phase 0: prerequisites
- A dump of **NHL Legacy (Xbox 360)** from your own disc: the vanilla `default.xex` plus the data. Decide early whether to support the title update.
- ReXGlue SDK 0.13.0 (or pin a nightly).

### Phase 1: spike, about 2–4 days (the go/no-go)
- Bootstrap a new project from the 3 on 3 NHL skeleton: function discovery, recompile, boot.
- Reach the front-end menus, then **a full match**, on SDK 0.13 defaults.
- Measure: does the in-match scene render on the **host-render-target** path? What are the fps and the frametime graph?
- **Go** if a match is playable on 0.13 with fixable render bugs. **No-go** (or rethink) if we hit the same EDRAM wall they did.

### Phase 2: core quality
- Host-render-target path that's correct for the tiled 2×MSAA scene. FSI only as a fallback option.
- Frame pacing: match host present to the guest's frame cadence. Target a locked 60 with a flat graph, then optionally higher via interpolation-free sim stepping only if the game logic tolerates it.
- Fix the VP6 decoder instruction bug at the source (and send it upstream to ReXGlue), so we don't ship ffmpeg.
- Font and texture race, tutorial crash.

### Phase 3: what makes it the one people pick
- 2026-27 rosters (reuse the 3 on 3 NHL roster pipeline), resolution and ultrawide in the settings UI, achievements if feasible.
- Native Linux and Steam Deck builds.
- RecompLauncher in-folder build from day one.

### Phase 4: release
- Public repo **with a license**, unlike the current one, so contributors like Tanner can work with us. Consider inviting him: he has already solved the host-render-target black screen and the Linux build.
- Submit to RecompLauncher.

## Risks

- **EDRAM rendering is the hard part.** It's why the other port took months and still requires FSI. The spike exists to find this out cheaply.
- **Scope.** NHL Legacy is a full AAA game (Be a Pro, franchise, online menus that no longer work).
- **Legal.** It's an EA and NHL licensed game, distributed as bring-your-own-disc like every other recomp. EA's 360 games (Skate 3, NFS Most Wanted, Fight Night Champion) all have public recomps that are still up.
- **The competitor could wake up.** Unlikely after 4½ months with PRs unanswered, and if it does, a better port still wins.
