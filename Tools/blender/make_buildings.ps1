<#
.SYNOPSIS
  건물 모델을 Blender 로 만들고 언리얼로 가져옵니다 (docs/14 D-24).

.DESCRIPTION
  1) Blender(배경 실행)가 Tools/blender/make_buildings.py 로 SourceArt/Buildings/*.fbx 와 _preview.png 를 만듭니다.
  2) 언리얼 커맨드릿이 Tools/blender/import_buildings.py 로 /Game/FPG/Meshes/Buildings 에 가져옵니다.
  ⚠️ 언리얼 에디터가 떠 있으면 저장이 충돌하니 먼저 닫으십시오.

.EXAMPLE
  .\Tools\blender\make_buildings.ps1
  .\Tools\blender\make_buildings.ps1 -SkipImport     # FBX·미리보기만
#>
[CmdletBinding()]
param(
    [string]$Blender = 'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe',
    [string]$EngineDir = 'D:\UE_5.8',
    [switch]$SkipImport
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Out = Join-Path $RepoRoot 'SourceArt\Buildings'
New-Item -ItemType Directory -Force $Out | Out-Null

& $Blender -b --factory-startup -P (Join-Path $PSScriptRoot 'make_buildings.py') -- $Out |
    Select-String -Pattern 'FPG building|Error|Traceback' | ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "Blender 실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }

# 나무·관목 (D-25)
$Props = Join-Path $RepoRoot 'SourceArt\Props'
New-Item -ItemType Directory -Force $Props | Out-Null
& $Blender -b --factory-startup -P (Join-Path $PSScriptRoot 'make_props.py') -- $Props |
    Select-String -Pattern 'FPG prop|Error|Traceback' | ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "Blender(소품) 실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
# 랜드마크·다리 주탑·절벽 (D-26)
$Lm = Join-Path $RepoRoot 'SourceArt\Landmarks'
New-Item -ItemType Directory -Force $Lm | Out-Null
& $Blender -b --factory-startup -P (Join-Path $PSScriptRoot 'make_landmarks.py') -- $Lm |
    Select-String -Pattern 'FPG landmark|Error|Traceback' | ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "Blender(랜드마크) 실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
if ($SkipImport) { return }

$Cmd = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
& $Cmd (Join-Path $RepoRoot 'FPG.uproject') -run=pythonscript "-script=$(Join-Path $PSScriptRoot 'import_buildings.py')" `
    -unattended -nosplash -stdout -FullStdOutLogOutput |
    Select-String -Pattern 'FPG import|Error|LogPython' | ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "가져오기 실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
