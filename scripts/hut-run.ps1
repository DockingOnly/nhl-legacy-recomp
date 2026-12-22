<#
.SYNOPSIS
  One HUT run on the dev server: starts server\nhl_server.py from this checkout, plays a route
  with autoplay (-Background) on a copy of the saves, then stops the server it started.

.DESCRIPTION
  The game is the main checkout's build (scripts\autoplay.ps1 finds it beside itself), so pass
  -Repo when this script runs from a worktree. The server's log goes to
  <Repo>\captures\hut-slice\<Label>-server.log, every packet to <Label>-rec\session.jsonl
  there (tools\hut_check.py reads it), the run's captures to <Repo>\captures\<stamp>-<Label>.
  HUT's saves file is -HutSaves (deck.json beside it gives the deck, scripts\roster\hut-deck.py).
  Refuses to start while a nhllegacy.exe is running, unless -Alongside is given.

  -Internal uses the server inside the game instead: no Python, no ports to check, and HUT's save is
  in <Saves>\hut (-HutSaves is not used). It needs a build with --nhllegacy.hut; -GameCheckout names
  the checkout to take it from. The captures and the game files stay in <Repo>.

.EXAMPLE
  .\scripts\hut-run.ps1 -Route scripts\routes\hut-slice-collection.txt -Label hut-slice-collection
.EXAMPLE
  .\scripts\hut-run.ps1 -Internal -GameCheckout .claude\worktrees\m7-core -Route ... -Label hut-in-1
#>
param(
    [Parameter(Mandatory)][string]$Route,
    [Parameter(Mandatory)][string]$Label,
    [string]$Repo = 'E:\Dev\nhl legacy recomp',
    # The checkout whose build is run (its out\build\win-amd64\RelWithDebInfo).
    [string]$GameCheckout = $Repo,
    [switch]$Internal,
    # Keep the window on screen behind the others (autoplay -Visible): a minimized one skips its
    # presents, so --nhllegacy.frame_log needs this.
    [switch]$Visible,
    [string]$Saves = 'E:\Dev\nhl legacy recomp\out\hut-slice-saves',
    [string]$HutSaves = 'E:\Dev\nhl legacy recomp\out\hut-slice\hut.json',
    [string]$RosterVersion = '23qADY3Cn22f3NiZCO3xmIvN44D9H82v7P3A2M8Jd316lge51S1Tv3',
    [int]$Fps = 60,
    # Start even though another nhllegacy.exe is running. It must be on other saves.
    [switch]$Alongside,
    [string[]]$Extra = @()
)
$ErrorActionPreference = 'Stop'
if (-not $Alongside -and (Get-Process nhllegacy -ErrorAction SilentlyContinue)) { throw 'nhllegacy.exe is already running' }
$exe = Join-Path (Resolve-Path $GameCheckout).Path 'out\build\win-amd64\RelWithDebInfo\nhllegacy.exe'
if (-not (Test-Path $exe)) { throw "no build: $exe" }
# Builds before m7's core lane have online + online_keep_xuid; later ones have hut + hut_server.
$text = [IO.File]::ReadAllText($exe, [Text.Encoding]::Latin1)
$new = $text.Contains('hut_server')
if (-not $new -and -not $text.Contains('online_keep_xuid')) { throw "no HUT settings in $exe" }
$text = $null
if ($Internal -and -not $new) { throw "-Internal needs a build with --nhllegacy.hut: $exe" }
$online = if (-not $new) { '--nhllegacy.online=true', '--nhllegacy.online_keep_xuid=true' }
          elseif ($Internal) { '--nhllegacy.hut=true', '--nhllegacy.hut_server=internal', '--nhllegacy.net_log=true' }
          else { '--nhllegacy.hut=true', '--nhllegacy.hut_server=127.0.0.1' }
$gameArgs = @("--app.user_root=$Saves", '--nhllegacy.mods=false') + $online + "--nhllegacy.frame_rate=$Fps" + $Extra
# This checkout's autoplay, with <Repo> for the captures and the game files.
$autoplay = Join-Path $PSScriptRoot 'autoplay.ps1'
function Start-Route {
    & $autoplay -Root $Repo -Background -Visible:$Visible -Alongside:$Alongside -GameExe $exe -StepsFile $route -Label $Label -Extra $gameArgs 2>&1 |
        Select-Object -Last 8
}
$here = Split-Path -Parent $PSScriptRoot
$route = (Resolve-Path $Route).Path
if ($Internal) {
    Write-Host "the server is in the game: HUT's save is in $Saves\hut, the log is the game's"
    Start-Route
    return
}
$logDir = Join-Path $Repo 'captures\hut-slice'
New-Item -ItemType Directory -Force $logDir | Out-Null
$log = Join-Path $logDir "$Label-server.log"
# The server's ports. A server still listening on one means an earlier run's server is alive:
# refuse. An outgoing connection elsewhere can also sit on one as its local port (slice run a7:
# a browser's, on 5077), and the server's bind to 0.0.0.0 then fails; the game only ever
# connects to 127.0.0.1, so in that case the server is started bound to 127.0.0.1 instead,
# by patching asyncio.start_server's host before nhl_server.py runs (the script is unchanged).
$ports = 5077, 8008, 10041, 42124, 42125, 42127, 42128
$held = @(Get-NetTCPConnection -LocalPort $ports -ErrorAction SilentlyContinue)
$listening = @($held | Where-Object State -eq 'Listen')
if ($listening) {
    throw "server ports already listening: " +
        (($listening | ForEach-Object { "$($_.LocalPort) pid $($_.OwningProcess)" }) -join '; ')
}
$serverArgs = @("`"$here\server\nhl_server.py`"", '--log', "`"$log`"", '--hut-saves', "`"$HutSaves`"",
    '--roster-version', $RosterVersion, '--record', "`"$(Join-Path $logDir "$Label-rec")`"")
if ($held) {
    Write-Host ("ports held by other programs (" +
        (($held | ForEach-Object { "$($_.LocalPort) $($_.State) pid $($_.OwningProcess)" } | Sort-Object -Unique) -join '; ') +
        "); the server binds 127.0.0.1")
    $loopback = 'import asyncio, runpy, sys; o = asyncio.start_server; ' +
        'asyncio.start_server = lambda cb, host=None, port=None, **k: o(cb, ''127.0.0.1'', port, **k); ' +
        'sys.argv = sys.argv[1:]; sys.path.insert(0, __import__(''os'').path.dirname(sys.argv[0])); runpy.run_path(sys.argv[0], run_name=''__main__'')'
    $serverArgs = @('-c', "`"$loopback`"") + $serverArgs
}
$server = Start-Process python -PassThru -WindowStyle Hidden -RedirectStandardError "$log.stderr" -ArgumentList $serverArgs
try {
    # The server must hold all its ports before the game starts: another program can own one
    # (slice run a7: a browser's outgoing connection sat on 5077, the server died at bind, and
    # the game ran offline). Its stderr goes to <log>.stderr; the "listening" line says it is up.
    $deadline = (Get-Date).AddSeconds(10)
    while (-not ((Test-Path $log) -and (Select-String -Path $log -Pattern 'INFO listening on' -Quiet))) {
        if ($server.HasExited -or (Get-Date) -gt $deadline) {
            throw "the server didn't start listening (a port in use?); see $log.stderr"
        }
        Start-Sleep -Milliseconds 300
    }
    Start-Route
} finally {
    Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue
}
