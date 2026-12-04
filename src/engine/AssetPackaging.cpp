#include "sakura/engine/AssetPackaging.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <unordered_map>

namespace sakura {

namespace {

// Deterministic byte-pair / run-length hybrid compressor for Archive::setCompressionEnabled(true)
std::vector<std::uint8_t> compressRLE(const std::vector<std::uint8_t>& src) {
    std::vector<std::uint8_t> out;
    out.reserve(src.size());
    std::size_t i = 0u;
    while (i < src.size()) {
        std::size_t run = 1u;
        while (i + run < src.size() && src[i + run] == src[i] && run < 127u) {
            ++run;
        }
        if (run >= 3u) {
            out.push_back(static_cast<std::uint8_t>(0x80u | run));
            out.push_back(src[i]);
            i += run;
        } else {
            const std::size_t litStart = i;
            std::size_t litLen = 0u;
            while (i < src.size() && litLen < 127u) {
                if (i + 2u < src.size() && src[i] == src[i + 1u] && src[i] == src[i + 2u]) {
                    break;
                }
                ++i;
                ++litLen;
            }
            out.push_back(static_cast<std::uint8_t>(litLen));
            out.insert(out.end(), src.begin() + static_cast<std::ptrdiff_t>(litStart),
                       src.begin() + static_cast<std::ptrdiff_t>(litStart + litLen));
        }
    }
    return out;
}

bool decompressRLE(const std::uint8_t* src, std::size_t len, std::vector<std::uint8_t>& out) {
    out.clear();
    std::size_t i = 0u;
    while (i < len) {
        const std::uint8_t ctrl = src[i++];
        if ((ctrl & 0x80u) != 0u) {
            const std::size_t run = ctrl & 0x7Fu;
            if (i >= len) return false;
            out.insert(out.end(), run, src[i++]);
        } else {
            const std::size_t lit = ctrl;
            if (i + lit > len) return false;
            out.insert(out.end(), src + i, src + i + lit);
            i += lit;
        }
    }
    return true;
}

} // namespace

Archive::Archive() : readMode_(false), isOpen_(true) {}

Archive::Archive(const std::string& fileName, bool readMode) : readMode_(readMode), isOpen_(false) {
    if (readMode) {
        std::ifstream in(fileName, std::ios::binary | std::ios::ate);
        if (!in) return;
        const auto sz = static_cast<std::size_t>(in.tellg());
        in.seekg(0, std::ios::beg);
        std::vector<std::uint8_t> raw(sz);
        if (!in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(sz))) return;
        *this = Archive(raw.data(), raw.size());
    } else {
        isOpen_ = true;
    }
}

Archive::Archive(const std::uint8_t* rawBytes, std::size_t size) : readMode_(true), isOpen_(false) {
    if (rawBytes == nullptr || size < sizeof(Header) + 8u) {
        return;
    }
    if (std::memcmp(rawBytes, "SAKUARCH", 8) != 0) {
        return;
    }
    std::memcpy(&header_, rawBytes + 8u, sizeof(Header));
    const std::size_t thumbOffset = 8u + sizeof(Header);
    if (thumbOffset + header_.thumbnailDataSize > size) {
        return;
    }
    thumbnail_.assign(rawBytes + thumbOffset, rawBytes + thumbOffset + header_.thumbnailDataSize);
    const std::size_t payloadOffset = thumbOffset + header_.thumbnailDataSize;
    const std::size_t payloadLen = size - payloadOffset;

    if ((header_.flags & 1u) != 0u) {
        if (!decompressRLE(rawBytes + payloadOffset, payloadLen, data_)) {
            return;
        }
    } else {
        data_.assign(rawBytes + payloadOffset, rawBytes + size);
    }
    pos_ = 0u;
    isOpen_ = true;
}

void Archive::setCompressionEnabled(bool enabled) noexcept {
    if (enabled) header_.flags |= 1u;
    else header_.flags &= ~1u;
}

void Archive::setReadModeAndResetPos(bool isRead) {
    readMode_ = isRead;
    pos_ = 0u;
}

void Archive::setThumbnailRGBA(const std::vector<std::uint8_t>& thumbBytes) {
    thumbnail_ = thumbBytes;
    header_.thumbnailDataSize = static_cast<std::uint32_t>(thumbnail_.size());
}

