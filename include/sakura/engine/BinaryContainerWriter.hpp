// SakuraEngine -- binary container writers for mobile deliverables.
//
// v0.8.x "bundled" Android and iOS by dropping a shell script named
// `Android.apk.sh` / `iOS.app.sh` next to the pak map. That is a launcher stub, not
// an installable payload. v0.9.0 writes the real containers:
//
//   * `ZipArchiveWriter`      -- stored (uncompressed) ZIP central directory, the
//                                container format of both APK and IPA.
//   * `AndroidBinaryXml`      -- a genuine AXML (RES_XML) encoder, because Android
//                                refuses a text manifest at install time.
//   * `AndroidApkPackager`    -- AXML manifest + assets + optional native lib +
//                                META-INF v1 (JAR) signature produced through the
//                                system `openssl` CLI (no OpenSSL headers here).
//   * `IosIpaPackager`        -- `Payload/<App>.app/` with Info.plist + assets +
//                                embedded.mobileprovision.
//
// What these writers can and cannot do is stated in `MobilePackagingResult`
// (`installabilityNote`), not implied: they assemble and sign containers, they do
// not cross-compile a Mach-O or a lib*_arm64.so, and they cannot run `codesign`
// (macOS only) or APK Signature Scheme v2/v3 (needs apksigner). A v1-signed APK
// installs on devices up to Android 13 when targetSdkVersion <= 30, which is why
// the manifest defaults to 28.

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sakura {

// ============================================================================
// ZIP (stored entries)
// ============================================================================
class ZipArchiveWriter {
public:
    // Adds an in-memory entry. Entry names are UTF-8, forward slashes, no leading '/'.
    void addEntry(const std::string& entryName, std::vector<std::uint8_t> bytes);
    void addFileFromDisk(const std::string& entryName, const std::string& sourcePath, bool& readOk);
    void addTextEntry(const std::string& entryName, const std::string& text);

    bool hasEntry(const std::string& entryName) const;
    bool writeTo(const std::string& outputPath, std::string& error) const;

    const std::vector<std::string>& entryNames() const noexcept { return entryNames_; }
    std::uint64_t totalPayloadBytes() const noexcept { return totalPayload_; }

    static std::uint32_t crc32(const std::uint8_t* data, std::size_t size);

private:
    struct Entry {
        std::string name;
        std::vector<std::uint8_t> data;
        std::uint32_t crc = 0u;
        std::uint32_t offset = 0u;
    };
    std::vector<Entry> entries_{};
    std::vector<std::string> entryNames_{};
    std::uint64_t totalPayload_{0u};
};

// ============================================================================
// Android binary XML (AXML)
// ============================================================================
enum class AxmlValueType : std::uint8_t {
    String = 0,   // TYPE_STRING 0x03, value in the string pool
    IntDec = 1,   // TYPE_INT_DEC 0x10
    Boolean = 2,  // TYPE_INT_BOOLEAN 0x12
    Reference = 3 // TYPE_REFERENCE 0x01 (e.g. @drawable/icon)
};

struct AxmlAttribute {
    std::string name;          // e.g. "versionCode"
    std::uint32_t resourceId = 0u; // android:attr id, e.g. 0x0101021b
    bool inAndroidNamespace = true;
    AxmlValueType type = AxmlValueType::String;
    std::string stringValue{};
    std::int32_t intValue = 0;
};

struct AxmlElement {
    std::string name;
    std::vector<AxmlAttribute> attributes{};
    std::vector<AxmlElement> children{};
};

class AndroidBinaryXml {
public:
    static constexpr const char* kAndroidNamespaceUri = "http://schemas.android.com/apk/res/android";
    static constexpr const char* kAndroidNamespacePrefix = "android";

    // Serialises `root` into a RES_XML chunk stream. Attributes are emitted sorted by
    // resource id, which is what aapt does and what Android's XmlBlock parser expects.
    static std::vector<std::uint8_t> serialize(const AxmlElement& root);

    // Minimal structural validator used by tests and by the packager's self-check:
    // confirms the chunk sizes, the string pool and the element nesting all agree.
    static bool validate(const std::vector<std::uint8_t>& axml, std::string& error);

    // Extracts the UTF-16 string pool (used by tests to assert the manifest content).
    static std::vector<std::string> stringPool(const std::vector<std::uint8_t>& axml);
};

// ============================================================================
// Mobile payload packaging
// ============================================================================
struct MobileAppPayload {
    std::string appTitle = "SakuraShrineArena";
    std::string bundleIdentifier = "com.sakuraengine.shrinearena";
    std::string version = "0.10.0";
    int versionCode = 1;
    int minSdkVersion = 24;
    int targetSdkVersion = 28;
    std::string nativeLibraryName = "main"; // libmain.so / <name>
    // { entry name inside the container, source path on disk }
    std::vector<std::pair<std::string, std::string>> assetFiles{};
    // Optional signing material (APK v1). Empty => unsigned container.
    std::string androidPrivateKeyPemPath{};
    std::string androidCertificatePemPath{};
    // Optional iOS provisioning profile (embedded.mobileprovision).
    std::string iosProvisioningProfilePath{};
    // Optional prebuilt executable for the IPA bundle (a Mach-O from an Xcode build).
    std::string iosExecutablePath{};
};

struct MobilePackagingResult {
    bool wroteContainer = false;
    bool signedContainer = false;
    std::string artifactPath{};
    std::vector<std::string> entries{};
    std::uint64_t totalBytes = 0u;
    std::string error{};
    // Explicit statement of what this artifact can and cannot do on a device.
    std::string installabilityNote{};
};

class AndroidApkPackager {
public:
    static MobilePackagingResult packageApk(const MobileAppPayload& payload,
                                            const std::string& outputDirectory);
    // Builds only the AndroidManifest.xml bytes (separately testable).
    static std::vector<std::uint8_t> buildManifest(const MobileAppPayload& payload);
};

class IosIpaPackager {
public:
    static MobilePackagingResult packageIpa(const MobileAppPayload& payload,
                                            const std::string& outputDirectory);
    // XML property list for `Payload/<App>.app/Info.plist`.
    static std::string buildInfoPlist(const MobileAppPayload& payload);
};

// JAR-signs an already-built APK in place using the system `openssl` CLI.
// Returns false with a human-readable reason when signing material or the CLI is absent.
bool signApkV1(const std::string& apkPath, const std::string& privateKeyPemPath,
               const std::string& certificatePemPath, std::string& error);

// True when an `openssl` executable is resolvable on PATH.
bool opensslCliAvailable();

} // namespace sakura
