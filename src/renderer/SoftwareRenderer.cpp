#include "sakura/renderer/SoftwareRenderer.hpp"

#include "sakura/renderer/AnimeSky.hpp"
#include "sakura/renderer/Volumetrics.hpp"
#include "sakura/renderer/PostProcessStack.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <numbers>
#include <thread>
#include <vector>

namespace sakura::renderer {

namespace {

constexpr float kPi = std::numbers::pi_v<float>;

float hash21(Vec2 p) noexcept {
    const float h = std::sin(p.x * 127.1f + p.y * 311.7f) * 43758.5453123f;
    return h - std::floor(h);
}

float valueNoise2(Vec2 p) noexcept {
    const Vec2 i{std::floor(p.x), std::floor(p.y)};
    const Vec2 f{p.x - i.x, p.y - i.y};
    const Vec2 u{f.x * f.x * (3.0f - 2.0f * f.x), f.y * f.y * (3.0f - 2.0f * f.y)};
    const float a = hash21(i);
    const float b = hash21(i + Vec2{1.0f, 0.0f});
    const float c = hash21(i + Vec2{0.0f, 1.0f});
    const float d = hash21(i + Vec2{1.0f, 1.0f});
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float fbm2(Vec2 p) noexcept {
    float sum = 0.0f;
    float amp = 0.5f;
    for (int i = 0; i < 4; ++i) {
        sum += amp * valueNoise2(p);
        p = Vec2{p.x * 2.03f + 13.7f, p.y * 2.01f + 7.3f};
        amp *= 0.5f;
    }
    return sum;
}

Vec3 clampVec3(Vec3 v, float lo, float hi) noexcept {
    return {clamp(v.x, lo, hi), clamp(v.y, lo, hi), clamp(v.z, lo, hi)};
}

Vec3 powVec3(Vec3 v, float e) noexcept {
    return {std::pow(std::max(v.x, 0.0f), e),
            std::pow(std::max(v.y, 0.0f), e),
            std::pow(std::max(v.z, 0.0f), e)};
}

float luma(Vec3 c) noexcept {
    return 0.299f * c.x + 0.587f * c.y + 0.114f * c.z;
}

Vec3 acesToneMap(Vec3 x) noexcept {
    constexpr float a = 2.51f;
    constexpr float b = 0.03f;
    constexpr float c = 2.43f;
    constexpr float d = 0.59f;
    constexpr float e = 0.14f;
    Vec3 out{};
    out.x = saturate((x.x * (a * x.x + b)) / (x.x * (c * x.x + d) + e));
    out.y = saturate((x.y * (a * x.y + b)) / (x.y * (c * x.y + d) + e));
    out.z = saturate((x.z * (a * x.z + b)) / (x.z * (c * x.z + d) + e));
    return out;
}

Vec3 agxDefaultContrast(Vec3 x) noexcept {
    const Vec3 x2 = x * x;
    const Vec3 x4 = x2 * x2;
    return Vec3{15.5f, 15.5f, 15.5f} * x4 * x2 -
           Vec3{40.14f, 40.14f, 40.14f} * x4 * x +
           Vec3{31.96f, 31.96f, 31.96f} * x4 -
           Vec3{6.868f, 6.868f, 6.868f} * x2 * x +
           Vec3{0.4298f, 0.4298f, 0.4298f} * x2 +
           Vec3{0.1191f, 0.1191f, 0.1191f} * x -
           Vec3{0.00232f, 0.00232f, 0.00232f};
}

Vec3 agxToneMap(Vec3 val) noexcept {
    val = {std::max(val.x, 1.0e-6f), std::max(val.y, 1.0e-6f), std::max(val.z, 1.0e-6f)};
    // Inset matrix (AgX)
    Vec3 inset{
        0.842479062253094f * val.x + 0.0784335999999992f * val.y + 0.0792237451477643f * val.z,
        0.0423282422610123f * val.x + 0.878468636469772f * val.y + 0.0791661274605434f * val.z,
        0.0423756549057051f * val.x + 0.0784336f * val.y + 0.879142973793104f * val.z};
    inset = {
        clamp(std::log2(std::max(inset.x, 1.0e-6f)), -12.47393f, 4.026069f),
        clamp(std::log2(std::max(inset.y, 1.0e-6f)), -12.47393f, 4.026069f),
        clamp(std::log2(std::max(inset.z, 1.0e-6f)), -12.47393f, 4.026069f)};
    inset = (inset - Vec3{-12.47393f, -12.47393f, -12.47393f}) * (1.0f / (4.026069f + 12.47393f));
    const Vec3 curved = powVec3(clampVec3(agxDefaultContrast(inset), 0.0f, 1.0f), 2.2f);
    Vec3 outset{
        1.19687900512017f * curved.x - 0.0980208811401368f * curved.y - 0.0990297440797205f * curved.z,
        -0.0528968517574562f * curved.x + 1.15190312990417f * curved.y - 0.0989611768448433f * curved.z,
        -0.0529716355144438f * curved.x - 0.0980434501171241f * curved.y + 1.15107367264116f * curved.z};
    // AgX Punchy look (vibrant anime contrast & chroma retention)
    outset = powVec3(clampVec3(outset, 0.0f, 1.0f), 1.28f);
    const float lum = luma(outset);
    outset = mix(Vec3{lum, lum, lum}, outset, 1.34f);
    return clampVec3(outset, 0.0f, 1.0f);
}

Vec3 uchimuraToneMap(Vec3 x) noexcept {
    auto ch = [](float v) noexcept {
        constexpr float P = 1.0f, a = 1.0f, m = 0.22f, l = 0.4f, c = 1.33f;
        const float l0 = ((P - m) * l) / a;
        const float S0 = m + l0;
        const float S1 = m + a * l0;
        const float C2 = (a * P) / (P - S1);
        const float CP = -C2 / P;
        const float w0 = 1.0f - smoothstep(0.0f, m, v);
        const float w2 = v >= (m + l0) ? 1.0f : 0.0f;
        const float w1 = 1.0f - w0 - w2;
        const float T = m * std::pow(std::max(v / m, 0.0f), c);
        const float S = P - (P - S1) * std::exp(CP * (v - S0));
        const float L = m + a * (v - m);
        return saturate(T * w0 + L * w1 + S * w2);
    };
    return {ch(x.x), ch(x.y), ch(x.z)};
}

struct MoodPalette {
    AnimeSkySettings sky{};
    Vec3 skyTop;
    Vec3 skyHorizon;
    Vec3 skyGround;
    Vec3 keyLightColor;
    float keyIntensity;
    Vec3 lightPosition;
    Vec3 fillColor;
    Vec3 rimColor;
    Vec3 ambientColor;
};

MoodPalette moodPaletteFromSettings(const AnimeSkySettings& settings) noexcept;

MoodPalette getMoodPalette(int mood) noexcept {
    // The three capture moods are now three clocks, not three hand-tuned palettes: every colour and
    // every light direction below is derived from the sun's altitude by renderer::animeSky.
    AnimeSkySettings settings{};
    if (mood == 1) {
        // Golden Sunset Shrine: the sun is a few minutes above the horizon.
        settings.timeOfDayHours = 18.05f;
        settings.cloudCover = 0.62f;
        settings.turbidity = 0.62f;
    } else if (mood == 2) {
        // Moonlit Cyber Sakura: the moon is the key, the stars are out.
        settings.timeOfDayHours = 22.5f;
        settings.cloudCover = 0.34f;
        settings.turbidity = 0.18f;
        settings.starIntensity = 1.0f;
        settings.moonPhase = 0.44f;
    } else {
        // Sakura Twilight Studio: the default, just past sunset.
        settings.timeOfDayHours = 17.55f;
        settings.cloudCover = 0.54f;
        settings.turbidity = 0.35f;
    }

    return moodPaletteFromSettings(settings);
}

MoodPalette moodPaletteFromSettings(const AnimeSkySettings& settings) noexcept {
    const AnimeSkyPalette palette = animeSkyPalette(settings);
    const AnimeSkyLighting lighting = animeSkyLighting(settings);

    MoodPalette p{};
    p.sky = settings;
    p.skyTop = palette.zenith;
    p.skyHorizon = palette.horizon;
    p.skyGround = palette.ground;
    p.keyLightColor = lighting.keyColour;
    p.keyIntensity = lighting.keyIntensity;
    p.lightPosition = lighting.keyDirection * 14.0f + Vec3{0.0f, 1.25f, 0.0f};
    p.fillColor = lighting.fillColour;
    p.rimColor = mix(lighting.fillColour, palette.horizon, 0.45f);
    p.ambientColor = lighting.ambientColour;
    return p;
}

Vec3 evaluateAnimeSky(Vec3 rayDir, Vec3 sunDir, const MoodPalette& mood, float timeSec) noexcept {
    // One model, two renderers: this is the same function sky.frag ports to GLSL.
    (void)sunDir;
    return animeSkyRadiance(rayDir, mood.sky, timeSec);
}

struct PreparedTriangle {
    Vec4 clip0, clip1, clip2;
    Vec3 world0, world1, world2;
    Vec3 norm0, norm1, norm2;
    Vec2 uv0, uv1, uv2;
    Vec4 col0, col1, col2;
    float sMinX{0.0f}, sMaxX{0.0f}, sMinY{0.0f}, sMaxY{0.0f};
    Vec2 s0{}, s1{}, s2{};
    float invW0{1.0f}, invW1{1.0f}, invW2{1.0f};
    float z0{0.0f}, z1{0.0f}, z2{0.0f};
    float invArea{0.0f};
    std::size_t materialIndex{0};
    int vrmMaterialIndex{-1};
    const anime::WickedAnimeRig* ownerRig{nullptr};
    bool isCharacter{true};
    bool isOutlinePass{false};
    bool isAdditive{false};
};

struct ShadowMapBuffer {
    int size{1536};
    Mat4 lightViewProj{};
    std::vector<float> depth;

    float samplePcf(Vec3 worldPos, bool enabled) const noexcept {
        if (!enabled || depth.empty()) return 1.0f;
        const Vec4 clip = lightViewProj * Vec4{worldPos.x, worldPos.y, worldPos.z, 1.0f};
        if (std::abs(clip.w) < 1.0e-6f) return 1.0f;
        const Vec3 ndc{clip.x / clip.w, clip.y / clip.w, clip.z / clip.w};
        const float u = ndc.x * 0.5f + 0.5f;
        const float v = ndc.y * 0.5f + 0.5f;
        if (u < 0.005f || u > 0.995f || v < 0.005f || v > 0.995f || ndc.z < 0.0f || ndc.z > 1.0f) {
            return 1.0f;
        }

        static constexpr std::array<Vec2, 8> kPoisson{{
            {-0.707f, -0.707f}, {0.707f, -0.707f}, {-0.707f, 0.707f}, {0.707f, 0.707f},
            {-0.92f, 0.0f}, {0.92f, 0.0f}, {0.0f, -0.92f}, {0.0f, 0.92f}
        }};
        const float texel = 1.6f / static_cast<float>(size);
        const float bias = 0.0032f;
        float lit = 0.0f;
        for (const Vec2& off : kPoisson) {
            const int sx = std::clamp(static_cast<int>((u + off.x * texel) * static_cast<float>(size)), 0, size - 1);
            const int sy = std::clamp(static_cast<int>((v + off.y * texel) * static_cast<float>(size)), 0, size - 1);
            const float stored = depth[static_cast<std::size_t>(sy * size + sx)];
            lit += (ndc.z - bias <= stored) ? 1.0f : 0.0f;
        }
        return lit * (1.0f / static_cast<float>(kPoisson.size()));
    }
};

// Minimal 5x7 uppercase bitmap glyphs for diagnostic breakdown badges
void drawBadgeText(ImageRGBA8& img, int startX, int startY, const std::string& text, int scale = 2) {
    auto glyphRows = [](char ch) -> std::array<std::uint8_t, 7> {
        switch (ch) {
            case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
            case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
            case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
            case 'D': return {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C};
            case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
            case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
            case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E};
            case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
            case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
            case 'J': return {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C};
            case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
            case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
            case 'M': return {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
            case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
            case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
            case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
            case 'Q': return {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
            case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
            case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
            case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
            case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
            case 'V': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
            case 'W': return {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
            case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
            case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
            case 'Z': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
            case '0': return {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
            case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
            case '2': return {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F};
            case '3': return {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E};
            case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
            case '5': return {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
            case '6': return {0x0E, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x0E};
            case '7': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
            case '8': return {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
            case '9': return {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x0E};
            case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
            case '*': return {0x00, 0x15, 0x0E, 0x1F, 0x0E, 0x15, 0x00};
            case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
            case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
            case '/': return {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
            case ':': return {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
            default:  return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        }
    };

    const int pad = 6;
    const int boxW = static_cast<int>(text.size()) * 6 * scale + pad * 2;
    const int boxH = 7 * scale + pad * 2;
    for (int y = startY - pad; y < startY + boxH - pad; ++y) {
        if (y < 0 || y >= static_cast<int>(img.height)) continue;
        for (int x = startX - pad; x < startX + boxW - pad; ++x) {
            if (x < 0 || x >= static_cast<int>(img.width)) continue;
            const std::size_t idx = (static_cast<std::size_t>(y) * img.width + static_cast<std::size_t>(x)) * 4;
            img.pixels[idx + 0] = static_cast<std::uint8_t>(img.pixels[idx + 0] * 0.25f + 12);
            img.pixels[idx + 1] = static_cast<std::uint8_t>(img.pixels[idx + 1] * 0.25f + 14);
            img.pixels[idx + 2] = static_cast<std::uint8_t>(img.pixels[idx + 2] * 0.25f + 26);
        }
    }

    int cursorX = startX;
    for (char raw : text) {
        const char ch = (raw >= 'a' && raw <= 'z') ? static_cast<char>(raw - 'a' + 'A') : raw;
        const auto rows = glyphRows(ch);
        for (int r = 0; r < 7; ++r) {
            for (int c = 0; c < 5; ++c) {
                if ((rows[static_cast<std::size_t>(r)] & (1u << (4 - c))) == 0) continue;
                for (int sy = 0; sy < scale; ++sy) {
                    for (int sx = 0; sx < scale; ++sx) {
                        const int px = cursorX + c * scale + sx;
                        const int py = startY + r * scale + sy;
                        if (px >= 0 && px < static_cast<int>(img.width) && py >= 0 && py < static_cast<int>(img.height)) {
                            const std::size_t idx = (static_cast<std::size_t>(py) * img.width + static_cast<std::size_t>(px)) * 4;
                            img.pixels[idx + 0] = 250;
                            img.pixels[idx + 1] = 236;
                            img.pixels[idx + 2] = 248;
                            img.pixels[idx + 3] = 255;
                        }
                    }
                }
            }
        }
        cursorX += 6 * scale;
    }
}

void drawLine2D(ImageRGBA8& img, Vec2 a, Vec2 b, Vec4 rgba, float thickness = 1.6f) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.5f) return;
    const int minX = std::max(0, static_cast<int>(std::floor(std::min(a.x, b.x) - thickness - 1.0f)));
    const int maxX = std::min(static_cast<int>(img.width) - 1, static_cast<int>(std::ceil(std::max(a.x, b.x) + thickness + 1.0f)));
    const int minY = std::max(0, static_cast<int>(std::floor(std::min(a.y, b.y) - thickness - 1.0f)));
    const int maxY = std::min(static_cast<int>(img.height) - 1, static_cast<int>(std::ceil(std::max(a.y, b.y) + thickness + 1.0f)));
    const float len2 = dx * dx + dy * dy;

    for (int y = minY; y <= maxY; ++y) {
        for (int x = minX; x <= maxX; ++x) {
            const float px = static_cast<float>(x) + 0.5f;
            const float py = static_cast<float>(y) + 0.5f;
            const float t = saturate(((px - a.x) * dx + (py - a.y) * dy) / len2);
            const float cx = a.x + t * dx;
            const float cy = a.y + t * dy;
            const float dist = std::sqrt((px - cx) * (px - cx) + (py - cy) * (py - cy));
            const float cov = (1.0f - smoothstep(thickness * 0.5f, thickness * 0.5f + 1.0f, dist)) * rgba.w;
            if (cov <= 0.01f) continue;
            const std::size_t idx = (static_cast<std::size_t>(y) * img.width + static_cast<std::size_t>(x)) * 4;
            img.pixels[idx + 0] = static_cast<std::uint8_t>(lerp(static_cast<float>(img.pixels[idx + 0]), rgba.x * 255.0f, cov));
            img.pixels[idx + 1] = static_cast<std::uint8_t>(lerp(static_cast<float>(img.pixels[idx + 1]), rgba.y * 255.0f, cov));
            img.pixels[idx + 2] = static_cast<std::uint8_t>(lerp(static_cast<float>(img.pixels[idx + 2]), rgba.z * 255.0f, cov));
        }
    }
}

bool projectToScreen(const Mat4& viewProj, Vec3 world, float width, float height, Vec2& outScreen) noexcept {
    const Vec4 clip = viewProj * Vec4{world.x, world.y, world.z, 1.0f};
    if (clip.w <= 0.05f) return false;
    const float ndcX = clip.x / clip.w;
    const float ndcY = clip.y / clip.w;
    outScreen = {(ndcX * 0.5f + 0.5f) * width, (ndcY * 0.5f + 0.5f) * height};
    return true;
}

} // namespace

ImageRGBA8 SoftwareRenderer::renderFrame(const anime::WickedAnimeRig& rig, const RenderFrameSettings& settings) const {
    const std::uint32_t outW = std::max(settings.width, 64u);
    const std::uint32_t outH = std::max(settings.height, 64u);
    const std::uint32_t scale = settings.supersample2x ? 2u : 1u;
    const std::uint32_t rw = outW * scale;
    const std::uint32_t rh = outH * scale;
    const float fRW = static_cast<float>(rw);
    const float fRH = static_cast<float>(rh);

    const MoodPalette mood = settings.skyOverride != nullptr ? moodPaletteFromSettings(*settings.skyOverride)
                                                            : getMoodPalette(settings.skyMood);
    const float aspect = static_cast<float>(outW) / static_cast<float>(outH);
    const Mat4 view = lookAt(settings.camera.position, settings.camera.target, {0.0f, 1.0f, 0.0f});
    const Mat4 proj = perspective(radians(settings.camera.verticalFovDeg), aspect, 0.1f, 80.0f);
    const Mat4 viewProj = proj * view;
    const Mat4 invViewProj = inverse(viewProj);

    const Vec3 lightTarget{0.0f, 1.25f, 0.0f};
    const Vec3 keyDir = normalize(mood.lightPosition - lightTarget);
    const Vec3 fillDir = normalize(Vec3{0.56f, 0.38f, 0.72f});
    const Vec3 backDir = normalize(Vec3{-0.36f, 0.52f, -0.76f});

    // 1. Build draw list (lead heroine + optional VRM party companions) & rasterize Directional Shadow Map
    std::vector<const anime::WickedAnimeRig*> partyRigs;
    partyRigs.push_back(&rig);
    if (settings.companionPartyRigs != nullptr) {
        for (const auto* comp : *settings.companionPartyRigs) {
            if (comp != nullptr) partyRigs.push_back(comp);
        }
    }

    struct OwnedDrawCall {
        const anime::WickedAnimeRig* owner{nullptr};
        anime::ComputedDrawCall call{};
    };
    std::vector<OwnedDrawCall> allDraws;
    std::vector<anime::CapsuleOccluder> capsules;
    for (const auto* rPtr : partyRigs) {
        for (const auto& dc : rPtr->buildDrawCalls(settings.elapsedSeconds)) {
            allDraws.push_back({rPtr, dc});
        }
        for (const auto& cap : rPtr->buildCapsuleOccluders()) {
            capsules.push_back(cap);
        }
    }

    ShadowMapBuffer shadowMap;
    shadowMap.size = 1280;
    shadowMap.depth.assign(static_cast<std::size_t>(shadowMap.size * shadowMap.size), 1.0f);
    shadowMap.lightViewProj =
        orthographic(-3.8f, 3.8f, -3.8f, 3.8f, 0.1f, 22.0f) *
        lookAt(mood.lightPosition, lightTarget, {0.0f, 1.0f, 0.0f});

    for (const OwnedDrawCall& odc : allDraws) {
        const anime::WickedAnimeRig& curRig = *odc.owner;
        const anime::ComputedDrawCall& call = odc.call;
        if (!call.castsShadow || call.isAdditiveTrail) continue;
        const MeshData& mesh = curRig.scene.meshes[call.meshIndex];
        const anime::VrmTextureRGBA* shadowMaskTex = nullptr;
        float shadowCutoff = 0.5f;
        if (call.vrmMaterialIndex >= 0 && curRig.vrmCharacter != nullptr &&
            static_cast<std::size_t>(call.vrmMaterialIndex) < curRig.vrmCharacter->materials.size()) {
            const auto& vm = curRig.vrmCharacter->materials[static_cast<std::size_t>(call.vrmMaterialIndex)];
            if (vm.alphaMode == anime::VrmAlphaMode::Blend) continue;
            if (vm.alphaMode == anime::VrmAlphaMode::Mask && vm.baseTextureIndex >= 0 &&
                static_cast<std::size_t>(vm.baseTextureIndex) < curRig.vrmCharacter->textures.size()) {
                shadowMaskTex = &curRig.vrmCharacter->textures[static_cast<std::size_t>(vm.baseTextureIndex)];
                shadowCutoff = vm.alphaCutoff;
            }
        }
        for (std::size_t idx = 0; idx + 2 < mesh.indices.size(); idx += 3) {
            const Vertex& v0 = mesh.vertices[mesh.indices[idx]];
            const Vertex& v1 = mesh.vertices[mesh.indices[idx + 1]];
            const Vertex& v2 = mesh.vertices[mesh.indices[idx + 2]];
            const Vec3 w0 = transformPoint(call.worldMatrix, {v0.position[0], v0.position[1], v0.position[2]});
            const Vec3 w1 = transformPoint(call.worldMatrix, {v1.position[0], v1.position[1], v1.position[2]});
            const Vec3 w2 = transformPoint(call.worldMatrix, {v2.position[0], v2.position[1], v2.position[2]});
            const Vec4 c0 = shadowMap.lightViewProj * Vec4{w0.x, w0.y, w0.z, 1.0f};
            const Vec4 c1 = shadowMap.lightViewProj * Vec4{w1.x, w1.y, w1.z, 1.0f};
            const Vec4 c2 = shadowMap.lightViewProj * Vec4{w2.x, w2.y, w2.z, 1.0f};
            const float fS = static_cast<float>(shadowMap.size);
            const Vec2 p0{(c0.x / c0.w * 0.5f + 0.5f) * fS, (c0.y / c0.w * 0.5f + 0.5f) * fS};
            const Vec2 p1{(c1.x / c1.w * 0.5f + 0.5f) * fS, (c1.y / c1.w * 0.5f + 0.5f) * fS};
            const Vec2 p2{(c2.x / c2.w * 0.5f + 0.5f) * fS, (c2.y / c2.w * 0.5f + 0.5f) * fS};
            const float area = (p1.x - p0.x) * (p2.y - p0.y) - (p1.y - p0.y) * (p2.x - p0.x);
            if (std::abs(area) < 1.0e-5f) continue;
            const float invA = 1.0f / area;

            const int minX = std::max(0, static_cast<int>(std::floor(std::min({p0.x, p1.x, p2.x}))));
            const int maxX = std::min(shadowMap.size - 1, static_cast<int>(std::ceil(std::max({p0.x, p1.x, p2.x}))));
            const int minY = std::max(0, static_cast<int>(std::floor(std::min({p0.y, p1.y, p2.y}))));
            const int maxY = std::min(shadowMap.size - 1, static_cast<int>(std::ceil(std::max({p0.y, p1.y, p2.y}))));
            const float d0 = c0.z / c0.w, d1 = c1.z / c1.w, d2 = c2.z / c2.w;

            for (int y = minY; y <= maxY; ++y) {
                const float py = static_cast<float>(y) + 0.5f;
                for (int x = minX; x <= maxX; ++x) {
                    const float px = static_cast<float>(x) + 0.5f;
                    const float b0 = ((p1.x - px) * (p2.y - py) - (p1.y - py) * (p2.x - px)) * invA;
                    const float b1 = ((p2.x - px) * (p0.y - py) - (p2.y - py) * (p0.x - px)) * invA;
                    const float b2 = 1.0f - b0 - b1;
                    if (b0 >= 0.0f && b1 >= 0.0f && b2 >= 0.0f) {
                        if (shadowMaskTex != nullptr) {
                            const Vec2 uv{b0 * v0.uv[0] + b1 * v1.uv[0] + b2 * v2.uv[0],
                                          b0 * v0.uv[1] + b1 * v1.uv[1] + b2 * v2.uv[1]};
                            if (shadowMaskTex->sampleBilinear(uv, false).w < shadowCutoff) continue;
                        }
                        const float z = b0 * d0 + b1 * d1 + b2 * d2;
                        if (z >= 0.0f && z <= 1.0f) {
                            float& cell = shadowMap.depth[static_cast<std::size_t>(y * shadowMap.size + x)];
                            if (z < cell) cell = z;
                        }
                    }
                }
            }
        }
    }

    // 2. Prepare opaque, hull-outline, and additive-trail triangles in clip/screen space
    std::vector<PreparedTriangle> opaqueTris;
    std::vector<PreparedTriangle> additiveTris;
    opaqueTris.reserve(36000);

    auto appendMeshTriangles = [&](const anime::WickedAnimeRig& curRig, const anime::ComputedDrawCall& call, bool outlinePass) {
        const MeshData& mesh = curRig.scene.meshes[call.meshIndex];
        const MaterialUniform& matU = curRig.scene.materials[call.materialIndex].uniform;
        const bool doubleSided = (matU.flags.z & 1u) != 0u || call.isAdditiveTrail;
        const Mat4 normalMatrix = transpose(inverse(call.worldMatrix));
        float outlineWidth = matU.outlineColorFactor.w * 1.15f;
        std::uint8_t outlineMode = 1u;
        if (call.vrmMaterialIndex >= 0 && curRig.vrmCharacter != nullptr &&
            static_cast<std::size_t>(call.vrmMaterialIndex) < curRig.vrmCharacter->materials.size()) {
            outlineMode = curRig.vrmCharacter->materials[static_cast<std::size_t>(call.vrmMaterialIndex)].outlineWidthMode;
            if (outlineMode == 0u) outlineWidth = 0.0f;
        }
        if (outlinePass && outlineWidth <= 1.0e-5f) return;

        for (std::size_t idx = 0; idx + 2 < mesh.indices.size(); idx += 3) {
            const std::uint32_t i0 = mesh.indices[idx];
            const std::uint32_t i1 = mesh.indices[idx + 1];
            const std::uint32_t i2 = mesh.indices[idx + 2];
            const Vertex& v0 = mesh.vertices[i0];
            const Vertex& v1 = mesh.vertices[i1];
            const Vertex& v2 = mesh.vertices[i2];

            Vec3 w0 = transformPoint(call.worldMatrix, {v0.position[0], v0.position[1], v0.position[2]});
            Vec3 w1 = transformPoint(call.worldMatrix, {v1.position[0], v1.position[1], v1.position[2]});
            Vec3 w2 = transformPoint(call.worldMatrix, {v2.position[0], v2.position[1], v2.position[2]});

            const Vec3 n0 = normalize(transformDirection(normalMatrix, {v0.normal[0], v0.normal[1], v0.normal[2]}));
            const Vec3 n1 = normalize(transformDirection(normalMatrix, {v1.normal[0], v1.normal[1], v1.normal[2]}));
            const Vec3 n2 = normalize(transformDirection(normalMatrix, {v2.normal[0], v2.normal[1], v2.normal[2]}));

            float zBias0 = 0.0f, zBias1 = 0.0f, zBias2 = 0.0f;
            if (outlinePass) {
                // Feature #5: Extrude along baked seam-free smooth normals (TEXCOORD_1/Tangent) + R/G channel masks!
                const Vec3 sm0 = (i0 < mesh.smoothNormals.size())
                    ? normalize(transformDirection(normalMatrix, mesh.smoothNormals[i0])) : n0;
                const Vec3 sm1 = (i1 < mesh.smoothNormals.size())
                    ? normalize(transformDirection(normalMatrix, mesh.smoothNormals[i1])) : n1;
                const Vec3 sm2 = (i2 < mesh.smoothNormals.size())
                    ? normalize(transformDirection(normalMatrix, mesh.smoothNormals[i2])) : n2;

                const float maskR0 = (i0 < mesh.outlineMasks.size()) ? mesh.outlineMasks[i0].x : 1.0f;
                const float maskR1 = (i1 < mesh.outlineMasks.size()) ? mesh.outlineMasks[i1].x : 1.0f;
                const float maskR2 = (i2 < mesh.outlineMasks.size()) ? mesh.outlineMasks[i2].x : 1.0f;
                zBias0 = (i0 < mesh.outlineMasks.size()) ? mesh.outlineMasks[i0].y : 0.00055f;
                zBias1 = (i1 < mesh.outlineMasks.size()) ? mesh.outlineMasks[i1].y : 0.00055f;
                zBias2 = (i2 < mesh.outlineMasks.size()) ? mesh.outlineMasks[i2].y : 0.00055f;

                const float distFactor0 = (outlineMode == 2u) ? (length(settings.camera.position - w0) * 0.42f)
                                                              : clamp(length(settings.camera.position - w0) * 0.34f, 0.45f, 1.45f);
                const float distFactor1 = (outlineMode == 2u) ? (length(settings.camera.position - w1) * 0.42f)
                                                              : clamp(length(settings.camera.position - w1) * 0.34f, 0.45f, 1.45f);
                const float distFactor2 = (outlineMode == 2u) ? (length(settings.camera.position - w2) * 0.42f)
                                                              : clamp(length(settings.camera.position - w2) * 0.34f, 0.45f, 1.45f);
                const float scale0 = distFactor0 * maskR0;
                const float scale1 = distFactor1 * maskR1;
                const float scale2 = distFactor2 * maskR2;
                w0 += sm0 * (outlineWidth * scale0);
                w1 += sm1 * (outlineWidth * scale1);
                w2 += sm2 * (outlineWidth * scale2);
            }

            const Vec4 c0 = viewProj * Vec4{w0.x, w0.y, w0.z, 1.0f};
            const Vec4 c1 = viewProj * Vec4{w1.x, w1.y, w1.z, 1.0f};
            const Vec4 c2 = viewProj * Vec4{w2.x, w2.y, w2.z, 1.0f};
            if (c0.w <= 0.1f || c1.w <= 0.1f || c2.w <= 0.1f) continue;

            PreparedTriangle tri{};
            tri.world0 = w0; tri.world1 = w1; tri.world2 = w2;
            tri.norm0 = n0; tri.norm1 = n1; tri.norm2 = n2;
            tri.uv0 = {v0.uv[0], v0.uv[1]};
            tri.uv1 = {v1.uv[0], v1.uv[1]};
            tri.uv2 = {v2.uv[0], v2.uv[1]};
            tri.col0 = {v0.color[0], v0.color[1], v0.color[2], v0.color[3]};
            tri.col1 = {v1.color[0], v1.color[1], v1.color[2], v1.color[3]};
            tri.col2 = {v2.color[0], v2.color[1], v2.color[2], v2.color[3]};
            tri.invW0 = 1.0f / c0.w;
            tri.invW1 = 1.0f / c1.w;
            tri.invW2 = 1.0f / c2.w;
            tri.s0 = {(c0.x * tri.invW0 * 0.5f + 0.5f) * fRW, (c0.y * tri.invW0 * 0.5f + 0.5f) * fRH};
            tri.s1 = {(c1.x * tri.invW1 * 0.5f + 0.5f) * fRW, (c1.y * tri.invW1 * 0.5f + 0.5f) * fRH};
            tri.s2 = {(c2.x * tri.invW2 * 0.5f + 0.5f) * fRW, (c2.y * tri.invW2 * 0.5f + 0.5f) * fRH};
            tri.z0 = c0.z * tri.invW0 + zBias0;
            tri.z1 = c1.z * tri.invW1 + zBias1;
            tri.z2 = c2.z * tri.invW2 + zBias2;

            // In Vulkan Y-down screen space, front-facing CCW triangles have area < 0, back-facing have area > 0
            const float area = (tri.s1.x - tri.s0.x) * (tri.s2.y - tri.s0.y) -
                               (tri.s1.y - tri.s0.y) * (tri.s2.x - tri.s0.x);
            if (outlinePass) {
                if (area <= 1.0e-5f) continue; // cull front faces, keep extruded back faces!
            } else if (!doubleSided) {
                if (area >= -1.0e-5f) continue; // cull back faces
            } else if (std::abs(area) < 1.0e-5f) {
                continue;
            }

            tri.invArea = 1.0f / area;
            tri.sMinX = std::min({tri.s0.x, tri.s1.x, tri.s2.x});
            tri.sMaxX = std::max({tri.s0.x, tri.s1.x, tri.s2.x});
            tri.sMinY = std::min({tri.s0.y, tri.s1.y, tri.s2.y});
            tri.sMaxY = std::max({tri.s0.y, tri.s1.y, tri.s2.y});
            if (tri.sMaxX < 0.0f || tri.sMinX >= fRW || tri.sMaxY < 0.0f || tri.sMinY >= fRH) continue;

            tri.materialIndex = call.materialIndex;
            tri.vrmMaterialIndex = call.vrmMaterialIndex;
            tri.ownerRig = &curRig;
            tri.isCharacter = call.isCharacter;
            tri.isOutlinePass = outlinePass;
            tri.isAdditive = call.isAdditiveTrail;

            if (call.isAdditiveTrail) {
                additiveTris.push_back(tri);
            } else {
                opaqueTris.push_back(tri);
            }
        }
    };

    for (const OwnedDrawCall& odc : allDraws) {
        appendMeshTriangles(*odc.owner, odc.call, false);
        if (odc.call.drawOutline && !odc.call.isAdditiveTrail) {
            appendMeshTriangles(*odc.owner, odc.call, true);
        }
    }

    // Append optional Wicked HairParticleSystem meadow mesh & EmittedParticleSystem billboard meshes!
    auto appendRawWorldMesh = [&](const MeshData& rawMesh, std::size_t matIdx, bool isAdditive) {
        for (std::size_t idx = 0; idx + 2 < rawMesh.indices.size(); idx += 3) {
            const Vertex& v0 = rawMesh.vertices[rawMesh.indices[idx]];
            const Vertex& v1 = rawMesh.vertices[rawMesh.indices[idx + 1]];
            const Vertex& v2 = rawMesh.vertices[rawMesh.indices[idx + 2]];
            const Vec3 w0{v0.position[0], v0.position[1], v0.position[2]};
            const Vec3 w1{v1.position[0], v1.position[1], v1.position[2]};
            const Vec3 w2{v2.position[0], v2.position[1], v2.position[2]};
            const Vec4 c0 = viewProj * Vec4{w0.x, w0.y, w0.z, 1.0f};
            const Vec4 c1 = viewProj * Vec4{w1.x, w1.y, w1.z, 1.0f};
            const Vec4 c2 = viewProj * Vec4{w2.x, w2.y, w2.z, 1.0f};
            if (c0.w <= 0.1f || c1.w <= 0.1f || c2.w <= 0.1f) continue;

            PreparedTriangle tri{};
            tri.world0 = w0; tri.world1 = w1; tri.world2 = w2;
            tri.norm0 = normalize(Vec3{v0.normal[0], v0.normal[1], v0.normal[2]});
            tri.norm1 = normalize(Vec3{v1.normal[0], v1.normal[1], v1.normal[2]});
            tri.norm2 = normalize(Vec3{v2.normal[0], v2.normal[1], v2.normal[2]});
            tri.uv0 = {v0.uv[0], v0.uv[1]};
            tri.uv1 = {v1.uv[0], v1.uv[1]};
            tri.uv2 = {v2.uv[0], v2.uv[1]};
            tri.col0 = {v0.color[0], v0.color[1], v0.color[2], v0.color[3]};
            tri.col1 = {v1.color[0], v1.color[1], v1.color[2], v1.color[3]};
            tri.col2 = {v2.color[0], v2.color[1], v2.color[2], v2.color[3]};
            tri.invW0 = 1.0f / c0.w;
            tri.invW1 = 1.0f / c1.w;
            tri.invW2 = 1.0f / c2.w;
            tri.s0 = {(c0.x * tri.invW0 * 0.5f + 0.5f) * fRW, (c0.y * tri.invW0 * 0.5f + 0.5f) * fRH};
            tri.s1 = {(c1.x * tri.invW1 * 0.5f + 0.5f) * fRW, (c1.y * tri.invW1 * 0.5f + 0.5f) * fRH};
            tri.s2 = {(c2.x * tri.invW2 * 0.5f + 0.5f) * fRW, (c2.y * tri.invW2 * 0.5f + 0.5f) * fRH};
            tri.z0 = c0.z * tri.invW0;
            tri.z1 = c1.z * tri.invW1;
            tri.z2 = c2.z * tri.invW2;
            const float area = (tri.s1.x - tri.s0.x) * (tri.s2.y - tri.s0.y) -
                               (tri.s1.y - tri.s0.y) * (tri.s2.x - tri.s0.x);
            if (std::abs(area) < 1.0e-5f) continue;
            tri.invArea = 1.0f / area;
            tri.sMinX = std::min({tri.s0.x, tri.s1.x, tri.s2.x});
            tri.sMaxX = std::max({tri.s0.x, tri.s1.x, tri.s2.x});
            tri.sMinY = std::min({tri.s0.y, tri.s1.y, tri.s2.y});
            tri.sMaxY = std::max({tri.s0.y, tri.s1.y, tri.s2.y});
            if (tri.sMaxX < 0.0f || tri.sMinX >= fRW || tri.sMaxY < 0.0f || tri.sMinY >= fRH) continue;
            tri.materialIndex = matIdx;
            tri.isCharacter = false;
            tri.isOutlinePass = false;
            tri.isAdditive = isAdditive;
            if (isAdditive) additiveTris.push_back(tri);
            else opaqueTris.push_back(tri);
        }
    };

    if (settings.hairMeadowMesh != nullptr && !settings.hairMeadowMesh->indices.empty()) {
        appendRawWorldMesh(*settings.hairMeadowMesh, 3u, false); // Moonlit cloth/meadow toon response
    }
    if (settings.extraOpaqueWorldMeshes != nullptr) {
        for (const MeshData& wm : *settings.extraOpaqueWorldMeshes) {
            if (!wm.indices.empty()) {
                appendRawWorldMesh(wm, 99u, false); // Vertex-colored neutral anime world/prop toon material
            }
        }
    }
    if (settings.extraAdditiveVfxMeshes != nullptr) {
        for (const MeshData& pm : *settings.extraAdditiveVfxMeshes) {
            if (!pm.indices.empty()) {
                appendRawWorldMesh(pm, 98u, true);
            }
        }
    }

    // 3. Allocate HDR Color + GBuffer + Depth + Material-ID/Stencil buffers at supersampled resolution (rw x rh)
    const std::size_t totalPixels = static_cast<std::size_t>(rw) * rh;
    std::vector<Vec3> hdrColor(totalPixels, Vec3{0.0f, 0.0f, 0.0f});
    std::vector<Vec4> gBuffer(totalPixels, Vec4{0.0f, 1.0f, 0.0f, 500.0f}); // xyz = normal, w = linear dist
    std::vector<float> zBuffer(totalPixels, 1.0f);
    std::vector<Vec3> debugShadeBuf(totalPixels, Vec3{0.0f, 0.0f, 0.0f});
    std::vector<std::uint8_t> matIdBuf(totalPixels, 255u);
    // Dedicated Stencil & Hair-Depth masks:
    //   stencilBuf bit 0x01 = Eye/Lash/Brow written (for Feature #2 See-Through Bangs)
    //   stencilBuf bit 0x02 = FaceSkin written (for Feature #3 Screen-Space Hair Fringe Shadow)
    std::vector<std::uint8_t> stencilBuf(totalPixels, 0u);
    std::vector<Vec3> stencilEyeColor(totalPixels, Vec3{0.0f, 0.0f, 0.0f});
    std::vector<float> hairDepthMask(totalPixels, 1.0f);
    std::vector<float> hairLinearDist(totalPixels, 500.0f);

    // Multi-threaded Sky + Reflective Stage Floor + Capsule Soft Shadows pass!
    const unsigned int hwThreads = std::max(1u, std::min(16u, std::thread::hardware_concurrency()));
    auto parallelRows = [&](std::uint32_t totalRows, auto&& rowFn) {
        std::vector<std::thread> workers;
        workers.reserve(hwThreads);
        const std::uint32_t chunk = (totalRows + hwThreads - 1u) / hwThreads;
        for (unsigned int t = 0; t < hwThreads; ++t) {
            const std::uint32_t yStart = t * chunk;
            const std::uint32_t yEnd = std::min(totalRows, yStart + chunk);
            if (yStart >= yEnd) break;
            workers.emplace_back([=, &rowFn]() {
                for (std::uint32_t y = yStart; y < yEnd; ++y) rowFn(y);
            });
        }
        for (std::thread& th : workers) th.join();
    };

    // --- v0.10.7 volumetric clouds: one quarter-resolution march, then a bilinear lookup per pixel.
    // This is the CPU mirror of the half-resolution compute pass: the expensive part is the march, and
    // neighbouring sky pixels see almost the same cloud, so marching every pixel would be wasteful.
    struct CloudImage {
        int width{0};
        int height{0};
        std::vector<Vec4> texels;

        Vec4 sample(float u, float v) const noexcept {
            if (texels.empty() || width < 2 || height < 2) return Vec4{0.0f, 0.0f, 0.0f, 1.0f};
            const float fx = saturate(u) * static_cast<float>(width - 1);
            const float fy = saturate(v) * static_cast<float>(height - 1);
            const int x0 = std::min(static_cast<int>(fx), width - 2);
            const int y0 = std::min(static_cast<int>(fy), height - 2);
            const float tx = fx - static_cast<float>(x0);
            const float ty = fy - static_cast<float>(y0);
            const Vec4 a = texels[static_cast<std::size_t>(y0) * width + x0];
            const Vec4 b = texels[static_cast<std::size_t>(y0) * width + x0 + 1];
            const Vec4 c = texels[static_cast<std::size_t>(y0 + 1) * width + x0];
            const Vec4 d = texels[static_cast<std::size_t>(y0 + 1) * width + x0 + 1];
            const Vec4 top{a.x + (b.x - a.x) * tx, a.y + (b.y - a.y) * tx, a.z + (b.z - a.z) * tx,
                           a.w + (b.w - a.w) * tx};
            const Vec4 bottom{c.x + (d.x - c.x) * tx, c.y + (d.y - c.y) * tx, c.z + (d.z - c.z) * tx,
                              c.w + (d.w - c.w) * tx};
            return Vec4{top.x + (bottom.x - top.x) * ty, top.y + (bottom.y - top.y) * ty,
                        top.z + (bottom.z - top.z) * ty, top.w + (bottom.w - top.w) * ty};
        }
    };

    CloudImage cloudImage;
    MoodPalette skyMood = mood;
    if (settings.cloudLayer != nullptr) {
        // The volumetric slab replaces the analytic band: two cloud models in one sky is a bug, not a
        // feature, and the band would be marched over as solid rock.
        skyMood.sky.cloudCover = 0.0f;
        // Quarter resolution, then blurred once: the march is the expensive part and two neighbouring
        // sky pixels see almost the same cloud. Half resolution keeps slightly crisper puffs but keeps the
        // per-ray dither visible as streaks, and a cloud deck is soft by nature.
        cloudImage.width = std::max(2, static_cast<int>(rw) / 4);
        cloudImage.height = std::max(2, static_cast<int>(rh) / 4);
        cloudImage.texels.assign(static_cast<std::size_t>(cloudImage.width) * cloudImage.height,
                                 Vec4{0.0f, 0.0f, 0.0f, 1.0f});
        CloudLayerSettings marchSettings = *settings.cloudLayer;
        marchSettings.steps = std::min(marchSettings.steps, 32);   // quarter res buys the step budget back
        const float fCloudW = static_cast<float>(cloudImage.width);
        const float fCloudH = static_cast<float>(cloudImage.height);
        parallelRows(static_cast<std::uint32_t>(cloudImage.height), [&](std::uint32_t y) {
            const float v = (static_cast<float>(y) + 0.5f) / fCloudH;
            const float ndcY = v * 2.0f - 1.0f;
            for (int x = 0; x < cloudImage.width; ++x) {
                const float u = (static_cast<float>(x) + 0.5f) / fCloudW;
                const float ndcX = u * 2.0f - 1.0f;
                const Vec4 nearW4 = invViewProj * Vec4{ndcX, ndcY, 0.0f, 1.0f};
                const Vec4 farW4 = invViewProj * Vec4{ndcX, ndcY, 1.0f, 1.0f};
                const Vec3 nearW{nearW4.x / nearW4.w, nearW4.y / nearW4.w, nearW4.z / nearW4.w};
                const Vec3 farW{farW4.x / farW4.w, farW4.y / farW4.w, farW4.z / farW4.w};
                const Vec3 dir = normalize(farW - nearW);
                const CloudMarchResult clouds =
                    marchCloudLayer(settings.camera.position, dir, marchSettings, settings.elapsedSeconds);
                cloudImage.texels[static_cast<std::size_t>(y) * cloudImage.width + x] =
                    Vec4{clouds.inscatter.x, clouds.inscatter.y, clouds.inscatter.z, clouds.transmittance};
            }
        });

        // A quarter-resolution march with a dithered start is noisy by construction; sampling it with a
        // bilinear tap turns that noise into visible grain. A separable 5-tap blur costs nothing at this
        // resolution and leaves the puff silhouettes intact, which is the same trade a half-res compute
        // pass makes when it upsamples with a depth-aware filter.
        CloudImage blurred = cloudImage;
        const int w = cloudImage.width;
        const int h = cloudImage.height;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                Vec4 sum{0.0f, 0.0f, 0.0f, 0.0f};
                float weight = 0.0f;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int sx = std::clamp(x + dx, 0, w - 1);
                        const int sy = std::clamp(y + dy, 0, h - 1);
                        const float k = (dx == 0 && dy == 0) ? 4.0f : ((dx == 0 || dy == 0) ? 2.0f : 1.0f);
                        const Vec4 t = cloudImage.texels[static_cast<std::size_t>(sy) * w + sx];
                        sum = Vec4{sum.x + t.x * k, sum.y + t.y * k, sum.z + t.z * k, sum.w + t.w * k};
                        weight += k;
                    }
                }
                blurred.texels[static_cast<std::size_t>(y) * w + x] =
                    Vec4{sum.x / weight, sum.y / weight, sum.z / weight, sum.w / weight};
            }
        }
        cloudImage.texels.swap(blurred.texels);
    }

    const float capsuleConeAngle = radians(rig.config.capsuleShadowAngleDeg);
    const float capsuleStrength = rig.config.capsuleShadowsEnabled ? (1.0f - saturate(rig.config.capsuleShadowFade)) : 0.0f;

    parallelRows(rh, [&](std::uint32_t y) {
        const float v = (static_cast<float>(y) + 0.5f) / fRH;
        const float ndcY = v * 2.0f - 1.0f;
        for (std::uint32_t x = 0; x < rw; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / fRW;
            const float ndcX = u * 2.0f - 1.0f;
            const Vec4 nearWorld4 = invViewProj * Vec4{ndcX, ndcY, 0.0f, 1.0f};
            const Vec4 farWorld4 = invViewProj * Vec4{ndcX, ndcY, 1.0f, 1.0f};
            const Vec3 nearW = {nearWorld4.x / nearWorld4.w, nearWorld4.y / nearWorld4.w, nearWorld4.z / nearWorld4.w};
            const Vec3 farW = {farWorld4.x / farWorld4.w, farWorld4.y / farWorld4.w, farWorld4.z / farWorld4.w};
            const Vec3 rayDir = normalize(farW - nearW);

            const std::size_t pidx = static_cast<std::size_t>(y) * rw + x;
            Vec3 col = evaluateAnimeSky(rayDir, keyDir, skyMood, settings.elapsedSeconds);
            if (!cloudImage.texels.empty() && rayDir.y > -0.02f) {
                // Fade the deck out at the horizon: a grazing ray integrates kilometres of cloud and
                // saturates to a hard white band along the skyline, which reads as a bug even though it
                // is exactly what the integral says.
                const float horizonFade = smoothstep(-0.01f, 0.10f, rayDir.y);
                const Vec4 clouds = cloudImage.sample(u, v);
                const Vec3 over{col.x * clouds.w + clouds.x, col.y * clouds.w + clouds.y, col.z * clouds.w + clouds.z};
                col = mix(Vec3{col.x, col.y, col.z}, over, horizonFade);
            }
            debugShadeBuf[pidx] = col * 0.5f;

            // Analytic stage floor intersection at y = 0 (within radius 14m)
            if (rayDir.y < -1.0e-4f && settings.camera.position.y > 0.0f) {
                const float tFloor = -settings.camera.position.y / rayDir.y;
                if (tFloor > 0.1f && tFloor < 36.0f) {
                    const Vec3 hitPos = settings.camera.position + rayDir * tFloor;
                    const float radial = std::sqrt(hitPos.x * hitPos.x + hitPos.z * hitPos.z);
                    if (radial < 14.0f) {
                        const float fade = 1.0f - smoothstep(6.5f, 13.8f, radial);
                        const float gx = std::abs(std::fmod(std::abs(hitPos.x) + 0.5f, 1.0f) - 0.5f);
                        const float gz = std::abs(std::fmod(std::abs(hitPos.z) + 0.5f, 1.0f) - 0.5f);
                        const float majorGrid = (1.0f - smoothstep(0.008f, 0.022f, std::min(gx, gz))) * 0.28f;
                        const float gxm = std::abs(std::fmod(std::abs(hitPos.x * 4.0f) + 0.5f, 1.0f) - 0.5f);
                        const float gzm = std::abs(std::fmod(std::abs(hitPos.z * 4.0f) + 0.5f, 1.0f) - 0.5f);
                        const float minorGrid = (1.0f - smoothstep(0.015f, 0.045f, std::min(gxm, gzm))) * 0.11f;

                        // Luminous anime summoning/pedestal rings around character feet
                        const float ringOuter = std::exp(-std::pow((radial - 0.92f) * 26.0f, 2.0f));
                        const float ringInner = std::exp(-std::pow((radial - 0.68f) * 34.0f, 2.0f)) * 0.7f;
                        const float runeSpokes = (radial > 0.66f && radial < 0.94f)
                            ? smoothstep(0.92f, 0.995f, std::cos(std::atan2(hitPos.z, hitPos.x) * 12.0f + settings.elapsedSeconds * 0.4f)) * 0.42f
                            : 0.0f;

                        Vec3 floorCol = mix(Vec3{0.08f, 0.10f, 0.17f}, mood.skyHorizon * 0.32f, 0.35f);
                        floorCol = mix(floorCol, Vec3{0.25f, 0.31f, 0.46f}, minorGrid);
                        floorCol = mix(floorCol, Vec3{0.38f, 0.46f, 0.64f}, majorGrid);
                        floorCol += Vec3{0.42f, 0.78f, 1.0f} * (ringOuter * 0.72f + ringInner * 0.48f + runeSpokes);

                        // Water-mirror reflection of anime sky + Hybrid BVH Ray-Traced Scene Reflection!
                        const float ripple = std::sin(radial * 16.0f - settings.elapsedSeconds * 3.8f) * 0.015f;
                        const Vec3 floorN = normalize(Vec3{ripple, 1.0f, ripple * 0.7f});
                        // Planar reflection: for a horizontal mirror the reflected ray is the mirror of
                        // the view ray about the plane, so the reflector matrix from Volumetrics can be
                        // used directly instead of re-deriving the bounce.
                        Vec3 mirrorOrigin{};
                        Vec3 mirrorDir{};
                        mirrorRayAboutPlane(hitPos, rayDir, 0.0f, mirrorOrigin, mirrorDir);
                        const Vec3 reflDir = settings.planarReflection ? mirrorDir : normalize(rayDir - 2.0f * dot(rayDir, floorN) * floorN);
                        const float fresnel = std::pow(1.0f - saturate(-rayDir.y), 2.8f);
                        const Vec3 skyRefl = evaluateAnimeSky(reflDir, keyDir, mood, settings.elapsedSeconds);
                        Vec3 mirrorCol = skyRefl * 0.85f;
                        const std::uint32_t raySeed = (x * 1973u + y * 9277u + 89123u) | 1u;
                        if (settings.enableHybridRayTracing && settings.hybridRayBvh != nullptr && !settings.hybridRayBvh->empty()) {
                            Vec3 rtReflCol{};
                            float rtHitDist = 0.0f;
                            if (settings.hybridRayBvh->traceGlossyReflection(
                                    hitPos + Vec3{0.0f, 0.008f, 0.0f}, reflDir, 18.0f, rtReflCol, rtHitDist)) {
                                const float distFade = 1.0f - smoothstep(2.5f, 12.0f, rtHitDist);
                                const float shadedRefl = 0.45f + 0.55f * saturate(dot(floorN, keyDir));
                                mirrorCol = mix(mirrorCol, rtReflCol * shadedRefl, distFade * 0.88f);
                            }
                        }
                        // A planar mirror is a *sharp* reflection: the reflected ray is exact, so the
                        // nearest hit is where the car actually appears. The glossy trace above is for
                        // rough wet concrete; this branch is the still-water case and it stays crisp.
                        if (settings.planarReflection && settings.hybridRayBvh != nullptr &&
                            !settings.hybridRayBvh->empty()) {
                            Ray mirrorRay{};
                            mirrorRay.origin = hitPos + Vec3{0.0f, 0.012f, 0.0f};
                            mirrorRay.direction = reflDir;
                            mirrorRay.tMax = 24.0f;
                            const RayHit planarHit = settings.hybridRayBvh->raycastClosest(mirrorRay);
                            if (planarHit.hit) {
                                const float ndl = saturate(dot(planarHit.normal, keyDir));
                                const float reach = 1.0f - smoothstep(4.0f, 14.0f, planarHit.t);
                                mirrorCol = planarHit.baseColor * (0.30f + 0.85f * ndl) * 1.25f;
                                // Still water: the mirror is sharp and strong, and the water darkens what is
                                // under it so the reflected car reads against it instead of over it.
                                floorCol *= 0.62f;
                                floorCol = mix(floorCol, mirrorCol, clamp(0.70f + 0.24f * fresnel, 0.0f, 0.92f) * (0.55f + 0.45f * reach));
                            } else {
                                floorCol = mix(floorCol, mirrorCol, clamp(0.24f + 0.54f * fresnel, 0.0f, 0.76f));
                            }
                        } else {
                            floorCol = mix(floorCol, mirrorCol, clamp(0.24f + 0.54f * fresnel, 0.0f, 0.76f));
                        }

                        // Caustics: the wet part of the floor is under water, so the light reaching it has
                        // been focused by the surface. The pattern is centred on its own mean, which is
                        // why the floor does not dim when the effect is switched on.
                        if (settings.caustics != nullptr) {
                            // Puddles, not a disc: the caustics belong where there is standing water, so the
                            // pattern is gated by the same kind of noise the grid floor uses for its puddles.
                            const float puddle = valueNoise2(Vec2{hitPos.x * 0.55f + 3.7f, hitPos.z * 0.55f - 1.9f});
                            const float wetness = saturate(smoothstep(0.46f, 0.68f, puddle) * 1.15f) *
                                                  (1.0f - smoothstep(9.0f, 13.5f, radial));
                            const float caustic = causticAt(Vec2{hitPos.x, hitPos.z}, settings.elapsedSeconds,
                                                            0.25f, *settings.caustics);
                            floorCol *= 1.0f + (caustic * 2.0f - 1.0f) * wetness * 0.75f;
                        }

                        // Shadow Map PCF + Hybrid BVH Soft Sun Shadows + RTAO + Clustered Point Lights!
                        float shadow = shadowMap.samplePcf(hitPos, true);
                        float rtao = 1.0f;
                        if (settings.enableHybridRayTracing && settings.hybridRayBvh != nullptr && !settings.hybridRayBvh->empty()) {
                            const float rtShadow = settings.hybridRayBvh->traceSoftSunShadow(
                                hitPos + Vec3{0.0f, 0.012f, 0.0f}, {0.0f, 1.0f, 0.0f}, keyDir, 0.028f, raySeed, 2);
                            shadow = std::min(shadow, rtShadow);
                            rtao = settings.hybridRayBvh->traceAmbientOcclusion(
                                hitPos + Vec3{0.0f, 0.012f, 0.0f}, {0.0f, 1.0f, 0.0f}, 0.95f, raySeed, 2);
                        }
                        float capOcc = 1.0f;
                        if (capsuleStrength > 0.01f) {
                            for (const anime::CapsuleOccluder& cap : capsules) {
                                capOcc *= anime::directionalOcclusionCapsule(hitPos, cap, keyDir, capsuleConeAngle);
                            }
                            shadow = std::min(shadow, lerp(1.0f, capOcc, capsuleStrength));
                        }
                        floorCol *= lerp(0.32f, 1.0f, shadow) * lerp(0.55f, 1.0f, rtao);
                        if (settings.clusteredLights != nullptr) {
                            floorCol += settings.clusteredLights->evaluateClusterLights(
                                hitPos, {0.0f, 1.0f, 0.0f}, view, x, y, rw, rh, 0.1f, 80.0f) * 0.65f;
                        }

                        const float alpha = saturate(0.72f * fade);
                        col = mix(col, floorCol, alpha);
                        const float diagShadow = lerp(0.18f, 0.86f, shadow) * lerp(0.55f, 1.0f, capOcc);
                        debugShadeBuf[pidx] = Vec3{diagShadow * 0.88f, diagShadow * 0.90f, diagShadow * 1.04f};

                        const Vec4 clipFloor = viewProj * Vec4{hitPos.x, hitPos.y, hitPos.z, 1.0f};
                        zBuffer[pidx] = clipFloor.z / clipFloor.w;
                        gBuffer[pidx] = {0.0f, 1.0f, 0.0f, tFloor};
                    }
                }
            }
            hdrColor[pidx] = col;
        }
    });

    // 4. Tile-binned parallel triangle rasterization (32x32 tiles across threads, zero race conditions!)
    constexpr std::uint32_t kTileSize = 32;
    const std::uint32_t tilesX = (rw + kTileSize - 1u) / kTileSize;
    const std::uint32_t tilesY = (rh + kTileSize - 1u) / kTileSize;
    const std::uint32_t totalTiles = tilesX * tilesY;

    std::vector<std::vector<std::uint32_t>> tileOpaqueBins(totalTiles);
    for (std::uint32_t ti = 0; ti < static_cast<std::uint32_t>(opaqueTris.size()); ++ti) {
        const PreparedTriangle& tri = opaqueTris[ti];
        const int tx0 = std::clamp(static_cast<int>(std::floor(tri.sMinX)) / static_cast<int>(kTileSize), 0, static_cast<int>(tilesX) - 1);
        const int tx1 = std::clamp(static_cast<int>(std::ceil(tri.sMaxX)) / static_cast<int>(kTileSize), 0, static_cast<int>(tilesX) - 1);
        const int ty0 = std::clamp(static_cast<int>(std::floor(tri.sMinY)) / static_cast<int>(kTileSize), 0, static_cast<int>(tilesY) - 1);
        const int ty1 = std::clamp(static_cast<int>(std::ceil(tri.sMaxY)) / static_cast<int>(kTileSize), 0, static_cast<int>(tilesY) - 1);
        for (int ty = ty0; ty <= ty1; ++ty) {
            for (int tx = tx0; tx <= tx1; ++tx) {
                tileOpaqueBins[static_cast<std::size_t>(ty) * tilesX + static_cast<std::size_t>(tx)].push_back(ti);
            }
        }
    }

    MaterialUniform worldNeutralMat{};
    worldNeutralMat.baseColorFactor = {1.0f, 1.0f, 1.0f, 1.0f};
    worldNeutralMat.shadeColorFactor = {0.62f, 0.56f, 0.74f, 0.86f};
    worldNeutralMat.rimColorFactor = {0.88f, 0.72f, 0.96f, 2.2f};
    worldNeutralMat.emissiveFactor = {0.0f, 0.0f, 0.0f, 0.05f};
    worldNeutralMat.flags = {2u, 0u, 1u, 0u};

    auto shadeFragment = [&](const PreparedTriangle& tri, std::uint32_t fragX, std::uint32_t fragY,
                             Vec3 worldPos, Vec3 N, Vec2 uv, Vec4 vCol,
                             Vec3& outShadeOnly, float& outAlpha, anime::VrmSurfaceCategory& outCat,
                             anime::VrmAlphaMode& outAlphaMode, float& outCutoff) -> Vec3 {
        const anime::WickedAnimeRig& curRig = *(tri.ownerRig != nullptr ? tri.ownerRig : &rig);
        const MaterialUniform& mat = (tri.materialIndex < curRig.scene.materials.size())
            ? curRig.scene.materials[tri.materialIndex].uniform
            : worldNeutralMat;
        outAlpha = 1.0f;
        outCat = anime::VrmSurfaceCategory::Generic;
        outAlphaMode = anime::VrmAlphaMode::Opaque;
        outCutoff = 0.5f;

        const anime::VrmMaterialInfo* vrmMat = nullptr;
        if (tri.vrmMaterialIndex >= 0 && curRig.vrmCharacter != nullptr &&
            static_cast<std::size_t>(tri.vrmMaterialIndex) < curRig.vrmCharacter->materials.size()) {
            vrmMat = &curRig.vrmCharacter->materials[static_cast<std::size_t>(tri.vrmMaterialIndex)];
            outCat = vrmMat->category;
            outAlphaMode = vrmMat->alphaMode;
            outCutoff = vrmMat->alphaCutoff;
            // MToon 1.0 Animated UV Scroll & Rotation around (0.5, 0.5)
            if (std::abs(vrmMat->uvScrollSpeedX) > 1.0e-5f || std::abs(vrmMat->uvScrollSpeedY) > 1.0e-5f ||
                std::abs(vrmMat->uvRotationSpeed) > 1.0e-5f) {
                const float rotRad = vrmMat->uvRotationSpeed * settings.elapsedSeconds * 6.2831853f;
                const float cr = std::cos(rotRad), sr = std::sin(rotRad);
                const float du = uv.x - 0.5f, dv = uv.y - 0.5f;
                uv.x = (cr * du - sr * dv + 0.5f) + vrmMat->uvScrollSpeedX * settings.elapsedSeconds;
                uv.y = (sr * du + cr * dv + 0.5f) + vrmMat->uvScrollSpeedY * settings.elapsedSeconds;
            }
        }

        Vec4 mainTexSample{1.0f, 1.0f, 1.0f, 1.0f};
        Vec4 shadeTexSample{1.0f, 1.0f, 1.0f, 1.0f};
        bool hasShadeTex = false;
        if (vrmMat != nullptr && vrmMat->baseTextureIndex >= 0 &&
            static_cast<std::size_t>(vrmMat->baseTextureIndex) < curRig.vrmCharacter->textures.size()) {
            mainTexSample = curRig.vrmCharacter->textures[static_cast<std::size_t>(vrmMat->baseTextureIndex)].sampleBilinear(uv, true);
            outAlpha = mainTexSample.w * vrmMat->baseColor.w;
            if (tri.isOutlinePass && outAlphaMode == anime::VrmAlphaMode::Mask && outAlpha < outCutoff) {
                outShadeOnly = {0.0f, 0.0f, 0.0f};
                return outShadeOnly;
            }
        }
        if (vrmMat != nullptr && vrmMat->shadeTextureIndex >= 0 &&
            static_cast<std::size_t>(vrmMat->shadeTextureIndex) < curRig.vrmCharacter->textures.size()) {
            shadeTexSample = curRig.vrmCharacter->textures[static_cast<std::size_t>(vrmMat->shadeTextureIndex)].sampleBilinear(uv, true);
            hasShadeTex = true;
        }

        if (tri.isOutlinePass) {
            Vec3 outCol{mat.outlineColorFactor.x, mat.outlineColorFactor.y, mat.outlineColorFactor.z};
            if (vrmMat != nullptr && vrmMat->outlineLightingMix > 0.01f) {
                const Vec3 litTint = mix(Vec3{1.0f, 1.0f, 1.0f}, mood.keyLightColor * 0.92f, vrmMat->outlineLightingMix);
                outCol = {outCol.x * litTint.x, outCol.y * litTint.y, outCol.z * litTint.z};
            }
            outShadeOnly = outCol;
            return outShadeOnly;
        }

        const Vec3 V = normalize(settings.camera.position - worldPos);
        if ((mat.flags.z & 1u) != 0u && dot(N, V) < 0.0f) {
            N = -N;
        }

        // For non-VRM procedural props, vCol RGB holds tint; for VRM meshes, vCol RGB holds baked outline channel masks (R/G/B)!
        const Vec3 vertTint = (vrmMat != nullptr) ? Vec3{1.0f, 1.0f, 1.0f} : Vec3{vCol.x, vCol.y, vCol.z};
        const float shadowBiasMaskB = (vrmMat != nullptr) ? vCol.z : 0.0f;

        Vec3 baseRgb{
            mat.baseColorFactor.x * mainTexSample.x * vertTint.x,
            mat.baseColorFactor.y * mainTexSample.y * vertTint.y,
            mat.baseColorFactor.z * mainTexSample.z * vertTint.z};

        // Meshlet Cluster Visualization Mode (64v / 124t VK_EXT_mesh_shader debug tint)
        if (settings.visualizeMeshletClusters) {
            const float mHash = std::fmod(static_cast<float>((tri.materialIndex * 17u) +
                static_cast<std::uint32_t>(std::abs(tri.world0.x * 5.0f + tri.world0.y * 7.0f + tri.world0.z * 3.0f))) * 0.6180339f, 1.0f);
            const Vec3 mPalette{
                0.55f + 0.42f * std::cos(6.28318f * (mHash + 0.00f)),
                0.55f + 0.42f * std::cos(6.28318f * (mHash + 0.33f)),
                0.55f + 0.42f * std::cos(6.28318f * (mHash + 0.67f))};
            baseRgb = (vrmMat == nullptr && (vCol.x + vCol.y + vCol.z) > 0.2f)
                ? Vec3{vCol.x, vCol.y, vCol.z}
                : mix(baseRgb, mPalette, 0.82f);
        }

        // Delicate anime cheek blush & manga hatch lines on FaceSkin!
        float blushOverlay = 0.0f;
        if (tri.isCharacter && curRig.config.blushEnabled && outCat == anime::VrmSurfaceCategory::FaceSkin) {
            const Vec3 rel = worldPos - curRig.headWorldPosition;
            const float lx = std::abs(dot(rel, curRig.headRightWorld)) - 0.048f;
            const float ly = rel.y + 0.012f;
            const float lz = dot(rel, curRig.headForwardWorld);
            if (lz > 0.02f && std::abs(ly) < 0.032f && std::abs(lx) < 0.036f) {
                const float ellipse = 1.0f - saturate((lx * lx) / (0.028f * 0.028f) + (ly * ly) / (0.018f * 0.018f));
                const float hatchSin = std::sin((worldPos.x * 260.0f + worldPos.y * 190.0f));
                const float hatch = 0.78f + 0.22f * smoothstep(0.35f, 0.85f, hatchSin);
                blushOverlay = ellipse * hatch * 0.52f;
                baseRgb = mix(baseRgb, Vec3{1.0f, 0.42f, 0.52f}, blushOverlay * 0.45f);
            }
        }

        // Eyes, highlights & lashes stay luminous without self-shadow darkening (Wicked Engine VRM rule!)
        const bool isUnshadowedEyeFeature = (outCat == anime::VrmSurfaceCategory::EyeIris ||
                                             outCat == anime::VrmSurfaceCategory::EyeHighlight ||
                                             outCat == anime::VrmSurfaceCategory::EyeWhite ||
                                             outCat == anime::VrmSurfaceCategory::FaceBrow ||
                                             outCat == anime::VrmSurfaceCategory::FaceLashLine);
        float shadow = isUnshadowedEyeFeature ? 1.0f : shadowMap.samplePcf(worldPos, true);
        int activeCsmIndex = 0;
        const float viewLinDepth = std::max(0.1f, -transformPoint(view, worldPos).z);
        if (settings.cascadedShadows != nullptr && !isUnshadowedEyeFeature) {
            const float csmVis = settings.cascadedShadows->sampleShadowVisibility(
                worldPos, N, viewLinDepth, &activeCsmIndex);
            shadow = std::min(shadow, csmVis);
        }
        if (settings.visualizeCSMCascades && !tri.isOutlinePass) {
            if (settings.cascadedShadows != nullptr) {
                settings.cascadedShadows->sampleShadowVisibility(worldPos, N, viewLinDepth, &activeCsmIndex);
            }
            baseRgb = mix(baseRgb, CascadedShadowMap::cascadeDebugTint(activeCsmIndex), 0.56f);
        }
        float rtAmbientOcc = 1.0f;
        if (!isUnshadowedEyeFeature && !tri.isCharacter && settings.enableHybridRayTracing &&
            settings.hybridRayBvh != nullptr && !settings.hybridRayBvh->empty()) {
            const std::uint32_t sSeed = static_cast<std::uint32_t>(std::abs(worldPos.x * 4096.0f) + std::abs(worldPos.z * 8192.0f)) | 1u;
            const float rts = settings.hybridRayBvh->traceSoftSunShadow(worldPos, N, keyDir, 0.02f, sSeed, 1);
            shadow = std::min(shadow, rts);
            rtAmbientOcc = settings.hybridRayBvh->traceAmbientOcclusion(worldPos, N, 0.75f, sSeed, 2);
        }
        const float ndotl = dot(N, keyDir) - shadowBiasMaskB;
        const float toony = clamp(mat.shadeColorFactor.w, 0.0f, 0.99f);
        const float shift = mat.emissiveFactor.w;
        const float feather = std::max(0.004f, (1.0f - toony) * 0.5f);

        const Vec3 shadeTexRgb = hasShadeTex ? Vec3{shadeTexSample.x, shadeTexSample.y, shadeTexSample.z} : baseRgb;
        Vec3 shadeColor{
            shadeTexRgb.x * mat.shadeColorFactor.x,
            shadeTexRgb.y * mat.shadeColorFactor.y,
            shadeTexRgb.z * mat.shadeColorFactor.z};

        // Wicked Engine SHADERTYPE_CARTOON 2-stage monochrome wraparound -> smoothstep -> warm SSS tint
        float shading = 1.0f;
        if (isUnshadowedEyeFeature) {
            shading = (outCat == anime::VrmSurfaceCategory::EyeHighlight) ? 1.0f : 0.90f;
        } else if (mat.flags.x == 2u) {
            const float sssWrap = 0.22f;
            const float ndlMono = ((ndotl + shift) + sssWrap) / (1.0f + sssWrap);
            shading = smoothstep(0.005f, std::max(0.06f, feather * 1.35f), ndlMono) * lerp(0.42f, 1.0f, shadow);
            if (outCat == anime::VrmSurfaceCategory::FaceSkin || outCat == anime::VrmSurfaceCategory::BodySkin) {
                shadeColor = mix(shadeColor, shadeColor * Vec3{1.04f, 0.78f, 0.76f}, 0.28f);
            }
        } else {
            shading = smoothstep(-feather, feather, ndotl + shift) * lerp(0.36f, 1.0f, shadow);
        }

        // Feature #1: Topology-Driven / Artist-Authored 256x256 2D SDF Face Threshold Shadow Map!
        // Replaces geometric triangle normals on cheeks/nose with smooth light-angle SDF interpolation!
        if (settings.advancedAnime.sdfFaceShadowEnabled && outCat == anime::VrmSurfaceCategory::FaceSkin &&
            curRig.vrmCharacter != nullptr) {
            const float sdfLit = curRig.vrmCharacter->sdfFaceMap.evaluateShadow(
                worldPos, curRig.headWorldPosition, curRig.headForwardWorld, curRig.headRightWorld,
                keyDir, settings.advancedAnime.sdfFaceSoftness, 0.095f, 0.115f);
            shading = sdfLit * lerp(0.54f, 1.0f, shadow);
            shadeColor = shadeColor * Vec3{0.84f, 0.72f, 0.78f};
        }
        if (outCat == anime::VrmSurfaceCategory::HairFrontBang || outCat == anime::VrmSurfaceCategory::HairBack) {
            shadeColor = shadeColor * Vec3{0.82f, 0.78f, 0.90f};
        }

        // Subsurface skin terminator warmth
        if (outCat == anime::VrmSurfaceCategory::FaceSkin || outCat == anime::VrmSurfaceCategory::BodySkin) {
            const float terminator = std::exp(-std::pow((shading - 0.5f) * 4.5f, 2.0f)) * 0.36f;
            shadeColor += Vec3{0.20f, 0.05f, 0.05f} * terminator * baseRgb;
        }

        const Vec3 baseShaded = mix(shadeColor, baseRgb, shading);
        outShadeOnly = baseShaded;

        const Vec3 keyLight = mood.keyLightColor * mood.keyIntensity;
        const Vec3 fillLight = mood.fillColor * (0.58f * std::max(dot(N, fillDir) * 0.5f + 0.5f, 0.0f));
        const Vec3 backLight = mood.rimColor * (0.58f * std::pow(std::max(dot(N, backDir), 0.0f), 1.5f));
        const float giEq = (vrmMat != nullptr) ? vrmMat->giEqualization : 0.0f;
        const Vec3 curvedHemi = mix(mood.skyGround, mix(mood.skyHorizon, mood.skyTop, 0.5f), saturate(N.y * 0.5f + 0.5f));
        const Vec3 equalizedHemi = mix(mood.skyGround, mix(mood.skyHorizon, mood.skyTop, 0.5f), 0.74f);
        const Vec3 skyHemi = mix(curvedHemi, equalizedHemi, giEq);
        const Vec3 gi = mix(mood.ambientColor, skyHemi, 0.42f) * 0.62f;

        Vec3 finalRgb = baseShaded * (keyLight * lerp(0.38f, 0.88f, shading) + fillLight * 0.38f + backLight * 0.26f + gi * 0.66f);
        if (outCat == anime::VrmSurfaceCategory::EyeHighlight) {
            finalRgb = baseRgb * 1.45f; // Starry catchlights pop cleanly through tone-mapping!
        }

        const Vec3 H = normalize(keyDir + V);
        const float NoH = saturate(dot(N, H));

        // Wicked Engine D_Charlie microfacet cloth sheen on dress & shoes
        if ((mat.flags.z & 2u) != 0u) {
            const float rough = clamp(mat.params1.y, 0.20f, 0.85f);
            const float invAlpha = 1.0f / rough;
            const float sin2h = std::max(1.0f - NoH * NoH, 0.008f);
            const float dCharlie = std::min((2.0f + invAlpha) * std::pow(sin2h, invAlpha * 0.5f) / (2.0f * kPi), 3.2f);
            const Vec3 sheenTint = mix(baseRgb, Vec3{mat.rimColorFactor.x, mat.rimColorFactor.y, mat.rimColorFactor.z}, 0.45f);
            finalRgb += sheenTint * (dCharlie * 0.055f * std::max(ndotl * 0.5f + 0.5f, 0.0f));
        }

        // Feature #4: Kajiya-Kay Dual-Shift Specular (with root-to-tip 1D/2D strand noise) + View-Space MatCap "Angel Ring"!
        if (outCat == anime::VrmSurfaceCategory::HairFrontBang || outCat == anime::VrmSurfaceCategory::HairBack) {
            float strandNoise = std::sin(uv.x * 180.0f) * 0.5f + 0.5f;
            if (vrmMat != nullptr && vrmMat->specularNoiseTexIndex >= 0 &&
                static_cast<std::size_t>(vrmMat->specularNoiseTexIndex) < curRig.vrmCharacter->textures.size()) {
                strandNoise = curRig.vrmCharacter->textures[static_cast<std::size_t>(vrmMat->specularNoiseTexIndex)]
                                  .sampleBilinear(uv, false).x;
            }
            if (settings.advancedAnime.kajiyaDualHairSheen) {
                // Strand tangent runs root-to-tip roughly along head-down / bitangent orthogonal to N
                const Vec3 rawT = Vec3{0.0f, -1.0f, 0.0f} - N * N.y;
                const Vec3 T = (dot(rawT, rawT) > 1.0e-5f) ? normalize(rawT) : Vec3{0.0f, -1.0f, 0.0f};
                const Vec3 T1 = normalize(T + N * (settings.advancedAnime.primaryShift + (strandNoise - 0.5f) * 0.22f));
                const Vec3 T2 = normalize(T + N * (settings.advancedAnime.secondaryShift + (strandNoise - 0.5f) * 0.42f));
                const float th1 = dot(T1, H);
                const float th2 = dot(T2, H);
                const float sinTH1 = std::sqrt(std::max(0.0f, 1.0f - th1 * th1));
                const float sinTH2 = std::sqrt(std::max(0.0f, 1.0f - th2 * th2));
                const float spec1 = smoothstep(0.955f, 0.994f, std::pow(sinTH1, 36.0f)) * 0.56f;
                const float spec2 = std::pow(sinTH2, 22.0f) * 0.42f * (0.35f + 0.65f * strandNoise);
                const float lightGate = std::max(ndotl * 0.5f + 0.5f, 0.20f);
                // Slightly cool-tinted pastel hair crown makes the crisp white shift1 + rose-violet shift2 angel ring pop!
                finalRgb = mix(finalRgb, finalRgb * Vec3{0.92f, 0.88f, 0.96f}, spec2 * 0.55f);
                finalRgb += Vec3{1.0f, 0.98f, 0.96f} * (spec1 * lightGate);
                finalRgb += settings.advancedAnime.secondarySpecTint * (spec2 * lightGate);
            }

            // View-Dependent MatCap "Angel Ring" (sampled from VRM's embedded Matcap_RimHair + MToon 1.0 matcapTint!)
            if (vrmMat != nullptr && vrmMat->matcapTextureIndex >= 0 &&
                static_cast<std::size_t>(vrmMat->matcapTextureIndex) < curRig.vrmCharacter->textures.size()) {
                const Vec3 nView = normalize(transformDirection(view, N));
                const Vec2 mcUV{clamp(nView.x * 0.5f + 0.5f, 0.02f, 0.98f),
                                clamp(0.5f - nView.y * 0.5f, 0.02f, 0.98f)};
                const Vec4 mc = curRig.vrmCharacter->textures[static_cast<std::size_t>(vrmMat->matcapTextureIndex)]
                                    .sampleBilinear(mcUV, true);
                finalRgb += Vec3{mc.x * vrmMat->matcapTint.x,
                                 mc.y * vrmMat->matcapTint.y,
                                 mc.z * vrmMat->matcapTint.z} * settings.advancedAnime.matcapAngelRingIntensity;
            }
        }

        // Full MToon 1.0 Parametric Fresnel Rim Light + Rim Lighting Mix
        const float rimLift = (vrmMat != nullptr) ? vrmMat->parametricRimLift : mat.params0.x;
        const float rimPower = (vrmMat != nullptr) ? vrmMat->parametricRimFresnelPower : std::max(0.8f, mat.rimColorFactor.w + 0.6f);
        const float rimLightMix = (vrmMat != nullptr) ? vrmMat->rimLightingMix : 0.65f;
        const float fresnel = saturate(1.0f - std::max(dot(N, V), 0.0f) + rimLift);
        const float rimInt = std::pow(fresnel, rimPower);
        const Vec3 rimCol = (vrmMat != nullptr)
            ? vrmMat->parametricRimColor
            : Vec3{mat.rimColorFactor.x, mat.rimColorFactor.y, mat.rimColorFactor.z};
        finalRgb += rimCol * (rimInt * 0.36f * lerp(1.0f, shading, rimLightMix));

        // Emissive contribution + RTAO + DDGI Octahedral Bounce GI (with MToon GI Equalization!) + Clustered Forward+
        finalRgb *= lerp(0.58f, 1.0f, rtAmbientOcc);
        if (settings.ddgiVolume != nullptr) {
            const Vec3 giNorm = normalize(mix(N, Vec3{0.0f, 1.0f, 0.0f}, giEq * 0.75f));
            const Vec3 bounceGI = settings.ddgiVolume->sampleIndirectIrradiance(worldPos, giNorm, settings.camera.position);
            finalRgb += Vec3{
                baseShaded.x * bounceGI.x,
                baseShaded.y * bounceGI.y,
                baseShaded.z * bounceGI.z} * settings.ddgiBounceIntensity;
        }
        if (settings.clusteredLights != nullptr) {
            finalRgb += baseShaded * settings.clusteredLights->evaluateClusterLights(
                worldPos, N, view, fragX, fragY, rw, rh, 0.1f, 80.0f) * 0.85f;
        }
        finalRgb += Vec3{mat.emissiveFactor.x, mat.emissiveFactor.y, mat.emissiveFactor.z} * 1.35f;

        if (blushOverlay > 0.01f) {
            finalRgb = mix(finalRgb, finalRgb * Vec3{1.05f, 0.68f, 0.74f} + Vec3{0.20f, 0.04f, 0.07f}, blushOverlay * 0.55f);
        }

        if (tri.isCharacter && curRig.config.vfxMode == 1) {
            const float scan = 0.5f + 0.5f * std::sin(worldPos.y * 85.0f - settings.elapsedSeconds * 10.0f);
            finalRgb += Vec3{0.22f, 0.88f, 1.0f} * (std::pow(fresnel, 1.8f) * 1.4f + scan * 0.35f);
        } else if (tri.isCharacter && curRig.config.vfxMode == 6) {
            const float wave = worldPos.y * 2.5f - settings.elapsedSeconds * 2.4f;
            const Vec3 rainbow{0.5f + 0.5f * std::sin(wave), 0.5f + 0.5f * std::sin(wave + 2.1f), 0.5f + 0.5f * std::sin(wave + 4.2f)};
            finalRgb += rainbow * std::pow(fresnel, 2.0f) * 0.75f;
        }
        return finalRgb;
    };

    parallelRows(tilesY, [&](std::uint32_t ty) {
        for (std::uint32_t tx = 0; tx < tilesX; ++tx) {
            const auto& bin = tileOpaqueBins[static_cast<std::size_t>(ty) * tilesX + tx];
            if (bin.empty()) continue;
            const int tileMinX = static_cast<int>(tx * kTileSize);
            const int tileMaxX = static_cast<int>(std::min(rw, (tx + 1u) * kTileSize)) - 1;
            const int tileMinY = static_cast<int>(ty * kTileSize);
            const int tileMaxY = static_cast<int>(std::min(rh, (ty + 1u) * kTileSize)) - 1;

            for (std::uint32_t triIdx : bin) {
                const PreparedTriangle& tri = opaqueTris[triIdx];
                const int x0 = std::max(tileMinX, static_cast<int>(std::floor(tri.sMinX)));
                const int x1 = std::min(tileMaxX, static_cast<int>(std::ceil(tri.sMaxX)));
                const int y0 = std::max(tileMinY, static_cast<int>(std::floor(tri.sMinY)));
                const int y1 = std::min(tileMaxY, static_cast<int>(std::ceil(tri.sMaxY)));

                for (int y = y0; y <= y1; ++y) {
                    const float py = static_cast<float>(y) + 0.5f;
                    for (int x = x0; x <= x1; ++x) {
                        const float px = static_cast<float>(x) + 0.5f;
                        const float b0 = ((tri.s1.x - px) * (tri.s2.y - py) - (tri.s1.y - py) * (tri.s2.x - px)) * tri.invArea;
                        const float b1 = ((tri.s2.x - px) * (tri.s0.y - py) - (tri.s2.y - py) * (tri.s0.x - px)) * tri.invArea;
                        const float b2 = 1.0f - b0 - b1;
                        if (b0 < 0.0f || b1 < 0.0f || b2 < 0.0f) continue;

                        const float z = b0 * tri.z0 + b1 * tri.z1 + b2 * tri.z2;
                        if (z < 0.0f || z > 1.0f) continue;
                        const std::size_t pidx = static_cast<std::size_t>(y) * rw + static_cast<std::size_t>(x);
                        // Allow thin BLEND facial decals (brow/lash/eyeline/highlight) a tiny depth epsilon so they layer cleanly on Face/Iris!
                        if (z > zBuffer[pidx] + 0.0018f) continue;

                        const float pw0 = b0 * tri.invW0;
                        const float pw1 = b1 * tri.invW1;
                        const float pw2 = b2 * tri.invW2;
                        const float invWSum = 1.0f / std::max(pw0 + pw1 + pw2, 1.0e-7f);
                        const float w0 = pw0 * invWSum;
                        const float w1 = pw1 * invWSum;
                        const float w2 = pw2 * invWSum;

                        const Vec3 worldPos = tri.world0 * w0 + tri.world1 * w1 + tri.world2 * w2;
                        const Vec3 worldNorm = normalize(tri.norm0 * w0 + tri.norm1 * w1 + tri.norm2 * w2);
                        const Vec2 uv = tri.uv0 * w0 + tri.uv1 * w1 + tri.uv2 * w2;
                        const Vec4 vCol = tri.col0 * w0 + tri.col1 * w1 + tri.col2 * w2;

                        Vec3 shadeOnly{};
                        float fragAlpha = 1.0f;
                        anime::VrmSurfaceCategory cat = anime::VrmSurfaceCategory::Generic;
                        anime::VrmAlphaMode aMode = anime::VrmAlphaMode::Opaque;
                        float aCutoff = 0.5f;
                        const Vec3 litFrag = shadeFragment(
                            tri, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
                            worldPos, worldNorm, uv, vCol, shadeOnly, fragAlpha, cat, aMode, aCutoff);

                        if (aMode == anime::VrmAlphaMode::Mask && fragAlpha < aCutoff) continue;
                        if (aMode == anime::VrmAlphaMode::Blend && fragAlpha < 0.02f) continue;

                        const bool isBlendDecal = (!tri.isOutlinePass && aMode == anime::VrmAlphaMode::Blend &&
                                                   cat != anime::VrmSurfaceCategory::HairBack);
                        if (!isBlendDecal && z >= zBuffer[pidx]) continue;

                        const float linDist = length(settings.camera.position - worldPos);

                        // Feature #3: Record dedicated hair depth & linear distance mask
                        if (!tri.isOutlinePass &&
                            (cat == anime::VrmSurfaceCategory::HairFrontBang || cat == anime::VrmSurfaceCategory::HairBack)) {
                            if (z < hairDepthMask[pidx]) {
                                hairDepthMask[pidx] = z;
                                hairLinearDist[pidx] = linDist;
                            }
                        }

                        if (isBlendDecal) {
                            hdrColor[pidx] = mix(hdrColor[pidx], litFrag, saturate(fragAlpha));
                            debugShadeBuf[pidx] = mix(debugShadeBuf[pidx], shadeOnly, saturate(fragAlpha));
                        } else {
                            // Feature #2: Stencil-Masked "See-Through" Eyes & Brows Over Hair Bangs!
                            // When HairFrontBang covers a pixel with STENCIL_BIT_EYE_BROW (0x01) set, render bang with alpha = 0.35-0.55!
                            if (!tri.isOutlinePass && settings.advancedAnime.stencilSeeThroughEyes &&
                                cat == anime::VrmSurfaceCategory::HairFrontBang && (stencilBuf[pidx] & 0x01u) != 0u) {
                                const float bangAlpha = clamp(settings.advancedAnime.bangOverEyeOpacity, 0.35f, 0.55f);
                                hdrColor[pidx] = mix(stencilEyeColor[pidx], litFrag, bangAlpha);
                            } else {
                                hdrColor[pidx] = litFrag;
                            }
                            debugShadeBuf[pidx] = shadeOnly;
                            zBuffer[pidx] = z;
                            matIdBuf[pidx] = tri.isOutlinePass ? 250u : static_cast<std::uint8_t>(tri.materialIndex & 0xFFu);
                            gBuffer[pidx] = {worldNorm.x, worldNorm.y, worldNorm.z, linDist};
                        }

                        // Set Stencil bits:
                        //   0x01 = EyeIris / EyeHighlight / FaceBrow / FaceLashLine
                        //   0x02 = FaceSkin
                        if (!tri.isOutlinePass) {
                            if (cat == anime::VrmSurfaceCategory::FaceSkin) {
                                stencilBuf[pidx] |= 0x02u;
                            } else if ((cat == anime::VrmSurfaceCategory::EyeIris ||
                                        cat == anime::VrmSurfaceCategory::EyeHighlight ||
                                        cat == anime::VrmSurfaceCategory::FaceBrow ||
                                        cat == anime::VrmSurfaceCategory::FaceLashLine) && fragAlpha > 0.22f) {
                                stencilBuf[pidx] |= 0x01u;
                                stencilEyeColor[pidx] = hdrColor[pidx];
                            }
                        }
                    }
                }
            }
        }
    });

    // 4b. Feature #3: Depth-Offset Screen-Space Hair-to-Face Cast Fringe Shadows!
    // Samples dedicated `hairDepthMask` offset along view-space light direction `(L_view.xy * offset)` on FaceSkin!
    if (settings.advancedAnime.screenSpaceHairShadow) {
        const Vec3 L_view = normalize(transformDirection(view, keyDir));
        const float pxScale = settings.advancedAnime.hairShadowPixelOffset * static_cast<float>(scale);
        // Move toward the light source in screen space (+L_view.x is right +X, +L_view.y is up -Y in screen space!)
        const int offX = static_cast<int>(std::round(L_view.x * pxScale));
        const int offY = static_cast<int>(std::round(-std::max(L_view.y, 0.35f) * pxScale));
        parallelRows(rh, [&](std::uint32_t y) {
            for (std::uint32_t x = 0; x < rw; ++x) {
                const std::size_t pidx = static_cast<std::size_t>(y) * rw + x;
                // Only shade visible FaceSkin pixels not already covered by hair (`hairDepthMask[pidx] > zBuffer[pidx] - 1e-4`)
                if ((stencilBuf[pidx] & 0x02u) != 0u && hairDepthMask[pidx] > zBuffer[pidx] - 1.0e-4f) {
                    const int sx = std::clamp(static_cast<int>(x) + offX, 0, static_cast<int>(rw) - 1);
                    const int sy = std::clamp(static_cast<int>(y) + offY, 0, static_cast<int>(rh) - 1);
                    const std::size_t casterIdx = static_cast<std::size_t>(sy) * rw + static_cast<std::size_t>(sx);
                    if (hairDepthMask[casterIdx] < zBuffer[pidx] - 0.0004f &&
                        std::abs(hairLinearDist[casterIdx] - gBuffer[pidx].w) < 0.16f) {
                        hdrColor[pidx] = hdrColor[pidx] * settings.advancedAnime.hairShadowTint;
                        debugShadeBuf[pidx] = debugShadeBuf[pidx] * settings.advancedAnime.hairShadowTint;
                    }
                }
            }
        });
    }

    // 5. Alpha-blended Wicked RibbonTrail Spirit Slash + Drifting Sakura Petals!
    for (const PreparedTriangle& tri : additiveTris) {
        const int x0 = std::max(0, static_cast<int>(std::floor(tri.sMinX)));
        const int x1 = std::min(static_cast<int>(rw) - 1, static_cast<int>(std::ceil(tri.sMaxX)));
        const int y0 = std::max(0, static_cast<int>(std::floor(tri.sMinY)));
        const int y1 = std::min(static_cast<int>(rh) - 1, static_cast<int>(std::ceil(tri.sMaxY)));

        for (int y = y0; y <= y1; ++y) {
            const float py = static_cast<float>(y) + 0.5f;
            for (int x = x0; x <= x1; ++x) {
                const float px = static_cast<float>(x) + 0.5f;
                const float b0 = ((tri.s1.x - px) * (tri.s2.y - py) - (tri.s1.y - py) * (tri.s2.x - px)) * tri.invArea;
                const float b1 = ((tri.s2.x - px) * (tri.s0.y - py) - (tri.s2.y - py) * (tri.s0.x - px)) * tri.invArea;
                const float b2 = 1.0f - b0 - b1;
                if (b0 < 0.0f || b1 < 0.0f || b2 < 0.0f) continue;

                const float z = b0 * tri.z0 + b1 * tri.z1 + b2 * tri.z2;
                const std::size_t pidx = static_cast<std::size_t>(y) * rw + static_cast<std::size_t>(x);
                if (z < 0.0f || z > zBuffer[pidx]) continue;

                const Vec2 uv = tri.uv0 * b0 + tri.uv1 * b1 + tri.uv2 * b2;
                const Vec4 vCol = tri.col0 * b0 + tri.col1 * b1 + tri.col2 * b2;
                if (tri.materialIndex == 98u) {
                    // EmittedParticleSystem Billboard: Radial 4-Point Anime Star Spark & Soft Blossom Glow
                    const float dx = (uv.x - 0.5f) * 2.0f;
                    const float dy = (uv.y - 0.5f) * 2.0f;
                    const float dist = std::sqrt(dx * dx + dy * dy);
                    if (dist >= 1.0f) continue;
                    const float radial = std::pow(1.0f - dist, 2.2f);
                    const float crossStar = std::exp(-std::abs(dx) * 8.5f) * std::exp(-std::abs(dy) * 1.65f) +
                                            std::exp(-std::abs(dy) * 8.5f) * std::exp(-std::abs(dx) * 1.65f);
                    const float core = std::exp(-dist * dist * 6.5f);
                    const float shape = saturate(radial * 0.55f + crossStar * 0.62f + core * 0.75f);
                    const float alpha = saturate(vCol.w * shape);
                    const Vec3 glow = mix(Vec3{vCol.x, vCol.y, vCol.z} * 1.55f, Vec3{1.0f, 0.98f, 0.96f} * 2.6f, core * 0.72f);
                    hdrColor[pidx] += glow * alpha;
                } else {
                    // Wicked RibbonTrail Spirit Slash: Luminous hot core along centerline (uv.y = 0.5)
                    const float core = std::exp(-std::pow((uv.y - 0.5f) * 4.8f, 2.0f));
                    const float streak = 0.65f + 0.35f * std::sin(uv.x * 26.0f - settings.elapsedSeconds * 8.0f);
                    const float alpha = saturate(vCol.w * (0.45f + 0.75f * core) * streak);
                    const Vec3 glow = mix(Vec3{vCol.x, vCol.y, vCol.z} * 1.45f, Vec3{1.0f, 0.96f, 0.98f} * 2.4f, core * 0.65f);
                    hdrColor[pidx] += glow * alpha;
                }
            }
        }
    }

    // Floating Sakura Petals (billboard.frag equivalent)
    for (int i = 0; i < 22; ++i) {
        const float fi = static_cast<float>(i);
        const float phase = settings.elapsedSeconds * 0.45f + fi * 2.39996f;
        const float radius = 0.62f + 0.95f * hash21({fi, 3.7f});
        const float yPos = 0.35f + std::fmod(fi * 0.29f + settings.elapsedSeconds * 0.22f, 2.55f);
        const Vec3 petalWorld{std::sin(phase) * radius, yPos, std::cos(phase * 0.92f) * radius * 0.85f};
        const Vec4 clip = viewProj * Vec4{petalWorld.x, petalWorld.y, petalWorld.z, 1.0f};
        if (clip.w <= 0.2f) continue;
        const float pz = clip.z / clip.w;
        const Vec2 center{(clip.x / clip.w * 0.5f + 0.5f) * fRW, (clip.y / clip.w * 0.5f + 0.5f) * fRH};
        const float radPx = (0.036f + 0.014f * static_cast<float>(i % 3)) * fRH / clip.w;
        const float rot = phase * 1.7f;
        const float cr = std::cos(rot), sr = std::sin(rot);

        const int x0 = std::max(0, static_cast<int>(center.x - radPx));
        const int x1 = std::min(static_cast<int>(rw) - 1, static_cast<int>(center.x + radPx));
        const int y0 = std::max(0, static_cast<int>(center.y - radPx));
        const int y1 = std::min(static_cast<int>(rh) - 1, static_cast<int>(center.y + radPx));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const std::size_t pidx = static_cast<std::size_t>(y) * rw + static_cast<std::size_t>(x);
                if (pz >= zBuffer[pidx]) continue;
                const float dx = (static_cast<float>(x) - center.x) / std::max(radPx, 1.0f);
                const float dy = (static_cast<float>(y) - center.y) / std::max(radPx, 1.0f);
                const float lx = dx * cr - dy * sr;
                const float ly = (dx * sr + dy * cr) * 1.45f;
                // Classic notched sakura petal SDF
                const float notch = ly > 0.2f ? std::abs(lx) * 0.45f : 0.0f;
                const float dist = std::sqrt(lx * lx * 1.6f + (ly - notch) * (ly - notch));
                if (dist < 0.85f) {
                    const float a = (1.0f - smoothstep(0.55f, 0.85f, dist)) * 0.86f;
                    const Vec3 pCol = (i % 3 == 0) ? Vec3{1.0f, 0.78f, 0.88f} : Vec3{1.0f, 0.62f, 0.78f};
                    hdrColor[pidx] = mix(hdrColor[pidx], pCol * 1.32f, a);
                }
            }
        }
    }

