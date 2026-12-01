// Desktop Secretary gadget prototype.
// A single rounded, layered "group" window that references real files in
// %USERPROFILE%\Desktop. It never moves or copies files, and it deliberately
// does not use Known Folder redirection (no OneDrive support).
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <gdiplus.h>
#include <ole2.h>
#include <algorithm>
#include <string>
#include <vector>
#include <cwctype>
#include <cmath>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "ole32.lib")

using namespace Gdiplus;

static const wchar_t* kClass = L"DSGadgetPrototype";
static const int kShadow = 28;
static const int kCardW = 480;
static const int kCardH = 360;
static const int kRadius = 22;
static const int kHeaderH = 58;
static const int kCols = 4;
static const int kRows = 2;
static const int kMaxVisible = kCols * kRows;
static const int kIcon = 44;

static float gScale = 1.0f;
static int S(int value) { return (int)std::lroundf((float)value * gScale); }

struct Item {
    std::wstring path;
    std::wstring name;
    HICON icon = nullptr;
    bool folder = false;
    RECT hit{};
};

static bool InRoundRect(const RECT& r, int x, int y, int radius) {
    if (x < r.left || x >= r.right || y < r.top || y >= r.bottom) return false;
    int cx = (x < r.left + radius) ? r.left + radius : ((x >= r.right - radius) ? r.right - radius - 1 : x);
    int cy = (y < r.top + radius) ? r.top + radius : ((y >= r.bottom - radius) ? r.bottom - radius - 1 : y);
    int dx = x - cx, dy = y - cy;
    return dx * dx + dy * dy <= radius * radius;
}

