<#
.SYNOPSIS
  FPG scenario mission automated test (D-42, docs/19).

.DESCRIPTION
  Launches each mission with ?FPGPlayMode=Scenario?FPGMission=<id> and -FPGScenarioTest.
  The player is auto-piloted (Reach missions fly to the next ring), cutscene lines are shortened,
  screenshots are taken per scene, the save file is not touched, and the report is written to the log.
  Output:
    Saved/Screenshots/WindowsEditor/FPG_SCN_<id>_NN_<scene>.png
    Saved/Logs/FPGScenarioTest_<id>.log   (section "시나리오 보고서")

.EXAMPLE
  .\Tools\run_scenario.ps1
  .\Tools\run_scenario.ps1 -Missions SC_A1_M1,SC_A1_M4
  .\Tools\run_scenario.ps1 -All -God   # all 13 missions, player HP refilled (success path)
  .\Tools\run_scenario.ps1 -Missions SC_A1_M2 -God -RealTime   # cinematic intro/outro at real speed (D-46)
  .\Tools\run_scenario.ps1 -Missions SC_A1_M3 -Faction EAGLES   # play as EAGLES, rival = HAWKS (D-44)
#>
[CmdletBinding()]
param(
    [string[]]$Missions = @('SC_A1_M1', 'SC_A1_M2', 'SC_A1_M3', 'SC_A1_M4'),
    [switch]$All,
    [switch]$God,
    [switch]$MapShot,    # D-50: send team signals + capture full map (FPG_MAP_*.png)
    [switch]$RealTime,   # dialogue/camera blends at real speed + extra cinematic shots (D-46)
    [ValidateSet('', 'HAWKS', 'EAGLES')][string]$Faction = '',
    [string]$EngineDir = 'D:\UE_5.8',
    [string]$Level = '/Engine/Maps/Templates/Template_Default',
    [int]$TimeoutSec = 600
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $PSScriptRoot
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$ShotDir = Join-Path $RepoRoot 'Saved\Screenshots\WindowsEditor'
$Rows = Import-Csv (Join-Path $RepoRoot 'Config\DataTables\DT_Scenario.csv') -Encoding UTF8
$Failed = 0
if ($All) { $Missions = @($Rows | ForEach-Object { $_.Id }) }

foreach ($Id in $Missions) {
    $Row = $Rows | Where-Object { $_.Id -eq $Id } | Select-Object -First 1
    if (-not $Row) { Write-Host "$Id : not in DT_Scenario" -ForegroundColor Red; $Failed++; continue }
    $Map = $Row.MapId
    Get-ChildItem $ShotDir -Filter "FPG_SCN_${Id}_*" -ErrorAction SilentlyContinue | Remove-Item
    $LogName = "FPGScenarioTest_$Id.log"
    $Log = Join-Path $RepoRoot "Saved\Logs\$LogName"
    $SArgs = @("`"$UProject`"", "${Level}?game=/Script/FPG.FPGGameModeBase?FPGPlayMode=Scenario?FPGPlayMap=${Map}?FPGMission=${Id}",
               '-game', '-LiveCoding=false', '-windowed', '-ResX=1600', '-ResY=900', "-FPGMap=$Map", '-FPGScenarioTest',
               '-nosplash', "-log=$LogName")
    if ($God) { $SArgs += '-FPGScenarioGod' }
    if ($MapShot) { $SArgs += '-FPGMapShot' }
    if ($RealTime) { $SArgs += '-FPGScenarioRealTime' }
    if ($Faction) { $SArgs += "-FPGScenarioFaction=$Faction" }
    Write-Host "== $Id ($Map) ==" -ForegroundColor Cyan
    $Proc = Start-Process -FilePath $Exe -ArgumentList $SArgs -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) { $Proc.Kill(); Write-Host 'TIMEOUT' -ForegroundColor Red; $Failed++; continue }
    $Shots = @(Get-ChildItem $ShotDir -Filter "FPG_SCN_${Id}_*.png" -ErrorAction SilentlyContinue)
    Write-Host "screenshots: $($Shots.Count)"
    $Lines = Get-Content $Log -Encoding UTF8
    $Start = ($Lines | Select-String -SimpleMatch '시나리오 보고서' | Select-Object -First 1)
    if (-not $Start) { Write-Host "no report - see Saved/Logs/$LogName" -ForegroundColor Red; $Failed++; continue }
    $Report = $Lines | Select-Object -Skip ($Start.LineNumber - 1) | Where-Object { $_ -notmatch '^\[' -or $_ -match '시나리오 보고서' } | Select-Object -First 80
    $Report
    if (-not ($Report -match 'PASS')) { $Failed++ }
}
if ($Failed) { Write-Host "failed: $Failed" -ForegroundColor Red; exit 2 }
Write-Host 'all missions PASS' -ForegroundColor Green
