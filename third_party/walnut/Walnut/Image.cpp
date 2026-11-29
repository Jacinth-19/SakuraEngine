#include "Image.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace Walnut {

Image::Image(std::string_view path) : m_Filepath(path) {
    Resize(64, 64);
    std::vector<uint8_t> checker(64 * 64 * 4, 255);
    for (uint32_t y = 0; y < 64; ++y) {
        for (uint32_t x = 0; x < 64; ++x) {
            const bool odd = (((x / 8) + (y / 8)) & 1u) != 0;
            const size_t idx = (static_cast<size_t>(y) * 64u + x) * 4u;
            checker[idx + 0] = odd ? 228 : 48;
            checker[idx + 1] = odd ? 105 : 42;
            checker[idx + 2] = odd ? 158 : 58;
            checker[idx + 3] = 255;
        }
    }
    SetData(checker.data());
}

Image::Image(uint32_t width, uint32_t height, ImageFormat format, const void* data)
    : m_Width(width), m_Height(height), m_Format(format) {
    m_Texture.width = width;
    m_Texture.height = height;
    m_Texture.rgba.assign(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u, 0u);
    if (data != nullptr) {
        SetData(data);
    }
}

Image::~Image() = default;

void Image::Resize(uint32_t width, uint32_t height) {
    if (m_Width == width && m_Height == height && !m_Texture.rgba.empty()) {
        return;
    }
    m_Width = width;
    m_Height = height;
    m_Texture.width = width;
    m_Texture.height = height;
    m_Texture.rgba.assign(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u, 0u);
}

void Image::SetData(const void* data) {
    if (data == nullptr || m_Width == 0 || m_Height == 0) {
        return;
    }
    const size_t pixelCount = static_cast<size_t>(m_Width) * static_cast<size_t>(m_Height);
    m_Texture.rgba.resize(pixelCount * 4u);

    if (m_Format == ImageFormat::RGBA || m_Format == ImageFormat::None) {
        std::memcpy(m_Texture.rgba.data(), data, pixelCount * 4u);
    } else if (m_Format == ImageFormat::RGBA32F) {
        const auto* src = static_cast<const float*>(data);
        for (size_t i = 0; i < pixelCount * 4u; ++i) {
            const float v = std::clamp(src[i], 0.0f, 1.0f);
            m_Texture.rgba[i] = static_cast<uint8_t>(std::lround(v * 255.0f));
        }
    }
}

} // namespace Walnut
