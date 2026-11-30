// SakuraEngine -- runtime LiveUpdate mount table.
//
// Defold mounts downloadable content with `liveupdate.add_mount(name, uri, priority)`:
// several archives can be active at once, the mount with the highest priority wins when
// two provide the same resource path, and mounts never survive a restart. This file is
// the SakuraEngine counterpart -- it consumes the `liveupdate.game.dmanifest` /
// `.sakupak` pair that `DefoldPlatformBundler` writes.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sakura {

// One resource entry inside a mounted archive.
struct MountedResource {
    std::string virtualPath;
    std::string hexDigestSha1;
    std::uint64_t sizeBytes = 0u;
    std::string sha1Hex;
};

struct MountInfo {
    std::string name;
    std::string archivePath;
    std::string manifestPath;
    std::string engineVersion;   // version recorded in the manifest / pak header
    int priority = 0;
    bool verifyEngineVersion = false;
    bool engineVersionMatches = false;
    std::size_t resourceCount = 0u;
};

struct MountOptions {
    bool verifyEngineVersion = true; // Defold attaches this check by default
    std::string engineVersion;       // running engine version, e.g. "0.10.0"
};

struct MountResult {
    bool mounted = false;
    std::string error;
    MountInfo info{};
};

class PackageReader;

// Session-only mount table. Copies are disabled: mounts own open archives.
class LiveUpdateMountTable {
public:
    LiveUpdateMountTable();
    ~LiveUpdateMountTable();

    LiveUpdateMountTable(const LiveUpdateMountTable&) = delete;
    LiveUpdateMountTable& operator=(const LiveUpdateMountTable&) = delete;

    // Opens `archivePath` (a `.sakupak` produced by PackageBuilder/DefoldPlatformBundler),
    // optionally cross-checks a sibling `liveupdate.game.dmanifest`. Re-mounting the same
    // name replaces the previous mount, exactly like re-adding a Defold mount.
    MountResult addMount(const std::string& name, const std::string& archivePath, int priority,
                         const MountOptions& options = {});
    bool unmount(const std::string& name);
    void unmountAll();

    // Highest priority first.
    std::vector<MountInfo> mounts() const;
    std::size_t mountedResourceCount() const;

    // Reads a resource, honouring mount priority. Returns false when no mount owns the path.
    bool readResource(const std::string& virtualPath, std::vector<std::uint8_t>& outBytes) const;
    // Name of the mount that would serve `virtualPath`, or an empty string.
    std::string resolveSource(const std::string& virtualPath) const;
    // Every resource path visible through the current mount stack (deduplicated, winner only).
    std::vector<std::string> visiblePaths() const;

    std::string report() const;

private:
    struct Mount {
        MountInfo info;
        std::unique_ptr<PackageReader> archive;
    };
    std::vector<Mount> mounts_;

    // Ordered by descending priority, then ascending name (deterministic).
    const Mount* bestMountFor(const std::string& virtualPath) const;
    void sortMounts();
};

} // namespace sakura
