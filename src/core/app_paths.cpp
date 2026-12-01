#include "core/app_paths.h"

#include <windows.h>

#include <string>

std::wstring EnvironmentVariable(const wchar_t* name) {
    const DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
    if (size == 0) return {};
    std::wstring value(size, L'\0');
    const DWORD written = GetEnvironmentVariableW(name, value.data(), size);
    if (written == 0 || written >= size) return {};
    value.resize(written);
    return value;
}

namespace {

std::wstring ExecutableDirectory() {
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return {};
    std::wstring directory(path, length);
    const size_t cut = directory.find_last_of(L"\\/");
    if (cut != std::wstring::npos) directory.resize(cut);
    return directory;
}

bool StartsWithIgnoreCase(const std::wstring& text, const std::wstring& prefix) {
    if (text.size() < prefix.size()) return false;
    return _wcsnicmp(text.c_str(), prefix.c_str(), prefix.size()) == 0;
}

bool DetectDevelopmentBuild() {
    const std::wstring directory = ExecutableDirectory();
    if (directory.empty()) return true;

    const std::wstring local = EnvironmentVariable(L"LOCALAPPDATA");
    if (!local.empty()) {
        const std::wstring installed = local + L"\\Programs\\Desktop Secretary";
        if (StartsWithIgnoreCase(directory, installed)) return false;
    }

    // Installed copies always ship the manual next to the executable.
    const std::wstring manual = directory + L"\\docs\\manual.html";
    return GetFileAttributesW(manual.c_str()) == INVALID_FILE_ATTRIBUTES;
}

}  // namespace

bool IsDevelopmentBuild() {
    static const bool development = DetectDevelopmentBuild();
    return development;
}

const wchar_t* AppDisplayName() {
    return IsDevelopmentBuild() ? L"Desktop Secretary Dev" : L"Desktop Secretary";
}

const wchar_t* StartupRunValue() {
    return IsDevelopmentBuild() ? L"DesktopSecretaryDev" : L"DesktopSecretary";
}

std::wstring AppDataFolder() {
    const std::wstring appdata = EnvironmentVariable(L"APPDATA");
    if (appdata.empty()) return {};
    return appdata + L"\\" + (IsDevelopmentBuild() ? L"Desktop Secretary Dev"
                                                   : L"Desktop Secretary");
}

std::wstring LocalAppDataFolder() {
    const std::wstring local = EnvironmentVariable(L"LOCALAPPDATA");
    if (local.empty()) return {};
    return local + L"\\" + (IsDevelopmentBuild() ? L"Desktop Secretary Dev"
                                                 : L"Desktop Secretary");
}
