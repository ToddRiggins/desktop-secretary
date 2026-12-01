#include "app.h"

#include <algorithm>
#include <cmath>
#include <cwchar>

#include "core/app_paths.h"
#include "core/desktop.h"
#include "core/strings.h"
#include "core/version.h"
#include "ui/group_window.h"
#include "ui/settings_dialog.h"
#include "update/updater.h"

namespace {

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kGroupClosedMessage = WM_APP + 2;
constexpr UINT kQuitMessage = WM_APP + 3;
constexpr UINT_PTR kTrayRetryTimer = 1;
constexpr UINT kTrayRetryDelayMs = 5000;
constexpr UINT_PTR kSaveTimer = 2;
constexpr UINT kSaveDelayMs = 300;

constexpr UINT kTrayNewGroup = 1;
constexpr UINT kTrayShowAll = 2;
constexpr UINT kTrayExit = 3;
constexpr UINT kTraySettings = 4;
constexpr UINT kTrayDocumentation = 5;
constexpr UINT kTrayAbout = 6;
constexpr UINT kTrayCheckUpdates = 7;
constexpr UINT kFontFirst = 100;
// Keep the open/closed group ranges disjoint; 300/500 collided once 200
// groups were open.
constexpr UINT kGroupOpenFirst = 1000;
constexpr UINT kGroupClosedFirst = 2000;
constexpr UINT kGroupDeleteFirst = 4000;

constexpr float kFontScales[] = {0.9f, 1.0f, 1.15f, 1.3f};
constexpr const wchar_t* kFontLabels[] = {L"Small", L"Normal", L"Large", L"Extra large"};

UINT TaskbarCreatedMessage() {
    static const UINT message = RegisterWindowMessageW(L"TaskbarCreated");
    return message;
}

}  // namespace

App::App(HINSTANCE instance) : instance_(instance) {}

App::~App() {
    RemoveTray();
    for (std::unique_ptr<GroupWindow>& group : groups_) group->Destroy();
    groups_.clear();
    if (host_ && IsWindow(host_)) DestroyWindow(host_);
}

bool App::Init() {
    AppState state = LoadState();
    user_scale_ = std::clamp(state.scale, 0.8f, 1.5f);
    snap_enabled_ = state.snap;
    closed_groups_ = std::move(state.closed_groups);
    ignored_folders_ = std::move(state.ignored_folders);

    if (!CreateHost()) return false;
    AddTray();

    bool created_default = false;
    if (state.groups.empty() && closed_groups_.empty()) {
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
        CreateGroup(std::move(group), created_default && groups_.empty());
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
        CreateGroup(std::move(group), true);
        created_default = true;
    }

    const bool recovered = RecoverOrphanedTabs();
    if (groups_.empty() && closed_groups_.empty()) return false;

    bool needs_save = created_default || recovered;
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

void App::ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    AppendGroupsMenu(menu, nullptr);
    AppendMenuW(menu, MF_STRING, kTrayNewGroup, L"New group");
    AppendMenuW(menu, MF_STRING | (groups_.empty() ? MF_GRAYED : 0), kTrayShowAll,
                L"Show all groups");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    HMENU fonts = CreatePopupMenu();
    for (int i = 0; i < 4; ++i) {
        AppendMenuW(fonts, MF_STRING, kFontFirst + i, kFontLabels[i]);
        if (std::fabs(user_scale_ - kFontScales[i]) < 0.01f) {
            CheckMenuRadioItem(fonts, kFontFirst + i, kFontFirst + i, kFontFirst + i,
                               MF_BYCOMMAND);
        }
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(fonts), L"Font size");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTraySettings, L"Settings...");
    AppendMenuW(menu, MF_STRING, kTrayDocumentation, L"Documentation");
    AppendMenuW(menu, MF_STRING, kTrayAbout, L"About Desktop Secretary");
    AppendMenuW(menu, MF_STRING, kTrayCheckUpdates, L"Check for updates...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTrayExit, L"Exit Desktop Secretary");

    POINT point{};
    GetCursorPos(&point);
    SetForegroundWindow(host_);
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y,
                                        0, host_, nullptr);
    DestroyMenu(menu);
    PostMessageW(host_, WM_NULL, 0, 0);

    if (command == kTrayNewGroup) {
        NewGroup();
    } else if (HandleGroupsMenuCommand(command)) {
        // Opened or focused a group from the Groups submenu.
    } else if (command == kTrayShowAll) {
        ShowAll();
    } else if (command >= kFontFirst && command < kFontFirst + 4) {
        SetUserScale(kFontScales[command - kFontFirst]);
    } else if (command == kTraySettings) {
        ShowSettings(host_);
    } else if (command == kTrayDocumentation) {
        ShowDocumentation(host_);
    } else if (command == kTrayAbout) {
        ShowAbout(host_);
    } else if (command == kTrayCheckUpdates) {
        CheckForUpdates(host_);
    } else if (command == kTrayExit) {
        RequestQuit();
    }
}

void App::ShowAll() {
    for (size_t i = 0; i < groups_.size(); ++i) {
        groups_[i]->Show(i == 0);
    }
}

