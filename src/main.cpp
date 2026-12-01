#include <windows.h>

#include <objbase.h>

#include "app.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    if (FAILED(OleInitialize(nullptr))) return 1;

    int result = 1;
    {
        App app(instance);
        if (app.Init()) result = app.Run();
    }

    OleUninitialize();
    return result;
}
