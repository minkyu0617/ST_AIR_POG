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
  .\Tools\run_match.ps1 -Aircraft AIRCRAFT_HIVE -NoLab    # drone carrier (D-76) in a live FFA, player auto-piloted
  .\Tools\run_match.ps1 -Team -Map MAP_SEOUL -RoundTime 40 -RoundsToWin 2
  .\Tools\run_match.ps1 -Team -TeamSize 3 -TeamRole ROLE_VANGUARD -Map MAP_SEOUL   # home-screen bot team (D-68)
  .\Tools\run_match.ps1 -Team -Spectate -Map MAP_SEOUL     # spectator view (D-62): no own aircraft, cycles both teams
  .\Tools\run_match.ps1 -Team -GuideShot -Map MAP_SEOUL -RoundTime 150 -RoundsToWin 1   # map-guided flight (D-72), log "FPGGuideShot"
#>
[CmdletBinding()]
param(
    [string]$Map = 'MAP_SHANGHAI',
    [int]$Bots = 3,
    [int]$MatchTime = 150,
    [switch]$NoLab,
    [string]$Aircraft = '',   # D-76: FFA test start aircraft for the player, e.g. AIRCRAFT_HIVE (empty = FALCON)
    [switch]$Team,
    [switch]$Hive,     # D-78: team battle — one bot per team flies AIRCRAFT_HIVE
    [switch]$Spectate,
    [switch]$MapShot,   # D-50: send team signals + capture full map (FPG_MAP_*.png)
    [switch]$GuideShot, # D-72: map-guided flight (point -> orbit -> follow ally -> follow enemy), team only (FPG_GUIDE_*.png)
    [switch]$FxShot,    # D-67: item-use / explosion effects only, side views, no HUD (FPG_MATCH_*_FX_*.png)
    [switch]$HudShot,   # D-54: weapon/lock-on HUD showcase only (FPG_MATCH_*_HUD_*.png), no lab/battle
    [switch]$ViewShot,  # D-57: chase/cockpit view showcase only (FPG_MATCH_*_VIEW_*.png), no lab/battle
    [ValidateSet('', 'Cockpit', 'Chase')][string]$View = '',   # D-57: start view (-FPGView), empty = profile setting
    [int]$RoundTime = 40,
    [int]$RoundsToWin = 2,
    [int]$TeamSize = 0,          # D-68: home-screen team battle size (0 = DT_Mode TeamSize)
    [string]$TeamRole = '',        # D-68: player role, e.g. ROLE_VANGUARD (empty = auto)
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

if ($Team) {
    # 5:5 team battle (D-37): URL option ?FPGPlayMode=BattleTeam + -FPGTeamTest. Report goes to the log ("팀전 보고서").
    $ShotDir = Join-Path $RepoRoot 'Saved\Screenshots\WindowsEditor'
    Get-ChildItem $ShotDir -Filter 'FPG_TEAM_*' -ErrorAction SilentlyContinue | Remove-Item
    $Log = Join-Path $RepoRoot 'Saved\Logs\FPGTeamTest.log'
    $TArgs = @("`"$UProject`"", "${Level}?game=/Script/FPG.FPGGameModeBase?FPGPlayMode=BattleTeam?FPGPlayMap=$Map", '-game', '-LiveCoding=false',
               '-windowed', '-ResX=1600', '-ResY=900', "-FPGMap=$Map", '-FPGTeamTest', "-FPGRoundTime=$RoundTime",
               "-FPGRoundsToWin=$RoundsToWin", '-nosplash', '-log=FPGTeamTest.log')
    if ($Spectate) { $TArgs += '-FPGSpectate' }
    if ($TeamSize -gt 0) { $TArgs += "-FPGTeamSize=$TeamSize" }
    if ($TeamRole) { $TArgs += "-FPGTeamRole=$TeamRole" }
    if ($Hive) { $TArgs += '-FPGTeamHive' }
    if ($MapShot) { $TArgs += '-FPGMapShot' }
    if ($GuideShot) { $TArgs += '-FPGGuideShot'; Get-ChildItem $ShotDir -Filter 'FPG_GUIDE_*' -ErrorAction SilentlyContinue | Remove-Item }
    $Proc = Start-Process -FilePath $Exe -ArgumentList $TArgs -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) { $Proc.Kill(); Write-Host 'TIMEOUT' -ForegroundColor Red; exit 1 }
    $Shots = @(Get-ChildItem $ShotDir -Filter 'FPG_TEAM_*.png' -ErrorAction SilentlyContinue)
    Write-Host "screenshots: $($Shots.Count)"
    $Shots | ForEach-Object { Write-Host "  $($_.Name)" }
    $Lines = Get-Content $Log -Encoding UTF8
    $Start = ($Lines | Select-String -SimpleMatch '팀전 보고서' | Select-Object -First 1)
    if (-not $Start) { Write-Host 'no team report - see Saved/Logs/FPGTeamTest.log' -ForegroundColor Red; exit 1 }
    $Lines | Select-Object -Skip ($Start.LineNumber - 1) -First 40
    exit 0
}

Get-ChildItem $ShotDir -Filter 'FPG_MATCH_*' -ErrorAction SilentlyContinue | Remove-Item
if (Test-Path $Report) { Remove-Item $Report }

$Args = @("`"$UProject`"", $Level, '-game', '-LiveCoding=false', '-windowed', '-ResX=1600', '-ResY=900',
          "-FPGMap=$Map", '-FPGMatchTest', "-FPGBots=$Bots", "-FPGMatchTime=$MatchTime",
          '-nosplash', '-log=FPGMatchTest.log')
if ($NoLab) { $Args += '-FPGNoLab' }
if ($Aircraft) { $Args += "-FPGTestAircraft=$Aircraft" }
if ($MapShot) { $Args += '-FPGMapShot' }
if ($HudShot) { $Args += '-FPGHudShot' }
if ($ViewShot) { $Args += '-FPGViewShot' }
if ($View) { $Args += "-FPGView=$View" }
if ($FxShot) { $Args += '-FPGFxShot' }

$Proc = Start-Process -FilePath $Exe -ArgumentList $Args -PassThru
if (-not $Proc.WaitForExit($TimeoutSec * 1000)) {
    $Proc.Kill()
    Write-Host 'TIMEOUT' -ForegroundColor Red
    exit 1
}

$Shots = @(Get-ChildItem $ShotDir -Filter 'FPG_MATCH_*.png' -ErrorAction SilentlyContinue)
Write-Host "screenshots: $($Shots.Count)"
if ($HudShot -or $ViewShot -or $FxShot) { $Shots | ForEach-Object { Write-Host "  $($_.Name)" }; exit 0 }
if (-not (Test-Path $Report)) {
    Write-Host "no report - see Saved/Logs/FPGMatchTest.log" -ForegroundColor Red
    exit 1
}
Get-Content $Report -Encoding UTF8 | Select-Object -First 60
if ((Get-Content $Report -Encoding UTF8 -Raw) -match 'FAIL ') { exit 2 }
