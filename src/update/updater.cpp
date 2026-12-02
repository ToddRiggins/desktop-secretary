#include "update/updater.h"

#include <commctrl.h>
#include <shellapi.h>
#include <winhttp.h>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#include "app.h"
#include "core/app_paths.h"
#include "core/digest.h"
#include "core/version.h"
#include "update/update_logic.h"

namespace {

std::wstring Utf8ToWide(const std::string& text);

constexpr wchar_t kUpdateTitle[] = L"Desktop Secretary update";
constexpr wchar_t kReleasePage[] =
    L"https://github.com/ToddRiggins/desktop-secretary-releases/releases/latest";
constexpr wchar_t kProgressClass[] = L"DesktopSecretaryUpdateProgress";
constexpr wchar_t kCheckClass[] = L"DesktopSecretaryUpdateCheck";

struct UpdateCheck {
    bool success = false;
    bool available = false;
    bool rejected_for_digest = false;
    std::wstring version;
    std::wstring url;
    std::wstring digest;
};

struct UpdatePreferences {
    long long last_check = 0;
};

std::wstring UpdatePreferencesPath() {
    const std::wstring folder = AppDataFolder();
    return folder.empty() ? std::wstring() : folder + L"\\updates.ini";
}

long long UnixNow() {
    return static_cast<long long>(std::chrono::duration_cast<std::chrono::seconds>(
                                      std::chrono::system_clock::now().time_since_epoch())
                                      .count());
}

UpdatePreferences LoadUpdatePreferences() {
    UpdatePreferences prefs;
    const std::wstring path = UpdatePreferencesPath();
    if (path.empty()) return prefs;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return prefs;
    char bytes[2048] = {};
    DWORD read = 0;
    ReadFile(file, bytes, sizeof(bytes) - 1, &read, nullptr);
    CloseHandle(file);
    const std::wstring text = Utf8ToWide(std::string(bytes, read));
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.rfind(L"last_check=", 0) == 0) {
            prefs.last_check = _wtoi64(line.c_str() + 11);
        }
    }
    return prefs;
}

void SaveUpdatePreferences(const UpdatePreferences& prefs) {
    const std::wstring path = UpdatePreferencesPath();
    if (path.empty()) return;
    std::string text = "last_check=" + std::to_string(prefs.last_check) + "\r\n";
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(file);
}

std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(),
                        length);
    return wide;
}

bool HttpGet(const std::wstring& host, const std::wstring& path, std::string& body,
             const std::atomic<bool>* cancel = nullptr) {
    HINTERNET session = WinHttpOpen(L"DesktopSecretary/0.3",
                                    WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) return false;
    WinHttpSetTimeouts(session, 5000, 5000, 8000, 8000);

    HINTERNET connection =
        WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connection) {
        WinHttpCloseHandle(session);
        return false;
    }

    HINTERNET request =
        WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                           WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request) {
        WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return false;
    }

    WinHttpAddRequestHeaders(
        request,
        L"Accept: application/vnd.github+json\r\nUser-Agent: DesktopSecretary\r\n",
        static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);

    bool ok = WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                 WINHTTP_NO_REQUEST_DATA, 0, 0, 0) != FALSE &&
              WinHttpReceiveResponse(request, nullptr) != FALSE;

    DWORD status = 0;
    DWORD status_size = sizeof(status);
    if (ok) {
        ok = WinHttpQueryHeaders(request,
                                 WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                                 WINHTTP_NO_HEADER_INDEX) != FALSE &&
             status == 200;
    }

    while (ok) {
        if (cancel && cancel->load()) {
            ok = false;
            break;
        }
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) {
            ok = false;
            break;
        }
        if (available == 0) break;
        std::string chunk(available, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request, chunk.data(), available, &read)) {
            ok = false;
            break;
        }
        if (read == 0) break;
        body.append(chunk.data(), read);
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return ok;
}

