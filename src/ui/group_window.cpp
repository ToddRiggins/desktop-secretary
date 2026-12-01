#include "ui/group_window.h"

#include <commctrl.h>
#include <commoncontrols.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

#include "app.h"
#include "core/desktop.h"
#include "core/strings.h"

using namespace Gdiplus;

namespace {

constexpr wchar_t kGroupClass[] = L"DesktopSecretaryGroup";

constexpr int kShadow = 28;
constexpr int kCardW = 520;
constexpr int kCardH = 420;
constexpr int kRadius = 24;
constexpr int kHeaderH = 56;
constexpr int kStatusH = 32;
constexpr int kCols = 4;
constexpr int kVisibleRows = 3;
constexpr int kMaxVisible = kCols * kVisibleRows;
constexpr int kIcon = 44;
constexpr int kCellH = 102;
constexpr int kScrollbarSpace = 14;
constexpr int kScrollbarMinThumb = 28;

constexpr UINT kMenuOpen = 1;
constexpr UINT kMenuCopyPath = 2;
constexpr UINT kMenuReveal = 3;
constexpr UINT kMenuRemove = 4;
constexpr UINT kMenuNewGroup = 5;
constexpr UINT kMenuCloseGroup = 6;
constexpr UINT kMenuExit = 7;
constexpr UINT kMenuRenameGroup = 8;
constexpr UINT kMenuFontFirst = 100;

constexpr float kFontScales[] = {0.9f, 1.0f, 1.15f, 1.3f};
constexpr const wchar_t* kFontLabels[] = {L"Small", L"Normal", L"Large", L"Extra large"};

bool InRoundRect(const RECT& rect, int x, int y, int radius) {
    if (x < rect.left || x >= rect.right || y < rect.top || y >= rect.bottom) return false;
    const int cx = (x < rect.left + radius) ? rect.left + radius
                                            : ((x >= rect.right - radius) ? rect.right - radius - 1 : x);
    const int cy = (y < rect.top + radius) ? rect.top + radius
                                           : ((y >= rect.bottom - radius) ? rect.bottom - radius - 1 : y);
    const int dx = x - cx;
    const int dy = y - cy;
    return dx * dx + dy * dy <= radius * radius;
}

void AddRoundRect(GraphicsPath& path, const RectF& rect, float radius) {
    const float diameter = radius * 2.0f;
    path.AddArc(rect.X, rect.Y, diameter, diameter, 180.0f, 90.0f);
    path.AddArc(rect.GetRight() - diameter, rect.Y, diameter, diameter, 270.0f, 90.0f);
    path.AddArc(rect.GetRight() - diameter, rect.GetBottom() - diameter, diameter, diameter, 0.0f,
                90.0f);
    path.AddArc(rect.X, rect.GetBottom() - diameter, diameter, diameter, 90.0f, 90.0f);
    path.CloseFigure();
}

Gdiplus::Bitmap* IconToBitmap(HICON icon) {
    if (!icon) return nullptr;

    ICONINFO info{};
    if (!GetIconInfo(icon, &info)) return nullptr;

    Gdiplus::Bitmap* result = nullptr;
    BITMAP color_info{};
    if (info.hbmColor && GetObjectW(info.hbmColor, sizeof(color_info), &color_info) != 0) {
        const int width = color_info.bmWidth;
        const int height = color_info.bmHeight;
        if (width > 0 && height > 0) {
            BITMAPINFO dib{};
            dib.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            dib.bmiHeader.biWidth = width;
            dib.bmiHeader.biHeight = -height;
            dib.bmiHeader.biPlanes = 1;
            dib.bmiHeader.biBitCount = 32;
            dib.bmiHeader.biCompression = BI_RGB;

            std::vector<uint32_t> pixels(static_cast<size_t>(width) * height);
            HDC dc = CreateCompatibleDC(nullptr);
            if (dc) {
                HGDIOBJ old = SelectObject(dc, info.hbmColor);
                const int lines = GetDIBits(dc, info.hbmColor, 0, height, pixels.data(), &dib,
                                            DIB_RGB_COLORS);
                SelectObject(dc, old);

                std::vector<uint8_t> mask;
                int mask_stride = 0;
                if (info.hbmMask) {
                    mask_stride = ((width + 31) / 32) * 4;
                    mask.resize(static_cast<size_t>(mask_stride) * height);
                    BITMAPINFO mask_dib = dib;
                    mask_dib.bmiHeader.biBitCount = 1;
                    mask_dib.bmiHeader.biSizeImage = 0;
                    HGDIOBJ old_mask = SelectObject(dc, info.hbmMask);
                    if (GetDIBits(dc, info.hbmMask, 0, height, mask.data(), &mask_dib,
                                  DIB_RGB_COLORS) != height) {
                        mask.clear();
                    }
                    SelectObject(dc, old_mask);
                }
                DeleteDC(dc);

                if (lines == height) {
                    bool has_alpha = false;
                    for (uint32_t pixel : pixels) {
                        if ((pixel >> 24) != 0) {
                            has_alpha = true;
                            break;
                        }
                    }

                    result = new Gdiplus::Bitmap(width, height, PixelFormat32bppARGB);
                    Gdiplus::BitmapData data{};
                    Gdiplus::Rect rect(0, 0, width, height);
                    if (result->LockBits(&rect, Gdiplus::ImageLockModeWrite,
                                         PixelFormat32bppARGB, &data) == Gdiplus::Ok) {
                        for (int y = 0; y < height; ++y) {
                            auto* row = reinterpret_cast<uint8_t*>(data.Scan0) +
                                        static_cast<size_t>(y) * data.Stride;
                            for (int x = 0; x < width; ++x) {
                                const uint32_t pixel =
                                    pixels[static_cast<size_t>(y) * width + x];
                                uint32_t alpha = has_alpha ? ((pixel >> 24) & 0xFF) : 255;
                                if (!mask.empty()) {
                                    const uint8_t bits =
                                        mask[static_cast<size_t>(y) * mask_stride + x / 8];
                                    if ((bits & (0x80 >> (x % 8))) != 0) alpha = 0;
                                }
                                row[x * 4 + 0] = static_cast<uint8_t>(pixel & 0xFF);
                                row[x * 4 + 1] = static_cast<uint8_t>((pixel >> 8) & 0xFF);
                                row[x * 4 + 2] = static_cast<uint8_t>((pixel >> 16) & 0xFF);
                                row[x * 4 + 3] = static_cast<uint8_t>(alpha);
                            }
                        }
                        result->UnlockBits(&data);
                    } else {
                        delete result;
                        result = nullptr;
                    }
                }
            }
        }
    }

    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (info.hbmMask) DeleteObject(info.hbmMask);
    return result;
}

bool Contains(const RECT& rect, int x, int y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

}  // namespace

namespace {

constexpr wchar_t kRenameClass[] = L"DesktopSecretaryRename";

struct RenameState {
    std::wstring value;
    HWND edit = nullptr;
    bool accepted = false;
    bool closed = false;
};

WNDPROC g_edit_proc = nullptr;

LRESULT CALLBACK RenameEditProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_KEYDOWN) {
        if (wparam == VK_RETURN) {
            PostMessageW(GetParent(window), WM_COMMAND, IDOK, 0);
            return 0;
        }
        if (wparam == VK_ESCAPE) {
            PostMessageW(GetParent(window), WM_COMMAND, IDCANCEL, 0);
            return 0;
        }
    }
    return CallWindowProcW(g_edit_proc, window, message, wparam, lparam);
}

