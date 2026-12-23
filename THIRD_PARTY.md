# Third-party code

This lists the code in this repository and in its releases that other people wrote, or that has
its own license. NHL Legacy Recomp's own code is MIT (`LICENSE`). A release holds no game files.

In a release, this file and the license texts are in the `licenses` folder.

## In this repository

| Code | License | Where |
|---|---|---|
| [3on3NHL-recomp](https://github.com/Wndwsqrrl/3on3NHL-recomp) by Sage Grohs | MIT (below) | Parts of `src/nhllegacy_online.cpp`, through NBA Jam OFE+ |
| [3on3ArcadeRecomp](https://github.com/startupandhold/3on3ArcadeRecomp) by startupandhold | MIT (below) | Parts of `src/nhllegacy_online.cpp`, through NBA Jam OFE+ |
| [RenderDoc](https://github.com/baldurk/renderdoc) in-application API by Baldur Karlsson | MIT (notice in the file) | `thirdparty/renderdoc/renderdoc_app.h` |
| [stb_image](https://github.com/nothings/stb) by Sean Barrett | MIT or public domain (notice in the file) | `thirdparty/stb/stb_image.h` |
| [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk), with code derived from [Xenia](https://xenia.jp) | BSD 3-Clause | SDK code quoted in `patches/` |
| [Dock UI](https://github.com/DockingOnly/dock-ui) by DockingOnly | Its own `LICENSE`, at the commit used (PolyForm Strict 1.0.0) | `thirdparty/dock-ui` (a submodule) |
| [Inter](https://github.com/rsms/inter) fonts | SIL Open Font License 1.1 (`fonts/OFL.txt`) | `thirdparty/dock-ui/fonts` |

## In a release

A release is the launcher and a build kit. The launcher builds the game on the player's PC from
the kit and the player's own disc: `buildkit\source` is this repository's sources (the table
above, less `patches`), and `buildkit\sdk` is the ReXGlue SDK 0.13.0 with this repository's
patches, built. Texts under `third-party\` are in the `licenses` folder.

| Component | License | Text | Where it is |
|---|---|---|---|
| ReXGlue SDK, with code derived from Xenia | BSD 3-Clause | `third-party\LICENSE` | `buildkit\sdk` |
| GNU binutils' PowerPC disassembler | GPL 2.0 or later (see below) | `third-party\disasm`, `rexglue-COPYING.txt`, `rexglue-NOTICE.txt` | `rexglue.exe` |
| [FFmpeg](https://ffmpeg.org) (libavcodec, libavutil) | LGPL 2.1 or later (see below) | `third-party\FFmpeg` | `rexkernel.dll` |
| [libmspack](https://www.cabextract.org.uk/libmspack/) | LGPL 2.1 (see below) | `third-party\libmspack` | `rexfilesystem.dll` |
| [SDL 3](https://www.libsdl.org) | zlib | `third-party\SDL3` | `SDL3.dll` |
| [Dear ImGui](https://github.com/ocornut/imgui), with its ProggyClean font | MIT | `third-party\imgui`, `third-party\ProggyFonts` | the SDK's DLLs and headers |
| [spdlog](https://github.com/gabime/spdlog) | MIT | `third-party\spdlog` | the SDK's DLLs |
| [toml++](https://github.com/marzer/tomlplusplus) | MIT | `third-party\tomlplusplus` | the SDK's DLLs and `rexglue.exe` |
| [xxHash](https://github.com/Cyan4973/xxHash) | BSD 2-Clause | `third-party\xxHash` | the SDK's DLLs, headers and `rexglue.exe` |
| [SIMDe](https://github.com/simd-everywhere/simde) | MIT | `third-party\simde` | headers the game is compiled with |
| [TLSF](https://github.com/mattconte/tlsf) | BSD 3-Clause | `third-party\tlsf` | the SDK's DLLs |
| [ExCrypt](https://github.com/emoose/ExCrypt) | BSD 3-Clause | `third-party\excrypt` | the SDK's DLLs |
| [stb](https://github.com/nothings/stb) | MIT or public domain | `third-party\stb` | the SDK, and `buildkit\source\thirdparty\stb` |
| AMD's DXBC checksum | MIT | `third-party\dxbc` | `rexgpu-xenos-d3d12.dll` |
| [DirectX Shader Compiler](https://github.com/microsoft/DirectXShaderCompiler) API headers | University of Illinois/NCSA (LLVM) | `third-party\dxc` | `rexgpu-xenos-d3d12.dll` |
| [glslang](https://github.com/KhronosGroup/glslang) | BSD and others | `third-party\glslang` | `rexgpu-xenos-vulkan.dll` |
| [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | Apache 2.0 or MIT | `third-party\Vulkan-Headers` | `rexgpu-xenos-vulkan.dll` |
| [VulkanMemoryAllocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | MIT | `third-party\VulkanMemoryAllocator` | `rexgpu-xenos-vulkan.dll` |
| [AMD FidelityFX](https://gpuopen.com/fidelityfx-superresolution/) FSR 1 and CAS | MIT | below | compiled shaders in the SDK's GPU DLLs |
| [NVIDIA FXAA 3.11](https://developer.nvidia.com/) by Timothy Lottes | BSD 3-Clause | below | compiled shaders in the SDK's GPU DLLs |
| [VIXL](https://github.com/Linaro/vixl) | BSD 3-Clause | below | the SDK's DLLs |
| [CLI11](https://github.com/CLIUtils/CLI11) | BSD 3-Clause | `third-party\cli11` | `rexglue.exe` |
| [inja](https://github.com/pantor/inja) and [JSON for Modern C++](https://github.com/nlohmann/json) | MIT | `third-party\inja`, `third-party\nlohmann-json` | `rexglue.exe` |
| [Tracy](https://github.com/wolfpld/tracy) | BSD 3-Clause | `third-party\tracy` | `TracyClient.dll` |
| [RenderDoc](https://github.com/baldurk/renderdoc) API header | MIT | `third-party\renderdoc` | the SDK, and `buildkit\source\thirdparty\renderdoc` |
| Dock UI | PolyForm Strict 1.0.0 | `DockUI-LICENSE.txt` | the launcher, and `buildkit\source\thirdparty\dock-ui` |
| Inter fonts, through Dock UI | SIL Open Font License 1.1 | `buildkit\source\thirdparty\dock-ui\fonts\OFL.txt` | that folder; the build copies the fonts next to the game |
| 3on3NHL-recomp and 3on3ArcadeRecomp | MIT | below | `buildkit\source\src` |
| Microsoft .NET 8 and WPF runtime | MIT, .NET Library License and Windows SDK License (see below) | `dotnet-*.txt` | inside the launcher's `.exe` |

`third-party\` holds every license the SDK installs, so a few texts there (DXC's, for one) are
for parts a release leaves out.

The launcher uses no NuGet packages besides Microsoft's .NET runtime.

The game itself is compiled on the player's PC with Microsoft's C++ Build Tools, which the
launcher installs from Microsoft, under Microsoft's license terms, if they are missing.

## The source of the GPL and LGPL parts

`rexglue.exe`, the tool that turns the game's code into C++ on the player's PC, includes the
PowerPC disassembler of GNU binutils, so the tool as a whole is under the GPL, version 2 or
later. The game and the DLLs don't include it. FFmpeg and libmspack are LGPL and are linked into
`rexkernel.dll` and `rexfilesystem.dll`; FFmpeg is built without GPL, version 3 or non-free
parts.

The complete source of all of these is the [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk)
at tag `v0.13.0` with its submodules, plus the patches in `patches/rexglue-sdk-0.13` of this
repository at the release's tag. To use a changed FFmpeg or libmspack, rebuild the SDK from that
source and put your DLL in place of ours.

## Microsoft .NET

The launcher is a self-contained .NET 8 application, so its `.exe` carries Microsoft's .NET and
WPF runtime. Microsoft lists the terms for
[.NET on Windows](https://github.com/dotnet/core/blob/main/license-information-windows.md):

- the .NET Library License (`dotnet-Library-LICENSE.txt`) for the runtime in a single-file
  application, `PresentationNative_cor3.dll`, `vcruntime140_cor3.dll`, `wpfgfx_cor3.dll` and
  `Microsoft.DiaSymReader.Native`;
- the [Windows SDK License](https://learn.microsoft.com/legal/windows-sdk/license) for
  `D3DCompiler_47_cor3.dll`;
- MIT (`dotnet-LICENSE.txt`) for the rest.

The notices of the code .NET itself includes are in `dotnet-ThirdPartyNotices.txt`.

## 3on3NHL-recomp

```
MIT License

Copyright (c) 2026 Sage Grohs
Copyright (c) 2026 DockingOnly and contributors (modifications in this fork)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## 3on3ArcadeRecomp

```
MIT License

Copyright (c) 2026 startupandhold

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## AMD FidelityFX

```
Copyright (c) 2021 Advanced Micro Devices, Inc. All rights reserved. (FSR 1)
Copyright (c) 2020 Advanced Micro Devices, Inc. All rights reserved. (CAS)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

## NVIDIA FXAA 3.11

```
Copyright (c) 2014-2015, NVIDIA CORPORATION. All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
 * Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
 * Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
 * Neither the name of NVIDIA CORPORATION nor the names of its
   contributors may be used to endorse or promote products derived
   from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ``AS IS'' AND ANY
EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR
CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## VIXL

```
Copyright 2015, VIXL authors
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

  * Redistributions of source code must retain the above copyright notice,
    this list of conditions and the following disclaimer.
  * Redistributions in binary form must reproduce the above copyright notice,
    this list of conditions and the following disclaimer in the documentation
    and/or other materials provided with the distribution.
  * Neither the name of ARM Limited nor the names of its contributors may be
    used to endorse or promote products derived from this software without
    specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```
