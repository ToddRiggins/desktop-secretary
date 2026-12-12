#pragma once

#include <windows.h>
#include <shlobj.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/state.h"
#include "ui/drop_target.h"

class App;
class TabWatcher;
struct FolderSizeIndex;
struct Renderer;

enum class ViewMode {
    Icons,
    List,
    Details,
};

struct FileChange {
    std::wstring tab_folder;
    std::wstring path;
    DWORD action = 0;
};

struct IconBitmap {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;  // premultiplied BGRA
};

class GroupWindow final : public IDropSink {
public:
    GroupWindow(App& app, GroupState state);
    ~GroupWindow() override;

    bool Create(HINSTANCE instance);
    void Show();
    void SetQuickHidden(bool hidden);
    void SetPeek(bool active);
    void EnableGroupZOrder(bool enable) { group_z_order_enabled_ = enable; }
    void SetStatusBarVisible(bool visible);
    void EnsureVisible();
    void Destroy();
    HWND hwnd() const { return hwnd_; }
    std::wstring display_name() const;
    uint32_t current_tab_color() const;
    bool needs_save() const { return needs_save_; }
    size_t pending_operations() const { return pending_operations_; }
    RECT CardRect() const;

    void Capture(GroupState& state) const;
    void ApplyUserScale(float scale);
    bool CanMovePaths() const override { return true; }
    bool OnPathsDropped(const std::vector<std::wstring>& paths, POINT screen_point) override;
    void PruneMissingItems();
    void ClearSelectionUnlessWindow(HWND clicked);

private:
    enum class SortField {
        Name,
        Modified,
        Created,
        Accessed,
        Type,
        Size,
    };

    struct Item {
        std::wstring path;
        std::wstring name;
        IconBitmap icon;
        bool icon_available = false;
        bool icon_requested = false;
        ID2D1Bitmap* d2d_icon = nullptr;
        unsigned long long icon_generation = 0;
        unsigned long long size = 0;
        FILETIME modified{};
        bool is_folder = false;
        bool size_loaded = false;
        bool size_pending = false;
        unsigned long long size_generation = 0;
        unsigned long long folder_modified = 0;
        std::shared_ptr<FolderSizeIndex> size_index;
        Microsoft::WRL::ComPtr<IDWriteTextLayout> text_layout;
        float text_layout_width = 0.0f;
        unsigned long long text_layout_generation = 0;
        RECT hit{};
    };

    struct Tab {
        std::wstring title;
        std::wstring folder;
        std::vector<Item> items;
        int start_row = 0;
        std::wstring filter;
        std::vector<int> order;
        SortField sort_field = SortField::Name;
        bool sort_descending = false;
        ViewMode view_mode = ViewMode::Icons;
        int icon_scale = 1;
        unsigned long long total_size = 0;
        bool imported = false;
        uint32_t color = 0;
    };

    struct MoveJournalEntry {
        std::wstring source;
        std::wstring destination;
        std::wstring tab_folder;
        bool restore_to_tab = false;
    };

    std::vector<Item>& Items() { return tabs_[active_tab_].items; }
    const std::vector<Item>& Items() const { return tabs_[active_tab_].items; }
    Tab& ActiveTab() { return tabs_[active_tab_]; }
    const Tab& ActiveTab() const { return tabs_[active_tab_]; }

    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT Handle(UINT message, WPARAM wparam, LPARAM lparam);

    void LoadItems();
    void DestroyIcons();
    void RequestIcon(const std::wstring& path);
    void AddItemPathToTab(Tab& tab, const std::wstring& path);
    void AddItemPath(const std::wstring& path);
    void MoveItemToDesktop(int index);
    void UndoLastMove();
    void RevealLastMove() const;
    int FindTabByFolder(const std::wstring& folder) const;

    bool EnsureTarget(int width, int height);
    void ReleaseTarget();
    void ReleaseIconBitmaps();

