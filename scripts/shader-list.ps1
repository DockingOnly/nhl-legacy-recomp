<#
.SYNOPSIS
Writes assets\shaders\454109EC.shaders, the shader list the game builds its shader cache from.

.DESCRIPTION
The list says where each shader of this PC's shader cache (the build folder's cache\shaders\
shareable, which every scripted run adds to) is on the disc, and holds the pipelines made from
them; no microcode (src\nhllegacy_shaders.cpp). The game writes it as it starts, with
--nhllegacy.shader_list: this script runs the build for 20 s with a copy of the saves, then prints
the game's summary. Rebuild the game afterwards to put the new list in the exe, and commit it.

Refresh it when runs have added shaders: the summary's count against the last list's (LOG.md).

.EXAMPLE
pwsh -NoProfile -File .\scripts\shader-list.ps1
#>
param(
    # The saves the run uses (never the real ones: the game rewrites PROFILE and friends).
    [string]$UserRoot = (Join-Path (Split-Path $PSScriptRoot) 'out\kit-test\saves'),
    [string]$Out = (Join-Path (Split-Path $PSScriptRoot) 'assets\shaders\454109EC.shaders')
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path $UserRoot)) { throw "No saves copy at $UserRoot; pass -UserRoot." }
$slash = { param($p) $p -replace '\\', '/' }
& (Join-Path $PSScriptRoot 'autoplay.ps1') -Steps 'wait 20' -Label shader-list -Background `
    -Extra "--app.user_root=$(& $slash $UserRoot)", "--nhllegacy.shader_list=$(& $slash $Out)" *> $null
$capture = Get-ChildItem (Join-Path (Split-Path $PSScriptRoot) 'captures') -Directory -Filter '*-shader-list' |
    Sort-Object Name | Select-Object -Last 1
$lines = Select-String -Path (Join-Path $capture.FullName 'nhllegacy.log') -Pattern 'nhllegacy: shader list'
if (-not $lines) { throw "The game wrote no shader list; see $($capture.FullName)\nhllegacy.log" }
$lines | ForEach-Object { $_.Line.Substring(24) }
