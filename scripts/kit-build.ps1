<#
.SYNOPSIS
Builds the game from a release's build kit the way the launcher does, to test a kit on this PC.

.DESCRIPTION
Follows Dock UI's launcher core (wpf/Dock.Launcher, BuildPipeline.cs) step by step:
  prepare    copy buildkit\source to a work folder, point the manifest at the game folder,
             configure (Ninja, Release, the Build Tools' Clang, CMake and Ninja, the kit's SDK)
  recompile  the nhllegacy_codegen target, then configure again to pick up the generated code
  compile    the whole build, with as many jobs as the launcher would use
  finish     nhllegacy.exe and the DLLs into the install folder (what the launcher copies), plus
             what NHL Legacy's launcher profile will have to add (AfterInstall)
Each stage is timed; the summary goes to <Work>\..\kit-build.json.

Run it in the Build Tools' x64 environment, as the launcher does:
  cmd /c "E:\Dev\devenv.cmd pwsh -NoProfile -File scripts\kit-build.ps1"

The game folder is only read (the code generator reads default.xex).
#>
param(
    [string]$Release = (Join-Path $PSScriptRoot '..\out\release'),
    # An unpacked disc (the folder with default.xex).
    [string]$Game = (Join-Path $PSScriptRoot '..\game\extracted'),
    [string]$Work = (Join-Path $PSScriptRoot '..\out\kit-test\work'),
    [string]$Install = (Join-Path $PSScriptRoot '..\out\kit-test\install'),
    # 0: what the launcher picks (one per CPU thread, one per GB of RAM past 2 GB).
    [int]$Jobs = 0
)

$ErrorActionPreference = 'Stop'
$Release = (Resolve-Path $Release).Path
$Game = (Resolve-Path $Game).Path
$Work = [IO.Path]::GetFullPath($Work)
$Install = [IO.Path]::GetFullPath($Install)
if (-not (Test-Path (Join-Path $Game 'default.xex'))) { throw "$Game has no default.xex." }
$kitSource = Join-Path $Release 'buildkit\source'
$kitSdk = Join-Path $Release 'buildkit\sdk'
foreach ($p in $kitSource, $kitSdk) { if (-not (Test-Path $p)) { throw "$p is missing: not a release folder." } }

# The Build Tools' own tools, as Dock.Launcher's Toolchain finds them.
if (-not $env:VCINSTALLDIR -or -not $env:DevEnvDir) { throw 'Run this in the Build Tools x64 environment (E:\Dev\devenv.cmd).' }
$clang = Join-Path $env:VCINSTALLDIR 'Tools\Llvm\x64\bin\clang.exe'
$clangxx = Join-Path $env:VCINSTALLDIR 'Tools\Llvm\x64\bin\clang++.exe'
$cmake = Join-Path $env:DevEnvDir 'CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$ninja = Join-Path $env:DevEnvDir 'CommonExtensions\Microsoft\CMake\Ninja\ninja.exe'
foreach ($p in $clang, $clangxx, $cmake, $ninja) { if (-not (Test-Path $p)) { throw "$p not found." } }
$slash = { param($p) $p -replace '\\', '/' }

if ($Jobs -le 0) {
    $ramGb = [math]::Round((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB)
    $Jobs = [math]::Clamp([math]::Min([Environment]::ProcessorCount, [math]::Max(1, $ramGb - 2)), 1, 64)
}

$times = [ordered]@{}
function Step([string]$name, [scriptblock]$body) {
    Write-Host "== $name"
    $watch = [Diagnostics.Stopwatch]::StartNew()
    & $body
    $times[$name] = [math]::Round($watch.Elapsed.TotalSeconds, 1)
    Write-Host ("   {0} s" -f $times[$name])
}
function Run([string]$exe, [string[]]$arguments, [string]$log) {
    & $exe @arguments *>> $log
    if ($LASTEXITCODE -ne 0) { throw "$([IO.Path]::GetFileName($exe)) failed ($LASTEXITCODE); see $log" }
}

$src = Join-Path $Work 'src'
$bin = Join-Path $Work 'bin'
$log = Join-Path (Split-Path $Work) 'kit-build.log'
if (Test-Path $Work) { Remove-Item -Recurse -Force $Work }
New-Item -ItemType Directory -Force $Work | Out-Null
Set-Content $log "kit-build $(Get-Date -Format s): $Release -> $Work, $Jobs jobs"
$configure = @('-S', $src, '-B', $bin, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
    "-DCMAKE_C_COMPILER=$(& $slash $clang)", "-DCMAKE_CXX_COMPILER=$(& $slash $clangxx)",
    "-DCMAKE_MAKE_PROGRAM=$(& $slash $ninja)", "-DCMAKE_PREFIX_PATH=$(& $slash $kitSdk)", '-Wno-dev')

Step 'prepare' {
    Copy-Item -Recurse $kitSource $src
    # The launcher's WriteManifest: game_root and the entry point name the player's game folder.
    $manifest = Join-Path $src 'nhllegacy_manifest.toml'
    $g = (& $slash $Game) -replace '"', '\"'
    $text = Get-Content $manifest -Raw
    $text = $text -replace '(?m)^game_root\s*=.*$', "game_root = `"$g`""
    $text = $text -replace '(?m)^file_path\s*=.*$', "file_path = `"$g/default.xex`""
    Set-Content $manifest $text -NoNewline
    Run $cmake $configure $log
}
Step 'recompile' {
    Run $cmake @('--build', $bin, '--target', 'nhllegacy_codegen') $log
    Run $cmake $configure $log
}
Step 'compile' {
    Run $cmake @('--build', $bin, '--parallel', "$Jobs") $log
}
Step 'finish' {
    if (Test-Path $Install) { Remove-Item -Recurse -Force $Install }
    New-Item -ItemType Directory -Force $Install | Out-Null
    # What Dock.Launcher's FinishAsync copies.
    Copy-Item (Join-Path $bin 'nhllegacy.exe') $Install
    Get-ChildItem $bin -Filter *.dll | Copy-Item -Destination $Install
    # What NHL Legacy's launcher profile has to add (GameProfile.AfterInstall): Dock UI's fonts
    # and the save importer.
    $fonts = Join-Path $bin 'dock-fonts'
    if (Test-Path $fonts) { Copy-Item -Recurse $fonts (Join-Path $Install 'dock-fonts') }
    $import = Join-Path $bin 'nhllegacy-import.exe'
    if (Test-Path $import) { Copy-Item $import $Install }
}

$generated = Get-ChildItem -Recurse -File (Join-Path $src 'generated') -ErrorAction SilentlyContinue
$summary = [ordered]@{
    release = (Get-Content (Join-Path $Release 'buildkit\kit.json') -Raw | ConvertFrom-Json)
    jobs = $Jobs
    cpu_threads = [Environment]::ProcessorCount
    seconds = $times
    total_seconds = [math]::Round(($times.Values | Measure-Object -Sum).Sum, 1)
    generated_files = @($generated).Count
    generated_mb = [math]::Round((($generated | Measure-Object Length -Sum).Sum) / 1MB)
    work_mb = [math]::Round(((Get-ChildItem -Recurse -File $Work | Measure-Object Length -Sum).Sum) / 1MB)
    installed = @(Get-ChildItem -Recurse -File $Install | ForEach-Object { $_.FullName.Substring($Install.Length + 1) })
}
$summary | ConvertTo-Json -Depth 5 | Set-Content (Join-Path (Split-Path $Work) 'kit-build.json')
$summary | ConvertTo-Json -Depth 5