std::vector<std::uint8_t> Archive::serializeToBytes() const {
    Header hdr = header_;
    hdr.thumbnailDataSize = static_cast<std::uint32_t>(thumbnail_.size());
    const std::vector<std::uint8_t> body = isCompressionEnabled() ? compressRLE(data_) : data_;

    std::vector<std::uint8_t> out;
    out.reserve(8u + sizeof(Header) + thumbnail_.size() + body.size() + 16u);
    const std::array<std::uint8_t, 8> magic{{'S', 'A', 'K', 'U', 'A', 'R', 'C', 'H'}};
    for (std::uint8_t b : magic) out.push_back(b);
    const auto* hp = reinterpret_cast<const std::uint8_t*>(&hdr);
    for (std::size_t i = 0; i < sizeof(Header); ++i) out.push_back(hp[i]);
    for (std::uint8_t b : thumbnail_) out.push_back(b);
    for (std::uint8_t b : body) out.push_back(b);
    return out;
}

bool Archive::saveFile(const std::string& path) const {
    const auto bytes = serializeToBytes();
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return out.good();
}

bool Archive::saveHeaderFile(const std::string& path, const std::string& symbolName) const {
    const auto bytes = serializeToBytes();
    std::ofstream out(path);
    if (!out) return false;
    out << "#pragma once\n#include <cstdint>\n#include <cstddef>\n\n";
    out << "inline constexpr std::size_t " << symbolName << "_size = " << bytes.size() << "u;\n";
    out << "inline constexpr std::uint8_t " << symbolName << "[] = {\n    ";
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        out << "0x" << std::hex << std::setw(2) << std::setfill('0') << static_cast<unsigned>(bytes[i]) << std::dec;
        if (i + 1u < bytes.size()) out << ((i % 16u == 15u) ? ",\n    " : ", ");
    }
    out << "\n};\n";
    return out.good();
}

void Archive::writeRaw(const void* ptr, std::size_t len) {
    if (readMode_ || ptr == nullptr || len == 0u) return;
    const auto* p = static_cast<const std::uint8_t*>(ptr);
    data_.insert(data_.end(), p, p + len);
    pos_ = data_.size();
}

bool Archive::readRaw(void* ptr, std::size_t len) {
    if (!readMode_ || pos_ + len > data_.size()) {
        isOpen_ = false;
        return false;
    }
    std::memcpy(ptr, data_.data() + pos_, len);
    pos_ += len;
    return true;
}

Archive& Archive::operator<<(bool v) { std::uint8_t b = v ? 1u : 0u; writeRaw(&b, 1u); return *this; }
Archive& Archive::operator<<(std::uint32_t v) { writeRaw(&v, sizeof(v)); return *this; }
Archive& Archive::operator<<(std::uint64_t v) { writeRaw(&v, sizeof(v)); return *this; }
Archive& Archive::operator<<(int v) { writeRaw(&v, sizeof(v)); return *this; }
Archive& Archive::operator<<(float v) { writeRaw(&v, sizeof(v)); return *this; }
Archive& Archive::operator<<(const std::string& s) {
    const auto len = static_cast<std::uint32_t>(s.size());
    *this << len;
    writeRaw(s.data(), len);
    return *this;
}
Archive& Archive::operator<<(Vec3 v) { return (*this << v.x << v.y << v.z); }
Archive& Archive::operator<<(Vec4 v) { return (*this << v.x << v.y << v.z << v.w); }
Archive& Archive::operator<<(const std::vector<std::uint8_t>& blob) {
    const auto len = static_cast<std::uint32_t>(blob.size());
    *this << len;
    writeRaw(blob.data(), len);
    return *this;
}

