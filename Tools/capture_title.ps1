<#
.SYNOPSIS
  타이틀 화면 촬영 (D-56) — 배경 방향 × 로고 형태 조합마다 게임을 띄워 한 장씩 찍습니다.

.DESCRIPTION
  -FPGTitleShot -FPGTitleStyle=<BATTLE|DAWN|SPACE> -FPGTitleLogo=<FULL|SHORT>
  결과: Saved/Screenshots/WindowsEditor/FPG_Title_<STYLE>_<LOGO>.png
  빌드하지 않으므로 에디터를 닫지 않아도 됩니다.

.EXAMPLE
  .\Tools\capture_title.ps1
  .\Tools\capture_title.ps1 -Shots BATTLE:FULL
#>
[CmdletBinding()]
param(
    [string[]]$Shots = @('BATTLE:FULL', 'BATTLE:SHORT', 'DAWN:FULL', 'SPACE:FULL'),
    [string]$EngineDir = 'D:\UE_5.8',
    [int]$ResX = 1920,
    [int]$ResY = 1080,
    [int]$TimeoutSec = 240
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $PSScriptRoot
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$ShotDir = Join-Path $RepoRoot 'Saved\Screenshots\WindowsEditor'
$Failed = @()

foreach ($Shot in $Shots) {
    $Style, $Logo = $Shot.Split(':')
    $Name = "FPG_Title_${Style}_${Logo}.png"
    Write-Host "=== $Style / $Logo ===" -ForegroundColor Cyan
    Remove-Item (Join-Path $ShotDir $Name) -ErrorAction SilentlyContinue
    $Args = @("`"$UProject`"", '-game', '-LiveCoding=false', '-windowed', "-ResX=$ResX", "-ResY=$ResY",
              '-FPGTitleShot', "-FPGTitleStyle=$Style", "-FPGTitleLogo=$Logo", '-nosplash', "-log=FPGTitleShot_${Style}_${Logo}.log")
    $Proc = Start-Process -FilePath $Exe -ArgumentList $Args -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) { $Proc.Kill(); Write-Host '  TIMEOUT' -ForegroundColor Red; $Failed += $Shot; continue }
    if (Test-Path (Join-Path $ShotDir $Name)) { Write-Host "  $Name" } else { Write-Host '  no screenshot' -ForegroundColor Red; $Failed += $Shot }
}

if ($Failed.Count -gt 0) { Write-Host "FAILED: $($Failed -join ', ')" -ForegroundColor Red; exit 1 }
Write-Host "Title captured -> $ShotDir" -ForegroundColor Green
