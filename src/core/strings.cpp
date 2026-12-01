#include "core/strings.h"

#include <windows.h>

std::wstring FileNameOf(const std::wstring& path) {
    const size_t cut = path.find_last_of(L"\\/");
    return cut == std::wstring::npos ? path : path.substr(cut + 1);
}

std::wstring CanonicalPath(const std::wstring& path) {
    if (path.empty()) return {};

    const DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0) return path;
    std::wstring full(needed, L'\0');
    const DWORD written = GetFullPathNameW(path.c_str(), needed, full.data(), nullptr);
    if (written == 0 || written >= needed) return path;
    full.resize(written);

    for (wchar_t& c : full) {
        if (c == L'/') c = L'\\';
    }
    while (full.size() > 1 && full.back() == L'\\') {
        if (full.size() == 3 && full[1] == L':') break;
        full.pop_back();
    }
    return full;
}

bool SamePath(const std::wstring& a, const std::wstring& b) {
    const std::wstring left = CanonicalPath(a);
    const std::wstring right = CanonicalPath(b);
    return CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_EQUAL;
}

std::vector<std::wstring> Split(const std::wstring& text, wchar_t separator) {
    std::vector<std::wstring> parts;
    size_t start = 0;
    for (;;) {
        const size_t cut = text.find(separator, start);
        if (cut == std::wstring::npos) {
            parts.push_back(text.substr(start));
            return parts;
        }
        parts.push_back(text.substr(start, cut - start));
        start = cut + 1;
    }
}