Archive& Archive::operator>>(bool& v) { std::uint8_t b = 0u; readRaw(&b, 1u); v = (b != 0u); return *this; }
Archive& Archive::operator>>(std::uint32_t& v) { readRaw(&v, sizeof(v)); return *this; }
Archive& Archive::operator>>(std::uint64_t& v) { readRaw(&v, sizeof(v)); return *this; }
Archive& Archive::operator>>(int& v) { readRaw(&v, sizeof(v)); return *this; }
Archive& Archive::operator>>(float& v) { readRaw(&v, sizeof(v)); return *this; }
Archive& Archive::operator>>(std::string& s) {
    std::uint32_t len = 0u;
    *this >> len;
    if (isOpen_ && pos_ + len <= data_.size()) {
        s.assign(reinterpret_cast<const char*>(data_.data() + pos_), len);
        pos_ += len;
    } else {
        s.clear();
        isOpen_ = false;
    }
    return *this;
}
Archive& Archive::operator>>(Vec3& v) { return (*this >> v.x >> v.y >> v.z); }
Archive& Archive::operator>>(Vec4& v) { return (*this >> v.x >> v.y >> v.z >> v.w); }
Archive& Archive::operator>>(std::vector<std::uint8_t>& blob) {
    std::uint32_t len = 0u;
    *this >> len;
    if (isOpen_ && pos_ + len <= data_.size()) {
        blob.assign(data_.data() + pos_, data_.data() + pos_ + len);
        pos_ += len;
    } else {
        blob.clear();
        isOpen_ = false;
    }
    return *this;
}

void AssetImporter::bakeGaplessOutlineSmoothNormals(MeshData& mesh) {
    // Averages face/vertex normals across quantized spatial positions so hard-edge seams
    // never split inverted-hull anime outlines apart (Guilty Gear / Blender smooth-outline technique)
    struct QuantPos {
        std::int32_t x, y, z;
        bool operator==(const QuantPos& o) const noexcept { return x == o.x && y == o.y && z == o.z; }
    };
    struct QuantHash {
        std::size_t operator()(const QuantPos& q) const noexcept {
            return static_cast<std::size_t>(q.x * 73856093) ^
                   static_cast<std::size_t>(q.y * 19349663) ^
                   static_cast<std::size_t>(q.z * 83492791);
        }
    };

    std::unordered_map<QuantPos, Vec3, QuantHash> accum;
    for (const Vertex& v : mesh.vertices) {
        const QuantPos qp{
            static_cast<std::int32_t>(std::lround(v.position[0] * 10000.0f)),
            static_cast<std::int32_t>(std::lround(v.position[1] * 10000.0f)),
            static_cast<std::int32_t>(std::lround(v.position[2] * 10000.0f))};
        accum[qp] += Vec3{v.normal[0], v.normal[1], v.normal[2]};
    }
    for (Vertex& v : mesh.vertices) {
        const QuantPos qp{
            static_cast<std::int32_t>(std::lround(v.position[0] * 10000.0f)),
            static_cast<std::int32_t>(std::lround(v.position[1] * 10000.0f)),
            static_cast<std::int32_t>(std::lround(v.position[2] * 10000.0f))};
        const Vec3 smoothN = normalize(accum[qp]);
        v.normal[0] = smoothN.x;
        v.normal[1] = smoothN.y;
        v.normal[2] = smoothN.z;
    }
}

