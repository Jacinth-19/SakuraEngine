#include "sakura/renderer/SurfaceLibrary.hpp"

#include "sakura/renderer/PostProcessStack.hpp" // lightmapSrgbEncode: one sRGB curve for the engine

#include <algorithm>
#include <cmath>

namespace sakura::renderer {
namespace {

inline float clamp01(float v) noexcept { return std::clamp(v, 0.0f, 1.0f); }

std::uint8_t toByte(float value) noexcept {
    return static_cast<std::uint8_t>(std::lround(clamp01(value) * 255.0f));
}

// Deterministic hash noise -- no RNG state, same bytes on every run and every machine.
float hash2(std::uint32_t x, std::uint32_t y, std::uint32_t seed) noexcept {
    std::uint32_t h = x * 374761393u + y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    h ^= h >> 16u;
    return static_cast<float>(h & 0xFFFFFFu) / 16777215.0f;
}

float valueNoise(float x, float y, std::uint32_t seed) noexcept {
    const float fx = std::floor(x);
    const float fy = std::floor(y);
    const float tx = x - fx;
    const float ty = y - fy;
    const float sx = tx * tx * (3.0f - 2.0f * tx);
    const float sy = ty * ty * (3.0f - 2.0f * ty);
    const std::uint32_t ix = static_cast<std::uint32_t>(static_cast<std::int32_t>(fx));
    const std::uint32_t iy = static_cast<std::uint32_t>(static_cast<std::int32_t>(fy));
    const float a = hash2(ix, iy, seed);
    const float b = hash2(ix + 1u, iy, seed);
    const float c = hash2(ix, iy + 1u, seed);
    const float d = hash2(ix + 1u, iy + 1u, seed);
    return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sy;
}

float fbm(float x, float y, std::uint32_t seed, int octaves) noexcept {
    float sum = 0.0f;
    float amplitude = 0.5f;
    float frequency = 1.0f;
    float normalisation = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amplitude * valueNoise(x * frequency, y * frequency, seed + static_cast<std::uint32_t>(i) * 17u);
        normalisation += amplitude;
        amplitude *= 0.5f;
        frequency *= 2.0f;
    }
    return normalisation > 0.0f ? sum / normalisation : 0.0f;
}

std::vector<float> heightField(std::uint32_t size, std::uint32_t seed, float weaveCells, float grain) {
    std::vector<float> height(static_cast<std::size_t>(size) * size, 0.0f);
    for (std::uint32_t y = 0; y < size; ++y) {
        for (std::uint32_t x = 0; x < size; ++x) {
            const float u = static_cast<float>(x) / static_cast<float>(size);
            const float v = static_cast<float>(y) / static_cast<float>(size);
            // A cell pattern (cloth/ceramic tiling) plus fine grain that breaks up highlights.
            const float cu = u * weaveCells - std::floor(u * weaveCells);
            const float cv = v * weaveCells - std::floor(v * weaveCells);
            const float cellX = std::fabs(cu - 0.5f) * 2.0f;
            const float cellY = std::fabs(cv - 0.5f) * 2.0f;
            const float cell = 1.0f - std::sqrt(cellX * cellX + cellY * cellY);
            const float broad = fbm(u * weaveCells * 1.5f, v * weaveCells * 1.5f, seed, 3);
            const float fine = fbm(u * 96.0f, v * 96.0f, seed + 91u, 2);
            height[static_cast<std::size_t>(y) * size + x] =
                cell * 0.45f + broad * 0.40f + (fine - 0.5f) * grain * 0.55f;
        }
    }
    return height;
}

float sampleHeight(const std::vector<float>& height, std::uint32_t size, int x, int y) {
    const int wrappedX = ((x % static_cast<int>(size)) + static_cast<int>(size)) % static_cast<int>(size);
    const int clampedY = std::clamp(y, 0, static_cast<int>(size) - 1);
    return height[static_cast<std::size_t>(clampedY) * size + static_cast<std::size_t>(wrappedX)];
}

// Bilinear fetch from one RGBA8 level (u wraps, v clamps), decoded to linear.
Vec3 fetchLevel(const std::vector<std::uint8_t>& level, std::uint32_t width, std::uint32_t height,
                float u, float v) noexcept {
    if (level.empty() || width == 0u || height == 0u) return Vec3{};
    const float px = u * static_cast<float>(width) - 0.5f;
    const float py = v * static_cast<float>(height) - 0.5f;
    const int x0 = static_cast<int>(std::floor(px));
    const int y0 = static_cast<int>(std::floor(py));
    const float tx = px - static_cast<float>(x0);
    const float ty = py - static_cast<float>(y0);

    const auto sample = [&](int x, int y) {
        const int wx = ((x % static_cast<int>(width)) + static_cast<int>(width)) % static_cast<int>(width);
        const int cy = std::clamp(y, 0, static_cast<int>(height) - 1);
        const std::size_t index = (static_cast<std::size_t>(cy) * width + static_cast<std::size_t>(wx)) * 4u;
        Vec3 out{static_cast<float>(level[index]) / 255.0f, static_cast<float>(level[index + 1u]) / 255.0f,
                 static_cast<float>(level[index + 2u]) / 255.0f};
        // sRGB -> linear per channel.
        const auto linearise = [](float c) {
            return (c <= 0.04045f) ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        };
        return Vec3{linearise(out.x), linearise(out.y), linearise(out.z)};
    };

    const Vec3 a = sample(x0, y0);
    const Vec3 b = sample(x0 + 1, y0);
    const Vec3 c = sample(x0, y0 + 1);
    const Vec3 d = sample(x0 + 1, y0 + 1);
    const Vec3 top = a + (b - a) * tx;
    const Vec3 bottom = c + (d - c) * tx;
    return top + (bottom - top) * ty;
}

} // namespace

