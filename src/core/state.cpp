#include "core/state.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <vector>

#include "core/strings.h"

namespace {

constexpr wchar_t kFolderName[] = L"Desktop Secretary";
constexpr wchar_t kFileName[] = L"state.ini";

std::wstring Environment(const wchar_t* name) {
    const DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
    if (size == 0) return {};
    std::wstring value(size, L'\0');
    const DWORD written = GetEnvironmentVariableW(name, value.data(), size);
    if (written == 0 || written >= size) return {};
    value.resize(written);
    return value;
}

std::wstring StateFolder() {
    const std::wstring appdata = Environment(L"APPDATA");
    if (appdata.empty()) return {};
    std::wstring folder = appdata + L"\\" + kFolderName;
    CreateDirectoryW(folder.c_str(), nullptr);
    return folder;
}

std::wstring ReadAll(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 4 * 1024 * 1024) {
        CloseHandle(file);
        return {};
    }

    std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    const BOOL ok = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr);
    CloseHandle(file);
    if (!ok || read == 0) return {};

    if (read >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF &&
        static_cast<unsigned char>(bytes[1]) == 0xFE) {
        const size_t units = (read - 2) / sizeof(wchar_t);
        std::wstring text(units, L'\0');
        memcpy(text.data(), bytes.data() + 2, units * sizeof(wchar_t));
        return text;
    }

    const int length = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(read), nullptr, 0);
    if (length <= 0) return {};
    std::wstring text(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(read), text.data(), length);
    return text;
}

void TrimLine(std::wstring& line) {
    if (!line.empty() && line.back() == L'\r') line.pop_back();
    if (!line.empty() && line.front() == 0xFEFF) line.erase(line.begin());
}

}  // namespace

std::wstring StateFilePath() {
    const std::wstring folder = StateFolder();
    if (folder.empty()) return {};
    return folder + L"\\" + kFileName;
}

AppState LoadState() {
    AppState state;
    const std::wstring path = StateFilePath();
    if (path.empty()) return state;

    const std::wstring text = ReadAll(path);
    if (text.empty()) return state;

    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        start = end + 1;
        TrimLine(line);
        if (line.empty() || line == L"v1") continue;

        if (line.rfind(L"scale=", 0) == 0) {
            const float value = static_cast<float>(_wtof(line.c_str() + 6));
            if (value >= 0.8f && value <= 1.5f) state.scale = value;
            continue;
        }

        if (line.rfind(L"group\t", 0) != 0) continue;
        const std::vector<std::wstring> fields = Split(line, L'\t');
        if (fields.size() < 4) continue;

        GroupState group;
        group.title = fields[1];
        group.x = _wtoi(fields[2].c_str());
        group.y = _wtoi(fields[3].c_str());
        for (size_t i = 4; i < fields.size(); ++i) {
            if (!fields[i].empty()) group.paths.push_back(fields[i]);
        }
        state.groups.push_back(std::move(group));
    }
    return state;
}

void SaveState(const AppState& state) {
    const std::wstring path = StateFilePath();
    if (path.empty()) return;

    std::wstring text = L"v1\r\n";
    wchar_t line[64];
    swprintf_s(line, L"scale=%.2f\r\n", std::clamp(state.scale, 0.8f, 1.5f));
    text += line;

    for (const GroupState& group : state.groups) {
        text += L"group\t";
        text += group.title;
        text += L"\t";
        text += std::to_wstring(group.x);
        text += L"\t";
        text += std::to_wstring(group.y);
        for (const std::wstring& item : group.paths) {
            text += L"\t";
            text += item;
        }
        text += L"\r\n";
    }

    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;

    const WORD bom = 0xFEFF;
    DWORD written = 0;
    WriteFile(file, &bom, sizeof(bom), &written, nullptr);
    WriteFile(file, text.data(), static_cast<DWORD>(text.size() * sizeof(wchar_t)), &written, nullptr);
    CloseHandle(file);
}