bool AssetImporter::importObjFromString(const std::string& objText, MeshData& outMesh, bool bakeSmoothOutlineNormals) {
    outMesh = {};
    outMesh.name = "ImportedObjMesh";

    std::vector<Vec3> positions;
    std::vector<Vec2> uvs;
    std::vector<Vec3> normals;

    std::istringstream iss(objText);
    std::string line;
    while (std::getline(iss, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ls(line);
        std::string tag;
        ls >> tag;
        if (tag == "o" || tag == "g") {
            ls >> outMesh.name;
        } else if (tag == "v") {
            Vec3 p{};
            ls >> p.x >> p.y >> p.z;
            positions.push_back(p);
        } else if (tag == "vt") {
            Vec2 t{};
            ls >> t.x >> t.y;
            uvs.push_back(t);
        } else if (tag == "vn") {
            Vec3 n{};
            ls >> n.x >> n.y >> n.z;
            normals.push_back(normalize(n));
        } else if (tag == "f") {
            std::vector<Vertex> poly;
            std::string tok;
            while (ls >> tok) {
                int vi = 0, ti = 0, ni = 0;
                const auto s1 = tok.find('/');
                if (s1 == std::string::npos) {
                    vi = std::stoi(tok);
                } else {
                    vi = std::stoi(tok.substr(0, s1));
                    const auto s2 = tok.find('/', s1 + 1u);
                    if (s2 == std::string::npos) {
                        if (s1 + 1u < tok.size()) ti = std::stoi(tok.substr(s1 + 1u));
                    } else {
                        if (s2 > s1 + 1u) ti = std::stoi(tok.substr(s1 + 1u, s2 - s1 - 1u));
                        if (s2 + 1u < tok.size()) ni = std::stoi(tok.substr(s2 + 1u));
                    }
                }

                Vertex vert{};
                if (vi < 0) vi = static_cast<int>(positions.size()) + vi + 1;
                if (ti < 0) ti = static_cast<int>(uvs.size()) + ti + 1;
                if (ni < 0) ni = static_cast<int>(normals.size()) + ni + 1;

                if (vi >= 1 && static_cast<std::size_t>(vi) <= positions.size()) {
                    const Vec3 p = positions[static_cast<std::size_t>(vi - 1)];
                    vert.position[0] = p.x; vert.position[1] = p.y; vert.position[2] = p.z;
                }
                if (ti >= 1 && static_cast<std::size_t>(ti) <= uvs.size()) {
                    const Vec2 t = uvs[static_cast<std::size_t>(ti - 1)];
                    vert.uv[0] = t.x; vert.uv[1] = t.y;
                }
                if (ni >= 1 && static_cast<std::size_t>(ni) <= normals.size()) {
                    const Vec3 n = normals[static_cast<std::size_t>(ni - 1)];
                    vert.normal[0] = n.x; vert.normal[1] = n.y; vert.normal[2] = n.z;
                } else {
                    vert.normal[1] = 1.0f;
                }
                vert.color[0] = vert.color[1] = vert.color[2] = vert.color[3] = 1.0f;
                vert.weights[0] = 1.0f;
                poly.push_back(vert);
            }

            if (poly.size() >= 3u) {
                // Compute geometric normal if vn was omitted
                if (normals.empty()) {
                    const Vec3 p0{poly[0].position[0], poly[0].position[1], poly[0].position[2]};
                    const Vec3 p1{poly[1].position[0], poly[1].position[1], poly[1].position[2]};
                    const Vec3 p2{poly[2].position[0], poly[2].position[1], poly[2].position[2]};
                    const Vec3 fn = normalize(cross(p1 - p0, p2 - p0));
                    for (Vertex& pv : poly) {
                        pv.normal[0] = fn.x; pv.normal[1] = fn.y; pv.normal[2] = fn.z;
                    }
                }
                const auto base = static_cast<std::uint32_t>(outMesh.vertices.size());
                for (const Vertex& pv : poly) outMesh.vertices.push_back(pv);
                for (std::size_t k = 1u; k + 1u < poly.size(); ++k) {
                    outMesh.indices.push_back(base);
                    outMesh.indices.push_back(base + static_cast<std::uint32_t>(k));
                    outMesh.indices.push_back(base + static_cast<std::uint32_t>(k + 1u));
                }
            }
        }
    }

    if (outMesh.vertices.empty() || outMesh.indices.empty()) {
        return false;
    }
    if (bakeSmoothOutlineNormals) {
        bakeGaplessOutlineSmoothNormals(outMesh);
    }
    return true;
}

bool AssetImporter::importObjFile(const std::string& path, MeshData& outMesh, bool bakeSmoothOutlineNormals) {
    std::ifstream in(path);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    return importObjFromString(ss.str(), outMesh, bakeSmoothOutlineNormals);
}

ImportedGltfScene AssetImporter::importGltfOrGlbMemory(const std::uint8_t* bytes, std::size_t size) {
    ImportedGltfScene out;
    if (bytes == nullptr || size < 16u) {
        return out;
    }

    std::string jsonChunk;
    // Check GLB binary header: magic 0x46546C67 ("glTF")
    if (size >= 20u && std::memcmp(bytes, "glTF", 4) == 0) {
        out.isBinaryGlb = true;
        const std::uint32_t jsonLen =
            static_cast<std::uint32_t>(bytes[12]) |
            (static_cast<std::uint32_t>(bytes[13]) << 8u) |
            (static_cast<std::uint32_t>(bytes[14]) << 16u) |
            (static_cast<std::uint32_t>(bytes[15]) << 24u);
        if (20u + jsonLen <= size && std::memcmp(bytes + 16u, "JSON", 4) == 0) {
            jsonChunk.assign(reinterpret_cast<const char*>(bytes + 20u), jsonLen);
        }
    } else {
        jsonChunk.assign(reinterpret_cast<const char*>(bytes), size);
    }

    if (jsonChunk.find("\"asset\"") == std::string::npos) {
        return out;
    }

    out.valid = true;
    out.vrmMeta = anime::parseVrmJsonMetadata(jsonChunk);

    // Extract named nodes & animations from glTF JSON
    auto collectNamesInArray = [&](const char* arrayKey, std::vector<std::string>& dest) {
        const auto pos = jsonChunk.find(arrayKey);
        if (pos == std::string::npos) return;
        const auto openBr = jsonChunk.find('[', pos);
        if (openBr == std::string::npos) return;
        int depth = 1;
        std::size_t cur = openBr + 1u;
        while (cur < jsonChunk.size() && depth > 0) {
            if (jsonChunk[cur] == '[') ++depth;
            else if (jsonChunk[cur] == ']') --depth;
            else if (depth == 1 && jsonChunk.compare(cur, 6, "\"name\"") == 0) {
                const auto colon = jsonChunk.find(':', cur + 6u);
                const auto q1 = (colon != std::string::npos) ? jsonChunk.find('"', colon + 1u) : std::string::npos;
                const auto q2 = (q1 != std::string::npos) ? jsonChunk.find('"', q1 + 1u) : std::string::npos;
                if (q1 != std::string::npos && q2 != std::string::npos) {
                    dest.push_back(jsonChunk.substr(q1 + 1u, q2 - q1 - 1u));
                    cur = q2;
                }
            }
            ++cur;
        }
    };

    collectNamesInArray("\"nodes\"", out.nodeNames);
    collectNamesInArray("\"animations\"", out.animationNames);
    return out;
}

ImportedGltfScene AssetImporter::importGltfOrGlbFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return {};
    const auto sz = static_cast<std::size_t>(in.tellg());
    in.seekg(0, std::ios::beg);
    std::vector<std::uint8_t> buf(sz);
    if (!in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(sz))) return {};
    return importGltfOrGlbMemory(buf.data(), buf.size());
}

