// 本機硬碟與磁碟區檢測工具 - 單檔 Win32 GUI (MSVC, 免管理員權限)
// 編譯指令見檔案最後。原始碼為 UTF-8，需加 /utf-8。
#define UNICODE
#define _UNICODE
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <winioctl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <xmllite.h>
#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>
// GDI+ 標頭需要 min / max (本檔已定義 NOMINMAX)
namespace Gdiplus { using std::min; using std::max; }
#include <gdiplus.h>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "xmllite.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

// ---------- 常數 ----------
enum { ID_TAB = 100, ID_LIST0, ID_LIST1, ID_STATUS, ID_BTN_REFRESH, ID_BTN_COPY, ID_BTN_EXPORT, ID_BTN_IMAGE,
       ID_THEME_LABEL, ID_THEME };

// 匯出 PNG 專用固定色 (不隨佈景主題改變)
const COLORREF C_BG        = RGB(0xF1, 0xF5, 0xF9);
const COLORREF C_ROW_ODD   = RGB(0xF8, 0xFA, 0xFC);
const COLORREF C_ROW_EVEN  = RGB(0xFF, 0xFF, 0xFF);
const COLORREF C_ROW_TEXT  = RGB(0x0F, 0x17, 0x2A);
const COLORREF C_WHITE     = RGB(0xFF, 0xFF, 0xFF);
const COLORREF kExportHead = RGB(0x1D, 0x4E, 0xD8);

// ---------- 佈景主題色票 (畫面所有顏色集中於此) ----------
constexpr COLORREF Hex(unsigned v) { return RGB(v >> 16, (v >> 8) & 0xFF, v & 0xFF); }

struct Theme {
    const wchar_t* name;      // 選單文字，同時是設定檔儲存值
    bool dark;
    COLORREF bg, card, border;
    BYTE borderA;             // 邊框不透明度 (0~255)
    COLORREF text, sub, accent, onAccent, ok, warn, danger, extra;
};

const Theme kThemes[] = {
    { L"清爽辦公（淺）", false, Hex(0xF4F6F9), Hex(0xFFFFFF), Hex(0xCBD5E1), 255,
      Hex(0x1E293B), Hex(0x475569), Hex(0x2563EB), Hex(0xFFFFFF), Hex(0x16A34A), Hex(0xD97706), Hex(0xDC2626), Hex(0x7C3AED) },
    { L"護眼紙張（淺）", false, Hex(0xF5F3EF), Hex(0xFFFFFF), Hex(0xCBD5E1), 255,
      Hex(0x292524), Hex(0x57534E), Hex(0x0F766E), Hex(0xFFFFFF), Hex(0x16A34A), Hex(0xD97706), Hex(0xDC2626), Hex(0x7C3AED) },
    { L"極簡冷灰（淺）", false, Hex(0xEEF2F6), Hex(0xFFFFFF), Hex(0xCBD5E1), 255,
      Hex(0x0F172A), Hex(0x475569), Hex(0x0284C7), Hex(0xFFFFFF), Hex(0x16A34A), Hex(0xD97706), Hex(0xDC2626), Hex(0x7C3AED) },
    { L"沉穩石墨（深）", true, Hex(0x1E222A), Hex(0x282C34), Hex(0xFFFFFF), 26,
      Hex(0xE2E8F0), Hex(0x94A3B8), Hex(0x38BDF8), Hex(0x0F172A), Hex(0x4ADE80), Hex(0xFBBF24), Hex(0xF87171), Hex(0xA78BFA) },
    { L"柔和深綠（深）", true, Hex(0x1A201E), Hex(0x232B28), Hex(0xFFFFFF), 26,
      Hex(0xE2ECE9), Hex(0x9BB0A8), Hex(0x34D399), Hex(0x0F172A), Hex(0x4ADE80), Hex(0xFBBF24), Hex(0xF87171), Hex(0xA78BFA) },
};
const int kThemeCount = (int)(sizeof(kThemes) / sizeof(kThemes[0]));

const wchar_t* const kTabTitle[2] = { L"硬碟總覽", L"" };
const int kPages = 1;

const wchar_t* const kCols[2][7] = {
    { L"編號", L"硬碟類型", L"型號", L"容量", L"介面", L"分割區樣式", L"序號" },
    { L"磁碟機代號", L"磁碟區標籤", L"檔案系統", L"總容量", L"可用空間", L"使用率", nullptr },
};
const int kColCount[2] = { 7, 6 };
const int kColWidth[2][7] = { { 80, 170, 220, 100, 90, 110, 200 }, { 110, 170, 110, 120, 120, 100, 0 } };

typedef std::vector<std::wstring> Row;

// ---------- 全域狀態 ----------
struct Fonts {
    HFONT ui = nullptr, bold = nullptr, title = nullptr;          // 微軟正黑體
    HFONT mono = nullptr, monoBold = nullptr, monoTitle = nullptr; // Consolas
};

struct App {
    HWND main = nullptr, tab = nullptr, list[2] = {}, status = nullptr, btn[4] = {};
    HWND themeLabel = nullptr, themeCombo = nullptr;
    Fonts f;
    HBRUSH brCard = nullptr;
    HICON logo = nullptr;
    int theme = 0;
    HWND hot = nullptr;      // 滑鼠所在的按鈕、下拉選單或頁籤
    int hotRow = -1;         // 滑鼠所在的清單列
    bool saveWarned = false;
    int dpi = 96;
    std::vector<Row> rows[2];
    std::wstring pcname = L"N/A", model = L"N/A", cpu = L"N/A", mem = L"N/A";
} g;

int S(int v) { return MulDiv(v, g.dpi, 96); }

// ---------- RAII ----------
struct Handle {
    HANDLE h;
    explicit Handle(HANDLE x) : h(x) {}
    ~Handle() { if (h != INVALID_HANDLE_VALUE && h) CloseHandle(h); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    bool ok() const { return h != INVALID_HANDLE_VALUE && h; }
    operator HANDLE() const { return h; }
};

// ---------- 字串工具 ----------
// 移除控制字元，修剪前後空白；空字串回傳 N/A
std::wstring Clean(const std::wstring& s) {
    std::wstring t;
    for (wchar_t c : s)
        if (c >= 0x20 && !(c >= 0x7F && c <= 0x9F)) t.push_back(c);
    size_t b = t.find_first_not_of(L' ');
    if (b == std::wstring::npos) return L"N/A";
    size_t e = t.find_last_not_of(L' ');
    return t.substr(b, e - b + 1);
}

std::wstring AnsiAt(const BYTE* base, DWORD off, size_t total) {
    if (off == 0 || off >= total) return L"N/A";
    const char* p = reinterpret_cast<const char*>(base) + off;
    size_t len = 0;
    while (off + len < total && p[len]) ++len;
    if (!len) return L"N/A";
    int n = MultiByteToWideChar(CP_ACP, 0, p, (int)len, nullptr, 0);
    if (n <= 0) return L"N/A";
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_ACP, 0, p, (int)len, &w[0], n);
    return Clean(w);
}

std::wstring FmtSize(unsigned long long b) {
    wchar_t buf[48];
    if (b >= 1000000000000ULL) swprintf_s(buf, L"%.1f TB", b / 1e12);
    else                       swprintf_s(buf, L"%.1f GB", b / 1e9);
    return buf;
}

// ---------- 實體硬碟 ----------
const wchar_t* BusName(DWORD t) {
    static const wchar_t* const n[] = {
        L"未知", L"SCSI", L"ATAPI", L"ATA", L"1394", L"SSA", L"Fibre", L"USB", L"RAID",
        L"iSCSI", L"SAS", L"SATA", L"SD", L"MMC", L"虛擬", L"檔案虛擬", L"Storage Spaces", L"NVMe" };
    return t < sizeof(n) / sizeof(n[0]) ? n[t] : L"其他";
}

