<#
.SYNOPSIS
  Runs the game unattended: presses pad buttons from a script and saves window screenshots.

.DESCRIPTION
  The keyboard acts as pad 1 (hid.mnk_mode) with fixed key bindings, so a run needs no controller.
  The game window must stay in front while the script runs: don't use the PC during a run.

  With -Background the game runs the steps itself (src/nhllegacy_autoplay.cpp): the pad is an
  input driver inside the game, screenshots are read from the game's frontbuffer in guest memory,
  and the window is minimized with the sound muted, so the PC stays usable. Shots are the game's
  1280x720 frame (not the window), and record isn't available.

  Steps are strings, run in order:
    wait <seconds>            wait
    press <button> [count]    tap a pad input: a b x y start back guide, up down left right (d-pad),
                              lb rb lt rt, lup ldown lleft lright ls (left stick), rup ... rs (right)
    hold <button> <seconds>   hold a pad button
    shot <name>               save <capture dir>\<name>.png
    shots <name> <n> <secs>   save n screenshots, one every <secs> seconds (<name>-01.png ...)
    follow <seconds>          with -Background: run the steps added to <capture dir>\live.txt while
                              the game runs, until an "end" line or that long
    record <name> <secs> [fps] record the window to <name>.mp4 with ffmpeg (default 60 fps) in the
                              background; the next steps run while it records

.EXAMPLE
  .\scripts\autoplay.ps1 -Label boot -Steps 'wait 40','shot title','press start','wait 5','shot menu'
.EXAMPLE
  .\scripts\autoplay.ps1 -StepsFile scripts\routes\match.txt -Extra '--gpu.xenos.readback_resolve=full'
.EXAMPLE
  .\scripts\autoplay.ps1 -StepsFile scripts\routes\fonts.txt -Background
