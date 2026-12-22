# 硬碟檢視工具

單檔 Win32 GUI 程式（C++ / MSVC），列出本機實體硬碟資訊與電腦基本資訊。免管理員權限，無外部相依。

## 功能

- **硬碟總覽**：掃描 `\\.\PhysicalDrive0` ~ `15`，顯示編號、硬碟類型、型號、容量、介面、分割區樣式、序號。
- **電腦資訊**（視窗右上）：電腦名稱、電腦型號、CPU、記憶體。視窗拉寬時顯示更多文字。
- **重新整理**：重新掃描硬碟。
- **複製全部**：把表格以 Tab 分隔複製到剪貼簿。
- **匯出文字檔**：存成 UTF-8（含 BOM）`.txt`。
- **匯出圖片檔**：存成 PNG，含電腦資訊、匯出時間（日期時間戳記）與整張硬碟表格。
- 狀態列：硬碟數量、最後更新時間。
- 介面：微軟正黑體 UI 13px、高 DPI、按鈕與頁籤自繪上色、奇偶列底色。

## 硬碟類型判斷

| 條件 | 顯示 |
|---|---|
| BusType = NVMe | `NVMe SSD (M.2)` |
| BusType = SATA，無尋道延遲 | `SATA SSD` |
| BusType = SATA，有尋道延遲 | `HDD (傳統機械硬碟)` |
| 其他匯流排 | 介面名稱 + `(SSD)` 或 `(HDD)` |

容量以 1000 進位換算為 GB / TB，保留一位小數。查詢失敗顯示 `N/A`。

## 資料來源

| 項目 | API |
|---|---|
| 型號、序號、介面 | `IOCTL_STORAGE_QUERY_PROPERTY` (`StorageDeviceProperty`) |
| 尋道延遲 | `IOCTL_STORAGE_QUERY_PROPERTY` (`StorageDeviceSeekPenaltyProperty`) |
| 容量 | `IOCTL_DISK_GET_DRIVE_GEOMETRY_EX` |
| 分割區樣式 | `IOCTL_DISK_GET_DRIVE_LAYOUT_EX` |
| 電腦名稱 | `GetComputerNameW` |
| 電腦型號 | 登錄 `HKLM\HARDWARE\DESCRIPTION\System\BIOS` |
| CPU | 登錄 `HKLM\HARDWARE\DESCRIPTION\System\CentralProcessor\0` |
| 記憶體 | `GlobalMemoryStatusEx`（四捨五入到整數 GB） |

以 `dwDesiredAccess = 0` 開啟磁碟，不需管理員權限。部分資訊（如分割區樣式）在權限不足時可能顯示 `N/A`。

## 檔案

| 檔案 | 說明 |
|---|---|
| `src/DiskInfo.cpp` | 主程式（單檔） |
| `src/app.rc` | 圖示與版本資源 |
| `src/app.ico` | 由 `three-d-glasses.svg` 重繪的圖示（16~256 px） |
| `src/three-d-glasses.svg` | 圖示原始檔 |
| `build.ps1` | 建置腳本，版本號 = 建置時間 |
| `build/` | 建置輸出（執行檔與中間檔，不納入版控） |
| `docs/` | 文件 |

建置方式見 [BUILD.md](BUILD.md)。
