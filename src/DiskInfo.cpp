// 本機硬碟與磁碟區檢測工具 - 單檔 Win32 GUI (MSVC, 免管理員權限)
// 編譯指令見檔案最後。原始碼為 UTF-8，需加 /utf-8。
#define UNICODE
#define _UNICODE
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <winioctl.h>
#include <commdlg.h>
#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

#pragma comment(lib, "advapi32.lib")
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

// ---------- 常數 ----------
enum { ID_TAB = 100, ID_LIST0, ID_LIST1, ID_STATUS, ID_BTN_REFRESH, ID_BTN_COPY, ID_BTN_EXPORT, ID_BTN_IMAGE };

const COLORREF C_BG        = RGB(0xF1, 0xF5, 0xF9);
const COLORREF C_ROW_ODD   = RGB(0xF8, 0xFA, 0xFC);
const COLORREF C_ROW_EVEN  = RGB(0xFF, 0xFF, 0xFF);
const COLORREF C_ROW_TEXT  = RGB(0x0F, 0x17, 0x2A);
const COLORREF C_WHITE     = RGB(0xFF, 0xFF, 0xFF);

struct TabColor { COLORREF selBg, selFg, norBg, norFg; };
const TabColor kTabColor[2] = {
    { RGB(0x1D, 0x4E, 0xD8), C_WHITE, RGB(0xDB, 0xEA, 0xFE), RGB(0x1E, 0x3A, 0x8A) },
    { RGB(0x0F, 0x76, 0x6E), C_WHITE, RGB(0xCC, 0xFB, 0xF1), RGB(0x06, 0x4E, 0x3B) },
};
const wchar_t* const kTabTitle[2] = { L"硬碟總覽", L"" };
const int kPages = 1;

const wchar_t* const kCols[2][7] = {
    { L"編號", L"硬碟類型", L"型號", L"容量", L"介面", L"分割區樣式", L"序號" },
    { L"磁碟機代號", L"磁碟區標籤", L"檔案系統", L"總容量", L"可用空間", L"使用率", nullptr },
};
const int kColCount[2] = { 7, 6 };
const int kColWidth[2][7] = { { 70, 160, 200, 80, 80, 100, 170 }, { 110, 170, 110, 120, 120, 100, 0 } };

typedef std::vector<std::wstring> Row;

// ---------- 全域狀態 ----------
struct App {
    HWND main = nullptr, tab = nullptr, list[2] = {}, status = nullptr, btn[4] = {};
    HFONT font = nullptr, fontBold = nullptr;
    HBRUSH bg = nullptr;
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

    int m = S(10), bh = S(32), bw = S(120), gap = S(10);
    for (int i = 0; i < 4; ++i)
        MoveWindow(g.btn[i], m + i * (bw + gap), S(18), bw, bh, TRUE);

    int ty = S(68);
    int tw = w - 2 * m, th = h - sh - ty - m;
    if (th < S(60)) th = S(60);
    MoveWindow(g.tab, m, ty, tw, th, TRUE);

    RECT page = { 0, 0, tw, th };
    TabCtrl_AdjustRect(g.tab, FALSE, &page);
    OffsetRect(&page, m, ty);
    for (int i = 0; i < kPages; ++i)
        MoveWindow(g.list[i], page.left, page.top, page.right - page.left, page.bottom - page.top, TRUE);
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

