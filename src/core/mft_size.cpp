#include "core/mft_size.h"

#include <windows.h>
#include <winioctl.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

constexpr uint64_t kFileIdMask = 0x0000FFFFFFFFFFFFull;

uint16_t Read16(const BYTE* data) {
    uint16_t value = 0;
    memcpy(&value, data, sizeof(value));
    return value;
}

uint32_t Read32(const BYTE* data) {
    uint32_t value = 0;
    memcpy(&value, data, sizeof(value));
    return value;
}

uint64_t Read64(const BYTE* data) {
    uint64_t value = 0;
    memcpy(&value, data, sizeof(value));
    return value;
}

void Write16(BYTE* data, uint16_t value) {
    memcpy(data, &value, sizeof(value));
}

struct Node {
    uint64_t parent = 0;
    uint64_t size = 0;
    bool used = false;
    bool directory = false;
    bool reparse = false;
};

struct VolumeIndex {
    std::vector<Node> nodes;
    std::vector<std::vector<uint32_t>> children;
    ULONGLONG built_at = 0;
};

struct MftCache {
    std::mutex mutex;
    std::unordered_map<std::wstring, std::shared_ptr<VolumeIndex>> volumes;
};

MftCache& Cache() {
    static MftCache cache;
    return cache;
}

bool IsElevated() {
    static const bool elevated = [] {
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
        TOKEN_ELEVATION elevation{};
        DWORD length = 0;
        const bool result =
            GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation),
                                &length) != FALSE &&
            elevation.TokenIsElevated != 0;
        CloseHandle(token);
        return result;
    }();
    return elevated;
}

std::wstring DevicePath(const std::wstring& root) {
    if (root.size() < 2 || root[1] != L':') return {};
    return std::wstring(L"\\\\.\\") + root.substr(0, 2);
}

