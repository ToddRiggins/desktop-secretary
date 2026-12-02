#include <windows.h>

#include <commctrl.h>
#include <objbase.h>

#include "app.h"
#include "core/app_paths.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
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
