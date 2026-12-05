<#
.SYNOPSIS
  메타휴먼 조종사 → 웹 뷰어용 GLB (Saved/PilotViewer/<콜사인>.glb, git 에 넣지 않음)
.DESCRIPTION
  1) 에디터를 띄워 export_pilots_glb.py 실행 → Saved/PilotViewer/_raw/<CS>.glb (+ _tex/<CS>/ 카드 아틀라스)
     glTF Exporter 플러그인은 FPG.uproject 에 켜지 않고 -EnablePlugins 로 이번 실행에만 켭니다.
     재질 굽기에 GPU 가 필요해 커맨드렛이 아닌 에디터 창으로 돌립니다.
  2) Blender 로 glb_postprocess.py 실행 → Saved/PilotViewer/<CS>.glb
     (머리카락 카드 재질 다시 만들기 · 눈 껍질 삭제 · 스페큘러 텍스처 제거)
.EXAMPLE
  .\Tools\metahuman\export_pilots_glb.ps1
  .\Tools\metahuman\export_pilots_glb.ps1 -Only VEGA -CardLod 1
  .\Tools\metahuman\export_pilots_glb.ps1 -SkipUnreal     # 후처리만 다시
#>
[CmdletBinding()]
param(
    [string]$EngineDir = 'D:\UE_5.8',
    [string]$Blender = 'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe',
    [string[]]$Only = @(),
    [int]$Lod = 0,            # 빌드 결과(OPTIMIZED MEDIUM) LOD 는 0~2 뿐
    [int]$CardLod = 2,        # 머리카락 카드 LOD (0~4) — 0 은 삼각형만 3배, 덮임은 비슷
    [int]$Bake = 1024,
    [string]$Suffix = '',     # 시험용: <CS><Suffix>.glb
    [switch]$SkipUnreal,
    [int]$TimeoutSec = 3600
)
$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$Script = Join-Path $PSScriptRoot 'export_pilots_glb.py'
$OutDir = Join-Path $RepoRoot 'Saved\PilotViewer'

# 머리색 (Melanin, Redness) — make_pilots_mh.py 의 PILOTS[...]["hair_color"] 와 같게 유지
$HairColor = [ordered]@{
    VEGA = @(0.95, 0.15); ANVIL = @(0.75, 0.2); KESTREL = @(1.0, 0.1); MISTRAL = @(0.45, 0.25)
    CIRCUIT = @(1.0, 0.05); BLAZE = @(0.9, 0.2); AURORA = @(0.4, 0.15); RAVEN = @(0.93, 0.1)
}
$Pilots = if ($Only) { $Only } else { @($HairColor.Keys) }

if (-not $SkipUnreal) {
    $env:FPG_GLB_ONLY = ($Only -join ',')
    $env:FPG_GLB_LOD = "$Lod"
    $env:FPG_GLB_CARD_LOD = "$CardLod"
    $env:FPG_GLB_BAKE = "$Bake"
    $env:FPG_GLB_SUFFIX = $Suffix
    $env:FPG_GLB_QUIT = '1'
    $ArgList = @("`"$UProject`"", '/Engine/Maps/Entry', "-ExecCmds=`"py $Script`"", '-EnablePlugins=GLTFExporter',
                 '-LiveCoding=false', '-unattended', '-nosplash', '-log=FPGPilotGlb.log')
    $Proc = Start-Process -FilePath $Exe -ArgumentList $ArgList -PassThru
    if (-not $Proc.WaitForExit($TimeoutSec * 1000)) {
        $Proc.Kill()
        Write-Host 'TIMEOUT' -ForegroundColor Red
        exit 1
    }
    Select-String -Path (Join-Path $RepoRoot 'Saved\Logs\FPGPilotGlb.log') -Pattern 'FPG GLB: .*(export|Error)|LogPython: Error|Fatal error' |
        ForEach-Object { $_.Line }
}

$ErrorActionPreference = 'Continue'   # Blender 는 경고를 stderr 로 냄
foreach ($Cs in $Pilots) {
    $Raw = Join-Path $OutDir "_raw\$Cs$Suffix.glb"
    if (-not (Test-Path $Raw)) { Write-Host "$Cs : raw 없음" -ForegroundColor Red; continue }
    $mel, $red = $HairColor[$Cs]
    & $Blender -b --factory-startup -P (Join-Path $PSScriptRoot 'glb_postprocess.py') -- `
        $Raw (Join-Path $OutDir "$Cs$Suffix.glb") (Join-Path $OutDir "_tex\$Cs") $mel $red 2>&1 |
        Select-String 'PP: wrote|Traceback|Error' | ForEach-Object { "$Cs : $($_.Line)" }
}