std::optional<uint64_t> FileId(const std::wstring& folder) {
    HANDLE file = CreateFileW(folder.c_str(), FILE_READ_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::nullopt;

    BY_HANDLE_FILE_INFORMATION information{};
    const bool ok = GetFileInformationByHandle(file, &information) != FALSE;
    CloseHandle(file);
    if (!ok) return std::nullopt;
    const uint64_t id =
        (static_cast<uint64_t>(information.nFileIndexHigh) << 32) |
        information.nFileIndexLow;
    return id & kFileIdMask;
}

bool ApplyFixups(BYTE* record, uint32_t record_size, uint32_t sector_size) {
    if (record_size < 48 || memcmp(record, "FILE", 4) != 0) return false;
    const uint16_t usa_offset = Read16(record + 4);
    const uint16_t usa_count = Read16(record + 6);
    if (usa_count < 2 ||
        static_cast<uint32_t>(usa_offset) + static_cast<uint32_t>(usa_count) * 2 >
            record_size) {
        return false;
    }

    const uint16_t update_sequence = Read16(record + usa_offset);
    for (uint16_t i = 1; i < usa_count; ++i) {
        const size_t sector_end = static_cast<size_t>(i) * sector_size - 2;
        if (sector_end + 2 > record_size) return false;
        if (Read16(record + sector_end) != update_sequence) return false;
        Write16(record + sector_end, Read16(record + usa_offset + i * 2));
    }
    return true;
}

bool ParseNameAttribute(const BYTE* attribute, uint32_t length, uint64_t& parent,
                        uint64_t& size, bool& reparse, uint8_t& name_space) {
    if ((attribute[8] & 0x01) != 0) return false;
    const uint32_t value_length = Read32(attribute + 0x10);
    const uint16_t value_offset = Read16(attribute + 0x14);
    if (value_length < 66 ||
        static_cast<uint32_t>(value_offset) + value_length > length) {
        return false;
    }

    const BYTE* value = attribute + value_offset;
    parent = Read64(value) & kFileIdMask;
    size = Read64(value + 48);
    reparse = (Read32(value + 56) & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    name_space = value[65];
    return true;
}

bool ParseDataAttribute(const BYTE* attribute, uint32_t length, uint64_t& size) {
    const bool nonresident = (attribute[8] & 0x01) != 0;
    if (nonresident) {
        if (length < 64) return false;
        size = Read64(attribute + 0x30);
        return true;
    }

    const uint32_t value_length = Read32(attribute + 0x10);
    const uint16_t value_offset = Read16(attribute + 0x14);
    if (static_cast<uint32_t>(value_offset) + value_length > length) return false;
    size = value_length;
    return true;
}

bool ParseRecord(BYTE* record, uint32_t record_size, uint32_t sector_size, Node& node) {
    if (!ApplyFixups(record, record_size, sector_size)) return false;

    const uint16_t flags = Read16(record + 0x16);
    if ((flags & 0x0001) == 0) return false;  // Not an in-use file record.

    const uint16_t attribute_offset = Read16(record + 0x14);
    uint32_t used_size = Read32(record + 0x18);
    if (attribute_offset < 0x18 || attribute_offset >= record_size ||
        used_size > record_size || used_size < attribute_offset) {
        return false;
    }

    bool have_name = false;
    bool have_data = false;
    uint64_t parent = 0;
    uint64_t name_size = 0;
    uint64_t data_size = 0;
    bool reparse = false;

    uint32_t position = attribute_offset;
    while (position + 8 <= used_size) {
        const uint32_t type = Read32(record + position);
        const uint32_t length = Read32(record + position + 4);
        if (type == 0xFFFFFFFFu || length < 24 || position + length > used_size) break;

        const uint8_t name_length = record[position + 9];
        if (type == 0x30 && (record[position + 8] & 0x01) == 0) {
            uint64_t candidate_parent = 0;
            uint64_t candidate_size = 0;
            bool candidate_reparse = false;
            uint8_t name_space = 0;
            if (ParseNameAttribute(record + position, length, candidate_parent,
                                   candidate_size, candidate_reparse, name_space)) {
                const bool win32 = name_space == 1 || name_space == 3;
                if (name_space != 2 && (!have_name || win32)) {
                    parent = candidate_parent;
                    name_size = candidate_size;
                    reparse = candidate_reparse;
                    have_name = true;
                }
            }
        } else if (type == 0x80 && name_length == 0) {
            uint64_t candidate_size = 0;
            if (ParseDataAttribute(record + position, length, candidate_size)) {
                data_size = candidate_size;
                have_data = true;
            }
        }
        position += length;
    }

    if (!have_name) return false;

    node.used = true;
    node.directory = (flags & 0x0002) != 0;
    node.reparse = reparse;
    node.parent = parent;
    node.size = node.directory ? 0 : (have_data ? data_size : name_size);
    return true;
}

void BuildChildren(VolumeIndex& index) {
    index.children.clear();
    index.children.resize(index.nodes.size());
    for (uint32_t i = 1; i < static_cast<uint32_t>(index.nodes.size()); ++i) {
        if (!index.nodes[i].used) continue;
        const uint64_t parent = index.nodes[i].parent;
        if (parent < index.nodes.size() && parent != i) {
            index.children[static_cast<size_t>(parent)].push_back(i);
        }
    }
}

bool ReadMft(const std::wstring& device, VolumeIndex& index) {
    HANDLE volume = CreateFileW(device.c_str(), GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, 0, nullptr);
    if (volume == INVALID_HANDLE_VALUE) return false;

    NTFS_VOLUME_DATA_BUFFER volume_data{};
    DWORD returned = 0;
    const bool volume_ok =
        DeviceIoControl(volume, FSCTL_GET_NTFS_VOLUME_DATA, nullptr, 0, &volume_data,
                        sizeof(volume_data), &returned, nullptr) != FALSE;
    if (!volume_ok) {
        CloseHandle(volume);
        return false;
    }

    const uint32_t record_size = volume_data.BytesPerFileRecordSegment;
    const uint32_t sector_size = volume_data.BytesPerSector;
    const uint64_t valid_length = volume_data.MftValidDataLength.QuadPart;
    if (record_size < 512 || record_size > 65536 || sector_size < 256 ||
        valid_length < record_size) {
        CloseHandle(volume);
        return false;
    }

    const uint64_t record_count = valid_length / record_size;
    if (record_count == 0 || record_count > 16 * 1024 * 1024) {
        CloseHandle(volume);
        return false;
    }
    index.nodes.assign(static_cast<size_t>(record_count), Node{});

    const uint64_t mft_offset =
        static_cast<uint64_t>(volume_data.MftStartLcn.QuadPart) *
        volume_data.BytesPerCluster;
    if (mft_offset == 0) {
        CloseHandle(volume);
        return false;
    }

    constexpr DWORD kChunkSize = 4 * 1024 * 1024;
    std::vector<BYTE> buffer(kChunkSize);
    uint64_t offset = 0;
    bool saw_record = false;
    bool complete = true;
    while (offset < valid_length) {
        const uint64_t remaining = valid_length - offset;
        const uint64_t wanted = std::min<uint64_t>(kChunkSize, remaining);
        const DWORD to_read = static_cast<DWORD>((wanted / record_size) * record_size);
        if (to_read == 0) {
            complete = false;
            break;
        }

        LARGE_INTEGER position{};
        position.QuadPart = static_cast<LONGLONG>(mft_offset + offset);
        if (!SetFilePointerEx(volume, position, nullptr, FILE_BEGIN)) {
            complete = false;
            break;
        }

        DWORD got = 0;
        if (!ReadFile(volume, buffer.data(), to_read, &got, nullptr) || got < record_size) {
            complete = false;
            break;
        }
        if (memcmp(buffer.data(), "FILE", 4) != 0) {
            complete = false;
            break;
        }

        const uint64_t records_in_chunk = got / record_size;
        for (uint64_t i = 0; i < records_in_chunk; ++i) {
            const uint64_t record_number = offset / record_size + i;
            if (record_number >= index.nodes.size()) break;
            BYTE* record = buffer.data() + i * record_size;
            if (memcmp(record, "FILE", 4) != 0) {
                complete = false;
                break;
            }
            Node node;
            if (ParseRecord(record, record_size, sector_size, node)) {
                index.nodes[static_cast<size_t>(record_number)] = node;
                saw_record = true;
            }
        }
        if (!complete) break;
        offset += records_in_chunk * record_size;
    }
    CloseHandle(volume);

    if (!complete || !saw_record || !index.nodes[0].used) return false;
    BuildChildren(index);
    return true;
}

std::shared_ptr<VolumeIndex> GetVolumeIndex(const std::wstring& root,
                                            const std::wstring& device) {
    const ULONGLONG now = GetTickCount64();
    {
        std::lock_guard<std::mutex> lock(Cache().mutex);
        const auto found = Cache().volumes.find(root);
        if (found != Cache().volumes.end() &&
            now - found->second->built_at < 30000) {
            return found->second;
        }
    }

    auto index = std::make_shared<VolumeIndex>();
    if (!ReadMft(device, *index)) return nullptr;
    index->built_at = now;

    std::lock_guard<std::mutex> lock(Cache().mutex);
    Cache().volumes[root] = index;
    return index;
}

std::optional<uint64_t> SubtreeSize(const VolumeIndex& index, uint64_t id) {
    if (id >= index.nodes.size() || !index.nodes[static_cast<size_t>(id)].used ||
        !index.nodes[static_cast<size_t>(id)].directory) {
        return std::nullopt;
    }

    std::vector<uint8_t> visited(index.nodes.size(), 0);
    std::vector<uint32_t> pending;
    pending.push_back(static_cast<uint32_t>(id));
    visited[static_cast<size_t>(id)] = 1;
    uint64_t total = 0;

    while (!pending.empty()) {
        const uint32_t current = pending.back();
        pending.pop_back();
        for (uint32_t child : index.children[current]) {
            if (child >= index.nodes.size() || visited[child]) continue;
            visited[child] = 1;
            const Node& node = index.nodes[child];
            if (!node.used || node.reparse) continue;
            if (node.directory) {
                pending.push_back(child);
            } else {
                total += node.size;
            }
        }
    }
    return total;
}

}  // namespace

std::optional<unsigned long long> MftFolderSize(const std::wstring& folder) {
    if (!IsElevated()) return std::nullopt;

    wchar_t root_buffer[MAX_PATH] = {};
    if (!GetVolumePathNameW(folder.c_str(), root_buffer, MAX_PATH)) return std::nullopt;
    const std::wstring root(root_buffer);
    const std::wstring device = DevicePath(root);
    if (device.empty()) return std::nullopt;

    const std::shared_ptr<VolumeIndex> index = GetVolumeIndex(root, device);
    if (!index) return std::nullopt;

    const std::optional<uint64_t> id = FileId(folder);
    if (!id) return std::nullopt;
    const std::optional<uint64_t> size = SubtreeSize(*index, *id);
    if (!size) return std::nullopt;
    return static_cast<unsigned long long>(*size);
}

void InvalidateMftCache() {
    std::lock_guard<std::mutex> lock(Cache().mutex);
    Cache().volumes.clear();
}
