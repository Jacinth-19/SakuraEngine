#include "sakura/engine/TextureImport.hpp"

// bc7enc.h deliberately has no include guard (it is included by rdo_bc_encoder.h),
// so it is pulled in exactly once through that header.
#include "rdo_bc_encoder.h"
#include "bc7decomp.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>

namespace sakura {
namespace {

constexpr std::uint32_t kBlockDim = 4u;
constexpr char kMagic[8] = {'S', 'A', 'K', 'U', 'T', 'E', 'X', '1'};

bool g_encoderInitialised = false;

void ensureEncoderInitialised() {
    if (g_encoderInitialised) return;
    bc7enc_compress_block_init();
    rgbcx::init();
    g_encoderInitialised = true;
}

std::uint32_t nextMipDimension(std::uint32_t value) noexcept {
    return std::max(1u, value / 2u);
}

renderer::ImageRGBA8 downsampleHalf(const renderer::ImageRGBA8& source) {
    renderer::ImageRGBA8 out{};
    out.width = nextMipDimension(source.width);
    out.height = nextMipDimension(source.height);
    out.pixels.assign(static_cast<std::size_t>(out.width) * out.height * 4u, 0u);
    const std::uint32_t stepX = (source.width >= 2u) ? 2u : 1u;
    const std::uint32_t stepY = (source.height >= 2u) ? 2u : 1u;
    for (std::uint32_t y = 0; y < out.height; ++y) {
        for (std::uint32_t x = 0; x < out.width; ++x) {
            std::uint32_t accum[4] = {0u, 0u, 0u, 0u};
            std::uint32_t samples = 0u;
            for (std::uint32_t sy = 0; sy < stepY; ++sy) {
                const std::uint32_t srcY = std::min(source.height - 1u, y * stepY + sy);
                for (std::uint32_t sx = 0; sx < stepX; ++sx) {
                    const std::uint32_t srcX = std::min(source.width - 1u, x * stepX + sx);
                    const std::size_t at = (static_cast<std::size_t>(srcY) * source.width + srcX) * 4u;
                    for (int c = 0; c < 4; ++c) accum[c] += source.pixels[at + static_cast<std::size_t>(c)];
                    ++samples;
                }
            }
            const std::size_t dst = (static_cast<std::size_t>(y) * out.width + x) * 4u;
            for (int c = 0; c < 4; ++c) {
                out.pixels[dst + static_cast<std::size_t>(c)] =
                    static_cast<std::uint8_t>(accum[c] / std::max(1u, samples));
            }
        }
    }
    return out;
}

// Pads to whole 4x4 blocks with the edge texel, which is what GPU upload expects.
std::vector<std::uint8_t> padToBlocks(const renderer::ImageRGBA8& image, std::uint32_t& paddedW,
                                      std::uint32_t& paddedH) {
    paddedW = ((image.width + kBlockDim - 1u) / kBlockDim) * kBlockDim;
    paddedH = ((image.height + kBlockDim - 1u) / kBlockDim) * kBlockDim;
    std::vector<std::uint8_t> padded(static_cast<std::size_t>(paddedW) * paddedH * 4u, 0u);
    for (std::uint32_t y = 0; y < paddedH; ++y) {
        const std::uint32_t srcY = std::min(image.height - 1u, y);
        for (std::uint32_t x = 0; x < paddedW; ++x) {
            const std::uint32_t srcX = std::min(image.width - 1u, x);
            const std::size_t src = (static_cast<std::size_t>(srcY) * image.width + srcX) * 4u;
            const std::size_t dst = (static_cast<std::size_t>(y) * paddedW + x) * 4u;
            std::memcpy(&padded[dst], &image.pixels[src], 4u);
        }
    }
    return padded;
}

bool compressBc7Fast(const renderer::ImageRGBA8& image, int uberLevel, bool punchAlpha,
                     std::vector<std::uint8_t>& out, std::string& error) {
    error.clear();
    ensureEncoderInitialised();
    std::uint32_t paddedW = 0u;
    std::uint32_t paddedH = 0u;
    const std::vector<std::uint8_t> padded = padToBlocks(image, paddedW, paddedH);

    bc7enc_compress_block_params params{};
    bc7enc_compress_block_params_init(&params);
    params.m_uber_level = static_cast<std::uint32_t>(std::min(uberLevel, BC7ENC_MAX_UBER_LEVEL));
    params.m_perceptual = true;
    (void)punchAlpha;

    const std::uint32_t blocksX = paddedW / kBlockDim;
    const std::uint32_t blocksY = paddedH / kBlockDim;
    out.assign(static_cast<std::size_t>(blocksX) * blocksY * 16u, 0u);

    std::array<std::uint8_t, 64> blockPixels{};
    std::size_t dst = 0u;
    for (std::uint32_t by = 0; by < blocksY; ++by) {
        for (std::uint32_t bx = 0; bx < blocksX; ++bx) {
            for (std::uint32_t row = 0; row < kBlockDim; ++row) {
                const std::uint32_t srcY = by * kBlockDim + row;
                const std::uint32_t srcX = bx * kBlockDim;
                const std::size_t src = (static_cast<std::size_t>(srcY) * paddedW + srcX) * 4u;
                std::memcpy(&blockPixels[row * 16u], &padded[src], 16u);
            }
            // The bool return means "alpha mode was used", NOT success: opaque blocks
            // return false after writing a perfectly good block. Never treat it as an error.
            (void)bc7enc_compress_block(&out[dst], blockPixels.data(), &params);
            dst += 16u;
        }
    }
    return true;
}

bool compressBc7Rdo(const renderer::ImageRGBA8& image, int uberLevel, float lambda,
                    std::vector<std::uint8_t>& out, std::string& error) {
    ensureEncoderInitialised();
    std::uint32_t paddedW = 0u;
    std::uint32_t paddedH = 0u;
    const std::vector<std::uint8_t> padded = padToBlocks(image, paddedW, paddedH);

    utils::image_u8 source(paddedW, paddedH);
    auto& pixels = source.get_pixels();
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        pixels[i] = utils::color_quad_u8(padded[i * 4u + 0u], padded[i * 4u + 1u], padded[i * 4u + 2u],
                                         padded[i * 4u + 3u]);
    }

