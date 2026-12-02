#pragma once

#include <string>
#include <vector>

struct ReleaseAsset {
    std::wstring name;
    std::wstring url;
    std::wstring digest;
};

struct ReleaseCandidate {
    std::wstring version;
    std::vector<ReleaseAsset> assets;
    bool draft = false;
    bool prerelease = false;
};

struct UpdateSelection {
    bool success = false;
    bool available = false;
    std::wstring version;
    std::wstring url;
    std::wstring digest;
};

// Compare dotted numeric versions; leading non-numeric prefixes such as "v"
// are ignored. Missing components count as zero.
int CompareVersions(const std::wstring& a, const std::wstring& b);
bool IsNewerVersion(const std::wstring& candidate, const std::wstring& current);
bool IsInstallerAssetName(const std::wstring& name);

// Accepts exactly sha256:<64 hex characters> and returns lowercase hex.
bool ParseSha256Digest(const std::wstring& digest, std::wstring& hex);

UpdateSelection SelectUpdate(const std::vector<ReleaseCandidate>& releases,
                             const std::wstring& current_version,
                             const std::wstring& skipped_version);
