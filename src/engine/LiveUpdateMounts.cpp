#include "sakura/engine/LiveUpdateMounts.hpp"

#include "sakura/engine/AssetPackaging.hpp"
#include "sakura/engine/Sha1.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace sakura {
namespace {

struct ManifestResource {
    std::string path;
    std::string hexDigest;
    std::uint64_t size = 0u;
};

struct ManifestInfo {
    bool parsed = false;
    std::string engineVersion;
    std::string mountName;
    int mountPriority = 0;
    bool verifyEngineVersion = true;
    std::vector<ManifestResource> resources;
};

// The manifest is JSON written by DefoldPlatformBundler; a tiny scanner is enough and
// avoids pulling a JSON dependency into the runtime for four fields.
std::string jsonStringAfter(const std::string& json, const std::string& key, std::size_t from = 0u) {
    const std::string needle = "\"" + key + "\"";
    std::size_t at = json.find(needle, from);
    if (at == std::string::npos) return {};
    at = json.find(':', at + needle.size());
    if (at == std::string::npos) return {};
    const std::size_t open = json.find('"', at);
    if (open == std::string::npos) return {};
    const std::size_t close = json.find('"', open + 1);
    if (close == std::string::npos) return {};
    return json.substr(open + 1, close - open - 1);
}

bool jsonBoolAfter(const std::string& json, const std::string& key, bool fallback) {
    const std::string needle = "\"" + key + "\"";
    const std::size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    const std::size_t colon = json.find(':', at + needle.size());
    if (colon == std::string::npos) return fallback;
    const std::size_t value = json.find_first_not_of(" \t\r\n", colon + 1);
    if (value == std::string::npos) return fallback;
    if (json.compare(value, 4, "true") == 0) return true;
    if (json.compare(value, 5, "false") == 0) return false;
    return fallback;
}

int jsonIntAfter(const std::string& json, const std::string& key, int fallback) {
    const std::string needle = "\"" + key + "\"";
    const std::size_t at = json.find(needle);
    if (at == std::string::npos) return fallback;
    const std::size_t colon = json.find(':', at + needle.size());
    if (colon == std::string::npos) return fallback;
    std::size_t value = json.find_first_not_of(" \t\r\n", colon + 1);
    if (value == std::string::npos) return fallback;
    int parsed = 0;
    bool any = false;
    while (value < json.size() && json[value] >= '0' && json[value] <= '9') {
        parsed = parsed * 10 + (json[value] - '0');
        any = true;
        ++value;
    }
    return any ? parsed : fallback;
}

ManifestInfo parseManifest(const std::string& path) {
    ManifestInfo info{};
    std::ifstream in(path);
    if (!in) return info;
    std::string json((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (json.empty()) return info;

    info.engineVersion = jsonStringAfter(json, "engine");
    info.mountName = jsonStringAfter(json, "name");
    info.mountPriority = jsonIntAfter(json, "priority", 0);
    info.verifyEngineVersion = jsonBoolAfter(json, "verifyEngineVersion", true);

    std::size_t at = 0u;
    while (true) {
        const std::size_t pathAt = json.find("\"path\"", at);
        if (pathAt == std::string::npos) break;
        ManifestResource res{};
        res.path = jsonStringAfter(json, "path", pathAt);
        const std::size_t digestAt = json.find("\"hexDigest\"", pathAt);
        if (digestAt != std::string::npos) res.hexDigest = jsonStringAfter(json, "hexDigest", digestAt);
        const std::size_t sizeAt = json.find("\"size\"", pathAt);
        if (sizeAt != std::string::npos) res.size = static_cast<std::uint64_t>(jsonIntAfter(json, "size", 0));
        if (!res.path.empty()) info.resources.push_back(res);
        at = pathAt + 8u;
    }
    info.parsed = true;
    return info;
}

std::string dirnameOf(const std::string& path) {
    const std::size_t slash = path.find_last_of("/\\");
    return (slash == std::string::npos) ? std::string(".") : path.substr(0, slash);
}

} // namespace

LiveUpdateMountTable::LiveUpdateMountTable() = default;
LiveUpdateMountTable::~LiveUpdateMountTable() = default;

void LiveUpdateMountTable::sortMounts() {
    std::stable_sort(mounts_.begin(), mounts_.end(), [](const Mount& a, const Mount& b) {
        if (a.info.priority != b.info.priority) return a.info.priority > b.info.priority;
        return a.info.name < b.info.name;
    });
}

const LiveUpdateMountTable::Mount* LiveUpdateMountTable::bestMountFor(const std::string& virtualPath) const {
    // mounts_ is kept in priority order, so the first owner is the winner.
    for (const Mount& mount : mounts_) {
        if (mount.archive && mount.archive->contains(virtualPath)) return &mount;
    }
    return nullptr;
}

MountResult LiveUpdateMountTable::addMount(const std::string& name, const std::string& archivePath,
                                           int priority, const MountOptions& options) {
    MountResult result{};
    result.info.name = name;
    result.info.archivePath = archivePath;
    result.info.priority = priority;

    if (name.empty()) {
        result.error = "mount name must not be empty";
        return result;
    }
    auto reader = std::make_unique<PackageReader>();
    if (!reader->open(archivePath)) {
        result.error = "cannot open archive: " + archivePath;
        return result;
    }

    // A sibling manifest is optional; when present it must agree with the archive contents.
    const std::string manifestPath = dirnameOf(archivePath) + "/liveupdate.game.dmanifest";
    const ManifestInfo manifest = parseManifest(manifestPath);
    if (manifest.parsed) {
        result.info.manifestPath = manifestPath;
        result.info.verifyEngineVersion = manifest.verifyEngineVersion && options.verifyEngineVersion;
        const std::string manifestVersion = manifest.engineVersion;
        if (!manifestVersion.empty()) {
            // "SakuraEngine 0.10.0" -> "0.10.0"
            const std::size_t space = manifestVersion.find_last_of(' ');
            result.info.engineVersion =
                (space == std::string::npos) ? manifestVersion : manifestVersion.substr(space + 1);
        }
        for (const ManifestResource& res : manifest.resources) {
            if (!reader->contains(res.path)) {
                result.error = "manifest lists a resource the archive does not contain: " + res.path;
                return result;
            }
            if (!res.hexDigest.empty()) {
                std::vector<std::uint8_t> bytes;
                std::string readError;
                if (reader->readAsset(res.path, bytes, &readError)) {
                    const std::string actual = sha1Hex(bytes.data(), bytes.size());
                    if (actual != res.hexDigest) {
                        result.error = "content digest mismatch for " + res.path + " (manifest " +
                                       res.hexDigest + ", archive " + actual + ")";
                        return result;
                    }
                }
            }
        }
    } else {
        // No published manifest: the archive header is the only version source, and the
        // runtime-side option decides whether that is enforced (Defold's default is yes).
        result.info.engineVersion = reader->settings().version;
        result.info.verifyEngineVersion = options.verifyEngineVersion;
    }

    if (result.info.engineVersion.empty()) result.info.engineVersion = reader->settings().version;
    result.info.engineVersionMatches =
        options.engineVersion.empty() || result.info.engineVersion.empty() ||
        result.info.engineVersion == options.engineVersion;

    if (result.info.verifyEngineVersion && !result.info.engineVersionMatches) {
        result.error = "engine version mismatch: archive was built for " + result.info.engineVersion +
                       ", running engine is " + options.engineVersion +
                       " (verifyEngineVersion=false skips this check)";
        return result;
    }

    result.info.resourceCount = reader->entries().size();
    result.info.priority = priority;

    // Re-adding a name replaces the previous mount (Defold: mounts are re-added every session).
    for (auto it = mounts_.begin(); it != mounts_.end(); ++it) {
        if (it->info.name == name) {
            mounts_.erase(it);
            break;
        }
    }
    mounts_.push_back(Mount{result.info, std::move(reader)});
    sortMounts();
    result.mounted = true;
    return result;
}

bool LiveUpdateMountTable::unmount(const std::string& name) {
    for (auto it = mounts_.begin(); it != mounts_.end(); ++it) {
        if (it->info.name == name) {
            mounts_.erase(it);
            return true;
        }
    }
    return false;
}

void LiveUpdateMountTable::unmountAll() { mounts_.clear(); }

std::vector<MountInfo> LiveUpdateMountTable::mounts() const {
    std::vector<MountInfo> out;
    out.reserve(mounts_.size());
    for (const Mount& mount : mounts_) out.push_back(mount.info);
    return out;
}

std::size_t LiveUpdateMountTable::mountedResourceCount() const {
    std::size_t total = 0u;
    for (const Mount& mount : mounts_) {
        if (mount.archive) total += mount.archive->entries().size();
    }
    return total;
}

bool LiveUpdateMountTable::readResource(const std::string& virtualPath, std::vector<std::uint8_t>& outBytes) const {
    const Mount* mount = bestMountFor(virtualPath);
    if (mount == nullptr) return false;
    return mount->archive->readAsset(virtualPath, outBytes, nullptr);
}

std::string LiveUpdateMountTable::resolveSource(const std::string& virtualPath) const {
    const Mount* mount = bestMountFor(virtualPath);
    return mount != nullptr ? mount->info.name : std::string{};
}

std::vector<std::string> LiveUpdateMountTable::visiblePaths() const {
    std::vector<std::string> paths;
    for (const Mount& mount : mounts_) {
        if (!mount.archive) continue;
        for (const PackageManifestEntry& entry : mount.archive->entries()) {
            if (std::find(paths.begin(), paths.end(), entry.virtualPath) == paths.end()) {
                paths.push_back(entry.virtualPath);
            }
        }
    }
    std::sort(paths.begin(), paths.end());
    return paths;
}

std::string LiveUpdateMountTable::report() const {
    std::ostringstream out;
    out << "LiveUpdate mounts: " << mounts_.size() << " | resources " << mountedResourceCount();
    for (const Mount& mount : mounts_) {
        out << "\n  [" << mount.info.priority << "] " << mount.info.name << " ("
            << mount.info.resourceCount << " resources, engine "
            << (mount.info.engineVersion.empty() ? "unknown" : mount.info.engineVersion)
            << (mount.info.verifyEngineVersion
                    ? (mount.info.engineVersionMatches ? ", version ok)" : ", VERSION MISMATCH)")
                    : ", version unchecked)");
    }
    return out.str();
}

} // namespace sakura
