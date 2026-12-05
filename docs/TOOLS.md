# Tooling for Xbox 360 recomp work

Checked on this PC on 2026-12-04.

## Installed

| Area | Tool | Where | Use |
|---|---|---|---|
| Recompiler / runtime | ReXGlue SDK **0.10.0** (+ the 3 on 3 NHL patches) | `E:\Dev\rexglue-sdk` (installed to `out\install\win-amd64`) | Fallback and comparison; **leave as is**, the 3 on 3 port builds against it |
| Compiler | Clang 23.1.6, VS Build Tools 2022 and 2026 | PATH / VS | ReXGlue needs Clang 20+ and the MSVC linker / Windows SDK |
| Build | CMake 4.4.4, Ninja 1.13.2 | PATH | |
| Disc / packages | extract-xiso 2.7.1 | `E:\Tools\extract-xiso` | Unpack the disc image (`setup.ps1` uses it) |
| | stfs-extract | `E:\Tools\stfs-extract` | Unpack STFS/LIVE packages, e.g. a title update |
| Reference | Xenia Canary | `E:\Tools\xenia-canary` | Ground truth for "is it our bug or the game's?" A/B comparisons |
| Disassembly | Ghidra 12.2 with **XEXLoaderWV** (+ JDK 21) | `E:\Tools\ghidra_12.2_PUBLIC` | Load `default.xex` with symbols/imports; find functions the analysis misses |
| Decomp diffing | objdiff | `E:\Tools\objdiff` | If we decompile hot functions later |
| GPU capture | RenderDoc 1.43 + **renderdoc MCP** | `E:\Tools\RenderDoc_1.43_64` | Vulkan/D3D12 frame captures; the MCP lets Claude inspect draws, render targets and shaders |
| | PIX 2611.19 | `C:\Program Files\Microsoft PIX` | D3D12 timing captures: GPU vs CPU bound, present timing |
| Shaders | Vulkan SDK 1.4.363 (glslang, SPIRV-Tools), DXC 1.9 | `C:\VulkanSDK` | Inspect and validate translated shaders; Vulkan validation layers |
| Debugging | WinDbg (**windbg MCP**) | Claude | Crash dumps and live debugging of the recompiled exe |
| Scripting | Python 3.15 with capstone, Pillow, numpy | PATH | Asset and roster tools, PPC disassembly in scripts |
| Launcher | .NET SDK 9 | PATH | Builds .NET 8 launchers, as the 3 on 3 port does |
| Other | gh, git | PATH | |

## Claude plugins and MCP servers already enabled

- **Reverse Engineering** skill: triage and playbooks for binaries.
- **renderdoc** MCP: open captures, list draws, pick pixels, diff frames, debug shaders.
- **windbg** MCP: CDB/KD sessions on crash dumps.
- **decomp** MCP: decomp.me-style scratches, for matching hot functions if we ever decompile.
- **context7**: current library docs (Vulkan, CMake, SDL, ...).

The plugin directory has nothing Xbox 360-specific beyond these.

## Missing: to download (needs your OK)

| Tool | Source | Size | Why |
|---|---|---|---|
| **ReXGlue SDK 0.13.0**, Windows build | github.com/rexglue/rexglue-sdk releases, `rexglue-sdk-0.13.0-win-amd64.zip` | 102 MB | The spike's target SDK: six versions of GPU fixes since 0.10. Install side by side as `E:\Dev\rexglue-sdk-0.13`. If the prebuilt package lacks something we need (e.g. Vulkan), build from source instead (git clone with submodules). |
| **PresentMon 2.6.1** (CLI) | github.com/GameTechDev/PresentMon releases, `PresentMon-2.6.1-x64.exe` | 957 KB | Measures real present-to-present frame times from outside the game. This is the evidence for the frame pacing fix, our headline feature. |

## Reusable from the 3 on 3 NHL port (only where it helps)

Both are EA Sports NHL games on 360, so these are likely to apply. Check against NHL Legacy's files
first:

- `tools/ea_big.py`: EA BIG archives, including RefPack-compressed ones.
- `tools/ea_tdb.py`: the EA game database (rosters). The format may differ between games.
- `tools/xenos_texture.py`: 360 tiled DXT textures (player portraits).
- `tools/roster_mod.py`, `fetch_roster_facts.py`: the 2026-27 roster pipeline.
- `patches/rexglue/*`: 15 SDK fixes on 0.10 (present queue, resolve readbacks, MSAA, waits).
  Check which ones 0.13 already includes before porting any.
