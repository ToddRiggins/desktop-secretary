#pragma once

#include <string>
#include <vector>

// Literal %USERPROFILE%\Desktop. OneDrive Known Folder redirection is
// deliberately not followed.
std::wstring DesktopFolder();

// Existing Desktop entries: folders first, then files, each sorted by name.
std::vector<std::wstring> DesktopPaths();

bool IsDirectory(const std::wstring& path);
