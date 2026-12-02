#pragma once

#include <memory>
#include <optional>
#include <string>

#include "core/folder_size.h"

struct FolderSizeCacheEntry {
    unsigned long long size = 0;
    unsigned long long modified = 0;
    std::shared_ptr<FolderSizeIndex> index;
};

// Persistent recursive folder-size cache. The cache is keyed by path and
// validated against the folder's direct-child timestamp before use.
void LoadFolderSizeCache();
std::optional<FolderSizeCacheEntry> GetFolderSizeCache(const std::wstring& path);
void PutFolderSizeCache(const std::wstring& path, unsigned long long size,
                        unsigned long long modified,
                        std::shared_ptr<FolderSizeIndex> index = {});
void RemoveFolderSizeCache(const std::wstring& path);
void SaveFolderSizeCache();
