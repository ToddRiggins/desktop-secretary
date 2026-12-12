#include "app.h"

#include <commdlg.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <algorithm>
#include <cmath>
#include <cwchar>
#include <string>
#include <vector>

#include "core/app_paths.h"
#include "core/desktop.h"
#include "core/folder_cache.h"
#include "core/log.h"
#include "core/strings.h"
#include "core/version.h"
#include "ui/group_window.h"
#include "ui/menu_style.h"
#include "ui/settings_dialog.h"
#include "update/updater.h"

namespace {

struct FindWindowForProcess {
    DWORD process_id = 0;
    HWND window = nullptr;
};

BOOL CALLBACK FindProcessWindow(HWND window, LPARAM parameter) {
    auto* data = reinterpret_cast<FindWindowForProcess*>(parameter);
    DWORD process_id = 0;
    GetWindowThreadProcessId(window, &process_id);
    if (process_id != data->process_id || !IsWindowVisible(window) ||
        GetWindowTextLengthW(window) == 0) {
        return TRUE;
    }
    if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0) return TRUE;
    data->window = window;
    return FALSE;
}

std::wstring DefaultBrowserExecutable() {
    wchar_t path[2048] = {};
    DWORD size = static_cast<DWORD>(std::size(path));
    HRESULT result = AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_EXECUTABLE, L"http", L"open",
                                      path, &size);
    if (FAILED(result) || path[0] == L'\0') {
        size = static_cast<DWORD>(std::size(path));
        result = AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_EXECUTABLE, L".html", L"open",
                                   path, &size);
    }
    std::wstring executable = SUCCEEDED(result) ? path : L"";
    if (!executable.empty() && executable.front() == L'"') executable.erase(0, 1);
    if (!executable.empty() && executable.back() == L'"') executable.pop_back();
    return executable;
}

struct BrowserWindowSearch {
    std::wstring executable;
    HWND window = nullptr;
};

bool SameExecutable(const std::wstring& a, const std::wstring& b) {
    if (a.empty() || b.empty()) return false;
    if (_wcsicmp(a.c_str(), b.c_str()) == 0) return true;
    const size_t a_slash = a.find_last_of(L"\\/");
    const size_t b_slash = b.find_last_of(L"\\/");
    const wchar_t* a_name = a.c_str() + (a_slash == std::wstring::npos ? 0 : a_slash + 1);
    const wchar_t* b_name = b.c_str() + (b_slash == std::wstring::npos ? 0 : b_slash + 1);
    return _wcsicmp(a_name, b_name) == 0;
}

BOOL CALLBACK FindBrowserWindow(HWND window, LPARAM parameter) {
    auto* data = reinterpret_cast<BrowserWindowSearch*>(parameter);
    if (!IsWindowVisible(window) || GetWindowTextLengthW(window) == 0) return TRUE;
    if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0) return TRUE;

    DWORD process_id = 0;
    GetWindowThreadProcessId(window, &process_id);
    if (!process_id) return TRUE;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process_id);
    if (!process) return TRUE;
    wchar_t executable[2048] = {};
    DWORD size = static_cast<DWORD>(std::size(executable));
    const bool matched = QueryFullProcessImageNameW(process, 0, executable, &size) &&
                         SameExecutable(executable, data->executable);
    CloseHandle(process);
    if (!matched) return TRUE;
    data->window = window;
    return FALSE;
}

HWND FindExistingBrowserWindow() {
    std::wstring executable = DefaultBrowserExecutable();
    if (executable.empty()) return nullptr;
    BrowserWindowSearch search{executable, nullptr};
    EnumWindows(FindBrowserWindow, reinterpret_cast<LPARAM>(&search));
    return search.window;
}

void ActivateWindow(HWND window) {
    if (!window) return;
    ShowWindow(window, SW_RESTORE);
    const HWND foreground = GetForegroundWindow();
    const DWORD foreground_thread =
        foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const DWORD this_thread = GetCurrentThreadId();
    const bool attached = foreground_thread && foreground_thread != this_thread &&
                          AttachThreadInput(this_thread, foreground_thread, TRUE);
    SetForegroundWindow(window);
    if (attached) AttachThreadInput(this_thread, foreground_thread, FALSE);
}

void OpenShellTarget(HWND owner, const std::wstring& target) {
    if (target.empty()) return;

    // The groups are WS_EX_NOACTIVATE and intentionally avoid taking the
    // foreground, so Windows blocks their child launches from activating.
    // Briefly activate an off-screen normal window to hand this thread the
    // foreground state, then let the browser take over.
    HWND activation = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP,
                                      -32000, -32000, 1, 1, nullptr, nullptr,
                                      GetModuleHandleW(nullptr), nullptr);
    if (activation) {
        ShowWindow(activation, SW_SHOWNA);
        ActivateWindow(activation);
        // If the browser is already running, its window has to be foreground
        // before the shell hands it the new URL; otherwise the tab opens in a
        // background window.
        ActivateWindow(FindExistingBrowserWindow());
        AllowSetForegroundWindow(ASFW_ANY);
    }

    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.hwnd = owner;
    info.lpVerb = L"open";
    info.lpFile = target.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info)) {
        ShellExecuteW(owner, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (activation) DestroyWindow(activation);
        return;
    }
    if (!info.hProcess) {
        if (activation) DestroyWindow(activation);
        return;
    }

    const DWORD process_id = GetProcessId(info.hProcess);
    AllowSetForegroundWindow(process_id);
    WaitForInputIdle(info.hProcess, 1500);
    FindWindowForProcess found{process_id, nullptr};
    EnumWindows(FindProcessWindow, reinterpret_cast<LPARAM>(&found));
    if (found.window) {
        ShowWindow(found.window, SW_RESTORE);
        SetForegroundWindow(found.window);
    }
    CloseHandle(info.hProcess);
    if (activation) DestroyWindow(activation);
}

HRESULT CALLBACK AboutHyperlinkCallback(HWND owner, UINT notification, WPARAM,
                                        LPARAM lparam, LONG_PTR) {
    if (notification == TDN_HYPERLINK_CLICKED && lparam) {
        OpenShellTarget(owner, reinterpret_cast<LPCWSTR>(lparam));
    }
    return S_OK;
}

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kGroupClosedMessage = WM_APP + 2;
constexpr UINT kQuitMessage = WM_APP + 3;
constexpr UINT_PTR kTrayRetryTimer = 1;
constexpr UINT kTrayRetryDelayMs = 5000;
constexpr UINT_PTR kSaveTimer = 2;
constexpr UINT kSaveDelayMs = 300;

constexpr UINT kTrayExit = 1;
constexpr UINT kTraySettings = 2;
constexpr UINT kTrayDocumentation = 3;
constexpr UINT kTrayAbout = 4;
constexpr UINT kTrayCheckUpdates = 5;
constexpr UINT kTrayDiagnostics = 6;
constexpr UINT kTrayGroupFirst = 10000;
constexpr UINT kRestoreBackupMessage = WM_APP + 6;
constexpr UINT kRestoreLayoutMessage = WM_APP + 7;
constexpr int kPeekHotkey = 1;
constexpr int kQuickHideHotkey = 2;
// Keep the open/closed group ranges disjoint; 300/500 collided once 200
// groups were open.
constexpr UINT kGroupOpenFirst = 1000;
constexpr UINT kGroupClosedFirst = 2000;
constexpr UINT kGroupDeleteFirst = 4000;


HWND g_host_window = nullptr;

LRESULT CALLBACK MouseHookProc(int code, WPARAM wparam, LPARAM lparam) {
    if (code == HC_ACTION && g_host_window &&
        (wparam == WM_LBUTTONDOWN || wparam == WM_RBUTTONDOWN ||
         wparam == WM_MBUTTONDOWN || wparam == WM_XBUTTONDOWN)) {
        const auto* info = reinterpret_cast<const MSLLHOOKSTRUCT*>(lparam);
        HWND clicked = WindowFromPoint(info->pt);
        if (clicked) clicked = GetAncestor(clicked, GA_ROOT);
        PostMessageW(g_host_window, kSelectionOutsideMessage,
                     reinterpret_cast<WPARAM>(clicked), 0);
    }
    return CallNextHookEx(nullptr, code, wparam, lparam);
}

