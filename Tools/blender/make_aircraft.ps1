<#
.SYNOPSIS
  전투기 모델 10종을 Blender 로 만들고 언리얼로 가져옵니다 (docs/14 "전투기 3D 모델").

.DESCRIPTION
  1) Blender(배경 실행)가 Tools/blender/make_aircraft.py 로 SourceArt/Aircraft/SM_FPG_AC_<ID>.fbx 를 만듭니다.
     -Render 를 주면 기체별 미리보기 _preview_<ID>.png 도 렌더합니다 (Cycles, 수 분).
  2) 언리얼 커맨드릿이 Tools/blender/import_buildings.py 로 /Game/FPG/Meshes/Aircraft 에 가져옵니다.
  ⚠️ 언리얼 에디터가 떠 있으면 저장이 충돌하니 먼저 닫으십시오.

.EXAMPLE
  .\Tools\blender\make_aircraft.ps1
  .\Tools\blender\make_aircraft.ps1 -SkipImport -Render
#>
[CmdletBinding()]
param(
    [string]$Blender = 'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe',
    [string]$EngineDir = 'D:\UE_5.8',
    [switch]$SkipImport,
    [switch]$Render
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Out = Join-Path $RepoRoot 'SourceArt\Aircraft'
New-Item -ItemType Directory -Force $Out | Out-Null
# Windows PowerShell 5.1 은 외부 프로그램의 stderr(예: Blender DeprecationWarning)를 'Stop' 아래에서
# 종료 오류로 바꿉니다. 성공 여부는 아래 $LASTEXITCODE 로 판단합니다.
$ErrorActionPreference = 'Continue'

$BArgs = @('-b', '--factory-startup', '-P', (Join-Path $PSScriptRoot 'make_aircraft.py'), '--', $Out, '')
if ($Render) { $BArgs += '--render' }
& $Blender @BArgs | Select-String -Pattern 'FPG aircraft|Error|Traceback' | ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "Blender 실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
if ($SkipImport) { return }

$Cmd = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
& $Cmd (Join-Path $RepoRoot 'FPG.uproject') -run=pythonscript "-script=$(Join-Path $PSScriptRoot 'import_buildings.py')" `
    -unattended -nosplash -stdout -FullStdOutLogOutput |
    Select-String -Pattern 'FPG import|Error|LogPython' | ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "가져오기 실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