    // 5b. Second billboard pass: soft particles. Drawn after the opaque scene so the g-buffer's
    // linear distance is available, sorted back to front, and faded against that distance with
    // renderer::softParticleFade -- the exact function the GPU's second pass mirrors.
    if (settings.softParticles != nullptr && !settings.softParticles->empty()) {
        const float tanHalfFov = std::tan(radians(settings.camera.verticalFovDeg) * 0.5f);
        std::vector<const SoftParticle*> ordered;
        ordered.reserve(settings.softParticles->size());
        for (const SoftParticle& particle : *settings.softParticles) ordered.push_back(&particle);
        // Back to front: the far mist is laid down first.
        std::sort(ordered.begin(), ordered.end(), [&](const SoftParticle* a, const SoftParticle* b) {
            return length(a->position - settings.camera.position) > length(b->position - settings.camera.position);
        });
        for (const SoftParticle* particle : ordered) {
            const float particleDistance = length(particle->position - settings.camera.position);
            if (particleDistance < 0.05f) continue;
            Vec2 centre;
            if (!projectToScreen(viewProj, particle->position, fRW, fRH, centre)) continue;
            centre.y = fRH - centre.y; // image rows run downwards
            const float radiusPx = particle->size / (particleDistance * tanHalfFov) * (fRH * 0.5f);
            if (radiusPx < 0.5f) continue;
            const int x0 = std::max(0, static_cast<int>(centre.x - radiusPx));
            const int x1 = std::min(static_cast<int>(rw) - 1, static_cast<int>(centre.x + radiusPx));
            const int y0 = std::max(0, static_cast<int>(centre.y - radiusPx));
            const int y1 = std::min(static_cast<int>(rh) - 1, static_cast<int>(centre.y + radiusPx));
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    const std::size_t pidx = static_cast<std::size_t>(y) * rw + static_cast<std::size_t>(x);
                    const float dx = (static_cast<float>(x) + 0.5f - centre.x) / radiusPx;
                    const float dy = (static_cast<float>(y) + 0.5f - centre.y) / radiusPx;
                    const float radial = std::sqrt(dx * dx + dy * dy);
                    if (radial >= 1.0f) continue;
                    const float coverage = 1.0f - smoothstep(0.25f, 1.0f, radial);
                    const float fade = softParticleFade(gBuffer[pidx].w, particleDistance, particle->softRange);
                    const float alpha = particle->alpha * coverage * fade;
                    if (alpha < 0.002f) continue;
                    hdrColor[pidx] = mix(hdrColor[pidx], particle->colour, alpha);
                }
            }
        }
    }

    // 6. Downsample SSAA 2x2 -> Output Resolution (outW x outH) HDR + GBuffer
    const std::size_t outCount = static_cast<std::size_t>(outW) * outH;
    std::vector<Vec3> resolvedHdr(outCount);
    std::vector<Vec4> resolvedGBuf(outCount);
    std::vector<Vec3> resolvedShade(outCount);

    parallelRows(outH, [&](std::uint32_t y) {
        for (std::uint32_t x = 0; x < outW; ++x) {
            const std::size_t oidx = static_cast<std::size_t>(y) * outW + x;
            if (scale == 2u) {
                const std::size_t r0 = static_cast<std::size_t>(y * 2u) * rw + (x * 2u);
                const std::size_t r1 = r0 + 1u;
                const std::size_t r2 = r0 + rw;
                const std::size_t r3 = r2 + 1u;
                resolvedHdr[oidx] = (hdrColor[r0] + hdrColor[r1] + hdrColor[r2] + hdrColor[r3]) * 0.25f;
                resolvedShade[oidx] = (debugShadeBuf[r0] + debugShadeBuf[r1] + debugShadeBuf[r2] + debugShadeBuf[r3]) * 0.25f;
                resolvedGBuf[oidx] = (gBuffer[r0] + gBuffer[r1] + gBuffer[r2] + gBuffer[r3]) * 0.25f;
            } else {
                resolvedHdr[oidx] = hdrColor[oidx];
                resolvedShade[oidx] = debugShadeBuf[oidx];
                resolvedGBuf[oidx] = gBuffer[oidx];
            }
        }
    });

    // 7. Quarter-res Bloom Prefilter & Separable Blur for soft anime halation
    const std::uint32_t bw = std::max(outW / 2u, 1u);
    const std::uint32_t bh = std::max(outH / 2u, 1u);
    std::vector<Vec3> bloomA(static_cast<std::size_t>(bw) * bh, Vec3{0.0f, 0.0f, 0.0f});
    std::vector<Vec3> bloomB(static_cast<std::size_t>(bw) * bh, Vec3{0.0f, 0.0f, 0.0f});

    for (std::uint32_t y = 0; y < bh; ++y) {
        for (std::uint32_t x = 0; x < bw; ++x) {
            const Vec3 c = resolvedHdr[static_cast<std::size_t>(std::min(y * 2u, outH - 1u)) * outW + std::min(x * 2u, outW - 1u)];
            const float mx = std::max({c.x, c.y, c.z});
            if (mx > 0.98f) {
                bloomA[static_cast<std::size_t>(y) * bw + x] = c * ((mx - 0.98f) / mx);
            }
        }
    }
    static constexpr std::array<float, 9> kGauss{{0.05f, 0.09f, 0.12f, 0.15f, 0.18f, 0.15f, 0.12f, 0.09f, 0.05f}};
    for (std::uint32_t y = 0; y < bh; ++y) {
        for (std::uint32_t x = 0; x < bw; ++x) {
            Vec3 acc{};
            for (int k = -4; k <= 4; ++k) {
                const int sx = std::clamp(static_cast<int>(x) + k * 2, 0, static_cast<int>(bw) - 1);
                acc += bloomA[static_cast<std::size_t>(y) * bw + static_cast<std::size_t>(sx)] * kGauss[static_cast<std::size_t>(k + 4)];
            }
            bloomB[static_cast<std::size_t>(y) * bw + x] = acc;
        }
    }
    for (std::uint32_t y = 0; y < bh; ++y) {
        for (std::uint32_t x = 0; x < bw; ++x) {
            Vec3 acc{};
            for (int k = -4; k <= 4; ++k) {
                const int sy = std::clamp(static_cast<int>(y) + k * 2, 0, static_cast<int>(bh) - 1);
                acc += bloomB[static_cast<std::size_t>(sy) * bw + x] * kGauss[static_cast<std::size_t>(k + 4)];
            }
            bloomA[static_cast<std::size_t>(y) * bw + x] = acc;
        }
    }

    // Check sun screen projection for Anime Sun Lens Flare & Volumetric Light Shafts
    Vec2 sunUV{-10.0f, -10.0f};
    float sunVis = 0.0f;
    {
        const Vec3 sunWorld = settings.camera.position + keyDir * 100.0f;
        const Vec4 sunClip = viewProj * Vec4{sunWorld.x, sunWorld.y, sunWorld.z, 1.0f};
        if (sunClip.w > 0.0f) {
            sunUV = {sunClip.x / sunClip.w * 0.5f + 0.5f, sunClip.y / sunClip.w * 0.5f + 0.5f};
            if (sunUV.x > -0.25f && sunUV.x < 1.25f && sunUV.y > -0.25f && sunUV.y < 1.25f) {
                const int sx = std::clamp(static_cast<int>(sunUV.x * static_cast<float>(outW)), 0, static_cast<int>(outW) - 1);
                const int sy = std::clamp(static_cast<int>(sunUV.y * static_cast<float>(outH)), 0, static_cast<int>(outH) - 1);
                sunVis = resolvedGBuf[static_cast<std::size_t>(sy) * outW + static_cast<std::size_t>(sx)].w > 120.0f ? 1.0f : 0.25f;
            }
        }
    }

    // 8. Post-Process: Wicked Sobel Cartoon Outline + SSAO + DoF + Lens Flare + Bloom + Tone Mapping!
    ImageRGBA8 out;
    out.width = outW;
    out.height = outH;
    out.pixels.resize(outCount * 4u, 255u);

    auto sampleGBufClamped = [&](int x, int y) -> Vec4 {
        const int cx = std::clamp(x, 0, static_cast<int>(outW) - 1);
        const int cy = std::clamp(y, 0, static_cast<int>(outH) - 1);
        return resolvedGBuf[static_cast<std::size_t>(cy) * outW + static_cast<std::size_t>(cx)];
    };

    parallelRows(outH, [&](std::uint32_t y) {
        const int iy = static_cast<int>(y);
        const float uvY = (static_cast<float>(y) + 0.5f) / static_cast<float>(outH);
        for (std::uint32_t x = 0; x < outW; ++x) {
            const int ix = static_cast<int>(x);
            const float uvX = (static_cast<float>(x) + 0.5f) / static_cast<float>(outW);
            const std::size_t idx = static_cast<std::size_t>(y) * outW + x;

            // Wicked Engine 3x3 Sobel Depth + Normal Cartoon Edge Detector (outlinePS.hlsl)
            float sobelEdge = 0.0f;
            const Vec4 centerG = resolvedGBuf[idx];
            if (rig.config.cartoonSobelOutline && centerG.w < 120.0f) {
                const int step = std::max(1, static_cast<int>( std::round(rig.config.outlineThickness)));
                const float g00 = sampleGBufClamped(ix - step, iy - step).w;
                const float g01 = sampleGBufClamped(ix, iy - step).w;
                const float g02 = sampleGBufClamped(ix + step, iy - step).w;
                const float g10 = sampleGBufClamped(ix - step, iy).w;
                const float g12 = sampleGBufClamped(ix + step, iy).w;
                const float g20 = sampleGBufClamped(ix - step, iy + step).w;
                const float g21 = sampleGBufClamped(ix, iy + step).w;
                const float g22 = sampleGBufClamped(ix + step, iy + step).w;

                const float sx = -g00 - 2.0f * g01 - g02 + g20 + 2.0f * g21 + g22;
                const float sy = -g00 - 2.0f * g10 - g20 + g02 + 2.0f * g12 + g22;
                const float grad = std::sqrt(sx * sx + sy * sy);
                const float thresh = rig.config.outlineThreshold * centerG.w;
                const float dEdge = smoothstep(thresh, thresh * 2.1f + 0.02f, grad);

                const Vec3 nL = normalize(Vec3{sampleGBufClamped(ix - step, iy).x, sampleGBufClamped(ix - step, iy).y, sampleGBufClamped(ix - step, iy).z});
                const Vec3 nR = normalize(Vec3{sampleGBufClamped(ix + step, iy).x, sampleGBufClamped(ix + step, iy).y, sampleGBufClamped(ix + step, iy).z});
                const Vec3 nU = normalize(Vec3{sampleGBufClamped(ix, iy - step).x, sampleGBufClamped(ix, iy - step).y, sampleGBufClamped(ix, iy - step).z});
                const Vec3 nD = normalize(Vec3{sampleGBufClamped(ix, iy + step).x, sampleGBufClamped(ix, iy + step).y, sampleGBufClamped(ix, iy + step).z});
                const float normDiff = (1.0f - clamp(dot(nL, nR), -1.0f, 1.0f)) + (1.0f - clamp(dot(nU, nD), -1.0f, 1.0f));
                const float nEdge = smoothstep(0.62f, 1.15f, normDiff) * (1.0f - smoothstep(4.5f, 11.0f, centerG.w));
                sobelEdge = std::max(dEdge, nEdge * 0.72f);
            }

            // Diagnostic render modes for Engine Breakdown
            if (settings.debugView == RenderDebugView::WorldNormalsAndSobel) {
                const Vec3 nVis = centerG.w < 120.0f
                    ? Vec3{centerG.x * 0.5f + 0.5f, centerG.y * 0.5f + 0.5f, centerG.z * 0.5f + 0.5f}
                    : Vec3{0.10f, 0.12f, 0.20f};
                const Vec3 edgeMix = mix(nVis, Vec3{1.0f, 0.36f, 0.68f}, sobelEdge);
                out.pixels[idx * 4 + 0] = static_cast<std::uint8_t>(saturate(edgeMix.x) * 255.0f);
                out.pixels[idx * 4 + 1] = static_cast<std::uint8_t>(saturate(edgeMix.y) * 255.0f);
                out.pixels[idx * 4 + 2] = static_cast<std::uint8_t>(saturate(edgeMix.z) * 255.0f);
                continue;
            }
            if (settings.debugView == RenderDebugView::ToonAndCapsuleShadow) {
                Vec3 sCol = powVec3(clampVec3(resolvedShade[idx], 0.0f, 1.0f), 1.0f / 2.2f);
                sCol = mix(sCol, Vec3{0.08f, 0.04f, 0.12f}, sobelEdge * 0.85f);
                out.pixels[idx * 4 + 0] = static_cast<std::uint8_t>(saturate(sCol.x) * 255.0f);
                out.pixels[idx * 4 + 1] = static_cast<std::uint8_t>(saturate(sCol.y) * 255.0f);
                out.pixels[idx * 4 + 2] = static_cast<std::uint8_t>(saturate(sCol.z) * 255.0f);
                continue;
            }

            Vec3 col = resolvedHdr[idx];

            // Feature #8a: Variance-Minimizing Kuwahara Painterly Filter on Distant Background Sky/Shrine!
            // Produces a hand-painted Makoto Shinkai gouache aesthetic on backgrounds while keeping foreground VRM character sharp.
            if (settings.advancedAnime.kuwaharaBackground && centerG.w > 3.6f) {
                const int R = std::clamp(settings.advancedAnime.kuwaharaRadius, 2, 5);
                static constexpr int qOffX[4][2]{{-1, 0}, {0, 1}, {-1, 0}, {0, 1}};
                static constexpr int qOffY[4][2]{{-1, 0}, {-1, 0}, {0, 1}, {0, 1}};
                float bestVar = 1.0e9f;
                Vec3 bestMean = col;
                for (int q = 0; q < 4; ++q) {
                    Vec3 sum{0.0f, 0.0f, 0.0f};
                    float sumL = 0.0f, sumL2 = 0.0f;
                    int cnt = 0;
                    for (int dy = qOffY[q][0] * R; dy <= qOffY[q][1] * R; ++dy) {
                        const int sy = std::clamp(iy + dy, 0, static_cast<int>(outH) - 1);
                        for (int dx = qOffX[q][0] * R; dx <= qOffX[q][1] * R; ++dx) {
                            const int sx = std::clamp(ix + dx, 0, static_cast<int>(outW) - 1);
                            const std::size_t sIdx = static_cast<std::size_t>(sy) * outW + static_cast<std::size_t>(sx);
                            // Exclude foreground character samples so character silhouette never bleeds into sky
                            if (resolvedGBuf[sIdx].w < 3.2f) continue;
                            const Vec3 c = resolvedHdr[sIdx];
                            const float l = luma(c);
                            sum += c;
                            sumL += l;
                            sumL2 += l * l;
                            ++cnt;
                        }
                    }
                    if (cnt >= 2) {
                        const float invN = 1.0f / static_cast<float>(cnt);
                        const float meanL = sumL * invN;
                        const float var = std::max(0.0f, sumL2 * invN - meanL * meanL);
                        if (var < bestVar) {
                            bestVar = var;
                            bestMean = sum * invN;
                        }
                    }
                }
                const float bgBlend = smoothstep(3.6f, 5.2f, centerG.w);
                col = mix(col, bestMean, bgBlend * 0.88f);
            }

            // Bokeh Depth of Field (when enabled, keeps character crisp while softly blurring distant shrine/sky)
            if (rig.config.dofEnabled) {
                const float focusDist = length(settings.camera.position - settings.camera.target);
                const float coc = saturate((std::abs(centerG.w - focusDist) - 1.1f) / 3.8f);
                if (coc > 0.04f) {
                    Vec3 dofAcc = col;
                    float wSum = 1.0f;
                    const float rPx = coc * 5.0f;
                    for (int tap = 0; tap < 8; ++tap) {
                        const float ang = static_cast<float>(tap) * (2.0f * kPi / 8.0f);
                        const int sx = std::clamp(ix + static_cast<int>(std::cos(ang) * rPx), 0, static_cast<int>(outW) - 1);
                        const int sy = std::clamp(iy + static_cast<int>(std::sin(ang) * rPx), 0, static_cast<int>(outH) - 1);
                        dofAcc += resolvedHdr[static_cast<std::size_t>(sy) * outW + static_cast<std::size_t>(sx)];
                        wSum += 1.0f;
                    }
                    col = mix(col, dofAcc / wSum, coc * 0.85f);
                }
            }

            // Composite Wicked Sobel Cartoon Outline
            if (sobelEdge > 0.01f) {
                const Vec3 ink{rig.config.outlineColor.x, rig.config.outlineColor.y, rig.config.outlineColor.z};
                col = mix(col, ink, sobelEdge * rig.config.outlineColor.w);
            }

            // Bloom + Warm Anime Film Halation
            const Vec3 bSample = bloomA[static_cast<std::size_t>(std::min(y / 2u, bh - 1u)) * bw + std::min(x / 2u, bw - 1u)];
            col += Vec3{bSample.x * 0.42f, bSample.y * 0.33f, bSample.z * 0.36f};

            // Anime Sun Lens Flare & Volumetric Shafts when sun is in view
            if (sunVis > 0.01f && rig.config.lightShaftsEnabled) {
                const Vec2 dSun{(uvX - sunUV.x) * aspect, uvY - sunUV.y};
                const float distSun = length(dSun);
                const float ang = std::atan2(dSun.y, dSun.x);
                const float rays = std::pow(std::abs(std::cos(ang * 3.0f)), 12.0f) * std::exp(-distSun * 4.2f);
                const float streak = std::exp(-std::sqrt(dSun.x * dSun.x * 0.08f + dSun.y * dSun.y * 36.0f) * 3.2f);
                col += mood.keyLightColor * ((rays * 0.35f + streak * 0.24f) * sunVis * rig.config.lightShaftsDensity * 2.0f);
            }

            // Exposure & Tone Mapping
            col = col * 1.12f;
            if (rig.config.toneMapMode == 0) col = acesToneMap(col);
            else if (rig.config.toneMapMode == 2) col = uchimuraToneMap(col);
            else col = agxToneMap(col);

            // Subtle split toning & vibrance
            const float lum = luma(col);
            const Vec3 split = mix(Vec3{0.96f, 0.97f, 1.06f}, Vec3{1.03f, 1.01f, 0.97f}, smoothstep(0.15f, 0.85f, lum));
            col = col * mix(Vec3{1.0f, 1.0f, 1.0f}, split, 0.35f);
            const float sat = std::max({col.x, col.y, col.z}) - std::min({col.x, col.y, col.z});
            col = mix(Vec3{lum, lum, lum}, col, 1.0f + 0.14f * (1.0f - sat));

            // Gentle cinematic vignette
            const float vigDist = length(Vec2{uvX - 0.5f, uvY - 0.5f}) * 1.414f;
            col = col * (1.0f - smoothstep(0.52f, 1.18f, vigDist) * 0.16f);

            // Feature #8b: 45-Degree Rotated Manga Halftone Shadow Screentones in Deep Shadows
            if (settings.advancedAnime.halftoneScreentones && centerG.w < 120.0f) {
                const float curLum = luma(col);
                if (curLum < 0.48f) {
                    const float sc = settings.advancedAnime.screentoneScale;
                    const float pxRot = (uvX * aspect * 0.7071f - uvY * 0.7071f) * sc;
                    const float pyRot = (uvX * aspect * 0.7071f + uvY * 0.7071f) * sc;
                    const float fx = std::abs(pxRot - std::floor(pxRot) - 0.5f) * 2.0f;
                    const float fy = std::abs(pyRot - std::floor(pyRot) - 0.5f) * 2.0f;
                    const float dotDist = std::sqrt(fx * fx + fy * fy);
                    const float dotRadius = clamp((0.48f - curLum) * 1.85f, 0.0f, 0.82f);
                    if (dotDist < dotRadius) {
                        col = col * 0.72f;
                    }
                }
            }

            // Feature #8c: Radial Manga Speed Lines around Action Focal Point
            if (settings.advancedAnime.radialSpeedLines) {
                const float dx = (uvX - 0.5f) * aspect;
                const float dy = (uvY - 0.42f);
                const float r = std::sqrt(dx * dx + dy * dy);
                const float theta = std::atan2(dy, dx);
                const float spike = std::sin(theta * 98.0f + std::sin(theta * 19.0f) * 3.2f);
                const float edgeMask = smoothstep(0.42f, 0.86f, r) * smoothstep(0.84f, 0.99f, spike);
                col = mix(col, Vec3{1.0f, 0.96f, 0.99f}, edgeMask * settings.advancedAnime.speedLineIntensity);
            }

            // Feature #8d: 2-Frame Black-and-White Inverted Threshold "Impact Frame" on Critical Hits!
            if (settings.advancedAnime.impactFrameFlash) {
                const float dx = (uvX - 0.48f) * aspect;
                const float dy = (uvY - 0.42f);
                const float r = std::sqrt(dx * dx + dy * dy);
                const float theta = std::atan2(dy, dx);
                const float slashBurst = smoothstep(0.82f, 0.99f, std::sin(theta * 64.0f)) * smoothstep(0.22f, 0.80f, r);
                const float bwLum = luma(col) + slashBurst * 0.38f + sobelEdge * 0.55f;
                float stark = (bwLum > 0.48f) ? 1.0f : 0.02f;
                if (settings.advancedAnime.impactFrameInverted) {
                    stark = 1.02f - stark; // Frame 2 of 2-frame impact flash inverts black <-> white!
                }
                col = Vec3{stark, stark * 0.97f, stark * 0.99f};
            }

            // Optional Split-Screen HDR10 ST.2084 PQ Nit Scope on Right Half (ITU-R BT.2408 Monitor Scope)
            if (settings.visualizeHDR10NitScope && uvX >= 0.52f) {
                const Vec3 hdr2020 = HDR10OutputEncoder::rec709ToRec2020(resolvedHdr[idx]);
                const float nits = (0.2627f * hdr2020.x + 0.6780f * hdr2020.y + 0.0593f * hdr2020.z) * 203.0f;
                col = HDR10OutputEncoder::falseColorNitHeatmap(nits);
                if (std::abs(uvX - 0.52f) < 0.003f) col = {1.0f, 0.92f, 0.98f};
            }

            // Linear -> sRGB gamma
            col = powVec3(clampVec3(col, 0.0f, 1.0f), 1.0f / 2.2f);

            out.pixels[idx * 4 + 0] = static_cast<std::uint8_t>(saturate(col.x) * 255.0f);
            out.pixels[idx * 4 + 1] = static_cast<std::uint8_t>(saturate(col.y) * 255.0f);
            out.pixels[idx * 4 + 2] = static_cast<std::uint8_t>(saturate(col.z) * 255.0f);
        }
    });

    // 8b. Optional VK_KHR_fragment_shading_rate 16x16 Adaptive VRS Classification & Heatmap Overlay!
    if (settings.visualizeVRSHeatmap || settings.outVrsTelemetry != nullptr) {
        std::vector<float> resolvedLinDepth(outCount);
        std::vector<std::uint8_t> resolvedHeroMask(outCount, 0u);
        for (std::uint32_t y = 0u; y < outH; ++y) {
            for (std::uint32_t x = 0u; x < outW; ++x) {
                const std::size_t oidx = static_cast<std::size_t>(y) * outW + x;
                resolvedLinDepth[oidx] = resolvedGBuf[oidx].w;
                const std::size_t ridx = (scale == 2u)
                    ? (static_cast<std::size_t>(y * 2u) * rw + (x * 2u))
                    : oidx;
                if (stencilBuf[ridx] != 0u || matIdBuf[ridx] == 250u) {
                    resolvedHeroMask[oidx] = 1u;
                }
            }
        }
        VariableRateShadingImage vrs{};
        vrs.classifyFrame(out.pixels.data(), resolvedLinDepth.data(), resolvedHeroMask.data(), outW, outH);
        if (settings.outVrsTelemetry != nullptr) {
            *settings.outVrsTelemetry = vrs.telemetry();
        }
        if (settings.visualizeVRSHeatmap) {
            const std::uint32_t vrsEndW = settings.visualizeHDR10NitScope ? (outW * 52u / 100u) : outW;
            ImageRGBA8 subImg = out;
            vrs.compositeHeatmapOverlay(subImg.pixels.data(), outW, outH, 0.34f);
            for (std::uint32_t y = 0u; y < outH; ++y) {
                std::memcpy(&out.pixels[(static_cast<std::size_t>(y) * outW) * 4u],
                            &subImg.pixels[(static_cast<std::size_t>(y) * outW) * 4u],
                            static_cast<std::size_t>(vrsEndW) * 4u);
            }
        }
    }

    // 8c. Optional DDGI 3D Irradiance Probe Grid Sphere Gizmos!
    if (settings.drawDDGIProbeGizmos && settings.ddgiVolume != nullptr) {
        const float fw = static_cast<float>(outW);
        const float fh = static_cast<float>(outH);
        const DDGIVolumeDesc& vd = settings.ddgiVolume->descriptor();
        for (int pz = 0; pz < vd.countZ; ++pz) {
            for (int py = 0; py < vd.countY; ++py) {
                for (int px = 0; px < vd.countX; ++px) {
                    const Vec3 pWorld = settings.ddgiVolume->probeWorldPosition(px, py, pz);
                    if (length(pWorld - Vec3{0.0f, 1.0f, 0.0f}) > 4.8f) continue;
                    Vec2 s2d{};
                    if (!projectToScreen(viewProj, pWorld, fw, fh, s2d)) continue;
                    const int cx = static_cast<int>(s2d.x);
                    const int cy = static_cast<int>(s2d.y);
                    if (cx < 6 || cy < 6 || cx >= static_cast<int>(outW) - 6 || cy >= static_cast<int>(outH) - 6) continue;
                    const float pDist = length(settings.camera.position - pWorld);
                    if (pDist > resolvedGBuf[static_cast<std::size_t>(cy) * outW + static_cast<std::size_t>(cx)].w + 0.05f) continue;
                    const Vec3 irr = settings.ddgiVolume->sampleIndirectIrradiance(pWorld, normalize(settings.camera.position - pWorld), settings.camera.position);
                    const Vec3 pRgb = powVec3(clampVec3(irr * 1.6f + Vec3{0.12f, 0.08f, 0.14f}, 0.0f, 1.0f), 1.0f / 2.2f);
                    for (int dy = -5; dy <= 5; ++dy) {
                        for (int dx = -5; dx <= 5; ++dx) {
                            const int d2 = dx * dx + dy * dy;
                            if (d2 > 25) continue;
                            const bool ring = (d2 >= 16);
                            const std::size_t idx = (static_cast<std::size_t>(cy + dy) * outW + static_cast<std::size_t>(cx + dx)) * 4u;
                            out.pixels[idx + 0u] = static_cast<std::uint8_t>((ring ? 0.98f : pRgb.x) * 255.0f);
                            out.pixels[idx + 1u] = static_cast<std::uint8_t>((ring ? 0.86f : pRgb.y) * 255.0f);
                            out.pixels[idx + 2u] = static_cast<std::uint8_t>((ring ? 0.96f : pRgb.z) * 255.0f);
                        }
                    }
                }
            }
        }
    }

    // 9. Optional Wicked Engine DummyVisualizer / Editor Debug Gizmo Overlay!
    if (rig.config.drawDebugGizmos || settings.debugView == RenderDebugView::WickedGizmoOverlay) {
        const float fw = static_cast<float>(outW);
        const float fh = static_cast<float>(outH);

        // Draw Sphere & Capsule Colliders in emerald green
        for (const anime::SpringCollider& col : rig.springs.colliders) {
            if (col.shape == anime::ColliderShape::Plane) continue;
            constexpr int kSegs = 28;
            for (int plane = 0; plane < 2; ++plane) {
                for (int s = 0; s < kSegs; ++s) {
                    const float a0 = static_cast<float>(s) * (2.0f * kPi / static_cast<float>(kSegs));
                    const float a1 = static_cast<float>(s + 1) * (2.0f * kPi / static_cast<float>(kSegs));
                    const Vec3 off0 = (plane == 0)
                        ? Vec3{std::cos(a0) * col.worldRadius, std::sin(a0) * col.worldRadius, 0.0f}
                        : Vec3{0.0f, std::sin(a0) * col.worldRadius, std::cos(a0) * col.worldRadius};
                    const Vec3 off1 = (plane == 0)
                        ? Vec3{std::cos(a1) * col.worldRadius, std::sin(a1) * col.worldRadius, 0.0f}
                        : Vec3{0.0f, std::sin(a1) * col.worldRadius, std::cos(a1) * col.worldRadius};
                    Vec2 p0{}, p1{};
                    if (projectToScreen(viewProj, col.worldCenter + off0, fw, fh, p0) &&
                        projectToScreen(viewProj, col.worldCenter + off1, fw, fh, p1)) {
                        drawLine2D(out, p0, p1, {0.20f, 0.98f, 0.58f, 0.78f}, 1.4f);
                    }
                }
            }
            if (col.shape == anime::ColliderShape::Capsule) {
                Vec2 b0{}, b1{};
                if (projectToScreen(viewProj, col.worldCenter, fw, fh, b0) &&
                    projectToScreen(viewProj, col.worldTail, fw, fh, b1)) {
                    drawLine2D(out, b0, b1, {0.20f, 0.98f, 0.58f, 0.90f}, 2.0f);
                }
            }
        }

        // Draw SpringBone Verlet chains in electric cyan + golden tail joints
        for (const anime::SpringNode& sn : rig.springs.nodes) {
            Vec2 r2d{}, t2d{};
            if (projectToScreen(viewProj, sn.worldRoot, fw, fh, r2d) &&
                projectToScreen(viewProj, sn.currentTail, fw, fh, t2d)) {
                drawLine2D(out, r2d, t2d, {0.22f, 0.90f, 1.0f, 0.95f}, 2.2f);
                drawLine2D(out, t2d - Vec2{3.0f, 0.0f}, t2d + Vec2{3.0f, 0.0f}, {1.0f, 0.85f, 0.22f, 1.0f}, 3.0f);
            }
        }

        // Draw Humanoid Head & Eye LookAt gaze rays in warm gold/magenta
        if (rig.humanoid.lookAtEnabled) {
            Vec2 head2d{}, target2d{};
            if (projectToScreen(viewProj, rig.headWorldPosition + Vec3{0.0f, 0.0f, 0.22f}, fw, fh, head2d) &&
                projectToScreen(viewProj, rig.humanoid.lookAtTarget, fw, fh, target2d)) {
                drawLine2D(out, head2d, target2d, {1.0f, 0.74f, 0.20f, 0.90f}, 2.0f);
                drawLine2D(out, target2d - Vec2{7.0f, 0.0f}, target2d + Vec2{7.0f, 0.0f}, {1.0f, 0.35f, 0.75f, 0.95f}, 2.0f);
                drawLine2D(out, target2d - Vec2{0.0f, 7.0f}, target2d + Vec2{0.0f, 7.0f}, {1.0f, 0.35f, 0.75f, 0.95f}, 2.0f);
            }
        }

        // Draw Two-Bone Foot IK chains in violet
        for (const anime::TwoBoneIKChain* ik : {&rig.leftFootIK, &rig.rightFootIK}) {
            Vec2 pRoot{}, pMid{}, pEnd{};
            if (projectToScreen(viewProj, transformPoint(rig.lastRootMatrix, ik->rootPos), fw, fh, pRoot) &&
                projectToScreen(viewProj, transformPoint(rig.lastRootMatrix, ik->midPos), fw, fh, pMid) &&
                projectToScreen(viewProj, transformPoint(rig.lastRootMatrix, ik->endPos), fw, fh, pEnd)) {
                drawLine2D(out, pRoot, pMid, {0.82f, 0.48f, 1.0f, 0.92f}, 2.2f);
                drawLine2D(out, pMid, pEnd, {0.82f, 0.48f, 1.0f, 0.92f}, 2.2f);
            }
        }
    }

    // 9b. Optional Funnel-Smoothed NavMesh A* Path Visualization!
    if (settings.navPathDebug != nullptr && settings.navPathDebug->size() >= 2u) {
        const float fw = static_cast<float>(outW);
        const float fh = static_cast<float>(outH);
        for (std::size_t i = 0u; i + 1u < settings.navPathDebug->size(); ++i) {
            Vec2 a2d{}, b2d{};
            if (projectToScreen(viewProj, (*settings.navPathDebug)[i] + Vec3{0.0f, 0.06f, 0.0f}, fw, fh, a2d) &&
                projectToScreen(viewProj, (*settings.navPathDebug)[i + 1u] + Vec3{0.0f, 0.06f, 0.0f}, fw, fh, b2d)) {
                drawLine2D(out, a2d, b2d, {0.25f, 1.0f, 0.72f, 0.95f}, 2.8f);
                drawLine2D(out, a2d - Vec2{4.0f, 0.0f}, a2d + Vec2{4.0f, 0.0f}, {1.0f, 0.92f, 0.32f, 1.0f}, 3.2f);
            }
        }
    }

    return out;
}

