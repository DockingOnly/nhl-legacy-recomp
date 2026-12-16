<#
.SYNOPSIS
  Sets up and builds NHL Legacy Recomp from your own copy of the game.

.DESCRIPTION
  1. Puts your game in game\extracted: either unpacks a disc image (-Iso, with extract-xiso)
     or links an already-extracted folder (-Extracted, as a directory junction).
  2. Checks default.xex is there and records its SHA-256 in game\default.xex.sha256.
  3. Builds the new logo's art that holds the game's own pixels (the intro, the loading screens,
     the game manual, ...) and the PlayStation and Switch button prompts from your disc into
     game\boot-art, where the game reads them at boot (scripts\make-boot-art.py --game-art-only). It needs Python 3.10+, whose packages
     (scripts\requirements.txt) it installs with pip when they're missing, and ffmpeg on PATH for
     the intro. Without them it warns and goes on, and those places keep the old logo.
  4. First run only: creates the ReXGlue project (rexglue init), which writes the manifest,
     CMakeLists.txt, CMakePresets.json, generated\rexglue.cmake and the src\ app files.
  5. Configures, runs the recompiler (nhllegacy_codegen), configures again to pick up the
     generated sources, and builds.

  Run it from any PowerShell. If the MSVC tools aren't on PATH it enters the Visual Studio
  developer environment itself (VS / Build Tools 2022 or 2026 with Clang).

.EXAMPLE
  .\scripts\setup.ps1 -Iso "E:\PC Port Game Files\NHL Legacy Edition (USA, Europe) (En,Fr,De,Sv,Fi,Ru,Cs).iso" -SdkDir "E:\Dev\rexglue-sdk-0.13\win-amd64"

.EXAMPLE
  .\scripts\setup.ps1 -Extracted "D:\dumps\NHL Legacy" -SdkDir "E:\Dev\rexglue-sdk\out\install\win-amd64" -SkipBuild
#>
[CmdletBinding()]
param(
    # Disc image of NHL Legacy (Xbox 360) to unpack into game\extracted.
    [string]$Iso,
    # Already-extracted game folder (holding default.xex), linked as game\extracted.
    [string]$Extracted,
    # Installed ReXGlue SDK: the folder holding bin\rexglue.exe (or a parent of it).
    [Parameter(Mandatory = $true)][string]$SdkDir,
    # CMake build preset (SDK 0.13: <platform>-<debug|release|relwithdebinfo>).
    [string]$Preset = 'win-amd64-relwithdebinfo',
    # Stop after creating the project and running the recompiler.
    [switch]$SkipBuild,
    # Keep compiling after errors, to see every file that fails in one build.
    [switch]$KeepGoing,
    # Don't build the logo art from your disc (step 3).
    [switch]$SkipBootArt,
    # Path to extract-xiso.exe.
    [string]$ExtractXiso = 'E:\Tools\extract-xiso\extract-xiso.exe'
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$ProjectName = 'nhllegacy'
$GameDir = Join-Path $Root 'game\extracted'
# SDK 0.13 projects have one multi-config configure preset per platform (win-amd64) and a build
# preset per configuration (win-amd64-relwithdebinfo).
$ConfigurePreset = $Preset -replace '-(debug|release|relwithdebinfo)$', ''

function Invoke-Native {
    param([string]$What, [scriptblock]$Command)
    Write-Host "==> $What" -ForegroundColor Cyan
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "$What failed (exit code $LASTEXITCODE)." }
}

function Enter-VsDevEnvironment {
    if (Get-Command link.exe -ErrorAction SilentlyContinue) { return }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'Visual Studio / Build Tools not found (no vswhere.exe).' }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'No Visual Studio install with the MSVC x64 tools was found.' }
    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
    $llvm = Join-Path $vs 'VC\Tools\Llvm\x64\bin'
    if (-not (Get-Command clang.exe -ErrorAction SilentlyContinue) -and (Test-Path $llvm)) {
        $env:PATH = "$llvm;$env:PATH"
    }
    Write-Host "Using Visual Studio environment from $vs"
}

# --- 1. Game files ------------------------------------------------------------------------
if (-not (Test-Path (Join-Path $GameDir 'default.xex'))) {
    if ($Iso -and $Extracted) { throw 'Give either -Iso or -Extracted, not both.' }
    if (-not $Iso -and -not $Extracted) {
        throw "game\extracted\default.xex not found. Pass -Iso <disc image> or -Extracted <folder>."
    }
    New-Item -ItemType Directory -Force -Path (Split-Path $GameDir) | Out-Null
    if ($Iso) {
        if (-not (Test-Path $Iso)) { throw "Disc image not found: $Iso" }
        if (-not (Test-Path $ExtractXiso)) { throw "extract-xiso not found: $ExtractXiso (use -ExtractXiso)." }
        New-Item -ItemType Directory -Force -Path $GameDir | Out-Null
        Invoke-Native 'Unpacking disc image' { & $ExtractXiso -s -x -d $GameDir $Iso }
        # Some tools unpack into a subfolder named after the image: lift its contents up.
        if (-not (Test-Path (Join-Path $GameDir 'default.xex'))) {
            $inner = Get-ChildItem $GameDir -Directory | Where-Object { Test-Path (Join-Path $_.FullName 'default.xex') } | Select-Object -First 1
            if ($inner) {
                Get-ChildItem $inner.FullName -Force | Move-Item -Destination $GameDir
                Remove-Item $inner.FullName
            }
        }
    } else {
        if (-not (Test-Path (Join-Path $Extracted 'default.xex'))) { throw "No default.xex in $Extracted" }
        if (Test-Path $GameDir) { throw "$GameDir already exists; remove it first." }
        New-Item -ItemType Junction -Path $GameDir -Target (Resolve-Path $Extracted) | Out-Null
        Write-Host "Linked game\extracted -> $Extracted"
    }
}
$xex = Join-Path $GameDir 'default.xex'
if (-not (Test-Path $xex)) { throw "default.xex still not found in $GameDir." }
$hash = (Get-FileHash $xex -Algorithm SHA256).Hash
Set-Content -Path (Join-Path $Root 'game\default.xex.sha256') -Value $hash -Encoding ascii
Write-Host "default.xex SHA-256: $hash"

