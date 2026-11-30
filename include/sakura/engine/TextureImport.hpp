// SakuraEngine -- CPU texture import: BC7 compression, mip chains and a .sakutex asset.
//
// The adaptive-quality governor (v0.9.0) decides *how much* texture detail the GPU may
// hold; it cannot shrink what was uploaded in the first place. This is the import half:
// RGBA8 source from the asset pipeline in, block-compressed GPU payload out, using
// bc7enc_rdo (Richard Geldreich) -- the same encoder family Defold's texture pipeline
// and several AAA titles use for BC7.
//
// Two BC7 paths, both real:
//   * `rdo = false` -> `bc7enc_compress_block` (fast, per 4x4 block, uber level 2-4),
//     used for UI atlas / sprite-sheet style content.
//   * `rdo = true`  -> `rdo_bc_encoder` (rate-distortion optimised, lookback window),
//     which is what the library's "rdo" half exists for; slower, better on normals
//     and smooth gradients.
//
// The `.sakutex` container is deliberately trivial (magic + fixed header + concatenated
// mips) so a packaged game can stream it without the editor, which is the gap named in
// `docs/EDITOR_PARITY.md` section 7.

#pragma once

#include "sakura/renderer/SoftwareRenderer.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace sakura {

enum class TextureFormat : std::uint8_t {
    Rgba8 = 0,
    Bc1 = 1,
    Bc3 = 2,
    Bc5 = 3,
    Bc7 = 4,
};

const char* textureFormatName(TextureFormat format) noexcept;
// Bytes per 4x4 block for BC formats, 4 bytes per pixel for RGBA8.
std::uint32_t textureFormatBlockBytes(TextureFormat format) noexcept;
bool textureFormatIsBlockCompressed(TextureFormat format) noexcept;
// Size in bytes of a `width x height` surface in this format (rows are 4-block aligned).
std::size_t textureFormatSurfaceBytes(TextureFormat format, std::uint32_t width, std::uint32_t height) noexcept;

struct TextureImportSettings {
    TextureFormat format = TextureFormat::Bc7;
    bool generateMips = true;
    // rdo_bc_encoder switches: uber level 0-6 and the RDO lambda. Higher = slower/cleaner.
    bool rateDistortionOptimised = false;
    int uberLevel = 2;
    float rdoLambda = 1.0f;
    bool flipVertically = false;
    // 4:2:0 style alpha handling for BC1 (1-bit alpha) -- ignored by other formats.
    bool bc1PunchThroughAlpha = true;
};

struct TextureMipLevel {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t offset = 0; // into ImportedTexture::payload
    std::uint32_t size = 0;
};

struct ImportedTexture {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    TextureFormat format = TextureFormat::Rgba8;
    bool rateDistortionOptimised = false;
    std::vector<TextureMipLevel> mips{};
    std::vector<std::uint8_t> payload{};
    double encodeMilliseconds = 0.0;
    std::uint8_t sourceChannelCount = 4;

    std::uint32_t mipCount() const noexcept { return static_cast<std::uint32_t>(mips.size()); }
    std::size_t totalBytes() const noexcept { return payload.size(); }
    // Uncompressed RGBA8 size of mip 0, for the compression-ratio readout.
    std::size_t sourceBytes() const noexcept {
        return static_cast<std::size_t>(width) * height * 4u;
    }
    double compressionRatio() const noexcept {
        return payload.empty() ? 0.0 : static_cast<double>(sourceBytes()) / static_cast<double>(payload.size());
    }
};

class TextureImporter {
public:
    // Compresses `source` into `out`. `error` explains any failure.
    static bool importFromRgba8(const renderer::ImageRGBA8& source, const TextureImportSettings& settings,
                                ImportedTexture& out, std::string& error);

    // Decodes one mip level back to RGBA8 (BC7 through bc7decomp, everything else copied).
    static bool decodeMip(const ImportedTexture& texture, std::uint32_t mipIndex,
                          renderer::ImageRGBA8& out, std::string& error);

    static bool saveToFile(const ImportedTexture& texture, const std::string& path, std::string& error);
    static bool loadFromFile(const std::string& path, ImportedTexture& out, std::string& error);

    // Peak signal-to-noise ratio in dB (255^2 / MSE). Identical images return 99.0.
    static double computePsnr(const renderer::ImageRGBA8& a, const renderer::ImageRGBA8& b);

    static std::string report(const ImportedTexture& texture);

    // True when the encoder tables were initialised (bc7enc_compress_block_init).
    static bool encoderReady();
};

} // namespace sakura
