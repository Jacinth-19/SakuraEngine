#include "sakura/engine/BinaryContainerWriter.hpp"

#include "sakura/engine/SmtpMailTransport.hpp" // smtpBase64Encode: SHA-256 digests are base64 in JAR signing

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace sakura {
namespace {

void put16(std::vector<std::uint8_t>& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
}

void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFF));
}

void patch32(std::vector<std::uint8_t>& out, std::size_t at, std::uint32_t v) {
    out[at + 0] = static_cast<std::uint8_t>(v & 0xFF);
    out[at + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
    out[at + 2] = static_cast<std::uint8_t>((v >> 16) & 0xFF);
    out[at + 3] = static_cast<std::uint8_t>((v >> 24) & 0xFF);
}

std::uint32_t read32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

std::uint16_t read16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

std::vector<std::uint8_t> readWholeFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

bool writeWholeFile(const std::string& path, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(out);
}

std::string shellQuote(const std::string& s) {
    std::string quoted = "'";
    for (char c : s) {
        if (c == '\'') quoted += "'\\''";
        else quoted += c;
    }
    quoted += "'";
    return quoted;
}

// SHA-256 through the openssl CLI (no OpenSSL headers in this build image).
bool sha256Digest(const std::vector<std::uint8_t>& bytes, std::vector<std::uint8_t>& digest, std::string& error) {
    if (!opensslCliAvailable()) {
        error = "openssl CLI unavailable: cannot compute SHA-256 digests";
        return false;
    }
    const auto tmp = std::filesystem::temp_directory_path();
    const std::string inPath = (tmp / "sakura_jar_in.bin").string();
    const std::string outPath = (tmp / "sakura_jar_digest.bin").string();
    if (!writeWholeFile(inPath, bytes)) {
        error = "cannot stage digest input";
        return false;
    }
    const std::string cmd = "openssl dgst -sha256 -binary -out " + shellQuote(outPath) + " " + shellQuote(inPath) + " >/dev/null 2>&1";
    if (std::system(cmd.c_str()) != 0) {
        error = "openssl dgst failed";
        return false;
    }
    digest = readWholeFile(outPath);
    std::filesystem::remove(inPath);
    std::filesystem::remove(outPath);
    if (digest.size() != 32u) {
        error = "openssl dgst produced an unexpected digest length";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Minimal ZIP reader (stored + deflated entries) for the signing pass.
// ---------------------------------------------------------------------------
struct ZipReadEntry {
    std::string name;
    std::vector<std::uint8_t> data;
};

bool readZipArchive(const std::string& path, std::vector<ZipReadEntry>& entries, std::string& error) {
    const std::vector<std::uint8_t> raw = readWholeFile(path);
    if (raw.size() < 22u) {
        error = "file too small to be a ZIP archive";
        return false;
    }
    const std::uint8_t* data = raw.data();
    std::size_t eocd = raw.size();
    for (std::size_t i = raw.size() - 22u + 1u; i-- > 0;) {
        if (read32(data + i) == 0x06054b50u) {
            eocd = i;
            break;
        }
    }
    if (eocd >= raw.size()) {
        error = "EOCD record not found";
        return false;
    }
    const std::uint16_t count = read16(data + eocd + 10);
    std::uint32_t cursor = read32(data + eocd + 16);
    for (std::uint16_t i = 0; i < count; ++i) {
        if (cursor + 46u > raw.size() || read32(data + cursor) != 0x02014b50u) {
            error = "corrupt central directory";
            return false;
        }
        const std::uint16_t method = read16(data + cursor + 10);
        const std::uint32_t crc = read32(data + cursor + 16);
        const std::uint32_t compSize = read32(data + cursor + 20);
        const std::uint32_t uncompSize = read32(data + cursor + 24);
        const std::uint16_t nameLen = read16(data + cursor + 28);
        const std::uint16_t extraLen = read16(data + cursor + 30);
        const std::uint16_t commentLen = read16(data + cursor + 32);
        const std::uint32_t localOffset = read32(data + cursor + 42);
        const std::string name(reinterpret_cast<const char*>(data + cursor + 46), nameLen);
        cursor += 46u + nameLen + extraLen + commentLen;

        if (localOffset + 30u > raw.size() || read32(data + localOffset) != 0x04034b50u) {
            error = "corrupt local header for " + name;
            return false;
        }
        const std::uint16_t localNameLen = read16(data + localOffset + 26);
        const std::uint16_t localExtraLen = read16(data + localOffset + 28);
        const std::size_t payloadAt = localOffset + 30u + localNameLen + localExtraLen;
        if (payloadAt + compSize > raw.size()) {
            error = "entry payload out of range: " + name;
            return false;
        }
        ZipReadEntry entry{};
        entry.name = name;
        if (method == 0u) {
            entry.data.assign(data + payloadAt, data + payloadAt + compSize);
        } else if (method == 8u) {
            // Our writer only stores, so a deflated entry means an externally produced
            // APK. Inflating would need zlib, so report it instead of corrupting it.
            error = "deflated entry '" + name + "' cannot be re-signed by this store-only writer";
            return false;
        } else {
            error = "unsupported compression method " + std::to_string(method) + " for " + name;
            return false;
        }
        (void)crc;
        (void)uncompSize;
        entries.push_back(std::move(entry));
    }
    return true;
}

// ---------------------------------------------------------------------------
// AXML helpers
// ---------------------------------------------------------------------------
class AxmlBuilder {
public:
    explicit AxmlBuilder(const AxmlElement& root) : root_(root) {}

    std::vector<std::uint8_t> build() {
        collectStrings();
        std::vector<std::uint8_t> out;
        // Placeholder for the top-level XML chunk header.
        put16(out, 0x0003); // RES_XML_TYPE
        put16(out, 8);      // header size
        put32(out, 0);      // total size, patched later

        appendStringPool(out);
        appendResourceMap(out);
        appendNamespaceStart(out);
        appendElement(out, root_);
        appendNamespaceEnd(out);
        patch32(out, 4, static_cast<std::uint32_t>(out.size()));
        return out;
    }

private:
    int indexOf(const std::string& s) {
        auto it = stringIndex_.find(s);
        if (it != stringIndex_.end()) return it->second;
        const int idx = static_cast<int>(strings_.size());
        strings_.push_back(s);
        stringIndex_[s] = idx;
        return idx;
    }

    void collectAttributes(const AxmlElement& el) {
        for (const auto& attr : el.attributes) attrResourceIds_.push_back(attr.resourceId);
        for (const auto& child : el.children) collectAttributes(child);
    }

    void collectStrings() {
        strings_.clear();
        stringIndex_.clear();
        indexOf(""); // index 0 is conventionally empty
        indexOf(AndroidBinaryXml::kAndroidNamespacePrefix);
        indexOf(AndroidBinaryXml::kAndroidNamespaceUri);
        collectAttributes(root_);
        // Two passes: register element/attribute names and string values, then the ids.
        registerElement(root_);
    }

    void registerElement(const AxmlElement& el) {
        allElements_.push_back(&el);
        indexOf(el.name);
        for (const auto& attr : el.attributes) {
            indexOf(attr.name);
            if (attr.type == AxmlValueType::String) indexOf(attr.stringValue);
        }
        for (const auto& child : el.children) registerElement(child);
    }

    void appendStringPool(std::vector<std::uint8_t>& out) {
        const std::uint32_t count = static_cast<std::uint32_t>(strings_.size());
        const std::size_t chunkStart = out.size();
        put16(out, 0x0001); // RES_STRING_POOL_TYPE
        put16(out, 28);     // header size
        put32(out, 0);      // chunk size, patched
        put32(out, count);
        put32(out, 0);      // style count
        put32(out, 0x00000100); // UTF-8 flag
        put32(out, 28 + count * 4); // stringsStart (styles are absent)
        put32(out, 0);      // stylesStart

        std::vector<std::uint8_t> data;
        std::vector<std::uint32_t> offsets;
        offsets.reserve(count);
        for (const auto& s : strings_) {
            offsets.push_back(static_cast<std::uint32_t>(data.size()));
            // UTF-8 pool entries carry the UTF-16 length, then the UTF-8 byte length.
            const auto encodeLen = [&data](std::size_t len) {
                if (len > 0x7Fu) {
                    data.push_back(static_cast<std::uint8_t>(0x80u | ((len >> 8) & 0x7Fu)));
                    data.push_back(static_cast<std::uint8_t>(len & 0xFFu));
                } else {
                    data.push_back(static_cast<std::uint8_t>(len));
                }
            };
            encodeLen(s.size()); // ASCII-only manifests: UTF-16 length == byte length
            encodeLen(s.size());
            data.insert(data.end(), s.begin(), s.end());
            data.push_back(0u);
        }
        for (std::uint32_t off : offsets) put32(out, off);
        out.insert(out.end(), data.begin(), data.end());
        while ((out.size() - chunkStart) % 4u != 0u) out.push_back(0u);
        patch32(out, chunkStart + 4, static_cast<std::uint32_t>(out.size() - chunkStart));
    }

    void appendResourceMap(std::vector<std::uint8_t>& out) {
        const std::size_t chunkStart = out.size();
        put16(out, 0x0180); // RES_XML_RESOURCE_MAP_TYPE
        put16(out, 8);
        put32(out, 0);
        // Android resolves an attribute's resource id by indexing this array with the
        // attribute *name string index*, so the array is padded to the pool size.
        std::map<int, std::uint32_t> byIndex;
        for (const auto& el : allElements_) {
            for (const auto& attr : el->attributes) {
                if (attr.resourceId == 0u) continue;
                byIndex[indexOf(attr.name)] = attr.resourceId;
            }
        }
        for (std::uint32_t i = 0; i < strings_.size(); ++i) {
            const auto it = byIndex.find(static_cast<int>(i));
            put32(out, it == byIndex.end() ? 0u : it->second);
        }
        patch32(out, chunkStart + 4, static_cast<std::uint32_t>(out.size() - chunkStart));
    }

    void appendNamespaceStart(std::vector<std::uint8_t>& out) {
        put16(out, 0x0100); // RES_XML_START_NAMESPACE_TYPE
        put16(out, 16);
        put32(out, 24);
        put32(out, 1);  // line number
        put32(out, 0xFFFFFFFFu); // comment
        put32(out, static_cast<std::uint32_t>(indexOf(AndroidBinaryXml::kAndroidNamespacePrefix)));
        put32(out, static_cast<std::uint32_t>(indexOf(AndroidBinaryXml::kAndroidNamespaceUri)));
    }

    void appendNamespaceEnd(std::vector<std::uint8_t>& out) {
        put16(out, 0x0101); // RES_XML_END_NAMESPACE_TYPE
        put16(out, 16);
        put32(out, 24);
        put32(out, 1);
        put32(out, 0xFFFFFFFFu);
        put32(out, static_cast<std::uint32_t>(indexOf(AndroidBinaryXml::kAndroidNamespacePrefix)));
        put32(out, static_cast<std::uint32_t>(indexOf(AndroidBinaryXml::kAndroidNamespaceUri)));
    }

    void appendElement(std::vector<std::uint8_t>& out, const AxmlElement& el) {
        std::vector<AxmlAttribute> attrs = el.attributes;
        std::stable_sort(attrs.begin(), attrs.end(), [](const AxmlAttribute& a, const AxmlAttribute& b) {
            return a.resourceId < b.resourceId;
        });

        const std::size_t chunkStart = out.size();
        put16(out, 0x0102); // RES_XML_START_ELEMENT_TYPE
        put16(out, 16);
        put32(out, 0); // patched
        put32(out, 1); // line
        put32(out, 0xFFFFFFFFu); // comment
        put32(out, 0xFFFFFFFFu); // ns (elements are unprefixed)
        put32(out, static_cast<std::uint32_t>(indexOf(el.name)));
        put16(out, 20); // attributeStart
        put16(out, 20); // attributeSize
        put16(out, static_cast<std::uint16_t>(attrs.size()));
        put16(out, 0); // idIndex
        put16(out, 0); // classIndex
        put16(out, 0); // styleIndex
        for (const auto& attr : attrs) {
            const std::uint32_t nsIdx = attr.inAndroidNamespace
                ? static_cast<std::uint32_t>(indexOf(AndroidBinaryXml::kAndroidNamespaceUri))
                : 0xFFFFFFFFu;
            put32(out, nsIdx);
            put32(out, static_cast<std::uint32_t>(indexOf(attr.name)));
            if (attr.type == AxmlValueType::String) {
                put32(out, static_cast<std::uint32_t>(indexOf(attr.stringValue)));
            } else {
                put32(out, 0xFFFFFFFFu);
            }
            put16(out, 8); // Res_value size
            out.push_back(0u); // res0
            switch (attr.type) {
            case AxmlValueType::String:    out.push_back(0x03u); break;
            case AxmlValueType::IntDec:    out.push_back(0x10u); break;
            case AxmlValueType::Boolean:   out.push_back(0x12u); break;
            case AxmlValueType::Reference: out.push_back(0x01u); break;
            }
            if (attr.type == AxmlValueType::String) {
                put32(out, static_cast<std::uint32_t>(indexOf(attr.stringValue)));
            } else {
                put32(out, static_cast<std::uint32_t>(attr.intValue));
            }
        }
        patch32(out, chunkStart + 4, static_cast<std::uint32_t>(out.size() - chunkStart));

        for (const auto& child : el.children) appendElement(out, child);

        const std::size_t endStart = out.size();
        put16(out, 0x0103); // RES_XML_END_ELEMENT_TYPE
        put16(out, 16);
        put32(out, 24);
        put32(out, 1);
        put32(out, 0xFFFFFFFFu);
        put32(out, 0xFFFFFFFFu); // ns
        put32(out, static_cast<std::uint32_t>(indexOf(el.name)));
        (void)endStart;
    }

    const AxmlElement& root_;
    std::vector<std::string> strings_{};
    std::map<std::string, int> stringIndex_{};
    std::vector<std::uint32_t> attrResourceIds_{};
    std::vector<const AxmlElement*> allElements_{};
};

void flattenElements(const AxmlElement& el, std::vector<const AxmlElement*>& out) {
    out.push_back(&el);
    for (const auto& child : el.children) flattenElements(child, out);
}

std::string sanitizeEntryName(std::string name) {
    std::replace(name.begin(), name.end(), '\\', '/');
    while (!name.empty() && name.front() == '/') name.erase(name.begin());
    return name;
}

} // namespace

// ============================================================================
// ZipArchiveWriter
// ============================================================================
std::uint32_t ZipArchiveWriter::crc32(const std::uint8_t* data, std::size_t size) {
    static std::uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (std::uint32_t i = 0; i < 256u; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    std::uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

void ZipArchiveWriter::addEntry(const std::string& entryName, std::vector<std::uint8_t> bytes) {
    Entry entry{};
    entry.name = sanitizeEntryName(entryName);
    entry.crc = crc32(bytes.data(), bytes.size());
    entry.data = std::move(bytes);
    totalPayload_ += entry.data.size();
    entryNames_.push_back(entry.name);
    entries_.push_back(std::move(entry));
}

void ZipArchiveWriter::addFileFromDisk(const std::string& entryName, const std::string& sourcePath, bool& readOk) {
    std::vector<std::uint8_t> bytes = readWholeFile(sourcePath);
    readOk = !bytes.empty();
    if (readOk) addEntry(entryName, std::move(bytes));
}

void ZipArchiveWriter::addTextEntry(const std::string& entryName, const std::string& text) {
    addEntry(entryName, std::vector<std::uint8_t>(text.begin(), text.end()));
}

bool ZipArchiveWriter::hasEntry(const std::string& entryName) const {
    const std::string wanted = sanitizeEntryName(entryName);
    return std::any_of(entries_.begin(), entries_.end(),
                       [&](const Entry& e) { return e.name == wanted; });
}

bool ZipArchiveWriter::writeTo(const std::string& outputPath, std::string& error) const {
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(totalPayload_) + entries_.size() * 128u + 64u);

    // Fixed DOS timestamp (2026-01-01 00:00:00) keeps bundles byte-reproducible.
    const std::uint16_t dosTime = 0u;
    const std::uint16_t dosDate = static_cast<std::uint16_t>(((2026 - 1980) << 9) | (1 << 5) | 1);

    std::vector<std::uint32_t> offsets;
    offsets.reserve(entries_.size());
    for (const auto& e : entries_) {
        offsets.push_back(static_cast<std::uint32_t>(out.size()));
        put32(out, 0x04034b50u);
        put16(out, 20);          // version needed
        put16(out, 0x0800);      // UTF-8 names
        put16(out, 0);           // stored
        put16(out, dosTime);
        put16(out, dosDate);
        put32(out, e.crc);
        put32(out, static_cast<std::uint32_t>(e.data.size()));
        put32(out, static_cast<std::uint32_t>(e.data.size()));
        put16(out, static_cast<std::uint16_t>(e.name.size()));
        put16(out, 0); // extra
        out.insert(out.end(), e.name.begin(), e.name.end());
        out.insert(out.end(), e.data.begin(), e.data.end());
    }

    const std::uint32_t centralStart = static_cast<std::uint32_t>(out.size());
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        put32(out, 0x02014b50u);
        put16(out, 20); // version made by
        put16(out, 20); // version needed
        put16(out, 0x0800);
        put16(out, 0);
        put16(out, dosTime);
        put16(out, dosDate);
        put32(out, e.crc);
        put32(out, static_cast<std::uint32_t>(e.data.size()));
        put32(out, static_cast<std::uint32_t>(e.data.size()));
        put16(out, static_cast<std::uint16_t>(e.name.size()));
        put16(out, 0); // extra
        put16(out, 0); // comment
        put16(out, 0); // disk
        put16(out, 0); // internal attrs
        put32(out, 0); // external attrs
        put32(out, offsets[i]);
        out.insert(out.end(), e.name.begin(), e.name.end());
    }
    const std::uint32_t centralSize = static_cast<std::uint32_t>(out.size()) - centralStart;

    put32(out, 0x06054b50u);
    put16(out, 0);
    put16(out, 0);
    put16(out, static_cast<std::uint16_t>(entries_.size()));
    put16(out, static_cast<std::uint16_t>(entries_.size()));
    put32(out, centralSize);
    put32(out, centralStart);
    put16(out, 0);

    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(outputPath).parent_path(), ec);
    if (!writeWholeFile(outputPath, out)) {
        error = "cannot write archive: " + outputPath;
        return false;
    }
    return true;
}

// ============================================================================
// AndroidBinaryXml
// ============================================================================
std::vector<std::uint8_t> AndroidBinaryXml::serialize(const AxmlElement& root) {
    AxmlBuilder builder(root);
    return builder.build();
}

bool AndroidBinaryXml::validate(const std::vector<std::uint8_t>& axml, std::string& error) {
    if (axml.size() < 8u) {
        error = "AXML too small";
        return false;
    }
    if (read16(axml.data()) != 0x0003u) {
        error = "missing RES_XML header";
        return false;
    }
    if (read32(axml.data() + 4) != axml.size()) {
        error = "header size does not match buffer length";
        return false;
    }
    std::size_t cursor = read16(axml.data() + 2);
    int depth = 0;
    bool sawStringPool = false;
    while (cursor + 8u <= axml.size()) {
        const std::uint16_t type = read16(axml.data() + cursor);
        const std::uint16_t headerSize = read16(axml.data() + cursor + 2);
        const std::uint32_t size = read32(axml.data() + cursor + 4);
        if (size == 0u || cursor + size > axml.size()) {
            error = "chunk overruns buffer at offset " + std::to_string(cursor);
            return false;
        }
        if (headerSize > size) {
            error = "chunk header larger than chunk at offset " + std::to_string(cursor);
            return false;
        }
        if (type == 0x0001u) sawStringPool = true;
        if (type == 0x0102u) ++depth;
        if (type == 0x0103u) {
            --depth;
            if (depth < 0) {
                error = "unbalanced end-element chunk";
                return false;
            }
        }
        cursor += size;
    }
    if (cursor != axml.size()) {
        error = "trailing bytes after final chunk";
        return false;
    }
    if (!sawStringPool) {
        error = "no string pool chunk";
        return false;
    }
    if (depth != 0) {
        error = "unclosed elements at end of document";
        return false;
    }
    return true;
}

std::vector<std::string> AndroidBinaryXml::stringPool(const std::vector<std::uint8_t>& axml) {
    std::vector<std::string> out;
    if (axml.size() < 36u) return out;
    std::size_t cursor = read16(axml.data() + 2);
    while (cursor + 8u <= axml.size()) {
        const std::uint16_t type = read16(axml.data() + cursor);
        const std::uint32_t size = read32(axml.data() + cursor + 4);
        if (size == 0u || cursor + size > axml.size()) break;
        if (type == 0x0001u) {
            const std::uint32_t count = read32(axml.data() + cursor + 8);
            const std::uint32_t flags = read32(axml.data() + cursor + 16);
            const std::uint32_t stringsStart = read32(axml.data() + cursor + 20);
            const std::size_t base = cursor + stringsStart;
            const bool utf8 = (flags & 0x100u) != 0u;
            for (std::uint32_t i = 0; i < count; ++i) {
                const std::uint32_t off = read32(axml.data() + cursor + 28 + i * 4);
                std::size_t at = base + off;
                if (at >= axml.size()) break;
                if (utf8) {
                    auto decodeLen = [&](std::size_t& p) -> std::size_t {
                        const std::uint8_t first = axml[p++];
                        if (first & 0x80u) {
                            const std::uint8_t second = axml[p++];
                            return (static_cast<std::size_t>(first & 0x7Fu) << 8) | second;
                        }
                        return first;
                    };
                    (void)decodeLen(at); // utf16 length
                    const std::size_t byteLen = decodeLen(at);
                    out.emplace_back(reinterpret_cast<const char*>(axml.data() + at), byteLen);
                } else {
                    auto decodeLen = [&](std::size_t& p) -> std::size_t {
                        const std::uint16_t first = read16(axml.data() + p);
                        p += 2;
                        if (first & 0x8000u) {
                            const std::uint16_t second = read16(axml.data() + p);
                            p += 2;
                            return (static_cast<std::size_t>(first & 0x7FFFu) << 16) | second;
                        }
                        return first;
                    };
                    const std::size_t chars = decodeLen(at);
                    out.emplace_back(reinterpret_cast<const char*>(axml.data() + at), chars * 2u);
                }
            }
            break;
        }
        cursor += size;
    }
    return out;
}

// ============================================================================
// Android APK
// ============================================================================
namespace {

AxmlElement makeManifestTree(const MobileAppPayload& payload, const std::string& nativeLibFile) {
    auto androidAttr = [](const std::string& name, std::uint32_t resId, AxmlValueType type,
                          const std::string& s, std::int32_t i) {
        AxmlAttribute attr{};
        attr.name = name;
        attr.resourceId = resId;
        attr.inAndroidNamespace = true;
        attr.type = type;
        attr.stringValue = s;
        attr.intValue = i;
        return attr;
    };

    AxmlElement manifest{"manifest"};
    manifest.attributes.push_back(androidAttr("versionCode", 0x0101021b, AxmlValueType::IntDec, {}, payload.versionCode));
    manifest.attributes.push_back(androidAttr("versionName", 0x0101021c, AxmlValueType::String, payload.version, 0));
    {
        AxmlAttribute pkg{};
        pkg.name = "package";
        pkg.resourceId = 0u;         // `package` is an un-resourced attribute
        pkg.inAndroidNamespace = false;
        pkg.type = AxmlValueType::String;
        pkg.stringValue = payload.bundleIdentifier;
        manifest.attributes.push_back(pkg);
    }

    AxmlElement usesSdk{"uses-sdk"};
    usesSdk.attributes.push_back(androidAttr("minSdkVersion", 0x0101020c, AxmlValueType::IntDec, {}, payload.minSdkVersion));
    usesSdk.attributes.push_back(androidAttr("targetSdkVersion", 0x01010270, AxmlValueType::IntDec, {}, payload.targetSdkVersion));
    manifest.children.push_back(usesSdk);

    AxmlElement usesFeature{"uses-feature"};
    usesFeature.attributes.push_back(androidAttr("glEsVersion", 0x01010281, AxmlValueType::IntDec, {}, 0x00030000));
    usesFeature.attributes.push_back(androidAttr("required", 0x0101028e, AxmlValueType::Boolean, {}, 1));
    manifest.children.push_back(usesFeature);

    AxmlElement application{"application"};
    application.attributes.push_back(androidAttr("label", 0x01010001, AxmlValueType::String, payload.appTitle, 0));
    application.attributes.push_back(androidAttr("hasCode", 0x0101000c, AxmlValueType::Boolean, {}, 0));

    AxmlElement activity{"activity"};
    activity.attributes.push_back(androidAttr("name", 0x01010003, AxmlValueType::String, "android.app.NativeActivity", 0));
    activity.attributes.push_back(androidAttr("screenOrientation", 0x0101001e, AxmlValueType::IntDec, {}, 0 /*landscape*/));
    activity.attributes.push_back(androidAttr("configChanges", 0x0101001f, AxmlValueType::IntDec, {}, 0x0a30));
    activity.attributes.push_back(androidAttr("exported", 0x01010010, AxmlValueType::Boolean, {}, 1));

    AxmlElement metaData{"meta-data"};
    metaData.attributes.push_back(androidAttr("name", 0x01010003, AxmlValueType::String, "android.app.lib_name", 0));
    metaData.attributes.push_back(androidAttr("value", 0x01010024, AxmlValueType::String, nativeLibFile, 0));
    activity.children.push_back(metaData);

    AxmlElement intentFilter{"intent-filter"};
    AxmlElement action{"action"};
    action.attributes.push_back(androidAttr("name", 0x01010003, AxmlValueType::String, "android.intent.action.MAIN", 0));
    AxmlElement category{"category"};
    category.attributes.push_back(androidAttr("name", 0x01010003, AxmlValueType::String, "android.intent.category.LAUNCHER", 0));
    intentFilter.children.push_back(action);
    intentFilter.children.push_back(category);
    activity.children.push_back(intentFilter);

    application.children.push_back(activity);
    manifest.children.push_back(application);
    return manifest;
}

} // namespace

std::vector<std::uint8_t> AndroidApkPackager::buildManifest(const MobileAppPayload& payload) {
    const AxmlElement root = makeManifestTree(payload, payload.nativeLibraryName);
    return AndroidBinaryXml::serialize(root);
}

MobilePackagingResult AndroidApkPackager::packageApk(const MobileAppPayload& payload,
                                                     const std::string& outputDirectory) {
    MobilePackagingResult result{};
    const std::vector<std::uint8_t> manifest = buildManifest(payload);
    std::string validateError;
    if (!AndroidBinaryXml::validate(manifest, validateError)) {
        result.error = "generated AndroidManifest.xml is structurally invalid: " + validateError;
        return result;
    }

    // Resolve the native library once: `lib/arm64-v8a/lib<name>.so` only when a real
    // .so exists on disk (either the bare name or an explicit path).
    std::filesystem::path nativeLibSource;
    if (std::filesystem::path(payload.nativeLibraryName).has_extension()) {
        nativeLibSource = payload.nativeLibraryName;
    } else {
        const std::filesystem::path implicit = std::filesystem::path("lib") / (payload.nativeLibraryName + ".so");
        if (std::filesystem::exists(implicit)) nativeLibSource = implicit;
    }
    const bool hasNativeLib = !nativeLibSource.empty() && std::filesystem::exists(nativeLibSource);
    const std::string nativeLibEntry =
        "lib/arm64-v8a/lib" + std::filesystem::path(payload.nativeLibraryName).stem().string() + ".so";

    ZipArchiveWriter zip;
    zip.addEntry("AndroidManifest.xml", manifest);
    for (const auto& [entryName, sourcePath] : payload.assetFiles) {
        bool ok = false;
        zip.addFileFromDisk("assets/" + sanitizeEntryName(entryName), sourcePath, ok);
        if (!ok) {
            result.error = "asset source missing or empty: " + sourcePath;
            return result;
        }
    }
    if (hasNativeLib) {
        bool ok = false;
        zip.addFileFromDisk(nativeLibEntry, nativeLibSource.string(), ok);
        if (!ok) {
            result.error = "cannot read native library: " + nativeLibSource.string();
            return result;
        }
    }

    // META-INF v1 signature: MANIFEST.MF (per-entry SHA-256) -> CERT.SF -> CERT.RSA.
    if (!payload.androidPrivateKeyPemPath.empty() && !payload.androidCertificatePemPath.empty()) {
        std::vector<std::pair<std::string, std::vector<std::uint8_t>>> digestTargets;
        digestTargets.emplace_back("AndroidManifest.xml", manifest);
        for (const auto& [entryName, sourcePath] : payload.assetFiles) {
            digestTargets.emplace_back("assets/" + sanitizeEntryName(entryName), readWholeFile(sourcePath));
        }
        if (hasNativeLib) digestTargets.emplace_back(nativeLibEntry, readWholeFile(nativeLibSource.string()));

        std::ostringstream body;
        for (const auto& [name, bytes] : digestTargets) {
            std::vector<std::uint8_t> digest;
            std::string digestError;
            if (!sha256Digest(bytes, digest, digestError)) {
                result.error = digestError;
                return result;
            }
            body << "Name: " << name << "\r\n";
            body << "SHA-256-Digest: " << smtpBase64Encode(std::string(digest.begin(), digest.end())) << "\r\n\r\n";
        }
        const std::string manifestContent =
            "Manifest-Version: 1.0\r\nCreated-By: SakuraEngine v" + payload.version + "\r\n\r\n" + body.str();
        const std::vector<std::uint8_t> manifestBytes(manifestContent.begin(), manifestContent.end());
        zip.addEntry("META-INF/MANIFEST.MF", manifestBytes);

        std::vector<std::uint8_t> manifestDigest;
        std::string digestError;
        if (!sha256Digest(manifestBytes, manifestDigest, digestError)) {
            result.error = digestError;
            return result;
        }
        const std::string sfContent =
            "Signature-Version: 1.0\r\nCreated-By: SakuraEngine\r\nSHA-256-Digest-Manifest: " +
            smtpBase64Encode(std::string(manifestDigest.begin(), manifestDigest.end())) + "\r\n\r\n";
        const std::vector<std::uint8_t> sfBytes(sfContent.begin(), sfContent.end());
        zip.addEntry("META-INF/CERT.SF", sfBytes);

        const auto tmp = std::filesystem::temp_directory_path();
        const std::string sfPath = (tmp / "sakura_cert_sf.bin").string();
        const std::string rsaPath = (tmp / "sakura_cert_rsa.der").string();
        if (!writeWholeFile(sfPath, sfBytes)) {
            result.error = "cannot stage CERT.SF";
            return result;
        }
        const std::string cmd = "openssl smime -sign -binary -in " + shellQuote(sfPath) +
                                " -signer " + shellQuote(payload.androidCertificatePemPath) +
                                " -inkey " + shellQuote(payload.androidPrivateKeyPemPath) +
                                " -outform DER -nodetach -out " + shellQuote(rsaPath) + " >/dev/null 2>&1";
        const int rc = std::system(cmd.c_str());
        const std::vector<std::uint8_t> rsaBytes = (rc == 0) ? readWholeFile(rsaPath) : std::vector<std::uint8_t>{};
        std::filesystem::remove(sfPath);
        std::filesystem::remove(rsaPath);
        if (rsaBytes.empty()) {
            result.error = "openssl smime signing failed (check the PEM key/certificate pair)";
            return result;
        }
        zip.addEntry("META-INF/CERT.RSA", rsaBytes);
        result.signedContainer = true;
    }

    const std::filesystem::path outPath = std::filesystem::path(outputDirectory) / (payload.appTitle + ".apk");
    std::string writeError;
    if (!zip.writeTo(outPath.string(), writeError)) {
        result.error = writeError;
        return result;
    }

    result.wroteContainer = true;
    result.artifactPath = outPath.string();
    result.entries = zip.entryNames();
    result.totalBytes = static_cast<std::uint64_t>(std::filesystem::file_size(outPath));
    result.installabilityNote = hasNativeLib
        ? "APK contains the arm64-v8a engine library. "
        : "APK contains the AXML manifest and assets but no lib/arm64-v8a/*.so: add the NDK build "
          "output (libmain.so) before installing. ";
    result.installabilityNote += result.signedContainer
        ? "Signed with JAR/v1 (SHA-256 + PKCS#7). Android 11+ prefers Signature Scheme v2/v3 "
          "(apksigner), so installs are expected on targetSdk <= 30 devices."
        : "UNSIGNED: Android refuses to install it; supply a PEM key/certificate pair (or run "
          "apksigner) to produce an installable artifact.";
    return result;
}

// ============================================================================
// iOS IPA
// ============================================================================
std::string IosIpaPackager::buildInfoPlist(const MobileAppPayload& payload) {
    std::ostringstream plist;
    plist << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
          << "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
             "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
          << "<plist version=\"1.0\">\n<dict>\n";
    plist << "  <key>CFBundleIdentifier</key><string>" << payload.bundleIdentifier << "</string>\n";
    plist << "  <key>CFBundleName</key><string>" << payload.appTitle << "</string>\n";
    plist << "  <key>CFBundleDisplayName</key><string>" << payload.appTitle << "</string>\n";
    plist << "  <key>CFBundleExecutable</key><string>" << payload.appTitle << "</string>\n";
    plist << "  <key>CFBundlePackageType</key><string>APPL</string>\n";
    plist << "  <key>CFBundleShortVersionString</key><string>" << payload.version << "</string>\n";
    plist << "  <key>CFBundleVersion</key><string>" << payload.versionCode << "</string>\n";
    plist << "  <key>MinimumOSVersion</key><string>14.0</string>\n";
    plist << "  <key>UILaunchStoryboardName</key><string>LaunchScreen</string>\n";
    plist << "  <key>UIRequiredDeviceCapabilities</key><array><string>metal</string></array>\n";
    plist << "  <key>UISupportedInterfaceOrientations</key><array>"
             "<string>UIInterfaceOrientationLandscapeRight</string></array>\n";
    plist << "</dict>\n</plist>\n";
    return plist.str();
}

MobilePackagingResult IosIpaPackager::packageIpa(const MobileAppPayload& payload,
                                                 const std::string& outputDirectory) {
    MobilePackagingResult result{};
    const std::string appDir = "Payload/" + payload.appTitle + ".app/";

    ZipArchiveWriter zip;
    zip.addTextEntry(appDir + "Info.plist", buildInfoPlist(payload));
    for (const auto& [entryName, sourcePath] : payload.assetFiles) {
        bool ok = false;
        zip.addFileFromDisk(appDir + sanitizeEntryName(entryName), sourcePath, ok);
        if (!ok) {
            result.error = "asset source missing or empty: " + sourcePath;
            return result;
        }
    }
    if (!payload.iosProvisioningProfilePath.empty() &&
        std::filesystem::exists(payload.iosProvisioningProfilePath)) {
        bool ok = false;
        zip.addFileFromDisk(appDir + "embedded.mobileprovision", payload.iosProvisioningProfilePath, ok);
        if (!ok) {
            result.error = "cannot read provisioning profile";
            return result;
        }
    }
    bool hasExecutable = false;
    if (!payload.iosExecutablePath.empty() && std::filesystem::exists(payload.iosExecutablePath)) {
        bool ok = false;
        zip.addFileFromDisk(appDir + payload.appTitle, payload.iosExecutablePath, ok);
        hasExecutable = ok;
    }

    const std::filesystem::path outPath =
        std::filesystem::path(outputDirectory) / (payload.appTitle + ".ipa");
    std::string writeError;
    if (!zip.writeTo(outPath.string(), writeError)) {
        result.error = writeError;
        return result;
    }

    result.wroteContainer = true;
    result.signedContainer = false;
    result.artifactPath = outPath.string();
    result.entries = zip.entryNames();
    result.totalBytes = static_cast<std::uint64_t>(std::filesystem::file_size(outPath));
    result.installabilityNote = hasExecutable
        ? "IPA payload complete. iOS still requires `codesign` (macOS, Apple identity) over the app "
          "bundle; this packager cannot sign Mach-O images."
        : "IPA payload written WITHOUT an executable: build the engine for iOS arm64 on macOS "
          "(Xcode toolchain), pass the Mach-O as iosExecutablePath, then codesign + resign with a "
          "provisioning profile. Assets and Info.plist are already final.";
    return result;
}

// ============================================================================
// APK v1 signing on an existing archive
// ============================================================================
bool opensslCliAvailable() {
    static const bool available = [] {
        const std::string path = OpenSslCliChannel::opensslPath();
        return !path.empty();
    }();
    return available;
}

bool signApkV1(const std::string& apkPath, const std::string& privateKeyPemPath,
               const std::string& certificatePemPath, std::string& error) {
    if (!opensslCliAvailable()) {
        error = "no `openssl` CLI on PATH";
        return false;
    }
    std::vector<ZipReadEntry> entries;
    if (!readZipArchive(apkPath, entries, error)) return false;

    const auto find = [&entries](const std::string& name) -> const ZipReadEntry* {
        for (const auto& e : entries) {
            if (e.name == name) return &e;
        }
        return nullptr;
    };
    const ZipReadEntry* manifest = find("META-INF/MANIFEST.MF");
    if (manifest == nullptr) {
        error = "archive has no META-INF/MANIFEST.MF to sign";
        return false;
    }

    std::vector<std::uint8_t> digest;
    if (!sha256Digest(manifest->data, digest, error)) return false;
    const std::string sfContent =
        "Signature-Version: 1.0\r\nCreated-By: SakuraEngine\r\n"
        "SHA-256-Digest-Manifest: " +
        smtpBase64Encode(std::string(digest.begin(), digest.end())) + "\r\n\r\n";
    const std::vector<std::uint8_t> sfBytes(sfContent.begin(), sfContent.end());

    const auto tmp = std::filesystem::temp_directory_path();
    const std::string sfPath = (tmp / "sakura_sign_sf.bin").string();
    const std::string rsaPath = (tmp / "sakura_sign_rsa.der").string();
    if (!writeWholeFile(sfPath, sfBytes)) {
        error = "cannot stage CERT.SF";
        return false;
    }
    const std::string cmd = "openssl smime -sign -binary -in " + shellQuote(sfPath) +
                            " -signer " + shellQuote(certificatePemPath) +
                            " -inkey " + shellQuote(privateKeyPemPath) +
                            " -outform DER -nodetach -out " + shellQuote(rsaPath) + " >/dev/null 2>&1";
    if (std::system(cmd.c_str()) != 0) {
        std::filesystem::remove(sfPath);
        error = "openssl smime failed to produce PKCS#7";
        return false;
    }
    const std::vector<std::uint8_t> rsa = readWholeFile(rsaPath);
    std::filesystem::remove(sfPath);
    std::filesystem::remove(rsaPath);
    if (rsa.empty()) {
        error = "empty PKCS#7 output";
        return false;
    }

    ZipArchiveWriter rewritten;
    for (const auto& e : entries) {
        if (e.name == "META-INF/CERT.SF" || e.name == "META-INF/CERT.RSA") continue;
        rewritten.addEntry(e.name, e.data);
    }
    rewritten.addEntry("META-INF/CERT.SF", sfBytes);
    rewritten.addEntry("META-INF/CERT.RSA", rsa);
    return rewritten.writeTo(apkPath, error);
}

} // namespace sakura