// ---------------------------------------------------------------------------
// Surfaces
// ---------------------------------------------------------------------------
bool SurfaceSet::valid() const noexcept {
    const std::size_t expected = static_cast<std::size_t>(size) * size * 4u;
    return size > 0u && albedo.size() == expected && normal.size() == expected && roughnessAo.size() == expected;
}

SurfaceSet makeSurfaceSet(std::uint32_t size, std::uint32_t seed, float weaveCells, float grain, Vec3 tint) {
    SurfaceSet set;
    set.size = size;
    if (size == 0u) return set;

    const std::size_t texels = static_cast<std::size_t>(size) * size;
    set.albedo.assign(texels * 4u, 255u);
    set.normal.assign(texels * 4u, 255u);
    set.roughnessAo.assign(texels * 4u, 255u);

    const std::vector<float> height = heightField(size, seed, weaveCells, grain);
    float minHeight = height[0];
    float maxHeight = height[0];
    for (float h : height) {
        minHeight = std::min(minHeight, h);
        maxHeight = std::max(maxHeight, h);
    }
    const float span = std::max(maxHeight - minHeight, 1.0e-4f);
    const float texelStep = 1.0f / static_cast<float>(size);

    for (std::uint32_t y = 0; y < size; ++y) {
        for (std::uint32_t x = 0; x < size; ++x) {
            const std::size_t index = (static_cast<std::size_t>(y) * size + x) * 4u;
            const float normalised = (height[static_cast<std::size_t>(y) * size + x] - minHeight) / span;

            // Albedo: mid-grey detail that a material colour factor tints, with a faint warm/cool
            // drift so cloth and porcelain do not read as the same flat plastic.
            const float shift = (normalised - 0.5f) * 0.38f;
            set.albedo[index + 0u] = toByte(0.80f + shift * tint.x);
            set.albedo[index + 1u] = toByte(0.78f + shift * tint.y);
            set.albedo[index + 2u] = toByte(0.75f + shift * tint.z);
            set.albedo[index + 3u] = 255u;

            // Tangent-space normal from the height gradient (central differences, wrapped in x).
            const float dx = sampleHeight(height, size, static_cast<int>(x) + 1, static_cast<int>(y)) -
                             sampleHeight(height, size, static_cast<int>(x) - 1, static_cast<int>(y));
            const float dy = sampleHeight(height, size, static_cast<int>(x), static_cast<int>(y) + 1) -
                             sampleHeight(height, size, static_cast<int>(x), static_cast<int>(y) - 1);
            const float strength = 0.8f;
            Vec3 n = normalize(Vec3{-dx * strength / (span * texelStep * 2.0f),
                                    -dy * strength / (span * texelStep * 2.0f), 1.0f});
            set.normal[index + 0u] = toByte(n.x * 0.5f + 0.5f);
            set.normal[index + 1u] = toByte(n.y * 0.5f + 0.5f);
            set.normal[index + 2u] = toByte(n.z * 0.5f + 0.5f);
            set.normal[index + 3u] = 255u;

            // Roughness rises in the valleys (polished high spots), AO darkens the same valleys.
            const float roughness = std::clamp(0.32f + (1.0f - normalised) * 0.28f + (grain - 0.35f) * 0.10f, 0.05f, 1.0f);
            const float ao = std::clamp(0.62f + normalised * 0.38f, 0.0f, 1.0f);
            set.roughnessAo[index + 0u] = toByte(roughness);
            set.roughnessAo[index + 1u] = toByte(ao);
            set.roughnessAo[index + 2u] = toByte(normalised);
            set.roughnessAo[index + 3u] = 255u;
        }
    }
    return set;
}

