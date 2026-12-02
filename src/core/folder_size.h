#pragma once

#include <string>
#include <unordered_map>

// Per-directory totals from a recursive scan. `direct` excludes subdirectories;
// `recursive` includes the whole subtree below each directory.
struct FolderSizeIndex {
    unsigned long long total = 0;
    std::unordered_map<std::wstring, unsigned long long> direct;
    std::unordered_map<std::wstring, unsigned long long> recursive;
};

// Total logical size of all files below `root`, recursively. Directory entries
// that are reparse points (junctions, symlinks) are skipped so a scan cannot
// loop or escape the tree. Inaccessible files and directories are ignored.
FolderSizeIndex ScanFolderSize(const std::wstring& root);
unsigned long long FolderSizeRecursive(const std::wstring& root);

// Sum of files directly in one directory (no recursion). Used for incremental
// updates after a watcher event.
unsigned long long DirectoryDirectSize(const std::wstring& directory);