ImageRGBA8 SoftwareRenderer::composeQuadBreakdown(const ImageRGBA8& topLeft, const ImageRGBA8& topRight,
                                                  const ImageRGBA8& bottomLeft, const ImageRGBA8& bottomRight,
                                                  const char* labelTL, const char* labelTR,
                                                  const char* labelBL, const char* labelBR) {
    const std::uint32_t qw = topLeft.width;
    const std::uint32_t qh = topLeft.height;
    ImageRGBA8 quad;
    quad.width = qw * 2u;
    quad.height = qh * 2u;
    quad.pixels.resize(static_cast<std::size_t>(quad.width) * quad.height * 4u, 255u);

    auto blit = [&](const ImageRGBA8& src, std::uint32_t dstX, std::uint32_t dstY) {
        for (std::uint32_t y = 0; y < std::min(qh, src.height); ++y) {
            std::memcpy(&quad.pixels[(static_cast<std::size_t>(dstY + y) * quad.width + dstX) * 4u],
                        &src.pixels[(static_cast<std::size_t>(y) * src.width) * 4u],
                        static_cast<std::size_t>(std::min(qw, src.width)) * 4u);
        }
    };

    ImageRGBA8 tl = topLeft, tr = topRight, bl = bottomLeft, br = bottomRight;
    drawBadgeText(tl, 18, 18, labelTL, 2);
    drawBadgeText(tr, 18, 18, labelTR, 2);
    drawBadgeText(bl, 18, 18, labelBL, 2);
    drawBadgeText(br, 18, 18, labelBR, 2);

    blit(tl, 0u, 0u);
    blit(tr, qw, 0u);
    blit(bl, 0u, qh);
    blit(br, qw, qh);

    // Clean 2px divider crosshair
    for (std::uint32_t y = 0; y < quad.height; ++y) {
        for (int dx = -1; dx <= 1; ++dx) {
            const int x = static_cast<int>(qw) + dx;
            if (x >= 0 && x < static_cast<int>(quad.width)) {
                const std::size_t i = (static_cast<std::size_t>(y) * quad.width + static_cast<std::size_t>(x)) * 4u;
                quad.pixels[i + 0] = 36; quad.pixels[i + 1] = 42; quad.pixels[i + 2] = 68;
            }
        }
    }
    for (std::uint32_t x = 0; x < quad.width; ++x) {
        for (int dy = -1; dy <= 1; ++dy) {
            const int y = static_cast<int>(qh) + dy;
            if (y >= 0 && y < static_cast<int>(quad.height)) {
                const std::size_t i = (static_cast<std::size_t>(y) * quad.width + x) * 4u;
                quad.pixels[i + 0] = 36; quad.pixels[i + 1] = 42; quad.pixels[i + 2] = 68;
            }
        }
    }
    return quad;
}

