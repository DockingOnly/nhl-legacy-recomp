<#
.SYNOPSIS
Builds a portable test package of the game for testers.

.DESCRIPTION
Builds the RelWithDebInfo config, then puts nhllegacy.exe, the SDK's DLLs, the Visual C++
runtime (app-local, so testers need nothing installed), the tester README, a settings template,
the Share Logs tool and the licenses in out\package\<name>\. portable.txt there keeps saves,
logs and caches in that folder. Writes three files next to it:
  <name>.zip          the folder, zipped
  <name>.exe          the same as one self-extracting file (7-Zip), which unpacks the folder
  <name>-symbols.zip  the PDBs, kept here (not for testers) to read crash reports

No game files go in: testers bring their own disc image. The shader cache built here goes in
(cache\shaders\shareable), so a tester's first match doesn't compile shaders while it plays.

.EXAMPLE
pwsh -NoProfile -File .\scripts\package.ps1
#>
param(
    [string]$Config = 'RelWithDebInfo',
    [switch]$NoBuild,
    [string]$SevenZip = 'C:\Program Files\7-Zip\7z.exe',
    # Appended to the name, for a second build from the same commit (e.g. 'c' gives ...-dirty-c).
    [string]$Tag
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root "out\build\win-amd64\$Config"
$templates = Join-Path $PSScriptRoot 'package'

if (-not $NoBuild) {
    $preset = "win-amd64-$($Config.ToLower())"
    & cmake --build --preset $preset
    if ($LASTEXITCODE) { throw "build failed ($LASTEXITCODE)" }
}

# Name and build id: date and commit (+dirty when the tree has uncommitted changes).
$commit = (& git -C $root describe --always --dirty --abbrev=8).Trim()
$date = Get-Date -Format 'yyyyMMdd'
$name = "NHLLegacyRecomp-test-$date-$commit"
if ($Tag) { $name += "-$Tag" }
$exe = Get-Item (Join-Path $build 'nhllegacy.exe')
$buildId = "NHL Legacy Recomp test build $date, commit $commit, $Config, exe built $($exe.LastWriteTime.ToString('yyyy-MM-dd HH:mm'))"

$outRoot = Join-Path $root 'out\package'
$dest = Join-Path $outRoot $name
if (Test-Path $dest) { Remove-Item -Recurse -Force $dest }
New-Item -ItemType Directory -Force $dest | Out-Null

# The game and the SDK's DLLs, and the Xbox 360 save importer (tools/save-import.cpp; with
# portable.txt beside it, it imports into the package's own user folder, as the game reads).
Copy-Item $exe.FullName $dest
Get-ChildItem $build -Filter *.dll | Copy-Item -Destination $dest
# Dock UI's Inter, for systems without Segoe UI (dock_ui_copy_fonts).
$fonts = Join-Path $build 'dock-fonts'
if (Test-Path $fonts) { Copy-Item -Recurse $fonts (Join-Path $dest 'dock-fonts') }

Copy-Item (Join-Path $build 'nhllegacy-import.exe') $dest

# The shader cache this PC built over every mode the routes play (shaders translated from the
# game's, the pipeline descriptions and the render target pipelines' keys, SDK patch 0017; the
# same on any GPU, the driver compiles them at boot).
# Without it a tester's first match compiles hundreds of shaders while it plays, and with
# background compilation on, draws whose shaders aren't ready yet are skipped: whole skaters
# showed black until theirs finished (tester log, 2026-12-12). Not in git: derived from the game.
$shaders = Join-Path $build 'cache\shaders\shareable'
if (Test-Path $shaders) {
    $shaderDest = Join-Path $dest 'cache\shaders\shareable'
    New-Item -ItemType Directory -Force $shaderDest | Out-Null
    Get-ChildItem $shaders -File | Where-Object { $_.Name -match '\.(xsh|rtv\.d3d12\.(xpso|xrtp))$' } |
        Copy-Item -Destination $shaderDest
} else {
    Write-Warning "No shader cache at ${shaders}: testers' first matches will compile shaders while they play"
}

# The Visual C++ runtime, app-local: the newest x64 CRT redistributable installed.
$vsRoots = 'C:\Program Files (x86)\Microsoft Visual Studio', 'C:\Program Files\Microsoft Visual Studio'
$crt = Get-ChildItem $vsRoots -Directory -Recurse -Depth 7 -Filter 'Microsoft.VC14*.CRT' -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match '\\Redist\\MSVC\\[\d.]+\\x64\\' } |
    Sort-Object { [version]($_.FullName -replace '.*\\MSVC\\([\d.]+)\\.*', '$1') } -Descending |
    Select-Object -First 1