    rdo_bc::rdo_bc_params params;
    params.m_dxgi_format = DXGI_FORMAT_BC7_UNORM;
    params.m_bc7_uber_level = static_cast<std::uint32_t>(std::clamp(uberLevel, 0, 6));
    params.m_rdo_lambda = std::max(0.0f, lambda);
    params.m_perceptual = true;

    rdo_bc::rdo_bc_encoder encoder;
    if (!encoder.init(source, params)) {
        error = "rdo_bc_encoder::init failed";
        return false;
    }
    if (!encoder.encode()) {
        error = "rdo_bc_encoder::encode failed";
        return false;
    }
    const void* blocks = encoder.get_blocks();
    const std::uint32_t bytes = encoder.get_total_blocks_size_in_bytes();
    if (blocks == nullptr || bytes == 0u) {
        error = "rdo_bc_encoder produced no blocks";
        return false;
    }
    const auto* asBytes = static_cast<const std::uint8_t*>(blocks);
    out.assign(asBytes, asBytes + bytes);
    return true;
}

bool compressSurface(const renderer::ImageRGBA8& image, const TextureImportSettings& settings,
                     std::vector<std::uint8_t>& out, std::string& error) {
    switch (settings.format) {
    case TextureFormat::Rgba8: {
        out.assign(image.pixels.begin(), image.pixels.end());
        return true;
    }
    case TextureFormat::Bc7:
        return settings.rateDistortionOptimised
                   ? compressBc7Rdo(image, settings.uberLevel, settings.rdoLambda, out, error)
                   : compressBc7Fast(image, settings.uberLevel, settings.bc1PunchThroughAlpha, out, error);
    case TextureFormat::Bc1:
    case TextureFormat::Bc3:
    case TextureFormat::Bc5: {
        // rgbcx (bundled with bc7enc_rdo) covers the BC1/BC3/BC4/BC5 family on the same
        // 4x4 block grid; BC5 is written as BC4 x2 by the caller if needed.
        ensureEncoderInitialised();
        std::uint32_t paddedW = 0u;
        std::uint32_t paddedH = 0u;
        const std::vector<std::uint8_t> padded = padToBlocks(image, paddedW, paddedH);
        const std::uint32_t blocksX = paddedW / kBlockDim;
        const std::uint32_t blocksY = paddedH / kBlockDim;
        const std::uint32_t blocks = blocksX * blocksY;
        // BC1 stores 8-byte blocks, BC3 stores 16-byte blocks (colour + alpha).
        const std::uint32_t blockBytes = textureFormatBlockBytes(settings.format);
        out.assign(static_cast<std::size_t>(blocks) * blockBytes, 0u);
        std::array<std::uint8_t, 64> rgba{};
        std::array<std::uint8_t, 64> rgb{};
        for (std::uint32_t by = 0; by < blocksY; ++by) {
            for (std::uint32_t bx = 0; bx < blocksX; ++bx) {
                for (std::uint32_t row = 0; row < kBlockDim; ++row) {
                    const std::uint32_t srcY = by * kBlockDim + row;
                    const std::uint32_t srcX = bx * kBlockDim;
                    const std::size_t src = (static_cast<std::size_t>(srcY) * paddedW + srcX) * 4u;
                    std::memcpy(&rgba[row * 16u], &padded[src], 16u);
                    for (std::uint32_t col = 0; col < kBlockDim; ++col) {
                        std::memcpy(&rgb[(row * kBlockDim + col) * 3u], &rgba[(row * kBlockDim + col) * 4u], 3u);
                    }
                }
                std::uint8_t* dstBlock = &out[(static_cast<std::size_t>(by) * blocksX + bx) * blockBytes];
                if (settings.format == TextureFormat::Bc1) {
                    rgbcx::encode_bc1(static_cast<std::uint32_t>(rgbcx::MAX_LEVEL), dstBlock, rgb.data(),
                                      settings.bc1PunchThroughAlpha, false);
                } else {
                    // BC3 = BC1 colour + BC4-ish alpha; rgbcx ships encode_bc3/encode_bc4/encode_bc5.
                    rgbcx::encode_bc3(static_cast<std::uint32_t>(rgbcx::MAX_LEVEL), dstBlock, rgba.data());
                }
            }
        }
        error.clear();
        return true;
    }
    }
    error = "unsupported texture format";
    return false;
}

bool decodeSurface(const ImportedTexture& texture, const TextureMipLevel& mip, const std::uint8_t* data,
                   renderer::ImageRGBA8& out, std::string& error) {
    out.width = mip.width;
    out.height = mip.height;
    out.pixels.assign(static_cast<std::size_t>(mip.width) * mip.height * 4u, 0u);
    if (texture.format == TextureFormat::Rgba8) {
        std::memcpy(out.pixels.data(), data, out.pixels.size());
        return true;
    }
    if (texture.format != TextureFormat::Bc7) {
        error = "decoding is implemented for BC7 and RGBA8 only (BC1/BC3/BC5 are import-only)";
        return false;
    }
    const std::uint32_t blocksX = (mip.width + kBlockDim - 1u) / kBlockDim;
    const std::uint32_t blocksY = (mip.height + kBlockDim - 1u) / kBlockDim;
    bc7decomp::color_rgba decoded[16]{};
    for (std::uint32_t by = 0; by < blocksY; ++by) {
        for (std::uint32_t bx = 0; bx < blocksX; ++bx) {
            const std::size_t blockIndex = static_cast<std::size_t>(by) * blocksX + bx;
            if (!bc7decomp::unpack_bc7(data + blockIndex * 16u, decoded)) {
                error = "bc7decomp::unpack_bc7 failed";
                return false;
            }
            for (std::uint32_t row = 0; row < kBlockDim; ++row) {
                const std::uint32_t y = by * kBlockDim + row;
                if (y >= mip.height) continue;
                for (std::uint32_t col = 0; col < kBlockDim; ++col) {
                    const std::uint32_t x = bx * kBlockDim + col;
                    if (x >= mip.width) continue;
                    const auto& texel = decoded[row * kBlockDim + col];
                    const std::size_t dst = (static_cast<std::size_t>(y) * mip.width + x) * 4u;
                    out.pixels[dst + 0u] = texel.m_comps[0];
                    out.pixels[dst + 1u] = texel.m_comps[1];
                    out.pixels[dst + 2u] = texel.m_comps[2];
                    out.pixels[dst + 3u] = texel.m_comps[3];
                }
            }
        }
    }
    return true;
}

} // namespace