LRESULT CALLBACK RenameProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    RenameState* state =
        reinterpret_cast<RenameState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        state = static_cast<RenameState*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }

    switch (message) {
    case WM_COMMAND:
        if (!state) break;
        if (LOWORD(wparam) == IDOK) {
            wchar_t buffer[128] = {};
            GetWindowTextW(state->edit, buffer, 128);
            std::wstring value = buffer;
            const size_t first = value.find_first_not_of(L" \t\r\n");
            if (first == std::wstring::npos) return 0;
            const size_t last = value.find_last_not_of(L" \t\r\n");
            state->value = value.substr(first, last - first + 1);
            state->accepted = true;
            state->closed = true;
            DestroyWindow(window);
            return 0;
        }
        if (LOWORD(wparam) == IDCANCEL) {
            state->closed = true;
            DestroyWindow(window);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (state) state->closed = true;
        DestroyWindow(window);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

bool PromptRename(HWND owner, std::wstring& name) {
    static ATOM atom = 0;
    if (atom == 0) {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = RenameProc;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        window_class.lpszClassName = kRenameClass;
        atom = RegisterClassExW(&window_class);
        if (atom == 0) return false;
    }

    RenameState state;
    state.value = name;

    const UINT dpi = GetDpiForWindow(owner);
    const float scale = static_cast<float>(dpi) / 96.0f;
    const auto px = [scale](int value) {
        return static_cast<int>(std::lround(static_cast<double>(value) * scale));
    };
    const int client_width = px(360);
    const int client_height = px(104);
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT rect{0, 0, client_width, client_height};
    AdjustWindowRectEx(&rect, style, FALSE, WS_EX_DLGMODALFRAME);
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;

    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    const int x = owner_rect.left + ((owner_rect.right - owner_rect.left) - width) / 2;
    const int y = owner_rect.top + ((owner_rect.bottom - owner_rect.top) - height) / 2;

    HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME, kRenameClass, L"Rename group", style, x, y,
                                  width, height, owner, nullptr, GetModuleHandleW(nullptr),
                                  &state);
    if (!dialog) return false;

    const int margin = px(14);
    const int edit_height = px(26);
    const int button_width = px(84);
    const int button_height = px(28);
    const int button_y = client_height - margin - button_height;
    state.edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", state.value.c_str(),
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, margin,
                                 margin, client_width - margin * 2, edit_height, dialog,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(100)),
                                 GetModuleHandleW(nullptr), nullptr);
    HWND ok = CreateWindowExW(0, L"BUTTON", L"OK",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                              client_width - margin - button_width, button_y, button_width,
                              button_height, dialog,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)),
                              GetModuleHandleW(nullptr), nullptr);
    HWND cancel = CreateWindowExW(
        0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        client_width - margin * 2 - button_width * 2, button_y, button_width, button_height,
        dialog, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)),
        GetModuleHandleW(nullptr), nullptr);
    if (!state.edit || !ok || !cancel) {
        DestroyWindow(dialog);
        return false;
    }

    const HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    SendMessageW(state.edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(ok, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(cancel, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.edit, EM_SETLIMITTEXT, 96, 0);
    g_edit_proc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(state.edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(RenameEditProc)));

    EnableWindow(owner, FALSE);
    ShowWindow(dialog, SW_SHOW);
    SetForegroundWindow(dialog);
    SetFocus(state.edit);
    SendMessageW(state.edit, EM_SETSEL, 0, -1);

    MSG message{};
    while (!state.closed && GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (message.message == WM_QUIT) PostQuitMessage(static_cast<int>(message.wParam));
    if (IsWindow(dialog)) DestroyWindow(dialog);
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);

    if (state.accepted) name = state.value;
    return state.accepted;
}

}  // namespace