#>
param(
    [string[]]$Steps = @(),
    [string]$StepsFile,
    [string]$Label = 'autoplay',
    # D3D12 render-target path; omit for the game's default (rtv, set in src\nhllegacy_settings.cpp).
    [ValidateSet('rtv', 'rov')][string]$RtPath,
    [string]$Preset = 'win-amd64-relwithdebinfo',
    [int]$Width = 1280,
    [int]$Height = 720,
    [string[]]$Extra = @(),
    # runtime.title_memory_mb; -1 uses the game's default (0, no cap: the SDK's 480 hangs at boot).
    [int]$TitleMemoryMb = -1,
    # Kill the game this many seconds after the last step (0 = leave it running).
    [int]$KillAfter = 3,
    # The game runs the steps itself with its window minimized; the PC stays usable.
    [switch]$Background,
    # With -Background: keep the window on screen, sent behind other windows, instead of minimized.
    # A minimized window skips its presents, so frame timing (--nhllegacy.frame_log) needs this.
    [switch]$Visible,
    # With -Background: leave the window where it opens, in front (fullscreen frame-timing runs).
    [switch]$Front,
    # Run this exe instead of the build (e.g. an unpacked test package from scripts\package.ps1).
    [string]$GameExe,
    # Don't pass --game_data_root: the game finds its files itself (next to the exe or in its toml).
    [switch]$AutoGameRoot,
    # Run the game on only the first N logical processors (12 is a 6-core CPU with SMT), to see
    # how it does on a smaller CPU than this one. 0 = all.
    [int]$Cpus = 0,
    # Start even though another nhllegacy.exe is running (with -Background, on its own saves).
    [switch]$Alongside,
    # Where captures\ and game\extracted are (a worktree has neither).
    [string]$Root = (Split-Path -Parent $PSScriptRoot)
)
$ErrorActionPreference = 'Stop'
# SDK 0.13 layout: out\build\<configure preset>\<Config>\nhllegacy.exe
$config = @{ debug = 'Debug'; release = 'Release'; relwithdebinfo = 'RelWithDebInfo' }[($Preset -split '-')[-1]]
$exe = Join-Path $Root ("out\build\{0}\{1}\nhllegacy.exe" -f ($Preset -replace '-[^-]+$', ''), $config)
if ($GameExe) { $exe = (Resolve-Path $GameExe).Path }
if (-not (Test-Path $exe)) { throw "Game not built: $exe" }
if ($StepsFile) { $Steps += Get-Content $StepsFile | Where-Object { $_ -match '\S' -and $_ -notmatch '^\s*#' } }
$Steps = @($Steps | ForEach-Object { $_ -split '[;,]' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if (-not $Steps) { throw 'No steps given (-Steps or -StepsFile).' }
if ($Background) {
    $rec = @($Steps | Where-Object { $_ -match '^record\b' })
    if ($rec) { throw "record needs the screen; run without -Background ($($rec[0]))." }
}

# Pad input -> (hid.keybind_* name, key name for the setting, Windows virtual-key code).
# All 25 bindings are set so none of the SDK defaults can clash with these keys. Arrow keys are
# avoided because their setting names aren't known yet; letters and Return/Backspace are.
$Buttons = [ordered]@{
    a      = @('a', 'J', 0x4A); b = @('b', 'K', 0x4B); x = @('x', 'U', 0x55); y = @('y', 'I', 0x49)
    start  = @('start', 'Return', 0x0D); back = @('back', 'Backspace', 0x08); guide = @('guide', 'Home', 0x24)
    up     = @('dpad_up', 'T', 0x54); down = @('dpad_down', 'G', 0x47)
    left   = @('dpad_left', 'F', 0x46); right = @('dpad_right', 'H', 0x48)
    lb     = @('left_shoulder', 'Q', 0x51); rb = @('right_shoulder', 'E', 0x45)
    lt     = @('left_trigger', 'Z', 0x5A); rt = @('right_trigger', 'C', 0x43)
    lup    = @('lstick_up', 'W', 0x57); ldown = @('lstick_down', 'S', 0x53)
    lleft  = @('lstick_left', 'A', 0x41); lright = @('lstick_right', 'D', 0x44); ls = @('lstick_press', 'V', 0x56)
    rup    = @('rstick_up', 'Numpad8', 0x68); rdown = @('rstick_down', 'Numpad2', 0x62)
    rleft  = @('rstick_left', 'Numpad4', 0x64); rright = @('rstick_right', 'Numpad6', 0x66); rs = @('rstick_press', 'Tab', 0x09)
}

# Don't run alongside another copy of the game unless told to (another test may be using the machine). A copy
# that was just killed can take a while to go (seen: over 20 s), so give it a minute first.
# A process that has exited but that something still holds a handle to (seen after a RenderDoc
# run) still lists; it isn't running, so it doesn't count.
function Get-RunningGame { @(Get-Process -Name nhllegacy -ErrorAction SilentlyContinue | Where-Object { -not $_.HasExited }) }
if (-not $Alongside) {
    $other = Get-RunningGame
    if ($other) { $other | Wait-Process -Timeout 60 -ErrorAction SilentlyContinue }
    if (Get-RunningGame) { throw 'nhllegacy.exe is already running; not starting a second copy (-Alongside allows one).' }
}

Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class AutoWin {
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr v);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref POINT p);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int cx, int cy, uint flags);
    [DllImport("user32.dll")] static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")] static extern uint MapVirtualKey(uint code, uint type);
    public static void Minimize(IntPtr h) { ShowWindow(h, 7); } // SW_SHOWMINNOACTIVE
    // HWND_BOTTOM, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE
    public static void SendToBack(IntPtr h) { SetWindowPos(h, new IntPtr(1), 0, 0, 0, 0, 0x13); }
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    public static void Init() { SetProcessDpiAwarenessContext(new IntPtr(-4)); }
    public static bool Focus(IntPtr h) {
        if (GetForegroundWindow() == h) return true;
        // Windows only lets a process take the foreground after input; a stray Alt tap allows it.
        keybd_event(0x12, 0, 0, UIntPtr.Zero); keybd_event(0x12, 0, 2, UIntPtr.Zero);
        ShowWindow(h, 9); SetForegroundWindow(h);
        return GetForegroundWindow() == h;
    }
    static uint Flags(byte vk) { return (vk >= 0x21 && vk <= 0x28) ? 1u : 0u; } // extended keys
    public static void Down(byte vk) { keybd_event(vk, (byte)MapVirtualKey(vk, 0), Flags(vk), UIntPtr.Zero); }
    public static void Up(byte vk) { keybd_event(vk, (byte)MapVirtualKey(vk, 0), Flags(vk) | 2, UIntPtr.Zero); }
    // Client area in screen pixels: left, top, width, height.
    public static int[] ClientArea(IntPtr h) {
        RECT r; GetClientRect(h, out r); POINT p = new POINT(); ClientToScreen(h, ref p);
        return new int[] { p.X, p.Y, r.R - r.L, r.B - r.T };
    }
    // Move the window so its client area's top-left corner is at (x, y); size and z-order kept.
    public static void MoveClientTo(IntPtr h, int x, int y) {
        RECT w; GetWindowRect(h, out w); int[] c = ClientArea(h);
        SetWindowPos(h, IntPtr.Zero, w.L + x - c[0], w.T + y - c[1], 0, 0, 0x1 | 0x4 | 0x10); // NOSIZE NOZORDER NOACTIVATE
    }
}
'@
[AutoWin]::Init()

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$dir = Join-Path $Root "captures\$stamp-$Label"
New-Item -ItemType Directory -Force -Path $dir | Out-Null

