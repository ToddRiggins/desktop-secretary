#pragma once

#include <windows.h>
#include <shellapi.h>

#include <functional>
#include <memory>
#include <vector>

#include "core/worker.h"

#include "core/state.h"

class GroupWindow;

inline constexpr wchar_t kHostWindowClass[] = L"DesktopSecretaryHost";
inline constexpr UINT kActivateMessage = WM_APP + 4;
inline constexpr UINT kShutdownMessage = WM_APP + 5;

class App {
public:
    explicit App(HINSTANCE instance);
    ~App();

    bool Init();
    int Run();

    void NewGroup();
    void SetUserScale(float scale);
    void SetSnapEnabled(bool enabled);
    void ShowSettings(HWND owner);
    void ShowDocumentation(HWND owner) const;
    void ShowAbout(HWND owner) const;
    void CheckForUpdates(HWND owner);
    void NotifyFilesMoved();
    bool PostFileTask(std::function<void()> task);
    bool PostIconTask(std::function<void()> task);
    void Save();
    void RequestQuit();
    void BeginGroupDrag(GroupWindow& moving);
    void EndGroupDrag();
    void NotifyGroupClosed(GroupWindow* group);
    POINT SnapGroupPosition(GroupWindow& moving, int left, int top) const;
    void AppendGroupsMenu(HMENU menu, HWND exclude) const;
    bool HandleGroupsMenuCommand(UINT command);

    float user_scale() const { return user_scale_; }
    bool snap_enabled() const { return snap_enabled_; }

private:
    static LRESULT CALLBACK HostProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT HandleHost(UINT message, WPARAM wparam, LPARAM lparam);

    bool CreateHost();
    void AddTray();
    void RemoveTray();
    void ShowTrayMenu();
    void ShowAll();
    void ShowGroup(size_t index);
    void ReopenGroup(size_t index);
    void DeleteClosedGroup(size_t index);
    bool RecoverOrphanedTabs();
    GroupWindow* CreateGroup(GroupState state, bool activate = false);
    void Shutdown();

    HINSTANCE instance_;
    HWND host_ = nullptr;
    NOTIFYICONDATAW tray_{};
    std::vector<std::unique_ptr<GroupWindow>> groups_;
    std::vector<GroupState> closed_groups_;
    std::vector<std::wstring> ignored_folders_;
    float user_scale_ = 1.15f;
    bool snap_enabled_ = true;
    bool tray_added_ = false;
    bool stopping_ = false;
    bool save_failure_reported_ = false;
    struct DragCard {
        HWND hwnd = nullptr;
        RECT card{};
    };
    std::vector<DragCard> drag_cards_;
    bool drag_cards_valid_ = false;
    Worker file_worker_;
    Worker icon_worker_;
};
