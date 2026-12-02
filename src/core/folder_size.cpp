#include "core/folder_size.h"

#include <windows.h>

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace {

unsigned long long FileSize(const WIN32_FIND_DATAW& data) {
    return (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

std::wstring ChildPath(const std::wstring& parent, const wchar_t* name) {
    std::wstring child = parent;
    if (!child.empty() && child.back() != L'\\' && child.back() != L'/') child += L'\\';
    child += name;
    return child;
}

HANDLE OpenFind(const std::wstring& directory, WIN32_FIND_DATAW& data) {
    std::wstring pattern = directory;
    if (!pattern.empty() && pattern.back() != L'\\' && pattern.back() != L'/') {
        pattern += L'\\';
    }
    pattern += L'*';

    HANDLE find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data,
                                   FindExSearchNameMatch, nullptr,
                                   FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE) {
        // Large fetch is not supported by every filesystem or network provider.
        find = FindFirstFileW(pattern.c_str(), &data);
    }
    return find;
}

// One directory at a time; file sizes are accumulated per directory so the
// result can later be adjusted by watcher events without a full rescan.
void ScanDirectory(const std::wstring& directory, FolderSizeIndex& index,
                   std::deque<std::wstring>& pending, std::mutex& pending_mutex) {
    WIN32_FIND_DATAW data{};
    HANDLE find = OpenFind(directory, data);

    unsigned long long direct = 0;
    std::vector<std::wstring> children;
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) {
                continue;
            }
            const DWORD attributes = data.dwFileAttributes;
            if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0) {
                    children.push_back(ChildPath(directory, data.cFileName));
                }
            } else {
                direct += FileSize(data);
            }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }

    std::lock_guard<std::mutex> lock(pending_mutex);
    index.direct[directory] += direct;
    for (std::wstring& child : children) pending.push_back(std::move(child));
}

std::wstring ParentDirectory(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return {};
    std::wstring parent = path.substr(0, slash);
    if (slash == 2 && path.size() > 2 && path[1] == L':') parent += L'\\';
    return parent;
}

}  // namespace

FolderSizeIndex ScanFolderSize(const std::wstring& root) {
    FolderSizeIndex index;
    if (root.empty()) return index;

    std::deque<std::wstring> pending;
    pending.push_back(root);
    std::mutex pending_mutex;
    std::condition_variable pending_cv;
    int active = 0;
    bool done = false;

    const unsigned int cores = std::thread::hardware_concurrency();
    const int thread_count = std::clamp(static_cast<int>(cores == 0 ? 8 : cores), 2, 8);

    const auto worker = [&] {
        for (;;) {
            std::wstring directory;
            {
                std::unique_lock<std::mutex> lock(pending_mutex);
                pending_cv.wait(lock, [&] { return done || !pending.empty() || active == 0; });
                if (done) return;
                if (pending.empty()) {
                    if (active == 0) {
                        done = true;
                        pending_cv.notify_all();
                        return;
                    }
                    continue;
                }
                directory = std::move(pending.front());
                pending.pop_front();
                ++active;
            }

            ScanDirectory(directory, index, pending, pending_mutex);

            {
                std::lock_guard<std::mutex> lock(pending_mutex);
                --active;
                if (active == 0 && pending.empty()) done = true;
            }
            pending_cv.notify_all();
        }
    };

    std::vector<std::thread> threads;
    threads.reserve(static_cast<size_t>(thread_count));
    for (int i = 0; i < thread_count; ++i) threads.emplace_back(worker);
    for (std::thread& thread : threads) thread.join();

    index.recursive = index.direct;
    std::vector<std::wstring> directories;
    directories.reserve(index.recursive.size());
    for (const auto& entry : index.recursive) directories.push_back(entry.first);
    std::sort(directories.begin(), directories.end(),
              [](const std::wstring& left, const std::wstring& right) {
                  return left.size() > right.size();
              });
    for (const std::wstring& directory : directories) {
        if (directory == root) continue;
        const std::wstring parent = ParentDirectory(directory);
        const auto found = index.recursive.find(parent);
        if (found != index.recursive.end()) {
            found->second += index.recursive[directory];
        }
    }
    const auto root_total = index.recursive.find(root);
    if (root_total != index.recursive.end()) index.total = root_total->second;
    return index;
}

unsigned long long FolderSizeRecursive(const std::wstring& root) {
    return ScanFolderSize(root).total;
}

unsigned long long DirectoryDirectSize(const std::wstring& directory) {
    if (directory.empty()) return 0;
    WIN32_FIND_DATAW data{};
    HANDLE find = OpenFind(directory, data);
    if (find == INVALID_HANDLE_VALUE) return 0;

    unsigned long long total = 0;
    do {
        if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) {
            continue;
        }
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            total += FileSize(data);
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
    return total;
}