std::wstring JsonString(const std::wstring& json, size_t start, const wchar_t* key) {
    const std::wstring needle = L"\"" + std::wstring(key) + L"\"";
    size_t pos = json.find(needle, start);
    if (pos == std::wstring::npos) return {};
    pos = json.find(L':', pos + needle.size());
    if (pos == std::wstring::npos) return {};
    pos = json.find(L'"', pos + 1);
    if (pos == std::wstring::npos) return {};

    std::wstring value;
    for (size_t i = pos + 1; i < json.size(); ++i) {
        const wchar_t c = json[i];
        if (c == L'\\' && i + 1 < json.size()) {
            const wchar_t escape = json[++i];
            if (escape == L'"' || escape == L'\\' || escape == L'/') {
                value += escape;
            } else if (escape == L'n') {
                value += L'\n';
            } else if (escape == L't') {
                value += L'\t';
            } else {
                value += escape;
            }
            continue;
        }
        if (c == L'"') break;
        value += c;
    }
    return value;
}

std::wstring JsonStringRange(const std::wstring& json, size_t start, size_t end,
                             const wchar_t* key) {
    const std::wstring needle = L"\"" + std::wstring(key) + L"\"";
    size_t pos = json.find(needle, start);
    if (pos == std::wstring::npos || pos >= end) return {};
    pos = json.find(L':', pos + needle.size());
    if (pos == std::wstring::npos || pos >= end) return {};
    pos = json.find(L'"', pos + 1);
    if (pos == std::wstring::npos || pos >= end) return {};

    std::wstring value;
    for (size_t i = pos + 1; i < end; ++i) {
        const wchar_t c = json[i];
        if (c == L'\\' && i + 1 < end) {
            const wchar_t escape = json[++i];
            if (escape == L'"' || escape == L'\\' || escape == L'/') {
                value += escape;
            } else if (escape == L'n') {
                value += L'\n';
            } else if (escape == L't') {
                value += L'\t';
            } else {
                value += escape;
            }
            continue;
        }
        if (c == L'"') break;
        value += c;
    }
    return value;
}

bool JsonBool(const std::wstring& json, size_t start, size_t end, const wchar_t* key,
              bool& value) {
    const std::wstring needle = L"\"" + std::wstring(key) + L"\"";
    size_t pos = json.find(needle, start);
    if (pos == std::wstring::npos || pos >= end) return false;
    pos = json.find(L':', pos + needle.size());
    if (pos == std::wstring::npos || pos >= end) return false;
    ++pos;
    while (pos < end && (json[pos] == L' ' || json[pos] == L'\t' || json[pos] == L'\r' ||
                          json[pos] == L'\n')) {
        ++pos;
    }
    if (pos + 4 <= end && json.compare(pos, 4, L"true") == 0) {
        value = true;
        return true;
    }
    if (pos + 5 <= end && json.compare(pos, 5, L"false") == 0) {
        value = false;
        return true;
    }
    return false;
}

ReleaseCandidate ParseReleaseCandidate(const std::wstring& json, size_t pos, size_t end) {
    ReleaseCandidate release;
    release.version = JsonString(json, pos, L"tag_name");

    bool draft = false;
    bool prerelease = false;
    if (JsonBool(json, pos, end, L"draft", draft)) release.draft = draft;
    if (JsonBool(json, pos, end, L"prerelease", prerelease)) {
        release.prerelease = prerelease;
    }

    const size_t assets = json.find(L"\"assets\"", pos);
    if (assets != std::wstring::npos && assets < end) {
        size_t name_pos = assets;
        while ((name_pos = json.find(L"\"name\"", name_pos)) != std::wstring::npos &&
               name_pos < end) {
            size_t asset_end = json.find(L"\"name\"", name_pos + 6);
            if (asset_end == std::wstring::npos || asset_end > end) asset_end = end;
            ReleaseAsset asset;
            asset.name = JsonStringRange(json, name_pos, asset_end, L"name");
            asset.url = JsonStringRange(json, name_pos, asset_end, L"browser_download_url");
            asset.digest = JsonStringRange(json, name_pos, asset_end, L"digest");
            if (!asset.name.empty()) release.assets.push_back(std::move(asset));
            name_pos = asset_end;
        }
    }
    return release;
}

