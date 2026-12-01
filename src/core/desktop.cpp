#include "core/desktop.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <vector>

#include "core/app_paths.h"

namespace {

std::wstring Environment(const wchar_t* name) {
    const DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
    if (size == 0) return {};
    std::wstring value(size, L'\0');
    const DWORD written = GetEnvironmentVariableW(name, value.data(), size);
    if (written == 0 || written >= size) return {};
    value.resize(written);
    return value;
}

bool NameLess(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
}

}  // namespace

std::wstring DesktopFolder() {
    const std::wstring profile = Environment(L"USERPROFILE");
    if (IsDevelopmentBuild()) {
        return profile.empty() ? std::wstring() : profile + L"\\Desktop";
    }

    PWSTR known = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &known)) && known) {
        std::wstring folder = known;
        CoTaskMemFree(known);
        return folder;
    }
    return profile.empty() ? std::wstring() : profile + L"\\Desktop";
}

bool IsDirectory(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

std::vector<std::wstring> DesktopPaths() {
    std::vector<std::wstring> folders;
    std::vector<std::wstring> files;

    const std::wstring folder = DesktopFolder();
    if (folder.empty()) return {};

    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW((folder + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return {};

    do {
        if (data.cFileName[0] == L'.' && data.cFileName[1] == L'\0') continue;
        if (data.cFileName[0] == L'.' && data.cFileName[1] == L'.' && data.cFileName[2] == L'\0') continue;
        if ((data.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0) continue;

        std::wstring path = folder + L"\\" + data.cFileName;
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            folders.push_back(std::move(path));
        } else {
            files.push_back(std::move(path));
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);

    std::sort(folders.begin(), folders.end(), NameLess);
    std::sort(files.begin(), files.end(), NameLess);

    folders.reserve(folders.size() + files.size());
    for (std::wstring& file : files) folders.push_back(std::move(file));
    return folders;
}