UINT TaskbarCreatedMessage() {
    static const UINT message = RegisterWindowMessageW(L"TaskbarCreated");
    return message;
}

void RemoveDevelopmentStartupEntry() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0,
                      KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return;
    }
    RegDeleteValueW(key, L"DesktopSecretaryDev");
    RegCloseKey(key);
}

bool FolderHasEntries(const std::wstring& folder) {
    if (folder.empty()) return false;
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW((folder + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return false;
    bool has_entries = false;
    do {
        if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) {
            continue;
        }
        has_entries = true;
        break;
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return has_entries;
}

bool IsEmptyRecoveredTab(const TabState& tab) {
    if (!tab.paths.empty()) return false;
    return tab.folder.empty() || !FolderHasEntries(tab.folder);
}

bool PruneEmptyRecoveredGroups(std::vector<GroupState>& groups) {
    bool changed = false;
    for (auto it = groups.begin(); it != groups.end();) {
        if (it->title != L"Recovered") {
            ++it;
            continue;
        }
        const size_t before = it->tabs.size();
        it->tabs.erase(std::remove_if(it->tabs.begin(), it->tabs.end(), IsEmptyRecoveredTab),
                       it->tabs.end());
        if (it->tabs.size() != before) changed = true;
        if (it->tabs.empty()) {
            it = groups.erase(it);
            changed = true;
            continue;
        }
        it->active_tab = std::clamp(it->active_tab, 0, static_cast<int>(it->tabs.size()) - 1);
        ++it;
    }
    return changed;
}


}  // namespace

App::App(HINSTANCE instance) : instance_(instance) {}

App::~App() {
    if (mouse_hook_) {
        UnhookWindowsHookEx(mouse_hook_);
        mouse_hook_ = nullptr;
    }
    if (host_ == g_host_window) g_host_window = nullptr;
    if (host_) {
        UnregisterHotKey(host_, kPeekHotkey);
        UnregisterHotKey(host_, kQuickHideHotkey);
    }
    RemoveTray();
    DestroySnapOverlay();
    for (std::unique_ptr<GroupWindow>& group : groups_) group->Destroy();
    groups_.clear();
    if (host_ && IsWindow(host_)) DestroyWindow(host_);
}

bool App::Init() {
    LogLine(L"starting " + std::wstring(AppDisplayName()));
    CleanupTempInstallers();
    RemoveDevelopmentStartupEntry();

    AppState state = LoadState();
    bool recovered_from_backup = false;
    const std::wstring state_path = StateFilePath();
    if (state.groups.empty() && state.closed_groups.empty() && !state_path.empty() &&
        GetFileAttributesW(state_path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        const AppState backup = LoadStateFromFile(StateBackupPath());
        if (!backup.groups.empty() || !backup.closed_groups.empty()) {
            const int answer = MessageBoxW(
                nullptr,
                L"Desktop Secretary could not read its saved layout.\n\n"
                L"Restore the previous automatic backup? Choosing No starts with a fresh "
                L"layout; the unreadable state file is left in place for diagnostics.",
                L"Desktop Secretary", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON1);
            if (answer == IDYES) {
                state = backup;
                recovered_from_backup = true;
                LogLine(L"recovered state from automatic backup");
            } else {
                LogLine(L"state recovery declined; starting with empty layout");
            }
        } else {
            MessageBoxW(nullptr,
                        L"Desktop Secretary could not read its saved layout and no automatic "
                        L"backup is available.\n\nStarting with a fresh layout. The previous "
                        L"state file is left in place; use Diagnostics to inspect the log.",
                        L"Desktop Secretary", MB_OK | MB_ICONWARNING);
            LogLine(L"state unreadable; no backup available");
        }
    }
    const bool pruned_recovered = PruneEmptyRecoveredGroups(state.groups);
    if (pruned_recovered) LogLine(L"pruned empty auto-recovered tabs");

    user_scale_ = std::clamp(state.scale, 0.8f, 1.5f);
    snap_enabled_ = state.snap;
    snap_gap_ = std::clamp(state.snap_gap, 0, 48);
    status_bar_visible_ = state.status_bar;
    closed_groups_ = std::move(state.closed_groups);
    ignored_folders_ = std::move(state.ignored_folders);

    if (!CreateHost()) return false;
    g_host_window = host_;
    mouse_hook_ = SetWindowsHookExW(WH_MOUSE_LL, MouseHookProc, GetModuleHandleW(nullptr), 0);
    AddTray();

    bool created_default = false;
    if (state.groups.empty() && (closed_groups_.empty() || pruned_recovered)) {
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        GroupState group;
        group.title = L"Desktop";
        TabState tab;
        tab.title = L"Desktop";
        group.tabs.push_back(std::move(tab));
        group.active_tab = 0;
        group.x = work.right - static_cast<int>(std::lround(600.0 * user_scale_)) - 60;
        group.y = work.top + 120;
        state.groups.push_back(std::move(group));
        created_default = true;
    }

    for (GroupState& group : state.groups) {
        CreateGroup(std::move(group));
    }

    if (groups_.empty() && closed_groups_.empty()) {
        GroupState group;
        group.title = L"Desktop";
        TabState tab;
        tab.title = L"Desktop";
        group.tabs.push_back(std::move(tab));
        group.active_tab = 0;
        group.x = 120;
        group.y = 120;
        CreateGroup(std::move(group));
        created_default = true;
    }

    const bool recovered = RecoverOrphanedTabs();
    if (groups_.empty() && closed_groups_.empty()) return false;

    bool needs_save = created_default || recovered || recovered_from_backup || pruned_recovered;
    for (const std::unique_ptr<GroupWindow>& group : groups_) {
        if (group->needs_save()) needs_save = true;
    }
    if (needs_save) Save();
    StartAutomaticUpdateCheck(host_);
    return true;
}

int App::Run() {
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}

LRESULT CALLBACK App::HostProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    App* self = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<App*>(create->lpCreateParams);
        self->host_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) return self->HandleHost(message, wparam, lparam);
    return DefWindowProcW(window, message, wparam, lparam);
}

bool App::CreateHost() {
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = HostProc;
    window_class.hInstance = instance_;
    window_class.lpszClassName = kHostWindowClass;
    if (!RegisterClassExW(&window_class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    host_ = CreateWindowExW(0, kHostWindowClass, AppDisplayName(), WS_POPUP, 0, 0, 0, 0,
                            nullptr, nullptr, instance_, this);
    if (!host_) host_ = nullptr;
    if (host_) {
        RegisterHotKey(host_, kPeekHotkey, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'P');
        RegisterHotKey(host_, kQuickHideHotkey, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'H');
    }
    return host_ != nullptr;
}

void App::AddTray() {
    if (!host_) return;
    tray_.cbSize = sizeof(tray_);
    tray_.hWnd = host_;
    tray_.uID = 1;
    tray_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    tray_.uCallbackMessage = kTrayMessage;
    tray_.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(1));
    wcscpy_s(tray_.szTip, AppDisplayName());
    tray_added_ = Shell_NotifyIconW(NIM_ADD, &tray_) != FALSE;
    if (tray_added_) {
        KillTimer(host_, kTrayRetryTimer);
        NOTIFYICONDATAW version = tray_;
        version.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &version);
    } else {
        SetTimer(host_, kTrayRetryTimer, kTrayRetryDelayMs, nullptr);
    }
}

void App::RemoveTray() {
    if (host_) KillTimer(host_, kTrayRetryTimer);
    if (tray_added_) {
        Shell_NotifyIconW(NIM_DELETE, &tray_);
        tray_added_ = false;
    }
}

struct TrayMenuItem {
    enum class Kind { Group, Command, Separator };
    Kind kind = Kind::Command;
    std::wstring label;
    uint32_t color = 0;
    bool visible = false;
    bool open = false;
    size_t index = 0;
    UINT command = 0;
    bool enabled = true;
};

