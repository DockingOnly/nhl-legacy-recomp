<#
.SYNOPSIS
  Plays Play Now's pre-game once per home team with VP6 frame dumps on, and checks each launch's
  movies against ffmpeg (scripts/vp6-check.py).

.DESCRIPTION
  Each arena has its own scoreboard clip (nocache.big environment_<n>_half.vp6), played during
  the pre-game show after Starting Lineups; the clip number is the home team's place in
  alphabetical order by city (Anaheim 0, Montreal 15). Select Teams opens on the day's featured
  match with the pad on one side (home on 2026-12-09, away on 2026-12-10). Right twice puts the
  pad on the home side (away, CPU, home; right on home stays put), and down steps the home team
  to the next city. Launch k presses down k times, so -Homes 0..29 covers every team whatever
  the featured match.

  Runs in the background (autoplay.ps1 -Background), one launch at a time, about 5 minutes each.
  A launch's dumps go to <Out>\home-<k>; vp6-check writes report.md there, and the .y4m files
  are deleted when every movie passes (about 1.5 GB a launch). Results: <Out>\summary.md.

  -Environments plays clips no team has (31, 32 and 514, and the _full clips): each launch keeps
  the featured home team and replaces its clip through --nhllegacy.vp6_environment
  (src/nhllegacy_vp6.cpp), so the clip still plays through the game's own pre-game.

.EXAMPLE
  .\scripts\vp6-arenas.ps1
.EXAMPLE
  .\scripts\vp6-arenas.ps1 -Homes 3,7 -Keep
.EXAMPLE
  .\scripts\vp6-arenas.ps1 -Environments 31_half,32_half,514_half,0_full,1_full,2_full
#>
param(
    [int[]]$Homes = 0..29,
    # Clips to force instead (<id>_half or <id>_full); each launch keeps the featured home team.
    [string[]]$Environments,
    [string]$Out,
    # Seconds of pre-game to let play after Start on Starting Lineups.
    [int]$PreGame = 80,
    # Keep the .y4m dumps even when they pass.
    [switch]$Keep
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
if (-not $Out) { $Out = Join-Path $Root ("out\vp6-dumps\arenas-{0}" -f (Get-Date -Format 'yyyyMMdd-HHmm')) }
New-Item -ItemType Directory -Force $Out | Out-Null
$summary = Join-Path $Out 'summary.md'
if (-not (Test-Path $summary)) {
    Set-Content $summary -Encoding utf8 -Value @('# VP6 arena clips, one launch per home team', '',
        '| Home | Home team (shot) | Movies | Result | Captures |', '|---|---|---|---|---|')
}

$runs = if ($Environments) { $Environments } else { $Homes }
foreach ($run in $runs) {
    if ($Environments) { $k = 0; $name = "env-$run"; $flags = @("--nhllegacy.vp6_environment=$run") }
    else { $k = $run; $name = 'home-{0:d2}' -f $k; $flags = @() }
    $dir = Join-Path $Out $name
    New-Item -ItemType Directory -Force $dir | Out-Null
    # Same front end as scripts/routes/explore-teams.txt: Start, autosave notice, PLAY, PLAY NOW.
    $steps = @('wait 65', 'press start', 'wait 8', 'press a', 'wait 8', 'press a', 'wait 45',
        'press a', 'wait 15', 'shot 00-select-teams')
    $steps += @('press right', 'wait 1', 'press right', 'wait 1')
    if ($k -gt 0) { $steps += "press down $k" }
    $steps += @('wait 3', 'shot 01-home')
    # Select Teams, Select Jerseys, Advance to Gameplay, then A every 0.5 s for 22 s through the
    # load: an A press about 5.5 s into the load crashed MTL at NYR (2026-12-10), so each launch
    # is also a crash test of its home team. Presses a menu drops are caught by the later ones,
    # and A on Starting Lineups does nothing (it waits for Start).
    $steps += @('press a', 'wait 5', 'press a', 'wait 3.5', 'press a')
    foreach ($i in 1..40) { $steps += @('wait 0.5', 'press a') }
    $steps += @('wait 8', 'shot 02-lineups', 'press start', "shots 03-pregame 4 $([int]($PreGame / 4))")
    $label = "vp6-arena-$($name -replace '^home-', '')"
    Write-Host "=== $name" -ForegroundColor Cyan
    $crash = $null
    try {
        & (Join-Path $PSScriptRoot 'autoplay.ps1') -Background -Label $label -Steps $steps `
            -Extra (@("--nhllegacy.vp6_dump_dir=$dir") + $flags)
    } catch {
        $crash = "$_"
        Write-Host "Launch failed: $crash" -ForegroundColor Red
    }
    $cap = Get-ChildItem (Join-Path $Root 'captures') -Directory -Filter "*-$label" |
        Sort-Object Name | Select-Object -Last 1
    python (Join-Path $PSScriptRoot 'vp6-check.py') $dir --report (Join-Path $dir 'report.md')
    $ok = $LASTEXITCODE -eq 0
    # Each movie once, with how many times it played (arena clips repeat during the pre-game).
    $movies = @(Select-String -Path (Join-Path $dir 'report.md') -Pattern '^\| a\d+' |
        ForEach-Object { ($_.Line -split '\|')[2].Trim() -replace '^\w+-[0-9a-f]+-', '' } |
        Group-Object | ForEach-Object { if ($_.Count -gt 1) { "$($_.Name) x$($_.Count)" } else { $_.Name } })
    if ($ok -and -not $Keep) { Remove-Item (Join-Path $dir '*.y4m') }
    $result = if ($crash) { 'CRASH (game)' } elseif ($ok) { 'pass' } else { 'FAIL' }
    Add-Content $summary -Encoding utf8 -Value ("| {0} | ``{1}`` | {2} | {3} | ``{4}`` |" -f $(if ($Environments) { $run } else { "+$k" }),
        "$($cap.Name)\01-home.png", ($movies -join ', '), $result, $cap.Name)
    Start-Sleep -Seconds 5
}
Write-Host "Summary: $summary"
