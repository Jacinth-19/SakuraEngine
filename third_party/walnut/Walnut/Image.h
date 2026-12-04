#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "imgui.h"

namespace Walnut {

enum class ImageFormat {
    None = 0,
    RGBA,
    RGBA32F
};

struct SoftwareTexture {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba;
};

class Image {
public:
    explicit Image(std::string_view path);
    Image(uint32_t width, uint32_t height, ImageFormat format, const void* data = nullptr);
    ~Image();

    void SetData(const void* data);
    void Resize(uint32_t width, uint32_t height);

    ImTextureID GetDescriptorSet() const {
        return static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(&m_Texture));
    }
    ImTextureID GetTextureID() const { return GetDescriptorSet(); }

    uint32_t GetWidth() const { return m_Width; }
    uint32_t GetHeight() const { return m_Height; }
    const SoftwareTexture& GetSoftwareTexture() const { return m_Texture; }

private:
    uint32_t m_Width = 0;
    uint32_t m_Height = 0;
    ImageFormat m_Format = ImageFormat::None;
    SoftwareTexture m_Texture;
    std::string m_Filepath;
};

} // namespace Walnut
