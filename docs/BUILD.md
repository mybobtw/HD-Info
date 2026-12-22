# 建置說明

## 需求

- Visual Studio（含 MSVC 與 Windows SDK）
- PowerShell

## 建置

```powershell
.\build.ps1
```

腳本會：

1. 建立 `build/`（若不存在），依目前時間寫入 `build/version.h`。
2. 以 `rc` 編譯 `src/app.rc`（圖示與版本資源），輸出 `build/app.res`。
3. 以 `cl` 編譯 `src/DiskInfo.cpp`，輸出 `build/DiskInfo.obj`、`build/DiskInfo.exe` 與 `build/DiskInfo.exe.manifest`。

4. 以 `CN=DiskInfo (self-signed)` 憑證簽章（SHA256，DigiCert 時間戳記）。

編譯失敗（結束代碼非 0）時，腳本會中止並回報錯誤。

## 數位簽章

憑證放在 `Cert:\CurrentUser\My`。換電腦建置時先建立一次：

```powershell
New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=DiskInfo (self-signed)' -CertStoreLocation Cert:\CurrentUser\My -NotAfter (Get-Date).AddYears(5)
```

找不到憑證時只顯示警告，exe 不簽章。自簽憑證預設不受信任，`Get-AuthenticodeSignature` 狀態為 `UnknownError` 屬正常。

## 手動編譯

先在 x64 Native Tools 命令列切到專案根目錄，建立 `build\`，產生 `build\version.h`（內容見下），再執行：

```
rc /nologo /I build /fo build\app.res src\app.rc
cl /nologo /EHsc /O2 /W3 /utf-8 /Fo:build\ src\DiskInfo.cpp build\app.res /Fe:build\DiskInfo.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comctl32.lib comdlg32.lib
```

- 原始碼為無 BOM 的 UTF-8，**必須加 `/utf-8`**，否則中文字串會亂碼。
- `advapi32.lib`、`gdiplus.lib`、`dwmapi.lib`、`uxtheme.lib`、`shell32.lib`、`shlwapi.lib`、`xmllite.lib` 由原始碼內的 `#pragma comment(lib, ...)` 帶入。

## 版本號

「檔案版本」= 建置時間，格式 `年月日-時分秒`，例如 `20261214-220641`。

`version.h` 範例：

```c
#define VER_NUM 2026,1214,2204,41
#define VER_STR "20261214-220641"
```

數字版本為四個 16 位數：`年, 月日, 時分, 秒`。屬性頁「檔案版本」顯示文字版本 `VER_STR`。

不經過 `build.ps1` 直接編譯時，版本會停在上一次的 `build/version.h`。

## 圖示

`src/app.ico` 為 PNG 內嵌格式，含 16/24/32/48/64/128/256 px。視窗圖示與右上角 logo 都從 `src/app.rc` 的資源 ID 1 載入。
