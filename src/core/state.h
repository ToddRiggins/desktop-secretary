#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct TabState {
    std::wstring title;
    std::wstring folder;
    std::vector<std::wstring> paths;
    bool imported = false;
    uint32_t color = 0;  // 0x00RRGGBB; 0 means default translucent white
    int sort_field = 0;  // 0 Name, 1 Modified, 2 Created, 3 Accessed, 4 Type, 5 Size
    bool sort_descending = false;
    int view_mode = 0;  // 0 icons, 1 list, 2 details
    int icon_scale = 1; // 0 small, 1 medium, 2 large
};

struct GroupState {
    std::wstring title;
    int x = 120;
    int y = 120;
    int width = 520;
    int height = 420;
    int active_tab = 0;
    std::vector<TabState> tabs;
    std::vector<TabState> closed_tabs;
    bool locked = false;
    bool rolled_up = false;
};

struct AppState {
    float scale = 1.15f;
    bool snap = true;
    int snap_gap = 8;
    bool status_bar = true;
    std::vector<GroupState> groups;
    std::vector<GroupState> closed_groups;
    std::vector<std::wstring> ignored_folders;
};

std::wstring StateFilePath();
std::wstring StateBackupPath();
std::wstring LayoutSnapshotPath();
AppState LoadState();
bool SaveState(const AppState& state);

// Pure state text conversion, exposed for diagnostics and tests.
AppState ParseStateText(const std::wstring& text);
std::wstring SerializeStateText(const AppState& state);
AppState LoadStateFromFile(const std::wstring& path);
bool SaveStateToFile(const std::wstring& path, const AppState& state);
