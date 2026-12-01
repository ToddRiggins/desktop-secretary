#pragma once

#include <string>
#include <vector>

std::wstring FileNameOf(const std::wstring& path);
std::wstring CanonicalPath(const std::wstring& path);
bool SamePath(const std::wstring& a, const std::wstring& b);
std::vector<std::wstring> Split(const std::wstring& text, wchar_t separator);
