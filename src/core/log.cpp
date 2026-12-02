#include "core/log.h"

#include <shlobj.h>
#include <shellapi.h>

#include <cwchar>
#include <mutex>
#include <string>

#include "core/app_paths.h"

namespace {

std::mutex log_mutex;

void AppendLog(const std::wstring& text) {
    const std::wstring folder = AppDataFolder();
    if (folder.empty()) return;
    CreateDirectoryW(folder.c_str(), nullptr);
    const std::wstring path = folder + L"\\app.log";

    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info)) {
        ULARGE_INTEGER size{};
        size.LowPart = info.nFileSizeLow;
        size.HighPart = info.nFileSizeHigh;
        if (size.QuadPart > 1024 * 1024) {
            MoveFileExW(path.c_str(), (path + L".1").c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        }
    }

    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;

    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t stamp[40];
    swprintf_s(stamp, L"%04u-%02u-%02u %02u:%02u:%02u ", now.wYear, now.wMonth, now.wDay,
               now.wHour, now.wMinute, now.wSecond);
    std::wstring line = stamp;
    line += text;
    line += L"\r\n";

    DWORD written = 0;
    WriteFile(file, line.data(), static_cast<DWORD>(line.size() * sizeof(wchar_t)), &written,
              nullptr);
    CloseHandle(file);
}

}  // namespace

std::wstring LogFilePath() {
    const std::wstring folder = AppDataFolder();
    return folder.empty() ? std::wstring() : folder + L"\\app.log";
}

void LogLine(const std::wstring& text) {
    std::lock_guard<std::mutex> lock(log_mutex);
    AppendLog(text);
}

void OpenLogFolder(HWND owner) {
    const std::wstring path = LogFilePath();
    if (path.empty()) return;
    const std::wstring folder = path.substr(0, path.find_last_of(L'\\'));
    ShellExecuteW(owner, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