std::wstring GroupNameFromState(const GroupState& group) {
    std::wstring label;
    for (const TabState& tab : group.tabs) {
        if (tab.title.empty()) continue;
        if (!label.empty()) label += L" · ";
        label += tab.title;
    }
    if (label.empty()) label = group.title.empty() ? L"Group" : group.title;
    return label;
}

uint32_t GroupColorFromState(const GroupState& group) {
    if (group.tabs.empty()) return 0;
    int active = group.active_tab;
    if (active < 0 || active >= static_cast<int>(group.tabs.size())) active = 0;
    return group.tabs[static_cast<size_t>(active)].color;
}

int MenuScale(HWND window) {
    UINT dpi = window ? GetDpiForWindow(window) : 96;
    if (!dpi) dpi = 96;
    return static_cast<int>(std::lround(static_cast<double>(dpi) / 96.0));
}

void MeasureTrayMenuItem(HWND window, MEASUREITEMSTRUCT* measure) {
    RemovePopupMenuBorder();
    const auto* entry = reinterpret_cast<const TrayMenuItem*>(measure->itemData);
    if (!entry) return;
    const int scale = MenuScale(window);
    if (entry->kind == TrayMenuItem::Kind::Separator) {
        measure->itemWidth = static_cast<UINT>(scale * 220);
        measure->itemHeight = static_cast<UINT>(scale * 8);
        return;
    }
    HDC dc = GetDC(window);
    HGDIOBJ old_font = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    SIZE text{};
    GetTextExtentPoint32W(dc, entry->label.c_str(),
                          static_cast<int>(entry->label.size()), &text);
    SelectObject(dc, old_font);
    ReleaseDC(window, dc);
    const int extra = entry->kind == TrayMenuItem::Kind::Group ? 44 : 24;
    const int width = std::clamp(static_cast<int>(text.cx) + scale * extra, scale * 220,
                                 scale * 460);
    measure->itemWidth = static_cast<UINT>(width);
    measure->itemHeight = static_cast<UINT>(scale * (entry->kind == TrayMenuItem::Kind::Group
                                                        ? 30
                                                        : 28));
}

void DrawTrayMenuItem(HWND window, const DRAWITEMSTRUCT& item) {
    const auto* entry = reinterpret_cast<const TrayMenuItem*>(item.itemData);
    if (!entry) return;
    const int scale = MenuScale(window);
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    const bool disabled = !entry->enabled || (item.itemState & ODS_GRAYED) != 0;

    HBRUSH background = CreateSolidBrush(selected ? RGB(58, 58, 58) : RGB(32, 32, 32));
    FillRect(item.hDC, &item.rcItem, background);
    DeleteObject(background);

    if (entry->kind == TrayMenuItem::Kind::Separator) {
        HPEN line = CreatePen(PS_SOLID, std::max(1, scale), RGB(70, 70, 70));
        HGDIOBJ old_pen = SelectObject(item.hDC, line);
        const int y = (item.rcItem.top + item.rcItem.bottom) / 2;
        MoveToEx(item.hDC, item.rcItem.left + scale * 8, y, nullptr);
        LineTo(item.hDC, item.rcItem.right - scale * 8, y);
        SelectObject(item.hDC, old_pen);
        DeleteObject(line);
        return;
    }

    if (entry->kind == TrayMenuItem::Kind::Command) {
        RECT text_rect = item.rcItem;
        text_rect.left += scale * 12;
        text_rect.right -= scale * 12;
        SetBkMode(item.hDC, TRANSPARENT);
        SetTextColor(item.hDC, disabled ? RGB(130, 130, 130) : RGB(240, 240, 240));
        HGDIOBJ old_font = SelectObject(item.hDC, GetStockObject(DEFAULT_GUI_FONT));
        DrawTextW(item.hDC, entry->label.c_str(), -1, &text_rect,
                  DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(item.hDC, old_font);
        return;
    }

    uint32_t rgb = entry->color & 0xFFFFFFu;
    const bool colored = entry->color != 0;
    BYTE red = static_cast<BYTE>((rgb >> 16) & 0xFF);
    BYTE green = static_cast<BYTE>((rgb >> 8) & 0xFF);
    BYTE blue = static_cast<BYTE>(rgb & 0xFF);
    if (!colored) {
        red = entry->visible ? 58 : 45;
        green = entry->visible ? 60 : 46;
        blue = entry->visible ? 65 : 50;
    } else if (!entry->visible) {
        red = static_cast<BYTE>(red * 55 / 100);
        green = static_cast<BYTE>(green * 55 / 100);
        blue = static_cast<BYTE>(blue * 55 / 100);
    }

    RECT pill = item.rcItem;
    InflateRect(&pill, -scale * 5, -scale * 3);
    HBRUSH fill = CreateSolidBrush(RGB(red, green, blue));
    HGDIOBJ old_brush = SelectObject(item.hDC, fill);
    HGDIOBJ old_pen = SelectObject(item.hDC, GetStockObject(NULL_PEN));
    RoundRect(item.hDC, pill.left, pill.top, pill.right, pill.bottom,
              scale * 10, scale * 10);
    SelectObject(item.hDC, old_pen);
    SelectObject(item.hDC, old_brush);
    DeleteObject(fill);

    const int luminance = (red * 299 + green * 587 + blue * 114) / 1000;
    COLORREF text_color = RGB(245, 245, 245);
    if (!entry->visible) {
        text_color = RGB(165, 165, 165);
    } else if (luminance > 155) {
        text_color = RGB(22, 22, 22);
    }

    RECT text_rect = pill;
    text_rect.left += scale * 10;
    text_rect.right -= scale * 10;
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, text_color);
    HGDIOBJ old_font = SelectObject(item.hDC, GetStockObject(DEFAULT_GUI_FONT));
    DrawTextW(item.hDC, entry->label.c_str(), -1, &text_rect,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(item.hDC, old_font);
}

void App::ShowTrayMenu() {
    std::vector<TrayMenuItem> items;
    items.reserve(groups_.size() + closed_groups_.size() + 7);
    for (size_t i = 0; i < groups_.size(); ++i) {
        TrayMenuItem entry;
        entry.kind = TrayMenuItem::Kind::Group;
        entry.label = groups_[i]->display_name();
        entry.color = groups_[i]->current_tab_color();
        entry.visible = IsWindowVisible(groups_[i]->hwnd()) != FALSE;
        entry.open = true;
        entry.index = i;
        items.push_back(std::move(entry));
    }
    for (size_t i = 0; i < closed_groups_.size(); ++i) {
        TrayMenuItem entry;
        entry.kind = TrayMenuItem::Kind::Group;
        entry.label = GroupNameFromState(closed_groups_[i]);
        entry.color = GroupColorFromState(closed_groups_[i]);
        entry.visible = false;
        entry.open = false;
        entry.index = i;
        items.push_back(std::move(entry));
    }
    std::stable_sort(items.begin(), items.end(),
                     [](const TrayMenuItem& a, const TrayMenuItem& b) {
                         return CompareStringOrdinal(a.label.c_str(), -1, b.label.c_str(), -1,
                                                     TRUE) == CSTR_LESS_THAN;
                     });
    const size_t group_count = items.size();

    if (group_count == 0) {
        TrayMenuItem entry;
        entry.label = L"No groups";
        entry.enabled = false;
        items.push_back(std::move(entry));
    }
    const auto append_separator = [&items] {
        TrayMenuItem entry;
        entry.kind = TrayMenuItem::Kind::Separator;
        items.push_back(std::move(entry));
    };
    const auto append_command = [&items](const wchar_t* label, UINT command) {
        TrayMenuItem entry;
        entry.label = label;
        entry.command = command;
        items.push_back(std::move(entry));
    };
    append_separator();
    append_command(L"Settings...", kTraySettings);
    append_command(L"Documentation", kTrayDocumentation);
    append_command(L"About Desktop Secretary", kTrayAbout);
    append_command(L"Check for updates...", kTrayCheckUpdates);
    append_command(L"Diagnostics...", kTrayDiagnostics);
    append_separator();
    append_command(L"Exit Desktop Secretary", kTrayExit);

    HMENU menu = CreatePopupMenu();
    for (size_t i = 0; i < items.size(); ++i) {
        const TrayMenuItem& entry = items[i];
        const UINT id = entry.kind == TrayMenuItem::Kind::Group
                            ? kTrayGroupFirst + static_cast<UINT>(i)
                            : entry.command;
        AppendMenuW(menu, MF_OWNERDRAW | (entry.enabled ? 0 : MF_GRAYED), id,
                    reinterpret_cast<LPCWSTR>(&entry));
    }
    HBRUSH menu_background = CreateSolidBrush(RGB(32, 32, 32));
    MENUINFO menu_info{};
    menu_info.cbSize = sizeof(menu_info);
    menu_info.fMask = MIM_BACKGROUND;
    menu_info.hbrBack = menu_background;
    SetMenuInfo(menu, &menu_info);

    POINT point{};
    GetCursorPos(&point);
    SetForegroundWindow(host_);
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y,
                                        0, host_, nullptr);
    DestroyMenu(menu);
    DeleteObject(menu_background);
    PostMessageW(host_, WM_NULL, 0, 0);

    if (command >= kTrayGroupFirst &&
        command < kTrayGroupFirst + static_cast<UINT>(group_count)) {
        const TrayMenuItem& entry = items[command - kTrayGroupFirst];
        if (!entry.open) {
            ReopenGroup(entry.index);
        } else if (!entry.visible) {
            ShowGroupOnly(entry.index);
        } else if (entry.index < groups_.size()) {
            PostMessageW(groups_[entry.index]->hwnd(), WM_CLOSE, 0, 0);
        }
    } else if (command == kTraySettings) {
        ShowSettings(host_);
    } else if (command == kTrayDocumentation) {
        ShowDocumentation(host_);
    } else if (command == kTrayAbout) {
        ShowAbout(host_);
    } else if (command == kTrayCheckUpdates) {
        CheckForUpdates(host_);
    } else if (command == kTrayDiagnostics) {
        ShowDiagnosticsMenu(host_);
    } else if (command == kTrayExit) {
        RequestQuit();
    }
}

