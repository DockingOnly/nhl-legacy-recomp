<#
.SYNOPSIS
  Runs one autoplay route once per config in a matrix file and writes an index of the captures.

.DESCRIPTION
  Each config is a separate game launch, one at a time. The PC can't be used during the runs,
  since autoplay.ps1 needs the game window in front, unless -Background is given (the game runs
  the route itself with its window minimized; see autoplay.ps1).

.EXAMPLE
  .\scripts\run-matrix.ps1 -Matrix scripts\matrix\match-bugs.psd1
.EXAMPLE
  .\scripts\run-matrix.ps1 -Matrix scripts\matrix\match-bugs.psd1 -Only base,resolve-full
.EXAMPLE
  .\scripts\run-matrix.ps1 -Matrix scripts\matrix\fonts.psd1 -Background
#>
param(
    [Parameter(Mandatory)][string]$Matrix,
    # Overrides the matrix file's Route.
    [string]$Route,
    # Run only these configs, by name.
    [string[]]$Only,
    # Omit for the game's default (rtv).
    [ValidateSet('rtv', 'rov')][string]$RtPath,
    # Seconds between runs, so the GPU driver and the last process have time to let go.
    [int]$Gap = 5,
    # Runs in the background (autoplay.ps1 -Background), so the PC stays usable.
    [switch]$Background
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$m = Import-PowerShellDataFile (Resolve-Path $Matrix)
if (-not $Route) { $Route = $m.Route }
$Route = if ([IO.Path]::IsPathRooted($Route)) { $Route } else { Join-Path $Root $Route }
if (-not (Test-Path $Route)) { throw "Route not found: $Route" }
# A config with Repeat = n runs n times, as <name>-1 ... <name>-n.
$configs = @(foreach ($c in $m.Configs) {
    if (-not $c.ContainsKey('Repeat')) { $c; continue }
    foreach ($i in 1..$c.Repeat) { $r = $c.Clone(); $r.Name = "$($c.Name)-$i"; $r.Remove('Repeat'); $r }
}) | Where-Object { -not $Only -or $_.Name -in $Only -or ($_.Name -replace '-\d+$', '') -in $Only }
$configs = @($configs)
if (-not $configs) { throw 'No configs to run.' }

$set = [IO.Path]::GetFileNameWithoutExtension($Matrix)
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$index = Join-Path $Root "captures\$stamp-matrix-$set.md"
$rows = @("# Matrix $set, $stamp", '', "Route: ``$(Split-Path -Leaf $Route)``, render path ``$(if ($RtPath) { $RtPath } else { 'default (rtv)' })``$(if ($Background) { ', background (frontbuffer shots)' })", '',
    '| Config | Bug | Flags | Result | Captures |', '|---|---|---|---|---|')

foreach ($c in $configs) {
    $label = "$set-$($c.Name)"
    Write-Host "=== $($c.Name): $($c.Extra -join ' ')" -ForegroundColor Cyan
    $before = Get-Date
    $result = 'ok'
    try {
        $runArgs = @{ StepsFile = $Route; Label = $label; Extra = @($c.Extra) }
        if ($RtPath) { $runArgs.RtPath = $RtPath }
        if ($Background) { $runArgs.Background = $true }
        if ($c.ContainsKey('TitleMemoryMb')) { $runArgs.TitleMemoryMb = $c.TitleMemoryMb }
        & (Join-Path $PSScriptRoot 'autoplay.ps1') @runArgs
    } catch {
        $result = "failed: $($_.Exception.Message)"
        Write-Warning $result
    }
    $dir = Get-ChildItem (Join-Path $Root 'captures') -Directory -Filter "*-$label" |
        Where-Object { $_.CreationTime -ge $before.AddSeconds(-2) } | Sort-Object CreationTime | Select-Object -Last 1
    $where = if ($dir) { "``$($dir.Name)``" } else { '(none)' }
    $flags = @($c.Extra) + $(if ($c.ContainsKey('TitleMemoryMb')) { "--runtime.title_memory_mb=$($c.TitleMemoryMb)" })
    $rows += "| $($c.Name) | $($c.Bug) | ``$($flags -join ' ')`` | $result | $where |"
    $rows | Set-Content $index
    Start-Sleep -Seconds $Gap
}
Write-Host "Index: $index"
