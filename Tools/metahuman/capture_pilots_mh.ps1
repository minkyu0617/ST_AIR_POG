<#
.SYNOPSIS
  메타휴먼 조종사 캡처 - 에디터를 띄워 capture_pilots_mh.py 를 실행하고 끝나면 닫습니다.
.DESCRIPTION
  한 에디터 세션에서 여러 명을 연달아 찍으면 두 번째 사람부터 머리카락(헤어 스트랜드)이 안 찍혀서
  (UE 5.8, 2026-12-05 확인) 조종사마다 에디터를 새로 띄웁니다. 한 명에 1~2분.
  출력: Saved/Screenshots/FPG_Pilot_<콜사인>_face.png / _body.png, -Lineup 이면 FPG_Pilot_Lineup.png
.EXAMPLE
  .\Tools\metahuman\capture_pilots_mh.ps1 -Lineup
  .\Tools\metahuman\capture_pilots_mh.ps1 -Pilots VEGA,ANVIL -FaceOnly
  .\Tools\metahuman\capture_pilots_mh.ps1 -List "Preset_Aoi=/MetaHumanCharacter/Optional/Presets/Aoi.Aoi"
#>
[CmdletBinding()]
param(
    [string]$EngineDir = 'D:\UE_5.8',
    [string[]]$Pilots = @('VEGA', 'ANVIL', 'KESTREL', 'MISTRAL', 'CIRCUIT', 'BLAZE', 'AURORA', 'RAVEN'),
    [string]$Root = '/Game/FPG/Characters/Pilots',   # 시나리오 인물 시안은 /Game/FPG/Characters/Scenario (D-45)
    [string]$List = '',          # "이름=에셋경로;..." 를 주면 한 세션에서 그대로 찍음 (머리카락은 첫 사람만 정확)
    [double]$Warmup = 20,
    [double]$Wait = 150,     # 머리카락(그룸)이 다 올라오는 데 1~2분 — 짧으면 머리가 빠진 채 찍힘
    [double]$Exposure = 0,
    [switch]$Lineup,
    [switch]$FaceOnly,
    [int]$Turn = 0,
    [string]$Pitches = '0',   # -Turn 과 함께: 카메라 높이(도) 목록, 예 '-30,0,30,60' — 위아래 회전 (D-45 4차)          # >0: 상반신을 한 바퀴 돌려 N장 (FPG_Pilot_<이름>_turn_00.png …) — 턴테이블 (D-45 3차)
    [int]$TimeoutSec = 1800
)
$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$Script = Join-Path $PSScriptRoot 'capture_pilots_mh.py'
$ShotDir = Join-Path $RepoRoot 'Saved\Screenshots'
$LogFile = Join-Path $RepoRoot 'Saved\Logs\FPGPilotCapture.log'

function Invoke-Capture([string]$TargetList) {
    $env:FPG_CAP_LIST = $TargetList
    $env:FPG_CAP_WARMUP = "$Warmup"
    $env:FPG_CAP_WAIT = "$Wait"
    $env:FPG_CAP_EV = "$Exposure"
    $env:FPG_CAP_FACEONLY = $(if ($FaceOnly) { '1' } else { '0' })
    $env:FPG_CAP_TURN = "$Turn"
    $env:FPG_CAP_PITCHES = $Pitches
    $ArgList = @("`"$UProject`"", '/Engine/Maps/Entry', "-ExecCmds=`"py $Script`"", '-LiveCoding=false',
                 '-unattended', '-nosplash', '-log=FPGPilotCapture.log')
    $Proc = Start-Process -FilePath $Exe -ArgumentList $ArgList -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) {
        $Proc.Kill()
        Write-Host 'TIMEOUT' -ForegroundColor Red
        return
    }
    Select-String -Path $LogFile -Pattern 'FPG CAP: saved|FPG CAP: .*Error|LogPython: Error' | ForEach-Object { $_.Line }
}

if ($List) {
    Invoke-Capture $List
} else {
    foreach ($Cs in $Pilots) {
        Invoke-Capture "$Cs=$Root/MHC_$Cs.MHC_$Cs"
    }
}

if ($Lineup) {
    # 전신 사진을 나란히 붙여 한 장으로
    Add-Type -AssemblyName System.Drawing
    $W = 384; $H = 576
    $Bmp = New-Object System.Drawing.Bitmap ($W * $Pilots.Count), ($H + 40)
    $G = [System.Drawing.Graphics]::FromImage($Bmp)
    $G.Clear([System.Drawing.Color]::Black)
    $Font = New-Object System.Drawing.Font 'Arial', 18, ([System.Drawing.FontStyle]::Bold)
    $Fmt = New-Object System.Drawing.StringFormat
    $Fmt.Alignment = [System.Drawing.StringAlignment]::Center
    for ($i = 0; $i -lt $Pilots.Count; $i++) {
        $Fn = Join-Path $ShotDir "FPG_Pilot_$($Pilots[$i])_body.png"
        if (Test-Path $Fn) {
            $Img = [System.Drawing.Image]::FromFile($Fn)
            $G.DrawImage($Img, $i * $W, 0, $W, $H)
            $Img.Dispose()
        }
        $Rect = New-Object System.Drawing.RectangleF ($i * $W), $H, $W, 40
        $G.DrawString($Pilots[$i], $Font, [System.Drawing.Brushes]::White, $Rect, $Fmt)
    }
    $Out = Join-Path $ShotDir 'FPG_Pilot_Lineup.png'
    $Bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
    $G.Dispose(); $Bmp.Dispose()
    Write-Host "lineup -> $Out"
}