GroupWindow::GroupWindow(App& app, GroupState state)
    : app_(app),
      title_(std::move(state.title)),
      pending_paths_(std::move(state.paths)),
      user_scale_(app.user_scale()),
      initial_x_(state.x),
      initial_y_(state.y) {}

GroupWindow::~GroupWindow() {
    DestroyIcons();
}

bool GroupWindow::Create(HINSTANCE instance) {
    static ATOM atom = 0;
    if (atom == 0) {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = Proc;
        window_class.hInstance = instance;
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.lpszClassName = kGroupClass;
        window_class.style = CS_DBLCLKS;
        window_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
        window_class.hIconSm = LoadIconW(instance, MAKEINTRESOURCEW(1));
        atom = RegisterClassExW(&window_class);
        if (atom == 0) return false;
    }

    dpi_ = GetDpiForSystem();
    const int width = S(kCardW + kShadow * 2);
    const int height = S(kCardH + kShadow * 2);
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW, kGroupClass, title_.c_str(),
                            WS_POPUP, initial_x_, initial_y_, width, height, nullptr, nullptr,
                            instance, this);
    if (!hwnd_) {
        hwnd_ = nullptr;
        return false;
    }

    dpi_ = GetDpiForWindow(hwnd_);
    Layout();
    LoadItems();

    drop_ = new DropTarget(this);
    if (FAILED(RegisterDragDrop(hwnd_, drop_))) {
        drop_->Release();
        drop_ = nullptr;
    }

    Render();
    EnsureVisible();
    return true;
}

void GroupWindow::Show() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
}

void GroupWindow::Destroy() {
    if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
}

void GroupWindow::Capture(GroupState& state) const {
    state = GroupState{};
    state.title = title_;
    RECT rect{};
    if (hwnd_ && GetWindowRect(hwnd_, &rect)) {
        state.x = rect.left;
        state.y = rect.top;
    }
    state.paths.reserve(items_.size());
    for (const Item& item : items_) state.paths.push_back(item.path);
}

float GroupWindow::TotalScale() const {
    return user_scale_ * static_cast<float>(dpi_) / 96.0f;
}

int GroupWindow::S(int value) const {
    return static_cast<int>(std::lround(static_cast<float>(value) * TotalScale()));
}

Gdiplus::Bitmap* GroupWindow::LoadItemIcon(const std::wstring& path) const {
    HICON handle = nullptr;
    SHFILEINFOW info{};
    if (SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_SYSICONINDEX)) {
        IImageList* images = nullptr;
        if (SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE, __uuidof(IImageList),
                                     reinterpret_cast<void**>(&images))) &&
            images) {
            if (FAILED(images->GetIcon(info.iIcon, ILD_TRANSPARENT, &handle))) handle = nullptr;
            images->Release();
        }
    }

    if (!handle) {
        SHFILEINFOW fallback{};
        if (SHGetFileInfoW(path.c_str(), 0, &fallback, sizeof(fallback),
                           SHGFI_ICON | SHGFI_LARGEICON)) {
            handle = fallback.hIcon;
        }
    }
    if (!handle) return nullptr;

    Gdiplus::Bitmap* bitmap = IconToBitmap(handle);
    DestroyIcon(handle);
    return bitmap;
}

