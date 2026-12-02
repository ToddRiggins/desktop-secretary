#include "core/file_ops.h"

#include <windows.h>

#include <string>

#include "core/strings.h"

namespace {

bool IsDirectoryPath(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

}  // namespace

std::wstring UniqueDestination(const std::wstring& folder, const std::wstring& source) {
    if (folder.empty()) return {};
    const std::wstring name = FileNameOf(source);
    if (name.empty()) return {};

    const std::wstring destination = folder + L"\\" + name;
    if (SamePath(source, destination) ||
        GetFileAttributesW(destination.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return destination;
    }

    std::wstring base = name;
    std::wstring extension;
    if (!IsDirectoryPath(source)) {
        const size_t dot = name.find_last_of(L'.');
        if (dot != std::wstring::npos && dot > 0) {
            base = name.substr(0, dot);
            extension = name.substr(dot);
        }
    }
    for (int i = 2; i < 1000; ++i) {
        const std::wstring candidate =
            folder + L"\\" + base + L" (" + std::to_wstring(i) + L")" + extension;
        if (GetFileAttributesW(candidate.c_str()) == INVALID_FILE_ATTRIBUTES) {
            return candidate;
        }
    }
    return {};
}

bool MoveFileToFolder(const std::wstring& source, const std::wstring& folder,
                      std::wstring& destination) {
    destination.clear();
    if (source.empty() || folder.empty()) return false;
    if (GetFileAttributesW(source.c_str()) == INVALID_FILE_ATTRIBUTES) return false;

    destination = UniqueDestination(folder, source);
    if (destination.empty()) return false;
    if (SamePath(source, destination)) return true;
    return MoveFileExW(source.c_str(), destination.c_str(), MOVEFILE_COPY_ALLOWED) != FALSE;
}
