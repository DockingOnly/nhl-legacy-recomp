<#
.SYNOPSIS
  Tiles a capture folder's screenshots into one labelled image (contact-sheet.png in that folder).
.EXAMPLE
  .\scripts\contact-sheet.ps1 captures\20261205-105507-playnow
#>
param(
    [Parameter(Mandatory)][string]$Dir,
    [string]$Filter = '*.png',
    [int]$Columns = 4,
    [int]$ThumbWidth = 400
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$files = Get-ChildItem (Resolve-Path $Dir) -Filter $Filter | Where-Object Name -ne 'contact-sheet.png' | Sort-Object Name
if (-not $files) { throw "No images in $Dir" }
$first = [System.Drawing.Image]::FromFile($files[0].FullName)
$tw = $ThumbWidth; $th = [int]($first.Height * $tw / $first.Width); $first.Dispose()
$label = 22
$rows = [math]::Ceiling($files.Count / $Columns)
$sheet = [System.Drawing.Bitmap]::new($Columns * $tw, $rows * ($th + $label))
$g = [System.Drawing.Graphics]::FromImage($sheet)
$g.Clear([System.Drawing.Color]::Black)
$g.InterpolationMode = 'HighQualityBicubic'
$font = [System.Drawing.Font]::new('Segoe UI', 11)
for ($i = 0; $i -lt $files.Count; $i++) {
    $x = ($i % $Columns) * $tw; $y = [math]::Floor($i / $Columns) * ($th + $label)
    $img = [System.Drawing.Image]::FromFile($files[$i].FullName)
    $g.DrawImage($img, $x, $y + $label, $tw, $th); $img.Dispose()
    $g.DrawString($files[$i].BaseName, $font, [System.Drawing.Brushes]::White, $x + 4, $y + 2)
}
$out = Join-Path (Resolve-Path $Dir) 'contact-sheet.png'
$sheet.Save($out, [System.Drawing.Imaging.ImageFormat]::Png)
$g.Dispose(); $sheet.Dispose()
$out
