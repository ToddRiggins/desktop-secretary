#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

#include "core/digest.h"
#include "core/file_ops.h"
#include "core/folder_size.h"
#include "core/layout_math.h"
#include "core/state.h"
#include "update/update_logic.h"

namespace {

int failures = 0;

void Check(bool condition, const char* message) {
    if (!condition) {
        std::printf("FAIL: %s\n", message);
        ++failures;
    }
}

std::wstring TempPath(const wchar_t* name) {
    wchar_t temp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, temp);
    return std::wstring(temp) + name;
}

bool MakeTempDir(const std::wstring& path) {
    return CreateDirectoryW(path.c_str(), nullptr) != FALSE ||
           GetLastError() == ERROR_ALREADY_EXISTS;
}

void RemoveTempDir(const std::wstring& path) {
    RemoveDirectoryW(path.c_str());
}

bool WriteText(const std::wstring& path, const char* bytes) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const DWORD size = static_cast<DWORD>(std::char_traits<char>::length(bytes));
    const bool ok = WriteFile(file, bytes, size, &written, nullptr) != FALSE && written == size;
    CloseHandle(file);
    return ok;
}

void TestStateRoundTrip() {
    AppState state;
    state.scale = 1.3f;
    state.snap = false;
    state.snap_gap = 12;
    state.status_bar = false;
    state.ignored_folders.push_back(L"C:\\ignored");

    GroupState group;
    group.title = L"Main";
    group.x = 40;
    group.y = 50;
    group.width = 640;
    group.height = 500;
    group.active_tab = 1;
    group.locked = true;
    group.rolled_up = true;

    TabState open;
    open.title = L"Work";
    open.folder = L"C:\\work";
    open.paths = {L"C:\\work\\a.txt", L"C:\\work\\b.txt"};
    open.imported = true;
    open.color = 0x457B9D;
    open.sort_field = 4;
    open.sort_descending = true;
    open.view_mode = 2;
    open.icon_scale = 2;
    group.tabs.push_back(open);

    TabState black;
    black.title = L"Black";
    black.folder = L"C:\\black";
    black.color = 0x01000000;  // custom black, distinct from default
    group.tabs.push_back(black);

    TabState closed_tab;
    closed_tab.title = L"Old work";
    closed_tab.folder = L"C:\\work\\old";
    closed_tab.paths = {L"C:\\work\\old\\c.txt"};
    closed_tab.imported = false;
    group.closed_tabs.push_back(closed_tab);
    state.groups.push_back(group);

    GroupState hidden;
    hidden.title = L"Hidden";
    hidden.locked = false;
    hidden.active_tab = 9;
    hidden.tabs.push_back(closed_tab);
    state.closed_groups.push_back(hidden);

    const std::wstring text = SerializeStateText(state);
    Check(text.rfind(L"v7", 0) == 0, "state serializes as v7");
    const AppState parsed = ParseStateText(text);
    Check(parsed.groups.size() == 1, "group survives round-trip");
    Check(parsed.groups[0].locked, "lock survives round-trip");
    Check(parsed.groups[0].rolled_up, "roll-up survives round-trip");
    Check(parsed.groups[0].tabs.size() == 2, "tabs survive round-trip");
    Check(parsed.groups[0].tabs[0].imported, "imported flag survives round-trip");
    Check(parsed.groups[0].tabs[0].color == 0x457B9D, "tab color survives round-trip");
    Check(parsed.groups[0].tabs[0].sort_field == 4, "sort field survives round-trip");
    Check(parsed.groups[0].tabs[0].sort_descending, "sort direction survives round-trip");
    Check(parsed.groups[0].tabs[0].view_mode == 2, "view mode survives round-trip");
    Check(parsed.groups[0].tabs[0].icon_scale == 2, "icon scale survives round-trip");
    Check(parsed.groups[0].tabs[1].color == 0x01000000, "custom black survives round-trip");
    Check(parsed.groups[0].tabs[0].paths.size() == 2, "paths survive round-trip");
    Check(parsed.groups[0].closed_tabs.size() == 1, "archived tab survives round-trip");
    Check(parsed.closed_groups.size() == 1, "closed group survives round-trip");
    Check(parsed.closed_groups[0].active_tab == 0, "closed group active tab clamps");
    Check(parsed.snap_gap == 12, "snap gap survives round-trip");
    Check(!parsed.snap, "snap setting survives round-trip");
    Check(!parsed.status_bar, "status bar visibility survives round-trip");
    Check(text.find(L"uia=") == std::wstring::npos,
          "removed accessibility setting is not serialized");
    Check(text.find(L"keyboard_nav=") == std::wstring::npos,
          "removed keyboard setting is not serialized");
}