void GroupWindow::DestroyIcons() {
    for (Item& item : items_) {
        if (item.icon) {
            delete item.icon;
            item.icon = nullptr;
        }
    }
}

void GroupWindow::LoadItems() {
    DestroyIcons();
    items_.clear();
    for (const std::wstring& path : pending_paths_) {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;

        bool duplicate = false;
        for (const Item& item : items_) {
            if (SamePath(item.path, path)) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;

        Item item;
        item.path = path;
        item.name = FileNameOf(path);
        item.icon = LoadItemIcon(path);
        items_.push_back(std::move(item));
    }
    pending_paths_.clear();
    selected_ = -1;
    hovered_ = -1;
    start_row_ = 0;
}

void GroupWindow::AddPaths(const std::vector<std::wstring>& paths) {
    bool added = false;
    for (const std::wstring& path : paths) {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;

        bool duplicate = false;
        for (const Item& item : items_) {
            if (SamePath(item.path, path)) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;

        Item item;
        item.path = path;
        item.name = FileNameOf(path);
        item.icon = LoadItemIcon(path);
        items_.push_back(std::move(item));
        added = true;
    }
    if (!added) return;

    selected_ = -1;
    app_.Save();
    Render();
}

void GroupWindow::OnPathsDropped(const std::vector<std::wstring>& paths) {
    AddPaths(paths);
}

void GroupWindow::RemoveItem(int index) {
    if (index < 0 || index >= static_cast<int>(items_.size())) return;
    delete items_[index].icon;
    items_.erase(items_.begin() + index);
    selected_ = -1;
    hovered_ = -1;
    app_.Save();
    Render();
}

void GroupWindow::Layout() {
    if (!hwnd_) return;
    RECT rect{};
    GetWindowRect(hwnd_, &rect);
    SetWindowPos(hwnd_, nullptr, rect.left, rect.top, S(kCardW + kShadow * 2),
                 S(kCardH + kShadow * 2), SWP_NOZORDER | SWP_NOACTIVATE);
}

void GroupWindow::EnsureVisible() {
    if (!hwnd_) return;
    RECT rect{};
    GetWindowRect(hwnd_, &rect);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST), &monitor)) return;

    const RECT& work = monitor.rcWork;
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    int x = rect.left;
    int y = rect.top;

    const bool visible = rect.left < work.right && rect.right > work.left &&
                         rect.top < work.bottom && rect.bottom > work.top;
    if (!visible) {
        x = work.right - width - 48;
        y = work.top + 80;
    }
    if (x + width > work.right) x = work.right - width - 8;
    if (y + height > work.bottom) y = work.bottom - height - 8;
    if (x < work.left + 8) x = work.left + 8;
    if (y < work.top + 8) y = work.top + 8;

    if (x != rect.left || y != rect.top) {
        SetWindowPos(hwnd_, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        Render();
    }
}

int GroupWindow::HitItem(int x, int y) const {
    for (int i = 0; i < static_cast<int>(items_.size()); ++i) {
        const RECT& rect = items_[i].hit;
        if (rect.right > rect.left && x >= rect.left && x < rect.right && y >= rect.top &&
            y < rect.bottom) {
            return i;
        }
    }
    return -1;
}

