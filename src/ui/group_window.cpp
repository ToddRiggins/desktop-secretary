#include "ui/group_window.h"

#include <commctrl.h>
#include <commoncontrols.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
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
constexpr int kCardW = 480;
constexpr int kCardH = 360;
constexpr int kRadius = 22;
constexpr int kHeaderH = 58;
constexpr int kCols = 4;
constexpr int kVisibleRows = 2;
constexpr int kMaxVisible = kCols * kVisibleRows;
constexpr int kIcon = 44;
constexpr int kCellH = 112;

constexpr UINT kMenuOpen = 1;
constexpr UINT kMenuCopyPath = 2;
constexpr UINT kMenuReveal = 3;
constexpr UINT kMenuRemove = 4;
constexpr UINT kMenuNewGroup = 5;
constexpr UINT kMenuCloseGroup = 6;
constexpr UINT kMenuExit = 7;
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
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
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

HICON GroupWindow::LoadItemIcon(const std::wstring& path) const {
    SHFILEINFOW info{};
    if (SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_SYSICONINDEX)) {
        IImageList* images = nullptr;
        if (SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE, __uuidof(IImageList),
                                     reinterpret_cast<void**>(&images))) &&
            images) {
            HICON icon = nullptr;
            if (SUCCEEDED(images->GetIcon(info.iIcon, ILD_TRANSPARENT, &icon)) && icon) {
                images->Release();
                return icon;
            }
            images->Release();
        }
    }

    SHFILEINFOW fallback{};
    if (SHGetFileInfoW(path.c_str(), 0, &fallback, sizeof(fallback),
                       SHGFI_ICON | SHGFI_LARGEICON)) {
        return fallback.hIcon;
    }
    return nullptr;
}

void GroupWindow::DestroyIcons() {
    for (Item& item : items_) {
        if (item.icon) {
            DestroyIcon(item.icon);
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
    if (items_[index].icon) DestroyIcon(items_[index].icon);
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

void GroupWindow::ScrollBy(int rows) {
    const int total_rows =
        (static_cast<int>(items_.size()) + kCols - 1) / kCols;
    const int max_start = std::max(0, total_rows - kVisibleRows);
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
        RectF empty_rect(card.X + 20, card.Y + kHeaderH, card.Width - 40,
                         card.Height - kHeaderH - 44);
        graphics.DrawString(L"Drop files or folders here", -1, &small_font, empty_rect, &center,
                             &muted_brush);
    } else {
        const int grid_top = kShadow + kHeaderH + 10;
        const int inner_width = kCardW - 40;
        const int cell_width = inner_width / kCols;

        for (int i = 0; i < shown; ++i) {
            Item& item = items_[start + i];
            const int column = i % kCols;
            const int row = i / kCols;
            const int cell_x = kShadow + 20 + column * cell_width;
            const int cell_y = grid_top + row * kCellH;
            RECT cell = {cell_x + 2, cell_y, cell_x + cell_width - 2, cell_y + 104};
            item.hit = cell;

            const BYTE alpha =
                static_cast<BYTE>((start + i == selected_) ? 56 : ((start + i == hovered_) ? 28 : 14));
            GraphicsPath tile_path;
            const RectF tile_rect(static_cast<REAL>(cell.left), static_cast<REAL>(cell.top),
                                  static_cast<REAL>(cell.right - cell.left), 102.0f);
            AddRoundRect(tile_path, tile_rect, 8.0f);
            SolidBrush tile_brush(Color(alpha, 255, 255, 255));
            graphics.FillPath(&tile_brush, &tile_path);

            if (item.icon) {
                Bitmap* icon = Bitmap::FromHICON(item.icon);
                if (icon) {
                    const int icon_x = cell_x + (cell_width - kIcon) / 2;
                    graphics.DrawImage(icon, RectF(static_cast<REAL>(icon_x),
                                                   static_cast<REAL>(cell_y + 8),
                                                   static_cast<REAL>(kIcon),
                                                   static_cast<REAL>(kIcon)));
                    delete icon;
                }
            }

            StringFormat label_format;
            label_format.SetAlignment(StringAlignmentCenter);
            label_format.SetTrimming(StringTrimmingEllipsisCharacter);
            label_format.SetFormatFlags(StringFormatFlagsNoWrap);
            RectF label(static_cast<REAL>(cell_x + 2), static_cast<REAL>(cell_y + 60),
                        static_cast<REAL>(cell_width - 4), 38.0f);
            graphics.DrawString(item.name.c_str(), -1, &item_font, label, &label_format,
                                &text_brush);
        }
    }

    graphics.DrawString(L"Files stay on the Desktop", -1, &footer_font,
                        PointF(card.X + 22, card.GetBottom() - 28), &muted_brush);

    if (count > kMaxVisible) {
        wchar_t range[64];
        swprintf_s(range, L"%d-%d of %d", start + 1, start + shown, count);
        StringFormat range_format;
        range_format.SetAlignment(StringAlignmentFar);
        RectF range_rect(card.X, card.GetBottom() - 29, card.Width - 22, 18);
        graphics.DrawString(range, -1, &footer_font, range_rect, &range_format, &muted_brush);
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
        if (dragging_) {
            dragging_ = false;
            ReleaseCapture();
            app_.Save();
        }
        return 0;

    case WM_CAPTURECHANGED:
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
        if (hit >= 0) OpenItem(hit);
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