    void Render();
    void UpdateFreeSpaceText();
    bool PresentTarget();
    void Layout();
    int HitItem(int x, int y) const;
    void OpenItem(int index) const;
    void CopyItemPath(int index) const;
    void RevealItem(int index) const;
    void ShowMenu(POINT screen);
    void ShowTabMenu(POINT screen, int index);
    void ShowItemShellMenu(int index, POINT screen);
    void AddTab();
    void RenameTab(int index);
    void CloseTab(int index);
    void ReopenClosedTab(int index);
    void RemoveTab(int index);
    void RemoveGroup();
    void ShowTabFolder(int index) const;
    void ImportFolder();
    void SetTabColor(int index, uint32_t color);
    void ChooseTabColor(int index);
    void DrawTabColorItem(const DRAWITEMSTRUCT& item) const;
    void ToggleLocked();
    void ToggleRolledUp();
    void ReorderTab(int from, int to);
    void UpdateTabDrag(POINT client);
    void FinishTabDrag();
    void StartGroupDrag();
    void SwitchTab(int index);
    void ScrollBy(int rows);
    void ScrollTabs(int delta);
    bool UpdateHoverFromCursor();
    void RebuildOrder(Tab& tab);
    void RequestFolderSizes();
    void StartWatchers();
    void StopWatchers();
    void SyncTabsFromDisk();
    void ApplyFileChanges(const std::vector<FileChange>& changes);
    void FilterTab();
    void ClearFilter();
    void SortTab(SortField field);
    void SetSortDirection(bool descending);
    void SetTabView(ViewMode mode, int icon_scale);
    void SetTabView(int index, ViewMode mode, int icon_scale);
    void ChangeIconScale(int delta);
    bool IsSelectedPath(const std::wstring& path) const;
    void ClearSelection();
    void SelectOnly(int index);
    void ToggleSelection(int index);
    void SelectRange(int index);
    int MaxStartRow() const;
    int Columns() const;
    int Rows() const;
    enum class HeaderButton {
        None,
        Hide,
        RollUp
    };
    enum class ResizeEdge {
        None,
        Left,
        Right,
        Top,
        Bottom,
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight
    };
    ResizeEdge HitResizeEdge(int x, int y) const;
    RECT HideButtonRect() const;
    RECT RollButtonRect() const;
    HeaderButton HitHeaderButton(int x, int y) const;
    void HideGroup();
    void UpdateResize(POINT cursor);
    int HitTab(int x, int y) const;
    float TotalScale() const;
    int S(int value) const;

    App& app_;
    HWND hwnd_ = nullptr;
    DropTarget* drop_ = nullptr;
    std::unique_ptr<Renderer> renderer_;
    std::wstring title_;
    std::vector<Tab> tabs_;
    std::vector<TabState> pending_tabs_;
    std::vector<TabState> pending_closed_tabs_;
    std::vector<TabState> closed_tabs_;
    std::vector<std::unique_ptr<TabWatcher>> watchers_;
    bool needs_save_ = false;
    bool locked_ = false;
    bool rolled_up_ = false;
    bool peek_mode_ = false;
    bool group_z_order_enabled_ = false;
    bool show_status_bar_ = true;
    std::wstring status_free_space_;
    std::wstring status_free_space_folder_;
    unsigned long long status_free_space_updated_ = 0;
    int expanded_h_ = 420;
    int initial_active_tab_ = 0;
    int active_tab_ = 0;
    float user_scale_ = 1.0f;
    UINT dpi_ = 96;
    int initial_x_ = 120;
    int initial_y_ = 120;
    int card_w_ = 520;
    int card_h_ = 420;
    int columns_ = 4;
    int rows_ = 3;
    ResizeEdge resizing_ = ResizeEdge::None;
    POINT resize_cursor_{};
    RECT resize_window_{};
    int resize_card_w_ = 0;
    int resize_card_h_ = 0;
    int selected_ = -1;
    int hovered_ = -1;
    std::vector<std::wstring> selected_paths_;
    std::wstring selection_anchor_;
    int hovered_tab_ = -1;
    HeaderButton hovered_header_ = HeaderButton::None;
    int pressed_tab_ = -1;
    POINT tab_press_point_{};
    bool tab_drag_armed_ = false;
    bool dragging_tab_ = false;
    bool discard_on_close_ = false;
    int tab_drag_target_ = -1;
    int tab_color_menu_tab_ = -1;
    std::vector<RECT> tab_hits_;
    RECT tab_scroll_left_hit_{};
    RECT tab_scroll_right_hit_{};
    int tab_scroll_ = 0;
    bool tab_scroll_to_active_ = true;
    RECT scrollbar_track_{};
    RECT scrollbar_thumb_{};
    bool dragging_scroll_ = false;
    int scroll_drag_offset_ = 0;
    bool tracking_ = false;
    bool dragging_ = false;
    POINT drag_cursor_{};
    RECT drag_window_{};
    int pressed_item_ = -1;
    POINT press_point_{};
    bool item_drag_armed_ = false;
    bool collapse_selection_on_release_ = false;
    int pending_operations_ = 0;
    std::vector<MoveJournalEntry> move_journal_;
    Microsoft::WRL::ComPtr<IContextMenu2> shell_menu2_;
};
