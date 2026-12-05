<#
.SYNOPSIS
  조종사 8명 모델을 Blender 로 만들고 언리얼로 가져옵니다 (docs/14 D-32).

.DESCRIPTION
  1) Blender(배경 실행)가 Tools/blender/make_pilots.py 로 SourceArt/Pilots/SK_FPG_Pilot_*.fbx 와 미리보기 렌더를 만듭니다.
  2) 언리얼 커맨드릿이 Tools/blender/import_pilots.py 로 /Game/FPG/Meshes/Pilots 에 스켈레탈 메시로 가져옵니다.
  ⚠️ 언리얼 에디터가 떠 있으면 저장이 충돌하니 먼저 닫으십시오.

.EXAMPLE
  .\Tools\blender\make_pilots.ps1
  .\Tools\blender\make_pilots.ps1 -SkipImport       # FBX·미리보기만
  .\Tools\blender\make_pilots.ps1 -NoPreview        # 렌더 생략 (CPU 렌더라 수 분 걸림)
#>
[CmdletBinding()]
param(
    [string]$Blender = 'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe',
    [string]$EngineDir = 'D:\UE_5.8',
    [switch]$SkipImport,
    [switch]$NoPreview
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Out = Join-Path $RepoRoot 'SourceArt\Pilots'
New-Item -ItemType Directory -Force $Out | Out-Null

$BArgs = @('-b', '--factory-startup', '-P', (Join-Path $PSScriptRoot 'make_pilots.py'), '--', $Out)
if ($NoPreview) { $BArgs += '--no-preview' }
& $Blender @BArgs | Select-String -Pattern 'FPG pilot|Error|Traceback' | ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "Blender 실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
if ($SkipImport) { return }

$Cmd = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
& $Cmd (Join-Path $RepoRoot 'FPG.uproject') -run=pythonscript "-script=$(Join-Path $PSScriptRoot 'import_pilots.py')" `
    -unattended -nosplash -stdout -FullStdOutLogOutput |
    Select-String -Pattern 'FPG pilot import|Error|LogPython' | ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "가져오기 실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
