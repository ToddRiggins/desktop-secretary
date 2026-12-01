#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "core/state.h"
#include "ui/drop_target.h"

class App;
namespace Gdiplus {
class Bitmap;
}

class GroupWindow final : public IDropSink {
public:
    GroupWindow(App& app, GroupState state);
    ~GroupWindow() override;

    bool Create(HINSTANCE instance);
    void Show();
    void Destroy();
    HWND hwnd() const { return hwnd_; }

    void Capture(GroupState& state) const;
    void ApplyUserScale(float scale);
    void OnPathsDropped(const std::vector<std::wstring>& paths) override;

private:
    struct Item {
        std::wstring path;
        std::wstring name;
        Gdiplus::Bitmap* icon = nullptr;
        RECT hit{};
    };

    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT Handle(UINT message, WPARAM wparam, LPARAM lparam);

    void LoadItems();
    void DestroyIcons();
    Gdiplus::Bitmap* LoadItemIcon(const std::wstring& path) const;
    void AddPaths(const std::vector<std::wstring>& paths);
    void RemoveItem(int index);

    void Render();
    void Layout();
    void EnsureVisible();
    int HitItem(int x, int y) const;
    void OpenItem(int index) const;
    void CopyItemPath(int index) const;
    void RevealItem(int index) const;
    void ShowMenu(POINT screen);
    void Rename();
    void ScrollBy(int rows);
    int MaxStartRow() const;
    float TotalScale() const;
    int S(int value) const;

    App& app_;
    HWND hwnd_ = nullptr;
    DropTarget* drop_ = nullptr;
    std::wstring title_;
    std::vector<Item> items_;
    std::vector<std::wstring> pending_paths_;
    float user_scale_ = 1.0f;
    UINT dpi_ = 96;
    int initial_x_ = 120;
    int initial_y_ = 120;
    int selected_ = -1;
    int hovered_ = -1;
    int start_row_ = 0;
    RECT scrollbar_track_{};
    RECT scrollbar_thumb_{};
    bool dragging_scroll_ = false;
    int scroll_drag_offset_ = 0;
    bool tracking_ = false;
    bool dragging_ = false;
    POINT drag_cursor_{};
    RECT drag_window_{};
};