const char* textureFormatName(TextureFormat format) noexcept {
    switch (format) {
    case TextureFormat::Rgba8: return "RGBA8";
    case TextureFormat::Bc1:   return "BC1 (DXT1)";
    case TextureFormat::Bc3:   return "BC3 (DXT5)";
    case TextureFormat::Bc5:   return "BC5 (2-channel)";
    case TextureFormat::Bc7:   return "BC7";
    default:                   return "RGBA8";
    }
}

std::uint32_t textureFormatBlockBytes(TextureFormat format) noexcept {
    switch (format) {
    case TextureFormat::Bc1:
    case TextureFormat::Bc5:
        return 8u;
    case TextureFormat::Bc3:
    case TextureFormat::Bc7:
        return 16u;
    default:
        return 4u; // per pixel, not per block
    }
}

bool textureFormatIsBlockCompressed(TextureFormat format) noexcept {
    return format != TextureFormat::Rgba8;
}

std::size_t textureFormatSurfaceBytes(TextureFormat format, std::uint32_t width, std::uint32_t height) noexcept {
    if (!textureFormatIsBlockCompressed(format)) {
        return static_cast<std::size_t>(width) * height * 4u;
    }
    const std::uint32_t blocksX = (width + kBlockDim - 1u) / kBlockDim;
    const std::uint32_t blocksY = (height + kBlockDim - 1u) / kBlockDim;
    // BC1 = 8 bytes/block; BC3 and BC7 = 16; BC5 stores two 8-byte channel blocks.
    const std::uint32_t blockBytes = (format == TextureFormat::Bc3 || format == TextureFormat::Bc5 ||
                                      format == TextureFormat::Bc7)
                                         ? 16u
                                         : 8u;
    return static_cast<std::size_t>(blocksX) * blocksY * blockBytes;
}

