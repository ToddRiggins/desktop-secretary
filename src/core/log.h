#pragma once

#include <windows.h>

#include <string>

std::wstring LogFilePath();
void LogLine(const std::wstring& text);
void OpenLogFolder(HWND owner);
