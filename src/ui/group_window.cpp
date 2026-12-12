#include "ui/group_window.h"

#include <commctrl.h>
#include <commdlg.h>
#include <commoncontrols.h>
#include <d2d1.h>
#include <dwrite.h>
#include <objbase.h>
#include <objidl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "app.h"
#include "core/app_paths.h"
#include "core/desktop.h"
#include "core/file_ops.h"
#include "core/folder_cache.h"
#include "core/folder_size.h"
#include "core/layout_math.h"
#include "core/strings.h"
#include "ui/drag_source.h"
#include "ui/menu_style.h"

namespace {

constexpr wchar_t kGroupClass[] = L"DesktopSecretaryGroup";

constexpr int kDefaultCardW = 520;
constexpr int kDefaultCardH = 420;
constexpr int kMinCardW = 400;
constexpr int kMinCardH = 180;
constexpr int kMaxCardW = 1200;
constexpr int kMaxCardH = 1000;
constexpr int kShadow = 28;
constexpr int kRadius = 24;
constexpr int kHeaderH = 42;
constexpr int kRolledCardH = kHeaderH + 4;
constexpr int kHeaderButtonW = 18;
constexpr int kHeaderButtonH = 16;
constexpr int kHeaderButtonGap = 2;
constexpr int kHeaderButtonRight = 8;
constexpr int kHeaderButtonTop = 3;
constexpr int kTabDragThreshold = 5;
constexpr int kTabHeight = 30;
constexpr int kTabGap = 4;
constexpr int kStatusH = 32;
constexpr int kCellW = 96;
constexpr int kCellH = 88;
constexpr int kCellContentH = 84;
constexpr int kIcon = 40;
constexpr int kRowH = 30;
constexpr int kDetailsHeaderH = 24;
constexpr int kSmallRowIcon = 20;

struct ViewMetrics {
    int cell_width = 96;
    int cell_height = 88;
    int icon = 40;
    int text_top = 48;
    int content_height = 84;
};

ViewMetrics IconMetricsFor(int scale) {
    switch (std::clamp(scale, 0, 2)) {
    case 0:
        return ViewMetrics{72, 68, 24, 30, 64};
    case 2:
        return ViewMetrics{128, 116, 64, 72, 112};
    default:
        return ViewMetrics{96, 88, 40, 48, 84};
    }
}
constexpr float kTabMinW = 72.0f;
constexpr float kTabArrowW = 18.0f;
constexpr int kScrollbarSpace = 14;
constexpr int kScrollbarMinThumb = 28;

constexpr UINT kMenuOpen = 1;
constexpr UINT kMenuCopyPath = 2;
constexpr UINT kMenuReveal = 3;
constexpr UINT kMenuMoveDesktop = 4;
constexpr UINT kMenuNewGroup = 5;
constexpr UINT kMenuCloseGroup = 6;
constexpr UINT kMenuNewTab = 9;
constexpr UINT kMenuUndo = 14;
constexpr UINT kMenuRevealLast = 15;
constexpr UINT kMenuSortName = 16;
constexpr UINT kMenuSortModified = 18;
constexpr UINT kMenuSortType = 19;
constexpr UINT kMenuSortSize = 20;
constexpr UINT kMenuSortCreated = 30;
constexpr UINT kMenuSortAccessed = 31;
constexpr UINT kMenuSortAscending = 32;
constexpr UINT kMenuSortDescending = 33;
constexpr UINT kMenuViewSmall = 40;
constexpr UINT kMenuViewMedium = 41;
constexpr UINT kMenuViewLarge = 42;
constexpr UINT kMenuViewList = 43;
constexpr UINT kMenuViewDetails = 44;
constexpr UINT kMenuFilter = 21;
constexpr UINT kMenuClearFilter = 22;
constexpr UINT kMenuLockGroup = 23;
constexpr UINT kMenuRollUp = 24;
constexpr UINT kMenuShowTabFolder = 25;
constexpr UINT kMenuImportFolder = 26;
constexpr UINT kMenuRemoveGroup = 28;
constexpr UINT kMenuStatusBar = 37;
constexpr UINT kTabRename = 200;
constexpr UINT kTabNew = 201;
constexpr UINT kTabClose = 202;
constexpr UINT kTabShowFolder = 203;
constexpr UINT kTabImportFolder = 204;
constexpr UINT kTabRemove = 205;
constexpr UINT kTabColorCustom = 299;
constexpr UINT kTabColorFirst = 300;
constexpr uint32_t kCustomBlackFlag = 0x01000000u;

struct TabColorChoice {
    const wchar_t* name;
    uint32_t color;
};

constexpr TabColorChoice kTabColorChoices[] = {
    {L"Default", 0x000000},
    {L"Graphite", 0x2E3440},
    {L"Slate", 0x3B4252},
    {L"Navy", 0x1D3557},
    {L"Steel", 0x457B9D},
    {L"Teal", 0x2A9D8F},
    {L"Forest", 0x386641},
    {L"Olive", 0x6A994E},
    {L"Wine", 0x7F2A3C},
    {L"Plum", 0x5E4B8B},
    {L"Terracotta", 0xB5654B},
    {L"Amber", 0xC98B2E},
    {L"Sand", 0xD8C3A5},
    {L"Rose", 0xC06C84},
    {L"Sky", 0x6C9BCF},
};
constexpr UINT kMenuFontFirst = 100;

constexpr UINT kIconReadyMessage = WM_APP + 20;
constexpr UINT kDropCompleteMessage = WM_APP + 21;
constexpr UINT kMoveItemCompleteMessage = WM_APP + 22;
constexpr UINT kUndoCompleteMessage = WM_APP + 23;
constexpr UINT kFilesChangedMessage = WM_APP + 24;
constexpr UINT kFolderSizeMessage = WM_APP + 25;
constexpr UINT kRemoveCompleteMessage = WM_APP + 26;
constexpr UINT_PTR kFolderSizeRefreshTimer = 1;

struct FolderSizeResult {
    std::wstring path;
    unsigned long long size = 0;
    std::shared_ptr<FolderSizeIndex> index;
    unsigned long long generation = 0;
    unsigned long long modified = 0;
};

constexpr float kFontScales[] = {0.9f, 1.0f, 1.15f, 1.3f};
constexpr const wchar_t* kFontLabels[] = {L"Small", L"Normal", L"Large", L"Extra large"};

bool InRoundRect(const RECT& rect, int x, int y, int radius) {
    if (x < rect.left || x >= rect.right || y < rect.top || y >= rect.bottom) return false;
    const int cx = (x < rect.left + radius) ? rect.left + radius
                                            : ((x >= rect.right - radius) ? rect.right - radius - 1 : x);
    const int cy = (y < rect.top + radius) ? rect.top + radius
                                           : ((y >= rect.bottom - radius) ? rect.bottom - radius - 1 : y);
    const int dx = x - cx;
    const int dy = y - cy;
    return dx * dx + dy * dy <= radius * radius;
}

D2D1_COLOR_F Color(BYTE r, BYTE g, BYTE b, BYTE a = 255) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
}

IconBitmap IconToPixels(HICON icon) {
    IconBitmap result;
    if (!icon) return result;

    ICONINFO info{};
    if (!GetIconInfo(icon, &info)) return result;

    BITMAP color_info{};
    if (info.hbmColor && GetObjectW(info.hbmColor, sizeof(color_info), &color_info) != 0) {
        const int width = color_info.bmWidth;
        const int height = color_info.bmHeight;
        if (width > 0 && height > 0) {
            BITMAPINFO dib{};
            dib.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            dib.bmiHeader.biWidth = width;
            dib.bmiHeader.biHeight = -height;
            dib.bmiHeader.biPlanes = 1;
            dib.bmiHeader.biBitCount = 32;
            dib.bmiHeader.biCompression = BI_RGB;

            std::vector<uint32_t> pixels(static_cast<size_t>(width) * height);
            HDC dc = CreateCompatibleDC(nullptr);
            if (dc) {
                HGDIOBJ old = SelectObject(dc, info.hbmColor);
                const int lines = GetDIBits(dc, info.hbmColor, 0, height, pixels.data(), &dib,
                                            DIB_RGB_COLORS);
                SelectObject(dc, old);

                std::vector<uint8_t> mask;
                int mask_stride = 0;
                if (info.hbmMask) {
                    mask_stride = ((width + 31) / 32) * 4;
                    mask.resize(static_cast<size_t>(mask_stride) * height);
                    BITMAPINFO mask_dib = dib;
                    mask_dib.bmiHeader.biBitCount = 1;
                    mask_dib.bmiHeader.biSizeImage = 0;
                    HGDIOBJ old_mask = SelectObject(dc, info.hbmMask);
                    if (GetDIBits(dc, info.hbmMask, 0, height, mask.data(), &mask_dib,
                                  DIB_RGB_COLORS) != height) {
                        mask.clear();
                    }
                    SelectObject(dc, old_mask);
                }
                DeleteDC(dc);

                if (lines == height) {
                    bool has_alpha = false;
                    for (uint32_t pixel : pixels) {
                        if ((pixel >> 24) != 0) {
                            has_alpha = true;
                            break;
                        }
                    }

                    result.width = width;
                    result.height = height;
                    result.pixels.resize(static_cast<size_t>(width) * height * 4);
                    for (int y = 0; y < height; ++y) {
                        for (int x = 0; x < width; ++x) {
                            const uint32_t pixel = pixels[static_cast<size_t>(y) * width + x];
                            uint32_t alpha = has_alpha ? ((pixel >> 24) & 0xFF) : 255;
                            if (!mask.empty()) {
                                const uint8_t bits =
                                    mask[static_cast<size_t>(y) * mask_stride + x / 8];
                                if ((bits & (0x80 >> (x % 8))) != 0) alpha = 0;
                            }
                            uint32_t blue = pixel & 0xFF;
                            uint32_t green = (pixel >> 8) & 0xFF;
                            uint32_t red = (pixel >> 16) & 0xFF;
                            if (alpha != 255) {
                                blue = blue * alpha / 255;
                                green = green * alpha / 255;
                                red = red * alpha / 255;
                            }
                            uint8_t* out =
                                &result.pixels[(static_cast<size_t>(y) * width + x) * 4];
                            out[0] = static_cast<uint8_t>(blue);
                            out[1] = static_cast<uint8_t>(green);
                            out[2] = static_cast<uint8_t>(red);
                            out[3] = static_cast<uint8_t>(alpha);
                        }
                    }
                }
            }
        }
    }

    if (info.hbmColor) DeleteObject(info.hbmColor);
    if (info.hbmMask) DeleteObject(info.hbmMask);
    return result;
}


std::wstring FormatByteSize(unsigned long long bytes) {
    const wchar_t* units[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    wchar_t buffer[48]{};
    if (unit == 0) {
        swprintf_s(buffer, L"%llu B", bytes);
    } else {
        swprintf_s(buffer, L"%.1f %s", value, units[unit]);
    }
    return buffer;
}

std::wstring FormatFileTime(const FILETIME& file_time) {
    if (file_time.dwLowDateTime == 0 && file_time.dwHighDateTime == 0) return L"-";
    FILETIME local{};
    SYSTEMTIME system{};
    if (!FileTimeToLocalFileTime(&file_time, &local) ||
        !FileTimeToSystemTime(&local, &system)) {
        return L"-";
    }
    wchar_t buffer[32];
    swprintf_s(buffer, L"%04u-%02u-%02u %02u:%02u", system.wYear, system.wMonth,
               system.wDay, system.wHour, system.wMinute);
    return buffer;
}

bool IsLooseDesktopPath(const std::wstring& path) {
    const std::wstring desktop = DesktopFolder();
    if (desktop.empty()) return false;
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return false;
    return SamePath(path.substr(0, slash), desktop);
}

enum class PathState {
    Present,
    Missing,
    Unavailable,
};

bool PathRootAvailable(const std::wstring& path) {
    if (path.size() >= 2 && path[1] == L':') {
        const wchar_t root[] = {path[0], L':', L'\\', L'\0'};
        return GetDriveTypeW(root) != DRIVE_NO_ROOT_DIR;
    }
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        const size_t server = path.find(L'\\', 2);
        if (server == std::wstring::npos) return false;
        const size_t share = path.find(L'\\', server + 1);
        const std::wstring root = path.substr(0, share == std::wstring::npos ? path.size() : share);
        return GetDriveTypeW(root.c_str()) != DRIVE_NO_ROOT_DIR;
    }
    return true;
}

PathState CheckPath(const std::wstring& path) {
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return PathState::Present;
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
        return PathRootAvailable(path) ? PathState::Missing : PathState::Unavailable;
    }
    return PathState::Unavailable;
}

bool EnsureDirectory(const std::wstring& folder) {
    if (folder.empty()) return false;
    if (IsDirectory(folder)) return true;
    return CreateDirectoryW(folder.c_str(), nullptr) != FALSE;
}

bool IsPathInsideFolder(const std::wstring& path, const std::wstring& folder) {
    const std::wstring canonical_path = CanonicalPath(path);
    const std::wstring canonical_folder = CanonicalPath(folder);
    if (canonical_folder.empty() || canonical_path.size() <= canonical_folder.size()) {
        return false;
    }
    if (_wcsnicmp(canonical_path.c_str(), canonical_folder.c_str(),
                  canonical_folder.size()) != 0) {
        return false;
    }
    const wchar_t next = canonical_path[canonical_folder.size()];
    return next == L'\\' || next == L'/';
}


std::wstring ParentDirectoryOf(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return {};
    std::wstring parent = path.substr(0, slash);
    if (slash == 2 && path.size() > 2 && path[1] == L':') parent += L'\\';
    return parent;
}

bool AddDirectoryDelta(FolderSizeIndex& index, const std::wstring& start,
                       const std::wstring& stop, long long delta) {
    std::wstring directory = start;
    for (;;) {
        const auto found = index.recursive.find(directory);
        if (found == index.recursive.end()) return false;
        const long long updated = static_cast<long long>(found->second) + delta;
        found->second = updated > 0 ? static_cast<unsigned long long>(updated) : 0;
        if (SamePath(directory, stop)) return true;
        const std::wstring parent = ParentDirectoryOf(directory);
        if (parent.empty() || SamePath(parent, directory)) return false;
        directory = parent;
    }
}

void EraseDirectoryIndex(FolderSizeIndex& index, const std::wstring& root) {
    for (auto it = index.direct.begin(); it != index.direct.end();) {
        if (SamePath(it->first, root) || IsPathInsideFolder(it->first, root)) {
            it = index.direct.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = index.recursive.begin(); it != index.recursive.end();) {
        if (SamePath(it->first, root) || IsPathInsideFolder(it->first, root)) {
            it = index.recursive.erase(it);
        } else {
            ++it;
        }
    }
}

void MergeDirectoryIndex(FolderSizeIndex& target, const FolderSizeIndex& source) {
    for (const auto& entry : source.direct) target.direct[entry.first] = entry.second;
    for (const auto& entry : source.recursive) target.recursive[entry.first] = entry.second;
}

std::wstring GroupsRoot() {
    const std::wstring local = LocalAppDataFolder();
    return local.empty() ? std::wstring() : local + L"\\Groups";
}

std::wstring CreateTabFolder() {
    const std::wstring local = LocalAppDataFolder();
    if (local.empty()) return {};
    CreateDirectoryW(local.c_str(), nullptr);
    const std::wstring root = local + L"\\Groups";
    CreateDirectoryW(root.c_str(), nullptr);

    GUID guid{};
    if (FAILED(CoCreateGuid(&guid))) return {};
    wchar_t name[64] = {};
    if (StringFromGUID2(guid, name, 64) == 0) return {};
    const std::wstring folder = root + L"\\" + name;
    if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
        return {};
    }
    return folder;
}

struct IconResult {
    std::wstring path;
    IconBitmap icon;
};

struct MovedFile {
    std::wstring source;
    std::wstring destination;
};

struct DropResult {
    std::wstring folder;
    std::vector<MovedFile> moved;
    std::vector<std::wstring> failed;
};

struct MoveItemResult {
    std::wstring source;
    std::wstring destination;
    std::wstring tab_folder;
    bool moved = false;
};

struct RemoveResult {
    bool group = false;
    std::wstring tab_folder;
    std::vector<std::wstring> failed;
};

struct UndoResult {
    size_t index = 0;
    bool moved = false;
};

IImageList* ShellImageList() {
    static thread_local IImageList* images = nullptr;
    static thread_local bool attempted = false;
    if (!attempted) {
        attempted = true;
        SHGetImageList(SHIL_EXTRALARGE, __uuidof(IImageList),
                       reinterpret_cast<void**>(&images));
    }
    return images;
}

IconBitmap LoadIconForPath(const std::wstring& path) {
    HICON handle = nullptr;
    SHFILEINFOW info{};
    if (SHGetFileInfoW(path.c_str(), 0, &info, sizeof(info), SHGFI_SYSICONINDEX)) {
        IImageList* images = ShellImageList();
        if (images &&
            FAILED(images->GetIcon(info.iIcon, ILD_TRANSPARENT, &handle))) {
            handle = nullptr;
        }
    }

    if (!handle) {
        SHFILEINFOW fallback{};
        if (SHGetFileInfoW(path.c_str(), 0, &fallback, sizeof(fallback),
                           SHGFI_ICON | SHGFI_LARGEICON)) {
            handle = fallback.hIcon;
        }
    }
    if (!handle) return {};

    IconBitmap bitmap = IconToPixels(handle);
    DestroyIcon(handle);
    return bitmap;
}

bool Contains(const RECT& rect, int x, int y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

std::vector<std::wstring> FolderEntries(const std::wstring& folder) {
    std::vector<std::wstring> entries;
    if (folder.empty()) return entries;
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW((folder + L"\\*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return entries;
    do {
        if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) {
            continue;
        }
        entries.push_back(folder + L"\\" + data.cFileName);
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return entries;
}

void MoveFolderContents(const std::wstring& folder, const std::wstring& desktop,
                        std::vector<std::wstring>& failed) {
    for (const std::wstring& source : FolderEntries(folder)) {
        std::wstring destination;
        if (!MoveFileToFolder(source, desktop, destination)) failed.push_back(source);
    }
}

}  // namespace

class TabWatcher {
public:
    TabWatcher(HWND target, std::wstring folder) : target_(target), folder_(std::move(folder)) {
        directory_ = CreateFileW(folder_.c_str(), FILE_LIST_DIRECTORY,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr, OPEN_EXISTING,
                                 FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
        if (directory_ == INVALID_HANDLE_VALUE) return;
        stop_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stop_event_) {
            CloseHandle(directory_);
            directory_ = INVALID_HANDLE_VALUE;
            return;
        }
        overlapped_.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!overlapped_.hEvent) {
            CloseHandle(stop_event_);
            stop_event_ = nullptr;
            CloseHandle(directory_);
            directory_ = INVALID_HANDLE_VALUE;
            return;
        }
        thread_ = std::thread([this] { Run(); });
    }

    ~TabWatcher() {
        if (thread_.joinable()) {
            stopping_ = true;
            if (stop_event_) SetEvent(stop_event_);
            if (directory_ != INVALID_HANDLE_VALUE) CancelIoEx(directory_, &overlapped_);
            thread_.join();
        }
        if (overlapped_.hEvent) CloseHandle(overlapped_.hEvent);
        if (stop_event_) CloseHandle(stop_event_);
        if (directory_ != INVALID_HANDLE_VALUE) CloseHandle(directory_);
    }

    TabWatcher(const TabWatcher&) = delete;
    TabWatcher& operator=(const TabWatcher&) = delete;

private:
    void Run() {
        if (directory_ == INVALID_HANDLE_VALUE || !stop_event_ || !overlapped_.hEvent) return;
        std::vector<BYTE> buffer(256 * 1024);
        while (!stopping_) {
            ResetEvent(overlapped_.hEvent);
            DWORD bytes = 0;
            if (!ReadDirectoryChangesW(directory_, buffer.data(),
                                       static_cast<DWORD>(buffer.size()), TRUE,
                                       FILE_NOTIFY_CHANGE_FILE_NAME |
                                           FILE_NOTIFY_CHANGE_DIR_NAME |
                                           FILE_NOTIFY_CHANGE_SIZE |
                                           FILE_NOTIFY_CHANGE_LAST_WRITE |
                                           FILE_NOTIFY_CHANGE_CREATION,
                                       &bytes, &overlapped_, nullptr)) {
                break;
            }

            HANDLE events[] = {stop_event_, overlapped_.hEvent};
            const DWORD wait = WaitForMultipleObjects(2, events, FALSE, INFINITE);
            if (wait == WAIT_OBJECT_0) {
                CancelIoEx(directory_, &overlapped_);
                break;
            }
            if (wait != WAIT_OBJECT_0 + 1) break;

            DWORD transferred = 0;
            if (!GetOverlappedResult(directory_, &overlapped_, &transferred, FALSE)) break;
            if (transferred == 0) {
                // Overflow: force a full reconciliation.
                if (!PostMessageW(target_, kFilesChangedMessage, 0, 0)) break;
                continue;
            }

            auto* changes = new std::vector<FileChange>();
            size_t offset = 0;
            while (offset + sizeof(FILE_NOTIFY_INFORMATION) <= transferred) {
                const auto* info =
                    reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer.data() + offset);
                if (info->FileNameLength > 0 &&
                    info->FileNameLength % sizeof(wchar_t) == 0) {
                    std::wstring path = folder_;
                    if (!path.empty() && path.back() != L'\\' && path.back() != L'/') {
                        path += L'\\';
                    }
                    path.append(info->FileName, info->FileNameLength / sizeof(wchar_t));
                    changes->push_back(
                        FileChange{folder_, std::move(path), info->Action});
                }
                if (info->NextEntryOffset == 0) break;
                offset += info->NextEntryOffset;
            }

            if (changes->empty()) {
                delete changes;
                continue;
            }
            if (!PostMessageW(target_, kFilesChangedMessage, 0,
                              reinterpret_cast<LPARAM>(changes))) {
                delete changes;
                break;
            }
        }
    }

    HWND target_ = nullptr;
    std::wstring folder_;
    HANDLE directory_ = INVALID_HANDLE_VALUE;
    HANDLE stop_event_ = nullptr;
    OVERLAPPED overlapped_{};
    std::thread thread_;
    std::atomic<bool> stopping_{false};
};

