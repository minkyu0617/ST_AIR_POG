<#
.SYNOPSIS
  조종사 비행복·수여식 제복 3D 만들기 — 메타휴먼 몸 뽑기 → 블렌더로 옷 만들기 → 언리얼로 들여오기 → 입혀 촬영 (D-52).
.DESCRIPTION
  Export  : 에디터를 띄워 export_body_mesh.py — Saved/OutfitWork/<이름>_body.fbx·_face.fbx·_body.json
  Blender : blender_outfit.py — Saved/OutfitWork/<이름>_<세트>_<부대>.fbx(조각별), SM_…fbx(한 메시), _mats.json, 확인용 렌더 4장
  Import  : 에디터를 띄워 import_outfit.py — /Game/FPG/Characters/Scenario/Outfits/SM_… + MI_Outfit_<키>
  Capture : capture_pilots_mh.py 를 의상 입힌 채로 (FPG_CAP_OUTFIT) 회전 촬영 — Saved/Screenshots/FPG_Pilot_<이름>_<세트>_turn_*.png
  세트: flight(비행 시: 헬멧·하네스·G-슈트) / ground(지상: MA-1 재킷) / dress(수여식 제복·정모)
.EXAMPLE
  .\Tools\metahuman\make_outfit.ps1 -Name LANCER -Sets flight,dress -Step All
  .\Tools\metahuman\make_outfit.ps1 -Name LANCER -Sets dress -Team EAGLES -Step Blender,Import,Capture
#>
[CmdletBinding()]
param(
    [string]$Name = 'LANCER',
    [string[]]$Sets = @('flight', 'dress'),
    [ValidateSet('HAWKS', 'EAGLES')][string]$Team = 'HAWKS',
    [string[]]$Step = @('All'),
    [string]$EngineDir = 'D:\UE_5.8',
    [string]$Blender = 'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe',
    [int]$Turn = 4,
    [switch]$OutfitOnly,   # 사람을 숨기고 옷만 촬영 (FPG_Pilot_<이름>_<세트>_only_turn_*.png)
    [int]$TimeoutSec = 1800
)
$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$Work = Join-Path $RepoRoot 'Saved\OutfitWork'
$Asset = "/Game/FPG/Characters/Scenario/MHC_$Name"
$All = $Step -contains 'All'

function Invoke-Editor([string]$Script, [string]$LogName) {
    $ArgList = @("`"$UProject`"", '/Engine/Maps/Entry', "-ExecCmds=`"py $Script`"", '-LiveCoding=false',
                 '-unattended', '-nosplash', "-log=$LogName")
    $Proc = Start-Process -FilePath $Exe -ArgumentList $ArgList -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) { $Proc.Kill(); Write-Host 'TIMEOUT' -ForegroundColor Red }
    Select-String -Path (Join-Path $RepoRoot "Saved\Logs\$LogName") -Pattern 'FPG (BODY|OUTFIT|CAP): |LogPython: Error' |
        ForEach-Object { $_.Line }
}

if ($All -or $Step -contains 'Export') {
    $env:FPG_MH_BODY = $Asset; $env:FPG_MH_QUIT = '1'
    Invoke-Editor (Join-Path $PSScriptRoot 'export_body_mesh.py') 'FPGOutfitExport.log'
}
if ($All -or $Step -contains 'Blender') {
    foreach ($S in $Sets) {
        & $Blender -b -P (Join-Path $PSScriptRoot 'blender_outfit.py') -- (Join-Path $Work "${Name}_body.fbx") `
            (Join-Path $Work "${Name}_face.fbx") $Work $S $Team 1 | Select-String 'FPG OUTFIT|Error|Traceback'
    }
}
if ($All -or $Step -contains 'Import') {
    $env:FPG_OUTFIT_LIST = ($Sets | ForEach-Object { "${Name}_${_}_$Team" }) -join ';'
    $env:FPG_MH_QUIT = '1'
    Invoke-Editor (Join-Path $PSScriptRoot 'import_outfit.py') 'FPGOutfitImport.log'
}
if ($All -or $Step -contains 'Capture') {
    foreach ($S in $Sets) {
        # 인물마다·세트마다 에디터를 새로 띄움 (한 세션에서 여러 번 찍으면 머리카락·옷이 빠지는 일이 있었음)
        $Tag = $(if ($OutfitOnly) { "${Name}_${S}_only" } else { "${Name}_$S" })
        $env:FPG_CAP_LIST = "$Tag=$Asset.MHC_$Name"
        $env:FPG_CAP_OUTFIT_ONLY = $(if ($OutfitOnly) { '1' } else { '0' })
        $env:FPG_CAP_WARMUP = '20'; $env:FPG_CAP_WAIT = '70'; $env:FPG_CAP_EV = '0'; $env:FPG_CAP_FACEONLY = '0'
        $env:FPG_CAP_TURN = "$Turn"; $env:FPG_CAP_PITCHES = '0'
        $env:FPG_CAP_OUTFIT = "/Game/FPG/Characters/Scenario/Outfits/SM_${Name}_${S}_$Team.SM_${Name}_${S}_$Team"
        # 헬멧·정모를 쓰는 세트는 머리카락을 숨김 (모자 밖으로 뚫고 나옴)
        $env:FPG_CAP_HIDEHAIR = $(if ($S -in @('flight', 'dress')) { '1' } else { '0' })
        Invoke-Editor (Join-Path $PSScriptRoot 'capture_pilots_mh.py') 'FPGOutfitCap.log'
    }
    Remove-Item Env:FPG_CAP_OUTFIT, Env:FPG_CAP_HIDEHAIR, Env:FPG_CAP_OUTFIT_ONLY -ErrorAction SilentlyContinue
}
