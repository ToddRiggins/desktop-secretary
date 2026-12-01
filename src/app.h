#pragma once

#include <windows.h>
#include <shellapi.h>

#include <memory>
#include <vector>

#include "core/state.h"

class GroupWindow;

class App {
public:
    explicit App(HINSTANCE instance);
    ~App();

    bool Init();
    int Run();

    void NewGroup();
    void SetUserScale(float scale);
    void ShowSettings(HWND owner);
    void ShowDocumentation(HWND owner) const;
    void ShowAbout(HWND owner) const;
    void CheckForUpdates(HWND owner);
    void NotifyFilesMoved();
    void Save();
    void RequestQuit();
    void NotifyGroupClosed(HWND window);

    float user_scale() const { return user_scale_; }

private:
    static LRESULT CALLBACK HostProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT HandleHost(UINT message, WPARAM wparam, LPARAM lparam);

    bool CreateHost();
    void AddTray();
    void RemoveTray();
    void ShowTrayMenu();
    void ShowAll();
    GroupWindow* CreateGroup(GroupState state, bool activate = false);
    void Shutdown();

    HINSTANCE instance_;
    HWND host_ = nullptr;
    NOTIFYICONDATAW tray_{};
    std::vector<std::unique_ptr<GroupWindow>> groups_;
    float user_scale_ = 1.15f;
    bool tray_added_ = false;
    bool stopping_ = false;
};