// ---------------------------------------------------------------------------
// Environment
// ---------------------------------------------------------------------------
void directionToEquirect(Vec3 direction, float& u, float& v) noexcept {
    const Vec3 d = normalize(direction);
    u = 0.5f + std::atan2(d.z, d.x) * kInvTwoPi;
    u -= std::floor(u); // wrap into [0, 1)
    v = 0.5f - std::asin(std::clamp(d.y, -1.0f, 1.0f)) * kInvPi;
    v = std::clamp(v, 0.0f, 1.0f);
}

Vec3 equirectToDirection(float u, float v) noexcept {
    const float phi = (u - 0.5f) * 6.28318530718f;
    const float theta = (0.5f - v) * 3.14159265359f;
    const float cosTheta = std::cos(theta);
    return Vec3{cosTheta * std::cos(phi), std::sin(theta), cosTheta * std::sin(phi)};
}

std::size_t EnvironmentMap::totalBytes() const noexcept {
    std::size_t total = 0;
    for (const EnvironmentLevel& level : levels) total += level.pixels.size();
    return total;
}

EnvironmentMap makeSkyRadiance(std::uint32_t width, std::uint32_t height, Vec3 zenith, Vec3 horizon, Vec3 ground,
                               Vec3 sunDirection, Vec3 sunColor, std::uint32_t mipLevels, float sunIntensity,
                               float sunSharpness) {
    EnvironmentMap map;
    if (width == 0u || height == 0u) return map;
    map.width = width;
    map.height = height;

    std::vector<Vec3> radiance(static_cast<std::size_t>(width) * height);
    const Vec3 sun = normalize(sunDirection);
    for (std::uint32_t y = 0; y < height; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(height);
        for (std::uint32_t x = 0; x < width; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(width);
            const Vec3 dir = equirectToDirection(u, v);

            // Sky gradient: ground -> horizon -> zenith, the same three colours the sky quad uses.
            const float up = dir.y;
            Vec3 colour = (up >= 0.0f) ? mix(horizon, zenith, std::pow(std::clamp(up, 0.0f, 1.0f), 0.72f))
                                       : mix(horizon, ground, std::pow(std::clamp(-up, 0.0f, 1.0f), 0.55f));

            // Sun disc + a soft glow, so reflections carry the key light rather than a flat gradient.
            const float cosAngle = std::max(0.0f, dot(dir, sun));
            const float disc = std::pow(cosAngle, sunSharpness);
            const float glow = std::pow(cosAngle, 18.0f) * 0.35f;
            colour = colour + sunColor * (disc * sunIntensity + glow);

            // A faint ground bounce keeps the lower hemisphere from going black in reflections.
            colour = colour + ground * (0.18f * std::max(0.0f, -up));
            radiance[static_cast<std::size_t>(y) * width + x] = colour;
        }
    }

    map.levels.push_back({width, height, encodeEquirectRgba8(radiance)});

    // Prefiltered chain: blur, then halve. Each level is a wider lobe at half the resolution, which
    // is exactly what the GPU's trilinear sampler needs to turn roughness into a mip lookup.
    const std::uint32_t levels = std::max(1u, mipLevels);
    std::uint32_t levelWidth = width;
    std::uint32_t levelHeight = height;
    for (std::uint32_t level = 1; level < levels; ++level) {
        if (levelWidth <= 1u || levelHeight <= 1u) break;

        // 4x4 box blur at the current resolution, wrapping in u and clamping in v.
        std::vector<Vec3> blurred(radiance.size(), Vec3{});
        for (std::uint32_t y = 0; y < levelHeight; ++y) {
            for (std::uint32_t x = 0; x < levelWidth; ++x) {
                Vec3 sum{};
                float count = 0.0f;
                for (int oy = -1; oy <= 2; ++oy) {
                    const int sy = std::clamp(static_cast<int>(y) + oy, 0, static_cast<int>(levelHeight) - 1);
                    for (int ox = -1; ox <= 2; ++ox) {
                        const int sx = ((static_cast<int>(x) + ox) % static_cast<int>(levelWidth) +
                                        static_cast<int>(levelWidth)) % static_cast<int>(levelWidth);
                        sum = sum + radiance[static_cast<std::size_t>(sy) * levelWidth + sx];
                        count += 1.0f;
                    }
                }
                blurred[static_cast<std::size_t>(y) * levelWidth + x] = sum * (1.0f / std::max(count, 1.0f));
            }
        }

        // Halve: 2x2 average into the next level's grid.
        const std::uint32_t nextWidth = std::max(1u, levelWidth / 2u);
        const std::uint32_t nextHeight = std::max(1u, levelHeight / 2u);
        std::vector<Vec3> reduced(static_cast<std::size_t>(nextWidth) * nextHeight, Vec3{});
        for (std::uint32_t y = 0; y < nextHeight; ++y) {
            for (std::uint32_t x = 0; x < nextWidth; ++x) {
                Vec3 sum{};
                float count = 0.0f;
                for (std::uint32_t oy = 0; oy < 2u; ++oy) {
                    const std::uint32_t sy = std::min(y * 2u + oy, levelHeight - 1u);
                    for (std::uint32_t ox = 0; ox < 2u; ++ox) {
                        const std::uint32_t sx = std::min(x * 2u + ox, levelWidth - 1u);
                        sum = sum + blurred[static_cast<std::size_t>(sy) * levelWidth + sx];
                        count += 1.0f;
                    }
                }
                reduced[static_cast<std::size_t>(y) * nextWidth + x] = sum * (1.0f / std::max(count, 1.0f));
            }
        }

        radiance = std::move(reduced);
        levelWidth = nextWidth;
        levelHeight = nextHeight;
        map.levels.push_back({levelWidth, levelHeight, encodeEquirectRgba8(radiance)});
    }
    return map;
}