UpdateCheck QueryLatestRelease(const std::atomic<bool>* cancel = nullptr) {
    UpdateCheck check;
    const std::wstring path = L"/repos/" + std::wstring(kUpdateRepoOwner) + L"/" +
                              kUpdateRepoName + L"/releases?per_page=10";
    std::string body;
    if (cancel && cancel->load()) return check;
    if (!HttpGet(L"api.github.com", path, body, cancel)) return check;

    const std::wstring json = Utf8ToWide(body);
    if (json.empty()) return check;
    check.success = true;

    std::vector<ReleaseCandidate> releases;
    size_t pos = 0;
    while ((pos = json.find(L"\"tag_name\"", pos)) != std::wstring::npos) {
        if (cancel && cancel->load()) return check;
        size_t next = json.find(L"\"tag_name\"", pos + 10);
        if (next == std::wstring::npos) next = json.size();
        releases.push_back(ParseReleaseCandidate(json, pos, next));
        pos = next;
    }

    const UpdateSelection selected = SelectUpdate(releases, kAppVersion);
    if (selected.available) {
        check.available = true;
        check.version = selected.version;
        check.url = selected.url;
        check.digest = selected.digest;
    } else {
        for (const ReleaseCandidate& release : releases) {
            if (!release.draft && !release.prerelease &&
                IsNewerVersion(release.version, kAppVersion)) {
                check.rejected_for_digest = true;
                break;
            }
        }

        // The release-list endpoint can lag behind a newly published release. Ask the
        // latest-release endpoint as well so a new update does not appear to be missing.
        std::string latest_body;
        const std::wstring latest_path = L"/repos/" + std::wstring(kUpdateRepoOwner) + L"/" +
                                         kUpdateRepoName + L"/releases/latest";
        if (HttpGet(L"api.github.com", latest_path, latest_body, cancel)) {
            const std::wstring latest_json = Utf8ToWide(latest_body);
            if (!latest_json.empty()) {
                const ReleaseCandidate latest =
                    ParseReleaseCandidate(latest_json, 0, latest_json.size());
                const UpdateSelection latest_selected = SelectUpdate({latest}, kAppVersion);
                if (latest_selected.available) {
                    check.available = true;
                    check.version = latest_selected.version;
                    check.url = latest_selected.url;
                    check.digest = latest_selected.digest;
                } else if (!latest.draft && !latest.prerelease &&
                           IsNewerVersion(latest.version, kAppVersion)) {
                    check.rejected_for_digest = true;
                }
            }
        }
    }
    return check;
}
int AskDialog(HWND owner, const wchar_t* instruction, const wchar_t* content,
              const wchar_t* accept_label, const wchar_t* cancel_label) {
    TASKDIALOG_BUTTON buttons[] = {{IDYES, accept_label}, {IDCANCEL, cancel_label}};
    TASKDIALOGCONFIG config{};
    config.cbSize = sizeof(config);
    config.hwndParent = owner;
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    config.pszWindowTitle = kUpdateTitle;
    config.pszMainIcon = TD_INFORMATION_ICON;
    config.pszMainInstruction = instruction;
    config.pszContent = content;
    config.cButtons = 2;
    config.pButtons = buttons;
    config.nDefaultButton = IDYES;

    int button = IDCANCEL;
    if (SUCCEEDED(TaskDialogIndirect(&config, &button, nullptr, nullptr))) {
        return button;
    }
    const int fallback = MessageBoxW(owner, content, kUpdateTitle,
                                     MB_YESNO | MB_ICONINFORMATION);
    return fallback == IDYES ? IDYES : IDCANCEL;
}

int AskUpdateDialog(HWND owner, const wchar_t* instruction, const wchar_t* content) {
    TASKDIALOG_BUTTON buttons[] = {
        {IDYES, L"Download"},
        {IDCANCEL, L"Cancel"},
    };
    TASKDIALOGCONFIG config{};
    config.cbSize = sizeof(config);
    config.hwndParent = owner;
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    config.pszWindowTitle = kUpdateTitle;
    config.pszMainIcon = TD_INFORMATION_ICON;
    config.pszMainInstruction = instruction;
    config.pszContent = content;
    config.cButtons = 2;
    config.pButtons = buttons;
    config.nDefaultButton = IDYES;

    int button = IDCANCEL;
    if (SUCCEEDED(TaskDialogIndirect(&config, &button, nullptr, nullptr))) {
        return button;
    }
    return MessageBoxW(owner, content, kUpdateTitle, MB_YESNO | MB_ICONINFORMATION) == IDYES
               ? IDYES
               : IDCANCEL;
}

