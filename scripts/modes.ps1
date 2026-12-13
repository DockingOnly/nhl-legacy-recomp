# M2 offline modes: runs each scripts\routes\<prefix>-<name>.txt in the background (one launch
# per route) and writes a summary of how each run ended, for checking the shots by eye.
# -Prefix mode (default): the routes enter a mode from the PLAY menu and press A through its
# setup, so a run that ends "done" got through without a crash or hang; whether it reached play
# is in the shots. -Prefix online: the online and Community items (offline message or hang?).
# Each route runs on a fresh copy of the saves (out\mode-saves, copied from the per-user folder
# before every route, passed as --app.user_root), because every mode run saves a new file and the
# main menu takes longer to appear the more there are: 14 more in a day moved it past the smoke
# test's main-menu shot (2026-12-13). -KeepSaves runs on the real saves.
#   pwsh -NoProfile -Command "& .\scripts\modes.ps1 [-Prefix mode|online] [-Modes nhl94,season] [-Out <file>] [-KeepSaves]"
param(
    [string]$Prefix = 'mode',
    [string[]]$Modes = @(),
    [string]$Out = (Join-Path $PSScriptRoot "..\captures\$Prefix-$(Get-Date -Format yyyyMMdd-HHmmss).md"),
    [string[]]$Extra = @(),
    [switch]$KeepSaves
)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
if (-not $Modes) {
    $Modes = Get-ChildItem (Join-Path $root 'scripts\routes') -Filter "$Prefix-*.txt" |
        ForEach-Object { $_.BaseName -replace "^$Prefix-", '' }
}
"| route | result | capture | warnings |`n|---|---|---|---|" | Set-Content $Out
$saves = Join-Path $env:APPDATA 'NHLLegacyRecomp'
$scratch = Join-Path $root 'out\mode-saves'
foreach ($m in $Modes) {
    Write-Host "=== $m"
    $result = 'done'
    try {
        $routeExtra = @($Extra)
        if (-not $KeepSaves -and (Test-Path $saves)) {
            # /MIR makes the copy match the real folder, dropping the last route's new saves.
            robocopy $saves $scratch /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
            if ($LASTEXITCODE -ge 8) { throw "copying the saves failed (robocopy $LASTEXITCODE)" }
            $routeExtra += "--app.user_root=$($scratch -replace '\\', '/')"
        }
        $a = @{ Background = $true; Label = "$Prefix-$m"; StepsFile = (Join-Path $root "scripts\routes\$Prefix-$m.txt") }
        if ($routeExtra) { $a.Extra = $routeExtra }
        & (Join-Path $root 'scripts\autoplay.ps1') @a | Out-Null
    } catch { $result = "FAIL: $($_.Exception.Message -replace '\|', '/')" }
    $cap = Get-ChildItem (Join-Path $root 'captures') -Directory -Filter "*-$Prefix-$m" | Sort-Object Name | Select-Object -Last 1
    $warn = @(Select-String -Path (Join-Path $cap.FullName 'nhllegacy.log') -Pattern 'load poll', 'crash report', 'Call to invalid' -SimpleMatch).Count
    "| $m | $result | $($cap.Name) | $warn |" | Add-Content $Out
    Write-Host "RESULT $m $result"
}
Write-Host "Summary: $Out"
