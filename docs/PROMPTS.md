# 提示詞紀錄

本專案開發過程中，使用者在對話裡下達的所有提示詞，依時間順序整理。附截圖者標註「（附截圖）」並說明截圖重點。

## 1. 初始需求

請使用 C++（MSVC 與 Windows SDK）撰寫一個單檔 Win32 GUI 視窗小程式，檢測本機實體硬碟與邏輯磁碟區資訊，並以色彩區分所有頁籤、按鈕與介面區塊。

### 介面與色彩區分規格（正體中文 UI）
1. **視窗與字型設定**：
   - 視窗標題：`本機硬碟與磁碟區檢測工具`（預設大小約 900x460，支援視窗縮放與高 DPI `SetProcessDPIAware()`）。
   - 全介面統一使用 `Microsoft JhengHei UI`（微軟正黑體），字型大小設定為 13px。
   - 透過 `#pragma comment(linker, ...)` 啟用 `Microsoft.Windows.Common-Controls` 6.0 視覺樣式。
2. **多色彩頁籤控制項（`SysTabControl32` 搭配 `TCS_OWNERDRAWFIXED`）**：
   - 在 `WM_DRAWITEM` 中處理 `ODT_TAB`，為每個頁籤設定獨立色彩以明確區分：
     - **頁籤 1「實體硬碟總覽」**：選取時為深寶藍色底（`#1D4ED8`）配純白粗體字；未選取時為淺灰藍底（`#DBEAFE`）配深藍字。
     - **頁籤 2「邏輯磁碟區空間」**：選取時為深藍綠色底（`#0F766E`）配純白粗體字；未選取時為淺青綠底（`#CCFBF1`）配深綠字。
   - 切換頁籤（`TCN_SELCHANGE`）時動態切換顯示對應的 `SysListView32` 表格。
3. **多色彩功能按鈕區（`BS_OWNERDRAW` 搭配 `WM_DRAWITEM` 處理 `ODT_BUTTON`）**：
   - **「重新整理」按鈕**：亮藍色底（`#2563EB`）配純白字，點擊時重新掃描實體硬碟與磁碟區。
   - **「複製全部」按鈕**：翠綠色底（`#059669`）配純白字，點擊時將目前分頁表格內容複製到剪貼簿。
   - **「匯出文字檔」按鈕**：琥珀橘底（`#D97706`）配純白字，點擊時透過 `GetSaveFileNameW` 儲存為 UTF-8（含 BOM）的 `.txt` 檔。
   - 按鈕需包含按下狀態（`ODS_SELECTED`）的深色回饋與圓角或明確邊框繪製。
4. **資料表格區（`SysListView32` 報表模式 `LVS_REPORT`）**：
   - 啟用 `LVS_EX_FULLROWSELECT` 與 `LVS_EX_GRIDLINES`，並透過 `NM_CUSTOMDRAW` 為奇偶列設定微幅底色對比（白底與極淺灰底 `#F8FAFC`）。
   - **頁籤 1 欄位**：`編號`、`硬碟類型`、`型號`、`容量`、`介面`、`分割區樣式`、`序號`。
   - **頁籤 2 欄位**：`磁碟機代號`、`磁碟區標籤`、`檔案系統`、`總容量`、`可用空間`、`使用率`。
5. **狀態列（Status Bar）**：
   - 顯示目前偵測到的實體硬碟數量、磁碟區數量與最後更新時間。

### 硬碟與磁碟區偵測技術規格（免管理員權限）
1. **零外部依賴**：僅使用 `<windows.h>`、`<commctrl.h>`、`<winioctl.h>`、`<commdlg.h>` 與 C++ 標準函式庫。
2. **實體硬碟查詢（頁籤 1）**：
   - 使用 `CreateFileW` 掃描 `\\.\PhysicalDrive0` 至 `\\.\PhysicalDrive15`，`dwDesiredAccess` 設為 `0`。
   - `IOCTL_STORAGE_QUERY_PROPERTY`（`StorageDeviceProperty`）：取得 `BusType`、`ProductId` 與 `SerialNumber`。
   - `IOCTL_STORAGE_QUERY_PROPERTY`（`StorageDeviceSeekPenaltyProperty`）：取得 `IncursSeekPenalty`。
   - `IOCTL_DISK_GET_DRIVE_GEOMETRY_EX`：取得容量並換算為 `GB` 或 `TB`（1000 進位，保留一位小數）。
   - `IOCTL_DISK_GET_DRIVE_LAYOUT_EX`：取得分割區樣式（`GPT`、`MBR` 或 `RAW`）。
   - 類型判斷：`BusTypeNvme` 顯示 `NVMe SSD (M.2)`；`BusTypeSata` 且無尋道延遲顯示 `SATA SSD`；有尋道延遲顯示 `HDD (傳統機械硬碟)`；其他匯流排顯示介面名稱並附加 `(SSD)` 或 `(HDD)`。