struct DownloadJob {
    std::wstring url;
    std::wstring destination;
    std::wstring expected_digest;
    std::atomic<long long> downloaded{0};
    std::atomic<long long> total{0};
    std::atomic<bool> done{false};
    std::atomic<bool> ok{false};
    std::atomic<bool> cancel{false};
    std::atomic<bool> digest_mismatch{false};
};

void DownloadWorker(DownloadJob* job) {
    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    components.dwHostNameLength = static_cast<DWORD>(-1);
    components.dwUrlPathLength = static_cast<DWORD>(-1);
    components.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(job->url.c_str(), 0, 0, &components)) {
        job->done = true;
        return;
    }

    const std::wstring host(components.lpszHostName, components.dwHostNameLength);
    std::wstring path(components.lpszUrlPath, components.dwUrlPathLength);
    if (components.dwExtraInfoLength > 0) {
        path.append(components.lpszExtraInfo, components.dwExtraInfoLength);
    }
    const bool secure = components.nScheme == INTERNET_SCHEME_HTTPS;

    HINTERNET session = WinHttpOpen(L"DesktopSecretary/0.3",
                                    WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET connection = nullptr;
    HINTERNET request = nullptr;
    HANDLE file = INVALID_HANDLE_VALUE;

    if (session) {
        WinHttpSetTimeouts(session, 5000, 5000, 15000, 15000);
        connection = WinHttpConnect(session, host.c_str(), components.nPort, 0);
    }
    if (connection) {
        request = WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr,
                                     WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                     secure ? WINHTTP_FLAG_SECURE : 0);
    }
    if (request) {
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
        WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
        WinHttpAddRequestHeaders(request, L"User-Agent: DesktopSecretary\r\n",
                                 static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);
    }

    bool ok = request && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(request, nullptr);

    DWORD status = 0;
    DWORD status_size = sizeof(status);
    if (ok) {
        ok = WinHttpQueryHeaders(request,
                                 WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                                 WINHTTP_NO_HEADER_INDEX) &&
             status == 200;
    }

    DWORD length = 0;
    DWORD length_size = sizeof(length);
    if (ok) {
        WinHttpQueryHeaders(request,
                            WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &length, &length_size,
                            WINHTTP_NO_HEADER_INDEX);
        job->total = length;
    }

    if (ok) {
        file = CreateFileW(job->destination.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
        ok = file != INVALID_HANDLE_VALUE;
    }

    std::vector<char> buffer;
    while (ok && !job->cancel) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) {
            ok = false;
            break;
        }
        if (available == 0) break;

        buffer.resize(available);
        DWORD read = 0;
        if (!WinHttpReadData(request, buffer.data(), available, &read)) {
            ok = false;
            break;
        }
        if (read == 0) {
            ok = false;
            break;
        }

        DWORD written = 0;
        if (!WriteFile(file, buffer.data(), read, &written, nullptr) || written != read) {
            ok = false;
            break;
        }
        job->downloaded += read;
    }

    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    if (session) WinHttpCloseHandle(session);

    if (job->cancel || !ok) {
        DeleteFileW(job->destination.c_str());
        job->ok = false;
    } else if (job->total > 0 && job->downloaded.load() != job->total.load()) {
        DeleteFileW(job->destination.c_str());
        job->ok = false;
    } else {
        std::wstring expected;
        std::wstring actual;
        if (!ParseSha256Digest(job->expected_digest, expected) ||
            !FileSha256(job->destination, actual) || expected != actual) {
            job->digest_mismatch = true;
            DeleteFileW(job->destination.c_str());
            job->ok = false;
        } else {
            job->ok = true;
        }
    }
    job->done = true;
}

