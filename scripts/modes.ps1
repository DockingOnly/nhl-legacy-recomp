# M2 offline modes: runs each scripts\routes\<prefix>-<name>.txt in the background (one launch
# per route) and writes a summary of how each run ended, for checking the shots by eye.
# -Prefix mode (default): the routes enter a mode from the PLAY menu and press A through its
# setup, so a run that ends "done" got through without a crash or hang; whether it reached play
# is in the shots. -Prefix online: the online and Community items (offline message or hang?).
#   pwsh -NoProfile -Command "& .\scripts\modes.ps1 [-Prefix mode|online] [-Modes nhl94,season] [-Out <file>]"
param(
    [string]$Prefix = 'mode',
    [string[]]$Modes = @(),
    [string]$Out = (Join-Path $PSScriptRoot "..\captures\$Prefix-$(Get-Date -Format yyyyMMdd-HHmmss).md"),
    [string[]]$Extra = @()
)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
if (-not $Modes) {
    $Modes = Get-ChildItem (Join-Path $root 'scripts\routes') -Filter "$Prefix-*.txt" |
        ForEach-Object { $_.BaseName -replace "^$Prefix-", '' }
}
"| route | result | capture | warnings |`n|---|---|---|---|" | Set-Content $Out
foreach ($m in $Modes) {
    Write-Host "=== $m"
    $result = 'done'
    try {
        $a = @{ Background = $true; Label = "$Prefix-$m"; StepsFile = (Join-Path $root "scripts\routes\$Prefix-$m.txt") }
        if ($Extra) { $a.Extra = $Extra }
        & (Join-Path $root 'scripts\autoplay.ps1') @a | Out-Null
    } catch { $result = "FAIL: $($_.Exception.Message -replace '\|', '/')" }
    $cap = Get-ChildItem (Join-Path $root 'captures') -Directory -Filter "*-$Prefix-$m" | Sort-Object Name | Select-Object -Last 1
    $warn = @(Select-String -Path (Join-Path $cap.FullName 'nhllegacy.log') -Pattern 'load poll', 'crash report', 'Call to invalid' -SimpleMatch).Count
    "| $m | $result | $($cap.Name) | $warn |" | Add-Content $Out
    Write-Host "RESULT $m $result"
}
Write-Host "Summary: $Out"
