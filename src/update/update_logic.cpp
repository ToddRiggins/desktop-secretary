#include "update/update_logic.h"

#include <algorithm>
#include <cwchar>
#include <vector>

namespace {

std::vector<int> VersionParts(const std::wstring& text) {
    std::vector<int> parts;
    const size_t first_digit = text.find_first_of(L"0123456789");
    if (first_digit == std::wstring::npos) return {0, 0, 0};

    int value = 0;
    bool in_number = false;
    for (size_t i = first_digit; i < text.size(); ++i) {
        const wchar_t c = text[i];
        if (c >= L'0' && c <= L'9') {
            value = value * 10 + (c - L'0');
            in_number = true;
        } else if (c == L'.') {
            if (in_number) {
                parts.push_back(value);
                value = 0;
                in_number = false;
            }
        } else {
            break;
        }
    }
    if (in_number) parts.push_back(value);
    while (parts.size() < 3) parts.push_back(0);
    return parts;
}

}  // namespace

int CompareVersions(const std::wstring& a, const std::wstring& b) {
    const std::vector<int> left = VersionParts(a);
    const std::vector<int> right = VersionParts(b);
    const size_t count = std::max(left.size(), right.size());
    for (size_t i = 0; i < count; ++i) {
        const int l = i < left.size() ? left[i] : 0;
        const int r = i < right.size() ? right[i] : 0;
        if (l != r) return l < r ? -1 : 1;
    }
    return 0;
}

bool IsNewerVersion(const std::wstring& candidate, const std::wstring& current) {
    return CompareVersions(candidate, current) > 0;
}

bool IsInstallerAssetName(const std::wstring& name) {
    constexpr wchar_t kPrefix[] = L"DesktopSecretary-Setup-";
    constexpr wchar_t kSuffix[] = L".exe";
    return name.rfind(kPrefix, 0) == 0 && name.size() > 4 &&
           name.compare(name.size() - 4, 4, kSuffix) == 0;
}

bool ParseSha256Digest(const std::wstring& digest, std::wstring& hex) {
    constexpr wchar_t kPrefix[] = L"sha256:";
    hex.clear();
    if (digest.rfind(kPrefix, 0) != 0) return false;
    const std::wstring value = digest.substr(7);
    if (value.size() != 64) return false;
    hex.reserve(value.size());
    for (wchar_t c : value) {
        if (c >= L'0' && c <= L'9') {
            hex.push_back(c);
        } else if (c >= L'a' && c <= L'f') {
            hex.push_back(c);
        } else if (c >= L'A' && c <= L'F') {
            hex.push_back(static_cast<wchar_t>(c - L'A' + L'a'));
        } else {
            hex.clear();
            return false;
        }
    }
    return true;
}

UpdateSelection SelectUpdate(const std::vector<ReleaseCandidate>& releases,
                             const std::wstring& current_version,
                             const std::wstring& skipped_version) {
    UpdateSelection result;
    result.success = true;
    for (const ReleaseCandidate& release : releases) {
        if (release.draft || release.prerelease) continue;
        if (!IsNewerVersion(release.version, current_version)) continue;
        if (!skipped_version.empty() && CompareVersions(release.version, skipped_version) == 0) {
            continue;
        }
        for (const ReleaseAsset& asset : release.assets) {
            std::wstring hex;
            if (!IsInstallerAssetName(asset.name) || asset.url.empty() ||
                !ParseSha256Digest(asset.digest, hex)) {
                continue;
            }
            result.available = true;
            result.version = release.version;
            result.url = asset.url;
            result.digest = asset.digest;
            return result;
        }
    }
    return result;
}
