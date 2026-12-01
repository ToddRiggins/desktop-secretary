#pragma once

#include <string>
#include <vector>

struct TabState {
    std::wstring title;
    std::wstring folder;
    std::vector<std::wstring> paths;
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
};

struct AppState {
    float scale = 1.15f;
    bool snap = true;
    std::vector<GroupState> groups;
    std::vector<GroupState> closed_groups;
    std::vector<std::wstring> ignored_folders;
};

std::wstring StateFilePath();
AppState LoadState();
bool SaveState(const AppState& state);