std::vector<Row> ScanDisks() {
    std::vector<Row> out;
    for (int i = 0; i < 16; ++i) {
        wchar_t path[64];
        swprintf_s(path, L"\\\\.\\PhysicalDrive%d", i);
        Handle h(CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
        if (!h.ok()) continue;

        Row r(7, L"N/A");
        wchar_t num[16];
        swprintf_s(num, L"磁碟 %d", i);
        r[0] = num;

        DWORD ret = 0;
        STORAGE_PROPERTY_QUERY q = {};
        q.QueryType = PropertyStandardQuery;

        // 裝置屬性
        DWORD bus = 0xFFFFFFFF;
        q.PropertyId = StorageDeviceProperty;
        BYTE buf[2048] = {};
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, buf, sizeof buf, &ret, nullptr)
            && ret >= sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
            auto* d = reinterpret_cast<STORAGE_DEVICE_DESCRIPTOR*>(buf);
            bus = (DWORD)d->BusType;
            r[2] = AnsiAt(buf, d->ProductIdOffset, ret);
            r[4] = BusName(bus);
            r[6] = AnsiAt(buf, d->SerialNumberOffset, ret);
        }

        // 尋道延遲
        bool seekOk = false, seek = false;
        q.PropertyId = StorageDeviceSeekPenaltyProperty;
        DEVICE_SEEK_PENALTY_DESCRIPTOR sp = {};
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, &sp, sizeof sp, &ret, nullptr)
            && ret >= sizeof sp) {
            seekOk = true;
            seek = sp.IncursSeekPenalty != FALSE;
        }

        // 類型
        if (bus == 17)                 r[1] = L"NVMe SSD (M.2)";
        else if (bus == 11 && seekOk)  r[1] = seek ? L"HDD (傳統機械硬碟)" : L"SATA SSD";
        else if (bus != 0xFFFFFFFF)    r[1] = std::wstring(BusName(bus)) + (seekOk ? (seek ? L" (HDD)" : L" (SSD)") : L"");

        // 容量
        alignas(8) BYTE gb[1024] = {};
        if (DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, gb, sizeof gb, &ret, nullptr))
            r[3] = FmtSize((unsigned long long)reinterpret_cast<DISK_GEOMETRY_EX*>(gb)->DiskSize.QuadPart);

        // 分割區樣式
        std::vector<BYTE> lb(16384);
        BOOL ok = FALSE;
        for (int k = 0; k < 6; ++k) {
            ok = DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_LAYOUT_EX, nullptr, 0, lb.data(), (DWORD)lb.size(), &ret, nullptr);
            if (ok || GetLastError() != ERROR_INSUFFICIENT_BUFFER) break;
            lb.resize(lb.size() * 2);
        }
        if (ok) {
            switch (reinterpret_cast<DRIVE_LAYOUT_INFORMATION_EX*>(lb.data())->PartitionStyle) {
            case PARTITION_STYLE_GPT: r[5] = L"GPT"; break;
            case PARTITION_STYLE_MBR: r[5] = L"MBR"; break;
            default:                  r[5] = L"RAW"; break;
            }
        }
        out.push_back(std::move(r));
    }
    return out;
}

