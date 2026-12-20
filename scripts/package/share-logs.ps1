# NHL Legacy Recomp: packs the newest logs, the newest crash dump, the settings file and a system
# summary (Windows, CPU, memory, graphics card and driver, controllers) into one zip in the
# "shared-logs" folder, for a bug report. Your Windows user name and PC name are replaced with
# <user> and <pc> in the logs and the summary. The crash dump (nhllegacy_crash_<date>.dmp, which
# the game writes in "logs" when it crashes) goes in as it is: a snapshot of the game's threads
# at the crash, whose folder paths can show your Windows user name. Saves and game files are
# never included.
param([int]$Logs = 5, [switch]$NoOpen)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$work = Join-Path ([IO.Path]::GetTempPath()) "nhllegacy-logs-$stamp"
New-Item -ItemType Directory -Force $work | Out-Null

function Hide-Names([string]$text) {
    foreach ($pair in @(@($env:USERPROFILE, '<home>'), @($env:USERNAME, '<user>'), @($env:COMPUTERNAME, '<pc>'))) {
        if ($pair[0]) { $text = $text.Replace($pair[0], $pair[1]) }
    }
    return $text
}

function Copy-Hidden([string]$from, [string]$to) {
    $text = [IO.File]::ReadAllText($from)
    [IO.File]::WriteAllText($to, (Hide-Names $text))
}

# The newest logs: the last session is the one that matters most.
$logDir = Join-Path $root 'logs'
$picked = @()
if (Test-Path $logDir) {
    $picked = @(Get-ChildItem $logDir -Filter *.log | Sort-Object LastWriteTime -Descending | Select-Object -First $Logs)
}
foreach ($log in $picked) { Copy-Hidden $log.FullName (Join-Path $work $log.Name) }

# The newest crash dump, if one of these sessions wrote it (not older than the oldest log).
$dump = $null
if ($picked) {
    $since = ($picked | Measure-Object -Property CreationTime -Minimum).Minimum
    $dump = Get-ChildItem $logDir -Filter *.dmp | Where-Object { $_.LastWriteTime -ge $since } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
}
if ($dump) { Copy-Item $dump.FullName (Join-Path $work $dump.Name) }

foreach ($name in 'nhllegacy.toml', 'build-id.txt') {
    $path = Join-Path $root $name
    if (Test-Path $path) { Copy-Hidden $path (Join-Path $work $name) }
}

# System summary.
$lines = New-Object System.Collections.Generic.List[string]
$lines.Add("Collected: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss zzz')")
try {
    $os = Get-CimInstance Win32_OperatingSystem
    $lines.Add("Windows: $($os.Caption) $($os.Version) build $($os.BuildNumber)")
    $lines.Add("Memory: $([math]::Round($os.TotalVisibleMemorySize / 1MB, 1)) GB")
} catch { $lines.Add("Windows: unknown ($($_.Exception.Message))") }
try {
    foreach ($cpu in Get-CimInstance Win32_Processor) {
        $lines.Add("CPU: $($cpu.Name.Trim()) ($($cpu.NumberOfCores) cores, $($cpu.NumberOfLogicalProcessors) threads)")
    }
} catch {}
try {
    foreach ($gpu in Get-CimInstance Win32_VideoController) {
        $lines.Add("GPU: $($gpu.Name), driver $($gpu.DriverVersion) ($($gpu.DriverDate)), $($gpu.CurrentHorizontalResolution)x$($gpu.CurrentVerticalResolution) at $($gpu.CurrentRefreshRate) Hz")
    }
} catch {}
try {
    # Gamepads only: not USB, storage or audio "controllers", nor a pad's speaker or microphone.
    $pads = @(Get-CimInstance Win32_PnPEntity | Where-Object {
            $_.Status -eq 'OK' -and
            $_.Name -match 'game controller|gamepad|xbox|dualsense|dualshock|joystick|pro controller|8bitdo' -and
            $_.Name -notmatch 'speaker|microphone|headset|audio|bus' } |
        Select-Object -ExpandProperty Name | Sort-Object -Unique)
    foreach ($pad in $pads) { $lines.Add("Controller: $pad") }
    if (-not $pads) { $lines.Add('Controller: none found') }
} catch {}
$files = Get-ChildItem $root -File | Sort-Object Name | ForEach-Object { "  $($_.Name)  $($_.Length)" }
$lines.Add('Files next to nhllegacy.exe:')
foreach ($f in $files) { $lines.Add($f) }
[IO.File]::WriteAllText((Join-Path $work 'system.txt'), (Hide-Names ($lines -join "`r`n")))

$outDir = Join-Path $root 'shared-logs'
New-Item -ItemType Directory -Force $outDir | Out-Null
$zip = Join-Path $outDir "NHLLegacy-logs-$stamp.zip"
Compress-Archive -Path (Join-Path $work '*') -DestinationPath $zip -Force
Remove-Item -Recurse -Force $work

Write-Host ''
$what = if ($dump) { "$($picked.Count) log(s), the crash dump from $($dump.LastWriteTime.ToString('yyyy-MM-dd HH:mm'))" } else { "$($picked.Count) log(s)" }
Write-Host "Packed $what and a system summary into:"
Write-Host "  $zip"
Write-Host ''
Write-Host 'Send this zip with your report: what you did, what you expected and what happened.'
if (-not $NoOpen) { Start-Process explorer.exe "/select,`"$zip`"" }
