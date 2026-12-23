<#
.SYNOPSIS
Assembles a release: the launcher, plus the build kit it builds the game from on the player's PC.

.DESCRIPTION
A release holds no game files, no compiled game, no recompiled code and no translated shaders.
The launcher builds nhllegacy.exe on the player's PC from their own disc, the way the NBA Jam and
3on3 ports do (Dock UI's launcher core, Dock.Launcher's BuildPipeline). What ships:

  NHL Ultimate Legacy Launcher.exe
                            the launcher (self-contained .NET 8, launcher\)
  buildkit\kit.json         the kit's version and commit; the launcher offers a rebuild when it changes
  buildkit\source\          this repo's sources: CMakeLists.txt, the manifest and function lists,
                            src\, thirdparty\ (Dock UI without its launcher library and tools),
                            assets\boot\ (our own art), assets\shaders\ (where each shader is on
                            the disc, and the pipelines made from them: no microcode; the game
                            builds its shader cache from the disc at launch) and the two tools
                            the build compiles
  buildkit\sdk\             the installed, patched ReXGlue SDK 0.13, Release files only
  recomplauncher.json       setup, Play and settings for RecompLauncher (recomplauncher.com)
  README.txt, licenses\    THIRD_PARTY.md and every license text
  README-TESTERS.txt        with -Testers only: what to test (TEST ME), for a test copy

Before it zips anything it refuses game files, a prebuilt game, recompiled code and shader
caches. scripts\kit-build.ps1 builds the game from the result the way the launcher does.

.EXAMPLE
pwsh -NoProfile -File .\scripts\make-release.ps1 -AllowDirty

.EXAMPLE
pwsh -NoProfile -File .\scripts\make-release.ps1 -Version 1.0.0 -Zip