struct ProgressState {
    DownloadJob* job = nullptr;
    HWND progress = nullptr;
    HWND status = nullptr;
    HWND cancel = nullptr;
    bool finished = false;
};

void UpdateProgressWindow(ProgressState* state) {
    const long long downloaded = state->job->downloaded.load();
    const long long total = state->job->total.load();
    wchar_t text[256];
    if (total > 0) {
        const int percent =
            static_cast<int>(std::min<long long>(100, downloaded * 100 / total));
        SendMessageW(state->progress, PBM_SETPOS, percent, 0);
        swprintf_s(text, L"Downloading update... %d%% (%lld of %lld KB)", percent,
                   downloaded / 1024, total / 1024);
    } else {
        SendMessageW(state->progress, PBM_SETMARQUEE, TRUE, 30);
        swprintf_s(text, L"Downloading update... %lld KB", downloaded / 1024);
    }
    SetWindowTextW(state->status, text);
}

LRESULT CALLBACK ProgressProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    ProgressState* state =
        reinterpret_cast<ProgressState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        state = static_cast<ProgressState*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }

    switch (message) {
    case WM_TIMER:
        if (state && state->job) {
            if (state->job->done) {
                state->finished = true;
                KillTimer(window, 1);
                DestroyWindow(window);
            } else {
                UpdateProgressWindow(state);
            }
        }
        return 0;

    case WM_COMMAND:
        if (state && LOWORD(wparam) == IDCANCEL) {
            state->job->cancel = true;
            EnableWindow(state->cancel, FALSE);
            SetWindowTextW(state->status, L"Cancelling...");
        }
        return 0;

    case WM_CLOSE:
        if (state) {
            state->job->cancel = true;
            EnableWindow(state->cancel, FALSE);
            SetWindowTextW(state->status, L"Cancelling...");
        }
        return 0;

    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

void CenterOnOwnerOrWorkArea(HWND owner, int width, int height, int& x, int& y);

bool DownloadWithProgress(HWND owner, const std::wstring& url, const std::wstring& destination,
                          const std::wstring& expected_digest) {
    static ATOM atom = 0;
    if (atom == 0) {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = ProgressProc;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        window_class.lpszClassName = kProgressClass;
        atom = RegisterClassExW(&window_class);
        if (atom == 0) return false;
    }

    DownloadJob job;
    job.url = url;
    job.destination = destination;
    job.expected_digest = expected_digest;
    ProgressState state;
    state.job = &job;

    const UINT dpi = GetDpiForWindow(owner);
    const float scale = static_cast<float>(dpi) / 96.0f;
    const auto px = [scale](int value) {
        return static_cast<int>(std::lround(static_cast<double>(value) * scale));
    };
    const int client_width = px(420);
    const int client_height = px(150);
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT rect{0, 0, client_width, client_height};
    AdjustWindowRectEx(&rect, style, FALSE, WS_EX_DLGMODALFRAME);
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    int x = 0;
    int y = 0;
    CenterOnOwnerOrWorkArea(owner, width, height, x, y);

    HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, kProgressClass,
                                  kUpdateTitle, style, x, y, width, height, owner, nullptr,
                                  GetModuleHandleW(nullptr), &state);
    if (!dialog) return false;

    const int margin = px(16);
    state.status = CreateWindowExW(0, L"STATIC", L"Preparing download...",
                                   WS_CHILD | WS_VISIBLE, margin, px(16),
                                   client_width - margin * 2, px(36), dialog, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
    state.progress = CreateWindowExW(0, PROGRESS_CLASSW, nullptr,
                                     WS_CHILD | WS_VISIBLE | PBS_SMOOTH, margin, px(58),
                                     client_width - margin * 2, px(20), dialog,
                                     reinterpret_cast<HMENU>(static_cast<INT_PTR>(100)),
                                     GetModuleHandleW(nullptr), nullptr);
    state.cancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP, client_width - margin - px(84),
                                   px(108), px(84), px(28), dialog,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)),
                                   GetModuleHandleW(nullptr), nullptr);
    if (!state.status || !state.progress || !state.cancel) {
        DestroyWindow(dialog);
        return false;
    }

    const HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    SendMessageW(state.status, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.progress, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.cancel, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.progress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));

    std::thread worker(DownloadWorker, &job);

    if (owner && IsWindow(owner)) EnableWindow(owner, FALSE);
    ShowWindow(dialog, SW_SHOW);
    SetForegroundWindow(dialog);
    SetTimer(dialog, 1, 100, nullptr);

    MSG message{};
    while (!state.finished && GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(dialog, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (message.message == WM_QUIT) PostQuitMessage(static_cast<int>(message.wParam));

    if (!state.finished) job.cancel = true;
    worker.join();
    if (IsWindow(dialog)) DestroyWindow(dialog);
    if (owner && IsWindow(owner)) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }

    if (!job.ok) DeleteFileW(destination.c_str());
    return job.ok && !job.cancel;
}