void App::ShowAll() {
    SetPeek(false);
    SetQuickHidden(false);
    for (const std::unique_ptr<GroupWindow>& group : groups_) group->Show();
}

void App::ShowGroupOnly(size_t index) {
    if (index >= groups_.size()) return;
    quick_hidden_ = false;
    for (size_t i = 0; i < groups_.size(); ++i) {
        groups_[i]->SetQuickHidden(i != index);
    }
    groups_[index]->Show();
}

void App::ShowGroup(size_t index) {
    if (index >= groups_.size()) return;
    SetQuickHidden(false);
    groups_[index]->Show();
}

void App::SetQuickHidden(bool hidden) {
    if (quick_hidden_ == hidden) return;
    if (hidden) SetPeek(false);
    quick_hidden_ = hidden;
    for (const std::unique_ptr<GroupWindow>& group : groups_) group->SetQuickHidden(hidden);
}

void App::SetPeek(bool active) {
    if (peek_active_ == active) return;
    peek_active_ = active;
    for (const std::unique_ptr<GroupWindow>& group : groups_) group->SetPeek(active);
}

void App::ToggleQuickHide() {
    if (groups_.empty()) return;
    SetQuickHidden(!quick_hidden_);
}

void App::TogglePeek() {
    if (groups_.empty() || quick_hidden_) return;
    SetPeek(!peek_active_);
}

void App::ReopenGroup(size_t index) {
    if (index >= closed_groups_.size()) return;
    GroupState state = closed_groups_[index];
    if (!CreateGroup(std::move(state))) return;
    closed_groups_.erase(closed_groups_.begin() + static_cast<ptrdiff_t>(index));
    Save();
}

