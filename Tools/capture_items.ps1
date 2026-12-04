<#
.SYNOPSIS
  FPG item screen test - launches the game with -FPGItemTest and saves screenshots.

.DESCRIPTION
  The pawn fills the HUD slots with demo items (thumbnails rendered in-game by
  AFPGItemPhotoBooth), shows the full thumbnail grid, then views the world item
  gallery (overview + close-ups) and quits.
  Output: Saved/Screenshots/WindowsEditor/FPG_ITEMS_<n>_<view>.png
  See docs/06 section 6.8.

.EXAMPLE
  .\Tools\capture_items.ps1
  .\Tools\capture_items.ps1 -ThumbEV -1 -ThumbLight 1.5
#>
[CmdletBinding()]
param(
    [string]$Map = 'MAP_SEOUL',
    [string]$EngineDir = 'D:\UE_5.8',
    [string]$Level = '/Engine/Maps/Templates/Template_Default',
    [double]$ThumbEV = [double]::NaN,
    [double]$ThumbLight = [double]::NaN,
    [int]$TimeoutSec = 300,
    [int]$MinShots = 8
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $PSScriptRoot
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$ShotDir = Join-Path $RepoRoot 'Saved\Screenshots\WindowsEditor'

Get-ChildItem $ShotDir -Filter 'FPG_ITEMS_*' -ErrorAction SilentlyContinue | Remove-Item

$Args = @("`"$UProject`"", $Level, '-game', '-LiveCoding=false', '-windowed', '-ResX=1600', '-ResY=900',
          "-FPGMap=$Map", '-FPGItemTest', '-nosplash', '-log=FPGItemTest.log')
if (-not [double]::IsNaN($ThumbEV))    { $Args += "-FPGThumbEV=$ThumbEV" }
if (-not [double]::IsNaN($ThumbLight)) { $Args += "-FPGThumbLight=$ThumbLight" }

$Proc = Start-Process -FilePath $Exe -ArgumentList $Args -PassThru
if (-not $Proc.WaitForExit($TimeoutSec * 1000)) {
    $Proc.Kill()
    Write-Host 'TIMEOUT' -ForegroundColor Red
    exit 1
}

$Shots = @(Get-ChildItem $ShotDir -Filter 'FPG_ITEMS_*.png' -ErrorAction SilentlyContinue | Sort-Object Name)
$Shots | ForEach-Object { Write-Host "  $($_.Name)" }
if ($Shots.Count -lt $MinShots) {
    Write-Host "only $($Shots.Count)/$MinShots screenshots - see Saved/Logs/FPGItemTest.log" -ForegroundColor Red
    exit 1
}
Write-Host "Item screen test captured -> $ShotDir" -ForegroundColor Green
