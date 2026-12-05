<#
.SYNOPSIS
  FPG map blockout visual test - launches the game per map and saves screenshots.

.DESCRIPTION
  For each map in DT_MapLayout, starts the game with -FPGMap=<Id> -FPGAutoShot.
  The pawn takes 3 shots (pilot view with HUD, oblique overview, top-down) and quits.
  Output: Saved/Screenshots/WindowsEditor/FPG_<MapId>_<n>_<view>.png
  Close the Unreal Editor first is NOT required (this does not build).
  See docs/05 section 5.6 and AFPGMapBlockout.

.EXAMPLE
  .\Tools\capture_maps.ps1
  .\Tools\capture_maps.ps1 -Maps MAP_SEOUL,MAP_LONDON
#>
[CmdletBinding()]
param(
    [string[]]$Maps = @('MAP_NEW_YORK', 'MAP_LONDON', 'MAP_SHANGHAI', 'MAP_KENYA', 'MAP_SEOUL', 'MAP_SPACE'),
    [string]$EngineDir = 'D:\UE_5.8',
    [string]$Level = '/Engine/Maps/Templates/Template_Default',
    [int]$TimeoutSec = 300
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $PSScriptRoot
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$ShotDir = Join-Path $RepoRoot 'Saved\Screenshots\WindowsEditor'
$Failed = @()

foreach ($Map in $Maps) {
    Write-Host "=== $Map ===" -ForegroundColor Cyan
    Get-ChildItem $ShotDir -Filter "FPG_${Map}_*" -ErrorAction SilentlyContinue | Remove-Item

    $Args = @("`"$UProject`"", $Level, '-game', '-LiveCoding=false', '-windowed', '-ResX=1280', '-ResY=720',
              "-FPGMap=$Map", '-FPGAutoShot', '-nosplash', "-log=FPGAutoShot_$Map.log")
    $Proc = Start-Process -FilePath $Exe -ArgumentList $Args -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) {
        $Proc.Kill()
        Write-Host "  TIMEOUT" -ForegroundColor Red
        $Failed += $Map
        continue
    }

    $Shots = @(Get-ChildItem $ShotDir -Filter "FPG_${Map}_*.png" -ErrorAction SilentlyContinue)
    if ($Shots.Count -lt 3) {
        Write-Host "  only $($Shots.Count)/3 screenshots - see Saved/Logs/FPGAutoShot_$Map.log" -ForegroundColor Red
        $Failed += $Map
    } else {
        $Shots | ForEach-Object { Write-Host "  $($_.Name)" }
    }
}

if ($Failed.Count -gt 0) {
    Write-Host "FAILED: $($Failed -join ', ')" -ForegroundColor Red
    exit 1
}
Write-Host "All maps captured -> $ShotDir" -ForegroundColor Green
