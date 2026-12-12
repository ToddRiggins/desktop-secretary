#pragma once

#include <windows.h>

// Popup menus are created by the system with a modal/window edge that shows as
// a bright outline around dark owner-drawn menus. Strip the frame as soon as
// the menu window exists.
inline void RemovePopupMenuBorder() {
    HWND menu = FindWindowW(L"#32768", nullptr);
    if (!menu) return;
    LONG_PTR style = GetWindowLongPtrW(menu, GWL_EXSTYLE);
    style &= ~(WS_EX_DLGMODALFRAME | WS_EX_WINDOWEDGE | WS_EX_CLIENTEDGE |
               WS_EX_STATICEDGE);
    SetWindowLongPtrW(menu, GWL_EXSTYLE, style);
    SetWindowPos(menu, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                     SWP_FRAMECHANGED);
}