3. **邏輯磁碟區查詢（頁籤 2）**：
   - 使用 `GetLogicalDriveStringsW` 列舉本機磁碟代號，搭配 `GetVolumeInformationW` 與 `GetDiskFreeSpaceExW` 取得標籤、檔案系統（NTFS/FAT32/exFAT）與容量資訊。

### 程式碼與交付要求
1. 自動修剪字串前後多餘空白與非列印控制字元，查詢失敗時顯示 `N/A`。
2. 確保所有 `HANDLE`、GDI 字型（`HFONT`）與畫刷（`HBRUSH`）資源正確建立與釋放，避免記憶體洩漏。
3. 提供完整單一 `.cpp` 原始碼，並在最後附上連結 `user32.lib`、`gdi32.lib`、`comctl32.lib`、`comdlg32.lib` 且設定 `/SUBSYSTEM:WINDOWS` 的 MSVC `cl.exe` 編譯指令。

## 2. 後續提示詞

| # | 提示詞 | 備註 |
|---|---|---|
| 2 | `D:\AI-Prj\HD-Info\three-d-glasses.svg，設定 icon and logo` | 指定圖示來源 |
| 3 | `設成 logo and icon` | 補充說明（上一步被中斷時送出） |
| 4 | `D:\AI-Prj\HD-Info\three-d-glasses.svg，設成 icon and logo` | 中斷後重新送出 |
| 5 | `內容都是空的` | （附截圖）表格區沒有內容，頁籤顯示異常 |
| 6 | `不要顯示邏輯，` | （附截圖）移除「邏輯磁碟區空間」頁籤 |
| 7 | `紅框內容改成"硬碟檢視工具"` | （附截圖）紅框標示視窗標題 |
| 8 | `多一個功能：匯出圖片檔` | 新增第四顆按鈕 |
| 9 | `把所有硬碟資訊列表匯出成圖片` | 說明匯出圖片的內容範圍 |
| 10 | （附截圖，標註）電腦型號、記憶體；頁籤「實體硬碟總覽」改成「硬碟總覽」 | 右上角新增電腦資訊區；頁籤改名 |
| 11 | `多一項資訊：CPU：、還有電腦型號，沒有完全顯示出來，預設不用完全顯示，但拖曳視窗時，要慢慢顯示出來` | （附截圖）加 CPU；文字區隨視窗寬度顯示更多 |
| 12 | `三列中的"："，要對齊` | （附截圖）冒號對齊 |
| 13 | `匯出圖片檔，要含腦型號、CPU、記憶體及電腦名稱` | 原文「腦型號」應為「電腦型號」 |
| 14 | `多一項資訊：電腦名稱` | （附截圖）視窗資訊區加第四行 |
| 15 | `檔案版本，利用年月日-時分秒做為版本號碼` | （附截圖）exe 屬性頁「檔案版本」 |
| 16 | `upload github` | 上傳到 GitHub |
| 17 | `好，繼續上傳` | 登入 GitHub 後繼續 |
| 18 | `將相關資料寫入 .md 且將所有 .md 存到 \docs` | 產生 `docs/README.md`、`docs/BUILD.md` |
| 19 | `好，推上去` | 推送文件 commit |
| 20 | `匯出圖片 ... 要押上日期` | 匯出圖片加匯出時間戳記 |
| 21 | `好，推上去` | 推送該改動 |
| 22 | `匯整這次所有的提示詞存入 .md` | 產生本檔 |
