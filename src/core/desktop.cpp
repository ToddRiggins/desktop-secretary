#include "core/desktop.h"

#include <windows.h>
#include <shlobj.h>

#include "core/app_paths.h"

std::wstring DesktopFolder() {
    const std::wstring profile = EnvironmentVariable(L"USERPROFILE");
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