struct GraphicsFactories {
    Microsoft::WRL::ComPtr<ID2D1Factory> d2d;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite;
    bool initialized = false;

    bool Init() {
        if (initialized) return true;
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf()))) {
            return false;
        }
        if (FAILED(DWriteCreateFactory(
                DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                reinterpret_cast<IUnknown**>(dwrite.GetAddressOf())))) {
            return false;
        }
        initialized = true;
        return true;
    }
};

GraphicsFactories& SharedFactories() {
    static GraphicsFactories factories;
    return factories;
}

struct Renderer {
    Microsoft::WRL::ComPtr<ID2D1RenderTarget> target;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> item_format;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> tab_format;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> empty_format;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> list_format;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> detail_header_format;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> detail_column_format;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> detail_right_format;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> status_left_format;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> status_right_format;
    Microsoft::WRL::ComPtr<ID2D1LinearGradientBrush> card_fill;
    std::unordered_map<uint32_t, Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>> brushes;
    HBITMAP dib = nullptr;
    HDC dib_dc = nullptr;
    UINT width = 0;
    UINT height = 0;
    UINT dpi = 0;
    unsigned long long generation = 0;

    static uint32_t ColorKey(const D2D1_COLOR_F& color) {
        const auto channel = [](float value) {
            return static_cast<uint32_t>(
                std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
        };
        return (channel(color.a) << 24) | (channel(color.r) << 16) |
               (channel(color.g) << 8) | channel(color.b);
    }

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> Brush(const D2D1_COLOR_F& color) {
        if (!target) return {};
        const uint32_t key = ColorKey(color);
        const auto found = brushes.find(key);
        if (found != brushes.end()) return found->second;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
        if (FAILED(target->CreateSolidColorBrush(color, brush.GetAddressOf()))) return {};
        const auto inserted = brushes.emplace(key, std::move(brush));
        return inserted.first->second;
    }

    bool Init() {
        GraphicsFactories& factories = SharedFactories();
        if (!factories.Init()) return false;

        const auto make_format = [&factories](float size, DWRITE_FONT_WEIGHT weight) {
            Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
            factories.dwrite->CreateTextFormat(L"Segoe UI", nullptr, weight,
                                               DWRITE_FONT_STYLE_NORMAL,
                                               DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                               &format);
            return format;
        };

        if (!item_format) {
            item_format = make_format(11.5f, DWRITE_FONT_WEIGHT_NORMAL);
            if (item_format) {
                item_format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                item_format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
                item_format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                Microsoft::WRL::ComPtr<IDWriteInlineObject> sign;
                if (SUCCEEDED(
                        factories.dwrite->CreateEllipsisTrimmingSign(item_format.Get(), &sign))) {
                    DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                    item_format->SetTrimming(&trimming, sign.Get());
                }
            }
        }
        if (!tab_format) {
            tab_format = make_format(13.5f, DWRITE_FONT_WEIGHT_NORMAL);
            if (tab_format) {
                tab_format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                tab_format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                tab_format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                Microsoft::WRL::ComPtr<IDWriteInlineObject> sign;
                if (SUCCEEDED(
                        factories.dwrite->CreateEllipsisTrimmingSign(tab_format.Get(), &sign))) {
                    DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                    tab_format->SetTrimming(&trimming, sign.Get());
                }
            }
        }
        if (!empty_format) {
            empty_format = make_format(12.0f, DWRITE_FONT_WEIGHT_NORMAL);
            if (empty_format) {
                empty_format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                empty_format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }
        if (!list_format) {
            list_format = make_format(11.5f, DWRITE_FONT_WEIGHT_NORMAL);
            if (list_format) {
                list_format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                list_format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                list_format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            }
        }
        if (!detail_header_format) {
            detail_header_format = make_format(10.5f, DWRITE_FONT_WEIGHT_NORMAL);
            if (detail_header_format) {
                detail_header_format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                detail_header_format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }
        if (!detail_column_format) {
            detail_column_format = make_format(11.0f, DWRITE_FONT_WEIGHT_NORMAL);
            if (detail_column_format) {
                detail_column_format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                detail_column_format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }
        if (!detail_right_format) {
            detail_right_format = make_format(11.0f, DWRITE_FONT_WEIGHT_NORMAL);
            if (detail_right_format) {
                detail_right_format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                detail_right_format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }
        if (!status_left_format) {
            status_left_format = make_format(10.5f, DWRITE_FONT_WEIGHT_NORMAL);
            if (status_left_format) {
                status_left_format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
                status_left_format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }
        if (!status_right_format) {
            status_right_format = make_format(10.5f, DWRITE_FONT_WEIGHT_NORMAL);
            if (status_right_format) {
                status_right_format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                status_right_format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            }
        }

        return item_format && tab_format && empty_format && list_format &&
               detail_header_format && detail_column_format && detail_right_format &&
               status_left_format && status_right_format;
    }

    void ReleaseTarget() {
        brushes.clear();
        card_fill.Reset();
        target.Reset();
        if (dib_dc) {
            DeleteDC(dib_dc);
            dib_dc = nullptr;
        }
        if (dib) {
            DeleteObject(dib);
            dib = nullptr;
        }
        width = 0;
        height = 0;
        dpi = 0;
    }
};

namespace {

constexpr wchar_t kRenameClass[] = L"DesktopSecretaryRename";

struct RenameState {
    std::wstring value;
    HWND edit = nullptr;
    bool accepted = false;
    bool closed = false;
    bool allow_empty = false;
};

WNDPROC g_edit_proc = nullptr;

LRESULT CALLBACK RenameEditProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_KEYDOWN) {
        if (wparam == VK_RETURN) {
            PostMessageW(GetParent(window), WM_COMMAND, IDOK, 0);
            return 0;
        }
        if (wparam == VK_ESCAPE) {
            PostMessageW(GetParent(window), WM_COMMAND, IDCANCEL, 0);
            return 0;
        }
    }
    return CallWindowProcW(g_edit_proc, window, message, wparam, lparam);
}

LRESULT CALLBACK RenameProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    RenameState* state =
        reinterpret_cast<RenameState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        state = static_cast<RenameState*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }

    switch (message) {
    case WM_COMMAND:
        if (!state) break;
        if (LOWORD(wparam) == IDOK) {
            wchar_t buffer[128] = {};
            GetWindowTextW(state->edit, buffer, 128);
            std::wstring value = buffer;
            const size_t first = value.find_first_not_of(L" \t\r\n");
            if (first == std::wstring::npos) {
                if (state->allow_empty) {
                    state->value.clear();
                    state->accepted = true;
                    state->closed = true;
                    DestroyWindow(window);
                    return 0;
                }
                MessageBoxW(window, L"Tab names cannot be empty. Enter a name or choose Cancel.",
                            L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
                SetFocus(state->edit);
                SendMessageW(state->edit, EM_SETSEL, 0, -1);
                return 0;
            }
            const size_t last = value.find_last_not_of(L" \t\r\n");
            state->value = value.substr(first, last - first + 1);
            state->accepted = true;
            state->closed = true;
            DestroyWindow(window);
            return 0;
        }
        if (LOWORD(wparam) == IDCANCEL) {
            state->closed = true;
            DestroyWindow(window);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (state) state->closed = true;
        DestroyWindow(window);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

bool PromptText(HWND owner, const wchar_t* caption, std::wstring& name,
                bool allow_empty = false) {
    static ATOM atom = 0;
    if (atom == 0) {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = RenameProc;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        window_class.lpszClassName = kRenameClass;
        atom = RegisterClassExW(&window_class);
        if (atom == 0) return false;
    }

    RenameState state;
    state.value = name;
    state.allow_empty = allow_empty;

    const UINT dpi = GetDpiForWindow(owner);
    const float scale = static_cast<float>(dpi) / 96.0f;
    const auto px = [scale](int value) {
        return static_cast<int>(std::lround(static_cast<double>(value) * scale));
    };
    const int client_width = px(360);
    const int client_height = px(104);
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT rect{0, 0, client_width, client_height};
    AdjustWindowRectEx(&rect, style, FALSE, WS_EX_DLGMODALFRAME);
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;

    RECT owner_rect{};
    GetWindowRect(owner, &owner_rect);
    const int x = owner_rect.left + ((owner_rect.right - owner_rect.left) - width) / 2;
    const int y = owner_rect.top + ((owner_rect.bottom - owner_rect.top) - height) / 2;

    HWND dialog = CreateWindowExW(WS_EX_DLGMODALFRAME, kRenameClass, caption, style, x, y,
                                  width, height, owner, nullptr, GetModuleHandleW(nullptr),
                                  &state);
    if (!dialog) return false;

    const int margin = px(14);
    const int edit_height = px(26);
    const int button_width = px(84);
    const int button_height = px(28);
    const int button_y = client_height - margin - button_height;
    state.edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", state.value.c_str(),
                                 WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, margin,
                                 margin, client_width - margin * 2, edit_height, dialog,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(100)),
                                 GetModuleHandleW(nullptr), nullptr);
    HWND ok = CreateWindowExW(0, L"BUTTON", L"OK",
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                              client_width - margin - button_width, button_y, button_width,
                              button_height, dialog,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)),
                              GetModuleHandleW(nullptr), nullptr);
    HWND cancel = CreateWindowExW(
        0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        client_width - margin * 2 - button_width * 2, button_y, button_width, button_height,
        dialog, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)),
        GetModuleHandleW(nullptr), nullptr);
    if (!state.edit || !ok || !cancel) {
        DestroyWindow(dialog);
        return false;
    }

    const HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    SendMessageW(state.edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(ok, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(cancel, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(state.edit, EM_SETLIMITTEXT, 96, 0);
    g_edit_proc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(state.edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(RenameEditProc)));

    EnableWindow(owner, FALSE);
    ShowWindow(dialog, SW_SHOW);
    SetForegroundWindow(dialog);
    SetFocus(state.edit);
    SendMessageW(state.edit, EM_SETSEL, 0, -1);

    MSG message{};
    while (!state.closed && GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (message.message == WM_QUIT) PostQuitMessage(static_cast<int>(message.wParam));
    if (IsWindow(dialog)) DestroyWindow(dialog);
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);

    if (state.accepted) name = state.value;
    return state.accepted;
}

}  // namespace

GroupWindow::GroupWindow(App& app, GroupState state)
    : app_(app),
      renderer_(std::make_unique<Renderer>()),
      title_(std::move(state.title)),
      pending_tabs_(std::move(state.tabs)),
      pending_closed_tabs_(std::move(state.closed_tabs)),
      initial_active_tab_(state.active_tab),
      user_scale_(app.user_scale()),
      initial_x_(state.x),
      initial_y_(state.y) {
    card_w_ = std::clamp(state.width, kMinCardW, kMaxCardW);
    expanded_h_ = std::clamp(state.height, kMinCardH, kMaxCardH);
    locked_ = state.locked;
    rolled_up_ = state.rolled_up;
    card_h_ = rolled_up_ ? kRolledCardH : expanded_h_;
}

GroupWindow::~GroupWindow() {
    StopWatchers();
    DestroyIcons();
    ReleaseTarget();
}

bool GroupWindow::Create(HINSTANCE instance) {
    static ATOM atom = 0;
    if (atom == 0) {
        WNDCLASSEXW window_class{};
        window_class.cbSize = sizeof(window_class);
        window_class.lpfnWndProc = Proc;
        window_class.hInstance = instance;
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.lpszClassName = kGroupClass;
        window_class.style = CS_DBLCLKS;
        window_class.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
        window_class.hIconSm = LoadIconW(instance, MAKEINTRESOURCEW(1));
        atom = RegisterClassExW(&window_class);
        if (atom == 0) return false;
    }

    dpi_ = GetDpiForSystem();
    const int width = S(card_w_ + kShadow * 2);
    const int height = S(card_h_ + kShadow * 2);
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                            kGroupClass, title_.c_str(), WS_POPUP, initial_x_, initial_y_,
                            width, height, nullptr, nullptr, instance, this);
    if (!hwnd_) {
        hwnd_ = nullptr;
        return false;
    }

    dpi_ = GetDpiForWindow(hwnd_);
    Layout();
    LoadItems();

    drop_ = new DropTarget(this);
    if (FAILED(RegisterDragDrop(hwnd_, drop_))) {
        drop_->Release();
        drop_ = nullptr;
    }

    Render();
    EnsureVisible();
    return true;
}

void GroupWindow::Show() {
    if (!hwnd_) return;
    if (app_.quick_hidden()) {
        ShowWindow(hwnd_, SW_HIDE);
        return;
    }
    peek_mode_ = app_.peek_active();
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    SetWindowPos(hwnd_, peek_mode_ ? HWND_TOPMOST : HWND_BOTTOM, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    EnsureVisible();
}

void GroupWindow::SetQuickHidden(bool hidden) {
    if (!hwnd_) return;
    if (hidden) {
        ShowWindow(hwnd_, SW_HIDE);
        return;
    }
    peek_mode_ = app_.peek_active();
    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    SetWindowPos(hwnd_, peek_mode_ ? HWND_TOPMOST : HWND_BOTTOM, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    EnsureVisible();
}

void GroupWindow::SetPeek(bool active) {
    peek_mode_ = active;
    if (!hwnd_ || app_.quick_hidden()) return;
    if (active) {
        SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    } else {
        SetWindowPos(hwnd_, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetWindowPos(hwnd_, HWND_BOTTOM, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void GroupWindow::SetStatusBarVisible(bool visible) {
    if (show_status_bar_ == visible) return;
    show_status_bar_ = visible;
    tab_scroll_to_active_ = true;
    Render();
    RequestFolderSizes();
}

RECT GroupWindow::CardRect() const {
    RECT rect{};
    if (!hwnd_ || !GetWindowRect(hwnd_, &rect)) return rect;
    const int shadow = S(kShadow);
    rect.left += shadow;
    rect.top += shadow;
    rect.right -= shadow;
    rect.bottom -= shadow;
    return rect;
}

std::wstring GroupWindow::display_name() const {
    std::wstring label;
    for (const Tab& tab : tabs_) {
        if (tab.title.empty()) continue;
        if (!label.empty()) label += L" · ";
        label += tab.title;
    }
    if (label.empty()) label = title_.empty() ? L"Group" : title_;
    return label;
}

uint32_t GroupWindow::current_tab_color() const {
    if (tabs_.empty() || active_tab_ < 0 ||
        active_tab_ >= static_cast<int>(tabs_.size())) {
        return 0;
    }
    return tabs_[active_tab_].color;
}

void GroupWindow::Destroy() {
    if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
}

void GroupWindow::Capture(GroupState& state) const {
    state = GroupState{};
    state.title = title_;
    state.active_tab = active_tab_;
    RECT rect{};
    if (hwnd_ && GetWindowRect(hwnd_, &rect)) {
        state.x = rect.left;
        state.y = rect.top;
    }
    state.width = card_w_;
    state.height = expanded_h_;
    state.locked = locked_;
    state.rolled_up = rolled_up_;
    state.tabs.reserve(tabs_.size());
    for (const Tab& tab : tabs_) {
        TabState tab_state;
        tab_state.title = tab.title;
        tab_state.folder = tab.folder;
        tab_state.imported = tab.imported;
        tab_state.color = tab.color;
        tab_state.sort_field = static_cast<int>(tab.sort_field);
        tab_state.sort_descending = tab.sort_descending;
        tab_state.view_mode = static_cast<int>(tab.view_mode);
        tab_state.icon_scale = tab.icon_scale;
        tab_state.paths.reserve(tab.items.size());
        for (const Item& item : tab.items) tab_state.paths.push_back(item.path);
        state.tabs.push_back(std::move(tab_state));
    }
    state.closed_tabs = closed_tabs_;
    if (state.tabs.empty()) {
        TabState tab_state;
        tab_state.title = title_.empty() ? L"Desktop" : title_;
        state.tabs.push_back(std::move(tab_state));
        state.active_tab = 0;
    }
}

float GroupWindow::TotalScale() const {
    return user_scale_ * static_cast<float>(dpi_) / 96.0f;
}

int GroupWindow::S(int value) const {
    return static_cast<int>(std::lround(static_cast<float>(value) * TotalScale()));
}

void GroupWindow::RequestIcon(const std::wstring& path) {
    if (path.empty() || !hwnd_) return;
    const HWND target = hwnd_;
    app_.PostIconTask([target, path] {
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        IconBitmap icon = LoadIconForPath(path);
        if (SUCCEEDED(initialized)) CoUninitialize();
        auto* result = new IconResult{path, std::move(icon)};
        if (!PostMessageW(target, kIconReadyMessage, 0,
                          reinterpret_cast<LPARAM>(result))) {
            delete result;
        }
    });
}

void GroupWindow::DestroyIcons() {
    ReleaseIconBitmaps();
    for (Tab& tab : tabs_) {
        for (Item& item : tab.items) {
            item.icon = IconBitmap{};
            item.icon_requested = false;
        }
    }
}

void GroupWindow::ReleaseIconBitmaps() {
    for (Tab& tab : tabs_) {
        for (Item& item : tab.items) {
            if (item.d2d_icon) {
                item.d2d_icon->Release();
                item.d2d_icon = nullptr;
            }
            item.icon_generation = 0;
            item.text_layout.Reset();
            item.text_layout_width = 0.0f;
            item.text_layout_generation = 0;
        }
    }
}

void GroupWindow::LoadItems() {
    LoadFolderSizeCache();
    DestroyIcons();
    tabs_.clear();
    needs_save_ = false;
    for (const TabState& pending : pending_tabs_) {
        Tab tab;
        tab.title = pending.title.empty() ? L"Tab" : pending.title;
        tab.folder = pending.folder;
        tab.imported = pending.imported;
        tab.color = pending.color;
        tab.sort_field = static_cast<SortField>(std::clamp(pending.sort_field, 0, 5));
        tab.sort_descending = pending.sort_descending;
        tab.view_mode = static_cast<ViewMode>(std::clamp(pending.view_mode, 0, 2));
        tab.icon_scale = std::clamp(pending.icon_scale, 0, 2);
        if (!tab.folder.empty() && !IsPathInsideFolder(tab.folder, GroupsRoot())) {
            if (!tab.imported || !IsDirectory(tab.folder)) {
                tab.folder = CreateTabFolder();
                tab.imported = false;
                needs_save_ = true;
            }
        }
        if (tab.folder.empty()) {
            tab.folder = CreateTabFolder();
            tab.imported = false;
            needs_save_ = true;
        } else if (!IsDirectory(tab.folder)) {
            if (tab.imported) {
                tab.folder = CreateTabFolder();
                tab.imported = false;
                needs_save_ = true;
            } else if (CreateDirectoryW(tab.folder.c_str(), nullptr) != FALSE) {
                needs_save_ = true;
            }
        }
        for (const std::wstring& path : pending.paths) {
            const bool present =
                GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
            if (!present) {
                if (CheckPath(path) == PathState::Missing) {
                    needs_save_ = true;
                    continue;
                }
            }
            if (IsLooseDesktopPath(path)) {
                needs_save_ = true;
                continue;
            }

            bool duplicate = false;
            for (const Item& item : tab.items) {
                if (SamePath(item.path, path)) {
                    duplicate = true;
                    break;
                }
            }
            if (duplicate) {
                needs_save_ = true;
                continue;
            }

            Item item;
            item.path = path;
            item.name = FileNameOf(path);
            item.icon_available = present;
            tab.items.push_back(std::move(item));
        }
        RebuildOrder(tab);
        tabs_.push_back(std::move(tab));
    }
    pending_tabs_.clear();
    closed_tabs_ = std::move(pending_closed_tabs_);
    pending_closed_tabs_.clear();

    if (tabs_.empty()) {
        Tab tab;
        tab.title = L"Desktop";
        tab.folder = CreateTabFolder();
        tabs_.push_back(std::move(tab));
        needs_save_ = true;
    }
    active_tab_ = std::clamp(initial_active_tab_, 0, static_cast<int>(tabs_.size()) - 1);
    tab_scroll_to_active_ = true;
    ClearSelection();
    hovered_ = -1;
    hovered_tab_ = -1;
    StartWatchers();
    SyncTabsFromDisk();
}

void GroupWindow::AddItemPathToTab(Tab& tab, const std::wstring& path) {
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    for (const Item& item : tab.items) {
        if (SamePath(item.path, path)) return;
    }

    Item item;
    item.path = path;
    item.name = FileNameOf(path);
    item.icon_available = true;
    tab.items.push_back(std::move(item));
    RebuildOrder(tab);
    RequestFolderSizes();
}

void GroupWindow::AddItemPath(const std::wstring& path) {
    AddItemPathToTab(ActiveTab(), path);
    ClearSelection();
    hovered_ = -1;
}

int GroupWindow::FindTabByFolder(const std::wstring& folder) const {
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (SamePath(tabs_[i].folder, folder)) return static_cast<int>(i);
    }
    return -1;
}

bool GroupWindow::OnPathsDropped(const std::vector<std::wstring>& paths, POINT screen_point) {
    POINT client{screen_point.x, screen_point.y};
    ScreenToClient(hwnd_, &client);
    const float scale = TotalScale();
    const int drop_x =
        static_cast<int>(std::lround(static_cast<double>(client.x) / scale));
    const int drop_y =
        static_cast<int>(std::lround(static_cast<double>(client.y) / scale));
    const int hit_tab = HitTab(drop_x, drop_y);
    if (hit_tab >= 0) {
        active_tab_ = hit_tab;
        tab_scroll_to_active_ = true;
    }
    active_tab_ = std::clamp(active_tab_, 0, static_cast<int>(tabs_.size()) - 1);
    ClearSelection();
    hovered_ = -1;
    hovered_tab_ = active_tab_;

    Tab& tab = ActiveTab();
    if (tab.folder.empty()) tab.folder = CreateTabFolder();
    if (!EnsureDirectory(tab.folder)) {
        MessageBoxW(hwnd_,
                    L"The tab folder is missing and could not be created. No files were moved.",
                    L"Desktop Secretary", MB_OK | MB_ICONWARNING);
        return false;
    }

    const std::wstring folder = tab.folder;
    const HWND target = hwnd_;
    const std::vector<std::wstring> sources = paths;
    ++pending_operations_;
    if (!app_.PostFileTask([target, folder, sources] {
            DropResult result;
            result.folder = folder;
            for (const std::wstring& source : sources) {
                if (GetFileAttributesW(source.c_str()) == INVALID_FILE_ATTRIBUTES) {
                    result.failed.push_back(source);
                    continue;
                }
                const std::wstring destination = UniqueDestination(folder, source);
                if (destination.empty()) {
                    result.failed.push_back(source);
                    continue;
                }
                if (SamePath(source, destination)) {
                    result.moved.push_back(MovedFile{source, source});
                    continue;
                }
                if (MoveFileExW(source.c_str(), destination.c_str(), MOVEFILE_COPY_ALLOWED)) {
                    result.moved.push_back(MovedFile{source, destination});
                } else {
                    result.failed.push_back(source);
                }
            }

            auto* payload = new DropResult(std::move(result));
            if (!PostMessageW(target, kDropCompleteMessage, 0,
                              reinterpret_cast<LPARAM>(payload))) {
                delete payload;
            }
        })) {
        --pending_operations_;
        MessageBoxW(hwnd_,
                    L"Could not start the file move. No files were moved.",
                    L"Desktop Secretary", MB_OK | MB_ICONWARNING);
        return false;
    }
    return true;
}

void GroupWindow::PruneMissingItems() {
    bool changed = false;
    for (Tab& tab : tabs_) {
        for (size_t i = tab.items.size(); i-- > 0;) {
            if (GetFileAttributesW(tab.items[i].path.c_str()) != INVALID_FILE_ATTRIBUTES) {
                continue;
            }
            if (CheckPath(tab.items[i].path) != PathState::Missing) continue;
            if (tab.items[i].d2d_icon) tab.items[i].d2d_icon->Release();
            tab.items.erase(tab.items.begin() + static_cast<ptrdiff_t>(i));
            changed = true;
        }
    }
    if (!changed) return;

    for (Tab& tab : tabs_) RebuildOrder(tab);
    ClearSelection();
    hovered_ = -1;
    Render();
}

void GroupWindow::MoveItemToDesktop(int index) {
    std::vector<Item>& items = Items();
    if (index < 0 || index >= static_cast<int>(items.size())) return;

    const std::wstring source = items[index].path;
    const bool owned = IsPathInsideFolder(source, ActiveTab().folder);
    const bool present = GetFileAttributesW(source.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!present && CheckPath(source) == PathState::Unavailable) {
        MessageBoxW(hwnd_,
                    L"This item is on a path that is currently unavailable. It stays in the "
                    L"group.",
                    L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (owned && present && !IsLooseDesktopPath(source)) {
        const std::wstring desktop = DesktopFolder();
        if (desktop.empty()) {
            MessageBoxW(hwnd_, L"The Desktop folder is not available.", L"Desktop Secretary",
                        MB_OK | MB_ICONWARNING);
            return;
        }

        const HWND target = hwnd_;
        const std::wstring tab_folder = ActiveTab().folder;
        ++pending_operations_;
        if (!app_.PostFileTask([target, source, desktop, tab_folder] {
                const std::wstring destination = UniqueDestination(desktop, source);
                auto* result = new MoveItemResult{source, destination, tab_folder, false};
                if (!destination.empty() &&
                    MoveFileExW(source.c_str(), destination.c_str(), MOVEFILE_COPY_ALLOWED)) {
                    result->moved = true;
                }
                if (!PostMessageW(target, kMoveItemCompleteMessage, 0,
                                  reinterpret_cast<LPARAM>(result))) {
                    delete result;
                }
            })) {
            --pending_operations_;
            MessageBoxW(hwnd_,
                        L"Could not start the move to the Desktop. The item stays in the "
                        L"group.",
                        L"Desktop Secretary", MB_OK | MB_ICONWARNING);
        }
        return;
    }

    if (items[index].d2d_icon) items[index].d2d_icon->Release();
    items.erase(items.begin() + index);
    RebuildOrder(ActiveTab());
    ClearSelection();
    hovered_ = -1;
    app_.NotifyFilesMoved();
    Render();
}

void GroupWindow::UndoLastMove() {
    if (move_journal_.empty() || pending_operations_ > 0) return;

    const size_t index = move_journal_.size() - 1;
    const MoveJournalEntry entry = move_journal_[index];
    const HWND target = hwnd_;
    ++pending_operations_;
    if (!app_.PostFileTask([target, index, entry] {
            UndoResult result;
            result.index = index;
            if (GetFileAttributesW(entry.destination.c_str()) != INVALID_FILE_ATTRIBUTES &&
                GetFileAttributesW(entry.source.c_str()) == INVALID_FILE_ATTRIBUTES &&
                MoveFileExW(entry.destination.c_str(), entry.source.c_str(),
                            MOVEFILE_COPY_ALLOWED)) {
                result.moved = true;
            }
            auto* payload = new UndoResult(std::move(result));
            if (!PostMessageW(target, kUndoCompleteMessage, 0,
                              reinterpret_cast<LPARAM>(payload))) {
                delete payload;
            }
        })) {
        --pending_operations_;
        MessageBoxW(hwnd_,
                    L"Could not start the undo operation. The last move was not changed.",
                    L"Desktop Secretary", MB_OK | MB_ICONWARNING);
    }
}

void GroupWindow::RevealLastMove() const {
    if (move_journal_.empty()) return;
    const std::wstring& destination = move_journal_.back().destination;
    if (GetFileAttributesW(destination.c_str()) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(hwnd_, L"The destination of the last move no longer exists.",
                    L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const std::wstring arguments = L"/select,\"" + destination + L"\"";
    ShellExecuteW(hwnd_, L"open", L"explorer.exe", arguments.c_str(), nullptr,
                  SW_SHOWNORMAL);
}

void GroupWindow::FilterTab() {
    std::wstring filter = ActiveTab().filter;
    if (!PromptText(hwnd_, L"Filter tab", filter, true)) return;
    ActiveTab().filter = filter;
    ClearSelection();
    RebuildOrder(ActiveTab());
    ActiveTab().start_row = 0;
    Render();
}

void GroupWindow::ClearFilter() {
    if (ActiveTab().filter.empty()) return;
    ActiveTab().filter.clear();
    ClearSelection();
    RebuildOrder(ActiveTab());
    ActiveTab().start_row = 0;
    Render();
}

void GroupWindow::SetTabView(ViewMode mode, int icon_scale) {
    SetTabView(active_tab_, mode, icon_scale);
}

void GroupWindow::SetTabView(int index, ViewMode mode, int icon_scale) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
    Tab& tab = tabs_[index];
    icon_scale = std::clamp(icon_scale, 0, 2);
    if (tab.view_mode == mode && tab.icon_scale == icon_scale) return;
    tab.view_mode = mode;
    tab.icon_scale = icon_scale;
    tab.start_row = 0;
    app_.Save();
    Render();
}

void GroupWindow::ChangeIconScale(int delta) {
    if (ActiveTab().view_mode != ViewMode::Icons) return;
    SetTabView(ViewMode::Icons, ActiveTab().icon_scale + delta);
}

void GroupWindow::SortTab(SortField field) {
    ActiveTab().sort_field = field;
    ClearSelection();
    RebuildOrder(ActiveTab());
    ActiveTab().start_row = 0;
    app_.Save();
    Render();
}

void GroupWindow::SetSortDirection(bool descending) {
    if (ActiveTab().sort_descending == descending) return;
    ActiveTab().sort_descending = descending;
    ClearSelection();
    RebuildOrder(ActiveTab());
    ActiveTab().start_row = 0;
    app_.Save();
    Render();
}

void GroupWindow::ShowTabFolder(int index) const {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
    const std::wstring& folder = tabs_[index].folder;
    if (folder.empty() || !IsDirectory(folder)) {
        MessageBoxW(hwnd_, L"This tab has no folder on disk.", L"Desktop Secretary",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    ShellExecuteW(hwnd_, L"open", L"explorer.exe", (L"\"" + folder + L"\"").c_str(), nullptr,
                  SW_SHOWNORMAL);
}

void GroupWindow::ImportFolder() {
    BROWSEINFOW browse{};
    browse.hwndOwner = hwnd_;
    browse.lpszTitle = L"Choose a folder to import as a tab";
    browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_USENEWUI;
    PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&browse);
    if (!id) return;

    wchar_t path[MAX_PATH] = {};
    const bool ok = SHGetPathFromIDListW(id, path) != FALSE;
    CoTaskMemFree(id);
    if (!ok || path[0] == L'\0') return;

    const std::wstring folder(path);
    if (!IsDirectory(folder)) {
        MessageBoxW(hwnd_, L"The selected folder is not available.", L"Desktop Secretary",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    const int existing = FindTabByFolder(folder);
    if (existing >= 0) {
        SwitchTab(existing);
        return;
    }

    Tab tab;
    tab.title = FileNameOf(folder);
    if (tab.title.empty()) tab.title = L"Imported";
    tab.folder = folder;
    tab.imported = !IsPathInsideFolder(folder, GroupsRoot());
    tabs_.push_back(std::move(tab));
    active_tab_ = static_cast<int>(tabs_.size()) - 1;
    tab_scroll_to_active_ = true;
    ClearSelection();
    hovered_ = -1;
    hovered_tab_ = active_tab_;
    StartWatchers();
    SyncTabsFromDisk();
    app_.Save();
    Render();
}

void GroupWindow::SetTabColor(int index, uint32_t color) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
    if (tabs_[index].color == color) return;
    tabs_[index].color = color;
    app_.Save();
    Render();
}

void GroupWindow::ChooseTabColor(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
    static COLORREF custom_colors[16] = {};
    const uint32_t current_rgb = tabs_[index].color & 0xFFFFFFu;
    const COLORREF initial = tabs_[index].color == 0
                                 ? RGB(69, 123, 157)
                                 : RGB((current_rgb >> 16) & 0xFF, (current_rgb >> 8) & 0xFF,
                                       current_rgb & 0xFF);
    CHOOSECOLORW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = hwnd_;
    dialog.rgbResult = initial;
    dialog.lpCustColors = custom_colors;
    dialog.Flags = CC_ANYCOLOR | CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&dialog)) return;

    const COLORREF chosen = dialog.rgbResult;
    uint32_t color = (static_cast<uint32_t>(GetRValue(chosen)) << 16) |
                     (static_cast<uint32_t>(GetGValue(chosen)) << 8) |
                     static_cast<uint32_t>(GetBValue(chosen));
    // Keep custom black distinct from the "no color" default.
    if (color == 0) color = kCustomBlackFlag;
    SetTabColor(index, color);
}

void GroupWindow::DrawTabColorItem(const DRAWITEMSTRUCT& item) const {
    const auto* choice = reinterpret_cast<const TabColorChoice*>(item.itemData);
    if (!choice) return;

    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    HBRUSH background = CreateSolidBrush(selected ? RGB(58, 58, 58) : RGB(32, 32, 32));
    FillRect(item.hDC, &item.rcItem, background);
    DeleteObject(background);

    const int pad = S(8);
    const int swatch = S(15);
    RECT swatch_rect{item.rcItem.left + pad, item.rcItem.top + pad,
                     item.rcItem.left + pad + swatch, item.rcItem.bottom - pad};
    if (choice->color != 0) {
        HBRUSH fill = CreateSolidBrush(RGB((choice->color >> 16) & 0xFF,
                                           (choice->color >> 8) & 0xFF,
                                           choice->color & 0xFF));
        FillRect(item.hDC, &swatch_rect, fill);
        DeleteObject(fill);
    }
    FrameRect(item.hDC, &swatch_rect, GetSysColorBrush(COLOR_WINDOWFRAME));

    std::wstring label = choice->name;
    if (tab_color_menu_tab_ >= 0 && tab_color_menu_tab_ < static_cast<int>(tabs_.size()) &&
        tabs_[tab_color_menu_tab_].color == choice->color) {
        label += L"  (current)";
    }

    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, RGB(240, 240, 240));
    HGDIOBJ old_font = SelectObject(item.hDC, GetStockObject(DEFAULT_GUI_FONT));
    RECT text_rect = item.rcItem;
    text_rect.left = swatch_rect.right + S(8);
    DrawTextW(item.hDC, label.c_str(), -1, &text_rect,
              DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    SelectObject(item.hDC, old_font);
}

void GroupWindow::ToggleLocked() {
    locked_ = !locked_;
    if (locked_) {
        if (dragging_) {
            app_.EndGroupDrag();
            dragging_ = false;
            ReleaseCapture();
        }
        if (resizing_ != ResizeEdge::None) {
            resizing_ = ResizeEdge::None;
            ReleaseCapture();
        }
    }
    app_.Save();
    Render();
}

void GroupWindow::ToggleRolledUp() {
    if (rolled_up_) {
        card_h_ = expanded_h_;
        rolled_up_ = false;
    } else {
        expanded_h_ = card_h_;
        card_h_ = kRolledCardH;
        rolled_up_ = true;
    }
    tab_scroll_to_active_ = true;
    Layout();
    app_.Save();
    Render();
}

void GroupWindow::ReorderTab(int from, int to) {
    if (from < 0 || from >= static_cast<int>(tabs_.size())) return;
    if (to < 0) to = 0;
    if (to >= static_cast<int>(tabs_.size())) to = static_cast<int>(tabs_.size()) - 1;
    if (from == to) return;

    const int old_active = active_tab_;
    Tab moved = std::move(tabs_[from]);
    tabs_.erase(tabs_.begin() + from);
    tabs_.insert(tabs_.begin() + to, std::move(moved));

    if (old_active == from) {
        active_tab_ = to;
    } else if (from < old_active && to >= old_active) {
        --active_tab_;
    } else if (from > old_active && to <= old_active) {
        ++active_tab_;
    }
    tab_scroll_to_active_ = true;
    ClearSelection();
    hovered_ = -1;
    hovered_tab_ = active_tab_;
    app_.Save();
    Render();
}

void GroupWindow::UpdateTabDrag(POINT client) {
    if (!dragging_tab_) return;
    const float scale = TotalScale();
    const int x = static_cast<int>(std::lround(static_cast<double>(client.x) / scale));
    const int y = static_cast<int>(std::lround(static_cast<double>(client.y) / scale));
    int target = HitTab(x, y);
    if (target < 0) target = -1;
    if (target != tab_drag_target_) {
        tab_drag_target_ = target;
        Render();
    }
}

void GroupWindow::FinishTabDrag() {
    const int from = pressed_tab_;
    const int to = tab_drag_target_;
    dragging_tab_ = false;
    tab_drag_armed_ = false;
    tab_drag_target_ = -1;
    pressed_tab_ = -1;
    if (GetCapture() == hwnd_) ReleaseCapture();
    if (from >= 0 && to >= 0) ReorderTab(from, to);
}

void GroupWindow::StartGroupDrag() {
    if (locked_ || dragging_) return;
    ClearSelection();
    dragging_ = true;
    app_.BeginGroupDrag(*this);
    if (GetCapture() != hwnd_) SetCapture(hwnd_);
    GetCursorPos(&drag_cursor_);
    GetWindowRect(hwnd_, &drag_window_);
}

void GroupWindow::Layout() {
    if (!hwnd_) return;
    tab_scroll_to_active_ = true;
    RECT rect{};
    GetWindowRect(hwnd_, &rect);
    SetWindowPos(hwnd_, nullptr, rect.left, rect.top, S(card_w_ + kShadow * 2),
                 S(card_h_ + kShadow * 2), SWP_NOZORDER | SWP_NOACTIVATE);
}

void GroupWindow::EnsureVisible() {
    if (!hwnd_) return;
    RECT window{};
    if (!GetWindowRect(hwnd_, &window)) return;

    const int pad = S(kShadow);
    const RECT card{window.left + pad, window.top + pad, window.right - pad,
                    window.bottom - pad};
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromRect(&card, MONITOR_DEFAULTTONEAREST), &monitor)) return;

    const RECT& work = monitor.rcWork;
    const int card_width = card.right - card.left;
    const int card_height = card.bottom - card.top;
    int x = window.left;
    int y = window.top;

    const bool visible = card.left < work.right && card.right > work.left &&
                         card.top < work.bottom && card.bottom > work.top;
    if (!visible) {
        x = work.right - card_width - 48 - pad;
        y = work.top + 80 - pad;
    }

    int card_left = x + pad;
    int card_top = y + pad;
    if (card_left + card_width > work.right - 8) {
        x = work.right - 8 - card_width - pad;
        card_left = x + pad;
    }
    if (card_top + card_height > work.bottom - 8) {
        y = work.bottom - 8 - card_height - pad;
        card_top = y + pad;
    }
    if (card_left < work.left + 8) x = work.left + 8 - pad;
    if (card_top < work.top + 8) y = work.top + 8 - pad;

    if (x != window.left || y != window.top) {
        SetWindowPos(hwnd_, nullptr, x, y, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        Render();
    }
}

int GroupWindow::HitItem(int x, int y) const {
    const std::vector<Item>& items = Items();
    for (int i = 0; i < static_cast<int>(items.size()); ++i) {
        const RECT& rect = items[i].hit;
        if (rect.right > rect.left && x >= rect.left && x < rect.right && y >= rect.top &&
            y < rect.bottom) {
            return i;
        }
    }
    return -1;
}

void GroupWindow::OpenItem(int index) const {
    const std::vector<Item>& items = Items();
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    ShellExecuteW(hwnd_, L"open", items[index].path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void GroupWindow::CopyItemPath(int index) const {
    const std::vector<Item>& items = Items();
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    const std::wstring& path = items[index].path;

    if (!OpenClipboard(hwnd_)) return;
    if (!EmptyClipboard()) {
        CloseClipboard();
        return;
    }

    const size_t bytes = (path.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory) {
        CloseClipboard();
        return;
    }

    void* destination = GlobalLock(memory);
    if (!destination) {
        GlobalFree(memory);
        CloseClipboard();
        return;
    }

    memcpy(destination, path.c_str(), bytes);
    GlobalUnlock(memory);
    if (!SetClipboardData(CF_UNICODETEXT, memory)) {
        GlobalFree(memory);
    }
    CloseClipboard();
}

void GroupWindow::RevealItem(int index) const {
    const std::vector<Item>& items = Items();
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    const std::wstring arguments = L"/select,\"" + items[index].path + L"\"";
    ShellExecuteW(hwnd_, L"open", L"explorer.exe", arguments.c_str(), nullptr, SW_SHOWNORMAL);
}

int GroupWindow::Columns() const {
    if (ActiveTab().view_mode != ViewMode::Icons) return 1;
    const ViewMetrics metrics = IconMetricsFor(ActiveTab().icon_scale);
    return std::clamp((card_w_ - 32) / metrics.cell_width, 2, 10);
}

int GroupWindow::Rows() const {
    const int canvas_height =
        card_h_ - kHeaderH - (show_status_bar_ ? kStatusH + 14 : 14);
    if (ActiveTab().view_mode == ViewMode::List) {
        return std::max(1, (canvas_height - 7) / kRowH);
    }
    if (ActiveTab().view_mode == ViewMode::Details) {
        return std::max(1, (canvas_height - kDetailsHeaderH - 3) / kRowH);
    }
    const ViewMetrics metrics = IconMetricsFor(ActiveTab().icon_scale);
    return std::max(1, canvas_height / metrics.cell_height);
}

int GroupWindow::MaxStartRow() const {
    const int total_rows =
        (static_cast<int>(ActiveTab().order.size()) + Columns() - 1) / Columns();
    return std::max(0, total_rows - Rows());
}

namespace {

bool NameContains(const std::wstring& name, const std::wstring& filter) {
    if (filter.empty()) return true;
    if (name.size() < filter.size()) return false;
    for (size_t i = 0; i + filter.size() <= name.size(); ++i) {
        if (CompareStringOrdinal(name.c_str() + i, static_cast<int>(filter.size()),
                                 filter.c_str(), static_cast<int>(filter.size()), TRUE) ==
            CSTR_EQUAL) {
            return true;
        }
    }
    return false;
}

int CompareNames(const std::wstring& a, const std::wstring& b) {
    const int result = CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE);
    return result == CSTR_LESS_THAN ? -1 : (result == CSTR_GREATER_THAN ? 1 : 0);
}

}  // namespace

void GroupWindow::RebuildOrder(Tab& tab) {
    struct SortEntry {
        int index = 0;
        bool folder = false;
        std::wstring name;
        std::wstring extension;
        FILETIME modified{};
        FILETIME created{};
        FILETIME accessed{};
        ULARGE_INTEGER size{};
    };

    const auto extension = [](const std::wstring& name) {
        const size_t dot = name.find_last_of(L'.');
        if (dot == std::wstring::npos || dot == 0) return std::wstring();
        return name.substr(dot + 1);
    };

    std::vector<SortEntry> entries;
    entries.reserve(tab.items.size());
    tab.total_size = 0;
    for (int i = 0; i < static_cast<int>(tab.items.size()); ++i) {
        Item& item = tab.items[i];
        WIN32_FILE_ATTRIBUTE_DATA data{};
        const bool was_folder = item.is_folder;
        const bool had_loaded_size = item.size_loaded;
        const unsigned long long previous_size = item.size;
        item.size = 0;
        item.is_folder = false;
        if (GetFileAttributesExW(item.path.c_str(), GetFileExInfoStandard, &data)) {
            item.is_folder = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            item.modified = data.ftLastWriteTime;
            if (item.is_folder) {
                // A recursive folder size survives sorting/filtering; only a
                // fresh item (or an invalidated one) starts at zero.
                item.size_loaded = was_folder && had_loaded_size;
                item.size = item.size_loaded ? previous_size : 0;
                item.folder_modified =
                    (static_cast<unsigned long long>(data.ftLastWriteTime.dwHighDateTime)
                     << 32) |
                    data.ftLastWriteTime.dwLowDateTime;
                if (!item.size_loaded && item.folder_modified != 0) {
                    if (const auto cached = GetFolderSizeCache(item.path);
                        cached && cached->modified == item.folder_modified) {
                        item.size = cached->size;
                        item.size_index = cached->index;
                        item.size_loaded = true;
                        item.size_pending = false;
                    }
                }
                if (!was_folder) item.size_pending = false;
            } else {
                item.size = (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) |
                            data.nFileSizeLow;
                item.size_index.reset();
                item.size_loaded = true;
                item.size_pending = false;
                item.folder_modified = 0;
            }
            tab.total_size += item.size;
        } else {
            item.size_index.reset();
            item.size_loaded = false;
            item.size_pending = false;
            item.folder_modified = 0;
            item.modified = FILETIME{};
        }
        if (!NameContains(item.name, tab.filter)) continue;
        SortEntry entry;
        entry.index = i;
        entry.name = item.name;
        entry.extension = extension(item.name);
        entry.folder = item.is_folder;
        entry.modified = data.ftLastWriteTime;
        entry.created = data.ftCreationTime;
        entry.accessed = data.ftLastAccessTime;
        entry.size.QuadPart = item.size;
        entries.push_back(std::move(entry));
    }

    const auto compare_names = [](const SortEntry& left, const SortEntry& right) {
        const int result = CompareStringOrdinal(left.name.c_str(), -1, right.name.c_str(), -1,
                                                TRUE);
        return result == CSTR_LESS_THAN ? -1 : (result == CSTR_GREATER_THAN ? 1 : 0);
    };

    std::stable_sort(entries.begin(), entries.end(),
                     [&](const SortEntry& left, const SortEntry& right) {
                         if (left.folder != right.folder) return left.folder;

                         int result = 0;
                         switch (tab.sort_field) {
                         case SortField::Name:
                             result = compare_names(left, right);
                             break;
                         case SortField::Modified:
                             result = CompareFileTime(&left.modified, &right.modified);
                             if (result == 0) result = compare_names(left, right);
                             break;
                         case SortField::Created:
                             result = CompareFileTime(&left.created, &right.created);
                             if (result == 0) result = compare_names(left, right);
                             break;
                         case SortField::Accessed:
                             result = CompareFileTime(&left.accessed, &right.accessed);
                             if (result == 0) result = compare_names(left, right);
                             break;
                         case SortField::Type:
                             result = left.folder ? compare_names(left, right)
                                                  : CompareStringOrdinal(
                                                        left.extension.c_str(), -1,
                                                        right.extension.c_str(), -1, TRUE);
                             if (result == CSTR_LESS_THAN) result = -1;
                             if (result == CSTR_GREATER_THAN) result = 1;
                             if (result == 0) result = compare_names(left, right);
                             break;
                         case SortField::Size:
                             if (left.size.QuadPart != right.size.QuadPart) {
                                 result = left.size.QuadPart < right.size.QuadPart ? -1 : 1;
                             } else {
                                 result = compare_names(left, right);
                             }
                             break;
                         }

                         if (result == 0) return false;
                         return tab.sort_descending ? result > 0 : result < 0;
                     });

    tab.order.clear();
    tab.order.reserve(entries.size());
    for (const SortEntry& entry : entries) tab.order.push_back(entry.index);
}

void GroupWindow::RequestFolderSizes() {
    if (!hwnd_ || !show_status_bar_ || tabs_.empty()) return;
    // Only the active tab feeds the status bar. Scanning large folders in
    // inactive tabs just steals I/O from the one the user is looking at.
    Tab& tab = ActiveTab();
    const HWND target = hwnd_;
    for (Item& item : tab.items) {
        if (!item.is_folder || item.size_loaded || item.size_pending) continue;
        item.size_pending = true;
        const std::wstring path = item.path;
        const unsigned long long generation = item.size_generation;
        const unsigned long long modified = item.folder_modified;
        if (!app_.PostSizeTask([target, path, generation, modified] {
                auto index = std::make_shared<FolderSizeIndex>(ScanFolderSize(path));
                auto* result = new FolderSizeResult{path, index->total, std::move(index),
                                                    generation, modified};
                if (!PostMessageW(target, kFolderSizeMessage, 0,
                                  reinterpret_cast<LPARAM>(result))) {
                    delete result;
                }
            })) {
            item.size_pending = false;
        }
    }
}
bool GroupWindow::IsSelectedPath(const std::wstring& path) const {
    for (const std::wstring& selected : selected_paths_) {
        if (SamePath(selected, path)) return true;
    }
    return false;
}

void GroupWindow::ClearSelection() {
    selected_paths_.clear();
    selection_anchor_.clear();
    selected_ = -1;
}

void GroupWindow::ClearSelectionUnlessWindow(HWND clicked) {
    if (clicked == hwnd_) return;
    if (selected_paths_.empty() && selected_ < 0) return;
    ClearSelection();
    Render();
}

void GroupWindow::SelectOnly(int index) {
    const std::vector<Item>& items = Items();
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    ClearSelection();
    selected_paths_.push_back(items[index].path);
    selection_anchor_ = items[index].path;
    selected_ = index;
}

void GroupWindow::ToggleSelection(int index) {
    const std::vector<Item>& items = Items();
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    const std::wstring& path = items[index].path;
    for (size_t i = 0; i < selected_paths_.size(); ++i) {
        if (SamePath(selected_paths_[i], path)) {
            selected_paths_.erase(selected_paths_.begin() + static_cast<ptrdiff_t>(i));
            if (SamePath(selection_anchor_, path)) selection_anchor_.clear();
            if (selected_ == index) {
                selected_ = -1;
                if (!selected_paths_.empty()) {
                    for (int j = 0; j < static_cast<int>(items.size()); ++j) {
                        if (SamePath(items[j].path, selected_paths_.front())) {
                            selected_ = j;
                            break;
                        }
                    }
                }
            }
            return;
        }
    }
    selected_paths_.push_back(path);
    selection_anchor_ = path;
    selected_ = index;
}

void GroupWindow::SelectRange(int index) {
    const Tab& tab = ActiveTab();
    if (index < 0 || index >= static_cast<int>(tab.items.size()) || selection_anchor_.empty()) {
        SelectOnly(index);
        return;
    }

    int anchor_pos = -1;
    int target_pos = -1;
    for (int i = 0; i < static_cast<int>(tab.order.size()); ++i) {
        const Item& item = tab.items[tab.order[i]];
        if (SamePath(item.path, selection_anchor_)) anchor_pos = i;
        if (tab.order[i] == index) target_pos = i;
    }
    if (anchor_pos < 0 || target_pos < 0) {
        SelectOnly(index);
        return;
    }

    selected_paths_.clear();
    const int first = std::min(anchor_pos, target_pos);
    const int last = std::max(anchor_pos, target_pos);
    selected_paths_.reserve(static_cast<size_t>(last - first + 1));
    for (int i = first; i <= last; ++i) {
        selected_paths_.push_back(tab.items[tab.order[i]].path);
    }
    selected_ = index;
}

bool GroupWindow::UpdateHoverFromCursor() {
    if (!hwnd_) return false;

    POINT cursor{};
    if (!GetCursorPos(&cursor)) return false;
    ScreenToClient(hwnd_, &cursor);
    RECT client{};
    GetClientRect(hwnd_, &client);
    if (!Contains(client, cursor.x, cursor.y)) {
        const bool changed = hovered_ != -1 || hovered_tab_ != -1;
        hovered_ = -1;
        hovered_tab_ = -1;
        return changed;
    }

    const float scale = TotalScale();
    const int x = static_cast<int>(std::lround(static_cast<double>(cursor.x) / scale));
    const int y = static_cast<int>(std::lround(static_cast<double>(cursor.y) / scale));
    const int tab = HitTab(x, y);
    const int hit = tab >= 0 ? -1 : HitItem(x, y);
    const bool changed = tab != hovered_tab_ || hit != hovered_;
    hovered_tab_ = tab;
    hovered_ = hit;
    return changed;
}

void GroupWindow::ScrollBy(int rows) {
    const int max_start = MaxStartRow();
    int& start_row = ActiveTab().start_row;
    const int next = std::clamp(start_row + rows, 0, max_start);
    const bool layout_changed = next != start_row;
    if (layout_changed) {
        start_row = next;
        Render();
    }
    if (UpdateHoverFromCursor()) Render();
}

void GroupWindow::ScrollTabs(int delta) {
    if (delta == 0) return;
    tab_scroll_to_active_ = false;
    const int previous = tab_scroll_;
    tab_scroll_ = std::max(0, tab_scroll_ + delta);
    if (tab_scroll_ == previous) return;
    Render();
}

void GroupWindow::StopWatchers() {
    watchers_.clear();
}

void GroupWindow::StartWatchers() {
    StopWatchers();
    if (!hwnd_) return;
    watchers_.reserve(tabs_.size());
    for (const Tab& tab : tabs_) {
        if (tab.folder.empty()) continue;
        watchers_.push_back(std::make_unique<TabWatcher>(hwnd_, tab.folder));
    }
}

void GroupWindow::SyncTabsFromDisk() {
    bool any_changed = false;
    for (Tab& tab : tabs_) {
        if (tab.folder.empty()) continue;
        WIN32_FIND_DATAW data{};
        HANDLE find = FindFirstFileW((tab.folder + L"\\*").c_str(), &data);
        if (find == INVALID_HANDLE_VALUE) continue;

        std::vector<std::wstring> entries;
        do {
            if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) {
                continue;
            }
            entries.push_back(tab.folder + L"\\" + data.cFileName);
        } while (FindNextFileW(find, &data));
        FindClose(find);

        bool changed = false;
        for (size_t i = tab.items.size(); i-- > 0;) {
            if (!IsPathInsideFolder(tab.items[i].path, tab.folder)) continue;
            if (GetFileAttributesW(tab.items[i].path.c_str()) != INVALID_FILE_ATTRIBUTES) {
                continue;
            }
            if (tab.items[i].d2d_icon) tab.items[i].d2d_icon->Release();
            tab.items.erase(tab.items.begin() + static_cast<ptrdiff_t>(i));
            changed = true;
        }

        for (const std::wstring& path : entries) {
            bool present = false;
            for (const Item& item : tab.items) {
                if (SamePath(item.path, path)) {
                    present = true;
                    break;
                }
            }
            if (present) continue;

            Item item;
            item.path = path;
            item.name = FileNameOf(path);
            item.icon_available = true;
            tab.items.push_back(std::move(item));
            changed = true;
        }

        for (Item& item : tab.items) {
            if (!item.is_folder) continue;
            WIN32_FILE_ATTRIBUTE_DATA attributes{};
            if (!GetFileAttributesExW(item.path.c_str(), GetFileExInfoStandard, &attributes) ||
                (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                continue;
            }
            const unsigned long long modified =
                (static_cast<unsigned long long>(attributes.ftLastWriteTime.dwHighDateTime)
                 << 32) |
                attributes.ftLastWriteTime.dwLowDateTime;
            if (item.folder_modified != 0 && item.folder_modified != modified) {
                // Only this folder's direct contents changed; do not force a
                // rescan of every other folder in the tab.
                item.size = 0;
                item.size_index.reset();
                item.size_loaded = false;
                item.size_pending = false;
                ++item.size_generation;
                RemoveFolderSizeCache(item.path);
                changed = true;
            }
            item.folder_modified = modified;
        }

        if (changed) {
            RebuildOrder(tab);
            needs_save_ = true;
            any_changed = true;
        }
    }

    RequestFolderSizes();
    if (!any_changed) return;
    ClearSelection();
    hovered_ = -1;
    app_.NotifyFilesMoved();
    Render();
}

void GroupWindow::ApplyFileChanges(const std::vector<FileChange>& changes) {
    std::vector<bool> changed_tabs(tabs_.size(), false);
    bool any_changed = false;
    bool nested_refresh = false;

    for (const FileChange& change : changes) {
        const int tab_index = FindTabByFolder(change.tab_folder);
        if (tab_index < 0) continue;
        Tab& tab = tabs_[tab_index];

        const size_t slash = change.path.find_last_of(L"\\/");
        if (slash == std::wstring::npos ||
            !IsPathInsideFolder(change.path, tab.folder)) {
            continue;
        }

        const bool direct =
            SamePath(change.path.substr(0, slash), tab.folder);
        if (!direct) {
            int folder_index = -1;
            size_t longest = 0;
            for (int i = 0; i < static_cast<int>(tab.items.size()); ++i) {
                const Item& item = tab.items[i];
                if (!item.is_folder || !IsPathInsideFolder(change.path, item.path)) {
                    continue;
                }
                if (item.path.size() > longest) {
                    longest = item.path.size();
                    folder_index = i;
                }
            }
            if (folder_index < 0) continue;

            Item& folder = tab.items[folder_index];
            const auto fallback = [&] {
                if (folder.size_loaded || folder.size_pending || folder.size != 0 ||
                    folder.size_index) {
                    tab.total_size -= std::min(tab.total_size, folder.size);
                    folder.size = 0;
                    folder.size_index.reset();
                    folder.size_loaded = false;
                    folder.size_pending = false;
                    ++folder.size_generation;
                }
                RemoveFolderSizeCache(folder.path);
                WIN32_FILE_ATTRIBUTE_DATA attributes{};
                if (GetFileAttributesExW(folder.path.c_str(), GetFileExInfoStandard,
                                         &attributes)) {
                    folder.folder_modified =
                        (static_cast<unsigned long long>(
                             attributes.ftLastWriteTime.dwHighDateTime)
                         << 32) |
                        attributes.ftLastWriteTime.dwLowDateTime;
                }
                changed_tabs[static_cast<size_t>(tab_index)] = true;
                any_changed = true;
                nested_refresh = true;
            };

            const std::shared_ptr<FolderSizeIndex> index = folder.size_index;
            const std::wstring parent = ParentDirectoryOf(change.path);
            if (!index || parent.empty() ||
                index->direct.find(parent) == index->direct.end()) {
                fallback();
                continue;
            }

            const auto apply_delta = [&](long long delta) {
                if (delta >= 0) {
                    const unsigned long long amount = static_cast<unsigned long long>(delta);
                    folder.size += amount;
                    tab.total_size += amount;
                    index->total += amount;
                } else {
                    const unsigned long long amount =
                        static_cast<unsigned long long>(-delta);
                    const unsigned long long removed =
                        std::min(amount, folder.size);
                    folder.size -= removed;
                    tab.total_size -= std::min(tab.total_size, removed);
                    index->total -= std::min(index->total, removed);
                }
            };

            const auto update_folder_modified = [&] {
                WIN32_FILE_ATTRIBUTE_DATA attributes{};
                if (GetFileAttributesExW(folder.path.c_str(), GetFileExInfoStandard,
                                         &attributes)) {
                    folder.folder_modified =
                        (static_cast<unsigned long long>(
                             attributes.ftLastWriteTime.dwHighDateTime)
                         << 32) |
                        attributes.ftLastWriteTime.dwLowDateTime;
                }
            };

            const auto update_direct = [&]() -> bool {
                WIN32_FILE_ATTRIBUTE_DATA attributes{};
                if (!GetFileAttributesExW(parent.c_str(), GetFileExInfoStandard,
                                          &attributes) ||
                    (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                    return false;
                }
                const auto current = index->direct.find(parent);
                if (current == index->direct.end()) return false;
                const unsigned long long before = current->second;
                const unsigned long long after = DirectoryDirectSize(parent);
                if (before == after) return true;
                const long long delta = static_cast<long long>(after) -
                                        static_cast<long long>(before);
                if (!AddDirectoryDelta(*index, parent, folder.path, delta)) return false;
                current->second = after;
                apply_delta(delta);
                return true;
            };

            WIN32_FILE_ATTRIBUTE_DATA attributes{};
            const bool exists =
                GetFileAttributesExW(change.path.c_str(), GetFileExInfoStandard, &attributes) !=
                FALSE;
            bool was_directory = false;
            if (change.action == FILE_ACTION_REMOVED ||
                change.action == FILE_ACTION_RENAMED_OLD_NAME) {
                was_directory = index->recursive.find(change.path) != index->recursive.end();
            } else if (exists) {
                was_directory =
                    (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            } else {
                fallback();
                continue;
            }

            bool updated = false;
            if (was_directory) {
                if (change.action == FILE_ACTION_ADDED ||
                    change.action == FILE_ACTION_RENAMED_NEW_NAME) {
                    if (index->recursive.find(parent) == index->recursive.end()) {
                        fallback();
                        continue;
                    }
                    index->direct.emplace(change.path, 0);
                    index->recursive.emplace(change.path, 0);
                    update_folder_modified();
                    PutFolderSizeCache(folder.path, folder.size, folder.folder_modified,
                                       folder.size_index);
                    updated = true;
                } else if (change.action == FILE_ACTION_REMOVED ||
                           change.action == FILE_ACTION_RENAMED_OLD_NAME) {
                    const auto old = index->recursive.find(change.path);
                    if (old == index->recursive.end()) {
                        fallback();
                        continue;
                    }
                    const unsigned long long removed = old->second;
                    if (!AddDirectoryDelta(*index, parent, folder.path,
                                           -static_cast<long long>(removed))) {
                        fallback();
                        continue;
                    }
                    EraseDirectoryIndex(*index, change.path);
                    apply_delta(-static_cast<long long>(removed));
                    update_folder_modified();
                    PutFolderSizeCache(folder.path, folder.size, folder.folder_modified,
                                       folder.size_index);
                    updated = true;
                } else if (change.action == FILE_ACTION_MODIFIED) {
                    // A directory timestamp changes when a child changes; the
                    // child event carries the size delta. Ignore this duplicate.
                    updated = true;
                } else {
                    fallback();
                    continue;
                }
            } else {
                if (!update_direct()) {
                    fallback();
                    continue;
                }
                update_folder_modified();
                PutFolderSizeCache(folder.path, folder.size, folder.folder_modified,
                                   folder.size_index);
                updated = true;
            }

            if (!updated) continue;
            changed_tabs[static_cast<size_t>(tab_index)] = true;
            any_changed = true;
            continue;
        }

        const auto find_item = [&](const std::wstring& path) {
            for (int i = 0; i < static_cast<int>(tab.items.size()); ++i) {
                if (SamePath(tab.items[i].path, path)) return i;
            }
            return -1;
        };

        const auto remove_item = [&](int index) {
            if (index < 0 || index >= static_cast<int>(tab.items.size())) return;
            Item& item = tab.items[index];
            tab.total_size -= std::min(tab.total_size, item.size);
            if (item.is_folder) RemoveFolderSizeCache(item.path);
            if (item.d2d_icon) {
                item.d2d_icon->Release();
                item.d2d_icon = nullptr;
            }
            tab.items.erase(tab.items.begin() + index);
            for (size_t i = 0; i < tab.order.size();) {
                if (tab.order[i] == index) {
                    tab.order.erase(tab.order.begin() + static_cast<ptrdiff_t>(i));
                    continue;
                }
                if (tab.order[i] > index) --tab.order[i];
                ++i;
            }
            ClearSelection();
            hovered_ = -1;
            changed_tabs[static_cast<size_t>(tab_index)] = true;
            any_changed = true;
        };

        const auto add_or_update = [&](const std::wstring& path) {
            WIN32_FILE_ATTRIBUTE_DATA attributes{};
            if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes)) {
                remove_item(find_item(path));
                return;
            }
            const bool is_folder =
                (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const unsigned long long file_size =
                (static_cast<unsigned long long>(attributes.nFileSizeHigh) << 32) |
                attributes.nFileSizeLow;
            const unsigned long long modified =
                (static_cast<unsigned long long>(attributes.ftLastWriteTime.dwHighDateTime)
                 << 32) |
                attributes.ftLastWriteTime.dwLowDateTime;

            const int index = find_item(path);
            if (index < 0) {
                Item item;
                item.path = path;
                item.name = FileNameOf(path);
                item.icon_available = true;
                item.is_folder = is_folder;
                item.modified = attributes.ftLastWriteTime;
                item.folder_modified = is_folder ? modified : 0;
                item.size = is_folder ? 0 : file_size;
                item.size_loaded = !is_folder;
                tab.items.push_back(std::move(item));
                const int new_index = static_cast<int>(tab.items.size()) - 1;
                if (NameContains(tab.items[new_index].name, tab.filter)) {
                    tab.order.push_back(new_index);
                }
                tab.total_size += is_folder ? 0 : file_size;
                if (is_folder) RequestFolderSizes();
                changed_tabs[static_cast<size_t>(tab_index)] = true;
                any_changed = true;
                return;
            }

            Item& item = tab.items[index];
            const bool was_folder = item.is_folder;
            const unsigned long long old_size = item.size;
            item.is_folder = is_folder;
            item.modified = attributes.ftLastWriteTime;
            item.folder_modified = is_folder ? modified : 0;
            if (is_folder) {
                item.size = 0;
                item.size_index.reset();
                item.size_loaded = false;
                item.size_pending = false;
                ++item.size_generation;
                tab.total_size -= std::min(tab.total_size, old_size);
            } else {
                item.size = file_size;
                item.size_index.reset();
                item.size_loaded = true;
                item.size_pending = false;
                if (was_folder) {
                    tab.total_size -= std::min(tab.total_size, old_size);
                } else {
                    tab.total_size = tab.total_size - old_size + file_size;
                }
            }
            if (!was_folder && is_folder) {
                if (NameContains(item.name, tab.filter) &&
                    std::find(tab.order.begin(), tab.order.end(), index) == tab.order.end()) {
                    tab.order.push_back(index);
                }
            }
            if (is_folder) RequestFolderSizes();
            changed_tabs[static_cast<size_t>(tab_index)] = true;
            any_changed = true;
        };

        switch (change.action) {
        case FILE_ACTION_ADDED:
        case FILE_ACTION_RENAMED_NEW_NAME:
            add_or_update(change.path);
            break;
        case FILE_ACTION_REMOVED:
        case FILE_ACTION_RENAMED_OLD_NAME:
            remove_item(find_item(change.path));
            break;
        case FILE_ACTION_MODIFIED:
            add_or_update(change.path);
            break;
        default:
            break;
        }
    }

    if (!any_changed) return;
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (!changed_tabs[i]) continue;
        if (tabs_[i].items.size() <= 2048) RebuildOrder(tabs_[i]);
    }
    if (nested_refresh) {
        // Coalesce bursts of uncacheable nested changes into one folder scan.
        SetTimer(hwnd_, kFolderSizeRefreshTimer, 400, nullptr);
    } else {
        RequestFolderSizes();
    }
    needs_save_ = true;
    app_.NotifyFilesMoved();
    Render();
}

bool GroupWindow::EnsureTarget(int width, int height) {
    if (!renderer_ || !renderer_->Init()) return false;
    if (renderer_->target && renderer_->width == static_cast<UINT>(width) &&
        renderer_->height == static_cast<UINT>(height) && renderer_->dpi == dpi_) {
        return true;
    }

    ReleaseIconBitmaps();
    renderer_->ReleaseTarget();

    BITMAPINFO dib_info{};
    dib_info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    dib_info.bmiHeader.biWidth = width;
    dib_info.bmiHeader.biHeight = -height;
    dib_info.bmiHeader.biPlanes = 1;
    dib_info.bmiHeader.biBitCount = 32;
    dib_info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(nullptr, &dib_info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) {
        if (dib) DeleteObject(dib);
        return false;
    }
    HDC dib_dc = CreateCompatibleDC(nullptr);
    if (!dib_dc) {
        DeleteObject(dib);
        return false;
    }
    SelectObject(dib_dc, dib);

    const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(dpi_), static_cast<float>(dpi_));

    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> dc_target;
    if (FAILED(SharedFactories().d2d->CreateDCRenderTarget(&properties,
                                                           dc_target.GetAddressOf()))) {
        DeleteDC(dib_dc);
        DeleteObject(dib);
        return false;
    }

    const RECT target_rect{0, 0, width, height};
    if (FAILED(dc_target->BindDC(dib_dc, &target_rect))) {
        DeleteDC(dib_dc);
        DeleteObject(dib);
        return false;
    }
    dc_target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    dc_target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    renderer_->target = dc_target;
    renderer_->dib = dib;
    renderer_->dib_dc = dib_dc;
    renderer_->width = static_cast<UINT>(width);
    renderer_->height = static_cast<UINT>(height);
    renderer_->dpi = dpi_;
    ++renderer_->generation;
    return true;
}

void GroupWindow::ReleaseTarget() {
    if (!renderer_) return;
    ReleaseIconBitmaps();
    renderer_->ReleaseTarget();
}

void GroupWindow::UpdateFreeSpaceText() {
    if (!show_status_bar_ || tabs_.empty()) {
        status_free_space_.clear();
        status_free_space_folder_.clear();
        return;
    }
    const std::wstring& folder = ActiveTab().folder;
    const ULONGLONG now = GetTickCount64();
    if (!folder.empty() && SamePath(folder, status_free_space_folder_) &&
        now < status_free_space_updated_) {
        return;
    }
    status_free_space_folder_ = folder;
    status_free_space_updated_ = now + 5000;
    status_free_space_.clear();
    if (folder.empty()) return;

    ULARGE_INTEGER free_bytes{};
    ULARGE_INTEGER total_bytes{};
    ULARGE_INTEGER total_free{};
    if (!GetDiskFreeSpaceExW(folder.c_str(), &free_bytes, &total_bytes, &total_free)) {
        return;
    }
    std::wstring prefix;
    if (folder.size() >= 2 && folder[1] == L':') prefix = folder.substr(0, 2) + L" ";
    status_free_space_ = prefix + FormatByteSize(free_bytes.QuadPart) + L" free";
}

void GroupWindow::Render() {
    if (!hwnd_) return;

    UpdateFreeSpaceText();

    const int width = S(card_w_ + kShadow * 2);
    const int height = S(card_h_ + kShadow * 2);
    if (!EnsureTarget(width, height)) return;

    ID2D1RenderTarget* target = renderer_->target.Get();
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    target->SetTransform(D2D1::Matrix3x2F::Scale(user_scale_, user_scale_));

    const auto solid = [this](D2D1_COLOR_F color) { return renderer_->Brush(color); };
    const auto rounded = [](const D2D1_RECT_F& rect, float radius) {
        return D2D1::RoundedRect(rect, radius, radius);
    };

    const D2D1_RECT_F card =
        D2D1::RectF(static_cast<float>(kShadow), static_cast<float>(kShadow),
                    static_cast<float>(kShadow + card_w_),
                    static_cast<float>(kShadow + card_h_));

    auto shadow_brush = solid(Color(0, 0, 0, 3));
    if (shadow_brush) {
        for (int i = 16; i >= 1; --i) {
            const D2D1_RECT_F shadow = D2D1::RectF(
                card.left - i * 0.55f, card.top + 2.0f + i * 0.8f,
                card.right + i * 0.55f, card.bottom + 2.0f + i * 0.8f + i * 1.1f);
            target->FillRoundedRectangle(rounded(shadow, kRadius + i * 0.55f),
                                         shadow_brush.Get());
        }
    }

    if (!renderer_->card_fill) {
        D2D1_GRADIENT_STOP stops[2];
        stops[0].position = 0.0f;
        stops[0].color = Color(28, 30, 34, 235);
        stops[1].position = 1.0f;
        stops[1].color = Color(17, 18, 21, 245);
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> stop_collection;
        target->CreateGradientStopCollection(stops, 2, D2D1_GAMMA_2_2,
                                             D2D1_EXTEND_MODE_CLAMP,
                                             stop_collection.GetAddressOf());
        if (stop_collection) {
            target->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(
                    D2D1::Point2F(card.left, card.top),
                    D2D1::Point2F(card.left, card.bottom)),
                stop_collection.Get(), renderer_->card_fill.GetAddressOf());
        }
    }
    if (renderer_->card_fill) {
        target->FillRoundedRectangle(rounded(card, kRadius), renderer_->card_fill.Get());
    }

    auto border = solid(Color(255, 255, 255, 34));
    if (border) target->DrawRoundedRectangle(rounded(card, kRadius), border.Get(), 1.0f);

    const D2D1_RECT_F canvas =
        D2D1::RectF(card.left + 10, card.top + kHeaderH + 2, card.right - 10,
                    card.bottom - (show_status_bar_ ? kStatusH + 12 : 10));
    auto canvas_fill = solid(Color(0, 0, 0, 38));
    if (canvas_fill) {
        target->FillRoundedRectangle(rounded(canvas, 12), canvas_fill.Get());
    }
    auto canvas_edge = solid(Color(255, 255, 255, 16));
    if (canvas_edge) {
        target->DrawRoundedRectangle(rounded(canvas, 12), canvas_edge.Get(), 1.0f);
    }

    auto text_brush = solid(Color(243, 243, 243));
    auto muted_brush = solid(Color(166, 166, 166));

    std::vector<Item>& items = Items();
    const std::vector<int>& order = ActiveTab().order;
    int& start_row = ActiveTab().start_row;

    const float tab_top = card.top + (kHeaderH - kTabHeight) / 2.0f;
    tab_hits_.assign(tabs_.size(), RECT{});
    tab_scroll_left_hit_ = RECT{};
    tab_scroll_right_hit_ = RECT{};

    const int tab_count = static_cast<int>(tabs_.size());
    const float tabs_left = card.left + 14.0f;
    const float tabs_right = card.right - 14.0f - static_cast<float>(kHeaderButtonW);
    const float tabs_available = std::max(0.0f, tabs_right - tabs_left);
    float tab_w = 0.0f;
    int first_tab = 0;
    int visible_tabs = 0;
    float tab_area_left = tabs_left;
    float tab_area_right = tabs_right;
    bool overflow = false;

    if (tab_count > 0) {
        const float fit_width =
            (tabs_available - kTabGap * (tab_count - 1)) / static_cast<float>(tab_count);
        overflow = fit_width < kTabMinW;
        if (!overflow) {
            tab_w = std::max(0.0f, fit_width);
            visible_tabs = tab_count;
            tab_scroll_ = 0;
            tab_scroll_to_active_ = false;
        } else {
            tab_area_left = tabs_left + kTabArrowW + kTabGap;
            tab_area_right = tabs_right - kTabArrowW - kTabGap;
            const float visible_width = std::max(0.0f, tab_area_right - tab_area_left);
            visible_tabs = std::max(
                1, static_cast<int>((visible_width + kTabGap) / (kTabMinW + kTabGap)));
            visible_tabs = std::min(visible_tabs, tab_count);
            tab_w = visible_tabs == 1 ? std::min(kTabMinW, visible_width) : kTabMinW;

            const int max_scroll = std::max(0, tab_count - visible_tabs);
            if (tab_scroll_to_active_) {
                if (active_tab_ < tab_scroll_) {
                    tab_scroll_ = active_tab_;
                } else if (active_tab_ >= tab_scroll_ + visible_tabs) {
                    tab_scroll_ = active_tab_ - visible_tabs + 1;
                }
                tab_scroll_to_active_ = false;
            }
            tab_scroll_ = std::clamp(tab_scroll_, 0, max_scroll);
            first_tab = tab_scroll_;

            tab_scroll_left_hit_ = RECT{
                static_cast<LONG>(tabs_left), static_cast<LONG>(tab_top),
                static_cast<LONG>(tabs_left + kTabArrowW),
                static_cast<LONG>(tab_top + kTabHeight)};
            tab_scroll_right_hit_ = RECT{
                static_cast<LONG>(tabs_right - kTabArrowW), static_cast<LONG>(tab_top),
                static_cast<LONG>(tabs_right), static_cast<LONG>(tab_top + kTabHeight)};

            const bool can_scroll_left = tab_scroll_ > 0;
            const bool can_scroll_right = tab_scroll_ + visible_tabs < tab_count;
            const auto draw_arrow = [&](const RECT& hit, bool enabled, bool right) {
                auto arrow_fill = solid(Color(255, 255, 255, enabled ? 12 : 4));
                if (arrow_fill) {
                    target->FillRoundedRectangle(
                        rounded(D2D1::RectF(static_cast<float>(hit.left),
                                            static_cast<float>(hit.top),
                                            static_cast<float>(hit.right),
                                            static_cast<float>(hit.bottom)),
                                4),
                        arrow_fill.Get());
                }
                auto arrow_ink = solid(enabled ? Color(243, 243, 243) : Color(90, 90, 90));
                if (arrow_ink) {
                    const float mid_x = (hit.left + hit.right) / 2.0f;
                    const float mid_y = (hit.top + hit.bottom) / 2.0f;
                    const float dx = right ? 2.0f : -2.0f;
                    target->DrawLine(D2D1::Point2F(mid_x - dx, mid_y - 4.0f),
                                     D2D1::Point2F(mid_x + dx, mid_y), arrow_ink.Get(),
                                     1.5f);
                    target->DrawLine(D2D1::Point2F(mid_x + dx, mid_y),
                                     D2D1::Point2F(mid_x - dx, mid_y + 4.0f),
                                     arrow_ink.Get(), 1.5f);
                }
            };
            draw_arrow(tab_scroll_left_hit_, can_scroll_left, false);
            draw_arrow(tab_scroll_right_hit_, can_scroll_right, true);
        }
    } else {
        tab_scroll_ = 0;
        tab_scroll_to_active_ = false;
    }

    float tab_x = tab_area_left;
    for (int visible_index = 0; visible_index < visible_tabs; ++visible_index) {
        const size_t i = static_cast<size_t>(first_tab + visible_index);
        if (i >= tabs_.size()) break;

        tab_hits_[i] = RECT{static_cast<LONG>(tab_x), static_cast<LONG>(tab_top),
                            static_cast<LONG>(tab_x + tab_w),
                            static_cast<LONG>(tab_top + kTabHeight)};
        const bool active = static_cast<int>(i) == active_tab_;
        const bool hovered = static_cast<int>(i) == hovered_tab_;

        const uint32_t rgb = tabs_[i].color & 0xFFFFFFu;
        const bool colored = tabs_[i].color != 0;
        const BYTE red = static_cast<BYTE>((rgb >> 16) & 0xFF);
        const BYTE green = static_cast<BYTE>((rgb >> 8) & 0xFF);
        const BYTE blue = static_cast<BYTE>(rgb & 0xFF);
        const BYTE fill_alpha = static_cast<BYTE>(active ? 235 : (hovered ? 195 : 160));
        auto tab_fill = colored
                            ? solid(Color(red, green, blue, fill_alpha))
                            : solid(Color(255, 255, 255, active ? 34 : (hovered ? 18 : 6)));
        if (tab_fill) {
            target->FillRoundedRectangle(
                rounded(D2D1::RectF(tab_x, tab_top, tab_x + tab_w, tab_top + kTabHeight), 4),
                tab_fill.Get());
        }
        if (renderer_->tab_format) {
            Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> custom_ink;
            ID2D1Brush* tab_text = active ? text_brush.Get() : muted_brush.Get();
            if (colored) {
                // Keep colored tabs legible with white text and a dark shadow.
                // Dark ink on a black shadow made medium-bright colors vanish.
                custom_ink = solid(Color(250, 250, 250, 250));
                tab_text = custom_ink ? custom_ink.Get() : tab_text;
            }
            if (tab_text) {
                const D2D1_RECT_F text_rect =
                    D2D1::RectF(tab_x + 4, tab_top, tab_x + tab_w - 4,
                                tab_top + kTabHeight);
                if (colored) {
                    auto shadow = solid(Color(0, 0, 0, 155));
                    if (shadow) {
                        target->DrawText(
                            tabs_[i].title.c_str(),
                            static_cast<UINT32>(tabs_[i].title.size()),
                            renderer_->tab_format.Get(),
                            D2D1::RectF(text_rect.left + 1, text_rect.top + 1,
                                        text_rect.right + 1, text_rect.bottom + 1),
                            shadow.Get());
                    }
                }
                target->DrawText(
                    tabs_[i].title.c_str(), static_cast<UINT32>(tabs_[i].title.size()),
                    renderer_->tab_format.Get(), text_rect, tab_text);
            }
        }
        tab_x += tab_w + kTabGap;
    }

    if (dragging_tab_ && tab_drag_target_ >= 0 &&
        tab_drag_target_ < static_cast<int>(tab_hits_.size())) {
        const RECT& target_rect = tab_hits_[tab_drag_target_];
        auto guide = solid(Color(110, 190, 255, 220));
        if (guide && target_rect.right > target_rect.left) {
            target->DrawLine(D2D1::Point2F(static_cast<float>(target_rect.left),
                                           static_cast<float>(target_rect.top) - 3),
                             D2D1::Point2F(static_cast<float>(target_rect.left),
                                           static_cast<float>(target_rect.bottom) + 3),
                             guide.Get(), 2.0f);
        }
    }

    const RECT hide_button = HideButtonRect();
    const RECT roll_button = RollButtonRect();
    const auto draw_header_button = [&](const RECT& rect, bool hovered) {
        const D2D1_RECT_F button = D2D1::RectF(
            static_cast<float>(rect.left), static_cast<float>(rect.top),
            static_cast<float>(rect.right), static_cast<float>(rect.bottom));
        if (hovered) {
            auto fill = solid(Color(255, 255, 255, 20));
            if (fill) target->FillRoundedRectangle(rounded(button, 4), fill.Get());
        }
        auto ink = solid(Color(243, 243, 243, 225));
        if (!ink) return;
        const float mid_x = (button.left + button.right) / 2.0f;
        const float mid_y = (button.top + button.bottom) / 2.0f;
        if (rect.top == hide_button.top) {
            target->DrawLine(D2D1::Point2F(mid_x - 4.0f, mid_y),
                             D2D1::Point2F(mid_x + 4.0f, mid_y), ink.Get(), 1.5f);
            return;
        }
        const float direction = rolled_up_ ? 1.0f : -1.0f;
        target->DrawLine(D2D1::Point2F(mid_x - 4.0f, mid_y - direction * 2.0f),
                         D2D1::Point2F(mid_x, mid_y + direction * 2.0f), ink.Get(),
                         1.5f);
        target->DrawLine(D2D1::Point2F(mid_x, mid_y + direction * 2.0f),
                         D2D1::Point2F(mid_x + 4.0f, mid_y - direction * 2.0f),
                         ink.Get(), 1.5f);
    };
    draw_header_button(hide_button, hovered_header_ == HeaderButton::Hide);
    draw_header_button(roll_button, hovered_header_ == HeaderButton::RollUp);

    if (rolled_up_) {
        for (Item& item : items) item.hit = RECT{};
        PresentTarget();
        return;
    }

    for (Item& item : items) item.hit = RECT{};

    columns_ = Columns();
    rows_ = Rows();
    const int count = static_cast<int>(order.size());
    const int total_rows = (count + columns_ - 1) / columns_;
    const int max_start = std::max(0, total_rows - rows_);
    start_row = std::clamp(start_row, 0, max_start);
    const int start = start_row * columns_;
    const int shown = std::min(columns_ * rows_, count - start);

    if (count == 0) {
        const std::wstring empty = ActiveTab().filter.empty()
                                       ? L"Drop files or folders here"
                                       : L"No matching items";
        if (muted_brush && renderer_->empty_format) {
            target->DrawText(empty.c_str(), static_cast<UINT32>(empty.size()),
                             renderer_->empty_format.Get(),
                             D2D1::RectF(canvas.left + 12, canvas.top, canvas.right - 12,
                                         canvas.bottom),
                             muted_brush.Get());
        }
    } else {
        const float grid_top = canvas.top + 7;
        const float grid_left = canvas.left + 8;
        const bool scrollable = total_rows > rows_;
        const float content_right =
            canvas.right - 8 - (scrollable ? kScrollbarSpace : 0);

        const auto draw_item_icon = [&](Item& item, float x, float y, float size) {
            if (item.icon_available && item.icon.width == 0 && !item.icon_requested) {
                item.icon_requested = true;
                RequestIcon(item.path);
            }
            if (item.icon.width <= 0 || item.icon.pixels.empty()) return;
            if (!item.d2d_icon || item.icon_generation != renderer_->generation) {
                if (item.d2d_icon) {
                    item.d2d_icon->Release();
                    item.d2d_icon = nullptr;
                }
                const D2D1_BITMAP_PROPERTIES properties = D2D1::BitmapProperties(
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                      D2D1_ALPHA_MODE_PREMULTIPLIED));
                ID2D1Bitmap* bitmap = nullptr;
                if (SUCCEEDED(target->CreateBitmap(
                        D2D1::SizeU(static_cast<UINT32>(item.icon.width),
                                    static_cast<UINT32>(item.icon.height)),
                        item.icon.pixels.data(),
                        static_cast<UINT32>(item.icon.width * 4), &properties, &bitmap))) {
                    item.d2d_icon = bitmap;
                    item.icon_generation = renderer_->generation;
                }
            }
            if (item.d2d_icon) {
                target->DrawBitmap(item.d2d_icon,
                                   D2D1::RectF(x, y, x + size, y + size), 1.0f,
                                   D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            }
        };

        const auto draw_highlight = [&](bool selected, bool hovered,
                                        const D2D1_RECT_F& rect) {
            if (!selected && !hovered) return;
            auto highlight = solid(Color(255, 255, 255,
                                         static_cast<BYTE>(selected ? 40 : 18)));
            if (highlight) {
                target->FillRoundedRectangle(rounded(rect, 10), highlight.Get());
            }
        };

        if (ActiveTab().view_mode == ViewMode::Icons) {
            const ViewMetrics metrics = IconMetricsFor(ActiveTab().icon_scale);
            const float cell_width =
                (canvas.right - canvas.left - 16 - (scrollable ? kScrollbarSpace : 0)) /
                columns_;
            for (int i = 0; i < shown; ++i) {
                if (start + i >= static_cast<int>(order.size())) break;
                const int item_index = order[start + i];
                Item& item = items[item_index];
                const int column = i % columns_;
                const int row = i / columns_;
                const float cell_x = grid_left + column * cell_width;
                const float cell_y = grid_top + row * metrics.cell_height;
                const RECT cell = {static_cast<LONG>(cell_x) + 3,
                                   static_cast<LONG>(cell_y),
                                   static_cast<LONG>(cell_x + cell_width) - 3,
                                   static_cast<LONG>(cell_y) + metrics.content_height};
                item.hit = cell;
                const bool selected = IsSelectedPath(item.path);
                if (selected || item_index == hovered_) {
                    draw_highlight(selected, item_index == hovered_,
                                   D2D1::RectF(cell_x, cell_y, cell_x + cell_width,
                                               cell_y + metrics.content_height));
                }

                const float icon_x = cell_x + (cell_width - metrics.icon) / 2;
                draw_item_icon(item, icon_x, cell_y + 4,
                               static_cast<float>(metrics.icon));

                const float layout_width = std::max(0.0f, cell_width - 4.0f);
                if (!item.text_layout || item.text_layout_width != layout_width ||
                    item.text_layout_generation != renderer_->generation) {
                    item.text_layout.Reset();
                    item.text_layout_width = layout_width;
                    item.text_layout_generation = renderer_->generation;
                    if (renderer_->item_format) {
                        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
                        if (SUCCEEDED(SharedFactories().dwrite->CreateTextLayout(
                                item.name.c_str(), static_cast<UINT32>(item.name.size()),
                                renderer_->item_format.Get(), layout_width, 30.0f,
                                layout.GetAddressOf()))) {
                            item.text_layout = std::move(layout);
                        }
                    }
                }
                if (text_brush && item.text_layout) {
                    target->DrawTextLayout(
                        D2D1::Point2F(cell_x + 2, cell_y + metrics.text_top),
                        item.text_layout.Get(), text_brush.Get());
                }
            }
        } else if (ActiveTab().view_mode == ViewMode::List) {
            for (int i = 0; i < shown; ++i) {
                if (start + i >= static_cast<int>(order.size())) break;
                const int item_index = order[start + i];
                Item& item = items[item_index];
                const float row_top = grid_top + i * kRowH;
                item.hit = RECT{static_cast<LONG>(grid_left), static_cast<LONG>(row_top),
                                static_cast<LONG>(content_right),
                                static_cast<LONG>(row_top + kRowH)};
                const bool selected = IsSelectedPath(item.path);
                if (selected || item_index == hovered_) {
                    draw_highlight(selected, item_index == hovered_,
                                   D2D1::RectF(grid_left, row_top, content_right,
                                               row_top + kRowH));
                }
                draw_item_icon(item, grid_left + 3, row_top + (kRowH - kSmallRowIcon) / 2.0f,
                               kSmallRowIcon);
                if (text_brush && renderer_->list_format) {
                    target->DrawText(
                        item.name.c_str(), static_cast<UINT32>(item.name.size()),
                        renderer_->list_format.Get(),
                        D2D1::RectF(grid_left + 30, row_top, content_right - 2,
                                    row_top + kRowH),
                        text_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }
        } else {
            const float header_top = canvas.top + 2;
            const float header_bottom = canvas.top + kDetailsHeaderH;
            const float size_right = content_right - 2;
            const float size_left = size_right - 70;
            const float date_right = size_left - 10;
            const float date_left = date_right - 106;
            const float name_left = canvas.left + 36;
            const float name_right = date_left - 8;

            if (muted_brush && renderer_->detail_header_format) {
                target->DrawText(L"Name", 4, renderer_->detail_header_format.Get(),
                                 D2D1::RectF(name_left, header_top, name_right,
                                             header_bottom),
                                 muted_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                target->DrawText(L"Date modified", 13, renderer_->detail_header_format.Get(),
                                 D2D1::RectF(date_left, header_top, date_right,
                                             header_bottom),
                                 muted_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                target->DrawText(L"Size", 4, renderer_->detail_header_format.Get(),
                                 D2D1::RectF(size_left, header_top, size_right,
                                             header_bottom),
                                 muted_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
            auto header_line = solid(Color(255, 255, 255, 22));
            if (header_line) {
                target->DrawLine(D2D1::Point2F(canvas.left + 8, header_bottom),
                                 D2D1::Point2F(content_right, header_bottom),
                                 header_line.Get(), 1.0f);
            }

            const float rows_top = canvas.top + kDetailsHeaderH + 3;
            for (int i = 0; i < shown; ++i) {
                if (start + i >= static_cast<int>(order.size())) break;
                const int item_index = order[start + i];
                Item& item = items[item_index];
                const float row_top = rows_top + i * kRowH;
                item.hit = RECT{static_cast<LONG>(canvas.left + 4), static_cast<LONG>(row_top),
                                static_cast<LONG>(content_right),
                                static_cast<LONG>(row_top + kRowH)};
                const bool selected = IsSelectedPath(item.path);
                if (selected || item_index == hovered_) {
                    draw_highlight(selected, item_index == hovered_,
                                   D2D1::RectF(canvas.left + 4, row_top,
                                               content_right, row_top + kRowH));
                }
                draw_item_icon(item, canvas.left + 10,
                               row_top + (kRowH - kSmallRowIcon) / 2.0f, kSmallRowIcon);
                if (text_brush && renderer_->list_format) {
                    target->DrawText(
                        item.name.c_str(), static_cast<UINT32>(item.name.size()),
                        renderer_->list_format.Get(),
                        D2D1::RectF(name_left, row_top, name_right, row_top + kRowH),
                        text_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
                if (text_brush && renderer_->detail_column_format) {
                    const std::wstring modified = FormatFileTime(item.modified);
                    target->DrawText(
                        modified.c_str(), static_cast<UINT32>(modified.size()),
                        renderer_->detail_column_format.Get(),
                        D2D1::RectF(date_left, row_top, date_right, row_top + kRowH),
                        text_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
                if (text_brush && renderer_->detail_right_format) {
                    const std::wstring size_text = FormatByteSize(item.size);
                    target->DrawText(
                        size_text.c_str(), static_cast<UINT32>(size_text.size()),
                        renderer_->detail_right_format.Get(),
                        D2D1::RectF(size_left, row_top, size_right, row_top + kRowH),
                        text_brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }
        }
    }

    scrollbar_track_ = RECT{};
    scrollbar_thumb_ = RECT{};
    if (total_rows > rows_) {
        const int track_x = static_cast<int>(canvas.right) - 10;
        const int track_top = static_cast<int>(canvas.top) + 8;
        const int track_height = static_cast<int>(canvas.bottom - canvas.top) - 16;
        const int thumb_height =
            std::max(kScrollbarMinThumb, track_height * rows_ / total_rows);
        const int travel = track_height - thumb_height;
        const int thumb_top =
            track_top + (max_start > 0 ? travel * start_row / max_start : 0);

        scrollbar_track_ =
            RECT{track_x - 5, track_top, track_x + 5, track_top + track_height};
        scrollbar_thumb_ =
            RECT{track_x - 5, thumb_top, track_x + 5, thumb_top + thumb_height};

        auto track_brush = solid(Color(255, 255, 255, 18));
        if (track_brush) {
            target->FillRoundedRectangle(
                rounded(D2D1::RectF(static_cast<float>(track_x) - 2,
                                    static_cast<float>(track_top),
                                    static_cast<float>(track_x) + 2,
                                    static_cast<float>(track_top + track_height)),
                        2),
                track_brush.Get());
        }
        auto thumb_brush = solid(Color(255, 255, 255, 120));
        if (thumb_brush) {
            target->FillRoundedRectangle(
                rounded(D2D1::RectF(static_cast<float>(track_x) - 2,
                                    static_cast<float>(thumb_top),
                                    static_cast<float>(track_x) + 2,
                                    static_cast<float>(thumb_top + thumb_height)),
                        2),
                thumb_brush.Get());
        }
    }

    if (show_status_bar_) {
    auto status_brush = solid(Color(0, 0, 0, 64));
    if (status_brush) {
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> status_geometry;
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
        if (SUCCEEDED(SharedFactories().d2d->CreatePathGeometry(&status_geometry)) &&
            SUCCEEDED(status_geometry->Open(&sink))) {
            const float left = card.left;
            const float right = card.right;
            const float top = card.bottom - kStatusH;
            const float bottom = card.bottom;
            const float radius = kRadius;
            sink->BeginFigure(D2D1::Point2F(left, top), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(D2D1::Point2F(right, top));
            sink->AddLine(D2D1::Point2F(right, bottom - radius));
            sink->AddArc(D2D1::ArcSegment(
                D2D1::Point2F(right - radius, bottom), D2D1::SizeF(radius, radius), 0.0f,
                D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            sink->AddLine(D2D1::Point2F(left + radius, bottom));
            sink->AddArc(D2D1::ArcSegment(
                D2D1::Point2F(left, bottom - radius), D2D1::SizeF(radius, radius), 0.0f,
                D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            sink->Close();
            target->FillGeometry(status_geometry.Get(), status_brush.Get());
        }
    }
    auto status_edge = solid(Color(255, 255, 255, 26));
    if (status_edge) {
        target->DrawLine(D2D1::Point2F(card.left + 1, card.bottom - kStatusH),
                         D2D1::Point2F(card.right - 1, card.bottom - kStatusH),
                         status_edge.Get(), 1.0f);
    }

    if (muted_brush && renderer_->status_left_format && !status_free_space_.empty()) {
        target->DrawText(
            status_free_space_.c_str(), static_cast<UINT32>(status_free_space_.size()),
            renderer_->status_left_format.Get(),
            D2D1::RectF(card.left + 18, card.bottom - kStatusH,
                        card.left + 184, card.bottom),
            muted_brush.Get());
    }

    if (muted_brush && renderer_->status_right_format) {
        int file_count = 0;
        int folder_count = 0;
        for (int index : ActiveTab().order) {
            if (index < 0 || index >= static_cast<int>(items.size())) continue;
            if (items[index].is_folder) {
                ++folder_count;
            } else {
                ++file_count;
            }
        }
        const auto count_label = [](int value, const wchar_t* singular,
                                    const wchar_t* plural) {
            return std::to_wstring(value) + L" " + (value == 1 ? singular : plural);
        };
        std::wstring right_string;
        if (count > columns_ * rows_) {
            right_string = std::to_wstring(start + 1) + L"-" +
                           std::to_wstring(start + shown) + L" of " +
                           std::to_wstring(count) + L" · ";
        }
        right_string += count_label(file_count, L"file", L"files") + L" · " +
                        count_label(folder_count, L"folder", L"folders");
        if (!selected_paths_.empty()) {
            int selected_count = 0;
            int selected_files = 0;
            int selected_folders = 0;
            unsigned long long selected_size = 0;
            for (const Item& item : items) {
                if (!IsSelectedPath(item.path)) continue;
                ++selected_count;
                if (item.is_folder) {
                    ++selected_folders;
                } else {
                    ++selected_files;
                }
                selected_size += item.size;
            }
            if (selected_count > 0) {
                right_string += L" · " + std::to_wstring(selected_count) + L" selected";
                right_string += L" · " + count_label(selected_files, L"file", L"files");
                right_string += L" · " +
                                count_label(selected_folders, L"folder", L"folders");
                if (selected_size > 0) right_string += L" · " + FormatByteSize(selected_size);
            }
        } else if (ActiveTab().total_size > 0) {
            right_string += L" · " + FormatByteSize(ActiveTab().total_size);
        }
        bool size_pending = false;
        for (const Item& item : items) {
            if (item.is_folder && (item.size_pending || !item.size_loaded)) {
                size_pending = true;
                break;
            }
        }
        if (size_pending) right_string += L" · …";
        if (!ActiveTab().filter.empty()) {
            right_string += L" · Filter: ";
            right_string += ActiveTab().filter;
        }
        if (locked_) right_string += L" · Locked";
        target->DrawText(
            right_string.c_str(), static_cast<UINT32>(right_string.size()),
            renderer_->status_right_format.Get(),
            D2D1::RectF(card.left + 188, card.bottom - kStatusH, card.right - 18,
                        card.bottom),
            muted_brush.Get());
    }

    }

    PresentTarget();
}

bool GroupWindow::PresentTarget() {
    if (!renderer_ || !renderer_->target || !hwnd_) return false;
    ID2D1RenderTarget* target = renderer_->target.Get();
    const HRESULT draw_result = target->EndDraw();
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    if (draw_result == D2DERR_RECREATE_TARGET) {
        ReleaseTarget();
        return false;
    }
    if (FAILED(draw_result)) return false;

    RECT window_rect{};
    GetWindowRect(hwnd_, &window_rect);
    HDC screen = GetDC(nullptr);
    POINT destination_point{window_rect.left, window_rect.top};
    SIZE size{static_cast<LONG>(renderer_->width), static_cast<LONG>(renderer_->height)};
    POINT source{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd_, screen, &destination_point, &size, renderer_->dib_dc, &source, 0,
                        &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
    return true;
}

void GroupWindow::ShowItemShellMenu(int index, POINT screen) {
    if (index < 0 || index >= static_cast<int>(Items().size())) return;
    const std::wstring& path = Items()[index].path;
    if (path.empty() || GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        ShowMenu(screen);
        return;
    }

    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &pidl, 0, nullptr))) {
        ShowMenu(screen);
        return;
    }

    Microsoft::WRL::ComPtr<IShellFolder> parent;
    PCUITEMID_CHILD child = nullptr;
    if (FAILED(SHBindToParent(pidl, IID_PPV_ARGS(parent.GetAddressOf()), &child)) ||
        !child) {
        CoTaskMemFree(pidl);
        ShowMenu(screen);
        return;
    }

    Microsoft::WRL::ComPtr<IContextMenu> context;
    if (FAILED(parent->GetUIObjectOf(hwnd_, 1, &child, IID_IContextMenu, nullptr,
                                     reinterpret_cast<void**>(context.GetAddressOf())))) {
        CoTaskMemFree(pidl);
        ShowMenu(screen);
        return;
    }

    Microsoft::WRL::ComPtr<IContextMenu2> context2;
    context.As(&context2);
    HMENU menu = CreatePopupMenu();
    if (!menu) {
        CoTaskMemFree(pidl);
        return;
    }

    const HRESULT queried =
        context->QueryContextMenu(menu, 0, 1, 0x7FFF, CMF_NORMAL | CMF_EXPLORE);
    if (FAILED(queried)) {
        DestroyMenu(menu);
        CoTaskMemFree(pidl);
        ShowMenu(screen);
        return;
    }

    shell_menu2_ = context2;
    SetForegroundWindow(hwnd_);
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x,
                                        screen.y, 0, hwnd_, nullptr);
    shell_menu2_.Reset();
    if (command > 0) {
        CMINVOKECOMMANDINFOEX info{};
        info.cbSize = sizeof(info);
        info.fMask = CMIC_MASK_UNICODE;
        info.hwnd = hwnd_;
        info.lpVerb = MAKEINTRESOURCEA(command - 1);
        info.lpVerbW = MAKEINTRESOURCEW(command - 1);
        info.nShow = SW_SHOWNORMAL;
        context->InvokeCommand(reinterpret_cast<LPCMINVOKECOMMANDINFO>(&info));
    }
    DestroyMenu(menu);
    CoTaskMemFree(pidl);
}

void GroupWindow::ShowMenu(POINT screen) {
    HMENU menu = CreatePopupMenu();
    HMENU sorts = CreatePopupMenu();
    AppendMenuW(sorts, MF_STRING, kMenuSortName, L"Name");
    AppendMenuW(sorts, MF_STRING, kMenuSortModified, L"Date modified");
    AppendMenuW(sorts, MF_STRING, kMenuSortCreated, L"Date created");
    AppendMenuW(sorts, MF_STRING, kMenuSortAccessed, L"Date accessed");
    AppendMenuW(sorts, MF_STRING, kMenuSortType, L"Type");
    AppendMenuW(sorts, MF_STRING, kMenuSortSize, L"Size");
    AppendMenuW(sorts, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(sorts, MF_STRING, kMenuSortAscending, L"Ascending");
    AppendMenuW(sorts, MF_STRING, kMenuSortDescending, L"Descending");
    const UINT sort_commands[] = {kMenuSortName, kMenuSortModified, kMenuSortCreated,
                                  kMenuSortAccessed, kMenuSortType, kMenuSortSize};
    const int sort_index = static_cast<int>(ActiveTab().sort_field);
    if (sort_index >= 0 && sort_index < 6) {
        CheckMenuRadioItem(sorts, sort_commands[sort_index], sort_commands[sort_index],
                           sort_commands[sort_index], MF_BYCOMMAND);
    }
    CheckMenuRadioItem(sorts, kMenuSortAscending, kMenuSortDescending,
                       ActiveTab().sort_descending ? kMenuSortDescending : kMenuSortAscending,
                       MF_BYCOMMAND);
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sorts), L"Sort by");

    HMENU views = CreatePopupMenu();
    AppendMenuW(views, MF_STRING, kMenuViewLarge, L"Large icons");
    AppendMenuW(views, MF_STRING, kMenuViewMedium, L"Medium icons");
    AppendMenuW(views, MF_STRING, kMenuViewSmall, L"Small icons");
    AppendMenuW(views, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(views, MF_STRING, kMenuViewList, L"List");
    AppendMenuW(views, MF_STRING, kMenuViewDetails, L"Details");
    UINT view_command = kMenuViewMedium;
    if (ActiveTab().view_mode == ViewMode::List) {
        view_command = kMenuViewList;
    } else if (ActiveTab().view_mode == ViewMode::Details) {
        view_command = kMenuViewDetails;
    } else {
        view_command = ActiveTab().icon_scale == 0
                           ? kMenuViewSmall
                           : (ActiveTab().icon_scale == 2 ? kMenuViewLarge
                                                          : kMenuViewMedium);
    }
    CheckMenuRadioItem(views, kMenuViewLarge, kMenuViewDetails, view_command,
                       MF_BYCOMMAND);
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(views), L"View");

    AppendMenuW(menu, MF_STRING, kMenuFilter, L"Filter...");
    AppendMenuW(menu, MF_STRING | (ActiveTab().filter.empty() ? MF_GRAYED : 0),
                kMenuClearFilter, L"Clear filter");
    const UINT journal_flags =
        MF_STRING | ((!move_journal_.empty() && pending_operations_ == 0) ? MF_ENABLED
                                                                          : MF_GRAYED);
    AppendMenuW(menu, journal_flags, kMenuUndo, L"Undo last move");
    AppendMenuW(menu, journal_flags, kMenuRevealLast, L"Show last move destination");
    AppendMenuW(menu, MF_STRING, kMenuShowTabFolder, L"Show current tab folder");
    AppendMenuW(menu, MF_STRING, kMenuImportFolder, L"Import folder as tab...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    HMENU fonts = CreatePopupMenu();
    for (int i = 0; i < 4; ++i) {
        AppendMenuW(fonts, MF_STRING, kMenuFontFirst + i, kFontLabels[i]);
        if (std::fabs(user_scale_ - kFontScales[i]) < 0.01f) {
            CheckMenuRadioItem(fonts, kMenuFontFirst + i, kMenuFontFirst + i,
                               kMenuFontFirst + i, MF_BYCOMMAND);
        }
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(fonts), L"Font size");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuNewTab, L"New tab");
    AppendMenuW(menu, MF_STRING, kMenuNewGroup, L"New group");
    AppendMenuW(menu, MF_STRING | (app_.status_bar_visible() ? MF_CHECKED : 0), kMenuStatusBar,
                L"Show status bar");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (locked_ ? MF_CHECKED : 0), kMenuLockGroup,
                L"Lock group position and size");
    AppendMenuW(menu, MF_STRING, kMenuRollUp,
                rolled_up_ ? L"Expand group" : L"Roll up group");
    AppendMenuW(menu, MF_STRING, kMenuCloseGroup, L"Hide group");
    AppendMenuW(menu, MF_STRING, kMenuRemoveGroup, L"Remove group...");
    app_.AppendGroupsMenu(menu, hwnd_);

    SetForegroundWindow(hwnd_);
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y,
                                        0, hwnd_, nullptr);
    DestroyMenu(menu);

    if (app_.HandleGroupsMenuCommand(command)) return;

    switch (command) {
    case kMenuSortName:
        SortTab(SortField::Name);
        break;
    case kMenuSortModified:
        SortTab(SortField::Modified);
        break;
    case kMenuSortCreated:
        SortTab(SortField::Created);
        break;
    case kMenuSortAccessed:
        SortTab(SortField::Accessed);
        break;
    case kMenuSortType:
        SortTab(SortField::Type);
        break;
    case kMenuSortSize:
        SortTab(SortField::Size);
        break;
    case kMenuSortAscending:
        SetSortDirection(false);
        break;
    case kMenuSortDescending:
        SetSortDirection(true);
        break;
    case kMenuViewSmall:
        SetTabView(ViewMode::Icons, 0);
        break;
    case kMenuViewMedium:
        SetTabView(ViewMode::Icons, 1);
        break;
    case kMenuViewLarge:
        SetTabView(ViewMode::Icons, 2);
        break;
    case kMenuViewList:
        SetTabView(ViewMode::List, ActiveTab().icon_scale);
        break;
    case kMenuViewDetails:
        SetTabView(ViewMode::Details, ActiveTab().icon_scale);
        break;
    case kMenuFilter:
        FilterTab();
        break;
    case kMenuClearFilter:
        ClearFilter();
        break;
    case kMenuUndo:
        UndoLastMove();
        break;
    case kMenuRevealLast:
        RevealLastMove();
        break;
    case kMenuNewTab:
        AddTab();
        break;
    case kMenuNewGroup:
        app_.NewGroup();
        break;
    case kMenuStatusBar:
        app_.SetStatusBarVisible(!app_.status_bar_visible());
        break;
    case kMenuLockGroup:
        ToggleLocked();
        break;
    case kMenuRollUp:
        ToggleRolledUp();
        break;
    case kMenuShowTabFolder:
        ShowTabFolder(active_tab_);
        break;
    case kMenuImportFolder:
        ImportFolder();
        break;
    case kMenuRemoveGroup:
        RemoveGroup();
        break;
    case kMenuCloseGroup:
        HideGroup();
        break;
    default:
        if (command >= kMenuFontFirst && command < kMenuFontFirst + 4) {
            app_.SetUserScale(kFontScales[command - kMenuFontFirst]);
        }
        break;
    }
}

void GroupWindow::ShowTabMenu(POINT screen, int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;

    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kTabRename, L"Rename tab...");
    AppendMenuW(menu, MF_STRING, kTabNew, L"New tab");
    AppendMenuW(menu, MF_STRING, kTabShowFolder, L"Show folder in Explorer");
    AppendMenuW(menu, MF_STRING, kTabImportFolder, L"Import folder as tab...");
    AppendMenuW(menu, MF_STRING | (tabs_.size() > 1 ? MF_ENABLED : MF_GRAYED), kTabClose,
                L"Hide tab");
    AppendMenuW(menu, MF_STRING, kTabRemove, L"Remove tab...");

    HMENU views = CreatePopupMenu();
    AppendMenuW(views, MF_STRING, kMenuViewLarge, L"Large icons");
    AppendMenuW(views, MF_STRING, kMenuViewMedium, L"Medium icons");
    AppendMenuW(views, MF_STRING, kMenuViewSmall, L"Small icons");
    AppendMenuW(views, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(views, MF_STRING, kMenuViewList, L"List");
    AppendMenuW(views, MF_STRING, kMenuViewDetails, L"Details");
    const Tab& view_tab = tabs_[index];
    UINT view_command = kMenuViewMedium;
    if (view_tab.view_mode == ViewMode::List) {
        view_command = kMenuViewList;
    } else if (view_tab.view_mode == ViewMode::Details) {
        view_command = kMenuViewDetails;
    } else {
        view_command = view_tab.icon_scale == 0
                           ? kMenuViewSmall
                           : (view_tab.icon_scale == 2 ? kMenuViewLarge
                                                       : kMenuViewMedium);
    }
    CheckMenuRadioItem(views, kMenuViewLarge, kMenuViewDetails, view_command,
                       MF_BYCOMMAND);
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(views), L"View");

    HMENU colors = CreatePopupMenu();
    for (size_t i = 0; i < std::size(kTabColorChoices); ++i) {
        AppendMenuW(colors, MF_OWNERDRAW, kTabColorFirst + static_cast<UINT>(i),
                    reinterpret_cast<LPCWSTR>(&kTabColorChoices[i]));
    }
    AppendMenuW(colors, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(colors, MF_STRING, kTabColorCustom, L"Custom color...");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(colors), L"Tab color");

    SetForegroundWindow(hwnd_);
    tab_color_menu_tab_ = index;
    const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y,
                                        0, hwnd_, nullptr);
    tab_color_menu_tab_ = -1;
    DestroyMenu(menu);

    switch (command) {
    case kMenuViewSmall:
        SetTabView(index, ViewMode::Icons, 0);
        return;
    case kMenuViewMedium:
        SetTabView(index, ViewMode::Icons, 1);
        return;
    case kMenuViewLarge:
        SetTabView(index, ViewMode::Icons, 2);
        return;
    case kMenuViewList:
        SetTabView(index, ViewMode::List, tabs_[index].icon_scale);
        return;
    case kMenuViewDetails:
        SetTabView(index, ViewMode::Details, tabs_[index].icon_scale);
        return;
    default:
        break;
    }

    if (command == kTabColorCustom) {
        ChooseTabColor(index);
        return;
    }
    if (command >= kTabColorFirst &&
        command < kTabColorFirst + static_cast<UINT>(std::size(kTabColorChoices))) {
        SetTabColor(index, kTabColorChoices[command - kTabColorFirst].color);
        return;
    }
    if (command == kTabRename) {
        RenameTab(index);
    } else if (command == kTabNew) {
        AddTab();
    } else if (command == kTabShowFolder) {
        ShowTabFolder(index);
    } else if (command == kTabImportFolder) {
        ImportFolder();
    } else if (command == kTabClose) {
        CloseTab(index);
    } else if (command == kTabRemove) {
        RemoveTab(index);
    }
}

void GroupWindow::AddTab() {
    std::wstring name = L"Tab " + std::to_wstring(tabs_.size() + 1);
    if (!PromptText(hwnd_, L"New tab", name)) return;

    Tab tab;
    tab.title = name;
    tab.folder = CreateTabFolder();
    tabs_.push_back(std::move(tab));
    active_tab_ = static_cast<int>(tabs_.size()) - 1;
    tab_scroll_to_active_ = true;
    ClearSelection();
    hovered_ = -1;
    hovered_tab_ = -1;
    StartWatchers();
    SyncTabsFromDisk();
    app_.Save();
    Render();
}

void GroupWindow::RenameTab(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
    std::wstring name = tabs_[index].title;
    if (!PromptText(hwnd_, L"Rename tab", name)) return;
    tabs_[index].title = name;
    app_.Save();
    Render();
}

void GroupWindow::CloseTab(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
    if (tabs_.size() <= 1) {
        MessageBoxW(hwnd_, L"A group must keep at least one tab.", L"Desktop Secretary",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }

    if (pending_operations_ > 0) {
        MessageBoxW(hwnd_,
                    L"A file operation is still running. Wait for it to finish before "
                    L"hiding a tab.",
                    L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
        return;
    }

    TabState archived;
    archived.title = tabs_[index].title;
    archived.folder = tabs_[index].folder;
    archived.imported = tabs_[index].imported;
    archived.color = tabs_[index].color;
    archived.sort_field = static_cast<int>(tabs_[index].sort_field);
    archived.sort_descending = tabs_[index].sort_descending;
    archived.view_mode = static_cast<int>(tabs_[index].view_mode);
    archived.icon_scale = tabs_[index].icon_scale;
    archived.paths.reserve(tabs_[index].items.size());
    for (const Item& item : tabs_[index].items) archived.paths.push_back(item.path);
    closed_tabs_.push_back(std::move(archived));

    const bool was_active = index == active_tab_;
    for (Item& item : tabs_[index].items) {
        if (item.d2d_icon) {
            item.d2d_icon->Release();
            item.d2d_icon = nullptr;
        }
    }
    tabs_.erase(tabs_.begin() + index);
    if (was_active) {
        active_tab_ = std::min(index, static_cast<int>(tabs_.size()) - 1);
    } else if (active_tab_ > index) {
        --active_tab_;
    }
    tab_scroll_to_active_ = true;
    ClearSelection();
    hovered_ = -1;
    hovered_tab_ = -1;
    StartWatchers();
    SyncTabsFromDisk();
    app_.Save();
    Render();
}

void GroupWindow::RemoveTab(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size())) return;
    if (tabs_.size() <= 1) {
        MessageBoxW(hwnd_,
                    L"A group must keep at least one tab. Use Remove group to move its "
                    L"contents to the Desktop and remove the whole group.",
                    L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (pending_operations_ > 0) {
        MessageBoxW(hwnd_,
                    L"A file operation is still running. Wait for it to finish before "
                    L"removing a tab.",
                    L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
        return;
    }

    const std::wstring folder = tabs_[index].folder;
    if (MessageBoxW(hwnd_,
                    L"Move all files and folders in this tab to the Desktop and remove the "
                    L"tab?\n\nFiles are moved, not deleted.",
                    L"Remove tab", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
        return;
    }

    const std::wstring desktop = DesktopFolder();
    if (desktop.empty()) {
        MessageBoxW(hwnd_, L"The Desktop folder is not available.", L"Desktop Secretary",
                    MB_OK | MB_ICONWARNING);
        return;
    }

    const HWND target = hwnd_;
    ++pending_operations_;
    if (!app_.PostFileTask([target, folder, desktop] {
            RemoveResult result;
            result.tab_folder = folder;
            MoveFolderContents(folder, desktop, result.failed);
            auto* payload = new RemoveResult(std::move(result));
            if (!PostMessageW(target, kRemoveCompleteMessage, 0,
                              reinterpret_cast<LPARAM>(payload))) {
                delete payload;
            }
        })) {
        --pending_operations_;
        MessageBoxW(hwnd_, L"Could not start removing the tab.", L"Desktop Secretary",
                    MB_OK | MB_ICONWARNING);
    }
}

void GroupWindow::RemoveGroup() {
    if (pending_operations_ > 0) {
        MessageBoxW(hwnd_,
                    L"A file operation is still running. Wait for it to finish before "
                    L"removing the group.",
                    L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (MessageBoxW(hwnd_,
                    L"Move all files and folders from this group and all its tabs to the "
                    L"Desktop, then remove the group?\n\nFiles are moved, not deleted. "
                    L"Hidden tabs are included.",
                    L"Remove group", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
        return;
    }

    const std::wstring desktop = DesktopFolder();
    if (desktop.empty()) {
        MessageBoxW(hwnd_, L"The Desktop folder is not available.", L"Desktop Secretary",
                    MB_OK | MB_ICONWARNING);
        return;
    }

    std::vector<std::wstring> folders;
    const auto add_folder = [&folders](const std::wstring& folder) {
        if (folder.empty()) return;
        for (const std::wstring& known : folders) {
            if (SamePath(known, folder)) return;
        }
        folders.push_back(folder);
    };
    for (const Tab& tab : tabs_) add_folder(tab.folder);
    for (const TabState& tab : closed_tabs_) add_folder(tab.folder);

    const HWND target = hwnd_;
    ++pending_operations_;
    if (!app_.PostFileTask([target, folders, desktop] {
            RemoveResult result;
            result.group = true;
            for (const std::wstring& folder : folders) {
                MoveFolderContents(folder, desktop, result.failed);
            }
            auto* payload = new RemoveResult(std::move(result));
            if (!PostMessageW(target, kRemoveCompleteMessage, 0,
                              reinterpret_cast<LPARAM>(payload))) {
                delete payload;
            }
        })) {
        --pending_operations_;
        MessageBoxW(hwnd_, L"Could not start removing the group.", L"Desktop Secretary",
                    MB_OK | MB_ICONWARNING);
    }
}

void GroupWindow::ReopenClosedTab(int index) {
    if (index < 0 || index >= static_cast<int>(closed_tabs_.size())) return;

    TabState saved = std::move(closed_tabs_[index]);
    Tab tab;
    tab.title = saved.title.empty() ? L"Tab" : saved.title;
    tab.folder = saved.folder;
    tab.imported = saved.imported;
    tab.color = saved.color;
    tab.sort_field = static_cast<SortField>(std::clamp(saved.sort_field, 0, 5));
    tab.sort_descending = saved.sort_descending;
    tab.view_mode = static_cast<ViewMode>(std::clamp(saved.view_mode, 0, 2));
    tab.icon_scale = std::clamp(saved.icon_scale, 0, 2);
    if (!tab.folder.empty() && !IsPathInsideFolder(tab.folder, GroupsRoot())) {
        if (!tab.imported || !IsDirectory(tab.folder)) {
            tab.folder = CreateTabFolder();
            tab.imported = false;
            needs_save_ = true;
        }
    }
    if (tab.folder.empty()) {
        tab.folder = CreateTabFolder();
        tab.imported = false;
        needs_save_ = true;
    } else if (!IsDirectory(tab.folder)) {
        if (tab.imported) {
            tab.folder = CreateTabFolder();
            tab.imported = false;
            needs_save_ = true;
        } else if (CreateDirectoryW(tab.folder.c_str(), nullptr) != FALSE) {
            needs_save_ = true;
        }
    }

    for (const std::wstring& path : saved.paths) {
        const bool present = GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
        if (!present && CheckPath(path) == PathState::Missing) {
            needs_save_ = true;
            continue;
        }
        if (IsLooseDesktopPath(path)) {
            needs_save_ = true;
            continue;
        }
        bool duplicate = false;
        for (const Item& item : tab.items) {
            if (SamePath(item.path, path)) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;
        Item item;
        item.path = path;
        item.name = FileNameOf(path);
        item.icon_available = present;
        tab.items.push_back(std::move(item));
    }

    RebuildOrder(tab);
    tabs_.push_back(std::move(tab));
    closed_tabs_.erase(closed_tabs_.begin() + static_cast<ptrdiff_t>(index));
    active_tab_ = static_cast<int>(tabs_.size()) - 1;
    tab_scroll_to_active_ = true;
    ClearSelection();
    hovered_ = -1;
    hovered_tab_ = -1;
    StartWatchers();
    SyncTabsFromDisk();
    app_.Save();
    Render();
}

void GroupWindow::SwitchTab(int index) {
    if (index < 0 || index >= static_cast<int>(tabs_.size()) || index == active_tab_) return;
    active_tab_ = index;
    tab_scroll_to_active_ = true;
    ClearSelection();
    hovered_ = -1;
    hovered_tab_ = index;
    app_.Save();
    Render();
    RequestFolderSizes();
}

RECT GroupWindow::HideButtonRect() const {
    const int right = kShadow + card_w_ - kHeaderButtonRight;
    const int top = kShadow + kHeaderButtonTop;
    return RECT{right - kHeaderButtonW, top, right, top + kHeaderButtonH};
}

RECT GroupWindow::RollButtonRect() const {
    RECT rect = HideButtonRect();
    OffsetRect(&rect, 0, kHeaderButtonH + kHeaderButtonGap);
    return rect;
}

GroupWindow::HeaderButton GroupWindow::HitHeaderButton(int x, int y) const {
    if (Contains(HideButtonRect(), x, y)) return HeaderButton::Hide;
    if (Contains(RollButtonRect(), x, y)) return HeaderButton::RollUp;
    return HeaderButton::None;
}

void GroupWindow::HideGroup() {
    if (pending_operations_ > 0) {
        MessageBoxW(hwnd_,
                    L"A file operation is still running. Wait for it to finish before "
                    L"hiding this group.",
                    L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
        return;
    }
    DestroyWindow(hwnd_);
}

int GroupWindow::HitTab(int x, int y) const {
    for (int i = 0; i < static_cast<int>(tab_hits_.size()); ++i) {
        if (Contains(tab_hits_[i], x, y)) return i;
    }
    return -1;
}

GroupWindow::ResizeEdge GroupWindow::HitResizeEdge(int x, int y) const {
    const int left = kShadow;
    const int top = kShadow;
    const int right = kShadow + card_w_;
    const int bottom = kShadow + card_h_;
    if (x < left || x > right || y < top || y > bottom) return ResizeEdge::None;

    constexpr int margin = 6;
    const bool on_left = x <= left + margin;
    const bool on_right = x >= right - margin;
    const bool on_top = y <= top + margin;
    const bool on_bottom = y >= bottom - margin;

    if (on_left && on_top) return ResizeEdge::TopLeft;
    if (on_right && on_top) return ResizeEdge::TopRight;
    if (on_left && on_bottom) return ResizeEdge::BottomLeft;
    if (on_right && on_bottom) return ResizeEdge::BottomRight;
    if (on_left) return ResizeEdge::Left;
    if (on_right) return ResizeEdge::Right;
    if (on_top) return ResizeEdge::Top;
    if (on_bottom) return ResizeEdge::Bottom;
    return ResizeEdge::None;
}

void GroupWindow::UpdateResize(POINT cursor) {
    if (locked_ || rolled_up_) return;
    const float scale = TotalScale();
    const int dx = static_cast<int>(
        std::lround(static_cast<double>(cursor.x - resize_cursor_.x) / scale));
    const int dy = static_cast<int>(
        std::lround(static_cast<double>(cursor.y - resize_cursor_.y) / scale));

    CardResizeInput input;
    input.card_w = resize_card_w_;
    input.card_h = resize_card_h_;
    input.window_left = resize_window_.left;
    input.window_top = resize_window_.top;
    input.window_width = resize_window_.right - resize_window_.left;
    input.window_height = resize_window_.bottom - resize_window_.top;
    input.dx = dx;
    input.dy = dy;
    input.left = resizing_ == ResizeEdge::Left || resizing_ == ResizeEdge::TopLeft ||
                 resizing_ == ResizeEdge::BottomLeft;
    input.right = resizing_ == ResizeEdge::Right || resizing_ == ResizeEdge::TopRight ||
                  resizing_ == ResizeEdge::BottomRight;
    input.top = resizing_ == ResizeEdge::Top || resizing_ == ResizeEdge::TopLeft ||
                resizing_ == ResizeEdge::TopRight;
    input.bottom = resizing_ == ResizeEdge::Bottom ||
                   resizing_ == ResizeEdge::BottomLeft ||
                   resizing_ == ResizeEdge::BottomRight;
    input.min_w = kMinCardW;
    input.min_h = kMinCardH;
    input.max_w = kMaxCardW;
    input.max_h = kMaxCardH;
    input.shadow = kShadow;
    input.scale = static_cast<double>(scale);
    const bool left_edge = input.left;
    const bool right_edge = input.right;
    const bool top_edge = input.top;
    const bool bottom_edge = input.bottom;
    const CardResizeOutput output = ComputeCardResize(input);
    const RECT proposed{output.window_left, output.window_top,
                        output.window_left + output.window_width,
                        output.window_top + output.window_height};
    const RECT adjusted =
        app_.SnapGroupResize(*this, proposed, left_edge, right_edge, top_edge, bottom_edge,
                             S(kMinCardW), S(kMinCardH));

    const int shadow_px = S(kShadow);
    card_w_ = std::clamp(
        static_cast<int>(std::lround(
            static_cast<double>(adjusted.right - adjusted.left - shadow_px * 2) / scale)),
        kMinCardW, kMaxCardW);
    card_h_ = std::clamp(
        static_cast<int>(std::lround(
            static_cast<double>(adjusted.bottom - adjusted.top - shadow_px * 2) / scale)),
        kMinCardH, kMaxCardH);
    expanded_h_ = card_h_;
    tab_scroll_to_active_ = true;
    SetWindowPos(hwnd_, nullptr, adjusted.left, adjusted.top, adjusted.right - adjusted.left,
                 adjusted.bottom - adjusted.top, SWP_NOZORDER | SWP_NOACTIVATE);
    Render();
}

void GroupWindow::ApplyUserScale(float scale) {
    user_scale_ = std::clamp(scale, 0.8f, 1.5f);
    tab_scroll_to_active_ = true;
    Layout();
    Render();
}

LRESULT CALLBACK GroupWindow::Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    GroupWindow* self =
        reinterpret_cast<GroupWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<GroupWindow*>(create->lpCreateParams);
        self->hwnd_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (self) return self->Handle(message, wparam, lparam);
    return DefWindowProcW(window, message, wparam, lparam);
}

LRESULT GroupWindow::Handle(UINT message, WPARAM wparam, LPARAM lparam) {
    if (shell_menu2_ &&
        (message == WM_INITMENUPOPUP || message == WM_DRAWITEM ||
         message == WM_MEASUREITEM)) {
        if (SUCCEEDED(shell_menu2_->HandleMenuMsg(message, wparam,
                                                  reinterpret_cast<LPARAM>(lparam)))) {
            return TRUE;
        }
    }

    switch (message) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_WINDOWPOSCHANGING: {
        if (!peek_mode_ && !group_z_order_enabled_) {
            auto* position = reinterpret_cast<WINDOWPOS*>(lparam);
            if (position) {
                // Keep the widget layer below normal application windows even
                // when the caller passed SWP_NOZORDER (move/resize paths do).
                position->hwndInsertAfter = HWND_BOTTOM;
                position->flags &= ~SWP_NOZORDER;
            }
        }
        break;
    }

    case WM_INITMENUPOPUP:
        RemovePopupMenuBorder();
        return 0;

    case WM_MEASUREITEM: {
        RemovePopupMenuBorder();
        auto* measure = reinterpret_cast<MEASUREITEMSTRUCT*>(lparam);
        if (measure && measure->CtlType == ODT_MENU) {
            measure->itemWidth = static_cast<UINT>(S(155));
            measure->itemHeight = static_cast<UINT>(S(24));
            return TRUE;
        }
        return DefWindowProcW(hwnd_, message, wparam, lparam);
    }

    case WM_DRAWITEM: {
        auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(lparam);
        if (item && item->CtlType == ODT_MENU) {
            DrawTabColorItem(*item);
            return TRUE;
        }
        return DefWindowProcW(hwnd_, message, wparam, lparam);
    }

    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        ScreenToClient(hwnd_, &point);
        const float scale = TotalScale();
        const int x = static_cast<int>(std::lround(static_cast<double>(point.x) / scale));
        const int y = static_cast<int>(std::lround(static_cast<double>(point.y) / scale));
        const RECT card{kShadow, kShadow, kShadow + card_w_, kShadow + card_h_};
        return InRoundRect(card, x, y, kRadius) ? HTCLIENT : HTTRANSPARENT;
    }

    case WM_RBUTTONDOWN:
        app_.RaiseGroup(*this);
        return 0;

    case WM_LBUTTONDOWN: {
        app_.RaiseGroup(*this);
        const float scale = TotalScale();
        const int x = static_cast<int>(std::lround(static_cast<double>(GET_X_LPARAM(lparam)) / scale));
        const int y = static_cast<int>(std::lround(static_cast<double>(GET_Y_LPARAM(lparam)) / scale));
        switch (HitHeaderButton(x, y)) {
        case HeaderButton::Hide:
            HideGroup();
            return 0;
        case HeaderButton::RollUp:
            ToggleRolledUp();
            return 0;
        default:
            break;
        }
        const ResizeEdge edge = HitResizeEdge(x, y);
        if (!locked_ && !rolled_up_ && edge != ResizeEdge::None) {
            resizing_ = edge;
            SetCapture(hwnd_);
            GetCursorPos(&resize_cursor_);
            GetWindowRect(hwnd_, &resize_window_);
            resize_card_w_ = card_w_;
            resize_card_h_ = card_h_;
            return 0;
        }
        if (Contains(tab_scroll_left_hit_, x, y)) {
            ScrollTabs(-1);
            return 0;
        }
        if (Contains(tab_scroll_right_hit_, x, y)) {
            ScrollTabs(1);
            return 0;
        }
        const int tab = HitTab(x, y);
        if (tab >= 0) {
            pressed_tab_ = tab;
            tab_press_point_ = POINT{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            tab_drag_armed_ = true;
            tab_drag_target_ = -1;
            SwitchTab(tab);
            SetCapture(hwnd_);
            return 0;
        }
        if (Contains(scrollbar_thumb_, x, y)) {
            dragging_scroll_ = true;
            scroll_drag_offset_ = y - scrollbar_thumb_.top;
            SetCapture(hwnd_);
            return 0;
        }
        if (Contains(scrollbar_track_, x, y)) {
            ScrollBy(y < scrollbar_thumb_.top ? -rows_ : rows_);
            return 0;
        }
        const int hit = HitItem(x, y);
        if (hit >= 0) {
            const bool was_selected = IsSelectedPath(Items()[hit].path);
            collapse_selection_on_release_ = false;
            if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                ToggleSelection(hit);
            } else if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) {
                SelectRange(hit);
            } else if (was_selected) {
                selected_ = hit;
                collapse_selection_on_release_ = true;
            } else {
                SelectOnly(hit);
            }
            pressed_item_ = hit;
            press_point_ = POINT{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
            item_drag_armed_ = true;
            Render();
        } else {
            if (!locked_) {
                StartGroupDrag();
            } else {
                ClearSelection();
                Render();
            }
        }
        return 0;
    }

    case WM_MBUTTONDOWN: {
        const float scale = TotalScale();
        const int x = static_cast<int>(std::lround(static_cast<double>(GET_X_LPARAM(lparam)) / scale));
        const int y = static_cast<int>(std::lround(static_cast<double>(GET_Y_LPARAM(lparam)) / scale));
        const int tab = HitTab(x, y);
        if (tab >= 0) CloseTab(tab);
        return 0;
    }

    case WM_MOUSEMOVE:
        if (tab_drag_armed_ || dragging_tab_) {
            const bool left_down = (wparam & MK_LBUTTON) != 0 ||
                                   (GetKeyState(VK_LBUTTON) & 0x8000) != 0;
            if (!left_down) {
                tab_drag_armed_ = false;
                dragging_tab_ = false;
                tab_drag_target_ = -1;
                pressed_tab_ = -1;
                if (GetCapture() == hwnd_) ReleaseCapture();
                return 0;
            }
            if (!dragging_tab_) {
                const int dx = GET_X_LPARAM(lparam) - tab_press_point_.x;
                const int dy = GET_Y_LPARAM(lparam) - tab_press_point_.y;
                if (std::abs(dx) <= kTabDragThreshold && std::abs(dy) <= kTabDragThreshold) {
                    return 0;
                }
                if (!locked_ && (GetKeyState(VK_CONTROL) & 0x8000) == 0) {
                    // A normal tab drag moves the group; Ctrl+drag reorders tabs.
                    tab_drag_armed_ = false;
                    tab_drag_target_ = -1;
                    pressed_tab_ = -1;
                    StartGroupDrag();
                } else {
                    dragging_tab_ = true;
                    tab_drag_armed_ = false;
                }
            }
            if (dragging_tab_) {
                UpdateTabDrag(POINT{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)});
            }
            return 0;
        }
        if (item_drag_armed_) {
            const bool left_down = (wparam & MK_LBUTTON) != 0 ||
                                   (GetKeyState(VK_LBUTTON) & 0x8000) != 0;
            if (!left_down) {
                item_drag_armed_ = false;
                collapse_selection_on_release_ = false;
                pressed_item_ = -1;
            } else {
                const int dx = GET_X_LPARAM(lparam) - press_point_.x;
                const int dy = GET_Y_LPARAM(lparam) - press_point_.y;
                if (std::abs(dx) > 4 || std::abs(dy) > 4) {
                    item_drag_armed_ = false;
                    collapse_selection_on_release_ = false;
                    const int index = pressed_item_;
                    pressed_item_ = -1;
                    const std::vector<Item>& items = Items();
                    if (index >= 0 && index < static_cast<int>(items.size())) {
                        std::vector<std::wstring> paths;
                        if (selected_ >= 0 && selected_ < static_cast<int>(items.size()) &&
                            IsSelectedPath(items[selected_].path) &&
                            selected_paths_.size() > 1) {
                            paths = selected_paths_;
                        } else {
                            paths.push_back(items[index].path);
                        }
                        DoFileDragDrop(hwnd_, std::move(paths));
                        app_.NotifyFilesMoved();
                    }
                    return 0;
                }
            }
        }
        if (resizing_ != ResizeEdge::None) {
            POINT cursor{};
            GetCursorPos(&cursor);
            UpdateResize(cursor);
            return 0;
        }
        if (dragging_scroll_) {
            const float scale = TotalScale();
            const int y =
                static_cast<int>(std::lround(static_cast<double>(GET_Y_LPARAM(lparam)) / scale));
            const int track_height = scrollbar_track_.bottom - scrollbar_track_.top;
            const int thumb_height = scrollbar_thumb_.bottom - scrollbar_thumb_.top;
            const int travel = track_height - thumb_height;
            if (travel > 0) {
                const int max_start = MaxStartRow();
                const int top = y - scroll_drag_offset_ - scrollbar_track_.top;
                const int start = std::clamp(
                    static_cast<int>(std::lround(static_cast<double>(top) * max_start / travel)),
                    0, max_start);
                int& active_start = ActiveTab().start_row;
                if (start != active_start) {
                    active_start = start;
                    Render();
                    if (UpdateHoverFromCursor()) Render();
                }
            }
            return 0;
        }
        if (dragging_) {
            POINT cursor{};
            GetCursorPos(&cursor);
            int left = drag_window_.left + cursor.x - drag_cursor_.x;
            int top = drag_window_.top + cursor.y - drag_cursor_.y;
            if ((GetAsyncKeyState(VK_SHIFT) & 0x8000) == 0) {
                const POINT snapped = app_.SnapGroupPosition(*this, left, top);
                left = snapped.x;
                top = snapped.y;
            }
            SetWindowPos(hwnd_, nullptr, left, top, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        {
            const float scale = TotalScale();
            const int x =
                static_cast<int>(std::lround(static_cast<double>(GET_X_LPARAM(lparam)) / scale));
            const int y =
                static_cast<int>(std::lround(static_cast<double>(GET_Y_LPARAM(lparam)) / scale));
            const HeaderButton header = HitHeaderButton(x, y);
            bool changed = false;
            if (header != hovered_header_) {
                hovered_header_ = header;
                changed = true;
            }
            const int tab = header == HeaderButton::None ? HitTab(x, y) : -1;
            if (tab != hovered_tab_) {
                hovered_tab_ = tab;
                changed = true;
            }
            const int hit =
                header == HeaderButton::None && tab < 0 ? HitItem(x, y) : -1;
            if (hit != hovered_) {
                hovered_ = hit;
                changed = true;
            }
            if (changed) Render();
            if (!tracking_) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
                TrackMouseEvent(&track);
                tracking_ = true;
            }
        }
        return 0;

    case WM_MOUSELEAVE:
        tracking_ = false;
        if (hovered_ != -1 || hovered_tab_ != -1 ||
            hovered_header_ != HeaderButton::None) {
            hovered_ = -1;
            hovered_tab_ = -1;
            hovered_header_ = HeaderButton::None;
            Render();
        }
        return 0;

    case WM_LBUTTONUP:
        if (dragging_tab_) {
            FinishTabDrag();
            return 0;
        }
        if (tab_drag_armed_) {
            tab_drag_armed_ = false;
            pressed_tab_ = -1;
            tab_drag_target_ = -1;
            if (GetCapture() == hwnd_) ReleaseCapture();
            return 0;
        }
        if (item_drag_armed_ && collapse_selection_on_release_ && pressed_item_ >= 0) {
            SelectOnly(pressed_item_);
            Render();
        }
        item_drag_armed_ = false;
        collapse_selection_on_release_ = false;
        pressed_item_ = -1;
        if (resizing_ != ResizeEdge::None) {
            resizing_ = ResizeEdge::None;
            ReleaseCapture();
            app_.EndGroupResize();
            app_.Save();
            return 0;
        }
        if (dragging_scroll_) {
            dragging_scroll_ = false;
            ReleaseCapture();
            return 0;
        }
        if (dragging_) {
            app_.EndGroupDrag();
            dragging_ = false;
            ReleaseCapture();
            app_.Save();
        }
        return 0;

    case WM_CAPTURECHANGED:
        item_drag_armed_ = false;
        collapse_selection_on_release_ = false;
        pressed_item_ = -1;
        tab_drag_armed_ = false;
        dragging_tab_ = false;
        tab_drag_target_ = -1;
        pressed_tab_ = -1;
        if (resizing_ != ResizeEdge::None) {
            resizing_ = ResizeEdge::None;
            app_.EndGroupResize();
        }
        if (dragging_scroll_) {
            dragging_scroll_ = false;
        }
        if (dragging_) {
            app_.EndGroupDrag();
            dragging_ = false;
            app_.Save();
        }
        return 0;

    case WM_LBUTTONDBLCLK: {
        item_drag_armed_ = false;
        collapse_selection_on_release_ = false;
        pressed_item_ = -1;
        const float scale = TotalScale();
        const int x = static_cast<int>(std::lround(static_cast<double>(GET_X_LPARAM(lparam)) / scale));
        const int y = static_cast<int>(std::lround(static_cast<double>(GET_Y_LPARAM(lparam)) / scale));
        const int tab = HitTab(x, y);
        if (tab >= 0) {
            if (tab != active_tab_) SwitchTab(tab);
            RenameTab(tab);
            return 0;
        }
        const int hit = HitItem(x, y);
        if (hit >= 0) {
            OpenItem(hit);
        }
        return 0;
    }

    case WM_RBUTTONUP: {
        POINT screen{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        POINT client = screen;
        ClientToScreen(hwnd_, &screen);
        const float scale = TotalScale();
        const int x =
            static_cast<int>(std::lround(static_cast<double>(client.x) / scale));
        const int y =
            static_cast<int>(std::lround(static_cast<double>(client.y) / scale));
        const int tab = HitTab(x, y);
        if (tab >= 0) {
            ShowTabMenu(screen, tab);
            return 0;
        }
        const int item = HitItem(x, y);
        if (item >= 0) {
            if (!IsSelectedPath(Items()[item].path)) SelectOnly(item);
            Render();
            ShowItemShellMenu(item, screen);
            return 0;
        }
        ShowMenu(screen);
        return 0;
    }

    case WM_MOUSEWHEEL:
        if (GetKeyState(VK_CONTROL) & 0x8000) {
            ChangeIconScale(GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? 1 : -1);
        } else {
            ScrollBy(GET_WHEEL_DELTA_WPARAM(wparam) > 0 ? -1 : 1);
        }
        return 0;

    case WM_DPICHANGED: {
        if (dragging_) app_.EndGroupDrag();
        const UINT new_dpi = HIWORD(wparam);
        if (new_dpi != 0) dpi_ = new_dpi;

        const auto* suggested = reinterpret_cast<const RECT*>(lparam);
        const float scale = std::max(0.01f, TotalScale());
        if (suggested && suggested->right > suggested->left &&
            suggested->bottom > suggested->top) {
            const int suggested_width = suggested->right - suggested->left;
            const int suggested_height = suggested->bottom - suggested->top;
            const int new_card_w = static_cast<int>(std::lround(
                static_cast<double>(suggested_width) / scale - kShadow * 2));
            const int new_card_h = static_cast<int>(std::lround(
                static_cast<double>(suggested_height) / scale - kShadow * 2));
            card_w_ = std::clamp(new_card_w, kMinCardW, kMaxCardW);
            if (!rolled_up_) {
                expanded_h_ = std::clamp(new_card_h, kMinCardH, kMaxCardH);
                card_h_ = expanded_h_;
            }
            const int window_height =
                rolled_up_ ? S(kRolledCardH + kShadow * 2) : suggested_height;
            SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top, suggested_width,
                         window_height, SWP_NOZORDER | SWP_NOACTIVATE);
        } else {
            Layout();
        }

        tab_scroll_to_active_ = true;
        item_drag_armed_ = false;
        pressed_item_ = -1;
        Render();

        if (dragging_) {
            GetCursorPos(&drag_cursor_);
            GetWindowRect(hwnd_, &drag_window_);
        }
        if (resizing_ != ResizeEdge::None) {
            GetCursorPos(&resize_cursor_);
            GetWindowRect(hwnd_, &resize_window_);
            resize_card_w_ = card_w_;
            resize_card_h_ = card_h_;
        }
        return 0;
    }

    case WM_SETCURSOR:
        if (LOWORD(lparam) == HTCLIENT) {
            POINT point{};
            GetCursorPos(&point);
            ScreenToClient(hwnd_, &point);
            const float scale = TotalScale();
            const int x =
                static_cast<int>(std::lround(static_cast<double>(point.x) / scale));
            const int y =
                static_cast<int>(std::lround(static_cast<double>(point.y) / scale));
            LPCTSTR cursor = IDC_ARROW;
            switch (locked_ || rolled_up_ ? ResizeEdge::None : HitResizeEdge(x, y)) {
            case ResizeEdge::Left:
            case ResizeEdge::Right:
                cursor = IDC_SIZEWE;
                break;
            case ResizeEdge::Top:
            case ResizeEdge::Bottom:
                cursor = IDC_SIZENS;
                break;
            case ResizeEdge::TopLeft:
            case ResizeEdge::BottomRight:
                cursor = IDC_SIZENWSE;
                break;
            case ResizeEdge::TopRight:
            case ResizeEdge::BottomLeft:
                cursor = IDC_SIZENESW;
                break;
            default:
                break;
            }
            SetCursor(LoadCursorW(nullptr, cursor));
            return TRUE;
        }
        return DefWindowProcW(hwnd_, message, wparam, lparam);

    case kFilesChangedMessage: {
        auto* changes = reinterpret_cast<std::vector<FileChange>*>(lparam);
        if (!changes) {
            // The watcher overflowed; paths were lost, so cached nested totals
            // cannot be trusted until they are reconciled.
            for (Tab& tab : tabs_) {
                for (Item& item : tab.items) {
                    if (!item.is_folder) continue;
                    tab.total_size -= std::min(tab.total_size, item.size);
                    item.size = 0;
                    item.size_index.reset();
                    item.size_loaded = false;
                    item.size_pending = false;
                    ++item.size_generation;
                    RemoveFolderSizeCache(item.path);
                }
            }
            SyncTabsFromDisk();
            return 0;
        }
        ApplyFileChanges(*changes);
        delete changes;
        return 0;
    }

    case kFolderSizeMessage: {
        auto* result = reinterpret_cast<FolderSizeResult*>(lparam);
        if (!result) return 0;
        bool changed = false;
        bool cache_updated = false;
        for (Tab& tab : tabs_) {
            bool tab_changed = false;
            for (Item& item : tab.items) {
                if (!item.is_folder || !SamePath(item.path, result->path)) continue;
                if (item.size_generation != result->generation ||
                    item.folder_modified != result->modified) {
                    continue;
                }
                item.size = result->size;
                item.size_index = result->index;
                item.size_loaded = true;
                item.size_pending = false;
                PutFolderSizeCache(item.path, result->size, result->modified,
                                   result->index);
                cache_updated = true;
                tab_changed = true;
            }
            if (tab_changed) {
                // Re-sort so size ordering and the status-bar total include
                // the recursive folder size.
                RebuildOrder(tab);
                changed = true;
            }
        }
        delete result;
        if (cache_updated) SaveFolderSizeCache();
        if (changed) Render();
        return 0;
    }

    case kRemoveCompleteMessage: {
        auto* result = reinterpret_cast<RemoveResult*>(lparam);
        if (!result) return 0;
        if (pending_operations_ > 0) --pending_operations_;

        if (!result->failed.empty()) {
            std::wstring text = L"Could not move ";
            text += std::to_wstring(result->failed.size());
            text += L" item(s) to the Desktop. The tab/group was kept. Close any program "
                    L"using those files and try again.";
            MessageBoxW(hwnd_, text.c_str(), L"Desktop Secretary",
                        MB_OK | MB_ICONWARNING);
            SyncTabsFromDisk();
            Render();
            delete result;
            return 0;
        }

        if (result->group) {
            discard_on_close_ = true;
            delete result;
            DestroyWindow(hwnd_);
            return 0;
        }

        const int index = FindTabByFolder(result->tab_folder);
        if (index >= 0) {
            const bool was_active = index == active_tab_;
            for (Item& item : tabs_[index].items) {
                if (item.d2d_icon) {
                    item.d2d_icon->Release();
                    item.d2d_icon = nullptr;
                }
            }
            tabs_.erase(tabs_.begin() + index);
            if (was_active) {
                active_tab_ = std::min(index, static_cast<int>(tabs_.size()) - 1);
            } else if (active_tab_ > index) {
                --active_tab_;
            }
            tab_scroll_to_active_ = true;
            ClearSelection();
            hovered_ = -1;
            hovered_tab_ = -1;
                    StartWatchers();
            SyncTabsFromDisk();
            app_.Save();
            Render();
        }
        delete result;
        return 0;
    }

    case kUndoCompleteMessage: {
        auto* result = reinterpret_cast<UndoResult*>(lparam);
        if (!result) return 0;
        if (pending_operations_ > 0) --pending_operations_;

        if (!result->moved) {
            MessageBoxW(hwnd_,
                        L"Could not undo the last move. The destination file may be missing "
                        L"or the original path may now be occupied.",
                        L"Desktop Secretary", MB_OK | MB_ICONWARNING);
            delete result;
            return 0;
        }

        if (result->index < move_journal_.size()) {
            const MoveJournalEntry entry = move_journal_[result->index];
            if (entry.restore_to_tab) {
                const int target = FindTabByFolder(entry.tab_folder);
                if (target >= 0) {
                    AddItemPathToTab(tabs_[target], entry.source);
                    active_tab_ = target;
                    tab_scroll_to_active_ = true;
                } else {
                    MessageBoxW(hwnd_,
                                L"The move was undone, but its tab is no longer open.",
                                L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
                }
            } else {
                PruneMissingItems();
            }
            move_journal_.erase(move_journal_.begin() + static_cast<ptrdiff_t>(result->index));
            app_.NotifyFilesMoved();
            Render();
        }
        delete result;
        return 0;
    }

    case kIconReadyMessage: {
        auto* result = reinterpret_cast<IconResult*>(lparam);
        if (!result) return 0;
        bool changed = false;
        bool assigned = false;
        for (Tab& tab : tabs_) {
            for (Item& item : tab.items) {
                if (!SamePath(item.path, result->path)) continue;
                item.icon_requested = true;
                if (item.d2d_icon) {
                    item.d2d_icon->Release();
                    item.d2d_icon = nullptr;
                }
                if (!assigned) {
                    item.icon = std::move(result->icon);
                    assigned = true;
                } else {
                    item.icon = result->icon;
                }
                item.icon_generation = 0;
                changed = true;
            }
        }
        delete result;
        if (changed) Render();
        return 0;
    }

    case kDropCompleteMessage: {
        auto* result = reinterpret_cast<DropResult*>(lparam);
        if (!result) return 0;
        if (pending_operations_ > 0) --pending_operations_;

        const int target_index = FindTabByFolder(result->folder);
        if (target_index >= 0) {
            active_tab_ = target_index;
            tab_scroll_to_active_ = true;
            ClearSelection();
            hovered_ = -1;
            hovered_tab_ = target_index;
                    for (const MovedFile& file : result->moved) {
                AddItemPathToTab(tabs_[target_index], file.destination);
                if (!SamePath(file.source, file.destination)) {
                    move_journal_.push_back(
                        MoveJournalEntry{file.source, file.destination, result->folder, false});
                }
            }
        }

        const bool had_failures = !result->failed.empty();
        const bool orphaned = target_index < 0 && !result->moved.empty();
        app_.NotifyFilesMoved();
        if (had_failures) {
            MessageBoxW(hwnd_,
                        L"Some items could not be moved into this tab. They were left in "
                        L"their original locations and were not added to the group.",
                        L"Desktop Secretary", MB_OK | MB_ICONWARNING);
        } else if (orphaned) {
            MessageBoxW(hwnd_,
                        L"Files were moved into the tab folder, but the tab is no longer "
                        L"open. Reopen the folder to see them.",
                        L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
        }
        delete result;
        Render();
        return 0;
    }

    case kMoveItemCompleteMessage: {
        auto* result = reinterpret_cast<MoveItemResult*>(lparam);
        if (!result) return 0;
        if (pending_operations_ > 0) --pending_operations_;

        if (result->moved) {
            for (Tab& tab : tabs_) {
                bool changed = false;
                for (size_t i = tab.items.size(); i-- > 0;) {
                    if (!SamePath(tab.items[i].path, result->source)) continue;
                    if (tab.items[i].d2d_icon) tab.items[i].d2d_icon->Release();
                    tab.items.erase(tab.items.begin() + static_cast<ptrdiff_t>(i));
                    changed = true;
                }
                if (changed) RebuildOrder(tab);
            }
            ClearSelection();
            hovered_ = -1;
            if (!SamePath(result->source, result->destination)) {
                move_journal_.push_back(MoveJournalEntry{result->source, result->destination,
                                                         result->tab_folder, true});
            }
            app_.NotifyFilesMoved();
            Render();
        } else {
            MessageBoxW(hwnd_,
                        L"Could not move this item to the Desktop. It stays in the group "
                        L"folder.",
                        L"Desktop Secretary", MB_OK | MB_ICONWARNING);
        }
        delete result;
        return 0;
    }

    case WM_TIMER:
        if (wparam == kFolderSizeRefreshTimer) {
            KillTimer(hwnd_, kFolderSizeRefreshTimer);
            RequestFolderSizes();
            return 0;
        }
        break;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd_, &paint);
        EndPaint(hwnd_, &paint);
        return 0;
    }

    case WM_CLOSE:
        if (pending_operations_ > 0) {
            MessageBoxW(hwnd_,
                        L"A file operation is still running. Wait for it to finish before "
                        L"hiding this group.",
                        L"Desktop Secretary", MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        DestroyWindow(hwnd_);
        return 0;

    case WM_DESTROY:
        StopWatchers();
        if (dragging_) app_.EndGroupDrag();
        if (drop_) {
            RevokeDragDrop(hwnd_);
            drop_->Release();
            drop_ = nullptr;
        }
        if (discard_on_close_) {
            app_.NotifyGroupRemoved(this);
        } else {
            app_.NotifyGroupClosed(this);
        }
        return 0;

    default:
        return DefWindowProcW(hwnd_, message, wparam, lparam);
    }
    return DefWindowProcW(hwnd_, message, wparam, lparam);
}
