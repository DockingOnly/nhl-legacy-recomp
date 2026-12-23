<#
.SYNOPSIS
  Runs the smoke tests: each test boots the game in the background, plays its route and compares
  the screenshots with reference images. Exit code 1 if any test fails.

.DESCRIPTION
  Tests and their shots are listed in tests\smoke.json: "boot" (launch to the PLAY menu, about
  2 minutes), "match" (Play Now to live play, about 5 minutes) and "match-direct" (EA's front-end
  bypass straight into a fixed match, no menu presses, about 3 minutes). Each runs with
  autoplay.ps1 -Background, so the PC stays usable. A test fails if the route doesn't finish, the
  game crashes or exits, or a shot doesn't match its reference (scripts\shot-check.py). Tests run
  at the shipped defaults: the build folder's nhllegacy.toml is moved aside for each launch and
  put back after it.

  Reference images are local (game imagery stays out of git): tests\reference\<test>\. Build
  them once per machine, and again after a change that is meant to alter what a screen shows,
  from runs you have checked by eye. -Reference runs each test -Runs times and builds from those;
  -From builds from capture folders you already have.

  A test with "saves": true in smoke.json (hut) never touches your own saves: each launch plays on
  a fresh copy of tests\reference\<test>-saves, so what it does there can't change the next run's
  shots. Make that folder once: copy a saves folder in which the test's screens look as they should.

  Run it after every build. The summary is captures\<stamp>-smoke.md.

.EXAMPLE
  .\scripts\smoke.ps1
.EXAMPLE
  .\scripts\smoke.ps1 -Only boot
.EXAMPLE
  .\scripts\smoke.ps1 -Reference -Only match -Runs 3
.EXAMPLE
  .\scripts\smoke.ps1 -Reference -Only boot -From 'captures\20261207-2*-fonts-launch-*'
