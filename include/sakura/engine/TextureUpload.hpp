// SakuraEngine -- GPU upload planning for imported (block-compressed) textures.
//
// `TextureImporter` produces a `.sakutex` payload; the Vulkan renderer needs a plan for
// it: the right VkFormat, how many mip levels, the byte range of each level inside the
// payload, and which device feature must be enabled. The planning is deliberately pure so
// it can be unit-tested without a device -- the renderer then just executes the plan.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sakura/engine/TextureImport.hpp"

namespace sakura {

enum class GpuTextureFormat : std::uint8_t {
    Rgba8Unorm = 0,
    Bc1Unorm = 1,
    Bc3Unorm = 2,
    Bc5Unorm = 3,
    Bc7Unorm = 4,
};

// e.g. "VK_FORMAT_BC7_UNORM_BLOCK". Kept as a string so core does not include Vulkan.
const char* gpuTextureFormatVulkanName(GpuTextureFormat format) noexcept;
const char* gpuTextureFormatVulkanSrgbName(GpuTextureFormat format) noexcept;
// Bytes per 4x4 block for BC formats, bytes per pixel for RGBA8.
std::uint32_t gpuTextureFormatUnitBytes(GpuTextureFormat format) noexcept;
bool gpuTextureFormatIsBlockCompressed(GpuTextureFormat format) noexcept;
// BC1/BC3/BC5/BC7 all require VkPhysicalDeviceFeatures::textureCompressionBC.
bool gpuTextureFormatRequiresBcSupport(GpuTextureFormat format) noexcept;

GpuTextureFormat gpuFormatForTextureFormat(TextureFormat format) noexcept;

struct TextureMipRange {
    std::uint32_t level = 0u;
    std::uint32_t width = 1u;
    std::uint32_t height = 1u;
    std::uint32_t bufferOffset = 0u;
    std::uint32_t bufferSize = 0u;
};

struct TextureUploadPlan {
    bool valid = false;
    std::string error;

    GpuTextureFormat format = GpuTextureFormat::Rgba8Unorm;
    std::uint32_t width = 0u;
    std::uint32_t height = 0u;
    std::uint32_t mipLevels = 0u;
    std::uint32_t arrayLayers = 1u;
    std::uint32_t bytesPerUnit = 0u;
    std::uint64_t totalBytes = 0u;
    bool requiresTextureCompressionBC = false;
    std::vector<TextureMipRange> levels;

    std::string describe() const;
};

// Validates the mip chain against the declared surface layout and produces the staging
// ranges. A truncated or non-conforming payload yields `valid == false` with a reason.
TextureUploadPlan planTextureUpload(const ImportedTexture& texture);

// Convenience for the renderer: one staging buffer holds every mip back to back.
std::uint64_t totalUploadBytes(const TextureUploadPlan& plan) noexcept;

} // namespace sakura
