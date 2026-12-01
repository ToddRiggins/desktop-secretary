#pragma once

#include <string>
#include <vector>

// Release builds use the Windows Desktop Known Folder (including OneDrive
// redirection). Development builds use the literal profile Desktop so tests
// can stay isolated.
std::wstring DesktopFolder();

// Existing Desktop entries: folders first, then files, each sorted by name.
std::vector<std::wstring> DesktopPaths();

bool IsDirectory(const std::wstring& path);