EnvironmentMap makeUniformEnvironment(std::uint32_t width, std::uint32_t height, Vec3 colour) {
    EnvironmentMap map;
    if (width == 0u || height == 0u) return map;
    map.width = width;
    map.height = height;
    std::vector<Vec3> texels(static_cast<std::size_t>(width) * height, colour);
    map.levels.push_back({width, height, encodeEquirectRgba8(texels)});
    return map;
}

Vec3 sampleEquirect(const EnvironmentMap& map, Vec3 direction, float lod) noexcept {
    if (!map.valid()) return Vec3{};
    float u = 0.0f;
    float v = 0.0f;
    directionToEquirect(direction, u, v);

    const float maxLod = static_cast<float>(map.mipCount()) - 1.0f;
    const float clampedLod = std::clamp(lod, 0.0f, maxLod);
    const std::uint32_t low = static_cast<std::uint32_t>(std::floor(clampedLod));
    const std::uint32_t high = std::min(low + 1u, map.mipCount() - 1u);
    const float blend = clampedLod - static_cast<float>(low);

    const EnvironmentLevel& lowLevel = map.levels[low];
    const Vec3 a = fetchLevel(lowLevel.pixels, lowLevel.width, lowLevel.height, u, v);
    if (blend <= 0.0f || low == high) return a;
    const EnvironmentLevel& highLevel = map.levels[high];
    const Vec3 b = fetchLevel(highLevel.pixels, highLevel.width, highLevel.height, u, v);
    return mix(a, b, blend);
}

