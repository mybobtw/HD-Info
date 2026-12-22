# 建置：版本號 = 建置時間 (年月日-時分秒)
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$d = Get-Date
$num = '{0},{1},{2},{3}' -f $d.Year, ($d.Month * 100 + $d.Day), ($d.Hour * 100 + $d.Minute), $d.Second
$str = $d.ToString('yyyyMMdd-HHmmss')
New-Item -ItemType Directory -Force build | Out-Null
[IO.File]::WriteAllText("$PSScriptRoot\build\version.h", "#define VER_NUM $num`r`n#define VER_STR `"$str`"`r`n", (New-Object Text.UTF8Encoding $false))
$bat = (Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat", "${env:ProgramFiles(x86)}\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat" -ErrorAction SilentlyContinue | Select-Object -First 1).FullName
cmd /c "`"$bat`" >nul 2>&1 && rc /nologo /I build /fo build\app.res src\app.rc && cl /nologo /EHsc /O2 /W3 /utf-8 /Fo:build\ src\DiskInfo.cpp build\app.res /Fe:build\DiskInfo.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comctl32.lib comdlg32.lib"
if ($LASTEXITCODE -ne 0) { throw "建置失敗 (exit code $LASTEXITCODE)" }
# 簽章：找不到憑證或時間戳記伺服器連不上時只警告，不中止建置
$cert = Get-ChildItem Cert:\CurrentUser\My -CodeSigningCert | Where-Object { $_.Subject -eq 'CN=DiskInfo (self-signed)' -and $_.NotAfter -gt $d } | Sort-Object NotAfter -Descending | Select-Object -First 1
if ($cert) {
    $sig = Set-AuthenticodeSignature build\DiskInfo.exe -Certificate $cert -HashAlgorithm SHA256 -TimestampServer 'http://timestamp.digicert.com'
    if (-not $sig.SignerCertificate) { Write-Warning "簽章失敗：$($sig.StatusMessage)" }
    elseif (-not $sig.TimeStamperCertificate) { Write-Warning '已簽章，但沒有時間戳記' }
} else {
    Write-Warning "找不到簽章憑證，exe 未簽章。建立指令：New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=DiskInfo (self-signed)' -CertStoreLocation Cert:\CurrentUser\My -NotAfter (Get-Date).AddYears(5)"
}
"版本：$str"
