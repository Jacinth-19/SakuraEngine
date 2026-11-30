#include "sakura/engine/UiSpriteBakery.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <unordered_map>

namespace sakura {
namespace {

constexpr float kPi = 3.14159265358979323846f;

inline void setPixel(renderer::ImageRGBA8& image, std::uint32_t x, std::uint32_t y, std::uint8_t r,
                     std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    if (x >= image.width || y >= image.height) return;
    const std::size_t i = (static_cast<std::size_t>(y) * image.width + x) * 4u;
    // Source-over on premultiplied-free store: simple max-alpha blend keeps the ornaments
    // additive-looking when two layers overlap.
    if (a > image.pixels[i + 3]) {
        image.pixels[i + 0] = r;
        image.pixels[i + 1] = g;
        image.pixels[i + 2] = b;
        image.pixels[i + 3] = a;
    }
}

renderer::ImageRGBA8 makeImage(std::uint32_t w, std::uint32_t h) {
    renderer::ImageRGBA8 image{};
    image.width = w;
    image.height = h;
    image.pixels.assign(static_cast<std::size_t>(w) * h * 4u, 0u);
    return image;
}

// Cheap deterministic hash -> [0,1)
float rand01(std::uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>((state >> 8) & 0xFFFFFFu) / static_cast<float>(0xFFFFFF);
}

renderer::ImageRGBA8 halftoneDots(std::uint32_t seed) {
    constexpr std::uint32_t size = 128u;
    renderer::ImageRGBA8 image = makeImage(size, size);
    std::uint32_t state = seed;
    constexpr float spacing = 8.0f;
    // Rows alternate by half a step: the classic 45-degree screen pattern.
    int row = 0;
    for (float y = 4.0f; y < static_cast<float>(size); y += spacing, ++row) {
        const float offset = (row % 2 == 0) ? 0.0f : spacing * 0.5f;
        for (float x = 4.0f + offset; x < static_cast<float>(size); x += spacing) {
            // Radius follows a soft diagonal ramp so the field looks printed, not tiled.
            const float ramp = (x / static_cast<float>(size)) * 0.5f + (y / static_cast<float>(size)) * 0.5f;
            const float radius = 1.1f + ramp * 1.6f + rand01(state) * 0.35f;
            for (int dy = -3; dy <= 3; ++dy) {
                for (int dx = -3; dx <= 3; ++dx) {
                    const float dist = std::sqrt(static_cast<float>(dx * dx + dy * dy));
                    const float coverage = std::clamp(radius - dist + 0.5f, 0.0f, 1.0f);
                    if (coverage <= 0.0f) continue;
                    setPixel(image, static_cast<std::uint32_t>(x) + dx, static_cast<std::uint32_t>(y) + dy,
                             247u, 237u, 224u, static_cast<std::uint8_t>(coverage * 210.0f));
                }
            }
        }
    }
    return image;
}

renderer::ImageRGBA8 diagonalHatch(std::uint32_t) {
    constexpr std::uint32_t size = 64u;
    renderer::ImageRGBA8 image = makeImage(size, size);
    for (std::uint32_t y = 0; y < size; ++y) {
        for (std::uint32_t x = 0; x < size; ++x) {
            const int stripe = static_cast<int>((x + y) % 16u);
            if (stripe < 3) {
                setPixel(image, x, y, 229u, 38u, 63u, 150u);
            } else if (stripe == 3) {
                setPixel(image, x, y, 245u, 185u, 59u, 110u);
            }
        }
    }
    return image;
}

renderer::ImageRGBA8 inkBracket(std::uint32_t) {
    constexpr std::uint32_t size = 64u;
    renderer::ImageRGBA8 image = makeImage(size, size);
    constexpr int arm = 42;
    constexpr int thick = 5;
    // Top-left corner bracket with a mitred tail, drawn as two tapered strokes.
    for (int i = 0; i < arm; ++i) {
        const int t = thick - (i * thick) / (arm * 2);
        for (int d = 0; d < t; ++d) {
            setPixel(image, static_cast<std::uint32_t>(2 + i), static_cast<std::uint32_t>(2 + d), 247u, 237u, 224u, 235u);
            setPixel(image, static_cast<std::uint32_t>(2 + d), static_cast<std::uint32_t>(2 + i), 247u, 237u, 224u, 235u);
        }
    }
    for (int i = 0; i < arm; ++i) {
        const int t = thick - (i * thick) / (arm * 2);
        for (int d = 0; d < t; ++d) {
            setPixel(image, static_cast<std::uint32_t>(size - 3 - i),
                     static_cast<std::uint32_t>(size - 3 - d), 229u, 38u, 63u, 235u);
            setPixel(image, static_cast<std::uint32_t>(size - 3 - d),
                     static_cast<std::uint32_t>(size - 3 - i), 229u, 38u, 63u, 235u);
        }
    }
    return image;
}

renderer::ImageRGBA8 sealRing(std::uint32_t) {
    constexpr std::uint32_t size = 96u;
    renderer::ImageRGBA8 image = makeImage(size, size);
    const float centre = (static_cast<float>(size) - 1.0f) * 0.5f;
    constexpr float outer = 44.0f;
    constexpr float inner = 36.0f;
    for (std::uint32_t y = 0; y < size; ++y) {
        for (std::uint32_t x = 0; x < size; ++x) {
            const float dx = static_cast<float>(x) - centre;
            const float dy = static_cast<float>(y) - centre;
            const float dist = std::sqrt(dx * dx + dy * dy);
            // 20-degree gap at the top-left, like a stamped shrine seal.
            float angle = std::atan2(dy, dx) * 180.0f / kPi;
            if (angle < 0.0f) angle += 360.0f;
            const bool inGap = (angle > 200.0f && angle < 220.0f);
            if (dist <= outer && dist >= inner && !inGap) {
                const float coverage = std::clamp(std::min(outer - dist, dist - inner) + 0.5f, 0.0f, 1.0f);
                setPixel(image, x, y, 229u, 38u, 63u, static_cast<std::uint8_t>(coverage * 225.0f));
            } else if (dist < inner - 14.0f) {
                // Inner dot: the seal's counter-mark.
                const float coverage = std::clamp((inner - 14.0f) - dist + 0.5f, 0.0f, 1.0f);
                setPixel(image, x, y, 229u, 38u, 63u, static_cast<std::uint8_t>(coverage * 190.0f));
            }
        }
    }
    return image;
}

renderer::ImageRGBA8 goldFlecks(std::uint32_t seed) {
    // 512x512 with ~600 small motes: the sheet stretches this over a ~620px panel, so the
    // dots must start sub-pixel or they read as blobs instead of dust.
    constexpr std::uint32_t size = 512u;
    renderer::ImageRGBA8 image = makeImage(size, size);
    std::uint32_t state = seed ^ 0x9E3779B9u;
    for (int i = 0; i < 620; ++i) {
        const int cx = static_cast<int>(rand01(state) * static_cast<float>(size));
        const int cy = static_cast<int>(rand01(state) * static_cast<float>(size));
        const float radius = 0.45f + rand01(state) * 1.05f;
        const float alpha = 55.0f + rand01(state) * 95.0f;
        for (int dy = -3; dy <= 3; ++dy) {
            for (int dx = -3; dx <= 3; ++dx) {
                const float dist = std::sqrt(static_cast<float>(dx * dx + dy * dy));
                const float coverage = std::clamp(radius - dist + 0.5f, 0.0f, 1.0f);
                if (coverage <= 0.0f) continue;
                if (cx + dx < 0 || cy + dy < 0) continue;
                setPixel(image, static_cast<std::uint32_t>(cx + dx), static_cast<std::uint32_t>(cy + dy),
                         245u, 185u, 59u, static_cast<std::uint8_t>(coverage * alpha));
            }
        }
    }
    return image;
}

} // namespace

const char* uiSpriteKindName(UiSpriteKind kind) noexcept {
    switch (kind) {
    case UiSpriteKind::HalftoneDots:  return "halftone_dots";
    case UiSpriteKind::DiagonalHatch: return "diagonal_hatch";
    case UiSpriteKind::InkBracket:    return "ink_bracket";
    case UiSpriteKind::SealRing:      return "seal_ring";
    case UiSpriteKind::GoldFlecks:    return "gold_flecks";
    default:                          return "unknown";
    }
}

renderer::ImageRGBA8 renderUiSprite(UiSpriteKind kind, std::uint32_t seed) {
    switch (kind) {
    case UiSpriteKind::HalftoneDots:  return halftoneDots(seed);
    case UiSpriteKind::DiagonalHatch: return diagonalHatch(seed);
    case UiSpriteKind::InkBracket:    return inkBracket(seed);
    case UiSpriteKind::SealRing:      return sealRing(seed);
    case UiSpriteKind::GoldFlecks:    return goldFlecks(seed);
    default:                          return halftoneDots(seed);
    }
}

UiSpriteBakeResult bakeUiSprites(const std::string& outDir, std::uint32_t seed) {
    UiSpriteBakeResult result{};
    result.directory = outDir;
    std::error_code ec;
    std::filesystem::create_directories(outDir, ec);
    if (ec) {
        result.error = "cannot create sprite directory: " + outDir;
        return result;
    }
    for (const UiSpriteKind kind :
         {UiSpriteKind::HalftoneDots, UiSpriteKind::DiagonalHatch, UiSpriteKind::InkBracket,
          UiSpriteKind::SealRing, UiSpriteKind::GoldFlecks}) {
        UiSprite sprite{};
        sprite.kind = kind;
        sprite.name = uiSpriteKindName(kind);
        sprite.path = outDir + "/" + sprite.name + ".png";
        sprite.image = renderUiSprite(kind, seed);
        if (!renderer::SoftwareRenderer::savePng(sprite.path, sprite.image)) {
            result.error = "failed to write " + sprite.path;
            return result;
        }
        result.sprites.push_back(std::move(sprite));
    }
    result.wrote = true;
    return result;
}

renderer::ImageRGBA8 composeUiSpriteSheet(const std::vector<UiSprite>& sprites, std::uint32_t cellSize) {
    renderer::ImageRGBA8 sheet{};
    const std::uint32_t columns = static_cast<std::uint32_t>(std::max<std::size_t>(1u, sprites.size()));
    sheet.width = cellSize * columns;
    sheet.height = cellSize;
    sheet.pixels.assign(static_cast<std::size_t>(sheet.width) * sheet.height * 4u, 0u);
    for (std::size_t index = 0; index < sprites.size(); ++index) {
        const renderer::ImageRGBA8& sprite = sprites[index].image;
        const std::uint32_t baseX = static_cast<std::uint32_t>(index) * cellSize;
        for (std::uint32_t y = 0; y < cellSize; ++y) {
            for (std::uint32_t x = 0; x < cellSize; ++x) {
                const std::uint32_t sx = x * sprite.width / cellSize;
                const std::uint32_t sy = y * sprite.height / cellSize;
                if (sx >= sprite.width || sy >= sprite.height) continue;
                const std::size_t src = (static_cast<std::size_t>(sy) * sprite.width + sx) * 4u;
                const std::size_t dst = (static_cast<std::size_t>(y) * sheet.width + baseX + x) * 4u;
                const float alpha = static_cast<float>(sprite.pixels[src + 3]) / 255.0f;
                // Composite over a mid-ink background so light ornaments stay visible.
                const float bg = (index % 2 == 0) ? 0.07f : 0.11f;
                for (int c = 0; c < 3; ++c) {
                    const float fg = static_cast<float>(sprite.pixels[src + static_cast<std::size_t>(c)]) / 255.0f;
                    const float out = fg * alpha + bg * (1.0f - alpha);
                    sheet.pixels[dst + static_cast<std::size_t>(c)] =
                        static_cast<std::uint8_t>(std::clamp(out, 0.0f, 1.0f) * 255.0f);
                }
                sheet.pixels[dst + 3] = 255u;
            }
        }
    }
    return sheet;
}

} // namespace sakura
