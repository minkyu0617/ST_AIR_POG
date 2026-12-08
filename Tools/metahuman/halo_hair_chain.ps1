$R = 'C:\Users\82109\git\BS_STUDIO\ST_AIR_POG'
Set-Location $R
& .\Tools\metahuman\make_pilots_mh.ps1 -Scenario -SkipCloud -Only HALO -TimeoutSec 1500 | Select-String 'FPG MH: ===|없는 제약|Error|실패|저장|피부'
& .\Tools\metahuman\capture_pilots_mh.ps1 -Root /Game/FPG/Characters/Scenario -Pilots HALO -Wait 240
$env:FPG_MH_HEAD = '/Game/FPG/Characters/Scenario/MHC_HALO'
$env:FPG_MH_QUIT = '1'
$p = Start-Process 'D:\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe' -PassThru -ArgumentList @("`"$R\FPG.uproject`"", '/Engine/Maps/Entry',
  "-ExecCmds=`"py $R\Tools\metahuman\export_head_mesh.py`"", '-LiveCoding=false', '-unattended', '-nosplash', '-log=FPGHead.log')
if (-not $p.WaitForExit(900000)) { $p.Kill(); 'HEAD TIMEOUT' }
Select-String -Path "$R\Saved\Logs\FPGHead.log" -Pattern 'FPG HEAD|LogPython: Error' | % Line
'CHAIN DONE'
