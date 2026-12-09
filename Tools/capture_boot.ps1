<#
.SYNOPSIS
  부팅 화면(FPGStartup, D-58) 촬영 — 게임을 띄워 부팅 화면을 붙잡아 두고 창을 캡처합니다.

.DESCRIPTION
  부팅 화면은 엔진 초기화 중 MoviePlayer 가 그려서 게임 코드로 스크린샷을 찍을 수 없습니다.
  -FPGBootHold=<초> 로 화면을 붙잡아 두고, 그 사이 Windows 창 영역을 캡처합니다.
  결과: Saved/Screenshots/WindowsEditor/FPG_Boot_<n>.png  (ShotAtSec = 창이 뜬 뒤 몇 초)
  빌드하지 않으므로 에디터를 닫지 않아도 됩니다. 캡처 중에는 게임 창을 가리지 마십시오.

.EXAMPLE
  .\Tools\capture_boot.ps1
#>
[CmdletBinding()]
param(
    [string]$EngineDir = 'D:\UE_5.8',
    [int[]]$ShotAtSec = @(1, 6),
    [int]$HoldSec = 22,
    [int]$ResX = 1920,
    [int]$ResY = 1080
)

$ErrorActionPreference = 'Stop'
$RepoRoot = Split-Path -Parent $PSScriptRoot
$UProject = Join-Path $RepoRoot 'FPG.uproject'
$Exe = Join-Path $EngineDir 'Engine\Binaries\Win64\UnrealEditor.exe'
$ShotDir = Join-Path $RepoRoot 'Saved\Screenshots\WindowsEditor'
New-Item -ItemType Directory -Force $ShotDir | Out-Null

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class FPGWin {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
"@
[FPGWin]::SetProcessDPIAware() | Out-Null

$Args = @("`"$UProject`"", '-game', '-LiveCoding=false', '-windowed', "-ResX=$ResX", "-ResY=$ResY",
          "-FPGBootHold=$HoldSec", '-nosplash', '-log=FPGBootShot.log')
$Proc = Start-Process -FilePath $Exe -ArgumentList $Args -PassThru
# 창은 엔진이 RHI 를 띄운 뒤(약 9초) 생깁니다 — 그때부터 셉니다
$Wait = Get-Date
do { Start-Sleep -Milliseconds 250; $Proc.Refresh() } while ($Proc.MainWindowHandle -eq [IntPtr]::Zero -and -not $Proc.HasExited -and ((Get-Date) - $Wait).TotalSeconds -lt 120)
$Start = Get-Date
$n = 0
foreach ($At in $ShotAtSec) {
    while (((Get-Date) - $Start).TotalSeconds -lt $At) { Start-Sleep -Milliseconds 200 }
    $Proc.Refresh()
    $H = $Proc.MainWindowHandle
    if ($H -eq [IntPtr]::Zero) { Write-Host "  창 없음 ($At s)" -ForegroundColor Red; continue }
    [FPGWin]::SetForegroundWindow($H) | Out-Null
    Start-Sleep -Milliseconds 300
    $R = New-Object FPGWin+RECT; [FPGWin]::GetClientRect($H, [ref]$R) | Out-Null
    $P = New-Object FPGWin+POINT; [FPGWin]::ClientToScreen($H, [ref]$P) | Out-Null
    $W = $R.R - $R.L; $Hh = $R.B - $R.T
    $Bmp = New-Object System.Drawing.Bitmap $W, $Hh
    $G = [System.Drawing.Graphics]::FromImage($Bmp)
    $G.CopyFromScreen($P.X, $P.Y, 0, 0, $Bmp.Size)
    $n++
    $Out = Join-Path $ShotDir ("FPG_Boot_{0}.png" -f $n)
    $Bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
    $G.Dispose(); $Bmp.Dispose()
    Write-Host "  $Out ($At s)"
}
Start-Sleep -Seconds 2
if (-not $Proc.HasExited) { $Proc.Kill() }