struct CheckJob {
    UpdateCheck result;
    std::atomic<bool> done{false};
    std::atomic<bool> cancel{false};
};

struct CheckProgressState {
    CheckJob* job = nullptr;
    HWND status = nullptr;
    HWND cancel = nullptr;
    bool finished = false;
};

void CancelCheck(CheckProgressState* state) {
    if (!state || !state->job) return;
    state->job->cancel = true;
    EnableWindow(state->cancel, FALSE);
    SetWindowTextW(state->status, L"Cancelling...");
}

LRESULT CALLBACK CheckProgressProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    CheckProgressState* state =
        reinterpret_cast<CheckProgressState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        state = static_cast<CheckProgressState*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }

    switch (message) {
    case WM_TIMER:
        if (state && state->job && state->job->done) {
            state->finished = true;
            KillTimer(window, 1);
            DestroyWindow(window);
        }
        return 0;

    case WM_COMMAND:
        if (state && LOWORD(wparam) == IDCANCEL) CancelCheck(state);
        return 0;

    case WM_CLOSE:
        if (state) CancelCheck(state);
        return 0;

    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

void CenterOnOwnerOrWorkArea(HWND owner, int width, int height, int& x, int& y) {
    RECT area{};
    bool have_area = false;
    if (owner && IsWindow(owner) && IsWindowVisible(owner)) {
        RECT owner_rect{};
        if (GetWindowRect(owner, &owner_rect) && owner_rect.right > owner_rect.left &&
            owner_rect.bottom > owner_rect.top) {
            area = owner_rect;
            have_area = true;
        }
    }
    if (!have_area) {
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTOPRIMARY), &monitor)) {
            area = monitor.rcWork;
            have_area = true;
        }
    }
    if (!have_area) {
        x = 0;
        y = 0;
        return;
    }
    x = area.left + ((area.right - area.left) - width) / 2;
    y = area.top + ((area.bottom - area.top) - height) / 2;
}

