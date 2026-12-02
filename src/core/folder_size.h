#pragma once

#include <string>

// Total logical size of all files below `root`, recursively. Directory entries
// that are reparse points (junctions, symlinks) are skipped so a scan cannot
// loop or escape the tree. Inaccessible files and directories are ignored.
unsigned long long FolderSizeRecursive(const std::wstring& root);
