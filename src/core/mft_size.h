#pragma once

#include <optional>
#include <string>

// Returns the recursive size of `folder` from the NTFS master file table when
// the process is elevated and the volume can be read. Returns std::nullopt
// when MFT access is unavailable or the record cannot be resolved, so callers
// can fall back to directory enumeration.
std::optional<unsigned long long> MftFolderSize(const std::wstring& folder);

// Drop cached MFT indexes after a group's contents change.
void InvalidateMftCache();
