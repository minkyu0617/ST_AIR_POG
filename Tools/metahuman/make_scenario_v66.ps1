<#
.SYNOPSIS
  시나리오 인물 잭(LANCER)·제인(HALO) v2 새 시안 (D-66, 2026-12-11) — 자세 → 블렌더 세이지 그린 비행복(스키닝·자세) → 언리얼 들여오기
  → 콘크리트 스튜디오 촬영, 그리고 두 사람 항모 갑판 노을 컷.
.DESCRIPTION
  시안: origin/claude/scenario-ref 의 SourceArt/Pilots/Ref/jack_jane_v2_turnaround.webp · jack_jane_v2_carrier.webp
  메타휴먼 캐릭터·몸 FBX 는 D-65 와 같음 (make_pilots_mh.ps1 -Scenario, make_scenario_v65.ps1 -Step Export).
  Step: Pose, Blender, Hair, Import, Capture, Pair (기본 All = Pose~Capture, Pair 는 따로)
  출력: Saved/Screenshots/FPG_Pilot_<이름>_studio_{face,face_q34,front,q34,side_r,side_l,back}.png
        Saved/Screenshots/FPG_Pilot_LANCER_HALO_carrier_{wide,mid}.png (-Step Pair)
.EXAMPLE
  .\Tools\metahuman\make_scenario_v66.ps1 -Name LANCER
  .\Tools\metahuman\make_scenario_v66.ps1 -Step Pair
#>
[CmdletBinding()]
param(
    [ValidateSet('LANCER', 'HALO')][string]$Name = 'LANCER',
    [string[]]$Step = @('All'),
    [string]$EngineDir = 'D:\UE_5.8',
    [string]$Blender = 'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe',
    [int]$Strands = 55000,
    [double]$PonyLen = 0.27,
    [double]$Exposure = 0,
    [double]$Smile = 0.8,   # 밝은 미소 세기 (capture_pilots_mh.py SMILE_CURVES)
    [int]$TimeoutSec = 2400
)
$ErrorActionPreference = 'Continue'
$Here = $PSScriptRoot
$RepoRoot = Split-Path -Parent (Split-Path -Parent $Here)
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$Work = Join-Path $RepoRoot 'Saved\OutfitWork'
$HairWork = Join-Path $RepoRoot 'Saved\HairWork'
$PoseWork = Join-Path $RepoRoot 'Saved\PoseWork'
New-Item -ItemType Directory -Force $PoseWork | Out-Null
$All = $Step -contains 'All'
$Hand = @{ LANCER = 'r'; HALO = 'l' }   # 헬멧을 끼는 팔 (시안: 잭 오른팔, 제인 왼팔)

function Invoke-Editor([string]$Script, [string]$LogName, [string]$Pattern) {
    $ArgList = @("`"$UProject`"", '/Engine/Maps/Entry', "-ExecCmds=`"py $Script`"", '-LiveCoding=false',
                 '-unattended', '-nosplash', "-log=$LogName")
    $Proc = Start-Process -FilePath $Exe -ArgumentList $ArgList -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) { $Proc.Kill(); Write-Host 'TIMEOUT' -ForegroundColor Red }
    Select-String -Path (Join-Path $RepoRoot "Saved\Logs\$LogName") -Pattern $Pattern | ForEach-Object { $_.Line }
}

function Set-CaptureEnv {
    $env:FPG_CAP_WARMUP = '20'; $env:FPG_CAP_WAIT = '150'; $env:FPG_CAP_EV = "$Exposure"; $env:FPG_CAP_FACEONLY = '0'
    $env:FPG_CAP_TURN = '0'; $env:FPG_CAP_PITCHES = '0'; $env:FPG_CAP_SHOOT = '10'; $env:FPG_CAP_V2 = '1'
    $env:FPG_CAP_OUTFIT = '/Game/FPG/Characters/Scenario/Outfits/SM_{name}_navy_HAWKS.SM_{name}_navy_HAWKS'
    $env:FPG_CAP_POSEJSON = (Join-Path $PoseWork '{name}_pose.json')
    $env:FPG_CAP_HIDEHAIR = '0'; $env:FPG_MH_QUIT = '1'; $env:FPG_CAP_SMILE = "$Smile"
}