void App::ShowGroup(size_t index) {
    if (index < groups_.size()) groups_[index]->Show(true);
}

void App::ReopenGroup(size_t index) {
    if (index >= closed_groups_.size()) return;
    GroupState state = closed_groups_[index];
    if (!CreateGroup(std::move(state), true)) return;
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
    if (!CreateGroup(std::move(group), false)) return false;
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

GroupWindow* App::CreateGroup(GroupState state, bool activate) {
    auto group = std::make_unique<GroupWindow>(*this, std::move(state));
    if (!group->Create(instance_)) return nullptr;
    group->Show(activate);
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
    if (CreateGroup(std::move(state), true)) Save();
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

POINT App::SnapGroupPosition(GroupWindow& moving, int left, int top) const {
    POINT result{left, top};
    if (!snap_enabled_ || !moving.hwnd()) return result;

    RECT window{};
    if (!GetWindowRect(moving.hwnd(), &window)) return result;
    const RECT card = moving.CardRect();
    if (card.right <= card.left || card.bottom <= card.top) return result;

    const int shadow = card.left - window.left;
    const int card_width = card.right - card.left;
    const int card_height = card.bottom - card.top;
    const int card_left = left + shadow;
    const int card_top = top + shadow;
    const int threshold = std::max(1, (shadow * 12 + 14) / 28);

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
    const auto abs_value = [](int value) { return value < 0 ? -value : value; };
    const auto consider_x = [&](int candidate) {
        const int delta = candidate - card_left;
        if (abs_value(delta) <= threshold && abs_value(delta) < abs_value(best_x)) {
            best_x = delta;
            snapped_left = candidate;
        }
    };
    const auto consider_y = [&](int candidate) {
        const int delta = candidate - card_top;
        if (abs_value(delta) <= threshold && abs_value(delta) < abs_value(best_y)) {
            best_y = delta;
            snapped_top = candidate;
        }
    };

    if (have_work) {
        consider_x(monitor.rcWork.left);
        consider_x(monitor.rcWork.right - card_width);
        consider_y(monitor.rcWork.top);
        consider_y(monitor.rcWork.bottom - card_height);
    }

    const auto consider_other = [&](const RECT& other) {
        if (other.right <= other.left || other.bottom <= other.top) return;
        consider_x(other.left);
        consider_x(other.right - card_width);
        consider_x(other.right);
        consider_x(other.left - card_width);
        consider_y(other.top);
        consider_y(other.bottom - card_height);
        consider_y(other.bottom);
        consider_y(other.top - card_height);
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

    if (best_x <= threshold) result.x = snapped_left - shadow;
    if (best_y <= threshold) result.y = snapped_top - shadow;
    return result;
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
            ShellExecuteW(owner, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }
    }
    MessageBoxW(owner, L"The documentation file was not found.\n\nExpected docs\\manual.html "
                       L"next to the application.",
                L"Desktop Secretary", MB_OK | MB_ICONWARNING);
}

void App::ShowAbout(HWND owner) const {
    std::wstring message = AppDisplayName();
    message += L" ";
    message += kAppVersion;
    message +=
        L"\n\nA native C++ Windows desktop organizer with tabbed groups, Direct2D "
        L"rendering, and app-managed group folders.\n\n"
        L"MIT License. No telemetry, no cloud, no OneDrive.";
    if (IsDevelopmentBuild()) {
        message += L"\n\nDevelopment build: settings and groups are isolated from the "
                   L"installed app.";
    }
    MessageBoxW(owner, message.c_str(), L"About Desktop Secretary",
                MB_OK | MB_ICONINFORMATION);
}

void App::CheckForUpdates(HWND owner) {
    ::CheckForUpdates(owner);
}

void App::Save() {
    if (host_) KillTimer(host_, kSaveTimer);
    AppState state;
    state.scale = user_scale_;
    state.snap = snap_enabled_;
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
    if (!SaveState(state)) {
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

void App::Shutdown() {
    if (stopping_) return;
    stopping_ = true;
    if (host_) KillTimer(host_, kSaveTimer);
    Save();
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
}

void App::NotifyGroupClosed(GroupWindow* group) {
    if (stopping_ || !host_ || !group) return;
    GroupState state;
    group->Capture(state);
    closed_groups_.push_back(std::move(state));
    PostMessageW(host_, kGroupClosedMessage, reinterpret_cast<WPARAM>(group->hwnd()), 0);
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

    case kTrayRetryTimer:
        if (!stopping_) AddTray();
        return 0;

    case kSaveTimer:
        if (host_) KillTimer(host_, kSaveTimer);
        if (!stopping_) {
            for (std::unique_ptr<GroupWindow>& group : groups_) {
                group->PruneMissingItems();
            }
            Save();
        }
        return 0;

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

    case kActivateMessage:
        if (groups_.empty()) {
            ShowTrayMenu();
        } else {
            ShowAll();
        }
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
        for (const std::unique_ptr<GroupWindow>& group : groups_) {
            if (group->hwnd()) group->EnsureVisible();
        }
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
        return DefWindowProcW(host_, message, wparam, lparam);
    }
}
