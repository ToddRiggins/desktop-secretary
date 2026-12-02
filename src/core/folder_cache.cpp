#include "core/folder_cache.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <mutex>
#include <string>
#include <vector>

#include "core/app_paths.h"
#include "core/strings.h"

namespace {

constexpr wchar_t kCacheFile[] = L"folder_sizes.ini";
constexpr size_t kMaxCacheBytes = 8 * 1024 * 1024;
constexpr size_t kMaxEntries = 8192;

struct Entry {
    std::wstring path;
    unsigned long long size = 0;
    unsigned long long modified = 0;
};

struct Cache {
    std::mutex mutex;
    std::vector<Entry> entries;
    bool loaded = false;
    bool dirty = false;
};

Cache& Store() {
    static Cache cache;
    return cache;
}

std::wstring CachePath() {
    std::wstring folder = AppDataFolder();
    if (folder.empty()) return {};
    CreateDirectoryW(folder.c_str(), nullptr);
    return folder + L"\\" + kCacheFile;
}

std::wstring ReadAll(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 ||
        size.QuadPart > static_cast<LONGLONG>(kMaxCacheBytes)) {
        CloseHandle(file);
        return {};
    }

    std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    const BOOL ok = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr);
    CloseHandle(file);
    if (!ok || read < 2) return {};

    if (static_cast<unsigned char>(bytes[0]) == 0xFF &&
        static_cast<unsigned char>(bytes[1]) == 0xFE) {
        const size_t units = (read - 2) / sizeof(wchar_t);
        std::wstring text(units, L'\0');
        memcpy(text.data(), bytes.data() + 2, units * sizeof(wchar_t));
        return text;
    }

    const int length = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(read),
                                           nullptr, 0);
    if (length <= 0) return {};
    std::wstring text(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(read), text.data(), length);
    return text;
}

bool WriteAtomic(const std::wstring& path, const std::wstring& text) {
    if (path.empty()) return false;
    const std::wstring temp = path + L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    const WORD bom = 0xFEFF;
    DWORD written = 0;
    bool ok = WriteFile(file, &bom, sizeof(bom), &written, nullptr) != FALSE &&
              written == sizeof(bom);
    if (ok) {
        const DWORD bytes = static_cast<DWORD>(text.size() * sizeof(wchar_t));
        ok = WriteFile(file, text.data(), bytes, &written, nullptr) != FALSE &&
             written == bytes;
    }
    if (ok) ok = FlushFileBuffers(file) != FALSE;
    CloseHandle(file);

    if (!ok ||
        !MoveFileExW(temp.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

void EnsureLoadedLocked() {
    Cache& cache = Store();
    if (cache.loaded) return;
    cache.loaded = true;

    const std::wstring path = CachePath();
    const std::wstring text = ReadAll(path);
    if (text.empty()) return;

    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.empty() || line == L"v1") continue;

        const size_t first = line.find(L'\t');
        const size_t second = first == std::wstring::npos ? std::wstring::npos
                                                          : line.find(L'\t', first + 1);
        if (first == std::wstring::npos || second == std::wstring::npos) continue;
        const std::wstring size_text = line.substr(0, first);
        const std::wstring modified_text = line.substr(first + 1, second - first - 1);
        const std::wstring item_path = line.substr(second + 1);
        if (item_path.empty()) continue;

        wchar_t* end_ptr = nullptr;
        const unsigned long long size = wcstoull(size_text.c_str(), &end_ptr, 10);
        if (end_ptr == size_text.c_str()) continue;
        end_ptr = nullptr;
        const unsigned long long modified = wcstoull(modified_text.c_str(), &end_ptr, 10);
        if (end_ptr == modified_text.c_str()) continue;

        if (cache.entries.size() >= kMaxEntries) break;
        cache.entries.push_back(Entry{item_path, size, modified});
    }
}

}  // namespace

void LoadFolderSizeCache() {
    std::lock_guard<std::mutex> lock(Store().mutex);
    EnsureLoadedLocked();
}

std::optional<FolderSizeCacheEntry> GetFolderSizeCache(const std::wstring& path) {
    if (path.empty()) return std::nullopt;
    std::lock_guard<std::mutex> lock(Store().mutex);
    EnsureLoadedLocked();
    for (const Entry& entry : Store().entries) {
        if (SamePath(entry.path, path)) return FolderSizeCacheEntry{entry.size, entry.modified};
    }
    return std::nullopt;
}

void PutFolderSizeCache(const std::wstring& path, unsigned long long size,
                        unsigned long long modified) {
    if (path.empty()) return;
    std::lock_guard<std::mutex> lock(Store().mutex);
    EnsureLoadedLocked();
    Cache& cache = Store();
    for (Entry& entry : cache.entries) {
        if (!SamePath(entry.path, path)) continue;
        if (entry.size != size || entry.modified != modified) {
            entry.size = size;
            entry.modified = modified;
            cache.dirty = true;
        }
        return;
    }
    if (cache.entries.size() >= kMaxEntries) return;
    cache.entries.push_back(Entry{path, size, modified});
    cache.dirty = true;
}

void RemoveFolderSizeCache(const std::wstring& path) {
    if (path.empty()) return;
    std::lock_guard<std::mutex> lock(Store().mutex);
    EnsureLoadedLocked();
    auto& entries = Store().entries;
    const auto found = std::find_if(entries.begin(), entries.end(), [&](const Entry& entry) {
        return SamePath(entry.path, path);
    });
    if (found == entries.end()) return;
    entries.erase(found);
    Store().dirty = true;
}

void SaveFolderSizeCache() {
    std::lock_guard<std::mutex> lock(Store().mutex);
    Cache& cache = Store();
    EnsureLoadedLocked();
    if (!cache.dirty) return;

    const std::wstring path = CachePath();
    if (path.empty()) return;

    std::wstring text = L"v1\r\n";
    for (const Entry& entry : cache.entries) {
        text += std::to_wstring(entry.size);
        text += L'\t';
        text += std::to_wstring(entry.modified);
        text += L'\t';
        text += entry.path;
        text += L"\r\n";
    }
    if (WriteAtomic(path, text)) cache.dirty = false;
}
