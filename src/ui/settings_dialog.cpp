#include "ui/settings_dialog.h"

#include <commctrl.h>

#include <algorithm>
#include <cmath>
#include <string>

#include "app.h"
#include "core/app_paths.h"

namespace {

constexpr wchar_t kSettingsClass[] = L"DesktopSecretarySettings";
constexpr const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

constexpr float kFontScales[] = {0.9f, 1.0f, 1.15f, 1.3f};
constexpr const wchar_t* kFontLabels[] = {L"Small", L"Normal", L"Large", L"Extra large"};

constexpr int kFontCombo = 100;
constexpr int kStartupCheck = 101;
constexpr int kSnapCheck = 102;

bool StartupEnabled() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t value[1024] = {};
    DWORD size = sizeof(value);
    DWORD type = 0;
    const LONG result = RegQueryValueExW(key, StartupRunValue(), nullptr, &type,
                                         reinterpret_cast<BYTE*>(value), &size);
    RegCloseKey(key);
    return result == ERROR_SUCCESS && type == REG_SZ;
}

void SetStartupEnabled(bool enabled) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                        &key, nullptr) != ERROR_SUCCESS) {
        return;
    }

    if (enabled) {
        wchar_t path[MAX_PATH] = {};
        const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
        if (length > 0 && length < MAX_PATH) {
            std::wstring command = L"\"" + std::wstring(path, length) + L"\"";
            RegSetValueExW(key, StartupRunValue(), 0, REG_SZ,
                           reinterpret_cast<const BYTE*>(command.c_str()),
                           static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
        }
    } else {
        RegDeleteValueW(key, StartupRunValue());
    }
    RegCloseKey(key);
}

struct SettingsState {
    App* app = nullptr;
    UINT dpi = 96;
    HWND label = nullptr;
    HWND combo = nullptr;
    HWND startup = nullptr;
    HWND snap = nullptr;
    HWND hint = nullptr;
    HWND ok = nullptr;
    HWND cancel = nullptr;
    bool done = false;
};

void LayoutSettings(HWND window, SettingsState* state) {
    if (!window || !state || !state->label || !state->combo || !state->startup ||
        !state->snap || !state->hint || !state->ok || !state->cancel) {
        return;
    }

    const float scale = static_cast<float>(state->dpi) / 96.0f;
    const auto px = [scale](int value) {
        return static_cast<int>(std::lround(static_cast<double>(value) * scale));
    };
    RECT client{};
    GetClientRect(window, &client);
    const int client_width = client.right > 0 ? client.right : px(360);
    const int margin = px(16);
    const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;

    SetWindowPos(state->label, nullptr, margin, px(20), px(80), px(22), flags);
    SetWindowPos(state->combo, nullptr, margin + px(90), px(16), px(190), px(200), flags);
    SetWindowPos(state->startup, nullptr, margin, px(56), client_width - margin * 2,
                 px(24), flags);
    SetWindowPos(state->snap, nullptr, margin, px(86), client_width - margin * 2, px(24),
                 flags);
    SetWindowPos(state->hint, nullptr, margin, px(116), client_width - margin * 2, px(20),
                 flags);
    SetWindowPos(state->ok, nullptr, client_width - margin - px(84), px(142), px(84),
                 px(28), flags);
    SetWindowPos(state->cancel, nullptr, client_width - margin * 2 - px(84) * 2, px(142),
                 px(84), px(28), flags);
}

