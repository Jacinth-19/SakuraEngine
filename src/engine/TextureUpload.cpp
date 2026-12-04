#include "sakura/engine/TextureUpload.hpp"

#include <algorithm>
#include <sstream>

namespace sakura {
namespace {

std::uint32_t blocksFor(std::uint32_t extent) noexcept {
    return std::max(1u, (extent + 3u) / 4u);
}

} // namespace

const char* gpuTextureFormatVulkanName(GpuTextureFormat format) noexcept {
    switch (format) {
    case GpuTextureFormat::Rgba8Unorm: return "VK_FORMAT_R8G8B8A8_UNORM";
    case GpuTextureFormat::Bc1Unorm:   return "VK_FORMAT_BC1_RGBA_UNORM_BLOCK";
    case GpuTextureFormat::Bc3Unorm:   return "VK_FORMAT_BC3_UNORM_BLOCK";
    case GpuTextureFormat::Bc5Unorm:   return "VK_FORMAT_BC5_UNORM_BLOCK";
    case GpuTextureFormat::Bc7Unorm:   return "VK_FORMAT_BC7_UNORM_BLOCK";
    default:                           return "VK_FORMAT_R8G8B8A8_UNORM";
    }
}

const char* gpuTextureFormatVulkanSrgbName(GpuTextureFormat format) noexcept {
    switch (format) {
    case GpuTextureFormat::Rgba8Unorm: return "VK_FORMAT_R8G8B8A8_SRGB";
    case GpuTextureFormat::Bc1Unorm:   return "VK_FORMAT_BC1_RGBA_SRGB_BLOCK";
    case GpuTextureFormat::Bc3Unorm:   return "VK_FORMAT_BC3_SRGB_BLOCK";
    case GpuTextureFormat::Bc5Unorm:   return "VK_FORMAT_BC5_UNORM_BLOCK"; // no sRGB variant
    case GpuTextureFormat::Bc7Unorm:   return "VK_FORMAT_BC7_SRGB_BLOCK";
    default:                           return "VK_FORMAT_R8G8B8A8_SRGB";
    }
}

std::uint32_t gpuTextureFormatUnitBytes(GpuTextureFormat format) noexcept {
    switch (format) {
    case GpuTextureFormat::Rgba8Unorm: return 4u;  // per pixel
    case GpuTextureFormat::Bc1Unorm:   return 8u;  // per 4x4 block
    case GpuTextureFormat::Bc3Unorm:   return 16u; // per 4x4 block
    case GpuTextureFormat::Bc5Unorm:   return 16u; // two 8-byte channels
    case GpuTextureFormat::Bc7Unorm:   return 16u; // per 4x4 block
    default:                           return 4u;
    }
}

bool gpuTextureFormatIsBlockCompressed(GpuTextureFormat format) noexcept {
    return format != GpuTextureFormat::Rgba8Unorm;
}

bool gpuTextureFormatRequiresBcSupport(GpuTextureFormat format) noexcept {
    return gpuTextureFormatIsBlockCompressed(format);
}

GpuTextureFormat gpuFormatForTextureFormat(TextureFormat format) noexcept {
    switch (format) {
    case TextureFormat::Bc1: return GpuTextureFormat::Bc1Unorm;
    case TextureFormat::Bc3: return GpuTextureFormat::Bc3Unorm;
    case TextureFormat::Bc5: return GpuTextureFormat::Bc5Unorm;
    case TextureFormat::Bc7: return GpuTextureFormat::Bc7Unorm;
    case TextureFormat::Rgba8:
    default:                 return GpuTextureFormat::Rgba8Unorm;
    }
}

std::string TextureUploadPlan::describe() const {
    std::ostringstream out;
    if (!valid) {
        out << "upload plan INVALID: " << error;
        return out.str();
    }
    out << gpuTextureFormatVulkanName(format) << ' ' << width << 'x' << height << " | mips "
        << mipLevels << " | " << (totalBytes / 1024u) << " KiB | " << bytesPerUnit
        << " B/" << (gpuTextureFormatIsBlockCompressed(format) ? "block" : "px");
    if (requiresTextureCompressionBC) out << " | needs textureCompressionBC";
    return out.str();
}

TextureUploadPlan planTextureUpload(const ImportedTexture& texture) {
    TextureUploadPlan plan{};
    plan.format = gpuFormatForTextureFormat(texture.format);
    plan.bytesPerUnit = gpuTextureFormatUnitBytes(plan.format);
    plan.requiresTextureCompressionBC = gpuTextureFormatRequiresBcSupport(plan.format);
    plan.width = texture.width;
    plan.height = texture.height;
    plan.arrayLayers = 1u;

    if (texture.width == 0u || texture.height == 0u) {
        plan.error = "texture has no extent";
        return plan;
    }
    if (texture.mips.empty()) {
        plan.error = "texture has no mip levels";
        return plan;
    }
    if (texture.payload.empty()) {
        plan.error = "texture payload is empty";
        return plan;
    }

    plan.mipLevels = static_cast<std::uint32_t>(texture.mips.size());
    plan.levels.reserve(texture.mips.size());

    std::uint32_t expectedW = texture.width;
    std::uint32_t expectedH = texture.height;
    std::uint64_t cursor = 0u;
    for (std::size_t i = 0; i < texture.mips.size(); ++i) {
        const TextureMipLevel& mip = texture.mips[i];
        if (mip.width != expectedW || mip.height != expectedH) {
            plan.error = "mip " + std::to_string(i) + " is " + std::to_string(mip.width) + "x" +
                         std::to_string(mip.height) + ", expected " + std::to_string(expectedW) + "x" +
                         std::to_string(expectedH) + " (box-filtered half-resolution chain)";
            return plan;
        }
        const std::uint64_t expectedBytes = gpuTextureFormatIsBlockCompressed(plan.format)
                                                ? static_cast<std::uint64_t>(blocksFor(mip.width)) *
                                                      blocksFor(mip.height) * plan.bytesPerUnit
                                                : static_cast<std::uint64_t>(mip.width) * mip.height * 4u;
        if (mip.size != expectedBytes) {
            plan.error = "mip " + std::to_string(i) + " payload is " + std::to_string(mip.size) +
                         " bytes, the block layout requires " + std::to_string(expectedBytes);
            return plan;
        }
        if (mip.offset != cursor) {
            plan.error = "mip " + std::to_string(i) + " starts at " + std::to_string(mip.offset) +
                         ", expected a contiguous run at " + std::to_string(cursor);
            return plan;
        }
        if (static_cast<std::uint64_t>(mip.offset) + mip.size > texture.payload.size()) {
            plan.error = "mip " + std::to_string(i) + " runs past the end of the payload";
            return plan;
        }

        TextureMipRange range{};
        range.level = static_cast<std::uint32_t>(i);
        range.width = mip.width;
        range.height = mip.height;
        range.bufferOffset = mip.offset;
        range.bufferSize = mip.size;
        plan.levels.push_back(range);

        cursor += mip.size;
        expectedW = std::max(1u, expectedW / 2u);
        expectedH = std::max(1u, expectedH / 2u);
    }

    plan.totalBytes = cursor;
    plan.valid = true;
    return plan;
}

std::uint64_t totalUploadBytes(const TextureUploadPlan& plan) noexcept { return plan.totalBytes; }

} // namespace sakura
