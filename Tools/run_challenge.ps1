<#
.SYNOPSIS
  FPG challenge mode automated test (D-74, docs/23).

.DESCRIPTION
  1) Challenge run: ?FPGPlayMode=Challenge -FPGChallengeTest. The player is auto-piloted, enemies keep
     spawning on the threat curve, the run ends at -FPGChallengeTime seconds (or when the player is shot down).
     Records are NOT committed (local DB untouched); the replay is written to Saved/Challenge/Temp.
  2) Replay run: ?FPGPlayMode=ChallengeReplay -FPGReplayTest -FPGReplayFile=<file from step 1>, played at 4x,
     screenshots at 20/55/90 %.
  Output:
    Saved/Screenshots/WindowsEditor/FPG_CHL_NN_*.png, FPG_RPL_NN.png
    Saved/Logs/FPGChallengeReport.txt ("챌린지 보고서"), Saved/Logs/FPGReplayReport.txt ("리플레이 보고서")

.EXAMPLE
  .\Tools\run_challenge.ps1
  .\Tools\run_challenge.ps1 -Seconds 120 -SkipReplay
  .\Tools\run_challenge.ps1 -Commit   # 기록을 이 PC 순위표에 남김 (명예의 전당 화면 촬영용, 보상 없음, 리플레이 단계 건너뜀)
#>
[CmdletBinding()]
param(
    [int]$Seconds = 60,
    [string]$Map = 'MAP_SEOUL',
    [switch]$SkipReplay,
    [switch]$Commit,
    [string]$EngineDir = 'D:\UE_5.8',
    [string]$Level = '/Engine/Maps/Templates/Template_Default',
    [int]$TimeoutSec = 420
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $PSScriptRoot
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$ShotDir = Join-Path $RepoRoot 'Saved\Screenshots\WindowsEditor'
$LogDir = Join-Path $RepoRoot 'Saved\Logs'
$Failed = 0

function Invoke-Game([string[]]$GameArgs) {
    $Proc = Start-Process -FilePath $Exe -ArgumentList $GameArgs -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) { $Proc.Kill(); return $false }
    return $true
}

# 1) challenge
Get-ChildItem $ShotDir -Filter 'FPG_CHL_*' -ErrorAction SilentlyContinue | Remove-Item
$ChlReport = Join-Path $LogDir 'FPGChallengeReport.txt'
Remove-Item $ChlReport -ErrorAction SilentlyContinue
$CArgs = @("`"$UProject`"", "${Level}?game=/Script/FPG.FPGGameModeBase?FPGPlayMode=Challenge?FPGPlayMap=${Map}",
           '-game', '-LiveCoding=false', '-windowed', '-ResX=1600', '-ResY=900', "-FPGMap=$Map",
           '-FPGChallengeTest', "-FPGChallengeTime=$Seconds", '-nosplash', '-log=FPGChallengeTest.log')
if ($Commit) { $CArgs += '-FPGChallengeCommit'; $SkipReplay = $true }   # 임시 리플레이가 보관 폴더로 옮겨져 2) 단계 경로가 사라짐
Write-Host "== challenge ($Map, ${Seconds}s) ==" -ForegroundColor Cyan
if (-not (Invoke-Game $CArgs)) { Write-Host 'TIMEOUT' -ForegroundColor Red; exit 2 }
if (-not (Test-Path $ChlReport)) { Write-Host 'no report - see Saved/Logs/FPGChallengeTest.log' -ForegroundColor Red; exit 2 }
$Lines = Get-Content $ChlReport -Encoding UTF8
$Lines
Write-Host "screenshots: $(@(Get-ChildItem $ShotDir -Filter 'FPG_CHL_*.png' -ErrorAction SilentlyContinue).Count)"
if (-not ($Lines -match '결과: PASS')) { $Failed++ }

# 2) replay
if (-not $SkipReplay) {
    $FileLine = $Lines | Where-Object { $_ -match '리플레이 파일: (.+)$' } | Select-Object -First 1
    if (-not $FileLine) { Write-Host 'no replay file in report' -ForegroundColor Red; exit 2 }
    $ReplayFile = ([regex]::Match($FileLine, '리플레이 파일: (.+)$')).Groups[1].Value.Trim()
    Get-ChildItem $ShotDir -Filter 'FPG_RPL_*' -ErrorAction SilentlyContinue | Remove-Item
    $RplReport = Join-Path $LogDir 'FPGReplayReport.txt'
    Remove-Item $RplReport -ErrorAction SilentlyContinue
    $RArgs = @("`"$UProject`"", "${Level}?game=/Script/FPG.FPGGameModeBase?FPGPlayMode=ChallengeReplay?FPGPlayMap=${Map}",
               '-game', '-LiveCoding=false', '-windowed', '-ResX=1600', '-ResY=900', "-FPGMap=$Map",
               '-FPGReplayTest', "-FPGReplayFile=`"$ReplayFile`"", '-nosplash', '-log=FPGReplayTest.log')
    Write-Host "== replay ($ReplayFile) ==" -ForegroundColor Cyan
    if (-not (Invoke-Game $RArgs)) { Write-Host 'TIMEOUT' -ForegroundColor Red; exit 2 }
    if (-not (Test-Path $RplReport)) { Write-Host 'no report - see Saved/Logs/FPGReplayTest.log' -ForegroundColor Red; exit 2 }
    $RLines = Get-Content $RplReport -Encoding UTF8
    $RLines
    Write-Host "screenshots: $(@(Get-ChildItem $ShotDir -Filter 'FPG_RPL_*.png' -ErrorAction SilentlyContinue).Count)"
    if (-not ($RLines -match '결과: PASS')) { $Failed++ }
}

if ($Failed) { Write-Host "failed: $Failed" -ForegroundColor Red; exit 2 }
Write-Host 'challenge PASS' -ForegroundColor Green
