<#
.SYNOPSIS
  FPG item-battle automated test: item lab (16 items, PASS/FAIL) + live FFA match vs bots.

.DESCRIPTION
  Launches the game with -FPGMatchTest. The player pawn is auto-piloted.
  1) Item lab: a frozen dummy target; every item is used once and its effect is checked numerically.
  2) Match: player + N bots farm coins/boxes, buy at the weapon shop, fight. Screenshots on events.
  Output:
    Saved/Screenshots/WindowsEditor/FPG_MATCH_*.png
    Saved/Logs/FPGMatchReport_<MapId>.txt
  See docs/06 section 6.9.

.EXAMPLE
  .\Tools\run_match.ps1
  .\Tools\run_match.ps1 -Map MAP_KENYA -Bots 4 -MatchTime 240 -NoLab
#>
[CmdletBinding()]
param(
    [string]$Map = 'MAP_SHANGHAI',
    [int]$Bots = 3,
    [int]$MatchTime = 150,
    [switch]$NoLab,
    [string]$EngineDir = 'D:\UE_5.8',
    [string]$Level = '/Engine/Maps/Templates/Template_Default',
    [int]$TimeoutSec = 600
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $PSScriptRoot
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$ShotDir = Join-Path $RepoRoot 'Saved\Screenshots\WindowsEditor'
$Report = Join-Path $RepoRoot "Saved\Logs\FPGMatchReport_$Map.txt"

Get-ChildItem $ShotDir -Filter 'FPG_MATCH_*' -ErrorAction SilentlyContinue | Remove-Item
if (Test-Path $Report) { Remove-Item $Report }

$Args = @("`"$UProject`"", $Level, '-game', '-LiveCoding=false', '-windowed', '-ResX=1600', '-ResY=900',
          "-FPGMap=$Map", '-FPGMatchTest', "-FPGBots=$Bots", "-FPGMatchTime=$MatchTime",
          '-nosplash', '-log=FPGMatchTest.log')
if ($NoLab) { $Args += '-FPGNoLab' }

$Proc = Start-Process -FilePath $Exe -ArgumentList $Args -PassThru
if (-not $Proc.WaitForExit($TimeoutSec * 1000)) {
    $Proc.Kill()
    Write-Host 'TIMEOUT' -ForegroundColor Red
    exit 1
}

$Shots = @(Get-ChildItem $ShotDir -Filter 'FPG_MATCH_*.png' -ErrorAction SilentlyContinue)
Write-Host "screenshots: $($Shots.Count)"
if (-not (Test-Path $Report)) {
    Write-Host "no report - see Saved/Logs/FPGMatchTest.log" -ForegroundColor Red
    exit 1
}
Get-Content $Report -Encoding UTF8 | Select-Object -First 60
if ((Get-Content $Report -Encoding UTF8 -Raw) -match 'FAIL ') { exit 2 }
