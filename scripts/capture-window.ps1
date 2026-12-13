<#
.SYNOPSIS
  Screenshots a game window every few seconds until the game exits. For sessions a person
  plays, such as Xenia Canary reference shots for comparison with the recomp.
.EXAMPLE
  .\scripts\capture-window.ps1 -Exe E:\Tools\xenia-canary\xenia_canary.exe -GameArgs '"<iso>"' -Label canary
.EXAMPLE
  .\scripts\capture-window.ps1 -ProcessName nhllegacy -Label recomp-manual
#>
[CmdletBinding()]
param(
    # Program to start. Without it, waits for -ProcessName to be running.
    [string]$Exe,
    [string]$GameArgs = '',
    [string]$ProcessName,
    [string]$Label = 'window',
    [double]$Every = 3,
    # Stop after this many seconds (0 = when the game exits).
    [int]$MaxSeconds = 0
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Add-Type -AssemblyName System.Drawing
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class CapWin {
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr v);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr h, ref POINT p);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr h);
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    public static void Init() { SetProcessDpiAwarenessContext(new IntPtr(-4)); }
    public static int[] ClientArea(IntPtr h) {
        if (IsIconic(h)) return new int[] { 0, 0, 0, 0 };
        RECT r; GetClientRect(h, out r); POINT p = new POINT(); ClientToScreen(h, ref p);
        return new int[] { p.X, p.Y, r.R - r.L, r.B - r.T };
    }
}
'@
[CapWin]::Init()

$dir = Join-Path $Root ("captures\{0:yyyyMMdd-HHmmss}-{1}" -f (Get-Date), $Label)
New-Item -ItemType Directory -Force -Path $dir | Out-Null
if ($Exe) {
    $p = Start-Process -FilePath $Exe -ArgumentList $GameArgs -WorkingDirectory (Split-Path $Exe) -PassThru
} else {
    if (-not $ProcessName) { throw 'Give -Exe or -ProcessName.' }
    while (-not ($p = Get-Process -Name $ProcessName -ErrorAction SilentlyContinue | Where-Object { -not $_.HasExited } | Select-Object -First 1)) { Start-Sleep 1 }
}
Write-Host "Capturing $($p.ProcessName) every $Every s to $dir"
$t0 = Get-Date; $n = 0
while ($true) {
    $p.Refresh()
    if ($p.HasExited) { break }
    if ($MaxSeconds -gt 0 -and ((Get-Date) - $t0).TotalSeconds -ge $MaxSeconds) { break }
    $h = $p.MainWindowHandle
    if ($h -ne 0) {
        $r = [CapWin]::ClientArea($h)
        if ($r[2] -gt 0 -and $r[3] -gt 0) {
            $n++
            $bmp = [System.Drawing.Bitmap]::new($r[2], $r[3])
            try {
                $g = [System.Drawing.Graphics]::FromImage($bmp)
                $g.CopyFromScreen($r[0], $r[1], 0, 0, $bmp.Size); $g.Dispose()
                $name = '{0:000}-{1:0000}s.png' -f $n, ((Get-Date) - $t0).TotalSeconds
                $bmp.Save((Join-Path $dir $name), [System.Drawing.Imaging.ImageFormat]::Png)
            } finally { $bmp.Dispose() }
        }
    }
    Start-Sleep -Milliseconds ([int]($Every * 1000))
}
Write-Host "$n screenshots in $dir"