bool TextureImporter::encoderReady() {
    ensureEncoderInitialised();
    return g_encoderInitialised;
}

bool TextureImporter::importFromRgba8(const renderer::ImageRGBA8& source, const TextureImportSettings& settings,
                                      ImportedTexture& out, std::string& error) {
    error.clear();
    out = ImportedTexture{};
    if (source.width == 0u || source.height == 0u || source.pixels.size() < source.width * source.height * 4u) {
        error = "source image is empty or its pixel buffer is short";
        return false;
    }
    ensureEncoderInitialised();

    const auto start = std::chrono::steady_clock::now();
    out.width = source.width;
    out.height = source.height;
    out.format = settings.format;
    out.rateDistortionOptimised = settings.rateDistortionOptimised;

    renderer::ImageRGBA8 working = source;
    if (settings.flipVertically) {
        working.pixels.assign(source.pixels.size(), 0u);
        const std::size_t rowBytes = static_cast<std::size_t>(source.width) * 4u;
        for (std::uint32_t y = 0; y < source.height; ++y) {
            const std::size_t srcRow = static_cast<std::size_t>(y) * rowBytes;
            const std::size_t dstRow = static_cast<std::size_t>(source.height - 1u - y) * rowBytes;
            std::memcpy(&working.pixels[dstRow], &source.pixels[srcRow], rowBytes);
        }
    }

    std::uint32_t mipW = working.width;
    std::uint32_t mipH = working.height;
    while (true) {
        std::vector<std::uint8_t> compressed;
        if (!compressSurface(working, settings, compressed, error)) return false;

        TextureMipLevel mip{};
        mip.width = mipW;
        mip.height = mipH;
        mip.offset = static_cast<std::uint32_t>(out.payload.size());
        mip.size = static_cast<std::uint32_t>(compressed.size());
        out.payload.insert(out.payload.end(), compressed.begin(), compressed.end());
        out.mips.push_back(mip);

        if (!settings.generateMips || (mipW == 1u && mipH == 1u)) break;
        working = downsampleHalf(working);
        mipW = working.width;
        mipH = working.height;
    }

    const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start);
    out.encodeMilliseconds = elapsed.count();
    return true;
}

