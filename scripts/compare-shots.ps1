<#
.SYNOPSIS
  Puts the same screenshot from several capture folders side by side, labelled by folder.

.DESCRIPTION
  Use it after run-matrix.ps1: each config's capture folder ends in -<matrix>-<config>, so the
  label is the part after the matrix name. Optionally crops a region (in screenshot pixels) to
  compare details such as a player's helmet.

.EXAMPLE
  .\scripts\compare-shots.ps1 -Pattern '20261205-1*-match-bugs-*' -Shot 04-skip-01
.EXAMPLE
  .\scripts\compare-shots.ps1 -Pattern '*-match-bugs-*' -Shot 04-skip-01 -Crop '540,220,240,200' -Scale 2
#>
param(
    # Capture folder name pattern, under captures\.
    [Parameter(Mandatory)][string]$Pattern,
    # Screenshot name without .png.
    [Parameter(Mandatory)][string]$Shot,
    # x,y,width,height in screenshot pixels; the whole image when omitted.
    [string]$Crop,
    [double]$Scale = 0.5,
    [int]$Columns = 3,
    [string]$Out
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$Root = Split-Path -Parent $PSScriptRoot
$dirs = Get-ChildItem (Join-Path $Root 'captures') -Directory -Filter $Pattern | Sort-Object Name |
    Where-Object { Test-Path (Join-Path $_.FullName "$Shot.png") }
if (-not $dirs) { throw "No capture folder matching '$Pattern' has $Shot.png" }

$first = [System.Drawing.Image]::FromFile((Join-Path $dirs[0].FullName "$Shot.png"))
$c = if ($Crop) { [int[]]($Crop -split '[,\s]+') }
$src = if ($Crop) { [System.Drawing.Rectangle]::new($c[0], $c[1], $c[2], $c[3]) }
       else { [System.Drawing.Rectangle]::new(0, 0, $first.Width, $first.Height) }
$first.Dispose()
$tw = [int]($src.Width * $Scale); $th = [int]($src.Height * $Scale); $label = 22
$rows = [math]::Ceiling($dirs.Count / $Columns)
$sheet = [System.Drawing.Bitmap]::new([math]::Min($Columns, $dirs.Count) * $tw, $rows * ($th + $label))
$g = [System.Drawing.Graphics]::FromImage($sheet)
$g.Clear([System.Drawing.Color]::Black)
$g.InterpolationMode = if ($Scale -ge 1) { 'NearestNeighbor' } else { 'HighQualityBicubic' }
$font = [System.Drawing.Font]::new('Segoe UI', 11)
for ($i = 0; $i -lt $dirs.Count; $i++) {
    $x = ($i % $Columns) * $tw; $y = [math]::Floor($i / $Columns) * ($th + $label)
    $img = [System.Drawing.Image]::FromFile((Join-Path $dirs[$i].FullName "$Shot.png"))
    $g.DrawImage($img, [System.Drawing.Rectangle]::new($x, $y + $label, $tw, $th), $src, 'Pixel'); $img.Dispose()
    $name = $dirs[$i].Name -replace '^\d{8}-\d{6}-', ''
    $g.DrawString($name, $font, [System.Drawing.Brushes]::White, $x + 4, $y + 2)
}
if (-not $Out) { $Out = Join-Path $Root "captures\compare-$Shot$(if ($Crop) { '-crop' }).png" }
$sheet.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose(); $sheet.Dispose()
$Out
