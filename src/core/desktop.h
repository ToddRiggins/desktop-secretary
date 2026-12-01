#pragma once

#include <string>

// Release builds use the Windows Desktop Known Folder (including OneDrive
// redirection). Development builds use the literal profile Desktop so tests
// can stay isolated.
std::wstring DesktopFolder();

bool IsDirectory(const std::wstring& path);