bool TextureImporter::decodeMip(const ImportedTexture& texture, std::uint32_t mipIndex,
                                renderer::ImageRGBA8& out, std::string& error) {
    if (mipIndex >= texture.mips.size()) {
        error = "mip index out of range";
        return false;
    }
    const TextureMipLevel& mip = texture.mips[mipIndex];
    if (mip.offset + mip.size > texture.payload.size()) {
        error = "mip payload lies outside the texture";
        return false;
    }
    return decodeSurface(texture, mip, texture.payload.data() + mip.offset, out, error);
}

double TextureImporter::computePsnr(const renderer::ImageRGBA8& a, const renderer::ImageRGBA8& b) {
    if (a.width != b.width || a.height != b.height || a.pixels.empty() || b.pixels.empty()) return 0.0;
    long double squaredError = 0.0L;
    const std::size_t count = std::min(a.pixels.size(), b.pixels.size());
    for (std::size_t i = 0; i < count; ++i) {
        const long double delta = static_cast<long double>(a.pixels[i]) - static_cast<long double>(b.pixels[i]);
        squaredError += delta * delta;
    }
    const long double mse = squaredError / static_cast<long double>(count);
    if (mse <= 0.0L) return 99.0;
    return static_cast<double>(10.0L * std::log10((255.0L * 255.0L) / mse));
}

bool TextureImporter::saveToFile(const ImportedTexture& texture, const std::string& path, std::string& error) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "cannot open '" + path + "' for writing";
        return false;
    }
    out.write(kMagic, 8);
    const std::uint32_t header[5] = {texture.width, texture.height, static_cast<std::uint32_t>(texture.format),
                                     texture.mipCount(), static_cast<std::uint32_t>(texture.payload.size())};
    out.write(reinterpret_cast<const char*>(header), sizeof(header));
    for (const auto& mip : texture.mips) {
        const std::uint32_t record[4] = {mip.width, mip.height, mip.offset, mip.size};
        out.write(reinterpret_cast<const char*>(record), sizeof(record));
    }
    out.write(reinterpret_cast<const char*>(texture.payload.data()),
              static_cast<std::streamsize>(texture.payload.size()));
    if (!out) {
        error = "write failed for '" + path + "'";
        return false;
    }
    return true;
}

bool TextureImporter::loadFromFile(const std::string& path, ImportedTexture& out, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open '" + path + "'";
        return false;
    }
    char magic[8]{};
    in.read(magic, 8);
    if (!in || std::memcmp(magic, kMagic, 8) != 0) {
        error = "not a .sakutex file";
        return false;
    }
    std::uint32_t header[5]{};
    in.read(reinterpret_cast<char*>(header), sizeof(header));
    if (!in) {
        error = "truncated header";
        return false;
    }
    out = ImportedTexture{};
    out.width = header[0];
    out.height = header[1];
    out.format = static_cast<TextureFormat>(header[2]);
    const std::uint32_t mipCount = header[3];
    const std::uint32_t payloadSize = header[4];
    out.mips.resize(mipCount);
    for (auto& mip : out.mips) {
        std::uint32_t record[4]{};
        in.read(reinterpret_cast<char*>(record), sizeof(record));
        if (!in) {
            error = "truncated mip table";
            return false;
        }
        mip.width = record[0];
        mip.height = record[1];
        mip.offset = record[2];
        mip.size = record[3];
    }
    out.payload.resize(payloadSize);
    in.read(reinterpret_cast<char*>(out.payload.data()), static_cast<std::streamsize>(payloadSize));
    if (!in) {
        error = "truncated payload";
        return false;
    }
    return true;
}

std::string TextureImporter::report(const ImportedTexture& texture) {
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(1);
    out << textureFormatName(texture.format) << ' ' << texture.width << 'x' << texture.height << " | "
        << texture.mipCount() << " mip(s) | " << (texture.payload.size() / 1024u) << " KiB (from "
        << (texture.sourceBytes() / 1024u) << " KiB, " << texture.compressionRatio() << ":1) | "
        << texture.encodeMilliseconds << " ms";
    if (texture.rateDistortionOptimised) out << " | RDO";
    return out.str();
}

} // namespace sakura
