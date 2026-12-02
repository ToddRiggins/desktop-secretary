#include "core/state.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <vector>

#include "core/app_paths.h"
#include "core/strings.h"

namespace {

constexpr wchar_t kFileName[] = L"state.ini";

std::wstring StateFolder() {
    std::wstring folder = AppDataFolder();
    if (folder.empty()) return {};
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

bool WriteTextAtomic(const std::wstring& path, const std::wstring& text) {
    if (path.empty()) return false;
    const std::wstring temp = path + L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    const WORD bom = 0xFEFF;
    DWORD written = 0;
    const bool wrote_bom =
        WriteFile(file, &bom, sizeof(bom), &written, nullptr) != FALSE &&
        written == sizeof(bom);
    const DWORD text_bytes = static_cast<DWORD>(text.size() * sizeof(wchar_t));
    const bool wrote_text =
        wrote_bom && WriteFile(file, text.data(), text_bytes, &written, nullptr) != FALSE &&
        written == text_bytes;
    const bool flushed = wrote_text && FlushFileBuffers(file) != FALSE;
    CloseHandle(file);

    if (!flushed ||
        !MoveFileExW(temp.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

}  // namespace

std::wstring StateFilePath() {
    const std::wstring folder = StateFolder();
    if (folder.empty()) return {};
    return folder + L"\\" + kFileName;
}

std::wstring StateBackupPath() {
    const std::wstring path = StateFilePath();
    return path.empty() ? std::wstring() : path + L".bak";
}

std::wstring LayoutSnapshotPath() {
    const std::wstring folder = StateFolder();
    if (folder.empty()) return {};
    return folder + L"\\layout.snapshot.ini";
}

AppState ParseStateText(const std::wstring& input_text) {
    AppState state;
    if (input_text.empty()) return state;

    std::wstring normalized = input_text;
    if (!normalized.empty() && normalized.front() == 0xFEFF) normalized.erase(normalized.begin());

    const bool has_tab_lines = normalized.find(L"\ntab\t") != std::wstring::npos ||
                               normalized.find(L"\nclosed_tab\t") != std::wstring::npos;
    const bool version7 = normalized.rfind(L"v7", 0) == 0;
    const bool version6 = version7 || normalized.rfind(L"v6", 0) == 0;
    const bool version5 = version6 || normalized.rfind(L"v5", 0) == 0;
    const bool version4 = version5 || normalized.rfind(L"v4", 0) == 0;
    const bool version3 = version4 || normalized.rfind(L"v3", 0) == 0;
    GroupState* current = nullptr;

    size_t start = 0;
    while (start <= normalized.size()) {
        size_t end = normalized.find(L'\n', start);
        if (end == std::wstring::npos) end = normalized.size();
        std::wstring line = normalized.substr(start, end - start);
        start = end + 1;
        TrimLine(line);
        if (line.empty() || line == L"v1" || line == L"v2" || line == L"v3" ||
            line == L"v4" || line == L"v5" || line == L"v6" || line == L"v7") {
            continue;
        }

        if (line.rfind(L"scale=", 0) == 0) {
            const float value = static_cast<float>(_wtof(line.c_str() + 6));
            if (value >= 0.8f && value <= 1.5f) state.scale = value;
            continue;
        }

        if (line.rfind(L"snap=", 0) == 0) {
            state.snap = _wtoi(line.c_str() + 5) != 0;
            continue;
        }

        if (line.rfind(L"snap_gap=", 0) == 0) {
            const int value = _wtoi(line.c_str() + 9);
            state.snap_gap = std::clamp(value, 0, 48);
            continue;
        }

        if (line.rfind(L"status_bar=", 0) == 0) {
            state.status_bar = _wtoi(line.c_str() + 11) != 0;
            continue;
        }

        if (line.rfind(L"ignored_folder\t", 0) == 0) {
            const std::vector<std::wstring> fields = Split(line, L'\t');
            if (fields.size() >= 2 && !fields[1].empty()) {
                state.ignored_folders.push_back(fields[1]);
            }
            continue;
        }

        const bool closed_group = line.rfind(L"closed_group\t", 0) == 0;
        if (closed_group || line.rfind(L"group\t", 0) == 0) {
            const std::vector<std::wstring> fields = Split(line, L'\t');
            if (fields.size() < 4) continue;

            GroupState group;
            group.title = fields[1];
            group.x = _wtoi(fields[2].c_str());
            group.y = _wtoi(fields[3].c_str());
            if (has_tab_lines) {
                if (fields.size() >= 7) {
                    group.width = _wtoi(fields[4].c_str());
                    group.height = _wtoi(fields[5].c_str());
                    group.active_tab = _wtoi(fields[6].c_str());
                } else if (fields.size() >= 5) {
                    group.active_tab = _wtoi(fields[4].c_str());
                }
            }
            if (version4 && fields.size() >= 9) {
                group.locked = _wtoi(fields[7].c_str()) != 0;
                group.rolled_up = _wtoi(fields[8].c_str()) != 0;
            }

            std::vector<GroupState>& target =
                closed_group ? state.closed_groups : state.groups;
            target.push_back(std::move(group));
            current = &target.back();

            if (!has_tab_lines) {
                TabState tab;
                tab.title = current->title;
                for (size_t i = 4; i < fields.size(); ++i) {
                    if (!fields[i].empty()) tab.paths.push_back(fields[i]);
                }
                current->tabs.push_back(std::move(tab));
                current->active_tab = 0;
            }
            continue;
        }

        const bool closed_tab = line.rfind(L"closed_tab\t", 0) == 0;
        const bool archived_tab = line.rfind(L"archived_tab\t", 0) == 0;
        if (has_tab_lines && current &&
            (closed_tab || archived_tab || line.rfind(L"tab\t", 0) == 0)) {
            const std::vector<std::wstring> fields = Split(line, L'\t');
            if (fields.size() < 2) continue;

            TabState tab;
            tab.title = fields[1];
            size_t path_start = 2;
            if (version3 && fields.size() >= 3) {
                tab.folder = fields[2];
                path_start = 3;
            }
            if (version4) {
                if (fields.size() >= 4) tab.imported = _wtoi(fields[3].c_str()) != 0;
                path_start = 4;
            }
            if (version5) {
                if (fields.size() >= 5) {
                    tab.color = static_cast<uint32_t>(wcstoul(fields[4].c_str(), nullptr, 16));
                }
                path_start = 5;
            }
            if (version6) {
                if (fields.size() >= 7) {
                    tab.sort_field = std::clamp(_wtoi(fields[5].c_str()), 0, 5);
                    tab.sort_descending = _wtoi(fields[6].c_str()) != 0;
                }
                path_start = 7;
            }
            if (version7) {
                if (fields.size() >= 9) {
                    tab.view_mode = std::clamp(_wtoi(fields[7].c_str()), 0, 2);
                    tab.icon_scale = std::clamp(_wtoi(fields[8].c_str()), 0, 2);
                }
                path_start = 9;
            }
            for (size_t i = path_start; i < fields.size(); ++i) {
                if (!fields[i].empty()) tab.paths.push_back(fields[i]);
            }
            if (archived_tab) {
                current->closed_tabs.push_back(std::move(tab));
            } else {
                current->tabs.push_back(std::move(tab));
            }
        }
    }

    for (GroupState& group : state.groups) {
        if (group.tabs.empty()) {
            TabState tab;
            tab.title = group.title.empty() ? L"Desktop" : group.title;
            group.tabs.push_back(std::move(tab));
        }
        group.active_tab =
            std::clamp(group.active_tab, 0, static_cast<int>(group.tabs.size()) - 1);
    }
    for (GroupState& group : state.closed_groups) {
        if (group.tabs.empty()) {
            TabState tab;
            tab.title = group.title.empty() ? L"Desktop" : group.title;
            group.tabs.push_back(std::move(tab));
        }
        group.active_tab =
            std::clamp(group.active_tab, 0, static_cast<int>(group.tabs.size()) - 1);
    }
    return state;
}

std::wstring SerializeStateText(const AppState& state) {
    size_t reserve = 96;
    const auto reserve_group = [&reserve](const GroupState& group) {
        reserve += group.title.size() + 96;
        for (const TabState& tab : group.tabs) {
            reserve += tab.title.size() + tab.folder.size() + 24;
            for (const std::wstring& item : tab.paths) reserve += item.size() + 1;
        }
        for (const TabState& tab : group.closed_tabs) {
            reserve += tab.title.size() + tab.folder.size() + 24;
            for (const std::wstring& item : tab.paths) reserve += item.size() + 1;
        }
    };
    for (const GroupState& group : state.groups) reserve_group(group);
    for (const GroupState& group : state.closed_groups) reserve_group(group);
    for (const std::wstring& folder : state.ignored_folders) reserve += folder.size() + 20;

    std::wstring text;
    text.reserve(reserve);
    text = L"v7\r\n";
    wchar_t line[64];
    swprintf_s(line, L"scale=%.2f\r\n", std::clamp(state.scale, 0.8f, 1.5f));
    text += line;
    text += state.snap ? L"snap=1\r\n" : L"snap=0\r\n";
    swprintf_s(line, L"snap_gap=%d\r\n", std::clamp(state.snap_gap, 0, 48));
    text += line;
    text += state.status_bar ? L"status_bar=1\r\n" : L"status_bar=0\r\n";
    for (const std::wstring& folder : state.ignored_folders) {
        text += L"ignored_folder\t";
        text += folder;
        text += L"\r\n";
    }

    const auto append_tab = [&text](const TabState& tab, const wchar_t* tag) {
        text += tag;
        text += L"\t";
        text += tab.title;
        text += L"\t";
        text += tab.folder;
        text += L"\t";
        text += tab.imported ? L"1" : L"0";
        text += L"\t";
        wchar_t color[12];
        swprintf_s(color, L"%08x", tab.color);
        text += color;
        text += L"\t";
        text += std::to_wstring(std::clamp(tab.sort_field, 0, 5));
        text += L"\t";
        text += tab.sort_descending ? L"1" : L"0";
        text += L"\t";
        text += std::to_wstring(std::clamp(tab.view_mode, 0, 2));
        text += L"\t";
        text += std::to_wstring(std::clamp(tab.icon_scale, 0, 2));
        for (const std::wstring& item : tab.paths) {
            text += L"\t";
            text += item;
        }
        text += L"\r\n";
    };

    const auto append_group = [&](const GroupState& group, const wchar_t* group_tag,
                                  const wchar_t* tab_tag) {
        text += group_tag;
        text += L"\t";
        text += group.title;
        text += L"\t";
        text += std::to_wstring(group.x);
        text += L"\t";
        text += std::to_wstring(group.y);
        text += L"\t";
        text += std::to_wstring(group.width);
        text += L"\t";
        text += std::to_wstring(group.height);
        text += L"\t";
        text += std::to_wstring(std::max(0, group.active_tab));
        text += L"\t";
        text += group.locked ? L"1" : L"0";
        text += L"\t";
        text += group.rolled_up ? L"1" : L"0";
        text += L"\r\n";

        if (group.tabs.empty()) {
            TabState tab;
            tab.title = group.title;
            append_tab(tab, tab_tag);
        } else {
            for (const TabState& tab : group.tabs) append_tab(tab, tab_tag);
        }
        for (const TabState& tab : group.closed_tabs) append_tab(tab, L"archived_tab");
    };

    for (const GroupState& group : state.groups) {
        append_group(group, L"group", L"tab");
    }
    for (const GroupState& group : state.closed_groups) {
        append_group(group, L"closed_group", L"closed_tab");
    }
    return text;
}

AppState LoadStateFromFile(const std::wstring& path) {
    if (path.empty()) return {};
    return ParseStateText(ReadAll(path));
}

bool SaveStateToFile(const std::wstring& path, const AppState& state) {
    return WriteTextAtomic(path, SerializeStateText(state));
}

AppState LoadState() {
    const std::wstring path = StateFilePath();
    if (path.empty()) return {};
    return LoadStateFromFile(path);
}

bool SaveState(const AppState& state) {
    const std::wstring path = StateFilePath();
    if (path.empty()) return false;

    // Keep the previous snapshot before replacing the live file. Do not copy a
    // corrupt/empty live file over an existing good recovery point.
    const AppState previous = LoadStateFromFile(path);
    if (!previous.groups.empty() || !previous.closed_groups.empty()) {
        CopyFileW(path.c_str(), (path + L".bak").c_str(), FALSE);
    }
    return SaveStateToFile(path, state);
}