std::vector<Vec3> irradianceEquirect(const EnvironmentMap& radiance, std::uint32_t width, std::uint32_t height) {
    std::vector<Vec3> result;
    if (!radiance.valid() || width == 0u || height == 0u) return result;
    result.assign(static_cast<std::size_t>(width) * height, Vec3{});

    const EnvironmentLevel& source = radiance.levels.front();
    // Integrate against level 0 (the caller passes a small map so this stays cheap).
    for (std::uint32_t y = 0; y < height; ++y) {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(height);
        for (std::uint32_t x = 0; x < width; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(width);
            const Vec3 normalDir = equirectToDirection(u, v);

            Vec3 sum{};
            float weight = 0.0f;
            for (std::uint32_t sy = 0; sy < source.height; ++sy) {
                const float sv = (static_cast<float>(sy) + 0.5f) / static_cast<float>(source.height);
                // Solid angle per texel row. `theta` is measured from the equator, so the row factor
                // is cos(theta) (= sin of the polar angle from +Y); using sin(theta) here overweights
                // the poles and inflated the convolution by ~1.57x until the test caught it.
                const float theta = (0.5f - sv) * 3.14159265359f;
                const float rowFactor = std::max(std::cos(theta), 0.0f);
                const float dOmega = (3.14159265359f / static_cast<float>(source.height)) *
                                     (6.28318530718f / static_cast<float>(source.width)) * rowFactor;
                for (std::uint32_t sx = 0; sx < source.width; ++sx) {
                    const float su = (static_cast<float>(sx) + 0.5f) / static_cast<float>(source.width);
                    const Vec3 lightDir = equirectToDirection(su, sv);
                    const float cosine = std::max(0.0f, dot(normalDir, lightDir));
                    if (cosine <= 0.0f) continue;
                    sum = sum + fetchLevel(source.pixels, source.width, source.height, su, sv) * (cosine * dOmega);
                    weight += cosine * dOmega;
                }
            }
            // Store E / pi so a uniform environment of radiance L returns exactly L: the material then
            // does albedo * irradiance, which is the same integral the GLSL side performs by sampling.
            result[static_cast<std::size_t>(y) * width + x] = sum * kInvPi;
            (void)weight;
        }
    }
    return result;
}

std::vector<std::uint8_t> encodeEquirectRgba8(const std::vector<Vec3>& texels) {
    std::vector<std::uint8_t> rgba(texels.size() * 4u, 255u);
    for (std::size_t i = 0; i < texels.size(); ++i) {
        rgba[i * 4u + 0u] = static_cast<std::uint8_t>(std::lround(lightmapSrgbEncode(texels[i].x) * 255.0f));
        rgba[i * 4u + 1u] = static_cast<std::uint8_t>(std::lround(lightmapSrgbEncode(texels[i].y) * 255.0f));
        rgba[i * 4u + 2u] = static_cast<std::uint8_t>(std::lround(lightmapSrgbEncode(texels[i].z) * 255.0f));
        rgba[i * 4u + 3u] = 255u;
    }
    return rgba;
}

} // namespace sakura::renderer