LRESULT CALLBACK SettingsProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    SettingsState* state =
        reinterpret_cast<SettingsState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        state = static_cast<SettingsState*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }

    switch (message) {
    case WM_DPICHANGED:
        if (state) {
            state->dpi = HIWORD(wparam);
            const auto* suggested = reinterpret_cast<const RECT*>(lparam);
            if (suggested) {
                SetWindowPos(window, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left,
                             suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            LayoutSettings(window, state);
        }
        return 0;

    case WM_COMMAND:
        if (!state) break;
        if (LOWORD(wparam) == IDOK) {
            const int selected = static_cast<int>(
                SendMessageW(state->combo, CB_GETCURSEL, 0, 0));
            if (selected >= 0 && selected < 4) {
                state->app->SetUserScale(kFontScales[selected]);
            }
            const bool startup =
                IsDlgButtonChecked(window, kStartupCheck) == BST_CHECKED;
            SetStartupEnabled(startup);
            state->app->SetSnapEnabled(
                IsDlgButtonChecked(window, kSnapCheck) == BST_CHECKED);
            state->done = true;
            DestroyWindow(window);
            return 0;
        }
        if (LOWORD(wparam) == IDCANCEL) {
            state->done = true;
            DestroyWindow(window);
            return 0;
        }
        break;

    case WM_CLOSE:
        if (state) state->done = true;
        DestroyWindow(window);
        return 0;

    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

}  // namespace

void ShowSettingsDialog(HWND owner, App& app) {
    static ATOM atom = 0;
    if (atom == 0) {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = SettingsProc;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        window_class.lpszClassName = kSettingsClass;
        atom = RegisterClassExW(&window_class);
        if (atom == 0) return;
    }

    SettingsState state;
    state.app = &app;

    UINT dpi = GetDpiForWindow(owner);
    if (dpi == 0) dpi = GetDpiForSystem();
    state.dpi = dpi;
    const float scale = static_cast<float>(dpi) / 96.0f;
    const auto px = [scale](int value) {
        return static_cast<int>(std::lround(static_cast<double>(value) * scale));
    };

    const int client_width = px(360);
    const int client_height = px(180);
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT rect{0, 0, client_width, client_height};
    AdjustWindowRectExForDpi(&rect, style, FALSE, WS_EX_DLGMODALFRAME, dpi);
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;

    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    const int x = owner_rect.left + ((owner_rect.right - owner_rect.left) - width) / 2;
    const int y = owner_rect.top + ((owner_rect.bottom - owner_rect.top) - height) / 2;

    std::wstring dialog_title = AppDisplayName();
    dialog_title += L" settings";
    HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, kSettingsClass,
                                  dialog_title.c_str(), style, x, y, width, height,
                                  owner, nullptr, GetModuleHandleW(nullptr), &state);
    if (!dialog) return;

    const int margin = px(16);
    state.label = CreateWindowExW(0, L"STATIC", L"Font size", WS_CHILD | WS_VISIBLE, margin,
                                  px(20), px(80), px(22), dialog, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    state.combo = CreateWindowExW(0, L"COMBOBOX", nullptr,
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST,
                                  margin + px(90), px(16), px(190), px(200), dialog,
                                  reinterpret_cast<HMENU>(static_cast<INT_PTR>(kFontCombo)),
                                  GetModuleHandleW(nullptr), nullptr);
    state.startup = CreateWindowExW(
        0, L"BUTTON", L"Start Desktop Secretary with Windows",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, margin, px(56),
        client_width - margin * 2, px(24), dialog,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kStartupCheck)),
        GetModuleHandleW(nullptr), nullptr);
    state.snap = CreateWindowExW(
        0, L"BUTTON", L"Snap groups to edges (Shift bypasses)",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, margin, px(86),
        client_width - margin * 2, px(24), dialog,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(kSnapCheck)),
        GetModuleHandleW(nullptr), nullptr);
    state.hint = CreateWindowExW(
        0, L"STATIC", L"Changes apply immediately.", WS_CHILD | WS_VISIBLE,
        margin, px(116), client_width - margin * 2, px(20), dialog, nullptr,
        GetModuleHandleW(nullptr), nullptr);
    state.ok = CreateWindowExW(0, L"BUTTON", L"OK",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                              client_width - margin - px(84), px(142), px(84), px(28), dialog,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)),
                              GetModuleHandleW(nullptr), nullptr);
    state.cancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                   client_width - margin * 2 - px(84) * 2, px(142), px(84),
                                   px(28), dialog,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)),
                                   GetModuleHandleW(nullptr), nullptr);
    if (!state.label || !state.combo || !state.startup || !state.snap || !state.hint ||
        !state.ok || !state.cancel) {
        DestroyWindow(dialog);
        return;
    }

    const HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    SendMessageW(state.label, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.combo, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.startup, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.snap, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.hint, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.ok, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.cancel, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);

    for (int i = 0; i < 4; ++i) {
        SendMessageW(state.combo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(kFontLabels[i]));
    }
    int current = 0;
    float best = 100.0f;
    for (int i = 0; i < 4; ++i) {
        const float difference = std::fabs(app.user_scale() - kFontScales[i]);
        if (difference < best) {
            best = difference;
            current = i;
        }
    }
    SendMessageW(state.combo, CB_SETCURSEL, current, 0);
    CheckDlgButton(dialog, kStartupCheck, StartupEnabled() ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dialog, kSnapCheck, app.snap_enabled() ? BST_CHECKED : BST_UNCHECKED);
    LayoutSettings(dialog, &state);

    EnableWindow(owner, FALSE);
    ShowWindow(dialog, SW_SHOW);
    SetForegroundWindow(dialog);
    SetFocus(state.combo);

    MSG message{};
    while (!state.done && GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(dialog, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (message.message == WM_QUIT) PostQuitMessage(static_cast<int>(message.wParam));
    if (IsWindow(dialog)) DestroyWindow(dialog);
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
}
