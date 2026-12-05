<#
.SYNOPSIS
  Runs one spike session and summarizes its frame pacing.

.DESCRIPTION
  Starts the build with a chosen render-target path, saves its log in
  captures\<time>-<label>\, and records every presented frame with PresentMon (SDK 0.13 removed
  the built-in perf_log_csv). When the game closes it prints frame-time statistics: average,
  median, 99th percentile, standard deviation and the share of frames that took more than 1.5x
  the median (visible stutter).

  PresentMon reads ETW events, which needs an elevated PowerShell (or membership in the
  Performance Log Users group). Without it, use -NoPresentMon and only the log is kept.

  Render-target paths (ReXGlue/Xenia names):
    any - let the backend choose
    fbo - Vulkan host framebuffers (fast, the path we want to be correct)
    fsi - Vulkan fragment shader interlock (accurate, slow, needs GPU support)
    rtv - D3D12 host render targets (fast)
    rov - D3D12 rasterizer-ordered views (accurate, slow)
  On Windows the SDK picks D3D12 when it's available, so rtv/rov are the paths that apply there.

  Always passed: --runtime.title_memory_mb=0. With the SDK's default 480 MB budget the game runs
  out of memory about a second after boot (a thread fails to start) and hangs.

.EXAMPLE
  .\scripts\run-spike.ps1 -RtPath rtv -Label match-rtv

.EXAMPLE
  .\scripts\run-spike.ps1 -RtPath rov -NoVsync -Extra '--gpu.xenos.native_2x_msaa=true'