// ---------- 介面更新 ----------
void FillList(int idx) {
    HWND h = g.list[idx];
    SendMessageW(h, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(h);
    for (int r = 0; r < (int)g.rows[idx].size(); ++r) {
        const Row& row = g.rows[idx][r];
        LVITEMW it = {};
        it.mask = LVIF_TEXT;
        it.iItem = r;
        it.pszText = const_cast<LPWSTR>(row[0].c_str());
        ListView_InsertItem(h, &it);
        for (int c = 1; c < kColCount[idx]; ++c)
            ListView_SetItemText(h, r, c, const_cast<LPWSTR>(row[c].c_str()));
    }
    SendMessageW(h, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(h, nullptr, TRUE);
}

void SetStatus(int part, const wchar_t* text) {
    SendMessageW(g.status, SB_SETTEXTW, part, (LPARAM)text);
}

void Refresh() {
    HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    g.rows[0] = ScanDisks();
    FillList(0);

    wchar_t s[96];
    swprintf_s(s, L"實體硬碟：%d 個", (int)g.rows[0].size());
    SetStatus(0, s);
    SYSTEMTIME st;
    GetLocalTime(&st);
    swprintf_s(s, L"最後更新：%04d-%02d-%02d %02d:%02d:%02d",
               st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    SetStatus(1, s);
    SetCursor(old);
}

void ShowPage(int sel) {
    ShowWindow(g.list[0], sel == 0 ? SW_SHOW : SW_HIDE);
}

void Layout() {
    RECT rc;
    GetClientRect(g.main, &rc);
    int w = rc.right, h = rc.bottom;

    SendMessageW(g.status, WM_SIZE, 0, 0);
    int parts[2] = { w * 3 / 10, -1 };
    SendMessageW(g.status, SB_SETPARTS, 2, (LPARAM)parts);
    RECT sr;
    GetWindowRect(g.status, &sr);
    int sh = sr.bottom - sr.top;

    // 工具列卡片：按鈕靠左；logo、佈景主題選單靠右
    int m = S(16), gap = S(12);
    for (int i = 0; i < 4; ++i)
        MoveWindow(g.btn[i], S(28) + i * S(120), S(29), S(112), S(34), TRUE);

    int logoX = w - m - S(12) - S(32);
    int cw = S(170), cx = logoX - S(14) - cw;
    MoveWindow(g.themeCombo, cx, S(30), cw, S(260), TRUE);
    RECT cr;
    GetWindowRect(g.themeCombo, &cr);
    int ch = cr.bottom - cr.top, cy = S(16) + (S(60) - ch) / 2;
    MoveWindow(g.themeCombo, cx, cy, cw, S(260), TRUE);
    MoveWindow(g.themeLabel, cx - S(8) - S(64), cy, S(64), ch, TRUE);

    // 頁籤視窗：清單放在頁籤下方的表格卡片內
    int ty = S(176);
    int tw = w - 2 * m, th = h - sh - gap - ty;
    if (th < S(90)) th = S(90);
    MoveWindow(g.tab, m, ty, tw, th, TRUE);

    RECT item = {};
    TabCtrl_GetItemRect(g.tab, 0, &item);
    int top = ty + item.bottom + S(8) + gap;
    for (int i = 0; i < kPages; ++i)
        MoveWindow(g.list[i], m + gap, top, std::max<int>(0, tw - 2 * gap), std::max<int>(0, ty + th - gap - top), TRUE);

    InvalidateRect(g.tab, nullptr, FALSE);
    InvalidateRect(g.status, nullptr, FALSE);
    InvalidateRect(g.themeCombo, nullptr, FALSE);
}

// ---------- 文字輸出 ----------
std::wstring BuildText(int t) {
    std::wstring s;
    for (int c = 0; c < kColCount[t]; ++c) {
        if (c) s += L'\t';
        s += kCols[t][c];
    }
    s += L"\r\n";
    for (const Row& r : g.rows[t]) {
        for (int c = 0; c < kColCount[t]; ++c) {
            if (c) s += L'\t';
            s += r[c];
        }
        s += L"\r\n";
    }
    return s;
}

void CopyCurrent(HWND owner) {
    std::wstring s = BuildText(TabCtrl_GetCurSel(g.tab));
    size_t bytes = (s.size() + 1) * sizeof(wchar_t);
    HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!m) return;
    void* p = GlobalLock(m);
    if (!p) { GlobalFree(m); return; }
    memcpy(p, s.c_str(), bytes);
    GlobalUnlock(m);
    bool ok = false;
    if (OpenClipboard(owner)) {
        EmptyClipboard();
        ok = SetClipboardData(CF_UNICODETEXT, m) != nullptr;
        CloseClipboard();
    }
    if (!ok) GlobalFree(m);  // 成功時記憶體歸剪貼簿所有
    MessageBoxW(owner, ok ? L"已複製目前分頁內容到剪貼簿。" : L"複製失敗。", L"複製全部",
                ok ? MB_OK | MB_ICONINFORMATION : MB_OK | MB_ICONERROR);
}

void ExportText(HWND owner) {
    wchar_t file[MAX_PATH] = L"硬碟資訊.txt";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"文字檔 (*.txt)\0*.txt\0\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"txt";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&ofn)) return;

    std::wstring w = std::wstring(L"[") + kTabTitle[0] + L"]\r\n" + BuildText(0);
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string u8("\xEF\xBB\xBF");
    size_t bom = u8.size();
    u8.resize(bom + n);
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &u8[bom], n, nullptr, nullptr);

    bool ok = false;
    {
        Handle f(CreateFileW(file, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
        DWORD wr = 0;
        ok = f.ok() && WriteFile(f, u8.data(), (DWORD)u8.size(), &wr, nullptr) && wr == u8.size();
    }
    MessageBoxW(owner, ok ? L"匯出完成。" : L"匯出失敗。", L"匯出文字檔",
                ok ? MB_OK | MB_ICONINFORMATION : MB_OK | MB_ICONERROR);
}

// ---------- 匯出 PNG (免外部函式庫：未壓縮 deflate) ----------
void Be32(std::vector<BYTE>& v, DWORD x) {
    for (int i = 3; i >= 0; --i) v.push_back((BYTE)(x >> (i * 8)));
}

DWORD Crc32(const BYTE* p, size_t n) {
    static DWORD tbl[256];
    static bool init = false;
    if (!init) {
        for (DWORD i = 0; i < 256; ++i) {
            DWORD c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            tbl[i] = c;
        }
        init = true;
    }
    DWORD c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = tbl[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

void Chunk(std::vector<BYTE>& out, const char* type, const std::vector<BYTE>& data) {
    Be32(out, (DWORD)data.size());
    size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    Be32(out, Crc32(out.data() + start, out.size() - start));
}

// px: 32bpp BGRA，由上而下
std::vector<BYTE> EncodePng(const BYTE* px, int w, int h) {
    std::vector<BYTE> raw;
    raw.reserve((size_t)h * (1 + 3 * (size_t)w));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        const BYTE* row = px + (size_t)y * w * 4;
        for (int x = 0; x < w; ++x) {
            raw.push_back(row[x * 4 + 2]);
            raw.push_back(row[x * 4 + 1]);
            raw.push_back(row[x * 4]);
        }
    }
    std::vector<BYTE> z = { 0x78, 0x01 };
    size_t pos = 0;
    for (;;) {
        size_t n = std::min<size_t>(65535, raw.size() - pos);
        bool last = pos + n >= raw.size();
        z.push_back(last ? 1 : 0);
        z.push_back((BYTE)(n & 0xFF));
        z.push_back((BYTE)(n >> 8));
        z.push_back((BYTE)(~n & 0xFF));
        z.push_back((BYTE)((~n >> 8) & 0xFF));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
        pos += n;
        if (last) break;
    }
    DWORD a = 1, b = 0;
    for (BYTE c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    Be32(z, (b << 16) | a);

    std::vector<BYTE> png = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    std::vector<BYTE> ihdr;
    Be32(ihdr, w);
    Be32(ihdr, h);
    for (BYTE v : { 8, 2, 0, 0, 0 }) ihdr.push_back(v);
    Chunk(png, "IHDR", ihdr);
    Chunk(png, "IDAT", z);
    Chunk(png, "IEND", {});
    return png;
}

void ExportImage(HWND owner) {
    static const wchar_t* const kInfoLabel[5] = { L"電腦名稱", L"電腦型號", L"CPU", L"記憶體", L"匯出時間" };
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t stamp[40];
    swprintf_s(stamp, L"%04d-%02d-%02d %02d:%02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    const std::wstring info[5] = { g.pcname, g.model, g.cpu, g.mem, stamp };
    wchar_t file[MAX_PATH] = L"硬碟資訊.png";
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"PNG 圖片 (*.png)\0*.png\0\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"png";
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&ofn)) return;

    const int n = kColCount[0], pad = S(10), rh = S(26);
    const std::vector<Row>& rows = g.rows[0];
    HDC dc = CreateCompatibleDC(nullptr);
    // 匯出圖片固定用 13px 字型，不受畫面字型影響
    HFONT font = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft JhengHei UI");
    HFONT fontBold = CreateFontW(-S(13), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft JhengHei UI");

    // 欄寬依內容量測
    std::vector<int> cw(n, 0);
    for (int pass = 0; pass < 2; ++pass) {
        HGDIOBJ of = SelectObject(dc, pass == 0 ? fontBold : font);
        for (int c = 0; c < n; ++c) {
            auto measure = [&](const std::wstring& t) {
                SIZE sz = {};
                GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
                cw[c] = std::max<int>(cw[c], sz.cx + 2 * pad);
            };
            if (pass == 0) measure(kCols[0][c]);
            else for (const Row& r : rows) measure(r[c]);
        }
        SelectObject(dc, of);
    }
    // 頂部資訊區：標籤 + 冒號 + 值
    SIZE lw = {}, colon = {};
    HGDIOBJ of0 = SelectObject(dc, font);
    GetTextExtentPoint32W(dc, L"電腦型號", 4, &lw);
    GetTextExtentPoint32W(dc, L"：", 1, &colon);
    int infoW = 0;
    for (const std::wstring& v : info) {
        SIZE vs = {};
        GetTextExtentPoint32W(dc, v.c_str(), (int)v.size(), &vs);
        infoW = std::max<int>(infoW, lw.cx + colon.cx + vs.cx + 2 * pad);
    }
    SelectObject(dc, of0);
    int W = 0;
    for (int x : cw) W += x;
    if (infoW > W) { cw[n - 1] += infoW - W; W = infoW; }  // 資訊較寬時，最後一欄補寬
    const int hh = 5 * rh + pad;  // 資訊區高度
    int H = hh + rh * ((int)rows.size() + 1);

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (bmp && bits) {
        HGDIOBJ ob = SelectObject(dc, bmp);
        SetBkMode(dc, TRANSPARENT);

        RECT head = { 0, 0, W, hh };
        HBRUSH hb = CreateSolidBrush(C_BG);
        FillRect(dc, &head, hb);
        DeleteObject(hb);
        HGDIOBJ ofi = SelectObject(dc, font);
        SetTextColor(dc, C_ROW_TEXT);
        for (int i = 0; i < 5; ++i) {
            int y = pad / 2 + i * rh;
            RECT lr = { pad, y, pad + lw.cx, y + rh }, cr = { pad + lw.cx, y, pad + lw.cx + colon.cx, y + rh };
            RECT vr = { pad + lw.cx + colon.cx, y, W - pad, y + rh };
            DrawTextW(dc, kInfoLabel[i], -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            DrawTextW(dc, L"：", -1, &cr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            DrawTextW(dc, info[i].c_str(), -1, &vr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        }
        SelectObject(dc, ofi);

        for (int r = -1; r < (int)rows.size(); ++r) {
            int y = hh + (r + 1) * rh, x = 0;
            RECT line = { 0, y, W, y + rh };
            COLORREF bg = r < 0 ? kExportHead : (r & 1) ? C_ROW_ODD : C_ROW_EVEN;
            HBRUSH br = CreateSolidBrush(bg);
            FillRect(dc, &line, br);
            DeleteObject(br);
            HGDIOBJ of = SelectObject(dc, r < 0 ? fontBold : font);
            SetTextColor(dc, r < 0 ? C_WHITE : C_ROW_TEXT);
            for (int c = 0; c < n; ++c) {
                RECT cell = { x + pad, y, x + cw[c] - pad, y + rh };
                const std::wstring t = r < 0 ? std::wstring(kCols[0][c]) : rows[r][c];
                DrawTextW(dc, t.c_str(), -1, &cell, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                x += cw[c];
            }
            SelectObject(dc, of);
        }
        // 格線
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(0xCB, 0xD5, 0xE1));
        HGDIOBJ op = SelectObject(dc, pen);
        for (int r = 0; r <= (int)rows.size() + 1; ++r) {
            int y = std::min(hh + r * rh, H - 1);
            MoveToEx(dc, 0, y, nullptr);
            LineTo(dc, W, y);
        }
        for (int c = 0, x = 0; c <= n; ++c) {
            int xx = std::min(x, W - 1);
            MoveToEx(dc, xx, hh, nullptr);
            LineTo(dc, xx, H);
            if (c < n) x += cw[c];
        }
        SelectObject(dc, op);
        DeleteObject(pen);
        GdiFlush();

        std::vector<BYTE> png = EncodePng(static_cast<const BYTE*>(bits), W, H);
        Handle f(CreateFileW(file, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
        DWORD wr = 0;
        ok = f.ok() && WriteFile(f, png.data(), (DWORD)png.size(), &wr, nullptr) && wr == png.size();
        SelectObject(dc, ob);
    }
    if (bmp) DeleteObject(bmp);
    DeleteDC(dc);
    DeleteObject(font);
    DeleteObject(fontBold);
    MessageBoxW(owner, ok ? L"匯出完成。" : L"匯出失敗。", L"匯出圖片檔",
                ok ? MB_OK | MB_ICONINFORMATION : MB_OK | MB_ICONERROR);
}

// ---------- 顏色 ----------
COLORREF Shade(COLORREF c, double f) {
    return RGB((BYTE)(GetRValue(c) * f), (BYTE)(GetGValue(c) * f), (BYTE)(GetBValue(c) * f));
}

// 以不透明度 a (0~255) 將 over 疊在 under 上
COLORREF Blend(COLORREF under, COLORREF over, int a) {
    auto mix = [a](int u, int o) { return (BYTE)((u * (255 - a) + o * a + 127) / 255); };
    return RGB(mix(GetRValue(under), GetRValue(over)), mix(GetGValue(under), GetGValue(over)),
               mix(GetBValue(under), GetBValue(over)));
}

const Theme& T() { return kThemes[g.theme]; }
COLORREF CLine()     { return Blend(T().card, T().border, T().borderA); }          // 邊框線
COLORREF CAltRow()   { return Blend(T().card, T().bg, 140); }                      // 交錯列
COLORREF CRowHover() { return Blend(T().card, T().accent, T().dark ? 36 : 20); }   // 滑鼠所在列
COLORREF CRowSel()   { return Blend(T().card, T().accent, T().dark ? 71 : 46); }   // 選取列
COLORREF CDisabled() { return Blend(T().card, T().sub, 140); }                     // 停用文字

// ---------- 繪圖工具 ----------
// 雙緩衝：建構時建立記憶體 DC，解構時一次貼回目標
struct BufDC {
    HDC target, dc;
    HBITMAP bmp;
    HGDIOBJ old;
    RECT r;
    BufDC(HDC t, const RECT& rc) : target(t), r(rc) {
        dc = CreateCompatibleDC(t);
        bmp = CreateCompatibleBitmap(t, std::max<int>(1, r.right - r.left), std::max<int>(1, r.bottom - r.top));
        old = SelectObject(dc, bmp);
        SetViewportOrgEx(dc, -r.left, -r.top, nullptr);
        SetBkMode(dc, TRANSPARENT);
    }
    ~BufDC() {
        SetViewportOrgEx(dc, 0, 0, nullptr);
        BitBlt(target, r.left, r.top, r.right - r.left, r.bottom - r.top, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
        DeleteObject(bmp);
        DeleteDC(dc);
    }
    BufDC(const BufDC&) = delete;
    BufDC& operator=(const BufDC&) = delete;
};

void Fill(HDC dc, const RECT& r, COLORREF c) {
    SetDCBrushColor(dc, c);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}

Gdiplus::Color GpColor(COLORREF c) { return Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c)); }

// 反鋸齒圓角矩形 (填色 + 1px 邊框)
void RoundBox(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border) {
    Gdiplus::Graphics gr(dc);
    gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gr.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    Gdiplus::REAL x = r.left + 0.5f, y = r.top + 0.5f;
    Gdiplus::REAL w = r.right - r.left - 1.0f, h = r.bottom - r.top - 1.0f;
    if (w <= 0 || h <= 0) return;
    Gdiplus::REAL d = std::min<Gdiplus::REAL>(2.0f * radius, std::min<Gdiplus::REAL>(w, h));
    Gdiplus::GraphicsPath p;
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
    Gdiplus::SolidBrush br(GpColor(fill));
    gr.FillPath(&br, &p);
    Gdiplus::Pen pen(GpColor(border), 1.0f);
    gr.DrawPath(&pen, &p);
}

// 單行文字
void Text(HDC dc, const wchar_t* s, RECT r, HFONT font, COLORREF c, UINT flags) {
    HGDIOBJ of = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    DrawTextW(dc, s, -1, &r, DT_SINGLELINE | DT_NOPREFIX | flags);
    SelectObject(dc, of);
}

// 混排文字：ASCII 段落用等寬字型，其他用介面字型；共用基線，過寬時加省略號
void DrawMixed(HDC dc, const std::wstring& s, RECT r, HFONT uiFont, HFONT monoFont, COLORREF color, bool alignRight = false) {
    int avail = r.right - r.left;
    if (avail <= 0 || s.empty()) return;
    HGDIOBJ of = SelectObject(dc, uiFont);
    TEXTMETRICW tu = {}, tm = {};
    GetTextMetricsW(dc, &tu);
    SelectObject(dc, monoFont);
    GetTextMetricsW(dc, &tm);
    int asc = std::max<int>(tu.tmAscent, tm.tmAscent);
    int base = r.top + (r.bottom - r.top - tu.tmHeight) / 2 + tu.tmAscent;

    // 逐段處理；draw = false 時只量寬度
    auto run = [&](const std::wstring& t, bool draw) {
        int x = r.left;
        for (size_t i = 0; i < t.size();) {
            bool ascii = t[i] < 128;
            size_t j = i + 1;
            while (j < t.size() && (t[j] < 128) == ascii) ++j;
            SelectObject(dc, ascii ? monoFont : uiFont);
            SIZE sz = {};
            GetTextExtentPoint32W(dc, t.c_str() + i, (int)(j - i), &sz);
            if (draw) {
                int a = ascii ? tm.tmAscent : tu.tmAscent;
                RECT c = { x, base - a, x + sz.cx, base - a + sz.cy };
                DrawTextW(dc, t.c_str() + i, (int)(j - i), &c, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_NOCLIP);
            }
            x += sz.cx;
            i = j;
        }
        return x - r.left;
    };

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    std::wstring t = s;
    if (run(t, false) > avail) {
        size_t n = s.size();
        do {
            --n;
            if (n && IS_HIGH_SURROGATE(s[n - 1])) --n;
            t = s.substr(0, n) + L"…";
        } while (n && run(t, false) > avail);
    }
    if (alignRight) r.left = std::max<LONG>(r.left, r.right - run(t, false));
    run(t, true);
    SelectObject(dc, of);
}

// ---------- 字型與圖示 ----------
HFONT MakeFont(int px, bool bold, const wchar_t* face) {
    return CreateFontW(-S(px), 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

Fonts MakeFonts() {
    const wchar_t* const ui = L"Microsoft JhengHei UI";
    const wchar_t* const mono = L"Consolas";
    Fonts f;
    f.ui = MakeFont(14, false, ui);
    f.bold = MakeFont(14, true, ui);
    f.title = MakeFont(16, true, ui);
    f.mono = MakeFont(14, false, mono);
    f.monoBold = MakeFont(14, true, mono);
    f.monoTitle = MakeFont(16, true, mono);
    return f;
}

void FreeFonts(Fonts& f) {
    for (HFONT h : { f.ui, f.bold, f.title, f.mono, f.monoBold, f.monoTitle })
        if (h) DeleteObject(h);
    f = Fonts();
}

void LoadLogo() {
    if (g.logo) DestroyIcon(g.logo);
    g.logo = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, S(32), S(32), LR_DEFAULTCOLOR);
}

// ---------- 主視窗背景、卡片、電腦資訊 ----------
void PaintMain(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC pdc = BeginPaint(hwnd, &ps);
    RECT rc;
    GetClientRect(hwnd, &rc);
    {
        BufDC buf(pdc, rc);
        HDC dc = buf.dc;
        const Theme& t = T();
        Fill(dc, rc, t.bg);
        RECT bar = { S(16), S(16), rc.right - S(16), S(76) };
        RECT info = { S(16), S(88), rc.right - S(16), S(164) };
        RoundBox(dc, bar, S(12), t.card, CLine());
        RoundBox(dc, info, S(12), t.card, CLine());
        if (g.logo) {
            // 深色主題墊淺色底，否則 logo 的深色框會融入卡片
            if (t.dark) {
                RECT chip = { bar.right - S(48), S(26), bar.right - S(8), S(66) };
                RoundBox(dc, chip, S(8), t.text, t.text);
            }
            DrawIconEx(dc, bar.right - S(12) - S(32), S(30), g.logo, S(32), S(32), 0, nullptr, DI_NORMAL);
        }

        // 兩欄兩列；同一欄的冒號對齊，視窗拉寬時顯示更多文字
        const wchar_t* const label[2][2] = { { L"電腦名稱", L"電腦型號" }, { L"CPU", L"記憶體" } };
        const std::wstring* const val[2][2] = { { &g.pcname, &g.model }, { &g.cpu, &g.mem } };
        int left = info.left + S(16), colW = (info.right - info.left - S(32) - S(16)) / 2;
        for (int c = 0; c < 2; ++c) {
            int x = left + c * (colW + S(16)), end = x + colW;
            HGDIOBJ of = SelectObject(dc, g.f.ui);
            SIZE a = {}, b = {}, colon = {};
            GetTextExtentPoint32W(dc, label[c][0], (int)wcslen(label[c][0]), &a);
            GetTextExtentPoint32W(dc, label[c][1], (int)wcslen(label[c][1]), &b);
            GetTextExtentPoint32W(dc, L"：", 1, &colon);
            SelectObject(dc, of);
            int lw = std::max<int>(a.cx, b.cx);
            for (int i = 0; i < 2; ++i) {
                int y = info.top + S(12) + i * S(26);
                RECT lr = { x, y, x + lw, y + S(26) }, cr = { x + lw, y, x + lw + colon.cx, y + S(26) };
                RECT vr = { x + lw + colon.cx, y, end, y + S(26) };
                Text(dc, label[c][i], lr, g.f.ui, t.sub, DT_LEFT | DT_VCENTER);
                Text(dc, L"：", cr, g.f.ui, t.sub, DT_LEFT | DT_VCENTER);
                if (vr.right <= vr.left) continue;
                if (c == 1 && i == 1)  // 記憶體為數值，用等寬字型
                    DrawMixed(dc, *val[c][i], vr, g.f.title, g.f.monoTitle, t.text);
                else
                    Text(dc, val[c][i]->c_str(), vr, g.f.title, t.text, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
            }
        }
    }
    EndPaint(hwnd, &ps);
}

// ---------- 按鈕 ----------
void DrawBtn(const DRAWITEMSTRUCT* d) {
    const Theme& t = T();
    RECT r = d->rcItem;
    BufDC buf(d->hDC, r);
    HDC dc = buf.dc;
    Fill(dc, r, t.card);  // 圓角外側

    bool pressed = (d->itemState & ODS_SELECTED) != 0;
    bool hot = g.hot == d->hwndItem;
    bool disabled = (d->itemState & ODS_DISABLED) != 0;
    COLORREF fill, border, text;
    if (d->CtlID == ID_BTN_REFRESH) {  // 主要按鈕：強調色實心
        fill = t.accent;
        if (pressed)  fill = Shade(t.accent, 0.78);
        else if (hot) fill = t.dark ? Blend(t.accent, RGB(255, 255, 255), 30) : Shade(t.accent, 0.90);
        border = fill;
        text = t.onAccent;
    } else {                           // 其他按鈕：淡色底
        COLORREF c = d->CtlID == ID_BTN_COPY ? t.ok : d->CtlID == ID_BTN_EXPORT ? t.warn : t.extra;
        int a = pressed ? (t.dark ? 112 : 92) : hot ? (t.dark ? 82 : 61) : (t.dark ? 56 : 36);
        fill = Blend(t.card, c, a);
        border = Blend(t.card, c, 150);
        text = t.text;
    }
    if (disabled) {
        fill = t.bg;
        border = CLine();
        text = CDisabled();
    }
    RoundBox(dc, r, S(8), fill, border);

    wchar_t txt[64];
    GetWindowTextW(d->hwndItem, txt, 64);
    Text(dc, txt, r, g.f.bold, text, DT_CENTER | DT_VCENTER);

    if ((d->itemState & ODS_FOCUS) && !(d->itemState & ODS_NOFOCUSRECT)) {
        RECT f = r;
        InflateRect(&f, -S(3), -S(3));
        RoundBox(dc, f, S(6), fill, text);
        Text(dc, txt, r, g.f.bold, text, DT_CENTER | DT_VCENTER);
    }
}

// 追蹤滑鼠進出 (按鈕、下拉選單、頁籤共用)
void TrackHot(HWND h, UINT msg) {
    if (msg == WM_MOUSEMOVE && g.hot != h) {
        g.hot = h;
        TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, h, 0 };
        TrackMouseEvent(&tme);
        InvalidateRect(h, nullptr, FALSE);
    } else if (msg == WM_MOUSELEAVE && g.hot == h) {
        g.hot = nullptr;
        InvalidateRect(h, nullptr, FALSE);
    }
}

LRESULT CALLBACK BtnProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    TrackHot(h, msg);
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, BtnProc, id);
    return DefSubclassProc(h, msg, wp, lp);
}

// ---------- 佈景主題下拉選單 ----------
void PaintCombo(HWND h) {
    PAINTSTRUCT ps;
    HDC pdc = BeginPaint(h, &ps);
    RECT r;
    GetClientRect(h, &r);
    {
        BufDC buf(pdc, r);
        HDC dc = buf.dc;
        const Theme& t = T();
        Fill(dc, r, t.card);
        bool disabled = !IsWindowEnabled(h);
        bool open = SendMessageW(h, CB_GETDROPPEDSTATE, 0, 0) != 0;
        bool focus = GetFocus() == h;
        COLORREF fill = t.card, border = CLine(), text = t.text;
        if (open)             fill = Blend(t.card, t.text, 24);
        else if (g.hot == h)  fill = Blend(t.card, t.text, 12);
        if (open || focus)    border = t.accent;
        if (disabled) { fill = t.bg; border = CLine(); text = CDisabled(); }
        RoundBox(dc, r, S(8), fill, border);

        int sel = (int)SendMessageW(h, CB_GETCURSEL, 0, 0);
        if (sel >= 0 && sel < kThemeCount) {
            RECT tr = { r.left + S(10), r.top, r.right - S(28), r.bottom };
            Text(dc, kThemes[sel].name, tr, g.f.ui, text, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        }
        // 下拉箭頭
        Gdiplus::Graphics gr(dc);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::Pen pen(GpColor(disabled ? text : t.sub), (Gdiplus::REAL)S(2));
        int cx = r.right - S(16), cy = (r.top + r.bottom) / 2;
        Gdiplus::Point pt[3] = { { cx - S(4), cy - S(2) }, { cx, cy + S(2) }, { cx + S(4), cy - S(2) } };
        gr.DrawLines(&pen, pt, 3);
    }
    EndPaint(h, &ps);
}

LRESULT CALLBACK ComboProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    TrackHot(h, msg);
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:      PaintCombo(h); return 0;
    case WM_NCDESTROY:  RemoveWindowSubclass(h, ComboProc, id); break;
    }
    LRESULT res = DefSubclassProc(h, msg, wp, lp);
    switch (msg) {  // 系統可能直接繪製，預設處理後重畫
    case WM_MOUSEMOVE: case WM_MOUSELEAVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP:
    case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE: case CB_SETCURSEL: case CB_SHOWDROPDOWN:
        InvalidateRect(h, nullptr, FALSE);
        break;
    }
    return res;
}

// 下拉清單：1px 主題色外框
LRESULT CALLBACK DropProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(h, DropProc, id);
    LRESULT res = DefSubclassProc(h, msg, wp, lp);
    if (msg == WM_NCPAINT) {
        HDC dc = GetWindowDC(h);
        RECT r;
        GetWindowRect(h, &r);
        OffsetRect(&r, -r.left, -r.top);
        SetDCBrushColor(dc, CLine());
        FrameRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
        ReleaseDC(h, dc);
    }
    return res;
}

void DrawThemeItem(const DRAWITEMSTRUCT* d) {
    if (d->itemState & ODS_COMBOBOXEDIT) {  // 收合狀態由 PaintCombo 繪製
        InvalidateRect(d->hwndItem, nullptr, FALSE);
        return;
    }
    if ((int)d->itemID < 0 || (int)d->itemID >= kThemeCount) return;
    RECT r = d->rcItem;
    BufDC buf(d->hDC, r);
    Fill(buf.dc, r, (d->itemState & ODS_SELECTED) ? CRowSel() : T().card);
    RECT tr = { r.left + S(10), r.top, r.right - S(8), r.bottom };
    Text(buf.dc, kThemes[d->itemID].name, tr, g.f.ui, (d->itemState & ODS_DISABLED) ? CDisabled() : T().text,
         DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
}

// ---------- 頁籤與表格卡片 ----------
void PaintTab(HWND h) {
    PAINTSTRUCT ps;
    HDC pdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    {
        BufDC buf(pdc, rc);
        HDC dc = buf.dc;
        const Theme& t = T();
        Fill(dc, rc, t.bg);
        RECT first = {};
        TabCtrl_GetItemRect(h, 0, &first);
        RECT card = { 0, first.bottom + S(8), rc.right, rc.bottom };
        RoundBox(dc, card, S(12), t.card, CLine());
        for (int i = 0; i < kPages; ++i) {
            RECT r = {};
            TabCtrl_GetItemRect(h, i, &r);
            bool sel = TabCtrl_GetCurSel(h) == i;
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(h, &pt);
            bool hot = g.hot == h && PtInRect(&r, pt);
            COLORREF fill = sel ? Blend(t.bg, t.accent, t.dark ? 56 : 36) : hot ? Blend(t.bg, t.text, 16) : t.bg;
            RoundBox(dc, r, S(8), fill, fill);
            if (sel) {
                RECT u = { r.left + S(8), r.bottom - S(3), r.right - S(8), r.bottom };
                Fill(dc, u, t.accent);
            }
            Text(dc, kTabTitle[i], r, g.f.title, sel ? t.text : t.sub, DT_CENTER | DT_VCENTER);
        }
    }
    EndPaint(h, &ps);
}

LRESULT CALLBACK TabProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    TrackHot(h, msg);
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:      PaintTab(h); return 0;
    case WM_NCDESTROY:  RemoveWindowSubclass(h, TabProc, id); break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

// ---------- 表頭 ----------
void PaintHeader(HWND h) {
    PAINTSTRUCT ps;
    HDC pdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    {
        BufDC buf(pdc, rc);
        HDC dc = buf.dc;
        const Theme& t = T();
        Fill(dc, rc, t.bg);
        int n = Header_GetItemCount(h);
        for (int i = 0; i < n && i < kColCount[0]; ++i) {
            RECT r = {};
            Header_GetItemRect(h, i, &r);
            RECT tr = { r.left + S(12), r.top, r.right - S(12), r.bottom };
            if (tr.right > tr.left)
                Text(dc, kCols[0][i], tr, g.f.bold, t.sub, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
            RECT div = { r.right - 1, r.top + S(9), r.right, r.bottom - S(9) };
            Fill(dc, div, CLine());
        }
        RECT bottom = { rc.left, rc.bottom - 1, rc.right, rc.bottom };
        Fill(dc, bottom, CLine());
    }
    EndPaint(h, &ps);
}

LRESULT CALLBACK HeaderProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:      PaintHeader(h); return 0;
    case HDM_LAYOUT: {
        LRESULT res = DefSubclassProc(h, msg, wp, lp);
        auto* l = reinterpret_cast<HDLAYOUT*>(lp);
        l->pwpos->cy = S(36);
        l->prc->top = S(36);
        return res;
    }
    case WM_NCDESTROY:  RemoveWindowSubclass(h, HeaderProc, id); break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

// ---------- 清單 ----------
void SetHotRow(HWND h, int row) {
    if (row == g.hotRow) return;
    g.hotRow = row;
    InvalidateRect(h, nullptr, FALSE);
}

LRESULT CALLBACK ListProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    switch (msg) {
    case WM_MOUSEMOVE: {
        LVHITTESTINFO ht = {};
        ht.pt.x = (short)LOWORD(lp);
        ht.pt.y = (short)HIWORD(lp);
        ListView_SubItemHitTest(h, &ht);
        SetHotRow(h, ht.iItem);
        TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, h, 0 };
        TrackMouseEvent(&tme);
        break;
    }
    case WM_MOUSELEAVE: case WM_MOUSEWHEEL: case WM_VSCROLL:
        SetHotRow(h, -1);
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(h, ListProc, id);
        break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

// 整列自繪
void DrawRow(HWND list, HDC dc, int row) {
    if (row < 0 || row >= (int)g.rows[0].size()) return;
    const Theme& t = T();
    RECT r = {};
    ListView_GetItemRect(list, row, &r, LVIR_BOUNDS);
    bool sel = (ListView_GetItemState(list, row, LVIS_SELECTED) & LVIS_SELECTED) != 0;
    Fill(dc, r, sel ? CRowSel() : row == g.hotRow ? CRowHover() : (row & 1) ? CAltRow() : t.card);

    int x = r.left;
    for (int c = 0; c < kColCount[0]; ++c) {
        int w = ListView_GetColumnWidth(list, c);
        RECT cell = { x + S(12), r.top, x + w - S(12), r.bottom };
        x += w;
        if (cell.right <= cell.left) continue;
        const std::wstring& s = g.rows[0][row][c];
        if (c == 3)                DrawMixed(dc, s, cell, g.f.bold, g.f.monoBold, t.text);
        else if (c == 0 || c == 6) DrawMixed(dc, s, cell, g.f.ui, g.f.mono, t.text);
        else                       Text(dc, s.c_str(), cell, g.f.ui, t.text, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    }
    RECT line = { r.left, r.bottom - 1, r.right, r.bottom };
    Fill(dc, line, CLine());
    if (sel) {
        RECT bar = { r.left, r.top, r.left + S(3), r.bottom };
        Fill(dc, bar, t.accent);
    }
}

// 蓋掉最後一列下方系統畫的直欄分隔線
void ClearBelowRows(HWND list, HDC dc) {
    RECT rc;
    GetClientRect(list, &rc);
    RECT r = {};
    int n = ListView_GetItemCount(list);
    if (n > 0)
        ListView_GetItemRect(list, n - 1, &r, LVIR_BOUNDS);
    else
        GetWindowRect(ListView_GetHeader(list), &r), MapWindowPoints(nullptr, list, (POINT*)&r, 2);
    if (r.bottom < rc.bottom) {
        rc.top = std::max<LONG>(rc.top, r.bottom);
        Fill(dc, rc, T().card);
    }
}

// 以 1px 寬的影像清單撐出列高
void SetRowHeight(HWND list) {
    HIMAGELIST il = ImageList_Create(1, S(34), ILC_COLOR, 1, 1);
    HIMAGELIST old = ListView_SetImageList(list, il, LVSIL_SMALL);
    if (old) ImageList_Destroy(old);
}

// ---------- 狀態列 ----------
void PaintStatus(HWND h) {
    PAINTSTRUCT ps;
    HDC pdc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    {
        BufDC buf(pdc, rc);
        HDC dc = buf.dc;
        const Theme& t = T();
        Fill(dc, rc, t.bg);
        RECT top = { rc.left, rc.top, rc.right, rc.top + 1 };
        Fill(dc, top, CLine());
        int n = (int)SendMessageW(h, SB_GETPARTS, 0, 0);
        for (int i = 0; i < n; ++i) {
            int len = LOWORD(SendMessageW(h, SB_GETTEXTLENGTHW, i, 0));
            std::vector<wchar_t> s(len + 1, L'\0');
            SendMessageW(h, SB_GETTEXTW, i, (LPARAM)s.data());
            RECT r = {};
            SendMessageW(h, SB_GETRECT, i, (LPARAM)&r);
            r.left += S(14);
            bool last = i == n - 1;  // 最後一欄（最後更新）靠右，避開縮放握把
            r.right = last ? rc.right - S(14) : r.right - S(8);  // 最後一欄貼齊視窗右緣（不用系統保留的握把寬度）
            r.top = rc.top + 1;
            r.bottom = rc.bottom;
            DrawMixed(dc, s.data(), r, g.f.ui, g.f.mono, t.sub, last);
        }
        if (!IsZoomed(g.main)) {  // 右下角縮放握把
            for (int a = 0; a < 3; ++a)
                for (int b = 0; a + b < 3; ++b) {
                    int x = rc.right - S(5) - a * S(4), y = rc.bottom - S(5) - b * S(4);
                    RECT dot = { x, y, x + S(2), y + S(2) };
                    Fill(dc, dot, CDisabled());
                }
        }
    }
    EndPaint(h, &ps);
}

LRESULT CALLBACK StatusProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT:      PaintStatus(h); return 0;
    case WM_NCDESTROY:  RemoveWindowSubclass(h, StatusProc, id); break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

BOOL CALLBACK SetFontProc(HWND h, LPARAM lp) {
    SendMessageW(h, WM_SETFONT, (WPARAM)lp, TRUE);
    return TRUE;
}

// ---------- 電腦資訊 ----------
const wchar_t* const kBios = L"HARDWARE\\DESCRIPTION\\System\\BIOS";
std::wstring RegStr(const wchar_t* key, const wchar_t* name) {
    wchar_t buf[256] = {};
    DWORD cb = sizeof buf - sizeof(wchar_t);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ,
                     nullptr, buf, &cb) != ERROR_SUCCESS)
        return L"N/A";
    return Clean(buf);
}

void LoadPcInfo() {
    std::wstring mfr = RegStr(kBios, L"SystemManufacturer"), prod = RegStr(kBios, L"SystemProductName");
    g.cpu = RegStr(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
    if (mfr == L"N/A") g.model = prod;
    else if (prod == L"N/A") g.model = mfr;
    else g.model = mfr + L" " + prod;

    wchar_t nm[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD nl = MAX_COMPUTERNAME_LENGTH + 1;
    if (GetComputerNameW(nm, &nl)) g.pcname = Clean(nm);

    MEMORYSTATUSEX ms = { sizeof ms };
    if (GlobalMemoryStatusEx(&ms)) {
        wchar_t b[32];
        swprintf_s(b, L"%llu GB", (ms.ullTotalPhys + (1ULL << 29)) >> 30);
        g.mem = b;
    }
}

// ---------- 設定檔 (%APPDATA%\DiskInfo\settings.xml) ----------
template <class T_> struct Com {
    T_* p = nullptr;
    Com() = default;
    ~Com() { Reset(); }
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    void Reset() { if (p) p->Release(); p = nullptr; }
    T_* operator->() const { return p; }
};

std::wstring SettingsDir() {
    wchar_t base[MAX_PATH] = {};
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, base))) return L"";
    return std::wstring(base) + L"\\DiskInfo";
}

// 讀取失敗、內容錯誤或名稱不明時一律回傳 0 (預設主題)
int LoadTheme() {
    std::wstring dir = SettingsDir();
    if (dir.empty()) return 0;
    Com<IStream> file;
    Com<IXmlReader> rd;
    if (FAILED(SHCreateStreamOnFileEx((dir + L"\\settings.xml").c_str(), STGM_READ | STGM_SHARE_DENY_WRITE,
                                      FILE_ATTRIBUTE_NORMAL, FALSE, nullptr, &file.p))) return 0;
    if (FAILED(CreateXmlReader(__uuidof(IXmlReader), reinterpret_cast<void**>(&rd.p), nullptr))) return 0;
    if (FAILED(rd->SetInput(file.p))) return 0;

    std::wstring root, name;
    bool inTheme = false;
    XmlNodeType type;
    HRESULT hr;
    while ((hr = rd->Read(&type)) == S_OK) {
        const wchar_t* s = nullptr;
        UINT depth = 0;
        rd->GetDepth(&depth);
        if (type == XmlNodeType_Element) {
            if (FAILED(rd->GetLocalName(&s, nullptr))) return 0;
            if (depth == 0) root = s;
            inTheme = depth == 1 && root == L"Settings" && wcscmp(s, L"Theme") == 0 && !rd->IsEmptyElement();
        } else if (type == XmlNodeType_Text && inTheme) {
            if (FAILED(rd->GetValue(&s, nullptr))) return 0;
            name += s;
        } else if (type == XmlNodeType_EndElement) {
            inTheme = false;
        }
    }
    if (hr != S_FALSE) return 0;  // 文件不完整或格式錯誤
    for (int i = 0; i < kThemeCount; ++i)
        if (name == kThemes[i].name) return i;
    return 0;
}

bool WriteSettings(const std::wstring& path, const wchar_t* theme) {
    Com<IStream> file;
    Com<IXmlWriter> w;
    if (FAILED(SHCreateStreamOnFileEx(path.c_str(), STGM_CREATE | STGM_WRITE | STGM_SHARE_EXCLUSIVE,
                                      FILE_ATTRIBUTE_NORMAL, TRUE, nullptr, &file.p))) return false;
    if (FAILED(CreateXmlWriter(__uuidof(IXmlWriter), reinterpret_cast<void**>(&w.p), nullptr))) return false;
    return SUCCEEDED(w->SetOutput(file.p))
        && SUCCEEDED(w->SetProperty(XmlWriterProperty_ByteOrderMark, FALSE))
        && SUCCEEDED(w->SetProperty(XmlWriterProperty_Indent, TRUE))
        && SUCCEEDED(w->WriteStartDocument(XmlStandalone_Omit))
        && SUCCEEDED(w->WriteStartElement(nullptr, L"Settings", nullptr))
        && SUCCEEDED(w->WriteElementString(nullptr, L"Theme", nullptr, theme))
        && SUCCEEDED(w->WriteEndDocument())
        && SUCCEEDED(w->Flush());
}

// 先寫暫存檔再取代，避免留下寫到一半的設定檔
void SaveTheme(HWND owner) {
    std::wstring dir = SettingsDir();
    bool ok = false;
    if (!dir.empty()) {
        CreateDirectoryW(dir.c_str(), nullptr);
        std::wstring path = dir + L"\\settings.xml", tmp = path + L".tmp";
        ok = WriteSettings(tmp, kThemes[g.theme].name)
             && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
    }
    if (!ok && !g.saveWarned) {
        g.saveWarned = true;
        MessageBoxW(owner, L"無法儲存佈景主題設定，下次啟動會使用先前的主題。", L"佈景主題", MB_OK | MB_ICONWARNING);
    }
}

// ---------- 套用主題與 DPI ----------
void ApplyTheme(int index) {
    g.theme = index >= 0 && index < kThemeCount ? index : 0;
    const Theme& t = T();
    if (g.brCard) DeleteObject(g.brCard);
    g.brCard = CreateSolidBrush(t.card);

    // 標題列配色；舊版 Windows 不支援時忽略
    BOOL dark = t.dark;
    if (FAILED(DwmSetWindowAttribute(g.main, 20, &dark, sizeof dark)))
        DwmSetWindowAttribute(g.main, 19, &dark, sizeof dark);
    COLORREF caption = t.bg, text = t.text, border = CLine();
    DwmSetWindowAttribute(g.main, 35, &caption, sizeof caption);  // DWMWA_CAPTION_COLOR
    DwmSetWindowAttribute(g.main, 36, &text, sizeof text);        // DWMWA_TEXT_COLOR
    DwmSetWindowAttribute(g.main, 34, &border, sizeof border);    // DWMWA_BORDER_COLOR

    const wchar_t* scroll = t.dark ? L"DarkMode_Explorer" : L"Explorer";
    COMBOBOXINFO ci = { sizeof ci };
    if (GetComboBoxInfo(g.themeCombo, &ci)) SetWindowTheme(ci.hwndList, scroll, nullptr);
    for (int i = 0; i < kPages; ++i) {
        SetWindowTheme(g.list[i], scroll, nullptr);
        ListView_SetBkColor(g.list[i], t.card);
        ListView_SetTextBkColor(g.list[i], t.card);
        ListView_SetTextColor(g.list[i], t.text);
    }
    SetWindowPos(g.main, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    RedrawWindow(g.main, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

// 依目前 g.dpi 重建字型、圖示、各控制項尺寸並重排版面
void ApplyDpi() {
    Fonts old = g.f;
    g.f = MakeFonts();
    LoadLogo();
    EnumChildWindows(g.main, SetFontProc, (LPARAM)g.f.ui);
    FreeFonts(old);
    TabCtrl_SetItemSize(g.tab, S(160), S(34));
    SendMessageW(g.themeCombo, CB_SETITEMHEIGHT, (WPARAM)-1, S(26));
    SendMessageW(g.themeCombo, CB_SETITEMHEIGHT, 0, S(32));
    for (int i = 0; i < kPages; ++i) SetRowHeight(g.list[i]);
    SendMessageW(g.status, SB_SETMINHEIGHT, S(30), 0);
    Layout();
    RedrawWindow(g.main, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void ChangeDpi(int dpi) {
    if (dpi <= 0 || dpi == g.dpi) return;
    int oldDpi = g.dpi;
    g.dpi = dpi;
    for (int i = 0; i < kPages; ++i)
        for (int c = 0; c < kColCount[i]; ++c)
            ListView_SetColumnWidth(g.list[i], c, MulDiv(ListView_GetColumnWidth(g.list[i], c), dpi, oldDpi));
    ApplyDpi();
}

// ---------- 視窗程序 ----------
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g.main = hwnd;
        LoadPcInfo();
        g.f = MakeFonts();
        HINSTANCE hi = ((LPCREATESTRUCTW)lp)->hInstance;

        const wchar_t* btnText[4] = { L"重新整理", L"複製全部", L"匯出文字檔", L"匯出圖片檔" };
        const int btnId[4] = { ID_BTN_REFRESH, ID_BTN_COPY, ID_BTN_EXPORT, ID_BTN_IMAGE };
        for (int i = 0; i < 4; ++i) {
            g.btn[i] = CreateWindowExW(0, L"BUTTON", btnText[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                       0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)btnId[i], hi, nullptr);
            SetWindowSubclass(g.btn[i], BtnProc, 1, 0);
        }

        g.themeLabel = CreateWindowExW(0, L"STATIC", L"佈景主題", WS_CHILD | WS_VISIBLE | SS_RIGHT | SS_CENTERIMAGE,
                                       0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)ID_THEME_LABEL, hi, nullptr);
        g.themeCombo = CreateWindowExW(0, L"COMBOBOX", L"",
                                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL
                                           | CBS_DROPDOWNLIST | CBS_OWNERDRAWFIXED | CBS_HASSTRINGS,
                                       0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)ID_THEME, hi, nullptr);
        for (int i = 0; i < kThemeCount; ++i)
            SendMessageW(g.themeCombo, CB_ADDSTRING, 0, (LPARAM)kThemes[i].name);
        SetWindowSubclass(g.themeCombo, ComboProc, 1, 0);
        COMBOBOXINFO ci = { sizeof ci };
        if (GetComboBoxInfo(g.themeCombo, &ci)) SetWindowSubclass(ci.hwndList, DropProc, 1, 0);

        g.tab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | TCS_OWNERDRAWFIXED | TCS_FIXEDWIDTH,
                                0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)ID_TAB, hi, nullptr);
        for (int i = 0; i < kPages; ++i) {
            TCITEMW ti = {};
            ti.mask = TCIF_TEXT;
            ti.pszText = const_cast<LPWSTR>(kTabTitle[i]);
            TabCtrl_InsertItem(g.tab, i, &ti);
        }
        SetWindowSubclass(g.tab, TabProc, 1, 0);

        for (int i = 0; i < kPages; ++i) {
            g.list[i] = CreateWindowExW(0, WC_LISTVIEWW, L"",
                                        WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                        0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)(ID_LIST0 + i), hi, nullptr);
            ListView_SetExtendedListViewStyle(g.list[i], LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
            for (int c = 0; c < kColCount[i]; ++c) {
                LVCOLUMNW col = {};
                col.mask = LVCF_TEXT | LVCF_WIDTH;
                col.pszText = const_cast<LPWSTR>(kCols[i][c]);
                col.cx = S(kColWidth[i][c]);
                ListView_InsertColumn(g.list[i], c, &col);
            }
            SetWindowSubclass(g.list[i], ListProc, 1, 0);
            SetWindowSubclass(ListView_GetHeader(g.list[i]), HeaderProc, 1, 0);
        }

        g.status = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                   0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)ID_STATUS, hi, nullptr);
        SetWindowSubclass(g.status, StatusProc, 1, 0);

        TabCtrl_SetCurSel(g.tab, 0);
        SetWindowPos(g.tab, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);  // 清單要在頁籤之上
        ShowPage(0);
        int theme = LoadTheme();
        SendMessageW(g.themeCombo, CB_SETCURSEL, theme, 0);
        ApplyTheme(theme);  // 首次繪製前套用，避免淺色閃現
        ApplyDpi();
        Refresh();
        return 0;
    }
    case WM_SIZE:
        if (g.status && wp != SIZE_MINIMIZED) Layout();
        return 0;
    case WM_DPICHANGED: {
        ChangeDpi(HIWORD(wp));
        const RECT* r = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        PaintMain(hwnd);
        return 0;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORLISTBOX: {
        HDC dc = (HDC)wp;
        SetTextColor(dc, msg == WM_CTLCOLORSTATIC ? T().sub : T().text);
        SetBkColor(dc, T().card);
        return (LRESULT)g.brCard;
    }
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = { S(880), S(440) };
        return 0;
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED) {
            switch (LOWORD(wp)) {
            case ID_BTN_REFRESH: Refresh(); break;
            case ID_BTN_COPY:    CopyCurrent(hwnd); break;
            case ID_BTN_EXPORT:  ExportText(hwnd); break;
            case ID_BTN_IMAGE:   ExportImage(hwnd); break;
            }
        } else if (LOWORD(wp) == ID_THEME && HIWORD(wp) == CBN_SELCHANGE) {
            ApplyTheme((int)SendMessageW(g.themeCombo, CB_GETCURSEL, 0, 0));
            SaveTheme(hwnd);
        }
        return 0;
    case WM_MEASUREITEM: {
        auto* m = reinterpret_cast<MEASUREITEMSTRUCT*>(lp);
        if (m->CtlID == ID_THEME) { m->itemHeight = S(32); return TRUE; }
        break;
    }
    case WM_DRAWITEM: {
        auto* d = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if (d->CtlType == ODT_BUTTON)   { DrawBtn(d); return TRUE; }
        if (d->CtlType == ODT_COMBOBOX) { DrawThemeItem(d); return TRUE; }
        break;
    }
    case WM_NOTIFY: {
        auto* nh = reinterpret_cast<NMHDR*>(lp);
        if (nh->hwndFrom == g.tab && nh->code == TCN_SELCHANGE) {
            ShowPage(TabCtrl_GetCurSel(g.tab));
            InvalidateRect(g.tab, nullptr, TRUE);
            return 0;
        }
        if (nh->code == NM_CUSTOMDRAW && nh->hwndFrom == g.list[0]) {
            auto* cd = reinterpret_cast<NMLVCUSTOMDRAW*>(lp);
            switch (cd->nmcd.dwDrawStage) {
            case CDDS_PREPAINT:
                return CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
            case CDDS_POSTPAINT:
                ClearBelowRows(g.list[0], cd->nmcd.hdc);
                return CDRF_DODEFAULT;
            case CDDS_ITEMPREPAINT:
                DrawRow(g.list[0], cd->nmcd.hdc, (int)cd->nmcd.dwItemSpec);
                return CDRF_SKIPDEFAULT;
            }
            return CDRF_DODEFAULT;
        }
        break;
    }
    case WM_DESTROY:
        FreeFonts(g.f);
        if (g.brCard) DeleteObject(g.brCard);
        if (g.logo) DestroyIcon(g.logo);
        g.brCard = nullptr;
        g.logo = nullptr;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// Per-Monitor V2；舊版 Windows 退回系統 DPI 感知
void InitDpiAwareness() {
    typedef BOOL(WINAPI * SetCtx)(HANDLE);
    SetCtx set = reinterpret_cast<SetCtx>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"));
    if (!set || !set((HANDLE)-4)) SetProcessDPIAware();
}

int WindowDpi(HWND h) {
    typedef UINT(WINAPI * GetDpi)(HWND);
    GetDpi get = reinterpret_cast<GetDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    return get ? (int)get(h) : g.dpi;
}

// 預設視窗大小，不超過工作區
SIZE DefaultSize() {
    SIZE s = { S(1060), S(560) };
    RECT wa;
    if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) {
        s.cx = std::min<LONG>(s.cx, wa.right - wa.left);
        s.cy = std::min<LONG>(s.cy, wa.bottom - wa.top);
    }
    return s;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int show) {
    InitDpiAwareness();
    SetErrorMode(SEM_FAILCRITICALERRORS);

    // 只允許一個執行個體；重複啟動時提醒，並把原視窗叫到前面
    // 既有個體以系統管理員執行時，CreateMutexW 會回 ERROR_ACCESS_DENIED
    CreateMutexW(nullptr, FALSE, L"Local\\DiskInfo_SingleInstance");  // 控制代碼隨行程結束釋放
    DWORD mutexErr = GetLastError();
    if (mutexErr == ERROR_ALREADY_EXISTS || mutexErr == ERROR_ACCESS_DENIED) {
        MessageBoxW(nullptr, L"硬碟檢視工具已在執行中，不可重複執行。", L"硬碟檢視工具",
                    MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
        if (HWND old = FindWindowW(L"HdInfoWnd", nullptr)) {
            if (IsIconic(old)) ShowWindow(old, SW_RESTORE);
            SetForegroundWindow(old);
        }
        return 0;
    }

    HDC sdc = GetDC(nullptr);
    g.dpi = GetDeviceCaps(sdc, LOGPIXELSX);
    ReleaseDC(nullptr, sdc);

    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &gsi, nullptr) != Gdiplus::Ok) return 1;

    WNDCLASSEXW wc = { sizeof wc };
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED);
    wc.hIconSm = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    wc.hbrBackground = nullptr;  // 背景由 WM_PAINT 雙緩衝繪製
    wc.lpszClassName = L"HdInfoWnd";
    if (!RegisterClassExW(&wc)) { Gdiplus::GdiplusShutdown(token); return 1; }

    SIZE size = DefaultSize();
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"硬碟檢視工具",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, size.cx, size.cy, nullptr, nullptr, hi, nullptr);
    if (!hwnd) { Gdiplus::GdiplusShutdown(token); return 1; }
    int dpi = WindowDpi(hwnd);  // 視窗可能開在不同 DPI 的螢幕
    if (dpi != g.dpi) {
        ChangeDpi(dpi);
        size = DefaultSize();
        SetWindowPos(hwnd, nullptr, 0, 0, size.cx, size.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    Gdiplus::GdiplusShutdown(token);
    return (int)m.wParam;
}

/*
編譯 (x64 Native Tools Command Prompt for VS)：

rc /nologo app.rc
cl /nologo /EHsc /O2 /W3 /utf-8 DiskInfo.cpp app.res /Fe:DiskInfo.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comctl32.lib comdlg32.lib
*/