#>
param(
    # Run only these tests, by name.
    [string[]]$Only,
    # Build the reference images instead of checking against them.
    [switch]$Reference,
    # -Reference: launches per test (at least 3).
    [int]$Runs = 3,
    # -Reference: build from these capture folders (globs) instead of new launches.
    [string[]]$From,
    # Extra game flags for every launch, e.g. '--gpu.d3d12.render_target_path=rov'.
    [string[]]$Extra = @(),
    # Seconds between launches, so the last process and the GPU driver have time to let go.
    [int]$Gap = 5,
    # Test this exe instead of the build (one made from a release's kit, scripts\kit-build.ps1).
    [string]$GameExe,
    # Start even though another nhllegacy.exe is running.
    [switch]$Alongside
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$tests = @((Get-Content (Join-Path $Root 'tests\smoke.json') -Raw | ConvertFrom-Json).tests |
    Where-Object { -not $Only -or $_.name -in $Only })
if (-not $tests) { throw "No such test: $($Only -join ', ')" }
if ($Reference -and -not $From -and $Runs -lt 3) { throw '-Reference needs -Runs 3 or more.' }
$python = (Get-Command python -ErrorAction Stop).Source
$check = Join-Path $PSScriptRoot 'shot-check.py'

# The build folder's own settings file (3x, 144 fps, ...) would change every shot: the references
# are at the shipped defaults. Each launch moves it aside and puts it back (2026-12-19: a boot
# failure on every shot was the developer's nhllegacy.toml, not the build).
$exe = if ($GameExe) { (Resolve-Path $GameExe).Path } else { Join-Path $Root 'out\build\win-amd64\RelWithDebInfo\nhllegacy.exe' }
$settingsFile = Join-Path (Split-Path $exe) 'nhllegacy.toml'
$settingsAside = "$settingsFile.smoke-aside"
if (Test-Path -LiteralPath $settingsAside) {
    throw "$settingsAside is left from an earlier run: put it back as nhllegacy.toml (or delete it) first."
}

# One background launch of a test's route; returns @{ Dir; Error }.
function Invoke-Route($t, [string]$label) {
    $before = Get-Date
    $err = $null
    # Its own saves, copied fresh for each launch (tests\smoke.json "saves").
    $saves = @()
    if ($t.saves) {
        $from = Join-Path $Root "tests\reference\$($t.name)-saves"
        if (-not (Test-Path -LiteralPath $from)) {
            return @{ Dir = $null; Error = "no saves to play on: make $from first (see smoke.ps1's description)" }
        }
        $copy = Join-Path $Root "out\smoke\$($t.name)-saves"
        # robocopy's exit codes below 8 are successes.
        robocopy $from $copy /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { return @{ Dir = $null; Error = "copying $from failed (robocopy $LASTEXITCODE)" } }
        $saves = @("--app.user_root=$copy")
    }
    $moved = Test-Path -LiteralPath $settingsFile
    if ($moved) { Move-Item -LiteralPath $settingsFile -Destination $settingsAside }
    try {
        # A test's own flags (tests\smoke.json "flags") come after -Extra's.
        $flags = @($Extra) + $saves + @($t.flags | Where-Object { $_ })
        & (Join-Path $PSScriptRoot 'autoplay.ps1') -StepsFile (Join-Path $Root $t.route) -Label $label `
            -Background -Alongside:$Alongside -GameExe $exe -Extra $flags | Out-Host
    } catch { $err = $_.Exception.Message; Write-Warning "$label failed: $err" }
    finally {
        if ($moved) {
            # The game may have written a fresh one at the defaults.
            if (Test-Path -LiteralPath $settingsFile) { Remove-Item -LiteralPath $settingsFile }
            Move-Item -LiteralPath $settingsAside -Destination $settingsFile
        }
    }
    $dir = Get-ChildItem (Join-Path $Root 'captures') -Directory -Filter "*-$label" |
        Where-Object { $_.CreationTime -ge $before.AddSeconds(-2) } | Sort-Object CreationTime | Select-Object -Last 1
    Start-Sleep -Seconds $Gap
    @{ Dir = $dir; Error = $err }
}

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$commit = (git -C $Root log -1 --format='%h %s' 2>$null)
$dirty = if (git -C $Root status --porcelain 2>$null) { ' (plus uncommitted changes)' } else { '' }

if ($Reference) {
    foreach ($t in $tests) {
        Write-Host "=== reference: $($t.name)" -ForegroundColor Cyan
        if ($From) {
            $dirs = @($From | ForEach-Object { Get-ChildItem (Join-Path $Root $_) -Directory -ErrorAction SilentlyContinue } |
                Select-Object -ExpandProperty FullName)
        } else {
            $dirs = @()
            foreach ($i in 1..$Runs) {
                $r = Invoke-Route $t "smoke-ref-$($t.name)-$i"
                if ($r.Error) { throw "Reference run $i of $($t.name) failed ($($r.Error)); fix that first." }
                $dirs += $r.Dir.FullName
            }
        }
        & $python $check build $t.name @dirs
        if ($LASTEXITCODE) { throw "Building the $($t.name) reference failed." }
        Write-Host "Check the reference by eye: tests\reference\$($t.name)\*.png (and *-mask.png: darkened blocks aren't compared)."
    }
    return
}

$flagNote = if ($Extra) { ', flags `' + ($Extra -join ' ') + '`' } else { '' }
$rows = @("# Smoke tests, $stamp", '', "Build: ``$commit``$dirty, ``$exe``$flagNote", '',
    '| Test | Result | Captures |', '|---|---|---|')
$failed = 0
foreach ($t in $tests) {
    Write-Host "=== $($t.name)" -ForegroundColor Cyan
    $r = Invoke-Route $t "smoke-$($t.name)"
    $where = if ($r.Dir) { "``$($r.Dir.Name)``" } else { '(none)' }
    if ($r.Error) {
        $result = "FAIL: $($r.Error)"
    } else {
        & $python $check check $t.name $r.Dir.FullName | Out-Host
        $result = switch ($LASTEXITCODE) {
            0 { 'pass' }
            1 { "FAIL: shots differ from the reference (see ``$($r.Dir.Name)\check\report.md``)" }
            default { "FAIL: shot-check couldn't run (exit $LASTEXITCODE)" }
        }
    }
    if ($result -ne 'pass') { $failed++ }
    $rows += "| $($t.name) | $result | $where |"
}
$rows += '', $(if ($failed) { "**$failed of $($tests.Count) failed.**" } else { "**All $($tests.Count) passed.**" })
$index = Join-Path $Root "captures\$stamp-smoke.md"
$rows | Set-Content $index
$rows | Write-Host
Write-Host "Summary: $index"
exit [int]($failed -gt 0)
