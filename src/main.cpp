#include <windows.h>

#include <objidl.h>
#include <gdiplus.h>
#include <objbase.h>

#include "app.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return 1;

    if (FAILED(OleInitialize(nullptr))) {
        Gdiplus::GdiplusShutdown(token);
        return 1;
    }

    int result = 1;
    {
        App app(instance);
        if (app.Init()) result = app.Run();
    }

    OleUninitialize();
    Gdiplus::GdiplusShutdown(token);
    return result;
}
