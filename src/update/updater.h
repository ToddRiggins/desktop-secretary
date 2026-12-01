#pragma once

#include <windows.h>

#include <string>

struct UpdateInfo {
    std::wstring version;
    std::wstring url;
};

constexpr UINT kUpdateAvailableMessage = WM_APP + 10;

void CheckForUpdates(HWND owner);
void ShowUpdatePrompt(HWND owner, const UpdateInfo& update);
void StartAutomaticUpdateCheck(HWND notify_window);