# --- 2. The logo art from your disc ----------------------------------------------------------
# The new logo where it sits on the game's own art holds the game's pixels, so it is never in
# the repository, the exe or a package: it is built here from your disc into game\boot-art.
function Get-Python {
    # The py launcher, else python (not the Microsoft Store's stand-in, which prints nothing).
    foreach ($candidate in @(@('py', '-3'), @('python'))) {
        $command = Get-Command $candidate[0] -ErrorAction SilentlyContinue
        if (-not $command) { continue }
        $extra = @($candidate | Select-Object -Skip 1)
        $ok = & $command.Source @extra -c 'import sys; print(sys.version_info >= (3, 10))' 2>$null
        if ($ok -eq 'True') { return , (@($command.Source) + $extra) }
    }
    return $null
}

if (-not $SkipBootArt) {
    $python = Get-Python
    if (-not $python) {
        Write-Warning ('No Python 3.10+ found, so the logo art from your disc is skipped: the intro, ' +
            'the loading screens and the game manual keep the old logo, and every pad gets Xbox button prompts. ' +
            'Install Python and run setup again.')
    } else {
        $py = $python[0]
        $pyArgs = @($python | Select-Object -Skip 1)
        & $py @pyArgs -c 'import numpy, PIL, cv2' 2>$null
        if ($LASTEXITCODE -ne 0) {
            Write-Host '==> Installing the Python packages the logo art needs (scripts\requirements.txt)' -ForegroundColor Cyan
            & $py @pyArgs -m pip install --user -r (Join-Path $PSScriptRoot 'requirements.txt')
        }
        if (-not (Get-Command ffmpeg -ErrorAction SilentlyContinue)) {
            Write-Warning 'ffmpeg is not on PATH, so the intro keeps its old logo. Install ffmpeg and run setup again.'
        }
        Write-Host '==> Building the logo art from your disc (game\boot-art)' -ForegroundColor Cyan
        & $py @pyArgs (Join-Path $PSScriptRoot 'make-boot-art.py') --game $GameDir --game-art-only
        if ($LASTEXITCODE -ne 0) {
            Write-Warning "Building the logo art failed (exit code $LASTEXITCODE): those places keep the old logo, and pads get Xbox button prompts."
        }
    }
}

# --- 3. SDK -------------------------------------------------------------------------------
$rexglue = Get-ChildItem -Path $SdkDir -Filter rexglue.exe -Recurse -Depth 3 -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $rexglue) { throw "rexglue.exe not found under $SdkDir. Point -SdkDir at an installed SDK." }
$SdkPrefix = Split-Path -Parent (Split-Path -Parent $rexglue.FullName)   # ...\bin\rexglue.exe -> install prefix
Write-Host "ReXGlue: $(& $rexglue.FullName --version)  ($SdkPrefix)"
# Zip archives store local times without a time zone, so an unpacked SDK can have files dated in
# the future. CMake then sees its inputs as always newer and Ninja re-runs it forever.
$now = Get-Date
$future = Get-ChildItem $SdkPrefix -Recurse -File | Where-Object { $_.LastWriteTime -gt $now }
if ($future) {
    $future | ForEach-Object { $_.LastWriteTime = $now }
    Write-Host "Reset $($future.Count) SDK files dated in the future."
}

Enter-VsDevEnvironment
Push-Location $Root
try {
    # --- 4. Create the project (first run only) --------------------------------------------
    if (-not (Test-Path (Join-Path $Root "$($ProjectName)_manifest.toml"))) {
        Invoke-Native 'Creating the ReXGlue project (rexglue init)' {
            & $rexglue.FullName init --project-name $ProjectName --xex-path 'game/extracted/default.xex' `
                --game-root 'game/extracted' --project-root $Root
        }
    }

    # --- 5. Configure, recompile, build ----------------------------------------------------
    Invoke-Native "Configuring ($ConfigurePreset)" { cmake --preset $ConfigurePreset "-DCMAKE_PREFIX_PATH=$SdkPrefix" }
    Invoke-Native 'Running the recompiler' { cmake --build --preset $Preset --target "$($ProjectName)_codegen" }
    Invoke-Native 'Configuring with the generated sources' { cmake --preset $ConfigurePreset "-DCMAKE_PREFIX_PATH=$SdkPrefix" }
    if (-not $SkipBuild) {
        Invoke-Native "Building ($Preset)" {
            if ($KeepGoing) { cmake --build --preset $Preset -- -k 0 } else { cmake --build --preset $Preset }
        }
        Write-Host "Done. Run .\scripts\run-session.ps1 -Preset $Preset" -ForegroundColor Green
    }
} finally {
    Pop-Location
}
