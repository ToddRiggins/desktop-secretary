#include "core/folder_cache.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/app_paths.h"
#include "core/strings.h"

namespace {

constexpr wchar_t kCacheFile[] = L"folder_sizes.ini";
constexpr size_t kMaxCacheBytes = 64 * 1024 * 1024;
constexpr size_t kMaxEntries = 8192;

struct Entry {
    std::wstring path;
    unsigned long long size = 0;
    unsigned long long modified = 0;
    std::shared_ptr<FolderSizeIndex> index;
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

bool ParseU64(const std::wstring& text, unsigned long long& value) {
    if (text.empty()) return false;
    wchar_t* end = nullptr;
    value = wcstoull(text.c_str(), &end, 10);
    return end != text.c_str() && *end == L'\0';
}

bool SplitCacheLine(const std::wstring& line, std::wstring& first, std::wstring& second,
                    std::wstring& rest) {
    const size_t a = line.find(L'\t');
    if (a == std::wstring::npos) return false;
    const size_t b = line.find(L'\t', a + 1);
    if (b == std::wstring::npos) return false;
    first = line.substr(0, a);
    second = line.substr(a + 1, b - a - 1);
    rest = line.substr(b + 1);
    return !rest.empty();
}

void EnsureLoadedLocked() {
    Cache& cache = Store();
    if (cache.loaded) return;
    cache.loaded = true;

    const std::wstring text = ReadAll(CachePath());
    if (text.empty()) return;

    Entry* current = nullptr;
    bool version2 = false;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.empty()) continue;
        if (line == L"v2") {
            version2 = true;
            continue;
        }
        if (line == L"v1") {
            version2 = false;
            continue;
        }

        if (version2 && line.size() >= 2 && line[0] == L'F' && line[1] == L'\t') {
            std::wstring size_text;
            std::wstring modified_text;
            std::wstring path_text;
            if (!SplitCacheLine(line.substr(2), size_text, modified_text, path_text)) continue;
            unsigned long long size = 0;
            unsigned long long modified = 0;
            if (!ParseU64(size_text, size) || !ParseU64(modified_text, modified)) continue;
            if (cache.entries.size() >= kMaxEntries) break;
            Entry entry;
            entry.path = std::move(path_text);
            entry.size = size;
            entry.modified = modified;
            entry.index = std::make_shared<FolderSizeIndex>();
            entry.index->total = size;
            cache.entries.push_back(std::move(entry));
            current = &cache.entries.back();
            continue;
        }

        if (version2 && line.size() >= 2 && line[0] == L'D' && line[1] == L'\t' &&
            current && current->index) {
            std::wstring direct_text;
            std::wstring recursive_text;
            std::wstring path_text;
            if (!SplitCacheLine(line.substr(2), direct_text, recursive_text, path_text)) continue;
            unsigned long long direct = 0;
            unsigned long long recursive = 0;
            if (!ParseU64(direct_text, direct) || !ParseU64(recursive_text, recursive)) continue;
            current->index->direct[path_text] = direct;
            current->index->recursive[path_text] = recursive;
            continue;
        }

        // Legacy v1 records: size<TAB>modified<TAB>path.
        if (!version2) {
            const size_t first = line.find(L'\t');
            const size_t second =
                first == std::wstring::npos ? std::wstring::npos : line.find(L'\t', first + 1);
            if (first == std::wstring::npos || second == std::wstring::npos) continue;
            unsigned long long size = 0;
            unsigned long long modified = 0;
            if (!ParseU64(line.substr(0, first), size) ||
                !ParseU64(line.substr(first + 1, second - first - 1), modified)) {
                continue;
            }
            const std::wstring item_path = line.substr(second + 1);
            if (item_path.empty()) continue;
            if (cache.entries.size() >= kMaxEntries) break;
            cache.entries.push_back(Entry{item_path, size, modified, nullptr});
            current = nullptr;
        }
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
        if (SamePath(entry.path, path)) {
            return FolderSizeCacheEntry{entry.size, entry.modified, entry.index};
        }
    }
    return std::nullopt;
}

void PutFolderSizeCache(const std::wstring& path, unsigned long long size,
                        unsigned long long modified,
                        std::shared_ptr<FolderSizeIndex> index) {
    if (path.empty()) return;
    std::lock_guard<std::mutex> lock(Store().mutex);
    EnsureLoadedLocked();
    Cache& cache = Store();
    for (Entry& entry : cache.entries) {
        if (!SamePath(entry.path, path)) continue;
        if (entry.size != size || entry.modified != modified || index) {
            entry.size = size;
            entry.modified = modified;
            if (index) entry.index = std::move(index);
            cache.dirty = true;
        }
        return;
    }
    if (cache.entries.size() >= kMaxEntries) return;
    Entry entry;
    entry.path = path;
    entry.size = size;
    entry.modified = modified;
    entry.index = std::move(index);
    cache.entries.push_back(std::move(entry));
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

    std::wstring text = L"v2\r\n";
    for (const Entry& entry : cache.entries) {
        text += L"F\t";
        text += std::to_wstring(entry.size);
        text += L'\t';
        text += std::to_wstring(entry.modified);
        text += L'\t';
        text += entry.path;
        text += L"\r\n";
        if (!entry.index) continue;
        for (const auto& directory : entry.index->direct) {
            const auto recursive = entry.index->recursive.find(directory.first);
            if (recursive == entry.index->recursive.end()) continue;
            text += L"D\t";
            text += std::to_wstring(directory.second);
            text += L'\t';
            text += std::to_wstring(recursive->second);
            text += L'\t';
            text += directory.first;
            text += L"\r\n";
        }
    }
    if (WriteAtomic(path, text)) cache.dirty = false;
}
