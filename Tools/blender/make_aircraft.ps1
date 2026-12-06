<#
.SYNOPSIS
  전투기 모델 10종을 Blender 로 만들고 언리얼로 가져옵니다 (docs/14 "전투기 3D 모델").

.DESCRIPTION
  1) Blender(배경 실행)가 Tools/blender/make_aircraft_real.py 로 실사화 기체(D-38)를 만듭니다:
     SourceArt/Aircraft/SM_FPG_AC_<ID>.fbx + SourceArt/Aircraft/Textures/T_FPG_AC_<ID>_BaseColor·Roughness·Normal.png
     (UV 펼치기 + 절차 셰이더 굽기, 2048 — 기체당 수 분). 꼬리 번호 데칼은 Blender 파이썬에 Pillow 가 있어야 합니다.
     -Basic 이면 예전 단색 모델(make_aircraft.py, 텍스처 없음)을 만듭니다.
     -Render 를 주면 기체별 미리보기도 렌더합니다 (실사화: SourceArt/Aircraft/_web/_real_<ID>.png).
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
    [switch]$Render,
    [switch]$Basic,
    [string]$Only = ''
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Out = Join-Path $RepoRoot 'SourceArt\Aircraft'
New-Item -ItemType Directory -Force $Out | Out-Null
# Windows PowerShell 5.1 은 외부 프로그램의 stderr(예: Blender DeprecationWarning)를 'Stop' 아래에서
# 종료 오류로 바꿉니다. 성공 여부는 아래 $LASTEXITCODE 로 판단합니다.
$ErrorActionPreference = 'Continue'

if (-not $Basic) {
    # 꼬리 번호 데칼용 Pillow — Blender 내장 파이썬에 없으면 설치 시도 (실패해도 계속, 데칼만 빠짐)
    $Py = Get-ChildItem (Split-Path -Parent $Blender) -Recurse -Filter python.exe -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '\\python\\bin\\' } | Select-Object -First 1
    if ($Py) {
        & $Py.FullName -c "import PIL" 2>$null
        if ($LASTEXITCODE -ne 0) { & $Py.FullName -m pip install --quiet --user pillow 2>&1 | Out-Null }
    }
}
$Script = if ($Basic) { 'make_aircraft.py' } else { 'make_aircraft_real.py' }
$BArgs = @('-b', '--factory-startup', '--python-exit-code', '1', '-P', (Join-Path $PSScriptRoot $Script), '--', $Out, $Only)
if ($Render) { $BArgs += '--render' }
& $Blender @BArgs | Select-String -Pattern 'FPG aircraft|FPG real|FPG fit|Error|Traceback' | ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "Blender 실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
if ($SkipImport) { return }

$Cmd = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
& $Cmd (Join-Path $RepoRoot 'FPG.uproject') -run=pythonscript "-script=$(Join-Path $PSScriptRoot 'import_buildings.py')" `
    -unattended -nosplash -stdout -FullStdOutLogOutput |
    Select-String -Pattern 'FPG import|Error|LogPython' | ForEach-Object { $_.Line }
if ($LASTEXITCODE -ne 0) { Write-Host "가져오기 실패 (exit $LASTEXITCODE)" -ForegroundColor Red; exit 1 }