$gameArgs = @(if (-not $AutoGameRoot) { "--game_data_root=$(Join-Path $Root 'game\extracted')" })
$gameArgs += @("--ui.fullscreen=false", "--ui.window_width=$Width", "--ui.window_height=$Height")
# A crash writes its dump (logs\ next to the exe) and shows no box: nothing would close it.
$gameArgs += '--nhllegacy.crash_box=false'
if ($TitleMemoryMb -ge 0) { $gameArgs += "--runtime.title_memory_mb=$TitleMemoryMb" }
if ($RtPath) { $gameArgs += "--gpu.d3d12.render_target_path=$RtPath" }
if ($Background) {
    $gameArgs += '--hid.drivers=autoplay', "--nhllegacy.autoplay_dir=$dir", '--apu.mute=true'
} else {
    $gameArgs += '--hid.mnk_mode=true'
    foreach ($b in $Buttons.Values) { $gameArgs += "--hid.keybind_$($b[0])=$($b[1])" }
}
$gameArgs += $Extra
$quoted = $gameArgs | ForEach-Object { if ($_ -match '\s') { "`"$_`"" } else { $_ } }
"$exe $($gameArgs -join ' ')" | Set-Content (Join-Path $dir 'command.txt')
$Steps | Set-Content (Join-Path $dir 'steps.txt')

$p = Start-Process -FilePath $exe -ArgumentList $quoted -WorkingDirectory (Split-Path $exe) -PassThru `
    -RedirectStandardOutput (Join-Path $dir 'nhllegacy.log') -RedirectStandardError (Join-Path $dir 'stderr.txt')
$t0 = Get-Date
if ($Cpus -gt 0) { $p.ProcessorAffinity = [IntPtr]([long][math]::Pow(2, $Cpus) - 1) }
# In -Background runs the game writes steps.log, so this script's own lines go to autoplay.log.
$logName = if ($Background) { 'autoplay.log' } else { 'steps.log' }
function Log($msg) { $line = '{0,7:0.0}s {1}' -f ((Get-Date) - $t0).TotalSeconds, $msg; Write-Host $line; Add-Content (Join-Path $dir $logName) $line }
function Window {
    for ($i = 0; $i -lt 100; $i++) {
        $p.Refresh(); if ($p.HasExited) { throw "Game exited (code $($p.ExitCode))." }
        if ($p.MainWindowHandle -ne 0) {
            if (-not $script:checkedBindings) {
                $script:checkedBindings = $true
                $bad = Select-String -Path (Join-Path $dir 'nhllegacy.log') -Pattern 'names no input', 'no key named' -SimpleMatch
                if ($bad) { throw "A key binding didn't parse, see nhllegacy.log: $($bad[0].Line)" }
            }
            Hold-Window $p.MainWindowHandle
            return $p.MainWindowHandle
        }
        Start-Sleep -Milliseconds 200
    }
    throw 'No game window.'
}
# The window gets moved a few seconds after it opens (not by the game's code: the place differs
# every run), and ddagrab's recording region is fixed, so keep the window where it first opened.
$script:pin = $null
function Hold-Window([IntPtr]$h) {
    $r = [AutoWin]::ClientArea($h)
    if (-not $script:pin) { $script:pin = $r[0], $r[1]; return }
    if ($r[0] -ne $script:pin[0] -or $r[1] -ne $script:pin[1]) {
        [AutoWin]::MoveClientTo($h, $script:pin[0], $script:pin[1])
        Log "window was moved to $($r[0]),$($r[1]); moved it back to $($script:pin -join ',')"
    }
}
function Wait([double]$secs) {
    $end = (Get-Date).AddSeconds($secs)
    while ((Get-Date) -lt $end) {
        $p.Refresh(); if (-not $p.HasExited -and $p.MainWindowHandle -ne 0) { Hold-Window $p.MainWindowHandle }
        Start-Sleep -Milliseconds ([int][math]::Max(0, [math]::Min(250, ($end - (Get-Date)).TotalMilliseconds)))
    }
}
function Press([string]$name, [double]$holdSec = 0.25) {
    $b = $Buttons[$name]; if (-not $b) { throw "Unknown button '$name'." }
    $h = Window; if (-not [AutoWin]::Focus($h)) { Log "warning: couldn't bring the game to the front" }
    [AutoWin]::Down([byte]$b[2]); Start-Sleep -Milliseconds ([int]($holdSec * 1000)); [AutoWin]::Up([byte]$b[2])
}
# Window video through ffmpeg's ddagrab (Desktop Duplication, so it sees the flip-model swap
# chain). Assumes the window is on the primary monitor. Near-lossless so single-frame glitches
# survive the encode.
$script:recorders = @()
function Record([string]$name, [double]$secs, [int]$fps = 60) {
    $h = Window; [void][AutoWin]::Focus($h)
    $r = [AutoWin]::ClientArea($h)
    $script:recordRect = $r -join ','
    Log "recording window area x,y,w,h = $script:recordRect"
    $w = $r[2] - ($r[2] % 2); $hgt = $r[3] - ($r[3] % 2)
    $src = "ddagrab=output_idx=0:framerate=${fps}:offset_x=$($r[0]):offset_y=$($r[1]):video_size=${w}x${hgt},hwdownload,format=bgra"
    $out = Join-Path $dir "$name.mp4"
    $ffArgs = @('-hide_banner', '-loglevel', 'error', '-y', '-f', 'lavfi', '-i', $src, '-t', $secs,
        '-c:v', 'libx264', '-preset', 'ultrafast', '-crf', '10', '-pix_fmt', 'yuv444p', "`"$out`"")
    $script:recorders += Start-Process -FilePath ffmpeg -ArgumentList $ffArgs -PassThru -WindowStyle Hidden `
        -RedirectStandardError (Join-Path $dir "$name.ffmpeg.txt")
}

function Shot([string]$name) {
    $h = Window; [void][AutoWin]::Focus($h)
    $r = [AutoWin]::ClientArea($h); if ($r[2] -le 0 -or $r[3] -le 0) { Log "warning: no client area for $name"; return }
    # A recording's region is fixed when it starts, so say if the window has moved since.
    if ($script:recordRect -and ($r -join ',') -ne $script:recordRect) {
        Log "warning: window area is now $($r -join ','), recording region was $script:recordRect"
    }
    $bmp = [System.Drawing.Bitmap]::new($r[2], $r[3])
    try {
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.CopyFromScreen($r[0], $r[1], 0, 0, $bmp.Size); $g.Dispose()
        $bmp.Save((Join-Path $dir "$name.png"), [System.Drawing.Imaging.ImageFormat]::Png)
    } finally { $bmp.Dispose() }
}

# A crashed game keeps its window open, so read the log for a crash report before each step.
# Only the part written since the last check is read.
$script:logPos = 0
# The SDK's crash report comes first, then the game writes its dump and logs where: wait for that
# line (or the exit) before the game is stopped, and copy the dump into the run's folder.
function Wait-CrashDump {
    $path = Join-Path $dir 'nhllegacy.log'
    $end = (Get-Date).AddSeconds(150)
    while ((Get-Date) -lt $end) {
        $fs = [System.IO.File]::Open($path, 'Open', 'Read', 'ReadWrite')
        try { $text = [System.IO.StreamReader]::new($fs).ReadToEnd() } finally { $fs.Dispose() }
        $m = [regex]::Match($text, 'nhllegacy: crash dump (.+?\.dmp)([^\r\n]*)')
        if ($m.Success) {
            if ($m.Groups[2].Value -match '^ failed') { return "; dump$($m.Groups[2].Value)" }
            $dump = $m.Groups[1].Value
            if (Test-Path $dump) { Copy-Item $dump $dir }
            Log "crash dump: $dump$($m.Groups[2].Value)"
            return "; dump $(Split-Path -Leaf $dump)"
        }
        $p.Refresh(); if ($p.HasExited) { return '; no dump' }
        Start-Sleep -Milliseconds 250
    }
    return '; no dump line in 150 s'
}
function Assert-NotCrashed {
    $path = Join-Path $dir 'nhllegacy.log'
    $fs = [System.IO.File]::Open($path, 'Open', 'Read', 'ReadWrite')
    try {
        if ($fs.Length -le $script:logPos) { return }
        [void]$fs.Seek([math]::Max(0, $script:logPos - 64), 'Begin')
        $text = [System.IO.StreamReader]::new($fs).ReadToEnd()
        $script:logPos = $fs.Length
    } finally { $fs.Dispose() }
    $m = [regex]::Match($text, '[^\n]*(crash report|Call to invalid)[^\n]*')
    if ($m.Success) {
        $dump = if ($m.Value -match 'crash report') { Wait-CrashDump } else { '' }
        throw "Game crashed: $($m.Value.Trim())$dump"
    }
}

# -Background: the game runs the steps and writes steps.log. Show its lines, minimize the window
# once it opens, and stop on "done", "failed: ...", a crash, an exit, or the time budget.
function Read-Lines([string]$path) {
    if (-not (Test-Path $path)) { return @() }
    $fs = [System.IO.File]::Open($path, 'Open', 'Read', 'ReadWrite')
    try { return @([System.IO.StreamReader]::new($fs).ReadToEnd() -split "`r?`n" | Where-Object { $_ }) } finally { $fs.Dispose() }
}
function Step-Seconds([string]$s) {
    $w = -split $s
    switch ($w[0]) {
        'wait' { [double]$w[1] }
        'press' { 0.6 * $(if ($w.Count -gt 2) { [int]$w[2] } else { 1 }) }
        'hold' { [double]$w[2] }
        'follow' { [double]$w[1] }
        'shots' { [int]$w[2] * ([double]$w[3] + 0.2) }
        default { 0.2 }
    }
}
function Run-Background {
    $budget = [int](($Steps | ForEach-Object { Step-Seconds $_ } | Measure-Object -Sum).Sum + 120)
    $deadline = $t0.AddSeconds($budget)
    $shown = 0; $minimized = $false
    while ($true) {
        $p.Refresh()
        if (-not $minimized -and -not $p.HasExited -and $p.MainWindowHandle -ne 0) {
            if ($Front) {
                $minimized = $true; Log 'window left in front'
            } elseif ($Visible) {
                [AutoWin]::SendToBack($p.MainWindowHandle); $minimized = $true; Log 'window sent to the back'
            } else {
                [AutoWin]::Minimize($p.MainWindowHandle); $minimized = $true; Log 'window minimized'
            }
        }
        Assert-NotCrashed
        $lines = Read-Lines (Join-Path $dir 'steps.log')
        for (; $shown -lt $lines.Count; $shown++) { Write-Host $lines[$shown] }
        $last = if ($lines) { $lines[-1] } else { '' }
        if ($last -match '^\s*[\d.]+s done$') { return }
        if ($last -match 'failed: (.*)$') { throw "Route failed: $($Matches[1])" }
        if ($p.HasExited) { throw "Game exited (code $($p.ExitCode))." }
        if ((Get-Date) -gt $deadline) { throw "The route didn't finish in $budget s." }
        Start-Sleep -Milliseconds 500
    }
}
# The game writes shots as .bmp; keep .png like the foreground runs.
function Convert-Shots {
    foreach ($f in Get-ChildItem $dir -Filter *.bmp) {
        $img = [System.Drawing.Image]::FromFile($f.FullName)
        try { $img.Save([IO.Path]::ChangeExtension($f.FullName, '.png'), [System.Drawing.Imaging.ImageFormat]::Png) } finally { $img.Dispose() }
        Remove-Item $f.FullName
    }
}

try {
    if ($Background) {
        Run-Background
    } else {
        foreach ($s in $Steps) {
            $w = -split $s
            Assert-NotCrashed
            Log $s
            switch ($w[0]) {
                'wait' { Wait ([double]$w[1]) }
                'press' {
                    $n = if ($w.Count -gt 2) { [int]$w[2] } else { 1 }
                    for ($i = 0; $i -lt $n; $i++) { Press $w[1]; Start-Sleep -Milliseconds 350 }
                }
                'hold' { Press $w[1] ([double]$w[2]) }
                'shot' { Shot $w[1] }
                'record' { Record $w[1] ([double]$w[2]) $(if ($w.Count -gt 3) { [int]$w[3] } else { 60 }) }
                'shots' {
                    for ($i = 1; $i -le [int]$w[2]; $i++) { Shot ('{0}-{1:00}' -f $w[1], $i); Start-Sleep -Milliseconds ([int]([double]$w[3] * 1000)) }
                }
                default { throw "Unknown step '$s'." }
            }
        }
    }
    if ($KillAfter -gt 0) { Start-Sleep -Seconds $KillAfter }
} finally {
    foreach ($r in $script:recorders) { if (-not $r.WaitForExit(15000)) { Stop-Process -Id $r.Id -Force } }
    $p.Refresh()
    if ($KillAfter -gt 0 -and -not $p.HasExited) {
        # The process can linger after the kill (GPU teardown); the next run must not see it.
        $killed = Get-Date
        Stop-Process -Id $p.Id -Force
        $gone = $p.WaitForExit(120000)
        Log ('stopped the game ({0} after {1:0.0} s)' -f $(if ($gone) { 'exited' } else { 'still there' }), ((Get-Date) - $killed).TotalSeconds)
    }
    elseif ($p.HasExited) { Log "game exited with code $($p.ExitCode)" }
    if ($Background) { Convert-Shots }
    Write-Host "Captures in $dir"
}
