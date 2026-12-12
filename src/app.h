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
inline constexpr UINT kGroupRemovedMessage = WM_APP + 8;
inline constexpr UINT kSelectionOutsideMessage = WM_APP + 9;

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
    void SaveLayoutSnapshot();
    void RestoreLayoutSnapshot();
    void ExportState();
    void RestoreStateBackup();
    void ShowDiagnosticsMenu(HWND owner);
    bool PostFileTask(std::function<void()> task);
    bool PostIconTask(std::function<void()> task);
    bool PostSizeTask(std::function<void()> task);
    void Save();
    void RequestQuit();
    void BeginGroupDrag(GroupWindow& moving);
    void EndGroupDrag();
    void EndGroupResize();
    void NotifyGroupClosed(GroupWindow* group);
    void NotifyGroupRemoved(GroupWindow* group);
    POINT SnapGroupPosition(GroupWindow& moving, int left, int top);
    RECT SnapGroupResize(GroupWindow& resizing, RECT window, bool left, bool right,
                         bool top, bool bottom, int min_w, int min_h);
    void AppendGroupsMenu(HMENU menu, HWND exclude) const;
    bool HandleGroupsMenuCommand(UINT command);

    float user_scale() const { return user_scale_; }
    bool snap_enabled() const { return snap_enabled_; }
    int snap_gap() const { return snap_gap_; }
    bool quick_hidden() const { return quick_hidden_; }
    bool peek_active() const { return peek_active_; }
    bool status_bar_visible() const { return status_bar_visible_; }
    void SetSnapGap(int gap);
    void SetStatusBarVisible(bool visible);
    void ShowAll();
    void ToggleQuickHide();
    void TogglePeek();

private:
    static LRESULT CALLBACK HostProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    static LRESULT CALLBACK SnapOverlayProc(HWND window, UINT message, WPARAM wparam,
                                            LPARAM lparam);
    LRESULT HandleHost(UINT message, WPARAM wparam, LPARAM lparam);

    bool CreateHost();
    void AddTray();
    void RemoveTray();
    void ShowTrayMenu();
    void ShowGroup(size_t index);
    void ShowGroupOnly(size_t index);
    void SetQuickHidden(bool hidden);
    void SetPeek(bool active);
    void ReopenGroup(size_t index);
    void DeleteClosedGroup(size_t index);
    bool RecoverOrphanedTabs();
    GroupWindow* CreateGroup(GroupState state);
    AppState BuildState() const;
    void ApplyState(AppState state);
    void Shutdown();
    void CreateSnapOverlay();
    void DestroySnapOverlay();
    void ShowSnapGuides(const std::vector<RECT>& guides);
    void HideSnapGuides();
    void PaintSnapOverlay(HDC dc) const;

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
    bool quick_hidden_ = false;
    bool peek_active_ = false;
    bool status_bar_visible_ = true;
    struct DragCard {
        HWND hwnd = nullptr;
        RECT card{};
    };
    std::vector<DragCard> drag_cards_;
    bool drag_cards_valid_ = false;
    int snap_gap_ = 8;
    HWND snap_overlay_ = nullptr;
    HHOOK mouse_hook_ = nullptr;
    std::vector<RECT> snap_guides_;
    Worker file_worker_;
    Worker icon_worker_;
    Worker size_worker_;
};
