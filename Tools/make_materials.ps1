<#
.SYNOPSIS
  FPG 재질 라이브러리(/Game/FPG/Materials)를 Tools/make_materials.py 로 다시 만듭니다.

.DESCRIPTION
  언리얼 에디터를 커맨드릿으로 띄워 Python 스크립트를 실행합니다 (PythonScriptPlugin — 에디터 전용).
  결과 .uasset 은 Git LFS 로 커밋합니다. 재질을 바꾸려면 .py 를 고치고 이 스크립트를 다시 돌리십시오.
  ⚠️ 에디터가 떠 있으면 에셋 저장이 충돌할 수 있으니 먼저 닫으십시오.

.EXAMPLE
  .\Tools\make_materials.ps1
#>
[CmdletBinding()]
param(
    [string]$EngineDir = 'D:\UE_5.8',
    [string]$Only = ''   # 예: -Only flame — 그 재질만 다시 만듭니다 (나머지 .uasset 은 그대로)
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $PSScriptRoot
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Cmd = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$Script = Join-Path $PSScriptRoot 'make_materials.py'

$env:FPG_MAT_ONLY = $Only
& $Cmd $UProject -run=pythonscript "-script=$Script" -unattended -nosplash -nullrhi:0 -stdout -FullStdOutLogOutput |
    Select-String -Pattern 'FPG material|FPG materials|Error|error C|LogPython' |
    ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
Get-ChildItem (Join-Path $RepoRoot 'Content\FPG\Materials') -Filter *.uasset | Select-Object Name, Length