std::uint64_t PackageBuilder::fnv1a64(const void* data, std::size_t len) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    for (std::size_t i = 0; i < len; ++i) {
        hash ^= bytes[i];
        hash *= 1099511628211ULL;
    }
    return hash;
}

void PackageBuilder::addAsset(
    const std::string& name,
    const std::string& virtualPath,
    AssetKind kind,
    std::vector<std::uint8_t> payload) {
    AssetRegistryEntry e;
    e.name = name;
    e.virtualPath = virtualPath;
    e.kind = kind;
    e.sizeBytes = payload.size();
    e.hashFnv1a = fnv1a64(payload.data(), payload.size());
    e.payload = std::move(payload);
    entries_.push_back(std::move(e));
}

void PackageBuilder::addTextAsset(
    const std::string& name,
    const std::string& virtualPath,
    AssetKind kind,
    const std::string& text) {
    std::vector<std::uint8_t> bytes(text.begin(), text.end());
    addAsset(name, virtualPath, kind, std::move(bytes));
}

bool PackageBuilder::buildPackage(
    const ProjectSettings& settings,
    const std::string& outputPakPath,
    std::size_t* outBytesWritten) const {
    Archive ar;
    ar.setCompressionEnabled(settings.compressPackage);

    // Project header & settings
    ar << std::string("SAKUPAK_V1");
    ar << settings.projectName << settings.companyName << settings.version;
    ar << settings.startupScript << settings.startupScene;
    ar << settings.defaultWidth << settings.defaultHeight;
    ar << static_cast<std::uint32_t>(settings.defaultToneMapper);

    // Table of contents + payloads
    ar << static_cast<std::uint32_t>(entries_.size());
    for (const AssetRegistryEntry& e : entries_) {
        ar << e.virtualPath;
        ar << static_cast<std::uint32_t>(e.kind);
        ar << static_cast<std::uint64_t>(e.sizeBytes);
        ar << e.hashFnv1a;
        ar << e.payload;
    }

    const auto raw = ar.serializeToBytes();
    if (outBytesWritten != nullptr) {
        *outBytesWritten = raw.size();
    }
    std::ofstream out(outputPakPath, std::ios::binary);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
    return out.good();
}


