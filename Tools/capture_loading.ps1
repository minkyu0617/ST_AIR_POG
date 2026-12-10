<#
.SYNOPSIS
  FPG startup loading screen capture - launches the game and saves loading screen screenshots.

.DESCRIPTION
  Starts the game with -FPGMap=<Id> -FPGLoadingShot. The loading screen
  (UFPGLoadingScreenSubsystem) takes 2 shots (graphics warm-up, ready) and quits.
  Output: Saved/Screenshots/WindowsEditor/FPG_LOADING_<MapId>_<n>_<stage>.png
  Close the Unreal Editor first is NOT required (this does not build).

.EXAMPLE
  .\Tools\capture_loading.ps1
  .\Tools\capture_loading.ps1 -Maps MAP_SEOUL,MAP_KENYA
#>
[CmdletBinding()]
param(
    [string[]]$Maps = @('MAP_SEOUL'),
    # 시나리오 에피소드 로딩(시즌 전환 표지, D-59) — 예: -Mission SC_A3_M1 -Maps MAP_SPACE
    [string]$Mission = '',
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
    $Tag = if ($Mission) { $Mission } else { $Map }
    Get-ChildItem $ShotDir -Filter "FPG_LOADING_${Tag}_*" -ErrorAction SilentlyContinue | Remove-Item

    $Args = @("`"$UProject`"", $Level, '-game', '-LiveCoding=false', '-windowed', '-ResX=1600', '-ResY=900',
              "-FPGMap=$Map", '-FPGLoadingShot', '-nosplash', "-log=FPGLoadingShot_$Map.log")
    if ($Mission) { $Args += "-FPGLoadingMission=$Mission" }
    $Proc = Start-Process -FilePath $Exe -ArgumentList $Args -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) {
        $Proc.Kill()
        Write-Host "  TIMEOUT" -ForegroundColor Red
        $Failed += $Map
        continue
    }

    $Shots = @(Get-ChildItem $ShotDir -Filter "FPG_LOADING_${Tag}_*.png" -ErrorAction SilentlyContinue)
    if ($Shots.Count -lt 1) {
        Write-Host "  no screenshots - see Saved/Logs/FPGLoadingShot_$Map.log" -ForegroundColor Red
        $Failed += $Map
    } else {
        $Shots | ForEach-Object { Write-Host "  $($_.Name)" }
    }
}

if ($Failed.Count -gt 0) {
    Write-Host "FAILED: $($Failed -join ', ')" -ForegroundColor Red
    exit 1
}
Write-Host "Loading screen captured -> $ShotDir" -ForegroundColor Green
