<#
.SYNOPSIS
  Measures input latency in fullscreen on this PC's display: bench-match at 60 and 120 fps, with
  the low-latency hold on and off (M4, "lower input latency": VRR and fullscreen weren't measured).

.DESCRIPTION
  Four runs of scripts\routes\bench-match.txt (about 4 minutes each, 16 in all), fullscreen and in
  front, with --nhllegacy.frame_log. Don't use the PC while it runs: the game has to stay in front.
  Run it once with G-Sync/FreeSync on and once with it off (NVIDIA Control Panel > Set up G-SYNC),
  each with its own -Tag. Each run's capture folder keeps nhllegacy.log; the summary goes to
  captures\latency-<tag>-<time>.md and the console:
    - input to screen: the median of the 5-second medians (pad read to the frame on screen), and
      the swap / GPU / present / screen parts the same way;
    - late game frames: game frames over 1.5x the median, as a share of all game frames;
    - what the log says about the display: VRR found or not, exclusive fullscreen, the refresh.

.EXAMPLE
  .\scripts\latency-matrix.ps1 -Tag gsync-on
.EXAMPLE
  .\scripts\latency-matrix.ps1 -Tag gsync-off -Rates 120
#>
param(
    [Parameter(Mandatory)][string]$Tag,
    [int[]]$Rates = @(60, 120),
    [string[]]$LowLatency = @('true', 'false'),
    [string[]]$Extra = @()
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$rows = @()

function Get-Median([double[]]$v) {
    if (-not $v) { return [double]::NaN }
    $s = $v | Sort-Object
    return $s[[int][math]::Floor($s.Count / 2)]
}

foreach ($rate in $Rates) {
    foreach ($ll in $LowLatency) {
        while (Get-Process nhllegacy -ErrorAction SilentlyContinue) {
            Write-Host 'Waiting for another game run to finish...'; Start-Sleep 20
        }
        $label = "lat-$Tag-$rate-ll$(if ($ll -eq 'true') { 'on' } else { 'off' })"
        $args_ = @('--ui.fullscreen=true', "--nhllegacy.frame_rate=$rate",
                   "--nhllegacy.low_latency=$ll", '--nhllegacy.frame_log=true') + $Extra
        & (Join-Path $PSScriptRoot 'autoplay.ps1') -StepsFile (Join-Path $Root 'scripts\routes\bench-match.txt') `
            -Label $label -Background -Front -Extra $args_
        $dir = Get-ChildItem (Join-Path $Root 'captures') -Directory -Filter "*-$label" |
            Sort-Object Name | Select-Object -Last 1
        $log = Join-Path $dir.FullName 'nhllegacy.log'
        $text = Get-Content $log
        $parts = @{ swap = @(); gpu = @(); present = @(); screen = @(); total = @() }
        foreach ($line in $text | Select-String 'frames: latency of \d+ frames shown') {
            $m = [regex]::Match($line, 'input to swap ([\d.]+).*?command processor ([\d.]+).*?to present ([\d.]+).*?to screen ([\d.]+).*?input to screen ([\d.]+)')
            if ($m.Success) {
                $parts.swap += [double]$m.Groups[1].Value; $parts.gpu += [double]$m.Groups[2].Value
                $parts.present += [double]$m.Groups[3].Value; $parts.screen += [double]$m.Groups[4].Value
                $parts.total += [double]$m.Groups[5].Value
            }
        }
        $frames = 0; $late = 0
        foreach ($line in $text | Select-String 'frames: game ([\d.]+)/s, .* (\d+) over 1\.5x median') {
            $frames += [double]$line.Matches[0].Groups[1].Value * 5; $late += [int]$line.Matches[0].Groups[2].Value
        }
        $display = (($text | Select-String 'no VRR|VRR such as|whether it uses VRR|exclusive fullscreen' |
            Select-Object -First 3 |
            ForEach-Object { ($_.Line -replace '^.*nhllegacy: ', '').Trim() }) -join ' / ')
        $rows += [pscustomobject]@{
            Run = $label; InputToScreen = Get-Median $parts.total; ToSwap = Get-Median $parts.swap
            ToGpu = Get-Median $parts.gpu; ToPresent = Get-Median $parts.present
            ToScreen = Get-Median $parts.screen
            LatePct = if ($frames) { [math]::Round(100 * $late / $frames, 2) } else { [double]::NaN }
            Periods = $parts.total.Count; Display = $display; Dir = $dir.Name
        }
    }
}

$md = @("# Input latency, $Tag ($stamp)", '',
        'Medians of the 5-second medians, ms. Late = game frames over 1.5x the median.', '',
        '| Run | Input to screen | to swap | swap to GPU | to present | to screen | Late % | 5-s periods |',
        '|---|---|---|---|---|---|---|---|')
foreach ($r in $rows) {
    $md += "| $($r.Run) | $($r.InputToScreen) | $($r.ToSwap) | $($r.ToGpu) | $($r.ToPresent) | $($r.ToScreen) | $($r.LatePct) | $($r.Periods) |"
}
$md += ''
foreach ($r in $rows) { $md += "- $($r.Run) (``captures/$($r.Dir)``): $($r.Display)" }
$out = Join-Path $Root "captures\latency-$Tag-$stamp.md"
$md | Set-Content $out -Encoding utf8
$md | ForEach-Object { Write-Host $_ }
Write-Host "`nSummary: $out"