if ($All -or $Step -contains 'Pose') {
    & $Blender -b -P (Join-Path $Here 'blender_pose.py') -- (Join-Path $Work "${Name}_body.fbx") (Join-Path $PoseWork "${Name}_pose.json") `
        $Hand[$Name] (Join-Path $PoseWork $Name) | Select-String 'FPG POSE|Error|Traceback'
}
if ($All -or $Step -contains 'Blender') {
    $env:FPG_POSE_JSON = (Join-Path $PoseWork "${Name}_pose.json")
    & $Blender -b -P (Join-Path $Here 'blender_outfit.py') -- (Join-Path $Work "${Name}_body.fbx") `
        (Join-Path $Work "${Name}_face.fbx") $Work navy HAWKS 1 | Select-String 'FPG OUTFIT: (navy|posed|wrote SM)|Error|Traceback|line \d+'
    Remove-Item Env:FPG_POSE_JSON -ErrorAction SilentlyContinue
}
if ($Name -eq 'HALO' -and ($All -or $Step -contains 'Hair')) {
    # 어깨 높이 포니테일 (시안 v2) — blender_hair_halo.py ponytail, 꼬리 길이만 줄임
    $env:FPG_HAIR_STYLE = 'ponytail'; $env:FPG_PONY_LEN = "$PonyLen"; $env:FPG_HAIR_V2 = '1'; $env:FPG_HAIR_NORENDER = '1'; $env:FPG_PONY_TZ = '-0.005'
    $env:FPG_HAIR_BODY = (Join-Path $Work 'HALO_body.fbx')
    & $Blender -b -P (Join-Path $Here 'blender_hair_halo.py') -- (Join-Path $Work 'HALO_face.fbx') $HairWork $Strands |
        Select-String 'FPG HAIR|Error|Traceback|line \d+'
    $env:FPG_GROOM_ABC = (Join-Path $HairWork 'HALO_hair.abc'); $env:FPG_MH_QUIT = '1'
    Invoke-Editor (Join-Path $Here 'import_groom.py') 'FPGGroom.log' 'FPG GROOM|LogPython: Error'
}
if ($Name -eq 'LANCER' -and $Step -contains 'Hair') {
    # D-66 v4: 잭 머리카락 직접 심기 (시안: 낮은 머리선·캐릭터 오른쪽 옆가르마·앞 볼륨·짧은 옆머리)
    $env:FPG_HAIR_STYLE = 'jack'; $env:FPG_HAIR_NAME = 'LANCER'; $env:FPG_HAIR_NORENDER = '1'
    Remove-Item Env:FPG_HAIR_BODY -ErrorAction SilentlyContinue
    & $Blender -b -P (Join-Path $Here 'blender_hair_halo.py') -- (Join-Path $Work 'LANCER_face.fbx') $HairWork 90000 |
        Select-String 'FPG HAIR|Error|Traceback|line \d+'
    $env:FPG_GROOM_ABC = (Join-Path $HairWork 'LANCER_hair.abc'); $env:FPG_MH_QUIT = '1'
    $env:FPG_GROOM_WIDTH = '0.02'; $env:FPG_GROOM_TIP = '0.2'; $env:FPG_GROOM_ROOT = '0.55'   # r20: 끝을 가늘게, r22: 뿌리도 가늘게(머리선 빗살)·전체 굵게·9만 가닥(옆 두피 반점)
    Invoke-Editor (Join-Path $Here 'import_groom.py') 'FPGGroom.log' 'FPG GROOM|LogPython: Error'
    Remove-Item Env:FPG_HAIR_NAME, Env:FPG_HAIR_STYLE, Env:FPG_GROOM_TIP -ErrorAction SilentlyContinue
}
if ($All -or $Step -contains 'Import') {
    $env:FPG_OUTFIT_LIST = "${Name}_navy_HAWKS"; $env:FPG_MH_QUIT = '1'
    Invoke-Editor (Join-Path $Here 'import_outfit.py') 'FPGOutfitImport.log' 'FPG OUTFIT|LogPython: Error'
}
if ($All -or $Step -contains 'Capture') {
    Set-CaptureEnv
    $env:FPG_CAP_LIST = "$Name=/Game/FPG/Characters/Scenario/MHC_$Name.MHC_$Name"
    $env:FPG_CAP_STAGE = 'studio'; $env:FPG_CAP_SHOTS = 'studio'; $env:FPG_CAP_PAIR = '0'
    Invoke-Editor (Join-Path $Here 'capture_pilots_mh.py') 'FPGStudioCap.log' 'FPG CAP: (saved|bones)|FPG CAP: .*(Error|실패|없음)|LogPython: Error'
}
if ($Step -contains 'Heads') {
    # 머리 모양 비교 (정면·3/4·옆·뒤 얼굴) — $env:FPG_CAP_GROOM 으로 그룸을 바꾸고 $env:FPG_CAP_TAG 로 파일 이름 구분
    Set-CaptureEnv
    $env:FPG_CAP_LIST = "$Name=/Game/FPG/Characters/Scenario/MHC_$Name.MHC_$Name"
    $env:FPG_CAP_STAGE = 'studio'; $env:FPG_CAP_SHOTS = 'heads'; $env:FPG_CAP_PAIR = '0'
    Invoke-Editor (Join-Path $Here 'capture_pilots_mh.py') 'FPGHeadCap.log' 'FPG CAP: (saved|직접 만든)|FPG CAP: .*(Error|실패|없음)|LogPython: Error'
}
if ($Step -contains 'Pair') {
    Set-CaptureEnv
    $env:FPG_CAP_LIST = 'LANCER=/Game/FPG/Characters/Scenario/MHC_LANCER.MHC_LANCER;HALO=/Game/FPG/Characters/Scenario/MHC_HALO.MHC_HALO'
    $env:FPG_CAP_STAGE = 'carrier'; $env:FPG_CAP_SHOTS = 'pair'; $env:FPG_CAP_PAIR = '1'
    Invoke-Editor (Join-Path $Here 'capture_pilots_mh.py') 'FPGCarrierCap.log' 'FPG CAP: (saved|spawned)|FPG CAP: .*(Error|실패|없음)|LogPython: Error'
}