bool CheckWithProgress(HWND owner, UpdateCheck& result, bool& cancelled) {
    cancelled = false;
    static ATOM atom = 0;
    if (atom == 0) {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = CheckProgressProc;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        window_class.lpszClassName = kCheckClass;
        atom = RegisterClassExW(&window_class);
        if (atom == 0) return false;
    }

    CheckJob job;
    CheckProgressState state;
    state.job = &job;

    const UINT dpi = owner ? GetDpiForWindow(owner) : GetDpiForSystem();
    const float scale = static_cast<float>(dpi) / 96.0f;
    const auto px = [scale](int value) {
        return static_cast<int>(std::lround(static_cast<double>(value) * scale));
    };
    const int client_width = px(420);
    const int client_height = px(132);
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT rect{0, 0, client_width, client_height};
    AdjustWindowRectEx(&rect, style, FALSE, WS_EX_DLGMODALFRAME);
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    int x = 0;
    int y = 0;
    CenterOnOwnerOrWorkArea(owner, width, height, x, y);

    HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, kCheckClass,
                                  kUpdateTitle, style, x, y, width, height, owner, nullptr,
                                  GetModuleHandleW(nullptr), &state);
    if (!dialog) return false;

    const int margin = px(16);
    state.status = CreateWindowExW(0, L"STATIC", L"Checking for updates...",
                                   WS_CHILD | WS_VISIBLE, margin, px(16),
                                   client_width - margin * 2, px(36), dialog, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
    HWND progress = CreateWindowExW(0, PROGRESS_CLASSW, nullptr,
                                    WS_CHILD | WS_VISIBLE | PBS_SMOOTH | PBS_MARQUEE, margin,
                                    px(58), client_width - margin * 2, px(20), dialog,
                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(100)),
                                    GetModuleHandleW(nullptr), nullptr);
    state.cancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
                                   WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                   client_width - margin - px(84), px(88), px(84), px(28),
                                   dialog,
                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)),
                                   GetModuleHandleW(nullptr), nullptr);
    if (!state.status || !progress || !state.cancel) {
        DestroyWindow(dialog);
        return false;
    }

    const HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    SendMessageW(state.status, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(progress, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.cancel, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(progress, PBM_SETMARQUEE, TRUE, 30);

    std::thread worker([&job] {
        job.result = QueryLatestRelease(&job.cancel);
        job.done = true;
    });

    if (owner && IsWindow(owner)) EnableWindow(owner, FALSE);
    ShowWindow(dialog, SW_SHOW);
    SetForegroundWindow(dialog);
    SetTimer(dialog, 1, 100, nullptr);

    MSG message{};
    while (!state.finished && GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(dialog, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    const bool quit_requested = message.message == WM_QUIT;
    if (quit_requested) PostQuitMessage(static_cast<int>(message.wParam));

    const bool was_cancelled = job.cancel;
    if (!state.finished) job.cancel = true;
    worker.join();
    if (IsWindow(dialog)) DestroyWindow(dialog);
    if (owner && IsWindow(owner)) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }

    result = std::move(job.result);
    cancelled = was_cancelled || quit_requested;
    return !cancelled;
}

std::wstring TempInstallerPath(const std::wstring& version) {
    std::wstring safe;
    for (wchar_t c : version) {
        if ((c >= L'0' && c <= L'9') || c == L'.') safe += c;
    }
    if (safe.empty()) safe = L"latest";

    wchar_t directory[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, directory) == 0) return {};
    return std::wstring(directory) + L"DesktopSecretary-Setup-" + safe + L".exe";
}

}  // namespace

void ShowUpdateFallback(HWND owner, const wchar_t* instruction, const wchar_t* content) {
    TASKDIALOG_BUTTON buttons[] = {{IDYES, L"Open download page"}, {IDCANCEL, L"Close"}};
    TASKDIALOGCONFIG config{};
    config.cbSize = sizeof(config);
    config.hwndParent = owner;
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    config.pszWindowTitle = kUpdateTitle;
    config.pszMainIcon = TD_WARNING_ICON;
    config.pszMainInstruction = instruction;
    config.pszContent = content;
    config.cButtons = 2;
    config.pButtons = buttons;
    config.nDefaultButton = IDYES;

    int button = IDCANCEL;
    if (SUCCEEDED(TaskDialogIndirect(&config, &button, nullptr, nullptr)) && button == IDYES) {
        ShellExecuteW(owner, L"open", kReleasePage, nullptr, nullptr, SW_SHOWNORMAL);
    }
}