    // 欄寬依內容量測
    std::vector<int> cw(n, 0);
    for (int pass = 0; pass < 2; ++pass) {
        HGDIOBJ of = SelectObject(dc, pass == 0 ? g.fontBold : g.font);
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
    HGDIOBJ of0 = SelectObject(dc, g.font);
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
        HGDIOBJ ofi = SelectObject(dc, g.font);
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
            COLORREF bg = r < 0 ? kTabColor[0].selBg : (r & 1) ? C_ROW_ODD : C_ROW_EVEN;
            HBRUSH br = CreateSolidBrush(bg);
            FillRect(dc, &line, br);
            DeleteObject(br);
            HGDIOBJ of = SelectObject(dc, r < 0 ? g.fontBold : g.font);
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
    MessageBoxW(owner, ok ? L"匯出完成。" : L"匯出失敗。", L"匯出圖片檔",
                ok ? MB_OK | MB_ICONINFORMATION : MB_OK | MB_ICONERROR);
}

// ---------- 自繪 ----------
COLORREF Shade(COLORREF c, double f) {
    return RGB((BYTE)(GetRValue(c) * f), (BYTE)(GetGValue(c) * f), (BYTE)(GetBValue(c) * f));
}

void DrawTab(const DRAWITEMSTRUCT* d) {
    int i = (int)d->itemID;
    if (i < 0 || i >= kPages) return;
    bool sel = TabCtrl_GetCurSel(g.tab) == i;
    const TabColor& c = kTabColor[i];
    HBRUSH br = CreateSolidBrush(sel ? c.selBg : c.norBg);
    FillRect(d->hDC, &d->rcItem, br);
    DeleteObject(br);
    HGDIOBJ of = SelectObject(d->hDC, sel ? g.fontBold : g.font);
    SetBkMode(d->hDC, TRANSPARENT);
    SetTextColor(d->hDC, sel ? c.selFg : c.norFg);
    RECT r = d->rcItem;
    DrawTextW(d->hDC, kTabTitle[i], -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(d->hDC, of);
}

void DrawBtn(const DRAWITEMSTRUCT* d) {
    COLORREF base = RGB(0x25, 0x63, 0xEB);
    if (d->CtlID == ID_BTN_COPY)        base = RGB(0x05, 0x96, 0x69);
    else if (d->CtlID == ID_BTN_EXPORT) base = RGB(0xD9, 0x77, 0x06);
    else if (d->CtlID == ID_BTN_IMAGE)  base = RGB(0x7C, 0x3A, 0xED);
    bool pressed = (d->itemState & ODS_SELECTED) != 0;

    HDC dc = d->hDC;
    RECT r = d->rcItem;
    FillRect(dc, &r, g.bg);
    HBRUSH br = CreateSolidBrush(pressed ? Shade(base, 0.72) : base);
    HPEN pen = CreatePen(PS_SOLID, 1, Shade(base, 0.55));
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, S(10), S(10));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);

    wchar_t txt[64];
    GetWindowTextW(d->hwndItem, txt, 64);
    HGDIOBJ of = SelectObject(dc, g.fontBold);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, C_WHITE);
    RECT tr = r;
    if (pressed) OffsetRect(&tr, 1, 1);
    DrawTextW(dc, txt, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, of);

    if (d->itemState & ODS_FOCUS) {
        RECT f = r;
        InflateRect(&f, -S(4), -S(4));
        DrawFocusRect(dc, &f);
    }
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

