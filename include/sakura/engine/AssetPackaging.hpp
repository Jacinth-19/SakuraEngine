#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sakura/anime/WickedAnimeSystems.hpp"
#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"

namespace sakura {

// Port of Wicked Engine's wi::Archive (16-byte Header, Thumbnail, RLE/LZ compression, FIFO << / >>, C++ Header export)
class Archive {
public:
    struct Header {
        std::uint64_t version = 104u;
        std::uint32_t thumbnailDataSize = 0u;
        std::uint32_t flags = 0u; // bit 0 = compressed
    };
    static_assert(sizeof(Header) == 16, "Wicked Archive Header must be 16 bytes");

    Archive();
    explicit Archive(const std::string& fileName, bool readMode = true);
    Archive(const std::uint8_t* rawBytes, std::size_t size);

    void setCompressionEnabled(bool enabled) noexcept;
    bool isCompressionEnabled() const noexcept { return (header_.flags & 1u) != 0u; }
    bool isReadMode() const noexcept { return readMode_; }
    bool isOpen() const noexcept { return isOpen_; }
    std::uint64_t getVersion() const noexcept { return header_.version; }
    std::size_t getPos() const noexcept { return pos_; }

    void setReadModeAndResetPos(bool isRead);
    void setThumbnailRGBA(const std::vector<std::uint8_t>& thumbBytes);
    const std::vector<std::uint8_t>& thumbnailBytes() const noexcept { return thumbnail_; }

    bool saveFile(const std::string& path) const;
    bool saveHeaderFile(const std::string& path, const std::string& symbolName) const;
    std::vector<std::uint8_t> serializeToBytes() const;

    Archive& operator<<(bool v);
    Archive& operator<<(std::uint32_t v);
    Archive& operator<<(std::uint64_t v);
    Archive& operator<<(int v);
    Archive& operator<<(float v);
    Archive& operator<<(const std::string& s);
    Archive& operator<<(Vec3 v);
    Archive& operator<<(Vec4 v);
    Archive& operator<<(const std::vector<std::uint8_t>& blob);

    Archive& operator>>(bool& v);
    Archive& operator>>(std::uint32_t& v);
    Archive& operator>>(std::uint64_t& v);
    Archive& operator>>(int& v);
    Archive& operator>>(float& v);
    Archive& operator>>(std::string& s);
    Archive& operator>>(Vec3& v);
    Archive& operator>>(Vec4& v);
    Archive& operator>>(std::vector<std::uint8_t>& blob);

private:
    void writeRaw(const void* ptr, std::size_t len);
    bool readRaw(void* ptr, std::size_t len);

    Header header_{};
    bool readMode_ = false;
    bool isOpen_ = true;
    std::size_t pos_ = 0u;
    std::vector<std::uint8_t> data_;
    std::vector<std::uint8_t> thumbnail_;
};

// Asset Importers (OBJ + Smooth-Normal Baking for Gapless Outlines, glTF 2.0 / GLB / VRM, PPM/BMP Textures)
struct ImportedGltfScene {
    bool valid = false;
    bool isBinaryGlb = false;
    std::vector<MeshData> meshes;
    std::vector<std::string> nodeNames;
    std::vector<std::string> animationNames;
    anime::VrmImportSummary vrmMeta;
};

class AssetImporter {
public:
    // Wavefront OBJ Importer + per-vertex averaged smooth normal baking into tangent/color for gapless anime outlines
    static bool importObjFromString(const std::string& objText, MeshData& outMesh, bool bakeSmoothOutlineNormals = true);
    static bool importObjFile(const std::string& path, MeshData& outMesh, bool bakeSmoothOutlineNormals = true);

    // glTF 2.0 (.gltf JSON & .glb binary container) + VRM 0.0 / 1.0 extension parser
    static ImportedGltfScene importGltfOrGlbMemory(const std::uint8_t* bytes, std::size_t size);
    static ImportedGltfScene importGltfOrGlbFile(const std::string& path);

    // Bake gapless averaged outline normals across UV/hard-edge seams into Vertex::tangent.xyz
    static void bakeGaplessOutlineSmoothNormals(MeshData& mesh);
};

// Project Settings & Standalone .sakupak Game Packager (modeled after Wicked ProjectCreatorWindow & ResourcePackager)
struct ProjectSettings {
    std::string projectName = "SakuraShrineChronicles";
    std::string companyName = "Sakura Studio";
    std::string version = "1.2.0";
    std::string startupScript = "scripts/SakuraStartup.lua";
    std::string startupScene = "scenes/SakuraShrineStage.sakuscene";
    std::string iconPath = "docs/renders/01_sakura_hero_showcase.png";
    std::string splashScreenPath = "docs/renders/03_sunset_wind_springbones_action.png";
    std::uint32_t defaultWidth = 1920u;
    std::uint32_t defaultHeight = 1080u;
    int defaultToneMapper = 1; // 0=ACES, 1=AgX, 2=Uchimura, 3=Uncharted2, 4=Reinhard, 5=Neutral
    bool enableValidation = false;
    bool compressPackage = true;
};

enum class AssetKind : std::uint32_t {
    Mesh = 0,
    Material,
    Animation,
    ShaderGraph,
    LuaScript,
    AudioWav,
    VrmCharacter,
    PackageArchive,
};

struct AssetRegistryEntry {
    std::string name;
    std::string virtualPath;
    AssetKind kind = AssetKind::Mesh;
    std::size_t sizeBytes = 0u;
    std::uint64_t hashFnv1a = 0u;
    std::vector<std::uint8_t> payload;
};

struct PackageManifestEntry {
    std::string virtualPath;
    AssetKind kind = AssetKind::Mesh;
    std::uint64_t uncompressedSize = 0u;
    std::uint64_t hashFnv1a = 0u;
};

// Read-side counterpart of PackageBuilder: opens a `.sakupak`, lists its table of contents
// and hands out verified payloads. Used by the runtime LiveUpdate mount table.
class PackageReader {
public:
    PackageReader();
    ~PackageReader();
    PackageReader(const PackageReader&) = delete;
    PackageReader& operator=(const PackageReader&) = delete;

    bool open(const std::string& pakPath);

    bool isOpen() const noexcept;
    const std::string& path() const noexcept;
    const ProjectSettings& settings() const noexcept;
    const std::vector<PackageManifestEntry>& entries() const noexcept;

    bool contains(const std::string& virtualPath) const;
    // Verifies the FNV-1a payload hash before handing bytes back.
    bool readAsset(const std::string& virtualPath, std::vector<std::uint8_t>& outBytes,
                   std::string* outError = nullptr) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class PackageBuilder {
public:
    static std::uint64_t fnv1a64(const void* data, std::size_t len) noexcept;

    void clear() { entries_.clear(); }
    void addAsset(const std::string& name, const std::string& virtualPath, AssetKind kind, std::vector<std::uint8_t> payload);
    void addTextAsset(const std::string& name, const std::string& virtualPath, AssetKind kind, const std::string& text);

    const std::vector<AssetRegistryEntry>& assets() const noexcept { return entries_; }

    // Bundles ProjectSettings + all registered assets into a compressed, hash-verified .sakupak Archive
    bool buildPackage(const ProjectSettings& settings, const std::string& outputPakPath, std::size_t* outBytesWritten = nullptr) const;
    static bool inspectPackage(const std::string& pakPath, ProjectSettings& outSettings, std::vector<PackageManifestEntry>& outManifest);

private:
    std::vector<AssetRegistryEntry> entries_;
};

} // namespace sakura