if (-not $crt) { throw 'No Visual C++ x64 CRT redistributable found under Visual Studio' }
foreach ($dll in 'vcruntime140.dll', 'vcruntime140_1.dll', 'msvcp140.dll', 'msvcp140_atomic_wait.dll') {
    Copy-Item (Join-Path $crt.FullName $dll) $dest
}

# Tester files.
foreach ($f in 'README-TESTERS.txt', 'PATCH-NOTES.txt', 'nhllegacy.toml', 'Share Logs.cmd', 'share-logs.ps1') {
    Copy-Item (Join-Path $templates $f) $dest
}
Set-Content -Path (Join-Path $dest 'portable.txt') -Value 'This copy keeps its saves, logs and caches in this folder.' -Encoding utf8
Set-Content -Path (Join-Path $dest 'build-id.txt') -Value $buildId -Encoding utf8

# Licenses: the project's, the SDK's and its third-party components'.
$licenses = New-Item -ItemType Directory -Force (Join-Path $dest 'licenses')
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $licenses 'NHLLegacyRecomp-LICENSE.txt')
$sdkDir = (Select-String -Path (Join-Path $root 'out\build\win-amd64\CMakeCache.txt') -Pattern '^rexglue_DIR:[A-Z]+=(.*)$').Matches[0].Groups[1].Value
$sdkRoot = $sdkDir -replace '[\\/]lib[\\/]cmake[\\/].*$', ''
foreach ($f in 'rexglue-COPYING.txt', 'rexglue-NOTICE.txt') {
    $p = Join-Path $sdkRoot "bin\$f"
    if (Test-Path $p) { Copy-Item $p $licenses }
}
if (Test-Path (Join-Path $sdkRoot 'licenses')) {
    Copy-Item -Recurse (Join-Path $sdkRoot 'licenses') (Join-Path $licenses 'third-party')
}

# Symbols, kept here for crash reports.
$symbols = Join-Path $outRoot "$name-symbols.zip"
if (Test-Path $symbols) { Remove-Item $symbols }
& $SevenZip a -tzip -mx=5 $symbols (Join-Path $build '*.pdb') | Out-Null
if ($LASTEXITCODE) { throw "7-Zip failed on the symbols ($LASTEXITCODE)" }

# The zip and the self-extracting exe (it unpacks the folder where the user chooses).
$zip = Join-Path $outRoot "$name.zip"
$sfx = Join-Path $outRoot "$name.exe"
foreach ($p in $zip, $sfx) { if (Test-Path $p) { Remove-Item $p } }
Push-Location $outRoot
try {
    & $SevenZip a -tzip -mx=7 $zip $name | Out-Null
    if ($LASTEXITCODE) { throw "7-Zip failed on the zip ($LASTEXITCODE)" }
    $module = Join-Path (Split-Path -Parent $SevenZip) '7z.sfx'
    & $SevenZip a -t7z -mx=7 "-sfx$module" $sfx $name | Out-Null
    if ($LASTEXITCODE) { throw "7-Zip failed on the self-extracting exe ($LASTEXITCODE)" }
} finally { Pop-Location }

Write-Host $buildId
foreach ($p in $dest, $zip, $sfx, $symbols) {
    $size = if (Test-Path $p -PathType Leaf) { '{0:N0} MB' -f ((Get-Item $p).Length / 1MB) } else { '{0:N0} MB' -f ((Get-ChildItem $p -Recurse -File | Measure-Object Length -Sum).Sum / 1MB) }
    Write-Host ("  {0}  ({1})" -f $p, $size)
}