static void AddRoundRect(GraphicsPath& path, const RectF& r, float radius) {
    float d = radius * 2.0f;
    path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc(r.GetRight() - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0.0f, 90.0f);
    path.AddArc(r.X, r.GetBottom() - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

class DropTarget;

class Gadget {
public:
    HWND hwnd = nullptr;
    std::vector<Item> items;
    int selected = -1;
    int hovered = -1;
    bool tracking = false;
    bool dragging = false;
    POINT dragCursor{};
    RECT dragWindow{};
    DropTarget* drop = nullptr;

    bool Create(HINSTANCE inst);
    void ApplyScale(float scale, bool persist);
    void LoadDesktop();
    void AddPaths(const std::vector<std::wstring>& paths);
    void Render();
    int HitItem(int x, int y) const;
    void OpenItem(int index);
    void CopyItemPath(int index);
    void RemoveItem(int index);
    void ShowMenu(POINT screen);
    static LRESULT CALLBACK Proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT Handle(UINT, WPARAM, LPARAM);
    void DestroyIcons();
};

class DropTarget : public IDropTarget {
public:
    explicit DropTarget(Gadget* owner) : owner_(owner) {}
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDropTarget) {
            *ppv = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref_); }
    STDMETHODIMP_(ULONG) Release() override {
        ULONG n = InterlockedDecrement(&ref_);
        if (n == 0) delete this;
        return n;
    }
    STDMETHODIMP DragEnter(IDataObject* data, DWORD, POINTL, DWORD* effect) override {
        *effect = HasFiles(data) ? DROPEFFECT_LINK : DROPEFFECT_NONE;
        return S_OK;
    }
    STDMETHODIMP DragOver(DWORD, POINTL, DWORD* effect) override {
        *effect = DROPEFFECT_LINK;
        return S_OK;
    }
    STDMETHODIMP DragLeave() override { return S_OK; }
    STDMETHODIMP Drop(IDataObject* data, DWORD, POINTL, DWORD* effect) override {
        *effect = DROPEFFECT_LINK;
        FORMATETC fmt = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        STGMEDIUM stg{};
        if (!data || FAILED(data->GetData(&fmt, &stg))) return S_OK;
        std::vector<std::wstring> paths;
        if (HDROP drop = static_cast<HDROP>(GlobalLock(stg.hGlobal))) {
            UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
            for (UINT i = 0; i < count; ++i) {
                UINT len = DragQueryFileW(drop, i, nullptr, 0);
                std::wstring value(len + 1, L'\0');
                DragQueryFileW(drop, i, value.data(), len + 1);
                value.resize(len);
                paths.push_back(value);
            }
            GlobalUnlock(stg.hGlobal);
        }
        ReleaseStgMedium(&stg);
        if (owner_) owner_->AddPaths(paths);
        return S_OK;
    }
private:
    static bool HasFiles(IDataObject* data) {
        if (!data) return false;
        FORMATETC fmt = {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        return data->QueryGetData(&fmt) == S_OK;
    }
    Gadget* owner_;
    LONG ref_ = 1;
};

static std::wstring ConfigPath() {
    wchar_t appdata[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L"";
    std::wstring dir = std::wstring(appdata) + L"\\DesktopGadgetPrototype";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\settings.ini";
}

static void LoadSettings() {
    wchar_t buf[32] = {};
    GetPrivateProfileStringW(L"ui", L"scale", L"1.0", buf, 32, ConfigPath().c_str());
    float value = (float)_wtof(buf);
    if (value >= 0.8f && value <= 1.5f) gScale = value;
}

static void SaveSettings() {
    wchar_t buf[32];
    swprintf_s(buf, L"%.2f", gScale);
    WritePrivateProfileStringW(L"ui", L"scale", buf, ConfigPath().c_str());
}

static std::wstring DesktopPath() {
    wchar_t profile[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L"";
    // Explicitly the physical Desktop folder. OneDrive Known Folder Move is
    // intentionally not followed.
    return std::wstring(profile) + L"\\Desktop";
}

static bool SamePath(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

void Gadget::DestroyIcons() {
    for (auto& item : items) {
        if (item.icon) { DestroyIcon(item.icon); item.icon = nullptr; }
    }
}

void Gadget::ApplyScale(float scale, bool persist) {
    gScale = std::clamp(scale, 0.8f, 1.5f);
    if (persist) SaveSettings();
    int W = S(kCardW + kShadow * 2);
    int H = S(kCardH + kShadow * 2);
    RECT wr{};
    GetWindowRect(hwnd, &wr);
    SetWindowPos(hwnd, nullptr, wr.left, wr.top, W, H, SWP_NOZORDER | SWP_NOACTIVATE);
    Render();
}

void Gadget::LoadDesktop() {
    DestroyIcons();
    items.clear();
    std::wstring dir = DesktopPath();
    if (dir.empty()) return;
    WIN32_FIND_DATAW fd{};
    HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        Item item;
        item.path = dir + L"\\" + fd.cFileName;
        item.name = fd.cFileName;
        item.folder = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        SHFILEINFOW sfi{};
        if (SHGetFileInfoW(item.path.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON)) {
            item.icon = sfi.hIcon;
        }
        items.push_back(std::move(item));
    } while (FindNextFileW(find, &fd));
    FindClose(find);
    std::vector<Item> folders;
    std::vector<Item> files;
    for (auto& item : items) (item.folder ? folders : files).push_back(std::move(item));
    auto byName = [](const Item& a, const Item& b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; };
    std::sort(folders.begin(), folders.end(), byName);
    std::sort(files.begin(), files.end(), byName);
    items.clear();
    size_t fi = 0, di = 0;
    while (items.size() < 8 && (fi < folders.size() || di < files.size())) {
        if (fi < folders.size() && items.size() < 8) items.push_back(std::move(folders[fi++]));
        if (di < files.size() && items.size() < 8) items.push_back(std::move(files[di++]));
    }
    for (; fi < folders.size(); ++fi) items.push_back(std::move(folders[fi]));
    for (; di < files.size(); ++di) items.push_back(std::move(files[di]));
}

void Gadget::AddPaths(const std::vector<std::wstring>& paths) {
    for (const auto& path : paths) {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        bool duplicate = false;
        for (const auto& item : items) {
            if (SamePath(item.path, path)) { duplicate = true; break; }
        }
        if (duplicate) continue;
        Item item;
        item.path = path;
        item.name = PathFindFileNameW(path.c_str());
        item.folder = (GetFileAttributesW(path.c_str()) & FILE_ATTRIBUTE_DIRECTORY) != 0;
        SHFILEINFOW sfi{};
        if (SHGetFileInfoW(path.c_str(), 0, &sfi, sizeof(sfi), SHGFI_ICON | SHGFI_LARGEICON)) {
            item.icon = sfi.hIcon;
        }
        items.push_back(std::move(item));
    }
    selected = -1;
    Render();
}

void Gadget::Render() {
    if (!hwnd) return;
    const int W = S(kCardW + kShadow * 2);
    const int H = S(kCardH + kShadow * 2);
    Bitmap bmp(W, H, PixelFormat32bppARGB);
    Graphics g(&bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.Clear(Color(0, 0, 0, 0));
    g.ScaleTransform(gScale, gScale);

    RectF card((REAL)kShadow, (REAL)kShadow, (REAL)kCardW, (REAL)kCardH);
    GraphicsPath cardPath;
    AddRoundRect(cardPath, card, (float)kRadius);

    // Soft baked shadow.
    for (int i = 16; i >= 1; --i) {
        RectF sr(card.X - i * 0.55f, card.Y + 2.0f + i * 0.8f, card.Width + i * 1.1f, card.Height + i * 1.1f);
        GraphicsPath sp;
        AddRoundRect(sp, sr, kRadius + i * 0.55f);
        SolidBrush sb(Color(3, 0, 0, 0));
        g.FillPath(&sb, &sp);
    }

    LinearGradientBrush fill(PointF(card.X, card.Y), PointF(card.X, card.GetBottom()),
                             Color(176, 28, 30, 34), Color(204, 17, 18, 21));
    g.FillPath(&fill, &cardPath);
    Pen border(Color(34, 255, 255, 255), 1.0f);
    g.DrawPath(&border, &cardPath);

    // Header.
    SolidBrush accent(Color(255, 96, 205, 255));
    g.FillEllipse(&accent, card.X + 20.0f, card.Y + 20.0f, 10.0f, 10.0f);
    FontFamily segoe(L"Segoe UI");
    FontFamily arial(L"Arial");
    FontFamily* family = segoe.IsAvailable() ? &segoe : &arial;
    Font titleFont(family, 17.0f, FontStyleBold, UnitPixel);
    Font smallFont(family, 12.0f, FontStyleRegular, UnitPixel);
    Font tinyFont(family, 11.5f, FontStyleRegular, UnitPixel);
    Font footerFont(family, 10.5f, FontStyleRegular, UnitPixel);
    SolidBrush text(Color(255, 243, 243, 243));
    SolidBrush muted(Color(255, 166, 166, 166));
    g.DrawString(L"Desktop", -1, &titleFont, PointF(card.X + 40, card.Y + 13), &text);

    wchar_t countText[64];
    swprintf_s(countText, L"%d item%s", (int)items.size(), items.size() == 1 ? L"" : L"s");
    StringFormat rightFmt;
    rightFmt.SetAlignment(StringAlignmentFar);
    rightFmt.SetFormatFlags(StringFormatFlagsNoWrap);
    RectF countRect(card.X, card.Y + 21, card.Width - 22, 20);
    g.DrawString(countText, -1, &smallFont, countRect, &rightFmt, &muted);

    // Items.
    RECT cardRect = { (LONG)card.X, (LONG)card.Y, (LONG)card.GetRight(), (LONG)card.GetBottom() };
    int gridTop = cardRect.top + kHeaderH + 10;
    int innerW = kCardW - 40;
    int cellW = innerW / kCols;
    for (auto& item : items) item.hit = RECT{};
    if (items.empty()) {
        StringFormat center;
        center.SetAlignment(StringAlignmentCenter);
        center.SetLineAlignment(StringAlignmentCenter);
        RectF empty(card.X + 20, card.Y + kHeaderH, card.Width - 40, card.Height - kHeaderH - 44);
        g.DrawString(L"Drop files or folders here", -1, &smallFont, empty, &center, &muted);
    } else {
        int shown = (int)std::min<size_t>(items.size(), kMaxVisible);
        for (int i = 0; i < shown; ++i) {
            Item& item = items[i];
            int col = i % kCols;
            int row = i / kCols;
            int cellX = cardRect.left + 20 + col * cellW;
            int cellY = gridTop + row * 112;
            RECT cell = { cellX + 2, cellY, cellX + cellW - 2, cellY + 104 };
            item.hit = cell;
            int tileAlpha = (i == selected) ? 56 : ((i == hovered) ? 28 : 14);
            GraphicsPath tilePath;
            RectF tileRect((REAL)cell.left, (REAL)cell.top, (REAL)(cell.right - cell.left), 102.0f);
            AddRoundRect(tilePath, tileRect, 8.0f);
            SolidBrush tileBrush(Color(tileAlpha, 255, 255, 255));
            g.FillPath(&tileBrush, &tilePath);
            if (item.icon) {
                Bitmap* iconBmp = Bitmap::FromHICON(item.icon);
                if (iconBmp) {
                    int ix = cellX + (cellW - kIcon) / 2;
                    g.DrawImage(iconBmp, RectF((REAL)ix, (REAL)(cellY + 8), (REAL)kIcon, (REAL)kIcon));
                    delete iconBmp;
                }
            }
            StringFormat fmt;
            fmt.SetAlignment(StringAlignmentCenter);
            fmt.SetTrimming(StringTrimmingEllipsisCharacter);
            fmt.SetFormatFlags(StringFormatFlagsNoWrap);
            RectF label((REAL)(cellX + 2), (REAL)(cellY + 60), (REAL)(cellW - 4), 38.0f);
            g.DrawString(item.name.c_str(), -1, &tinyFont, label, &fmt, &text);
        }
        if ((int)items.size() > shown) {
            StringFormat fmt;
            fmt.SetAlignment(StringAlignmentFar);
            RectF more(card.X, card.GetBottom() - 44, card.Width - 22, 20);
            wchar_t buf[32];
            swprintf_s(buf, L"+%d more", (int)items.size() - shown);
            g.DrawString(buf, -1, &smallFont, more, &fmt, &muted);
        }
    }

    g.DrawString(L"Reference view · files stay on the Desktop", -1, &footerFont,
                 PointF(card.X + 22, card.GetBottom() - 28), &muted);

    HBITMAP hbm = nullptr;
    if (bmp.GetHBITMAP(Color(0, 0, 0, 0), &hbm) != Ok || !hbm) return;
    RECT wr{};
    GetWindowRect(hwnd, &wr);
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HGDIOBJ old = SelectObject(mem, hbm);
    POINT dst{wr.left, wr.top};
    SIZE size{W, H};
    POINT src{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd, screen, &dst, &size, mem, &src, 0, &blend, ULW_ALPHA);
    SelectObject(mem, old);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    DeleteObject(hbm);
    InvalidateRect(hwnd, nullptr, FALSE);
}

int Gadget::HitItem(int x, int y) const {
    for (int i = 0; i < (int)items.size(); ++i) {
        const RECT& r = items[i].hit;
        if (r.right > r.left && x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
    }
    return -1;
}

void Gadget::OpenItem(int index) {
    if (index < 0 || index >= (int)items.size()) return;
    ShellExecuteW(hwnd, L"open", items[index].path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void Gadget::CopyItemPath(int index) {
    if (index < 0 || index >= (int)items.size()) return;
    const std::wstring& path = items[index].path;
    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t bytes = (path.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem) {
        void* dst = GlobalLock(mem);
        memcpy(dst, path.c_str(), bytes);
        GlobalUnlock(mem);
        SetClipboardData(CF_UNICODETEXT, mem);
    }
    CloseClipboard();
}

void Gadget::RemoveItem(int index) {
    if (index < 0 || index >= (int)items.size()) return;
    if (items[index].icon) DestroyIcon(items[index].icon);
    items.erase(items.begin() + index);
    selected = -1;
    Render();
}

void Gadget::ShowMenu(POINT screen) {
    POINT client = screen;
    ScreenToClient(hwnd, &client);
    int hit = HitItem((int)std::lroundf((float)client.x / gScale),
                      (int)std::lroundf((float)client.y / gScale));
    if (hit >= 0) selected = hit;
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | (hit >= 0 ? MF_ENABLED : MF_GRAYED), 1, L"Open");
    AppendMenuW(menu, MF_STRING | (hit >= 0 ? MF_ENABLED : MF_GRAYED), 2, L"Copy path");
    AppendMenuW(menu, MF_STRING | (hit >= 0 ? MF_ENABLED : MF_GRAYED), 3, L"Remove from group");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    const float scales[] = {0.9f, 1.0f, 1.15f, 1.3f};
    const wchar_t* labels[] = {L"Small", L"Normal", L"Large", L"Extra large"};
    HMENU fontMenu = CreatePopupMenu();
    for (int i = 0; i < 4; ++i) {
        AppendMenuW(fontMenu, MF_STRING, 10 + i, labels[i]);
        if (std::fabs(gScale - scales[i]) < 0.01f) {
            CheckMenuRadioItem(fontMenu, 10 + i, 10 + i, 10 + i, MF_BYCOMMAND);
        }
    }
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)fontMenu, L"Font size");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 4, L"Exit prototype");
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, hwnd, nullptr);
    DestroyMenu(menu);
    const float chosenScales[] = {0.9f, 1.0f, 1.15f, 1.3f};
    if (cmd == 1) OpenItem(selected);
    else if (cmd == 2) CopyItemPath(selected);
    else if (cmd == 3) RemoveItem(selected);
    else if (cmd >= 10 && cmd <= 13) ApplyScale(chosenScales[cmd - 10], true);
    else if (cmd == 4) DestroyWindow(hwnd);
}

LRESULT CALLBACK Gadget::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Gadget* self = reinterpret_cast<Gadget*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<Gadget*>(cs->lpCreateParams);
        self->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) return self->Handle(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT Gadget::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd, &p);
        p.x = (int)std::lroundf((float)p.x / gScale);
        p.y = (int)std::lroundf((float)p.y / gScale);
        RECT card{kShadow, kShadow, kShadow + kCardW, kShadow + kCardH};
        if (InRoundRect(card, p.x, p.y, kRadius)) return HTCLIENT;
        return HTTRANSPARENT;
    }
    case WM_LBUTTONDOWN: {
        int x = (int)std::lroundf((float)GET_X_LPARAM(lp) / gScale);
        int y = (int)std::lroundf((float)GET_Y_LPARAM(lp) / gScale);
        int hit = HitItem(x, y);
        if (hit >= 0) {
            selected = hit;
            Render();
        } else {
            dragging = true;
            SetCapture(hwnd);
            GetCursorPos(&dragCursor);
            GetWindowRect(hwnd, &dragWindow);
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (dragging) {
            POINT p{};
            GetCursorPos(&p);
            int dx = p.x - dragCursor.x;
            int dy = p.y - dragCursor.y;
            SetWindowPos(hwnd, nullptr, dragWindow.left + dx, dragWindow.top + dy, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        {
            int x = (int)std::lroundf((float)GET_X_LPARAM(lp) / gScale);
            int y = (int)std::lroundf((float)GET_Y_LPARAM(lp) / gScale);
            int hit = HitItem(x, y);
            if (hit != hovered) {
                hovered = hit;
                Render();
            }
            if (!tracking) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                tracking = true;
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        tracking = false;
        if (hovered != -1) {
            hovered = -1;
            Render();
        }
        return 0;
    case WM_LBUTTONUP:
        if (dragging) {
            dragging = false;
            ReleaseCapture();
        }
        return 0;
    case WM_LBUTTONDBLCLK: {
        int hit = HitItem((int)std::lroundf((float)GET_X_LPARAM(lp) / gScale),
                          (int)std::lroundf((float)GET_Y_LPARAM(lp) / gScale));
        if (hit >= 0) OpenItem(hit);
        return 0;
    }
    case WM_RBUTTONUP: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ClientToScreen(hwnd, &p);
        ShowMenu(p);
        return 0;
    }
    case WM_DESTROY:
        if (drop) {
            RevokeDragDrop(hwnd);
            drop->Release();
            drop = nullptr;
        }
        DestroyIcons();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

bool Gadget::Create(HINSTANCE inst) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = Proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClass;
    wc.style = CS_DBLCLKS;
    if (!RegisterClassExW(&wc)) return false;

    int W = S(kCardW + kShadow * 2);
    int H = S(kCardH + kShadow * 2);
    int x = GetSystemMetrics(SM_CXSCREEN) - W - 60;
    int y = 120;
    hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW, kClass, L"Desktop Group Prototype",
                           WS_POPUP, x, y, W, H, nullptr, nullptr, inst, this);
    if (!hwnd) return false;

    LoadDesktop();
    drop = new DropTarget(this);
    if (FAILED(RegisterDragDrop(hwnd, drop))) {
        drop->Release();
        drop = nullptr;
    }
    Render();
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return true;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    auto setDpi = reinterpret_cast<BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT)>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"));
    if (setDpi) setDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    LoadSettings();
    GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    if (GdiplusStartup(&gdiToken, &gdiInput, nullptr) != Ok) return 1;
    if (FAILED(OleInitialize(nullptr))) {
        GdiplusShutdown(gdiToken);
        return 1;
    }

    Gadget gadget;
    if (!gadget.Create(inst)) {
        OleUninitialize();
        GdiplusShutdown(gdiToken);
        return 1;
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    OleUninitialize();
    GdiplusShutdown(gdiToken);
    return 0;
}
