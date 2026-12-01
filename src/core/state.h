#pragma once

#include <string>
#include <vector>

struct GroupState {
    std::wstring title;
    int x = 120;
    int y = 120;
    std::vector<std::wstring> paths;
};

struct AppState {
    float scale = 1.15f;
    std::vector<GroupState> groups;
};

std::wstring StateFilePath();
AppState LoadState();
void SaveState(const AppState& state);