void GroupWindow::OpenItem(int index) const {
    if (index < 0 || index >= static_cast<int>(items_.size())) return;
    ShellExecuteW(hwnd_, L"open", items_[index].path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void GroupWindow::CopyItemPath(int index) const {
    if (index < 0 || index >= static_cast<int>(items_.size())) return;
    const std::wstring& path = items_[index].path;
    if (!OpenClipboard(hwnd_)) return;
    EmptyClipboard();
    const size_t bytes = (path.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory) {
        void* destination = GlobalLock(memory);
        memcpy(destination, path.c_str(), bytes);
        GlobalUnlock(memory);
        SetClipboardData(CF_UNICODETEXT, memory);
    }
    CloseClipboard();
}

void GroupWindow::RevealItem(int index) const {
    if (index < 0 || index >= static_cast<int>(items_.size())) return;
    const std::wstring arguments = L"/select,\"" + items_[index].path + L"\"";
    ShellExecuteW(hwnd_, L"open", L"explorer.exe", arguments.c_str(), nullptr, SW_SHOWNORMAL);
}

int GroupWindow::MaxStartRow() const {
    const int total_rows = (static_cast<int>(items_.size()) + kCols - 1) / kCols;
    return std::max(0, total_rows - kVisibleRows);
}

void GroupWindow::ScrollBy(int rows) {
    const int max_start = MaxStartRow();
    const int next = std::clamp(start_row_ + rows, 0, max_start);
    if (next == start_row_) return;
    start_row_ = next;
    Render();
}

void GroupWindow::Render() {
    if (!hwnd_) return;

    const int width = S(kCardW + kShadow * 2);
    const int height = S(kCardH + kShadow * 2);
    Bitmap bitmap(width, height, PixelFormat32bppARGB);
    Graphics graphics(&bitmap);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
    graphics.Clear(Color(0, 0, 0, 0));
    graphics.ScaleTransform(TotalScale(), TotalScale());

    const RectF card(static_cast<REAL>(kShadow), static_cast<REAL>(kShadow),
                     static_cast<REAL>(kCardW), static_cast<REAL>(kCardH));
    GraphicsPath card_path;
    AddRoundRect(card_path, card, static_cast<float>(kRadius));

    for (int i = 16; i >= 1; --i) {
        const RectF shadow_rect(card.X - i * 0.55f, card.Y + 2.0f + i * 0.8f,
                                card.Width + i * 1.1f, card.Height + i * 1.1f);
        GraphicsPath shadow_path;
        AddRoundRect(shadow_path, shadow_rect, kRadius + i * 0.55f);
        SolidBrush shadow_brush(Color(3, 0, 0, 0));
        graphics.FillPath(&shadow_brush, &shadow_path);
    }

    LinearGradientBrush fill(PointF(card.X, card.Y), PointF(card.X, card.GetBottom()),
                             Color(176, 28, 30, 34), Color(204, 17, 18, 21));
    graphics.FillPath(&fill, &card_path);
    Pen border(Color(34, 255, 255, 255), 1.0f);
    graphics.DrawPath(&border, &card_path);

    const RectF canvas(card.X + 10, card.Y + kHeaderH + 4, card.Width - 20,
                       card.Height - kHeaderH - kStatusH - 12);
    GraphicsPath canvas_path;
    AddRoundRect(canvas_path, canvas, 12.0f);
    SolidBrush canvas_fill(Color(38, 0, 0, 0));
    graphics.FillPath(&canvas_fill, &canvas_path);
    Pen canvas_edge(Color(16, 255, 255, 255), 1.0f);
    graphics.DrawPath(&canvas_edge, &canvas_path);

    FontFamily segoe(L"Segoe UI");
    FontFamily arial(L"Arial");
    FontFamily* family = segoe.IsAvailable() ? &segoe : &arial;
    Font title_font(family, 17.0f, FontStyleBold, UnitPixel);
    Font small_font(family, 12.0f, FontStyleRegular, UnitPixel);
    Font item_font(family, 11.5f, FontStyleRegular, UnitPixel);
    Font footer_font(family, 10.5f, FontStyleRegular, UnitPixel);
    SolidBrush text_brush(Color(255, 243, 243, 243));
    SolidBrush muted_brush(Color(255, 166, 166, 166));

    SolidBrush accent(Color(255, 96, 205, 255));
    graphics.FillEllipse(&accent, card.X + 20.0f, card.Y + 20.0f, 10.0f, 10.0f);

    const std::wstring title = title_.empty() ? L"Group" : title_;
    graphics.DrawString(title.c_str(), -1, &title_font, PointF(card.X + 40, card.Y + 13),
                        &text_brush);

    wchar_t count_text[64];
    swprintf_s(count_text, L"%d item%s", static_cast<int>(items_.size()),
               items_.size() == 1 ? L"" : L"s");
    StringFormat right;
    right.SetAlignment(StringAlignmentFar);
    right.SetFormatFlags(StringFormatFlagsNoWrap);
    RectF count_rect(card.X, card.Y + 21, card.Width - 22, 20);
    graphics.DrawString(count_text, -1, &small_font, count_rect, &right, &muted_brush);

    for (Item& item : items_) item.hit = RECT{};

    const int count = static_cast<int>(items_.size());
    const int total_rows = (count + kCols - 1) / kCols;
    const int max_start = std::max(0, total_rows - kVisibleRows);
    start_row_ = std::clamp(start_row_, 0, max_start);
    const int start = start_row_ * kCols;
    const int shown = std::min(kMaxVisible, count - start);

    if (count == 0) {
        StringFormat center;
        center.SetAlignment(StringAlignmentCenter);
        center.SetLineAlignment(StringAlignmentCenter);
        RectF empty_rect(canvas.X + 12, canvas.Y, canvas.Width - 24, canvas.Height);
        graphics.DrawString(L"Drop files or folders here", -1, &small_font, empty_rect, &center,
                             &muted_brush);
    } else {
        const int grid_top = static_cast<int>(canvas.Y) + 7;
        const int grid_left = static_cast<int>(canvas.X) + 8;
        const bool scrollable = total_rows > kVisibleRows;
        const int cell_width =
            (static_cast<int>(canvas.Width) - 16 - (scrollable ? kScrollbarSpace : 0)) / kCols;

        for (int i = 0; i < shown; ++i) {
            Item& item = items_[start + i];
            const int column = i % kCols;
            const int row = i / kCols;
            const int cell_x = grid_left + column * cell_width;
            const int cell_y = grid_top + row * kCellH;
            RECT cell = {cell_x + 3, cell_y, cell_x + cell_width - 3, cell_y + 98};
            item.hit = cell;

            if (start + i == selected_ || start + i == hovered_) {
                const BYTE alpha =
                    static_cast<BYTE>((start + i == selected_) ? 40 : 18);
                GraphicsPath highlight_path;
                const RectF highlight(static_cast<REAL>(cell.left), static_cast<REAL>(cell.top),
                                      static_cast<REAL>(cell.right - cell.left), 96.0f);
                AddRoundRect(highlight_path, highlight, 10.0f);
                SolidBrush highlight_brush(Color(alpha, 255, 255, 255));
                graphics.FillPath(&highlight_brush, &highlight_path);
            }

            if (item.icon) {
                const int icon_x = cell_x + (cell_width - kIcon) / 2;
                graphics.DrawImage(item.icon,
                                   RectF(static_cast<REAL>(icon_x), static_cast<REAL>(cell_y + 8),
                                         static_cast<REAL>(kIcon), static_cast<REAL>(kIcon)));
            }

            StringFormat label_format;
            label_format.SetAlignment(StringAlignmentCenter);
            label_format.SetTrimming(StringTrimmingEllipsisCharacter);
            label_format.SetFormatFlags(StringFormatFlagsNoWrap);
            RectF label(static_cast<REAL>(cell_x + 2), static_cast<REAL>(cell_y + 58),
                        static_cast<REAL>(cell_width - 4), 34.0f);
            graphics.DrawString(item.name.c_str(), -1, &item_font, label, &label_format,
                                &text_brush);
        }
    }

    scrollbar_track_ = RECT{};
    scrollbar_thumb_ = RECT{};
    if (total_rows > kVisibleRows) {
        const int track_x = static_cast<int>(canvas.GetRight()) - 10;
        const int track_top = static_cast<int>(canvas.Y) + 8;
        const int track_height = static_cast<int>(canvas.Height) - 16;
        const int thumb_height =
            std::max(kScrollbarMinThumb, track_height * kVisibleRows / total_rows);
        const int travel = track_height - thumb_height;
        const int thumb_top =
            track_top + (max_start > 0 ? travel * start_row_ / max_start : 0);

        scrollbar_track_ =
            RECT{track_x - 5, track_top, track_x + 5, track_top + track_height};
        scrollbar_thumb_ =
            RECT{track_x - 5, thumb_top, track_x + 5, thumb_top + thumb_height};

        GraphicsPath track_path;
        AddRoundRect(track_path,
                     RectF(static_cast<REAL>(track_x) - 2.0f, static_cast<REAL>(track_top),
                           4.0f, static_cast<REAL>(track_height)),
                     2.0f);
        SolidBrush track_brush(Color(18, 255, 255, 255));
        graphics.FillPath(&track_brush, &track_path);

        GraphicsPath thumb_path;
        AddRoundRect(thumb_path,
                     RectF(static_cast<REAL>(track_x) - 2.0f, static_cast<REAL>(thumb_top),
                           4.0f, static_cast<REAL>(thumb_height)),
                     2.0f);
        SolidBrush thumb_brush(Color(120, 255, 255, 255));
        graphics.FillPath(&thumb_brush, &thumb_path);
    }

    {
        GraphicsState status_clip = graphics.Save();
        graphics.SetClip(&card_path);
        SolidBrush status_fill(Color(64, 0, 0, 0));
        graphics.FillRectangle(&status_fill, card.X, card.GetBottom() - kStatusH, card.Width,
                               static_cast<REAL>(kStatusH));
        graphics.Restore(status_clip);
    }
    Pen status_edge(Color(26, 255, 255, 255), 1.0f);
    graphics.DrawLine(&status_edge, card.X + 1, card.GetBottom() - kStatusH,
                       card.GetRight() - 1, card.GetBottom() - kStatusH);

    StringFormat status_left;
    status_left.SetLineAlignment(StringAlignmentCenter);
    RectF status_rect(card.X + 18, card.GetBottom() - kStatusH, card.Width - 36,
                      static_cast<REAL>(kStatusH));
    graphics.DrawString(L"Files stay on the Desktop", -1, &footer_font, status_rect, &status_left,
                        &muted_brush);

    if (count > kMaxVisible) {
        wchar_t range[64];
        swprintf_s(range, L"%d-%d of %d", start + 1, start + shown, count);
        StringFormat status_right;
        status_right.SetAlignment(StringAlignmentFar);
        status_right.SetLineAlignment(StringAlignmentCenter);
        graphics.DrawString(range, -1, &footer_font, status_rect, &status_right, &muted_brush);
    }

    HBITMAP bitmap_handle = nullptr;
    if (bitmap.GetHBITMAP(Color(0, 0, 0, 0), &bitmap_handle) != Ok || !bitmap_handle) return;

    RECT window_rect{};
    GetWindowRect(hwnd_, &window_rect);
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    HGDIOBJ previous = SelectObject(memory, bitmap_handle);
    POINT destination{window_rect.left, window_rect.top};
    SIZE size{width, height};
    POINT source{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd_, screen, &destination, &size, memory, &source, 0, &blend,
                        ULW_ALPHA);
    SelectObject(memory, previous);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    DeleteObject(bitmap_handle);
}

void GroupWindow::ShowMenu(POINT screen) {
    POINT client = screen;
    ScreenToClient(hwnd_, &client);
    const float scale = TotalScale();
    const int hit = HitItem(static_cast<int>(std::lround(static_cast<double>(client.x) / scale)),
                            static_cast<int>(std::lround(static_cast<double>(client.y) / scale)));
    if (hit >= 0) {
        selected_ = hit;
        Render();
    }

    const UINT item_flags = MF_STRING | (hit >= 0 ? MF_ENABLED : MF_GRAYED);
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, item_flags, kMenuOpen, L"Open");
    AppendMenuW(menu, item_flags, kMenuCopyPath, L"Copy path");
    AppendMenuW(menu, item_flags, kMenuReveal, L"Show in Explorer");
    AppendMenuW(menu, item_flags, kMenuRemove, L"Remove from group");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    HMENU fonts = CreatePopupMenu();
    for (int i = 0; i < 4; ++i) {
        AppendMenuW(fonts, MF_STRING, kMenuFontFirst + i, kFontLabels[i]);
        if (std::fabs(user_scale_ - kFontScales[i]) < 0.01f) {
            CheckMenuRadioItem(fonts, kMenuFontFirst + i, kMenuFontFirst + i,
                               kMenuFontFirst + i, MF_BYCOMMAND);
        }
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(fonts), L"Font size");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuRenameGroup, L"Rename group...");
    AppendMenuW(menu, MF_STRING, kMenuNewGroup, L"New group");
    AppendMenuW(menu, MF_STRING, kMenuCloseGroup, L"Close group");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit Desktop Secretary");

    SetForegroundWindow(hwnd_);
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y,
                                        0, hwnd_, nullptr);
    DestroyMenu(menu);

    switch (command) {
    case kMenuOpen:
        OpenItem(hit);
        break;
    case kMenuCopyPath:
        CopyItemPath(hit);
        break;
    case kMenuReveal:
        RevealItem(hit);
        break;
    case kMenuRemove:
        RemoveItem(hit);
        break;
    case kMenuRenameGroup:
        Rename();
        break;
    case kMenuNewGroup:
        app_.NewGroup();
        break;
    case kMenuCloseGroup:
        DestroyWindow(hwnd_);
        break;
    case kMenuExit:
        app_.RequestQuit();
        break;
    default:
        if (command >= kMenuFontFirst && command < kMenuFontFirst + 4) {
            app_.SetUserScale(kFontScales[command - kMenuFontFirst]);
        }
        break;
    }
}