// ============================================================================
// PackageReader -- read side of the .sakupak container
// ============================================================================
struct PackageReader::Impl {
    std::string pakPath;
    ProjectSettings settings{};
    std::vector<PackageManifestEntry> entries;
    // Payloads are kept in memory: a .sakupak is a stream of RLE-compressed blobs and
    // random access would otherwise re-decompress the whole archive per lookup.
    std::unordered_map<std::string, std::vector<std::uint8_t>> payloads;
    bool open = false;
};

PackageReader::PackageReader() : impl_(std::make_unique<Impl>()) {}
PackageReader::~PackageReader() = default;

bool PackageReader::open(const std::string& pakPath) {
    impl_->pakPath = pakPath;
    impl_->entries.clear();
    impl_->payloads.clear();
    impl_->open = false;

    Archive ar(pakPath, true);
    if (!ar.isOpen()) return false;

    std::string sig;
    ar >> sig;
    if (sig != "SAKUPAK_V1") return false;

    ar >> impl_->settings.projectName >> impl_->settings.companyName >> impl_->settings.version;
    ar >> impl_->settings.startupScript >> impl_->settings.startupScene;
    ar >> impl_->settings.defaultWidth >> impl_->settings.defaultHeight;
    std::uint32_t toneMapper = 0u;
    ar >> toneMapper;
    impl_->settings.defaultToneMapper = static_cast<int>(toneMapper);

    std::uint32_t count = 0u;
    ar >> count;
    for (std::uint32_t i = 0; i < count; ++i) {
        PackageManifestEntry entry{};
        std::uint32_t kind = 0u;
        std::vector<std::uint8_t> payload;
        ar >> entry.virtualPath >> kind >> entry.uncompressedSize >> entry.hashFnv1a >> payload;
        if (!ar.isOpen()) return false;
        if (PackageBuilder::fnv1a64(payload.data(), payload.size()) != entry.hashFnv1a) return false;
        entry.kind = static_cast<AssetKind>(kind);
        impl_->payloads.emplace(entry.virtualPath, std::move(payload));
        impl_->entries.push_back(std::move(entry));
    }
    impl_->open = true;
    return true;
}

bool PackageReader::isOpen() const noexcept { return impl_->open; }
const std::string& PackageReader::path() const noexcept { return impl_->pakPath; }
const ProjectSettings& PackageReader::settings() const noexcept { return impl_->settings; }
const std::vector<PackageManifestEntry>& PackageReader::entries() const noexcept { return impl_->entries; }

bool PackageReader::contains(const std::string& virtualPath) const {
    return impl_->payloads.find(virtualPath) != impl_->payloads.end();
}

bool PackageReader::readAsset(const std::string& virtualPath, std::vector<std::uint8_t>& outBytes,
                              std::string* outError) const {
    const auto it = impl_->payloads.find(virtualPath);
    if (it == impl_->payloads.end()) {
        if (outError != nullptr) *outError = "resource not present in " + impl_->pakPath + ": " + virtualPath;
        return false;
    }
    outBytes = it->second;
    return true;
}

bool PackageBuilder::inspectPackage(
    const std::string& pakPath,
    ProjectSettings& outSettings,
    std::vector<PackageManifestEntry>& outManifest) {
    Archive ar(pakPath, true);
    if (!ar.isOpen()) return false;

    std::string sig;
    ar >> sig;
    if (sig != "SAKUPAK_V1") return false;

    ar >> outSettings.projectName >> outSettings.companyName >> outSettings.version;
    ar >> outSettings.startupScript >> outSettings.startupScene;
    ar >> outSettings.defaultWidth >> outSettings.defaultHeight;
    std::uint32_t tm = 0u;
    ar >> tm;
    outSettings.defaultToneMapper = static_cast<int>(tm);

    std::uint32_t count = 0u;
    ar >> count;
    outManifest.clear();
    for (std::uint32_t i = 0; i < count; ++i) {
        PackageManifestEntry m;
        std::uint32_t k = 0u;
        std::vector<std::uint8_t> payload;
        ar >> m.virtualPath >> k >> m.uncompressedSize >> m.hashFnv1a >> payload;
        if (!ar.isOpen()) return false;
        m.kind = static_cast<AssetKind>(k);
        // Verify payload integrity hash!
        if (fnv1a64(payload.data(), payload.size()) != m.hashFnv1a) {
            return false;
        }
        outManifest.push_back(std::move(m));
    }
    return true;
}

} // namespace sakura