// Dependency-free standard PNG encoder (stored DEFLATE blocks + Adler32 + CRC32).
bool SoftwareRenderer::savePng(const std::string& path, const ImageRGBA8& image) {
    if (image.width == 0 || image.height == 0 || image.pixels.size() < static_cast<std::size_t>(image.width) * image.height * 4u) {
        return false;
    }

    auto crc32 = [](const std::uint8_t* data, std::size_t len) noexcept -> std::uint32_t {
        std::uint32_t crc = 0xFFFFFFFFu;
        for (std::size_t i = 0; i < len; ++i) {
            crc ^= data[i];
            for (int k = 0; k < 8; ++k) {
                crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
            }
        }
        return ~crc;
    };

    std::vector<std::uint8_t> rawScanlines;
    const std::size_t rowBytes = static_cast<std::size_t>(image.width) * 4u;
    rawScanlines.reserve((rowBytes + 1u) * image.height);
    for (std::uint32_t y = 0; y < image.height; ++y) {
        rawScanlines.push_back(0u); // filter type 0 (None)
        const auto* rowPtr = &image.pixels[static_cast<std::size_t>(y) * rowBytes];
        rawScanlines.insert(rawScanlines.end(), rowPtr, rowPtr + rowBytes);
    }

    // Wrap rawScanlines in valid zlib stream (CMF=0x78, FLG=0x01 + uncompressed DEFLATE blocks + Adler32)
    std::vector<std::uint8_t> zlibData;
    zlibData.reserve(rawScanlines.size() + (rawScanlines.size() / 65535u + 2u) * 5u + 6u);
    zlibData.push_back(0x78u);
    zlibData.push_back(0x01u);

    std::uint32_t s1 = 1u;
    std::uint32_t s2 = 0u;
    for (std::uint8_t b : rawScanlines) {
        s1 = (s1 + b) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    const std::uint32_t adler = (s2 << 16) | s1;

    std::size_t offset = 0;
    while (offset < rawScanlines.size()) {
        const std::size_t remain = rawScanlines.size() - offset;
        const std::uint16_t blockLen = static_cast<std::uint16_t>(std::min<std::size_t>(remain, 65535u));
        const bool isFinal = (offset + blockLen == rawScanlines.size());
        zlibData.push_back(isFinal ? 0x01u : 0x00u);
        zlibData.push_back(static_cast<std::uint8_t>(blockLen & 0xFFu));
        zlibData.push_back(static_cast<std::uint8_t>((blockLen >> 8) & 0xFFu));
        const std::uint16_t nlen = static_cast<std::uint16_t>(~blockLen);
        zlibData.push_back(static_cast<std::uint8_t>(nlen & 0xFFu));
        zlibData.push_back(static_cast<std::uint8_t>((nlen >> 8) & 0xFFu));
        zlibData.insert(zlibData.end(),
                        rawScanlines.begin() + static_cast<std::ptrdiff_t>(offset),
                        rawScanlines.begin() + static_cast<std::ptrdiff_t>(offset + blockLen));
        offset += blockLen;
    }
    zlibData.push_back(static_cast<std::uint8_t>((adler >> 24) & 0xFFu));
    zlibData.push_back(static_cast<std::uint8_t>((adler >> 16) & 0xFFu));
    zlibData.push_back(static_cast<std::uint8_t>((adler >> 8) & 0xFFu));
    zlibData.push_back(static_cast<std::uint8_t>(adler & 0xFFu));

    std::vector<std::uint8_t> png;
    png.reserve(zlibData.size() + 128u);
    const std::array<std::uint8_t, 8> sig{{137u, 80u, 78u, 71u, 13u, 10u, 26u, 10u}};
    for (std::uint8_t b : sig) png.push_back(b);

    auto writeU32BE = [&](std::vector<std::uint8_t>& buf, std::uint32_t v) {
        buf.push_back(static_cast<std::uint8_t>((v >> 24) & 0xFFu));
        buf.push_back(static_cast<std::uint8_t>((v >> 16) & 0xFFu));
        buf.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFFu));
        buf.push_back(static_cast<std::uint8_t>(v & 0xFFu));
    };

    auto writeChunk = [&](const char type[4], const std::uint8_t* payload, std::size_t len) {
        writeU32BE(png, static_cast<std::uint32_t>(len));
        const std::size_t typeStart = png.size();
        png.push_back(static_cast<std::uint8_t>(type[0]));
        png.push_back(static_cast<std::uint8_t>(type[1]));
        png.push_back(static_cast<std::uint8_t>(type[2]));
        png.push_back(static_cast<std::uint8_t>(type[3]));
        for (std::size_t k = 0; k < len; ++k) {
            png.push_back(payload[k]);
        }
        const std::uint32_t c = crc32(&png[typeStart], 4u + len);
        writeU32BE(png, c);
    };

    std::vector<std::uint8_t> ihdr;
    writeU32BE(ihdr, image.width);
    writeU32BE(ihdr, image.height);
    ihdr.push_back(8u); // bit depth 8
    ihdr.push_back(6u); // RGBA
    ihdr.push_back(0u);
    ihdr.push_back(0u);
    ihdr.push_back(0u);
    writeChunk("IHDR", ihdr.data(), ihdr.size());
    writeChunk("IDAT", zlibData.data(), zlibData.size());
    writeChunk("IEND", nullptr, 0u);

    std::ofstream file(path, std::ios::binary);
    if (!file) return false;
    file.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    return static_cast<bool>(file);
}

} // namespace sakura::renderer