void TestBomState() {
    const std::wstring text =
        L"\uFEFFv4\r\nscale=1.15\r\nsnap=1\r\nsnap_gap=8\r\n"
        L"group\tDesktop\t10\t20\t500\t400\t0\t0\t0\r\n"
        L"tab\tImported\tC:\\external\t1\r\n";
    const AppState state = ParseStateText(text);
    Check(state.groups.size() == 1, "BOM-prefixed v4 group parsed");
    Check(state.groups[0].tabs.size() == 1, "BOM-prefixed v4 tab parsed");
    Check(state.groups[0].tabs[0].folder == L"C:\\external", "BOM v4 folder parsed");
    Check(state.groups[0].tabs[0].imported, "BOM v4 imported flag parsed");
}

void TestLegacyState() {
    const std::wstring text =
        L"v3\r\nscale=1.15\r\ngroup\tLegacy\t10\t20\t500\t400\t0\r\n"
        L"tab\tOld\tC:\\old\tC:\\old\\one.txt\tC:\\old\\two.txt\r\n";
    const AppState state = ParseStateText(text);
    Check(state.groups.size() == 1, "v3 group parsed");
    Check(state.groups[0].tabs.size() == 1, "v3 tab parsed");
    Check(state.groups[0].tabs[0].folder == L"C:\\old", "v3 folder parsed");
    Check(state.groups[0].tabs[0].paths.size() == 2, "v3 paths parsed");
    Check(!state.groups[0].tabs[0].imported, "v3 tabs default to managed");
}

void TestUpdateDecisions() {
    Check(CompareVersions(L"v2.0.16", L"2.0.15") > 0, "version newer");
    Check(CompareVersions(L"2.0.15", L"v2.0.16") < 0, "version older");
    Check(CompareVersions(L"2.0.15", L"2.0.15.0") == 0, "missing version component is zero");

    ReleaseCandidate release;
    release.version = L"v2.0.16";
    ReleaseAsset asset;
    asset.name = L"DesktopSecretary-Setup-2.0.16.exe";
    asset.url = L"https://example.test/installer.exe";
    asset.digest = L"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    release.assets.push_back(asset);

    UpdateSelection selection = SelectUpdate({release}, L"2.0.15");
    Check(selection.success && selection.available, "installer selected");
    Check(selection.version == L"v2.0.16", "selected version");

    ReleaseCandidate prerelease = release;
    prerelease.prerelease = true;
    Check(!SelectUpdate({prerelease}, L"2.0.15").available,
          "prerelease is ignored");

    ReleaseAsset no_digest = asset;
    no_digest.digest.clear();
    ReleaseCandidate unsigned_release = release;
    unsigned_release.assets = {no_digest};
    Check(!SelectUpdate({unsigned_release}, L"2.0.15").available,
          "installer without digest is rejected");

    std::wstring hex;
    Check(ParseSha256Digest(
              L"sha256:AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA", hex),
          "uppercase digest accepted");
    Check(hex == L"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
          "digest normalized to lowercase");
    Check(!ParseSha256Digest(L"md5:abc", hex), "wrong digest algorithm rejected");
}

