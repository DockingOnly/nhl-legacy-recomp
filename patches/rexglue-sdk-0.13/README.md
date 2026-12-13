# ReXGlue SDK 0.13 patches

The game builds on a stock ReXGlue SDK 0.13.0. These patches add what it uses when they are
there; without them it builds and runs as before.

| Patch | What it does |
|---|---|
| `0001-overlay-backdrop-blur.patch` | Frosted glass for overlays. A port to 0.13 of Dock UI's `patches/rexglue/0031-overlay-backdrop-blur.patch` (written for the older SDK layout; same shaders and passes). When an overlay draws with `rex::ui::kOverlayBackdropTexture`, the D3D12 presenter renders a blurred copy of the title's output in the next frames, before the overlays: downsampled to 360 lines, then a separable Gaussian (sigma 8 texels). It runs only in frames after one that used it, so it costs nothing while no overlay uses it. `IUISystem::IsOverlayBackdropAvailable()` says whether the last frame had it. Defines `REX_UI_HAS_BACKDROP_BLUR` (`<rex/ui/overlay_backdrop.h>`), which the settings menu checks. Vulkan skips draws with it. |
| `0002-readback-fast-steady-only.patch` | Makes `readback_resolve=fast` right. Fast hands the CPU the previous resolve of the same range instead of waiting for the GPU, which is last frame's picture only for a resolve the game repeats every frame. (1) Each resolve of a range within a frame gets its own buffers, by its place in the frame (the n-th resolve reads the n-th of the frame before): the match intro resolves one scratch range about 6 times a frame, and all of those used to share one pair of buffers. (2) Only a resolve done 1 or 2 frames before (at the same place) reads the previous copy, after checking its submission finished; one-off resolves and ones after a longer gap wait, as `full` does. (Keeping the GPU's own copy of the range after fast's copy into guest memory, so only the CPU would see the previous picture, was tried and made gloves lose their team colours: the game uses what the CPU sees.) Winter Classic and match-intro close-ups match `full`. Logs every 10 s how many resolves waited, why, and for how long. Costs nothing measurable (128.4 fps uncapped in `bench-match`, 127.5 before). Only `rexgpu-xenos-d3d12` changes. |
| `0003-audio-dump.patch` | Diagnostics: with `REX_AUDIO_DUMP=<file>` set, the SDL audio driver writes the final mix there as raw interleaved 32-bit float at 48 kHz, to check sound glitches without a loopback recorder. Off unless the variable is set. Only `rexapu-sdl3` changes. |
| `0004-xma-output-valid.patch` | Fixes cut-off and doubled one-shot sounds. The XMA decoder cleared a context's `output_buffer_valid` whenever its output ring's read and write offsets were equal, even on a pass that wrote nothing. Equal offsets with the bit clear is how a title reads a *full* buffer, so the kick a title gives a new voice before it hands over any input (this game: `XMAInitializeContext`, `XMASetOutputBufferValid`, `XMAEnableContext`, then the first packet) told it a whole buffer of the last voice's leftover PCM was ready, and decoding stopped until it consumed that. Every menu tick played 27 ms of the previous sound, cut at full level, then the real tick; body checks lost their attack. Now the bit is cleared only when the pass wrote and the buffer is full (as current xenia-canary does). Also: error 4 (waiting for the next packet) is cleared at the start of a pass so a new kick retries, a decoded frame is handed over in full before the loop stops, and a frame header that crosses into a packet not given yet waits for it instead of dropping the packet. Only `rexkernel` changes. |

## Building the patched SDK

Kept apart from the stock SDK, so other projects don't pick it up:

```powershell
git clone E:\Dev\rexglue-sdk-0.13-src E:\Dev\rexglue-sdk-0.13-blur
cd E:\Dev\rexglue-sdk-0.13-blur
git submodule update --init --recursive --depth 1
git apply "E:\Dev\nhl legacy recomp\patches\rexglue-sdk-0.13\0001-overlay-backdrop-blur.patch"
git apply "E:\Dev\nhl legacy recomp\patches\rexglue-sdk-0.13\0002-readback-fast-steady-only.patch"
git apply "E:\Dev\nhl legacy recomp\patches\rexglue-sdk-0.13\0003-audio-dump.patch"
git apply "E:\Dev\nhl legacy recomp\patches\rexglue-sdk-0.13\0004-xma-output-valid.patch"
cmake --preset win-amd64
cmake --build --preset win-amd64-relwithdebinfo
cmake --build --preset win-amd64-release
cmake --install out/build/win-amd64 --config RelWithDebInfo
cmake --install out/build/win-amd64 --config Release
```

Release is needed too: the SDK ships its code generator (`rexglue.exe`) only in that configuration.
`cmake --install` also registers the install in CMake's per-user package registry
(`HKCU\Software\Kitware\CMake\Packages\rexglue`), where other projects' `find_package(rexglue)`
could find it; remove that entry afterwards.

Then point the game at it and rebuild (everything recompiles):

```powershell
cmake --preset win-amd64 -DCMAKE_PREFIX_PATH=E:/Dev/rexglue-sdk-0.13-blur/out/install/win-amd64 -Drexglue_DIR=E:/Dev/rexglue-sdk-0.13-blur/out/install/win-amd64/lib/cmake/rexglue
```

`scripts/package.ps1` copies the DLLs from the build folder, so a test build made after this ships
the patched SDK.