void App::DeleteClosedGroup(size_t index) {
    if (index >= closed_groups_.size()) return;
    if (MessageBoxW(host_,
                    L"Permanently remove this hidden group from Desktop Secretary?\n\n"
                    L"Its tab folders and files will remain on disk.",
                    L"Desktop Secretary",
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
        return;
    }
    const GroupState& group = closed_groups_[index];
    const auto remember = [this](const std::wstring& folder) {
        if (folder.empty()) return;
        for (const std::wstring& known : ignored_folders_) {
            if (SamePath(known, folder)) return;
        }
        ignored_folders_.push_back(folder);
    };
    for (const TabState& tab : group.tabs) remember(tab.folder);
    for (const TabState& tab : group.closed_tabs) remember(tab.folder);

    closed_groups_.erase(closed_groups_.begin() + static_cast<ptrdiff_t>(index));
    Save();
}

bool App::RecoverOrphanedTabs() {
    const std::wstring local = LocalAppDataFolder();
    if (local.empty()) return false;
    const std::wstring root = local + L"\\Groups";
    if (!IsDirectory(root)) return false;

    std::vector<std::wstring> known = ignored_folders_;
    const auto remember = [&known](const std::wstring& folder) {
        if (folder.empty()) return;
        for (const std::wstring& item : known) {
            if (SamePath(item, folder)) return;
        }
        known.push_back(folder);
    };
    for (const GroupState& group : closed_groups_) {
        for (const TabState& tab : group.tabs) remember(tab.folder);
        for (const TabState& tab : group.closed_tabs) remember(tab.folder);
    }
    for (const std::unique_ptr<GroupWindow>& group : groups_) {
        if (!group->hwnd() || !IsWindow(group->hwnd())) continue;
        GroupState captured;
        group->Capture(captured);
        for (const TabState& tab : captured.tabs) remember(tab.folder);
        for (const TabState& tab : captured.closed_tabs) remember(tab.folder);
    }

    std::vector<std::wstring> orphans;
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW((root + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return false;
    do {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
        if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) {
            continue;
        }
        const std::wstring folder = root + L"\\" + data.cFileName;
        if (!FolderHasEntries(folder)) continue;
        bool is_known = false;
        for (const std::wstring& item : known) {
            if (SamePath(item, folder)) {
                is_known = true;
                break;
            }
        }
        if (!is_known) orphans.push_back(folder);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    if (orphans.empty()) return false;

    std::sort(orphans.begin(), orphans.end(), [](const std::wstring& a, const std::wstring& b) {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    GroupState group;
    group.title = L"Recovered";
    group.x = work.left + 160 + static_cast<int>(groups_.size()) * 36;
    group.y = work.top + 140 + static_cast<int>(groups_.size()) * 36;
    group.active_tab = 0;
    for (size_t i = 0; i < orphans.size(); ++i) {
        TabState tab;
        tab.title = L"Recovered " + std::to_wstring(i + 1);
        tab.folder = orphans[i];
        group.tabs.push_back(std::move(tab));
    }
    if (!CreateGroup(std::move(group))) return false;
    return true;
}

void App::AppendGroupsMenu(HMENU menu, HWND exclude) const {
    HMENU groups = CreatePopupMenu();
    bool any = false;

    for (size_t i = 0; i < groups_.size(); ++i) {
        if (groups_[i]->hwnd() == exclude) continue;
        std::wstring label = groups_[i]->display_name();
        AppendMenuW(groups, MF_STRING, kGroupOpenFirst + static_cast<UINT>(i), label.c_str());
        any = true;
    }

    if (any && !closed_groups_.empty()) AppendMenuW(groups, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < closed_groups_.size(); ++i) {
        std::wstring label;
        for (const TabState& tab : closed_groups_[i].tabs) {
            if (tab.title.empty()) continue;
            if (!label.empty()) label += L" · ";
            label += tab.title;
        }
        if (label.empty()) {
            label = closed_groups_[i].title.empty() ? L"Group" : closed_groups_[i].title;
        }
        label += L" (closed)";
        AppendMenuW(groups, MF_STRING, kGroupClosedFirst + static_cast<UINT>(i),
                    label.c_str());
        any = true;
    }

    if (!closed_groups_.empty()) {
        HMENU deletes = CreatePopupMenu();
        for (size_t i = 0; i < closed_groups_.size(); ++i) {
            std::wstring label;
            for (const TabState& tab : closed_groups_[i].tabs) {
                if (tab.title.empty()) continue;
                if (!label.empty()) label += L" · ";
                label += tab.title;
            }
            if (label.empty()) {
                label = closed_groups_[i].title.empty() ? L"Group" : closed_groups_[i].title;
            }
            AppendMenuW(deletes, MF_STRING, kGroupDeleteFirst + static_cast<UINT>(i),
                        label.c_str());
        }
        AppendMenuW(groups, MF_POPUP, reinterpret_cast<UINT_PTR>(deletes),
                    L"Delete hidden group");
    }

    if (!any) {
        AppendMenuW(groups, MF_STRING | MF_GRAYED, 0,
                    exclude ? L"No other groups" : L"No groups");
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(groups), L"Groups");
}

bool App::HandleGroupsMenuCommand(UINT command) {
    if (command >= kGroupOpenFirst && command < kGroupOpenFirst + groups_.size()) {
        ShowGroup(command - kGroupOpenFirst);
        return true;
    }
    if (command >= kGroupClosedFirst && command < kGroupClosedFirst + closed_groups_.size()) {
        ReopenGroup(command - kGroupClosedFirst);
        return true;
    }
    if (command >= kGroupDeleteFirst &&
        command < kGroupDeleteFirst + closed_groups_.size()) {
        DeleteClosedGroup(command - kGroupDeleteFirst);
        return true;
    }
    return false;
}

GroupWindow* App::CreateGroup(GroupState state) {
    auto group = std::make_unique<GroupWindow>(*this, std::move(state));
    if (!group->Create(instance_)) return nullptr;
    group->SetStatusBarVisible(status_bar_visible_);
    group->Show();
    groups_.push_back(std::move(group));
    return groups_.back().get();
}

void App::NewGroup() {
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);

    GroupState state;
    state.title = L"Group " + std::to_wstring(groups_.size() + 1);
    TabState tab;
    tab.title = state.title;
    state.tabs.push_back(std::move(tab));
    state.active_tab = 0;
    state.x = work.left + 140 + static_cast<int>(groups_.size()) * 36;
    state.y = work.top + 140 + static_cast<int>(groups_.size()) * 36;
    if (CreateGroup(std::move(state))) Save();
}

void App::SetUserScale(float scale) {
    const float clamped = std::clamp(scale, 0.8f, 1.5f);
    if (std::fabs(clamped - user_scale_) < 0.001f) return;
    user_scale_ = clamped;
    for (std::unique_ptr<GroupWindow>& group : groups_) {
        group->ApplyUserScale(user_scale_);
    }
    Save();
}

void App::SetSnapEnabled(bool enabled) {
    if (snap_enabled_ == enabled) return;
    snap_enabled_ = enabled;
    Save();
}

void App::SetSnapGap(int gap) {
    const int clamped = std::clamp(gap, 0, 48);
    if (clamped == snap_gap_) return;
    snap_gap_ = clamped;
    Save();
}

void App::SetStatusBarVisible(bool visible) {
    if (status_bar_visible_ == visible) return;
    status_bar_visible_ = visible;
    for (const std::unique_ptr<GroupWindow>& group : groups_) {
        group->SetStatusBarVisible(visible);
    }
    Save();
}

void App::ApplyState(AppState state) {
    for (std::unique_ptr<GroupWindow>& group : groups_) group->Destroy();
    groups_.clear();

    user_scale_ = std::clamp(state.scale, 0.8f, 1.5f);
    snap_enabled_ = state.snap;
    snap_gap_ = std::clamp(state.snap_gap, 0, 48);
    status_bar_visible_ = state.status_bar;
    closed_groups_ = std::move(state.closed_groups);
    ignored_folders_ = std::move(state.ignored_folders);

    for (GroupState& group : state.groups) {
        CreateGroup(std::move(group));
    }
    Save();
}

void App::SaveLayoutSnapshot() {
    const std::wstring path = LayoutSnapshotPath();
    if (path.empty() || !SaveStateToFile(path, BuildState())) {
        MessageBoxW(host_, L"Could not save the layout snapshot.", L"Desktop Secretary",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    LogLine(L"layout snapshot saved");
    MessageBoxW(host_, L"Layout snapshot saved.", L"Desktop Secretary",
                MB_OK | MB_ICONINFORMATION);
}

void App::RestoreLayoutSnapshot() {
    const std::wstring path = LayoutSnapshotPath();
    const AppState snapshot = LoadStateFromFile(path);
    if (snapshot.groups.empty() && snapshot.closed_groups.empty()) {
        MessageBoxW(host_, L"No layout snapshot is available.", L"Desktop Secretary",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (MessageBoxW(host_, L"Restore the saved layout snapshot?",
                    L"Desktop Secretary", MB_YESNO | MB_ICONQUESTION) != IDYES) {
        return;
    }
    SaveStateToFile(path + L".before", BuildState());
    ApplyState(snapshot);
    LogLine(L"layout snapshot restored");
}

void App::RestoreStateBackup() {
    const AppState backup = LoadStateFromFile(StateBackupPath());
    if (backup.groups.empty() && backup.closed_groups.empty()) {
        MessageBoxW(host_, L"No automatic state backup is available.", L"Desktop Secretary",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (MessageBoxW(host_,
                    L"Restore the automatic state backup? The current state will be replaced.",
                    L"Desktop Secretary", MB_YESNO | MB_ICONWARNING) != IDYES) {
        return;
    }
    SaveStateToFile(StateFilePath() + L".before-restore", BuildState());
    ApplyState(backup);
    LogLine(L"automatic state backup restored");
}

void App::ExportState() {
    wchar_t path[MAX_PATH] = L"DesktopSecretary-state.ini";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = host_;
    dialog.lpstrFilter = L"Desktop Secretary state (*.ini)\0*.ini\0All files (*.*)\0*.*\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrDefExt = L"ini";
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    if (!GetSaveFileNameW(&dialog)) return;
    if (!SaveStateToFile(path, BuildState())) {
        MessageBoxW(host_, L"Could not export the state file.", L"Desktop Secretary",
                    MB_OK | MB_ICONWARNING);
    } else {
        LogLine(L"state exported");
    }
}

void App::ShowDiagnosticsMenu(HWND owner) {
    constexpr UINT kOpenLog = 1;
    constexpr UINT kExport = 2;
    constexpr UINT kRestoreBackup = 3;
    constexpr UINT kSaveLayout = 4;
    constexpr UINT kRestoreLayout = 5;
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kOpenLog, L"Open log folder");
    AppendMenuW(menu, MF_STRING, kExport, L"Export state...");
    AppendMenuW(menu, MF_STRING, kRestoreBackup, L"Restore automatic backup...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kSaveLayout, L"Save layout snapshot");
    AppendMenuW(menu, MF_STRING, kRestoreLayout, L"Restore layout snapshot...");

    POINT point{};
    GetCursorPos(&point);
    SetForegroundWindow(owner);
    const UINT command =
        TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, owner,
                       nullptr);
    DestroyMenu(menu);
    switch (command) {
    case kOpenLog:
        OpenLogFolder(owner);
        break;
    case kExport:
        ExportState();
        break;
    case kRestoreBackup:
        PostMessageW(host_, kRestoreBackupMessage, 0, 0);
        break;
    case kSaveLayout:
        SaveLayoutSnapshot();
        break;
    case kRestoreLayout:
        PostMessageW(host_, kRestoreLayoutMessage, 0, 0);
        break;
    default:
        break;
    }
}

POINT App::SnapGroupPosition(GroupWindow& moving, int left, int top) {
    POINT result{left, top};
    if (!snap_enabled_ || !moving.hwnd()) {
        HideSnapGuides();
        return result;
    }

    RECT window{};
    if (!GetWindowRect(moving.hwnd(), &window)) {
        HideSnapGuides();
        return result;
    }
    const RECT card = moving.CardRect();
    if (card.right <= card.left || card.bottom <= card.top) {
        HideSnapGuides();
        return result;
    }

    const int shadow = card.left - window.left;
    const int card_width = card.right - card.left;
    const int card_height = card.bottom - card.top;
    const int card_left = left + shadow;
    const int card_top = top + shadow;
    const int threshold = std::max(1, (shadow * 12 + 14) / 28);
    const int gap = std::max(0, snap_gap_);

    const RECT proposed{left, top, left + (window.right - window.left),
                        top + (window.bottom - window.top)};
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    const bool have_work =
        GetMonitorInfoW(MonitorFromRect(&proposed, MONITOR_DEFAULTTONEAREST), &monitor) != FALSE;

    int best_x = threshold + 1;
    int best_y = threshold + 1;
    int snapped_left = card_left;
    int snapped_top = card_top;
    int guide_x = card_left;
    int guide_y = card_top;
    bool have_x = false;
    bool have_y = false;
    const auto abs_value = [](int value) { return value < 0 ? -value : value; };
    const auto consider_x = [&](int candidate, int guide) {
        const int delta = candidate - card_left;
        if (abs_value(delta) <= threshold && abs_value(delta) < abs_value(best_x)) {
            best_x = delta;
            snapped_left = candidate;
            guide_x = guide;
            have_x = true;
        }
    };
    const auto consider_y = [&](int candidate, int guide) {
        const int delta = candidate - card_top;
        if (abs_value(delta) <= threshold && abs_value(delta) < abs_value(best_y)) {
            best_y = delta;
            snapped_top = candidate;
            guide_y = guide;
            have_y = true;
        }
    };

    if (have_work) {
        consider_x(monitor.rcWork.left + gap, monitor.rcWork.left);
        consider_x(monitor.rcWork.right - card_width - gap, monitor.rcWork.right);
        consider_y(monitor.rcWork.top + gap, monitor.rcWork.top);
        consider_y(monitor.rcWork.bottom - card_height - gap, monitor.rcWork.bottom);
    }

    const auto consider_other = [&](const RECT& other) {
        if (other.right <= other.left || other.bottom <= other.top) return;
        consider_x(other.left, other.left);
        consider_x(other.right - card_width, other.right);
        consider_x(other.left - card_width - gap, other.left - gap);
        consider_x(other.right + gap, other.right + gap);
        consider_y(other.top, other.top);
        consider_y(other.bottom - card_height, other.bottom);
        consider_y(other.top - card_height - gap, other.top - gap);
        consider_y(other.bottom + gap, other.bottom + gap);
    };

    if (drag_cards_valid_) {
        for (const DragCard& entry : drag_cards_) {
            if (entry.hwnd == moving.hwnd()) continue;
            consider_other(entry.card);
        }
    } else {
        for (const std::unique_ptr<GroupWindow>& group : groups_) {
            if (group.get() == &moving || !group->hwnd() ||
                !IsWindowVisible(group->hwnd())) {
                continue;
            }
            consider_other(group->CardRect());
        }
    }

    if (have_x) result.x = snapped_left - shadow;
    if (have_y) result.y = snapped_top - shadow;

    std::vector<RECT> guides;
    if (have_work) {
        if (have_x) {
            guides.push_back(RECT{guide_x, monitor.rcWork.top, guide_x + 1,
                                  monitor.rcWork.bottom});
        }
        if (have_y) {
            guides.push_back(RECT{monitor.rcWork.left, guide_y, monitor.rcWork.right,
                                  guide_y + 1});
        }
    }
    if (guides.empty()) {
        HideSnapGuides();
    } else {
        ShowSnapGuides(guides);
    }
    return result;
}

RECT App::SnapGroupResize(GroupWindow& resizing, RECT window, bool left, bool right,
                              bool top, bool bottom, int min_w, int min_h) {
    if (!snap_enabled_ || !resizing.hwnd() ||
        (GetKeyState(VK_SHIFT) & 0x8000) != 0) {
        HideSnapGuides();
        return window;
    }

    RECT current_window{};
    if (!GetWindowRect(resizing.hwnd(), &current_window)) {
        HideSnapGuides();
        return window;
    }
    const RECT current_card = resizing.CardRect();
    const int shadow = current_card.left - current_window.left;
    if (shadow < 0 || current_card.right <= current_card.left ||
        current_card.bottom <= current_card.top) {
        HideSnapGuides();
        return window;
    }

    int card_left = window.left + shadow;
    int card_top = window.top + shadow;
    int card_right = window.right - shadow;
    int card_bottom = window.bottom - shadow;
    if (card_right <= card_left || card_bottom <= card_top) {
        HideSnapGuides();
        return window;
    }

    const int threshold = std::max(1, (shadow * 12 + 14) / 28);
    const int gap = std::max(0, snap_gap_);
    RECT proposed{card_left, card_top, card_right, card_bottom};
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    const bool have_work =
        GetMonitorInfoW(MonitorFromRect(&proposed, MONITOR_DEFAULTTONEAREST), &monitor) != FALSE;

    int best_left = threshold + 1;
    int best_right = threshold + 1;
    int best_top = threshold + 1;
    int best_bottom = threshold + 1;
    int guide_left = 0;
    int guide_right = 0;
    int guide_top = 0;
    int guide_bottom = 0;
    bool found_left = false;
    bool found_right = false;
    bool found_top = false;
    bool found_bottom = false;
    const auto abs_value = [](int value) { return value < 0 ? -value : value; };

    const auto consider_left = [&](int candidate) {
        if (!left) return;
        const int delta = candidate - card_left;
        if (abs_value(delta) <= threshold && abs_value(delta) < abs_value(best_left)) {
            best_left = delta;
            guide_left = candidate;
            found_left = true;
        }
    };
    const auto consider_right = [&](int candidate) {
        if (!right) return;
        const int delta = candidate - card_right;
        if (abs_value(delta) <= threshold && abs_value(delta) < abs_value(best_right)) {
            best_right = delta;
            guide_right = candidate;
            found_right = true;
        }
    };
    const auto consider_top = [&](int candidate) {
        if (!top) return;
        const int delta = candidate - card_top;
        if (abs_value(delta) <= threshold && abs_value(delta) < abs_value(best_top)) {
            best_top = delta;
            guide_top = candidate;
            found_top = true;
        }
    };
    const auto consider_bottom = [&](int candidate) {
        if (!bottom) return;
        const int delta = candidate - card_bottom;
        if (abs_value(delta) <= threshold && abs_value(delta) < abs_value(best_bottom)) {
            best_bottom = delta;
            guide_bottom = candidate;
            found_bottom = true;
        }
    };

    const auto consider_card = [&](const RECT& other) {
        if (other.right <= other.left || other.bottom <= other.top) return;
        consider_left(other.left);
        consider_left(other.right + gap);
        consider_right(other.right);
        consider_right(other.left - gap);
        consider_top(other.top);
        consider_top(other.bottom + gap);
        consider_bottom(other.bottom);
        consider_bottom(other.top - gap);
    };

    if (have_work) {
        consider_left(monitor.rcWork.left + gap);
        consider_right(monitor.rcWork.right - gap);
        consider_top(monitor.rcWork.top + gap);
        consider_bottom(monitor.rcWork.bottom - gap);
    }
    for (const std::unique_ptr<GroupWindow>& group : groups_) {
        if (group.get() == &resizing || !group->hwnd() ||
            !IsWindowVisible(group->hwnd())) {
            continue;
        }
        consider_card(group->CardRect());
    }

    if (found_left && card_right - (card_left + best_left) >= min_w) {
        card_left += best_left;
    } else {
        found_left = false;
    }
    if (found_right && (card_right + best_right) - card_left >= min_w) {
        card_right += best_right;
    } else {
        found_right = false;
    }
    if (found_top && card_bottom - (card_top + best_top) >= min_h) {
        card_top += best_top;
    } else {
        found_top = false;
    }
    if (found_bottom && (card_bottom + best_bottom) - card_top >= min_h) {
        card_bottom += best_bottom;
    } else {
        found_bottom = false;
    }

    RECT result{card_left - shadow, card_top - shadow, card_right + shadow,
                card_bottom + shadow};
    int guide_top_bound = monitor.rcWork.top;
    int guide_bottom_bound = monitor.rcWork.bottom;
    int guide_left_bound = monitor.rcWork.left;
    int guide_right_bound = monitor.rcWork.right;
    if (!have_work) {
        guide_left_bound = GetSystemMetrics(SM_XVIRTUALSCREEN);
        guide_top_bound = GetSystemMetrics(SM_YVIRTUALSCREEN);
        guide_right_bound = guide_left_bound + GetSystemMetrics(SM_CXVIRTUALSCREEN);
        guide_bottom_bound = guide_top_bound + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    }

    std::vector<RECT> guides;
    if (found_left) {
        guides.push_back(RECT{guide_left, guide_top_bound, guide_left + 1, guide_bottom_bound});
    }
    if (found_right) {
        guides.push_back(
            RECT{guide_right, guide_top_bound, guide_right + 1, guide_bottom_bound});
    }
    if (found_top) {
        guides.push_back(RECT{guide_left_bound, guide_top, guide_right_bound, guide_top + 1});
    }
    if (found_bottom) {
        guides.push_back(
            RECT{guide_left_bound, guide_bottom, guide_right_bound, guide_bottom + 1});
    }
    if (guides.empty()) {
        HideSnapGuides();
    } else {
        ShowSnapGuides(guides);
    }
    return result;
}

void App::CreateSnapOverlay() {
    if (snap_overlay_) return;
    static ATOM atom = 0;
    if (atom == 0) {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = SnapOverlayProc;
        window_class.hInstance = instance_;
        window_class.lpszClassName = L"DesktopSecretarySnapOverlay";
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        atom = RegisterClassExW(&window_class);
        if (atom == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
    }

    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    snap_overlay_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
            WS_EX_TOPMOST,
        L"DesktopSecretarySnapOverlay", L"", WS_POPUP, vx, vy, vw, vh, nullptr, nullptr,
        instance_, this);
    if (!snap_overlay_) return;
    SetLayeredWindowAttributes(snap_overlay_, RGB(0, 0, 0), 0, LWA_COLORKEY);
}

void App::DestroySnapOverlay() {
    if (snap_overlay_ && IsWindow(snap_overlay_)) DestroyWindow(snap_overlay_);
    snap_overlay_ = nullptr;
    snap_guides_.clear();
}

void App::ShowSnapGuides(const std::vector<RECT>& guides) {
    if (guides.empty()) {
        HideSnapGuides();
        return;
    }
    CreateSnapOverlay();
    if (!snap_overlay_) return;
    snap_guides_ = guides;
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    SetWindowPos(snap_overlay_, HWND_TOPMOST, vx, vy, vw, vh,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(snap_overlay_, nullptr, FALSE);
    UpdateWindow(snap_overlay_);
}

void App::HideSnapGuides() {
    snap_guides_.clear();
    if (snap_overlay_ && IsWindow(snap_overlay_)) ShowWindow(snap_overlay_, SW_HIDE);
}

void App::PaintSnapOverlay(HDC dc) const {
    RECT client{};
    GetClientRect(snap_overlay_, &client);
    HBRUSH background = CreateSolidBrush(RGB(0, 0, 0));
    FillRect(dc, &client, background);
    DeleteObject(background);

    HPEN pen = CreatePen(PS_SOLID, 2, RGB(92, 178, 255));
    HGDIOBJ old_pen = SelectObject(dc, pen);
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    for (const RECT& guide : snap_guides_) {
        MoveToEx(dc, guide.left - vx, guide.top - vy, nullptr);
        LineTo(dc, guide.right - vx, guide.bottom - vy);
    }
    SelectObject(dc, old_pen);
    DeleteObject(pen);
}

LRESULT CALLBACK App::SnapOverlayProc(HWND window, UINT message, WPARAM wparam,
                                      LPARAM lparam) {
    App* self = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<App*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) {
        if (message == WM_NCHITTEST) return HTTRANSPARENT;
        if (message == WM_ERASEBKGND) return 1;
        if (message == WM_PAINT) {
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(window, &paint);
            self->PaintSnapOverlay(dc);
            EndPaint(window, &paint);
            return 0;
        }
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

void App::ShowSettings(HWND owner) {
    HWND target = owner;
    if (!target || target == host_) {
        for (const std::unique_ptr<GroupWindow>& group : groups_) {
            if (group->hwnd() && IsWindowVisible(group->hwnd())) {
                target = group->hwnd();
                break;
            }
        }
    }
    if (!target) target = GetDesktopWindow();
    ShowSettingsDialog(target, *this);
}

void App::ShowDocumentation(HWND owner) const {
    wchar_t exe[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return;
    std::wstring directory(exe, length);
    const size_t cut = directory.find_last_of(L"\\");
    if (cut != std::wstring::npos) directory.resize(cut);

    const std::wstring candidates[] = {
        directory + L"\\docs\\manual.html",
        directory + L"\\..\\..\\docs\\manual.html",
        directory + L"\\..\\docs\\manual.html",
    };
    for (const std::wstring& path : candidates) {
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            OpenShellTarget(owner, path);
            return;
        }
    }
    MessageBoxW(owner, L"The documentation file was not found.\n\nExpected docs\\manual.html "
                       L"next to the application.",
                L"Desktop Secretary", MB_OK | MB_ICONWARNING);
}

void App::ShowAbout(HWND owner) const {
    std::wstring instruction = AppDisplayName();
    instruction += L" ";
    instruction += kAppVersion;

    std::wstring content =
        L"A native C++ Windows desktop organizer with tabbed groups, Direct2D "
        L"rendering, and app-managed group folders.\n\n"
        L"Created by: Todd Riggins\n"
        L"<a href=\"https://ExoDev.Com\">Website: ExoDev.Com</a>\n"
        L"<a href=\"https://github.com/ToddRiggins/desktop-secretary\">"
        L"GitHub: ToddRiggins/desktop-secretary</a>\n"
        L"<a href=\"https://toddriggins.github.io/desktop-secretary-releases/\">"
        L"Home: https://toddriggins.github.io/desktop-secretary-releases/</a>\n\n"
        L"MIT License. No telemetry, no cloud, no OneDrive.";
    if (IsDevelopmentBuild()) {
        content += L"\n\nDevelopment build: settings and groups are isolated from the "
                   L"installed app.";
    }

    TASKDIALOG_BUTTON close_button{IDOK, L"Close"};
    TASKDIALOGCONFIG config{};
    config.cbSize = sizeof(config);
    config.hwndParent = owner;
    config.dwFlags = TDF_ENABLE_HYPERLINKS;
    config.pszWindowTitle = L"About Desktop Secretary";
    config.pszMainIcon = TD_INFORMATION_ICON;
    config.pszMainInstruction = instruction.c_str();
    config.pszContent = content.c_str();
    config.cButtons = 1;
    config.pButtons = &close_button;
    config.pfCallback = AboutHyperlinkCallback;
    if (SUCCEEDED(TaskDialogIndirect(&config, nullptr, nullptr, nullptr))) return;

    std::wstring fallback = instruction +
                            L"\n\nA native C++ Windows desktop organizer with tabbed groups, "
                            L"Direct2D rendering, and app-managed group folders.\n\n"
                            L"Created by: Todd Riggins\n"
                            L"Website: https://ExoDev.Com\n"
                            L"GitHub: https://github.com/ToddRiggins/desktop-secretary\n"
                            L"Home: https://toddriggins.github.io/desktop-secretary-releases/\n\n"
                            L"MIT License. No telemetry, no cloud, no OneDrive.";
    MessageBoxW(owner, fallback.c_str(), L"About Desktop Secretary",
                MB_OK | MB_ICONINFORMATION);
}


void App::CheckForUpdates(HWND owner) {
    ::CheckForUpdates(owner);
}

AppState App::BuildState() const {
    AppState state;
    state.scale = user_scale_;
    state.snap = snap_enabled_;
    state.snap_gap = snap_gap_;
    state.status_bar = status_bar_visible_;
    state.closed_groups.reserve(closed_groups_.size());
    state.closed_groups = closed_groups_;
    state.ignored_folders.reserve(ignored_folders_.size());
    state.ignored_folders = ignored_folders_;
    state.groups.reserve(groups_.size());
    for (const std::unique_ptr<GroupWindow>& group : groups_) {
        if (!group->hwnd() || !IsWindow(group->hwnd())) continue;
        GroupState captured;
        group->Capture(captured);
        state.groups.push_back(std::move(captured));
    }
    return state;
}

void App::Save() {
    if (host_) KillTimer(host_, kSaveTimer);
    const AppState state = BuildState();
    if (!SaveState(state)) {
        LogLine(L"state save failed");
        if (!save_failure_reported_ && host_ && !stopping_) {
            MessageBoxW(host_,
                        L"Desktop Secretary could not save its state. Recent group or tab "
                        L"changes may be lost. Check that the app data folder is writable.",
                        L"Desktop Secretary", MB_OK | MB_ICONWARNING);
            save_failure_reported_ = true;
        }
        return;
    }
    save_failure_reported_ = false;
}

void App::NotifyFilesMoved() {
    if (stopping_ || !host_) return;
    SetTimer(host_, kSaveTimer, kSaveDelayMs, nullptr);
}

void App::RequestQuit() {
    if (stopping_) return;
    for (const std::unique_ptr<GroupWindow>& group : groups_) {
        if (group->pending_operations() > 0) {
            MessageBoxW(host_,
                        L"A file operation is still running. Wait for it to finish before "
                        L"exiting.",
                        L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
            return;
        }
    }
    PostMessageW(host_, kQuitMessage, 0, 0);
}

bool App::PostFileTask(std::function<void()> task) {
    return file_worker_.Post(std::move(task));
}

bool App::PostIconTask(std::function<void()> task) {
    return icon_worker_.Post(std::move(task));
}

bool App::PostSizeTask(std::function<void()> task) {
    return size_worker_.Post(std::move(task));
}

void App::Shutdown() {
    if (stopping_) return;
    stopping_ = true;
    if (host_) KillTimer(host_, kSaveTimer);
    Save();
    SaveFolderSizeCache();
    for (std::unique_ptr<GroupWindow>& group : groups_) {
        group->Destroy();
    }
    groups_.clear();
    RemoveTray();
    PostQuitMessage(0);
}

void App::BeginGroupDrag(GroupWindow&) {
    drag_cards_.clear();
    drag_cards_.reserve(groups_.size());
    for (const std::unique_ptr<GroupWindow>& group : groups_) {
        if (!group->hwnd() || !IsWindowVisible(group->hwnd())) continue;
        DragCard entry;
        entry.hwnd = group->hwnd();
        entry.card = group->CardRect();
        if (entry.card.right > entry.card.left && entry.card.bottom > entry.card.top) {
            drag_cards_.push_back(entry);
        }
    }
    drag_cards_valid_ = true;
}

void App::EndGroupDrag() {
    drag_cards_valid_ = false;
    drag_cards_.clear();
    HideSnapGuides();
}

void App::EndGroupResize() {
    HideSnapGuides();
}

void App::NotifyGroupClosed(GroupWindow* group) {
    if (stopping_ || !host_ || !group) return;
    GroupState state;
    group->Capture(state);
    closed_groups_.push_back(std::move(state));
    PostMessageW(host_, kGroupClosedMessage, reinterpret_cast<WPARAM>(group->hwnd()), 0);
}

void App::NotifyGroupRemoved(GroupWindow* group) {
    if (!host_ || !group) return;
    PostMessageW(host_, kGroupRemovedMessage, reinterpret_cast<WPARAM>(group->hwnd()), 0);
}

LRESULT App::HandleHost(UINT message, WPARAM wparam, LPARAM lparam) {
    const UINT taskbar_created = TaskbarCreatedMessage();
    if (taskbar_created != 0 && message == taskbar_created) {
        if (!stopping_ && host_) {
            tray_added_ = false;
            AddTray();
        }
        return 0;
    }

    switch (message) {
    case kTrayMessage:
        switch (LOWORD(lparam)) {
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU:
            ShowTrayMenu();
            break;
        case WM_LBUTTONDBLCLK:
            ShowAll();
            break;
        default:
            break;
        }
        return 0;

    case WM_INITMENUPOPUP:
        RemovePopupMenuBorder();
        return 0;

    case WM_MEASUREITEM: {
        auto* measure = reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);
        if (measure && measure->CtlType == ODT_MENU) {
            MeasureTrayMenuItem(host_, measure);
            return TRUE;
        }
        return DefWindowProcW(host_, message, wparam, lparam);
    }

    case WM_DRAWITEM: {
        auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
        if (item && item->CtlType == ODT_MENU) {
            DrawTrayMenuItem(host_, *item);
            return TRUE;
        }
        return DefWindowProcW(host_, message, wparam, lparam);
    }

    case WM_HOTKEY:
        if (wparam == kPeekHotkey) TogglePeek();
        else if (wparam == kQuickHideHotkey) ToggleQuickHide();
        return 0;

    case WM_TIMER:
        if (wparam == kTrayRetryTimer) {
            if (!stopping_) AddTray();
            return 0;
        }
        if (wparam == kSaveTimer) {
            if (host_) KillTimer(host_, kSaveTimer);
            if (!stopping_) {
                for (std::unique_ptr<GroupWindow>& group : groups_) {
                    group->PruneMissingItems();
                }
                Save();
            }
            return 0;
        }
        break;

    case kSelectionOutsideMessage: {
        const HWND clicked = reinterpret_cast<HWND>(wparam);
        for (const std::unique_ptr<GroupWindow>& group : groups_) {
            group->ClearSelectionUnlessWindow(clicked);
        }
        return 0;
    }

    case kGroupClosedMessage: {
        const HWND closed = reinterpret_cast<HWND>(wparam);
        groups_.erase(std::remove_if(groups_.begin(), groups_.end(),
                                     [closed](const std::unique_ptr<GroupWindow>& group) {
                                         return group->hwnd() == closed;
                                     }),
                      groups_.end());
        Save();
        return 0;
    }

    case kGroupRemovedMessage: {
        const HWND removed = reinterpret_cast<HWND>(wparam);
        groups_.erase(std::remove_if(groups_.begin(), groups_.end(),
                                     [removed](const std::unique_ptr<GroupWindow>& group) {
                                         return group->hwnd() == removed;
                                     }),
                      groups_.end());
        Save();
        return 0;
    }

    case kActivateMessage:
        if (groups_.empty()) {
            ShowTrayMenu();
        } else {
            ShowAll();
        }
        return 0;

    case kRestoreBackupMessage:
        RestoreStateBackup();
        return 0;

    case kRestoreLayoutMessage:
        RestoreLayoutSnapshot();
        return 0;

    case WM_CLOSE:
        RequestQuit();
        return 0;

    case WM_QUERYENDSESSION:
        return TRUE;

    case WM_ENDSESSION:
        if (wparam) Shutdown();
        return 0;

    case WM_DISPLAYCHANGE:
        // Leave group coordinates untouched across transient display changes
        // (driver updates, resolution changes, monitor handoff). "Show all groups"
        // is the explicit recovery action when a group is off-screen.
        return 0;

    case kUpdateAvailableMessage: {
        auto* info = reinterpret_cast<UpdateInfo*>(lparam);
        if (info) {
            HWND target = host_;
            for (const std::unique_ptr<GroupWindow>& group : groups_) {
                if (group->hwnd() && IsWindowVisible(group->hwnd())) {
                    target = group->hwnd();
                    break;
                }
            }
            if (!target || target == host_) target = GetDesktopWindow();
            ShowUpdatePrompt(target, *info);
            delete info;
        }
        return 0;
    }

    case kShutdownMessage:
        Shutdown();
        return 0;

    case kQuitMessage:
        Shutdown();
        return 0;

    default:
        break;
    }
    return DefWindowProcW(host_, message, wparam, lparam);
}
