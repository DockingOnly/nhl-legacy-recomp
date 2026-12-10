# Play each movie the offline game never reaches in place of the boot logo
# (--nhllegacy.vp6_replace) and check it against ffmpeg. One launch per movie, no screen needed.
#   pwsh -NoProfile -Command "& .\scripts\vp6-replace.ps1 [-Movies a,b] [-Out <dir>]"
param(
    [string[]]$Movies = @(
        'fe/movies/ntsc/attract_eng.vp6', 'fe/movies/ntsc/attract_fre.vp6',
        'fe/movies/ntsc/newFeatures.vp6', 'fe/movies/ntsc/replayWipe.vp6',
        'fe/movies/ntsc/sizzleEngSmall.vp6', 'fe/movies/ntsc/sizzleFreSmall.vp6',
        'fe/movies/ntsc/rivalryIntro.vp6', 'fe/movies/ntsc/scenarioDemo.vp6',
        'rendering/transition/transition_ReplayIn.vp6'),
    [string]$Out = (Join-Path $PSScriptRoot "..\out\vp6-dumps\replace-$(Get-Date -Format yyyyMMdd)")
)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
New-Item -ItemType Directory -Force $Out | Out-Null
$summary = Join-Path $Out 'summary.md'
"| movie | played | check |`n|---|---|---|" | Set-Content $summary
foreach ($m in $Movies) {
    $name = [IO.Path]::GetFileNameWithoutExtension($m)
    $dir = Join-Path $Out $name
    if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
    New-Item -ItemType Directory -Force $dir | Out-Null
    $route = if ($name -like 'attract*' -or $name -like 'newFeatures*') { 'boot-movie-long.txt' } else { 'boot-movie.txt' }
    Write-Host "=== $name ($route)"
    $played = 'yes'
    try {
        & (Join-Path $root 'scripts\autoplay.ps1') -Background -Label "vp6-replace-$name" `
            -StepsFile (Join-Path $root "scripts\routes\$route") `
            -Extra "--nhllegacy.vp6_replace=EAlogo=$m", "--nhllegacy.vp6_dump_dir=$dir" | Out-Null
    } catch { $played = "CRASH (game)" }
    $cap = Get-ChildItem (Join-Path $root 'captures') -Directory -Filter "*-vp6-replace-$name" | Sort-Object Name | Select-Object -Last 1
    if (-not (Select-String -Quiet -Path (Join-Path $cap.FullName 'nhllegacy.log') -Pattern 'replaced with')) { $played = 'not replaced' }
    $check = 'no dumps'
    if (Get-ChildItem $dir -Filter *.y4m) {
        python (Join-Path $root 'scripts\vp6-check.py') $dir --report (Join-Path $dir 'report.md') | Out-Null
        $check = if ($LASTEXITCODE -eq 0) { 'pass' } else { 'FAIL' }
        if ($check -eq 'pass') { Remove-Item (Join-Path $dir '*.y4m') }
    }
    "| $name | $played | $check |" | Add-Content $summary
    Write-Host "RESULT $name $played $check"
    Start-Sleep -Seconds 5
}
Write-Host "Summary: $summary"
