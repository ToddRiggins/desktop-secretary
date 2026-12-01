#include <windows.h>

#include <commctrl.h>
#include <objbase.h>

#include "app.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    INITCOMMONCONTROLSEX common_controls{sizeof(common_controls),
                                         ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&common_controls);

    if (FAILED(OleInitialize(nullptr))) return 1;

    int result = 1;
    {
        App app(instance);
        if (app.Init()) result = app.Run();
    }

    OleUninitialize();
    return result;
}