void CheckForUpdates(HWND owner) {
    if (IsDevelopmentBuild()) {
        MessageBoxW(owner,
                    L"Update checks are disabled for development builds so they cannot "
                    L"replace the installed app.",
                    kUpdateTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }

    static std::atomic<bool> checking{false};
    bool expected = false;
    if (!checking.compare_exchange_strong(expected, true)) {
        MessageBoxW(owner, L"An update check is already running.", kUpdateTitle,
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    struct CheckingGuard {
        std::atomic<bool>& flag;
        ~CheckingGuard() { flag = false; }
    } guard{checking};

    UpdateCheck check;
    bool cancelled = false;
    if (!CheckWithProgress(owner, check, cancelled)) {
        if (!cancelled) {
            ShowUpdateFallback(owner, L"Could not check for updates.",
                               L"Check your internet connection, or open the release page "
                               L"and download the latest installer manually.");
        }
        return;
    }

    if (!check.success) {
        ShowUpdateFallback(owner, L"Could not check for updates.",
                           L"Check your internet connection, or open the release page and "
                           L"download the latest installer manually.");
        return;
    }

    UpdatePreferences prefs = LoadUpdatePreferences();
    prefs.last_check = UnixNow();
    SaveUpdatePreferences(prefs);

    if (!check.available) {
        if (check.rejected_for_digest) {
            MessageBoxW(owner,
                        L"A newer release is available, but it has no SHA-256 digest to "
                        L"verify. Desktop Secretary will not download an unverified "
                        L"installer. Open the release page manually if you accept that risk.",
                        kUpdateTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        std::wstring message = L"Desktop Secretary is up to date (";
        message += kAppVersion;
        message += L").";
        MessageBoxW(owner, message.c_str(), kUpdateTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }

    ShowUpdatePrompt(owner, UpdateInfo{check.version, check.url, check.digest});
}

void ShowUpdatePrompt(HWND owner, const UpdateInfo& update) {
    std::wstring content = L"Version ";
    content += update.version;
    content += L" is available. You are running ";
    content += kAppVersion;
    content += L".\n\nDownload and install it now?";

    if (AskUpdateDialog(owner, L"A new version is available.", content.c_str()) != IDYES) {
        return;
    }

    const std::wstring destination = TempInstallerPath(update.version);
    if (destination.empty()) {
        ShowUpdateFallback(owner, L"Could not build a download path.",
                           L"Open the release page and download the installer manually.");
        return;
    }

    if (!DownloadWithProgress(owner, update.url, destination, update.digest)) {
        ShowUpdateFallback(owner, L"The update could not be downloaded or verified.",
                           L"The download failed its SHA-256 integrity check, or was "
                           L"interrupted. Open the release page and download the installer "
                           L"manually.");
        return;
    }

    const int install = AskDialog(owner, L"Update downloaded and verified.",
                                  L"Run the installer now? Desktop Secretary will close.",
                                  L"Install now", L"Later");
    if (install == IDYES) {
        const HINSTANCE result =
            ShellExecuteW(owner, L"open", destination.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(result) <= 32) {
            ShowUpdateFallback(owner, L"The installer could not be launched.",
                               L"Open the release page and download the installer manually.");
            return;
        }

        HWND host = FindWindowW(kHostWindowClass, AppDisplayName());
        if (host) {
            PostMessageW(host, kShutdownMessage, 0, 0);
        } else {
            PostQuitMessage(0);
        }
    }
}
void StartAutomaticUpdateCheck(HWND notify_window) {
    if (IsDevelopmentBuild()) return;
    const UpdatePreferences cached = LoadUpdatePreferences();
    if (cached.last_check > 0 && UnixNow() - cached.last_check < 24 * 60 * 60) return;

    std::thread([notify_window]() {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        const UpdateCheck check = QueryLatestRelease();
        if (!check.success) return;

        UpdatePreferences prefs = LoadUpdatePreferences();
        prefs.last_check = UnixNow();
        SaveUpdatePreferences(prefs);
        if (!check.available) return;

        auto* info = new UpdateInfo{check.version, check.url, check.digest};
        if (!PostMessageW(notify_window, kUpdateAvailableMessage, 0,
                          reinterpret_cast<LPARAM>(info))) {
            delete info;
        }
    }).detach();
}

void CleanupTempInstallers() {
    wchar_t temp[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, temp) == 0) return;
    const std::wstring pattern = std::wstring(temp) + L"DesktopSecretary-Setup-*.exe";
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW(pattern.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return;

    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER now_value{now.dwLowDateTime, now.dwHighDateTime};
    constexpr unsigned long long kDay = 24ULL * 60 * 60 * 10000000ULL;
    do {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
        ULARGE_INTEGER modified{data.ftLastWriteTime.dwLowDateTime,
                                data.ftLastWriteTime.dwHighDateTime};
        if (now_value.QuadPart > modified.QuadPart &&
            now_value.QuadPart - modified.QuadPart > kDay) {
            const std::wstring path = std::wstring(temp) + data.cFileName;
            DeleteFileW(path.c_str());
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
}
