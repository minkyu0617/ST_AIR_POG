<#
.SYNOPSIS
  시나리오 인물 잭(LANCER)·제인(HALO) 시안 (D-65, 2026-12-11) — 몸 뽑기 → 블렌더 전술 비행복(+제인 포니테일) → 언리얼 들여오기 → 격납고 무대 촬영.
.DESCRIPTION
  메타휴먼 캐릭터는 먼저 make_pilots_mh.ps1 -Scenario -Only LANCER (리깅·텍스처 포함)로 만들어 둡니다.
  Step: Export, Blender, Hair, Import, Capture (기본 All)
  출력: Saved/Screenshots/FPG_Pilot_<이름>_hangar_{face,face_q34,front,q34,side,back}.png
.EXAMPLE
  .\Tools\metahuman\make_scenario_v65.ps1 -Name HALO
  .\Tools\metahuman\make_scenario_v65.ps1 -Name LANCER -Step Blender,Import,Capture
#>
[CmdletBinding()]
param(
    [ValidateSet('LANCER', 'HALO')][string]$Name = 'HALO',
    [string[]]$Step = @('All'),
    [string]$EngineDir = 'D:\UE_5.8',
    [string]$Blender = 'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe',
    [int]$Strands = 40000,
    [double]$Exposure = 0,
    [int]$TimeoutSec = 2400
)
$ErrorActionPreference = 'Continue'
$Here = $PSScriptRoot
$RepoRoot = Split-Path -Parent (Split-Path -Parent $Here)
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$Work = Join-Path $RepoRoot 'Saved\OutfitWork'
$HairWork = Join-Path $RepoRoot 'Saved\HairWork'
$All = $Step -contains 'All'
$Asset = "/Game/FPG/Characters/Scenario/MHC_$Name"

function Invoke-Editor([string]$Script, [string]$LogName, [string]$Pattern) {
    $ArgList = @("`"$UProject`"", '/Engine/Maps/Entry', "-ExecCmds=`"py $Script`"", '-LiveCoding=false',
                 '-unattended', '-nosplash', "-log=$LogName")
    $Proc = Start-Process -FilePath $Exe -ArgumentList $ArgList -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) { $Proc.Kill(); Write-Host 'TIMEOUT' -ForegroundColor Red }
    Select-String -Path (Join-Path $RepoRoot "Saved\Logs\$LogName") -Pattern $Pattern | ForEach-Object { $_.Line }
}

if ($All -or $Step -contains 'Export') {
    & (Join-Path $Here 'make_outfit.ps1') -Name $Name -Sets tactical -Step Export
}
if ($All -or $Step -contains 'Blender') {
    & $Blender -b -P (Join-Path $Here 'blender_outfit.py') -- (Join-Path $Work "${Name}_body.fbx") `
        (Join-Path $Work "${Name}_face.fbx") $Work tactical HAWKS 1 | Select-String 'FPG OUTFIT|Error|Traceback|line \d+'
}
if ($Name -eq 'HALO' -and ($All -or $Step -contains 'Hair')) {
    # 포니테일 (blender_hair_halo.py ponytail) — 몸 메시를 넘겨 꼬리가 등을 뚫지 않게
    $env:FPG_HAIR_STYLE = 'ponytail'
    $env:FPG_HAIR_BODY = (Join-Path $Work 'HALO_body.fbx')
    & $Blender -b -P (Join-Path $Here 'blender_hair_halo.py') -- (Join-Path $Work 'HALO_face.fbx') $HairWork $Strands |
        Select-String 'FPG HAIR|Error|Traceback|line \d+'
    $env:FPG_GROOM_ABC = (Join-Path $HairWork 'HALO_hair.abc'); $env:FPG_MH_QUIT = '1'
    Invoke-Editor (Join-Path $Here 'import_groom.py') 'FPGGroom.log' 'FPG GROOM|LogPython: Error'
}
if ($All -or $Step -contains 'Import') {
    $env:FPG_OUTFIT_LIST = "${Name}_tactical_HAWKS"; $env:FPG_MH_QUIT = '1'
    Invoke-Editor (Join-Path $Here 'import_outfit.py') 'FPGOutfitImport.log' 'FPG OUTFIT|LogPython: Error'
}
if ($All -or $Step -contains 'Capture') {
    $env:FPG_CAP_LIST = "$Name=$Asset.MHC_$Name"
    $env:FPG_CAP_WARMUP = '20'; $env:FPG_CAP_WAIT = '150'; $env:FPG_CAP_EV = "$Exposure"; $env:FPG_CAP_FACEONLY = '0'
    $env:FPG_CAP_TURN = '0'; $env:FPG_CAP_PITCHES = '0'; $env:FPG_CAP_SHOOT = '10'
    $env:FPG_CAP_STAGE = 'hangar'; $env:FPG_CAP_SHOTS = 'hangar'
    $env:FPG_CAP_OUTFIT = "/Game/FPG/Characters/Scenario/Outfits/SM_${Name}_tactical_HAWKS.SM_${Name}_tactical_HAWKS"
    $env:FPG_CAP_HIDEHAIR = '0'   # 헬멧은 손에 듦 — 머리카락 보임
    Invoke-Editor (Join-Path $Here 'capture_pilots_mh.py') 'FPGHangarCap.log' 'FPG CAP: saved|FPG CAP: .*(Error|실패|없음)|LogPython: Error'
    Remove-Item Env:FPG_CAP_STAGE, Env:FPG_CAP_SHOTS, Env:FPG_CAP_OUTFIT, Env:FPG_CAP_HIDEHAIR -ErrorAction SilentlyContinue
}
