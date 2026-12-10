<#
.SYNOPSIS
  메타휴먼 조종사 생성 - 에디터를 띄워 make_pilots_mh.py 를 실행하고 끝나면 닫습니다.
.DESCRIPTION
  메타휴먼 빌드(TextureGraph)는 GPU 가 필요해 커맨드렛(-run=pythonscript)에서는 크래시합니다(UE 5.8, 2026-12-05).
  그래서 실제 에디터 창을 띄워 -ExecCmds 로 스크립트를 돌립니다. 실행 중 에디터 창은 멈춘 것처럼 보입니다.
  처음 클라우드 단계(오토리깅·텍스처)에서 Chrome 에 Epic 로그인 페이지가 뜨면 10분 안에 로그인하십시오.
.EXAMPLE
  .\Tools\metahuman\make_pilots_mh.ps1                  # 8명 처음부터 + 리깅·텍스처·빌드
  .\Tools\metahuman\make_pilots_mh.ps1 -Only VEGA,ANVIL
  .\Tools\metahuman\make_pilots_mh.ps1 -OnlyCloud       # 이미 만든 캐릭터에 리깅·텍스처·빌드만
  .\Tools\metahuman\make_pilots_mh.ps1 -SkipCloud       # 모양만 (로그인 불필요)
  .\Tools\metahuman\make_pilots_mh.ps1 -Scenario -SkipCloud   # 시나리오 인물 시안 8명 (D-45)
  .\Tools\metahuman\make_pilots_mh.ps1 -OnlyCloud -Recolor -Only AURORA   # 머리색만 바꿔 다시 빌드
#>
[CmdletBinding()]
param(
    [string]$EngineDir = 'D:\UE_5.8',
    [string[]]$Only = @(),
    [switch]$OnlyCloud,
    [switch]$SkipCloud,
    [switch]$Recolor,
    [switch]$Scenario,         # 시나리오 인물 시안 (D-45) — 보통 -SkipCloud 와 함께          # -OnlyCloud 와 함께: 머리색만 다시 칠하고 다시 빌드
    [int]$TimeoutSec = 7200
)
$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$Script = Join-Path $PSScriptRoot 'make_pilots_mh.py'

$env:FPG_MH_ONLY = ($Only -join ',')
$env:FPG_MH_ONLY_CLOUD = $(if ($OnlyCloud) { '1' } else { '' })
$env:FPG_MH_SKIP_CLOUD = $(if ($SkipCloud) { '1' } else { '' })
$env:FPG_MH_RECOLOR = $(if ($Recolor) { '1' } else { '' })
$env:FPG_MH_SET = $(if ($Scenario) { 'scenario' } else { '' })
$env:FPG_MH_QUIT = '1'

$ArgList = @("`"$UProject`"", '/Engine/Maps/Entry', "-ExecCmds=`"py $Script`"", '-LiveCoding=false',
             '-unattended', '-nosplash', '-log=FPGPilotMake.log')
$Proc = Start-Process -FilePath $Exe -ArgumentList $ArgList -PassThru
if (-not $Proc.WaitForExit($TimeoutSec * 1000)) {
    $Proc.Kill()
    Write-Host 'TIMEOUT' -ForegroundColor Red
    exit 1
}
Select-String -Path (Join-Path $RepoRoot 'Saved\Logs\FPGPilotMake.log') -Pattern 'FPG MH|LogPython: Error|Fatal error' |
    ForEach-Object { $_.Line }
