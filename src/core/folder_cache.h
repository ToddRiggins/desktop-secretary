#pragma once

#include <optional>
#include <string>

struct FolderSizeCacheEntry {
    unsigned long long size = 0;
    unsigned long long modified = 0;
};

// Persistent recursive folder-size cache. The cache is keyed by path and
// validated against the folder's direct-child timestamp before use.
void LoadFolderSizeCache();
std::optional<FolderSizeCacheEntry> GetFolderSizeCache(const std::wstring& path);
void PutFolderSizeCache(const std::wstring& path, unsigned long long size,
                        unsigned long long modified);
void RemoveFolderSizeCache(const std::wstring& path);
void SaveFolderSizeCache();
