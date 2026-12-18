<#
.SYNOPSIS
  D-72 v5 디자인 후보 (2026-12-18): 잭 A/B/C · 제인 A/B/C 를 메타휴먼 프리셋 섞기·내장 헤어로 만들고 상반신 초상을 찍습니다.
.DESCRIPTION
  Make    : make_pilots_mh.py (FPG_MH_SET=v5) — 후보마다 에디터를 새로 띄워 모양 + 리깅·텍스처(Epic 클라우드), 빌드는 생략
  Capture : capture_pilots_mh.py — 스튜디오 무대, 정면·3/4 상반신 + 얼굴, 입 다문 미소 (몸은 휴식 자세)
  Sheet   : make_v5_sheet.py — SourceArt/Pilots/Scenario3D/v5_design/ 에 개별 초상·비교 한 장
.EXAMPLE
  & .\Tools\metahuman\make_v5_design.ps1
  & .\Tools\metahuman\make_v5_design.ps1 -Only LANCER_B -Step Capture,Sheet
#>
[CmdletBinding()]
param(
    [string[]]$Only = @('LANCER_A', 'LANCER_B', 'LANCER_C', 'HALO_A', 'HALO_B', 'HALO_C'),
    [string[]]$Step = @('Make', 'Capture', 'Sheet'),
    [double]$Smile = 1.0,
    [string]$EngineDir = 'D:\UE_5.8',
    [int]$TimeoutSec = 3600
)
$ErrorActionPreference = 'Stop'
$Here = $PSScriptRoot
$RepoRoot = Split-Path -Parent (Split-Path -Parent $Here)
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'

function Invoke-Editor([string]$Script, [string]$LogName, [string]$Pattern) {
    $ArgList = @("`"$UProject`"", '/Engine/Maps/Entry', "-ExecCmds=`"py $Script`"", '-LiveCoding=false',
                 '-unattended', '-nosplash', "-log=$LogName")
    $Proc = Start-Process -FilePath $Exe -ArgumentList $ArgList -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) { $Proc.Kill(); Write-Host 'TIMEOUT' -ForegroundColor Red }
    Select-String -Path (Join-Path $RepoRoot "Saved\Logs\$LogName") -Pattern $Pattern | ForEach-Object { $_.Line }
}

foreach ($Cs in $Only) {
    if ($Step -contains 'Make') {
        $env:FPG_MH_SET = 'v5'; $env:FPG_MH_ONLY = $Cs; $env:FPG_MH_ONLY_CLOUD = ''; $env:FPG_MH_SKIP_CLOUD = ''
        $env:FPG_MH_RECOLOR = ''; $env:FPG_MH_NO_BUILD = '1'; $env:FPG_MH_QUIT = '1'
        Invoke-Editor (Join-Path $Here 'make_pilots_mh.py') 'FPGV5Make.log' 'FPG MH|LogPython: Error|Fatal error'
    }
    if ($Step -contains 'Capture') {
        $env:FPG_CAP_LIST = "$Cs=/Game/FPG/Characters/Scenario/V5/MHC_$Cs.MHC_$Cs"
        $env:FPG_CAP_WARMUP = '20'; $env:FPG_CAP_WAIT = '150'; $env:FPG_CAP_EV = '0'; $env:FPG_CAP_FACEONLY = '0'
        $env:FPG_CAP_TURN = '0'; $env:FPG_CAP_PITCHES = '0'; $env:FPG_CAP_SHOOT = '10'; $env:FPG_CAP_V2 = '0'
        $env:FPG_CAP_OUTFIT = ''; $env:FPG_CAP_HIDEHAIR = '0'; $env:FPG_CAP_GROOM = ''; $env:FPG_CAP_TAG = ''
        $env:FPG_CAP_POSE = ''; $env:FPG_CAP_POSEJSON = (Join-Path $Here 'data\pose_rest.json')
        $env:FPG_CAP_SMILE = "$Smile"; $env:FPG_CAP_CLOSED = '1'; $env:FPG_MH_QUIT = '1'; $env:FPG_CAP_USE_BP = ''
        $env:FPG_CAP_STAGE = 'studio'; $env:FPG_CAP_SHOTS = 'portrait'; $env:FPG_CAP_PAIR = '0'
        Invoke-Editor (Join-Path $Here 'capture_pilots_mh.py') 'FPGV5Cap.log' 'FPG CAP: (saved|얼굴 미소)|FPG CAP: .*(Error|실패|없음)|LogPython: Error'
    }
}
if ($Step -contains 'Sheet') {
    py -3 (Join-Path $Here 'make_v5_sheet.py')
}
