# M6 plan: Release 1.0

Written 2026-12-20, when M5 closed. M6's items are in [ROADMAP.md](../ROADMAP.md); this is the order
to do them in, what each needs, and the calls that are the user's to make.

**Done when:** someone who hasn't seen the project installs it from the release page and plays a
match in under 10 minutes.

## Where it stands

- Done: Dock UI on its `main` (2026-12-20).
- Already there to build on:
  - `scripts/package.ps1` makes the testers' package (exe, the SDK's DLLs, an app-local VC++
    runtime, the shader cache, Share Logs, licences, `-symbols.zip` kept back).
  - The SDK logs a crash's exception and backtrace (`crash_win.cpp`), but writes no minidump.
  - `setup.ps1` does a source build's first run: unpack the disc (extract-xiso), link it, build
    `boot-art` with Python.
  - Dock UI's `Dock.Wpf` has the launcher's parts: cards, achievements page, toasts.
- Waiting on testers, not holding up 1.0: a Switch Pro pad, the VRR probe on G-Sync and FreeSync
  displays, a real console save.

## Calls for the user

1. **Where 1.0 is published.** The repo is private, and the done-when needs a public release page.
   - Make this repo public, with a licence: `claude/polyform-strict-license` (PolyForm Strict
     1.0.0) is ready and unmerged.
   - Or a separate public repo that holds only releases, the guides and the issues.
2. **What the release holds.** `nhllegacy.exe` is compiled from code generated from the game's
   `default.xex`, and the shipped shader cache holds translated game shaders. Other XenonRecomp
   and ReXGlue ports ship this way, with the player supplying the disc. No game data or art
   ships: the disc comes from the player, and the logo art is built on their PC.
3. **How releases are built.** GitHub's hosted runners can't build one: the code generator needs
   `default.xex`, which can't go to GitHub. Either:
   - (recommended for 1.0) `scripts/release.ps1` on this PC: build, package, symbols,
     checksums, then `gh release create` as a draft for you to publish; or
   - a self-hosted Actions runner on this PC, started by a tag. Same output, more to set up and
     secure, and only worth it once releases are frequent.
4. **How the launcher builds the logo art** without Python or ffmpeg on the player's PC.
   `make-boot-art.py --game-art-only` uses OpenCV (a SIFT fit, inpainting) and ffmpeg (decoding
   the VP6 intro). Because the disc is checked by hash, the fitted placements are the same on
   every PC and can ship as numbers, which hold no pixels. What's left is decoding and encoding
   DXT (stb has `stb_dxt`), an affine warp, inpainting and the intro.
   - (recommended) Build it in C++ inside the game: `nhllegacy.exe` makes `boot-art` on first
     start when it's missing. Inpainting is a port of Telea's method. The game already puts the
     intro's logo on each decoded frame (`nhllegacy_bootart.cpp`), but the model it uses is
     fitted to the decoded movie, which is ffmpeg's job today. In C++ that's libavcodec built
     with only VP6 (LGPL, a DLL of a few MB), or the game's own decoder recording the intro the
     first time it plays (that start shows the old logo). About a week, and it's then the same
     for source builds, the launcher and RecompLauncher.
   - Or ship the Python builder frozen into an exe with OpenCV and an LGPL ffmpeg (about 100 MB).
     Two or three days, and the art is exactly the dev build's.

## The work, in order

1. **Crash handler** (1-2 days; can run while you're away): a minidump next to the log on a crash
   (the SDK logs the exception, add `MiniDumpWriteDump` before it returns). A message box says
   where the files are and to run Share Logs, which then also packs the newest dump. Test with a
   forced crash (a setting), and read a dump against `-symbols.zip`.
2. **Issue templates and the guides** (1-2 days; can run while you're away):
   - `.github/ISSUE_TEMPLATE`: a bug form asking for the Share Logs zip, the GPU and driver, the
     render path, the build id and what happened; a feature form; links to the FAQ.
   - Guides: build from source (from README and `setup.ps1`), FAQ, known issues (from ROADMAP and
     the testers' notes), contributing (code style, the log, where tests are).
   - The install guide waits for the launcher (step 4).
3. **Release script** (1 day, after call 3): `scripts/release.ps1` on top of `package.ps1`, with
   version and build id, the zip, the self-extracting exe, symbols kept back, SHA-256 sums,
   release notes from `PATCH-NOTES.txt`, and a draft release.
4. **Launcher** (1-1.5 weeks, after call 4; design calls are yours), on `Dock.Wpf`:
   - First run: pick the disc image or an extracted folder. The disc image is unpacked by a small
     XDVDFS reader in C#, so there's no extract-xiso. `default.xex` is checked against the
     supported release's hash, then the art is built (call 4).
   - Then Play, Settings (`nhllegacy.toml` on cards), Mods (`load-order.txt`, on or off), the
     achievements page and a Share Logs button.
   - Room for the post-1.0 step "Own NHL 24 or NHL 27? Point at its folder".
5. **RecompLauncher** (half a day plus their review): an in-folder build in their package format
   (look up their submission docs), then submit.
6. **Install guide and the done-when test** (1-2 days):
   - A dry run on a second Windows account on this PC, timed from the release page.
   - Then a tester who hasn't seen the project, timed, playing a match.
   - Fix what they trip on, then publish 1.0.

Testers' items run beside all of this: a Switch Pro pad, the VRR probe line in G-Sync and
FreeSync logs, and a console save for the importer.

## Estimate

About 3 weeks part-time: 1 for steps 1-3, 1-1.5 for the launcher, half to 1 for steps 5-6. The
roadmap's 1-2 weeks predates the art builder and the release question. Steps 1-2 can start now;
steps 3-6 wait on calls 1-4.
