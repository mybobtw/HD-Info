# 建置說明

## 需求

- Visual Studio（含 MSVC 與 Windows SDK）
- PowerShell

## 建置

```powershell
.\build.ps1
```

腳本會：

1. 依目前時間寫入 `version.h`。
2. 以 `rc` 編譯 `app.rc`（圖示與版本資源）。
3. 以 `cl` 編譯 `DiskInfo.cpp`，輸出 `DiskInfo.exe`。
4. 清除 `DiskInfo.obj`、`app.res`。

## 手動編譯

先在 x64 Native Tools 命令列產生 `version.h`（內容見下），再執行：

```
rc /nologo app.rc
cl /nologo /EHsc /O2 /W3 /utf-8 DiskInfo.cpp app.res /Fe:DiskInfo.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comctl32.lib comdlg32.lib
```

- 原始碼為無 BOM 的 UTF-8，**必須加 `/utf-8`**，否則中文字串會亂碼。
- `advapi32.lib` 由原始碼內的 `#pragma comment(lib, ...)` 帶入。

## 版本號

「檔案版本」= 建置時間，格式 `年月日-時分秒`，例如 `20261214-220641`。

`version.h` 範例：

```c
#define VER_NUM 2026,1214,2204,41
#define VER_STR "20261214-220641"
```

數字版本為四個 16 位數：`年, 月日, 時分, 秒`。屬性頁「檔案版本」顯示文字版本 `VER_STR`。

不經過 `build.ps1` 直接編譯時，版本會停在上一次的 `version.h`。

## 圖示

`app.ico` 為 PNG 內嵌格式，含 16/24/32/48/64/128/256 px。視窗圖示與右上角 logo 都從 `app.rc` 的資源 ID 1 載入。
