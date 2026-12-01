#pragma once

#include <windows.h>

#include <string>
#include <vector>

// Starts a shell drag for existing files. Returns the drop effect reported by
// the target. The app never moves or deletes the files itself.
DWORD DoFileDragDrop(HWND owner, const std::vector<std::wstring>& paths);