void GroupWindow::Rename() {
    std::wstring name = title_;
    if (!PromptRename(hwnd_, name)) return;
    title_ = name;
    SetWindowTextW(hwnd_, title_.c_str());
    app_.Save();
    Render();
}

void GroupWindow::ApplyUserScale(float scale) {
    user_scale_ = std::clamp(scale, 0.8f, 1.5f);
    Layout();
    Render();
}

LRESULT CALLBACK GroupWindow::Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    GroupWindow* self =
        reinterpret_cast<GroupWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<GroupWindow*>(create->lpCreateParams);
        self->hwnd_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) return self->Handle(message, wparam, lparam);
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT GroupWindow::Handle(UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ScreenToClient(hwnd_, &point);
        const float scale = TotalScale();
        const int x = static_cast<int>(std::lround(static_cast<double>(point.x) / scale));
        const int y = static_cast<int>(std::lround(static_cast<double>(point.y) / scale));
        const RECT card{kShadow, kShadow, kShadow + kCardW, kShadow + kCardH};
        return InRoundRect(card, x, y, kRadius) ? HTCLIENT : HTTRANSPARENT;
    }

    case WM_LBUTTONDOWN: {
        const float scale = TotalScale();
        const int x = static_cast<int>(std::lround(static_cast<double>(GET_X_LPARAM(lparam)) / scale));
        const int y = static_cast<int>(std::lround(static_cast<double>(GET_Y_LPARAM(lparam)) / scale));
        if (Contains(scrollbar_thumb_, x, y)) {
            dragging_scroll_ = true;
            scroll_drag_offset_ = y - scrollbar_thumb_.top;
            SetCapture(hwnd_);
            return 0;
        }
        if (Contains(scrollbar_track_, x, y)) {
            ScrollBy(y < scrollbar_thumb_.top ? -kVisibleRows : kVisibleRows);
            return 0;
        }
        const int hit = HitItem(x, y);
        if (hit >= 0) {
            selected_ = hit;
            Render();
        } else {
            dragging_ = true;
            SetCapture(hwnd_);
            GetCursorPos(&drag_cursor_);
            GetWindowRect(hwnd_, &drag_window_);
        }
        return 0;
    }

    case WM_MOUSEMOVE:
        if (dragging_scroll_) {
            const float scale = TotalScale();
            const int y =
                static_cast<int>(std::lround(static_cast<double>(GET_Y_LPARAM(lparam)) / scale));
            const int track_height = scrollbar_track_.bottom - scrollbar_track_.top;
            const int thumb_height = scrollbar_thumb_.bottom - scrollbar_thumb_.top;
            const int travel = track_height - thumb_height;
            if (travel > 0) {
                const int max_start = MaxStartRow();
                const int top = y - scroll_drag_offset_ - scrollbar_track_.top;
                const int start = std::clamp(
                    static_cast<int>(std::lround(static_cast<double>(top) * max_start / travel)),
                    0, max_start);
                if (start != start_row_) {
                    start_row_ = start;
                    Render();
                }
            }
            return 0;
        }
        if (dragging_) {
            POINT point{};
            GetCursorPos(&point);
            const int dx = point.x - drag_cursor_.x;
            const int dy = point.y - drag_cursor_.y;
            SetWindowPos(hwnd_, nullptr, drag_window_.left + dx, drag_window_.top + dy, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        {
            const float scale = TotalScale();
            const int x =
                static_cast<int>(std::lround(static_cast<double>(GET_X_LPARAM(lparam)) / scale));
            const int y =
                static_cast<int>(std::lround(static_cast<double>(GET_Y_LPARAM(lparam)) / scale));
            const int hit = HitItem(x, y);
            if (hit != hovered_) {
                hovered_ = hit;
                Render();
            }
            if (!tracking_) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&track);
                tracking_ = true;
            }
        }
        return 0;

    case WM_MOUSELEAVE:
        tracking_ = false;
        if (hovered_ != -1) {
            hovered_ = -1;
            Render();
        }
        return 0;

    case WM_LBUTTONUP:
        if (dragging_scroll_) {
            dragging_scroll_ = false;
            ReleaseCapture();
            return 0;
        }
        if (dragging_) {
            dragging_ = false;
            ReleaseCapture();
            app_.Save();
        }
        return 0;

    case WM_CAPTURECHANGED:
        if (dragging_scroll_) {
            dragging_scroll_ = false;
        }
        if (dragging_) {
            dragging_ = false;
            app_.Save();
        }
        return 0;

    case WM_LBUTTONDBLCLK: {
        const float scale = TotalScale();
        const int x = static_cast<int>(std::lround(static_cast<double>(GET_X_LPARAM(lparam)) / scale));
        const int y = static_cast<int>(std::lround(static_cast<double>(GET_Y_LPARAM(lparam)) / scale));
        const int hit = HitItem(x, y);
        if (hit >= 0) {
            OpenItem(hit);
        } else if (x >= kShadow + 34 && x <= kShadow + 340 && y >= kShadow + 6 &&
                   y <= kShadow + 48) {
            Rename();
        }
        return 0;
    }

    case WM_RBUTTONUP: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ClientToScreen(hwnd_, &point);
        ShowMenu(point);
        return 0;
    }

    case WM_MOUSEWHEEL:
        ScrollBy(GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? -1 : 1);
        return 0;

    case WM_DPICHANGED:
        dpi_ = HIWORD(wparam);
        Layout();
        Render();
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd_, &paint);
        EndPaint(hwnd_, &paint);
        return 0;
    }

    case WM_CLOSE:
        DestroyWindow(hwnd_);
        return 0;

    case WM_DESTROY:
        if (drop_) {
            RevokeDragDrop(hwnd_);
            drop_->Release();
            drop_ = nullptr;
        }
        app_.NotifyGroupClosed(hwnd_);
        return 0;

    default:
        return DefWindowProcW(hwnd_, message, wparam, lparam);
    }
}