void TestDigest() {
    const std::wstring path = TempPath(L"ds-digest-test.txt");
    Check(WriteText(path, "abc"), "digest fixture written");
    std::wstring hex;
    Check(FileSha256(path, hex), "sha256 computed");
    Check(hex == L"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
          "sha256 known vector");
    DeleteFileW(path.c_str());
}

void TestMoveCollision() {
    const std::wstring root = TempPath(L"ds-move-test");
    MakeTempDir(root);
    const std::wstring target = root + L"\\target";
    MakeTempDir(target);
    const std::wstring source = root + L"\\source.txt";
    const std::wstring existing = target + L"\\source.txt";
    Check(WriteText(source, "new"), "move source written");
    Check(WriteText(existing, "old"), "collision destination written");

    const std::wstring unique = UniqueDestination(target, source);
    Check(unique == target + L"\\source (2).txt", "collision gets unique name");

    std::wstring destination;
    Check(MoveFileToFolder(source, target, destination), "move succeeds");
    Check(destination == target + L"\\source (2).txt", "move uses unique destination");
    Check(GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES,
          "moved file exists");
    Check(GetFileAttributesW(source.c_str()) == INVALID_FILE_ATTRIBUTES,
          "source was moved");

    std::wstring missing_destination;
    Check(!MoveFileToFolder(root + L"\\missing.txt", target, missing_destination),
          "missing source fails");

    DeleteFileW(destination.c_str());
    DeleteFileW(existing.c_str());
    RemoveTempDir(target);
    RemoveTempDir(root);
}

void TestRecursiveFolderSize() {
    const std::wstring root = TempPath(L"DesktopSecretaryFolderSizeTest");
    const std::wstring nested = root + L"\\nested";
    CreateDirectoryW(root.c_str(), nullptr);
    CreateDirectoryW(nested.c_str(), nullptr);
    const std::wstring top_file = root + L"\\top.txt";
    const std::wstring nested_file = nested + L"\\nested.txt";
    Check(WriteText(top_file, "abc"), "write top size file");
    Check(WriteText(nested_file, "12345"), "write nested size file");
    Check(FolderSizeRecursive(root) == 8, "recursive folder size includes nested files");
    DeleteFileW(top_file.c_str());
    DeleteFileW(nested_file.c_str());
    RemoveDirectoryW(nested.c_str());
    RemoveDirectoryW(root.c_str());
}

void TestResizeGeometry() {
    CardResizeInput input;
    input.card_w = 500;
    input.card_h = 400;
    input.window_left = 100;
    input.window_top = 200;
    input.window_width = 556;
    input.window_height = 456;
    input.dx = -20;
    input.dy = -10;
    input.left = true;
    input.top = true;
    input.min_w = 400;
    input.min_h = 340;
    input.max_w = 1200;
    input.max_h = 1000;
    input.shadow = 28;
    input.scale = 1.0;

    const CardResizeOutput output = ComputeCardResize(input);
    Check(output.card_w == 520, "left resize grows card");
    Check(output.card_h == 410, "top resize grows card");
    Check(output.window_left == 80, "left resize keeps right edge fixed");
    Check(output.window_top == 190, "top resize keeps bottom edge fixed");

    input.left = false;
    input.top = false;
    input.right = true;
    input.bottom = true;
    input.dx = 10000;
    input.dy = 10000;
    const CardResizeOutput clamped = ComputeCardResize(input);
    Check(clamped.card_w == 1200, "width clamps to max");
    Check(clamped.card_h == 1000, "height clamps to max");
}

}  // namespace

int main() {
    TestStateRoundTrip();
    TestBomState();
    TestLegacyState();
    TestUpdateDecisions();
    TestDigest();
    TestMoveCollision();
    TestRecursiveFolderSize();
    TestResizeGeometry();

    if (failures != 0) {
        std::printf("%d test(s) failed\n", failures);
        return 1;
    }
    std::printf("all core tests passed\n");
    return 0;
}
