# Runs an autoplay route on a fresh copy of the per-user saves (out\roster-saves), so roster
# saves made by the game never land in the real profile folder. Extra args pass through.
#   .\scripts\roster\run-route.ps1 -StepsFile scripts\routes\explore-rosters.txt [-Label x] [-Keep]
param(
    [Parameter(Mandatory)][string]$StepsFile,
    [string]$Label = 'rosters',
    [string[]]$Extra = @(),
    [switch]$Keep   # keep out\roster-saves as it is (don't refresh it from the real saves)
)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..\..')
$saves = Join-Path $env:APPDATA 'NHLLegacyRecomp'
$copy = Join-Path $root 'out\roster-saves'
if (-not $Keep -or -not (Test-Path $copy)) {
    robocopy $saves $copy /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
    if ($LASTEXITCODE -ge 8) { throw "copying the saves failed (robocopy $LASTEXITCODE)" }
}
$args2 = @($Extra) + "--app.user_root=$($copy -replace '\\', '/')"
& (Join-Path $root 'scripts\autoplay.ps1') -StepsFile $StepsFile -Label $Label -Background -Extra $args2