.EXAMPLE
pwsh -NoProfile -File .\scripts\make-release.ps1 -Testers -Zip -OutDir out\tester\nhl-legacy-recomp
A tester's copy: the player's release plus README-TESTERS.txt, zipped as
nhl-legacy-recomp-<version>-test-<date>-windows-x64.zip next to the folder.
#>
param(
    # The installed SDK. Defaults to the one this checkout's build uses (rexglue_DIR in CMakeCache).
    [string]$SdkDir,
    # The release's version, written to buildkit\kit.json. Defaults to the launcher's <Version>.
    [string]$Version,
    [string]$OutDir = (Join-Path $PSScriptRoot '..\out\release'),
    [switch]$Zip,
    # The GitHub repository the launcher checks for updates and sends bug reports to ("owner/name").
    # Defaults to the origin remote's.
    [string]$Repo,
    # Take uncommitted changes (for testing a kit; never for a published release).
    [switch]$AllowDirty,
    # A tester's copy: adds scripts\release\README-TESTERS.txt and names the zip -test-<date>.
    [switch]$Testers
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

if (-not $SdkDir) {
    $cache = Join-Path $root 'out\build\win-amd64\CMakeCache.txt'
    if (-not (Test-Path $cache)) { throw "No -SdkDir and no $cache to read it from." }
    $sdkCmake = (Select-String -Path $cache -Pattern '^rexglue_DIR:[A-Z]+=(.*)$').Matches[0].Groups[1].Value
    $SdkDir = $sdkCmake -replace '[\\/]lib[\\/]cmake[\\/].*$', ''
}
$SdkDir = (Resolve-Path $SdkDir).Path
if (-not (Test-Path (Join-Path $SdkDir 'lib\cmake\rexglue\rexglueConfig.cmake'))) {
    throw "$SdkDir is not an installed ReXGlue SDK (lib\cmake\rexglue\rexglueConfig.cmake is missing)."
}

# What the kit's source is made of. Only tracked files ship.
$sourceFiles = 'CMakeLists.txt', 'CMakePresets.json', 'nhllegacy_manifest.toml',
    'nhllegacy_functions.toml', 'LICENSE', 'tools/movie-interp-test.cpp', 'tools/save-import.cpp'
$sourceDirs = 'src', 'thirdparty', 'assets/boot', 'assets/shaders', 'assets/hut'
if (-not (Test-Path (Join-Path $root 'thirdparty\dock-ui\CMakeLists.txt'))) {
    throw "thirdparty\dock-ui is empty; run 'git submodule update --init' first."
}

# A release matches a commit: the kit copies the working tree, so it must be clean.
$launcherDir = Join-Path $root 'launcher'
$hasLauncher = Test-Path (Join-Path $launcherDir '*.csproj')
$dirty = git -C $root status --porcelain --untracked-files=no -- @($sourceFiles + $sourceDirs +
    @('recomplauncher.json', 'THIRD_PARTY.md', 'scripts/release') + @(if ($hasLauncher) { 'launcher' }))
# dotnet publish compiles every file in the launcher's folders, tracked or not.
if ($hasLauncher) {
    $dirty = @($dirty) + @(git -C $root ls-files --others --exclude-standard -- launcher) +
        @(git -C (Join-Path $root 'thirdparty\dock-ui') ls-files --others --exclude-standard -- wpf) | Where-Object { $_ }
}
if ($dirty -and -not $AllowDirty) {
    throw "Uncommitted changes in files the release ships; commit them first:`n$($dirty -join "`n")"
}
if (-not $Version) {
    $Version = if ($hasLauncher) {
        ([xml](Get-Content (Get-Item (Join-Path $launcherDir '*.csproj')).FullName)).Project.PropertyGroup.Version |
            Select-Object -First 1
    } else { '0.0.0' }
}

if (-not $Repo) {
    $origin = git -C $root remote get-url origin 2>$null
    if ($origin -match 'github\.com[:/]([^/]+/[^/]+?)(\.git)?$') { $Repo = $Matches[1] }
}

if (Test-Path $OutDir) { Remove-Item -Recurse -Force $OutDir }
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path

# --- the launcher ----------------------------------------------------------------------
if ($hasLauncher) {
    Write-Host "Publishing the launcher (unsigned; updates from $(if ($Repo) { $Repo } else { 'nowhere' }))..."
    dotnet publish $launcherDir -c Release -r win-x64 --self-contained `
        -p:PublishSingleFile=true -p:EnableCompressionInSingleFile=true `
        -p:IncludeNativeLibrariesForSelfExtract=true -p:DebugType=none `
        -p:Version=$Version "-p:Repo=$Repo" -o $OutDir --nologo -v q
    if ($LASTEXITCODE -ne 0) { throw 'dotnet publish failed' }
} else {
    Write-Warning 'No launcher\ yet (M6): the release holds the build kit only.'
}

function Copy-Tracked([string[]]$paths, [string]$destRoot) {
    # Submodules' files too (thirdparty\dock-ui). Of Dock UI only what the game compiles ships,
    # not its launcher libraries, tools or SDK patches (the kit's SDK is built already).
    $files = @(git -C $root ls-files --recurse-submodules -- $paths)
    if ($LASTEXITCODE -ne 0) { throw "git ls-files failed for $paths" }
    if ($AllowDirty) {
        # New files not yet committed too (never ignored ones).
        $files += @(git -C $root ls-files --others --exclude-standard -- $paths)
        if ($LASTEXITCODE -ne 0) { throw "git ls-files failed for $paths" }
    }
    $files = @($files | Where-Object { $_ -notmatch '^thirdparty/dock-ui/(wpf|tools|patches)/' } |
        Select-Object -Unique)
    foreach ($f in $files) {
        $dest = Join-Path $destRoot $f
        New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
        Copy-Item (Join-Path $root $f) $dest
    }
    return $files.Count
}

# --- build kit: sources -------------------------------------------------------------------
$kit = Join-Path $OutDir 'buildkit'
$src = Join-Path $kit 'source'
Write-Host "Copying the port's sources..."
$count = Copy-Tracked ($sourceFiles + $sourceDirs) $src
foreach ($f in $sourceFiles) {
    if (-not (Test-Path (Join-Path $src $f))) { throw "$f is not tracked." }
}
Write-Host "  $count files"

# --- build kit: the SDK, Release files only -----------------------------------------------
Write-Host 'Copying the ReXGlue SDK (Release files)...'
$sdk = Join-Path $kit 'sdk'
function Test-DebugVariant([System.IO.FileInfo]$file) {
    if ($file.Name -match '-(debug|relwithdebinfo)\.cmake$') { return $true }
    if ($file.Extension -notin '.dll', '.lib', '.pdb', '.exe') { return $false }
    foreach ($suffix in 'rd', 'd') {
        if ($file.BaseName.EndsWith($suffix)) {
            $release = $file.BaseName.Substring(0, $file.BaseName.Length - $suffix.Length) + $file.Extension
            if (Test-Path (Join-Path $file.DirectoryName $release)) { return $true }
        }
    }
    return $false
}
# Header folders the game's build never includes. The SDK's CMake package lists them as include
# directories and stops if they don't exist, so they ship empty.
$unusedHeaders = 'dxc', 'renderdoc', 'disruptorplus', 'tracy'
$skip = $unusedHeaders | ForEach-Object { (Join-Path $SdkDir 'include' $_) + [IO.Path]::DirectorySeparatorChar }
# Logs, and pkg-config files: CMake doesn't read those, and they name the folder the SDK was built in.
$skip += 'bin\logs', 'lib\pkgconfig' | ForEach-Object { (Join-Path $SdkDir $_) + [IO.Path]::DirectorySeparatorChar }
Get-ChildItem -Recurse -File $SdkDir | Where-Object {
    $file = $_
    -not (Test-DebugVariant $file) -and $file.Extension -ne '.pdb' -and
    -not ($skip | Where-Object { $file.FullName.StartsWith($_, [StringComparison]::OrdinalIgnoreCase) })
} | ForEach-Object {
    $dest = Join-Path $sdk $_.FullName.Substring($SdkDir.Length + 1)
    New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
    Copy-Item $_.FullName $dest
}
foreach ($name in $unusedHeaders) {
    $dir = Join-Path $sdk "include\$name"
    New-Item -ItemType Directory -Force $dir | Out-Null
    Set-Content (Join-Path $dir 'README.txt') "Left empty on purpose: the game's build includes no headers from here."
}

# The commit lets a report be traced back to the exact sources.
$commit = (git -C $root rev-parse --short HEAD).Trim()
if ($dirty) { $commit += '-dirty' }
[ordered]@{ version = $Version; commit = $commit } | ConvertTo-Json |
    Set-Content -Encoding utf8 (Join-Path $kit 'kit.json')

# --- player files ----------------------------------------------------------------------
Copy-Item (Join-Path $PSScriptRoot 'release\README.txt') $OutDir
# RecompLauncher's setup, Play and settings, with this repository's name filled in.
$recomp = Get-Content (Join-Path $root 'recomplauncher.json') -Raw | ConvertFrom-Json
$recomp.repo = $Repo
$recomp | ConvertTo-Json -Depth 20 | Set-Content -Encoding utf8 (Join-Path $OutDir 'recomplauncher.json')
if ($Testers) { Copy-Item (Join-Path $PSScriptRoot 'release\README-TESTERS.txt') $OutDir }
$licenses = New-Item -ItemType Directory -Force (Join-Path $OutDir 'licenses')
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $licenses 'NHLLegacyRecomp-LICENSE.txt')
Copy-Item (Join-Path $root 'THIRD_PARTY.md') $licenses
Copy-Item (Join-Path $root 'thirdparty\dock-ui\LICENSE') (Join-Path $licenses 'DockUI-LICENSE.txt')
# The SDK's own: rexglue.exe is GPL (THIRD_PARTY.md), the rest of the texts are its parts'.
foreach ($f in 'rexglue-COPYING.txt', 'rexglue-NOTICE.txt') { Copy-Item (Join-Path $SdkDir "bin\$f") $licenses }
Copy-Item -Recurse (Join-Path $SdkDir 'licenses') (Join-Path $licenses 'third-party')
if ($hasLauncher) {
    # The .NET runtime inside the launcher's exe: the texts of the version just published, and
    # the .NET Library License that .NET on Windows installs with.
    $pack = (dotnet msbuild $launcherDir -nologo -t:ProcessFrameworkReferences -getItem:RuntimePack `
        -p:RuntimeIdentifier=win-x64 -p:SelfContained=true | ConvertFrom-Json).Items.RuntimePack |
        Where-Object Identity -EQ 'Microsoft.NETCore.App.Runtime.win-x64'
    $nuget = (dotnet nuget locals global-packages --list) -replace '^global-packages:\s*', ''
    $packDir = Join-Path $nuget "$($pack.NuGetPackageId.ToLowerInvariant())\$($pack.NuGetPackageVersion)"
    Copy-Item (Join-Path $packDir 'LICENSE.TXT') (Join-Path $licenses 'dotnet-LICENSE.txt')
    Copy-Item (Join-Path $packDir 'THIRD-PARTY-NOTICES.TXT') (Join-Path $licenses 'dotnet-ThirdPartyNotices.txt')
    Copy-Item (Join-Path (Split-Path (Get-Command dotnet).Source) 'LICENSE.txt') (Join-Path $licenses 'dotnet-Library-LICENSE.txt')
}

# --- guard: nothing from the game, no prebuilt game, no recompiled code, no shaders --------
# Our own boot art (assets\boot, made from the user's art alone) is .xpr too; nothing else is.
$ownArt = (Join-Path $src 'assets\boot') + [IO.Path]::DirectorySeparatorChar
$gameExtensions = '.xex', '.xexp', '.iso', '.big', '.viv', '.db', '.rx2', '.vp6', '.xma', '.bik',
    '.sbr', '.sbs', '.xsh', '.xpso', '.xrtp', '.xpr'
$forbidden = Get-ChildItem -Recurse -File $OutDir | Where-Object {
    ($_.Extension -in $gameExtensions -and -not $_.FullName.StartsWith($ownArt, [StringComparison]::OrdinalIgnoreCase)) -or
    $_.Name -in 'nhllegacy.exe', 'default.xex', 'nhllegacy-import.exe'
}
if ($forbidden) { throw "Game files, shaders or a prebuilt game ended up in the release: $($forbidden.FullName -join ', ')" }
$generated = Get-ChildItem -Recurse -File $OutDir | Where-Object {
    $_.FullName -match '[\\/]generated[\\/]' -or $_.Name -match '^nhllegacy_(recomp|funcs|init|register|pch)\b'
}
if ($generated) { throw "Recompiled game code ended up in the release: $($generated[0].FullName) and others" }

$size = (Get-ChildItem -Recurse -File $OutDir | Measure-Object Length -Sum).Sum / 1MB
Write-Host ("Release {0} ({1}) assembled in {2} ({3:N0} MB)" -f $Version, $commit, $OutDir, $size)

if ($Zip) {
    $tag = if ($Testers) { "$Version-test-$(Get-Date -Format yyyy-MM-dd)" } else { $Version }
    $zipPath = Join-Path (Split-Path $OutDir) "nhl-legacy-recomp-$tag-windows-x64.zip"
    if (Test-Path $zipPath) { Remove-Item $zipPath }
    Compress-Archive -Path (Join-Path $OutDir '*') -DestinationPath $zipPath -CompressionLevel Optimal
    Write-Host ("Zipped to {0} ({1:N0} MB)" -f $zipPath, ((Get-Item $zipPath).Length / 1MB))
}
