<#
.SYNOPSIS
  타이틀 배경(SourceArt/UI/TitleArt)을 /Game/FPG/UI/Title 로 임포트합니다 (D-56).

.DESCRIPTION
  언리얼 에디터를 커맨드릿으로 띄워 Tools/import_title_art.py 를 실행합니다 (PythonScriptPlugin — 에디터 전용).
  결과 .uasset 은 Git LFS 로 커밋합니다. PNG 를 바꾸면 (py Tools/make_title_art.py) 이 스크립트를 다시 돌리십시오.
  ⚠️ 에디터가 떠 있으면 에셋 저장이 충돌할 수 있으니 먼저 닫으십시오.

.EXAMPLE
  .\Tools\import_title_art.ps1
#>
[CmdletBinding()]
param(
    [string]$EngineDir = 'D:\UE_5.8'
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $PSScriptRoot
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Cmd = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$Script = Join-Path $PSScriptRoot 'import_title_art.py'

& $Cmd $UProject -run=pythonscript "-script=$Script" -unattended -nosplash -nullrhi -stdout -FullStdOutLogOutput |
    Select-String -Pattern 'FPG title art|Error|LogPython' |
    ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
(Get-ChildItem (Join-Path $RepoRoot 'Content\FPG\UI\Title') -Recurse -Filter *.uasset).Count
