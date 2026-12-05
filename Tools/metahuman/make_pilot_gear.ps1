<#
.SYNOPSIS
  조종사 헬멧·비행복 생성 (D-34) - 에디터를 띄워 make_pilot_gear.py 를 실행하고 끝나면 닫습니다.
.DESCRIPTION
  메타휴먼 조종사(make_pilots_mh.ps1 로 빌드된 BP_MHC_<CS>)가 있어야 합니다.
  헬멧 3종(공용 스태틱 메시)과 조종사별 비행복 2종(스켈레탈 메시)을 만들고,
  머리 크기를 재서 Config/DataTables/DT_Pilot.csv 의 HelmetFit 열을 채웁니다.
.EXAMPLE
  .\Tools\metahuman\make_pilot_gear.ps1
  .\Tools\metahuman\make_pilot_gear.ps1 -Only VEGA,ANVIL
  .\Tools\metahuman\make_pilot_gear.ps1 -SkipSuits       # 헬멧·맞춤값만
#>
[CmdletBinding()]
param(
    [string]$EngineDir = 'D:\UE_5.8',
    [string[]]$Only = @(),
    [switch]$SkipHelmets,
    [switch]$SkipSuits,
    [int]$TimeoutSec = 3600
)
$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$Script = Join-Path $PSScriptRoot 'make_pilot_gear.py'

$env:FPG_GEAR_ONLY = ($Only -join ',')
$env:FPG_GEAR_SKIP_HELMETS = $(if ($SkipHelmets) { '1' } else { '' })
$env:FPG_GEAR_SKIP_SUITS = $(if ($SkipSuits) { '1' } else { '' })
$env:FPG_GEAR_QUIT = '1'

$ArgList = @("`"$UProject`"", '/Engine/Maps/Entry', "-ExecCmds=`"py $Script`"", '-LiveCoding=false',
             '-unattended', '-nosplash', '-log=FPGPilotGear.log')
$Proc = Start-Process -FilePath $Exe -ArgumentList $ArgList -PassThru
if (-not $Proc.WaitForExit($TimeoutSec * 1000)) {
    $Proc.Kill()
    Write-Host 'TIMEOUT' -ForegroundColor Red
    exit 1
}
Select-String -Path (Join-Path $RepoRoot 'Saved\Logs\FPGPilotGear.log') -Pattern 'FPG GEAR|LogPython: Error|Fatal error' |
    ForEach-Object { $_.Line }
