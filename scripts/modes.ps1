# M2 offline modes: runs each scripts\routes\<prefix>-<name>.txt in the background (one launch
# per route) and writes a summary of how each run ended, for checking the shots by eye.
# -Prefix mode (default): the routes enter a mode from the PLAY menu and press A through its
# setup, so a run that ends "done" got through without a crash or hang; whether it reached play
# is in the shots. -Prefix online: the online and Community items (offline message or hang?).
# Each route runs on a fresh copy of the saves (the per-user folder, copied to out\mode-saves\<route>
# before the route, passed as --app.user_root and removed after it), because every mode run saves a
# new file and the main menu takes longer to appear the more there are: 14 more in a day moved it past
# the smoke test's main-menu shot (2026-12-13). -KeepSaves runs on the real saves. Each route has its
# own copy, so two calls with different -Modes can run at the same time with -Alongside.
# -SignIn (with -Prefix online): the same items with the network logged. The routes wait -MenuWait
# seconds at the main menu, where the game signs in to the server inside it, and the summary lists
# what each item asked that server that we don't serve.
#   pwsh -NoProfile -Command "& .\scripts\modes.ps1 [-Prefix mode|online] [-Modes nhl94,season] [-Out <file>] [-KeepSaves] [-SignIn] [-GameExe <exe>] [-Alongside]"
param(
    [string]$Prefix = 'mode',
    [string[]]$Modes = @(),
    [string]$Out = (Join-Path $PSScriptRoot "..\captures\$Prefix-$(Get-Date -Format yyyyMMdd-HHmmss).md"),
    [string[]]$Extra = @(),
    [switch]$KeepSaves,
    [switch]$SignIn,
    # Run this exe instead of the build (one made from a release's kit, scripts\kit-build.ps1).
    [string]$GameExe,
    # Start even though another nhllegacy.exe is running.
    [switch]$Alongside,
    [int]$MenuWait = 45
)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
if (-not $Modes) {
    $Modes = Get-ChildItem (Join-Path $root 'scripts\routes') -Filter "$Prefix-*.txt" |
        ForEach-Object { $_.BaseName -replace "^$Prefix-", '' }
}
"| route | result | capture | warnings |$(if ($SignIn) { ' not served |' })`n|---|---|---|---|$(if ($SignIn) { '---|' })" |
    Set-Content $Out
$saves = Join-Path $env:APPDATA 'NHLLegacyRecomp'
# The route as it is, or (-SignIn) a copy whose wait after the first "press a", which opens the main
# menu, is long enough for the sign-in.
function Get-Route([string]$Name) {
    $file = Join-Path $root "scripts\routes\$Name.txt"
    if (-not $SignIn) { return $file }
    $lines = @(Get-Content $file)
    $first = [Array]::IndexOf($lines, 'press a')
    if ($first -lt 0 -or $lines[$first + 1] -notmatch '^wait \d+$') { throw "$Name has no wait after its first press a" }
    $lines[$first + 1] = "wait $MenuWait"
    $dir = New-Item -ItemType Directory -Force (Join-Path $root 'out\mode-routes')
    $copy = Join-Path $dir "$Name.txt"
    $lines | Set-Content $copy
    return $copy
}
foreach ($m in $Modes) {
    Write-Host "=== $m"
    $result = 'done'
    try {
        $routeExtra = @($Extra)
        if ($SignIn) { $routeExtra += '--nhllegacy.net_log=true' }
        if (-not $KeepSaves -and (Test-Path $saves)) {
            # /MIR makes the copy match the real folder, dropping the last route's new saves.
            $scratch = Join-Path $root "out\mode-saves\$Prefix-$m"
            robocopy $saves $scratch /MIR /NFL /NDL /NJH /NJS /NP | Out-Null
            if ($LASTEXITCODE -ge 8) { throw "copying the saves failed (robocopy $LASTEXITCODE)" }
            $routeExtra += "--app.user_root=$($scratch -replace '\\', '/')"
        }
        $a = @{ Background = $true; Alongside = $Alongside; Label = "$Prefix-$m"; StepsFile = (Get-Route "$Prefix-$m") }
        if ($routeExtra) { $a.Extra = $routeExtra }
        if ($GameExe) { $a.GameExe = $GameExe }
        & (Join-Path $root 'scripts\autoplay.ps1') @a | Out-Null
    } catch { $result = "FAIL: $($_.Exception.Message -replace '\|', '/')" }
    if (-not $KeepSaves) { Remove-Item -Recurse -Force (Join-Path $root "out\mode-saves\$Prefix-$m") -ErrorAction SilentlyContinue }
    $cap = Get-ChildItem (Join-Path $root 'captures') -Directory -Filter "*-$Prefix-$m" | Sort-Object Name | Select-Object -Last 1
    $warn = @(Select-String -Path (Join-Path $cap.FullName 'nhllegacy.log') -Pattern 'load poll', 'crash report', 'Call to invalid' -SimpleMatch).Count
    $asked = ''
    if ($SignIn) {
        $asked = ' ' + (@(Select-String -Path (Join-Path $cap.FullName 'nhllegacy.log') -Pattern "hut: (.+) isn't served" |
            ForEach-Object { $_.Matches[0].Groups[1].Value } | Select-Object -Unique) -join ', ') + ' |'
    }
    "| $m | $result | $($cap.Name) | $warn |$asked" | Add-Content $Out
    Write-Host "RESULT $m $result"
}
Write-Host "Summary: $Out"