// ---------- 視窗程序 ----------
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g.main = hwnd;
        LoadPcInfo();
        g.font = CreateFontW(-S(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft JhengHei UI");
        g.fontBold = CreateFontW(-S(13), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft JhengHei UI");
        HINSTANCE hi = ((LPCREATESTRUCTW)lp)->hInstance;

        const wchar_t* btnText[4] = { L"重新整理", L"複製全部", L"匯出文字檔", L"匯出圖片檔" };
        const int btnId[4] = { ID_BTN_REFRESH, ID_BTN_COPY, ID_BTN_EXPORT, ID_BTN_IMAGE };
        for (int i = 0; i < 4; ++i)
            g.btn[i] = CreateWindowExW(0, L"BUTTON", btnText[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                       0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)btnId[i], hi, nullptr);

        g.tab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | TCS_OWNERDRAWFIXED,
                                0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)ID_TAB, hi, nullptr);
        for (int i = 0; i < kPages; ++i) {
            TCITEMW ti = {};
            ti.mask = TCIF_TEXT;
            ti.pszText = const_cast<LPWSTR>(kTabTitle[i]);
            TabCtrl_InsertItem(g.tab, i, &ti);
        }
        TabCtrl_SetItemSize(g.tab, S(160), S(30));

        for (int i = 0; i < kPages; ++i) {
            g.list[i] = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                        WS_CHILD | WS_CLIPSIBLINGS | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                                        0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)(ID_LIST0 + i), hi, nullptr);
            ListView_SetExtendedListViewStyle(g.list[i], LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
            for (int c = 0; c < kColCount[i]; ++c) {
                LVCOLUMNW col = {};
                col.mask = LVCF_TEXT | LVCF_WIDTH;
                col.pszText = const_cast<LPWSTR>(kCols[i][c]);
                col.cx = S(kColWidth[i][c]);
                ListView_InsertColumn(g.list[i], c, &col);
            }
        }

        g.status = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP,
                                   0, 0, 0, 0, hwnd, (HMENU)(INT_PTR)ID_STATUS, hi, nullptr);

        TabCtrl_SetCurSel(g.tab, 0);
        SetWindowPos(g.tab, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);  // 清單要在頁籤之上
        EnumChildWindows(hwnd, SetFontProc, (LPARAM)g.font);
        ShowPage(0);
        Layout();
        Refresh();
        return 0;
    }
    case WM_SIZE:
        if (g.status && wp != SIZE_MINIMIZED) Layout();
        return 0;
    case WM_PAINT: {  // 右上角 logo
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        RECT rc;
        GetClientRect(hwnd, &rc);
        int sz = S(32);
        HICON ic = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, sz, sz, LR_SHARED);
        if (ic) DrawIconEx(dc, rc.right - S(10) - sz, S(18), ic, sz, sz, 0, nullptr, DI_NORMAL);
        HGDIOBJ of = SelectObject(dc, g.font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, C_ROW_TEXT);
        // 資訊區：左界在按鈕列右側，右界在 logo 左側；視窗拉寬時顯示更多文字
        int tx = S(10) + 4 * (S(120) + S(10)) + S(10), tr = rc.right - S(10) - sz - S(10), lh = S(16);
        if (tr > tx) {
            const wchar_t* label[4] = { L"電腦名稱", L"電腦型號", L"CPU", L"記憶體" };
            const std::wstring* val[4] = { &g.pcname, &g.model, &g.cpu, &g.mem };
            SIZE lw = {}, cw = {};
            GetTextExtentPoint32W(dc, L"電腦型號", 4, &lw);
            GetTextExtentPoint32W(dc, L"：", 1, &cw);
            for (int i = 0; i < 4; ++i) {
                int y = S(3) + i * lh;
                RECT lr = { tx, y, tx + lw.cx, y + lh }, cr = { tx + lw.cx, y, tx + lw.cx + cw.cx, y + lh };
                RECT vr = { tx + lw.cx + cw.cx, y, tr, y + lh };
                DrawTextW(dc, label[i], -1, &lr, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);  // 標籤左對齊
                DrawTextW(dc, L"：", -1, &cr, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);     // 冒號同一直欄
                if (vr.right > vr.left)
                    DrawTextW(dc, val[i]->c_str(), -1, &vr, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }
        }
        SelectObject(dc, of);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = { S(780), S(320) };
        return 0;
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED) {
            switch (LOWORD(wp)) {
            case ID_BTN_REFRESH: Refresh(); break;
            case ID_BTN_COPY:    CopyCurrent(hwnd); break;
            case ID_BTN_EXPORT:  ExportText(hwnd); break;
            case ID_BTN_IMAGE:   ExportImage(hwnd); break;
            }
        }
        return 0;
    case WM_DRAWITEM: {
        auto* d = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
        if (d->CtlType == ODT_TAB)         { DrawTab(d); return TRUE; }
        if (d->CtlType == ODT_BUTTON)      { DrawBtn(d); return TRUE; }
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
                return CDRF_NOTIFYITEMDRAW;
            case CDDS_ITEMPREPAINT:
                cd->clrText = C_ROW_TEXT;
                cd->clrTextBk = (cd->nmcd.dwItemSpec & 1) ? C_ROW_ODD : C_ROW_EVEN;
                return CDRF_NEWFONT;
            }
            return CDRF_DODEFAULT;
        }
        break;
    }
    case WM_DESTROY:
        if (g.font) DeleteObject(g.font);
        if (g.fontBold) DeleteObject(g.fontBold);
        g.font = g.fontBold = nullptr;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hi, HINSTANCE, PWSTR, int show) {
    SetProcessDPIAware();
    SetErrorMode(SEM_FAILCRITICALERRORS);
    HDC sdc = GetDC(nullptr);
    g.dpi = GetDeviceCaps(sdc, LOGPIXELSX);
    ReleaseDC(nullptr, sdc);

    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    g.bg = CreateSolidBrush(C_BG);
    WNDCLASSEXW wc = { sizeof wc };
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED);
    wc.hIconSm = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    wc.hbrBackground = g.bg;
    wc.lpszClassName = L"HdInfoWnd";
    if (!RegisterClassExW(&wc)) return 1;

    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"硬碟檢視工具",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, S(900), S(460), nullptr, nullptr, hi, nullptr);
    if (!hwnd) { DeleteObject(g.bg); return 1; }
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    DeleteObject(g.bg);
    return (int)m.wParam;
}

/*
編譯 (x64 Native Tools Command Prompt for VS)：

rc /nologo app.rc
cl /nologo /EHsc /O2 /W3 /utf-8 DiskInfo.cpp app.res /Fe:DiskInfo.exe /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib comctl32.lib comdlg32.lib
*/
