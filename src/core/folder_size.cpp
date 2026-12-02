#include "core/folder_size.h"

#include <windows.h>

#include "core/mft_size.h"

#include <algorithm>
#include <atomic>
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

// One directory at a time; file sizes are accumulated atomically so several
// scanner threads can share the same tree.
void ScanDirectory(const std::wstring& directory,
                   std::atomic<unsigned long long>& total,
                   std::deque<std::wstring>& pending, std::mutex& pending_mutex) {
    WIN32_FIND_DATAW data{};
    HANDLE find = OpenFind(directory, data);
    if (find == INVALID_HANDLE_VALUE) return;

    std::vector<std::wstring> children;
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
            total.fetch_add(FileSize(data), std::memory_order_relaxed);
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);

    if (children.empty()) return;
    std::lock_guard<std::mutex> lock(pending_mutex);
    for (std::wstring& child : children) pending.push_back(std::move(child));
}

}  // namespace

unsigned long long FolderSizeRecursive(const std::wstring& root) {
    if (root.empty()) return 0;
    if (const std::optional<unsigned long long> size = MftFolderSize(root)) return *size;

    std::atomic<unsigned long long> total{0};
    std::deque<std::wstring> pending;
    pending.push_back(root);
    std::mutex pending_mutex;
    std::condition_variable pending_cv;
    int active = 0;
    bool done = false;

    const unsigned int cores = std::thread::hardware_concurrency();
    const int thread_count = std::clamp(static_cast<int>(cores == 0 ? 4 : cores), 2, 4);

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

            ScanDirectory(directory, total, pending, pending_mutex);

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
    return total.load(std::memory_order_relaxed);
}
