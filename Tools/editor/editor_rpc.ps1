<#
.SYNOPSIS
  에디터를 한 번 띄워 두고 Python 작업을 차례로 보내는 러너 (fpg_editor_rpc.py).

.DESCRIPTION
  -Start   : 에디터를 띄우고 러너가 준비될 때까지 기다립니다 (-LiveCoding=false).
  -Script  : 작업 파일(.py)을 보내고 결과(표준 출력·예외)를 출력합니다. 작업 안에서는 quit_editor() 를
             부르지 마십시오 — 닫을 때는 -Quit 또는 작업에서 request_quit().
  -Quit    : 러너가 콜백을 풀고 정리한 뒤 에디터를 닫습니다. 닫힐 때까지 기다리고, 새 크래시 폴더가 생기면 알립니다.

  2026-12-05 임시 러너가 작업 안에서 quit_editor() 를 불러 종료 중 python311 크래시가 났습니다
  (사용자 화면에 Crash Reporter 창). 에디터 자동 작업은 이 러너를 쓰십시오.

.EXAMPLE
  .\Tools\editor\editor_rpc.ps1 -Start
  .\Tools\editor\editor_rpc.ps1 -Script .\my_job.py
  .\Tools\editor\editor_rpc.ps1 -Quit
#>
[CmdletBinding()]
param(
    [switch]$Start,
    [string]$Script,
    [switch]$Quit,
    [int]$TimeoutSec = 1800,
    [string]$EngineDir = 'D:\UE_5.8'
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Root = Join-Path $RepoRoot 'Saved\FPGRpc'
$Inbox = Join-Path $Root 'inbox'
$Outbox = Join-Path $Root 'outbox'
$Crashes = Join-Path $RepoRoot 'Saved\Crashes'
New-Item -ItemType Directory -Force $Inbox, $Outbox | Out-Null

function Get-Editor { Get-Process UnrealEditor -ErrorAction SilentlyContinue }

function Send-Job([string]$Path, [string]$Name) {
    $out = Join-Path $Outbox "$Name.txt"
    Remove-Item $out -ErrorAction SilentlyContinue
    Copy-Item $Path (Join-Path $Inbox "$Name.tmp")
    Rename-Item (Join-Path $Inbox "$Name.tmp") "$Name.py"   # 다 쓴 뒤 .py 로 — 반쯤 쓴 파일을 실행하지 않게
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while (-not (Test-Path $out)) {
        if ($sw.Elapsed.TotalSeconds -gt $TimeoutSec) { throw "RPC 시간 초과 ($Name)" }
        if (-not (Get-Editor)) { throw '에디터가 실행 중이 아닙니다' }
        Start-Sleep -Milliseconds 300
    }
    Start-Sleep -Milliseconds 150
    Get-Content $out -Encoding utf8
}

if ($Start) {
    if (Get-Editor) { Write-Host '에디터가 이미 떠 있습니다 — 그대로 씁니다' }
    else {
        $Editor = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
        $Runner = Join-Path $PSScriptRoot 'fpg_editor_rpc.py'
        Start-Process $Editor -ArgumentList @("`"$UProject`"", '/Engine/Maps/Entry', "-ExecCmds=`"py $Runner`"",
            '-LiveCoding=false', '-nosplash', '-log=FPGRpc.log') | Out-Null
    }
    $ping = Join-Path $env:TEMP 'fpg_rpc_ping.py'
    Set-Content $ping "print('pong')" -Encoding utf8
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($true) {
        $name = 'ping' + (Get-Date -Format 'HHmmssfff')
        Copy-Item $ping (Join-Path $Inbox "$name.py")
        $deadline = $sw.Elapsed.TotalSeconds + 20
        while ($sw.Elapsed.TotalSeconds -lt $deadline -and -not (Test-Path (Join-Path $Outbox "$name.txt"))) { Start-Sleep -Milliseconds 500 }
        if (Test-Path (Join-Path $Outbox "$name.txt")) { Write-Host 'RPC 준비됨'; break }
        Remove-Item (Join-Path $Inbox "$name.py") -ErrorAction SilentlyContinue
        if ($sw.Elapsed.TotalSeconds -gt 900) { throw '에디터 러너가 15분 안에 준비되지 않았습니다' }
    }
}

if ($Script) {
    Send-Job (Resolve-Path $Script).Path ('job' + (Get-Date -Format 'HHmmssfff'))
}

if ($Quit) {
    $before = @(Get-ChildItem $Crashes -Directory -ErrorAction SilentlyContinue | ForEach-Object Name)
    if (Get-Editor) {
        $q = Join-Path $env:TEMP 'fpg_rpc_quit.py'
        Set-Content $q '' -Encoding utf8
        Copy-Item $q (Join-Path $Inbox ('__quit__' + (Get-Date -Format 'HHmmssfff') + '.py'))
        $sw = [Diagnostics.Stopwatch]::StartNew()
        while ((Get-Editor) -and $sw.Elapsed.TotalSeconds -lt 180) { Start-Sleep -Milliseconds 500 }
        if (Get-Editor) { throw '에디터가 3분 안에 닫히지 않았습니다' }
    }
    $new = @(Get-ChildItem $Crashes -Directory -ErrorAction SilentlyContinue | Where-Object { $before -notcontains $_.Name })
    if ($new.Count) { Write-Host "⚠️ 새 크래시: $($new.Name -join ', ')" -ForegroundColor Red; exit 1 }
    Write-Host '에디터 정상 종료'
}