#>
[CmdletBinding()]
param(
    [ValidateSet('any', 'fbo', 'fsi', 'rtv', 'rov')][string]$RtPath = 'any',
    [string]$Preset = 'win-amd64-relwithdebinfo',
    [switch]$NoVsync,
    [string]$Label,
    # Skip the PresentMon capture.
    [switch]$NoPresentMon,
    [string]$PresentMon = 'E:\Tools\PresentMon\PresentMon-2.6.1-x64.exe',
    # Extra command-line flags passed to the game as-is (SDK 0.13 form: --scope.name=value).
    [string[]]$Extra = @()
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
# SDK 0.13 layout: out\build\<configure preset>\<Config>\nhllegacy.exe
$config = @{ debug = 'Debug'; release = 'Release'; relwithdebinfo = 'RelWithDebInfo' }[($Preset -split '-')[-1]]
$exe = Join-Path $Root ("out\build\{0}\{1}\nhllegacy.exe" -f ($Preset -replace '-[^-]+$', ''), $config)
if (-not (Test-Path $exe)) { throw "Build not found: $exe. Run .\scripts\setup.ps1 first." }

if (-not $Label) { $Label = "rt-$RtPath" + $(if ($NoVsync) { '-novsync' } else { '' }) }
$dir = Join-Path $Root ("captures\{0:yyyyMMdd-HHmmss}-{1}" -f (Get-Date), $Label)
New-Item -ItemType Directory -Force -Path $dir | Out-Null
$csv = Join-Path $dir 'presentmon.csv'

$gameArgs = @("--game_data_root=$(Join-Path $Root 'game\extracted')", '--runtime.title_memory_mb=0')
# Only the loaded backend registers its settings, so pass the one that matches the path.
if ($RtPath -in 'rtv', 'rov') { $gameArgs += "--gpu.d3d12.render_target_path=$RtPath" }
elseif ($RtPath -in 'fbo', 'fsi') { $gameArgs += "--gpu.vulkan.render_target_path=$RtPath" }
if ($NoVsync) { $gameArgs += '--gpu.vsync=false' }
$gameArgs += $Extra

Write-Host "Running: $exe $($gameArgs -join ' ')" -ForegroundColor Cyan
Set-Content -Path (Join-Path $dir 'command.txt') -Value "$exe $($gameArgs -join ' ')"

$pm = $null
if (-not $NoPresentMon) {
    if (-not (Test-Path $PresentMon)) { throw "PresentMon not found: $PresentMon (use -PresentMon or -NoPresentMon)." }
    $pmArgs = @('--process_name', 'nhllegacy.exe', '--output_file', "`"$csv`"", '--v1_metrics',
        '--terminate_on_proc_exit', '--stop_existing_session', '--no_console_stats')
    $elevated = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)
    if (-not $elevated) {
        # PresentMon relaunches itself elevated; Windows asks you to allow it.
        Write-Host 'PresentMon needs admin rights: approve the Windows prompt to record frame times.' -ForegroundColor Yellow
        $pmArgs += '--restart_as_admin'
        Start-Process -FilePath $PresentMon -ArgumentList $pmArgs -WindowStyle Hidden
        Start-Sleep -Seconds 3
    } else {
        $pm = Start-Process -FilePath $PresentMon -ArgumentList $pmArgs -PassThru -WindowStyle Hidden `
            -RedirectStandardError (Join-Path $dir 'presentmon.err.txt')
        Start-Sleep -Seconds 1
    }
    if ($pm -and $pm.HasExited) {
        Write-Warning "PresentMon stopped at once (exit $($pm.ExitCode)); it usually needs an elevated shell. See presentmon.err.txt."
        $pm = $null
    }
}

# Start-Process joins arguments with spaces without quoting, and the project path may have spaces.
$quoted = $gameArgs | ForEach-Object { if ($_ -match '\s') { '"{0}"' -f $_ } else { $_ } }
$p = Start-Process -FilePath $exe -ArgumentList $quoted -WorkingDirectory (Split-Path $exe) -PassThru -Wait `
    -RedirectStandardOutput (Join-Path $dir 'nhllegacy.log') -RedirectStandardError (Join-Path $dir 'stderr.txt')
Write-Host "Exited with code $($p.ExitCode). Captures in $dir"
if ($pm) { $pm.WaitForExit(10000) | Out-Null; if (-not $pm.HasExited) { Stop-Process -Id $pm.Id -Force } }
elseif (-not $NoPresentMon) {
    # The elevated PresentMon stops by itself when the game exits; give it time to close the CSV.
    for ($i = 0; $i -lt 20 -and (Get-Process -Name 'PresentMon-*' -ErrorAction SilentlyContinue); $i++) { Start-Sleep -Milliseconds 500 }
}

# --- Frame-time summary ---------------------------------------------------------------------
if (-not (Test-Path $csv)) { Write-Warning 'No PresentMon CSV was written.'; return }
$rows = Import-Csv $csv
if (-not $rows) { Write-Warning 'The CSV is empty.'; return }
$col = ($rows[0].PSObject.Properties.Name | Where-Object { $_ -in 'MsBetweenPresents', 'FrameTime' } | Select-Object -First 1)
if (-not $col) {
    Write-Warning "No frame time column. Columns: $($rows[0].PSObject.Properties.Name -join ', ')"
    return
}
# Skip the first 120 presents (start-up), values are already in milliseconds.
$ms = $rows | Select-Object -Skip 120 | ForEach-Object { [double]$_.$col } | Where-Object { $_ -gt 0 }
if (-not $ms) { Write-Warning 'Too few frames to summarize.'; return }
$sorted = $ms | Sort-Object
$n = $sorted.Count
$avg = ($ms | Measure-Object -Average).Average
$median = $sorted[[int][math]::Floor($n * 0.5)]
$p99 = $sorted[[int][math]::Min($n - 1, [math]::Floor($n * 0.99))]
$sd = [math]::Sqrt((($ms | ForEach-Object { ($_ - $avg) * ($_ - $avg) }) | Measure-Object -Sum).Sum / $n)
$hitches = ($ms | Where-Object { $_ -gt 1.5 * $median }).Count
$summary = [ordered]@{
    frames            = $n
    'avg fps'         = [math]::Round(1000 / $avg, 1)
    'avg ms'          = [math]::Round($avg, 2)
    'median ms'       = [math]::Round($median, 2)
    'p99 ms'          = [math]::Round($p99, 2)
    'stdev ms'        = [math]::Round($sd, 2)
    'hitches >1.5x %' = [math]::Round(100.0 * $hitches / $n, 2)
}
$summary.GetEnumerator() | ForEach-Object { '{0,-16} {1}' -f $_.Key, $_.Value } | Tee-Object -FilePath (Join-Path $dir 'summary.txt')
