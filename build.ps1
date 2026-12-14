# 建置：版本號 = 建置時間 (年月日-時分秒)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$d = Get-Date
$num = '{0},{1},{2},{3}' -f $d.Year, ($d.Month * 100 + $d.Day), ($d.Hour * 100 + $d.Minute), $d.Second
$str = $d.ToString('yyyyMMdd-HHmmss')
[IO.File]::WriteAllText("$PSScriptRoot\version.h", "#define VER_NUM $num`r`n#define VER_STR `"$str`"`r`n", (New-Object Text.UTF8Encoding $false))
$bat = (Get-ChildItem 'C:\Program Files\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat' | Select-Object -First 1).FullName
cmd /c "`"$bat`" >nul 2>&1 && rc /nologo app.rc && cl /nologo /EHsc /O2 /W3 /utf-8 DiskInfo.cpp app.res /Fe:DiskInfo.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comctl32.lib comdlg32.lib"
Remove-Item DiskInfo.obj, app.res -ErrorAction SilentlyContinue
"版本：$str"
