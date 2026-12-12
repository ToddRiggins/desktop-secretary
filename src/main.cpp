#include <windows.h>

#include <commctrl.h>
#include <objbase.h>

#include "app.h"
#include "core/app_paths.h"

namespace {

using SetPreferredAppModeFn = int(WINAPI*)(int);
using FlushMenuThemesFn = void(WINAPI*)();

void EnableDarkMenus() {
    HMODULE uxtheme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!uxtheme) return;
    const auto set_mode = reinterpret_cast<SetPreferredAppModeFn>(
        GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)));
    const auto flush = reinterpret_cast<FlushMenuThemesFn>(
        GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)));
    if (set_mode) set_mode(2);  // ForceDark
    if (flush) flush();
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    EnableDarkMenus();
    const wchar_t* mutex_name =
        IsDevelopmentBuild() ? L"DesktopSecretaryDev" : L"DesktopSecretaryRelease";
    HANDLE mutex = CreateMutexW(nullptr, TRUE, mutex_name);
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existing = FindWindowW(kHostWindowClass, AppDisplayName())) {
            AllowSetForegroundWindow(ASFW_ANY);
            PostMessageW(existing, kActivateMessage, 0, 0);
        }
        CloseHandle(mutex);
        return 0;
    }

    INITCOMMONCONTROLSEX common_controls{sizeof(common_controls),
                                         ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&common_controls);

    if (FAILED(OleInitialize(nullptr))) {
        MessageBoxW(nullptr,
                    L"Desktop Secretary could not initialize COM and cannot start.",
                    L"Desktop Secretary", MB_OK | MB_ICONERROR);
        if (mutex) CloseHandle(mutex);
        return 1;
    }

    int result = 1;
    {
        App app(instance);
        if (app.Init()) {
            result = app.Run();
        } else {
            MessageBoxW(nullptr,
                        L"Desktop Secretary could not start. Check that its app data folder "
                        L"is accessible.",
                        L"Desktop Secretary", MB_OK | MB_ICONERROR);
        }
    }

    OleUninitialize();
    if (mutex) CloseHandle(mutex);
    return result;
}
