#include "sakura/renderer/PostProcessStack.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sakura::renderer {
namespace {

inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
inline Vec3 vmin(Vec3 a, Vec3 b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
inline Vec3 vmax(Vec3 a, Vec3 b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }

// Radical-inverse (van der Corput) sequence: the standard low-discrepancy TAA jitter.
float radicalInverse(std::uint32_t index, std::uint32_t base) {
    float result = 0.0f;
    float inv = 1.0f / static_cast<float>(base);
    float factor = inv;
    while (index > 0u) {
        result += static_cast<float>(index % base) * factor;
        index /= base;
        factor *= inv;
    }
    return result;
}

inline Vec2 normalize2(Vec2 v) {
    const float len = std::sqrt(v.x * v.x + v.y * v.y);
    return (len > 1.0e-6f) ? Vec2{v.x / len, v.y / len} : Vec2{1.0f, 0.0f};
}

void tangentBasis(Vec3 normal, Vec3& t1, Vec3& t2) {
    const Vec3 helper = (std::abs(normal.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    t1 = normalize(cross(helper, normal));
    t2 = cross(normal, t1);
}

// View-space position for a pixel, given a linear depth. Used by AO and by the projector.
bool projectToPixel(const PostCamera& camera, std::uint32_t width, std::uint32_t height, Vec3 worldPosition,
                    float& outX, float& outY, float& outViewZ) {
    const Vec3 rel = worldPosition - camera.position;
    const float viewZ = dot(rel, camera.forward);
    if (viewZ <= camera.nearPlane) return false;
    const float viewX = dot(rel, camera.right);
    const float viewY = dot(rel, camera.up);
    const float ndcX = viewX / (viewZ * camera.tanHalfFovY * camera.aspect);
    const float ndcY = viewY / (viewZ * camera.tanHalfFovY);
    outX = (ndcX * 0.5f + 0.5f) * static_cast<float>(width) - 0.5f;
    outY = (0.5f - ndcY * 0.5f) * static_cast<float>(height) - 0.5f;
    outViewZ = viewZ;
    return outX >= 0.0f && outY >= 0.0f && outX < static_cast<float>(width) - 1.0f &&
           outY < static_cast<float>(height) - 1.0f;
}

} // namespace

// ---------------------------------------------------------------------------
// Frames
// ---------------------------------------------------------------------------
Vec3 viewPositionFromDepth(const PostCamera& camera, std::uint32_t width, std::uint32_t height, std::uint32_t x,
                           std::uint32_t y, float linearDepth) {
    if (width == 0u || height == 0u) return {};
    const float ndcX = (2.0f * (static_cast<float>(x) + 0.5f) / static_cast<float>(width) - 1.0f) *
                       camera.tanHalfFovY * camera.aspect;
    const float ndcY = (1.0f - 2.0f * (static_cast<float>(y) + 0.5f) / static_cast<float>(height)) * camera.tanHalfFovY;
    return {ndcX * linearDepth, ndcY * linearDepth, linearDepth};
}

// ---------------------------------------------------------------------------
// TAA
// ---------------------------------------------------------------------------
Vec2 haltonJitter(std::uint32_t frameIndex, std::uint32_t sampleCount) {
    const std::uint32_t index = (frameIndex % std::max(1u, sampleCount)) + 1u;
    return {radicalInverse(index, 2u) - 0.5f, radicalInverse(index, 3u) - 0.5f};
}

ColorFrame taaResolve(const ColorFrame& current, const DepthNormalFrame& depth, const std::vector<Vec2>& velocityPixels,
                      TaaHistory& history, const TaaSettings& settings) {
    ColorFrame out = current;
    if (!current.valid() || !depth.valid()) return out;

    const std::uint32_t w = current.width;
    const std::uint32_t h = current.height;
    const bool haveHistory = history.valid && history.color.width == w && history.color.height == h &&
                             history.depth.size() == depth.linearDepth.size();
    const float blend = std::clamp(settings.historyBlend, 0.0f, 1.0f);

    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * w + x;
            const float currentDepth = depth.linearDepth[i];
            Vec3 result = current.pixels[i];

            if (haveHistory && currentDepth > 0.0f && history.depth[i] > 0.0f) {
                const float relative = std::abs(currentDepth - history.depth[i]) / std::max(currentDepth, 1.0e-4f);
                const Vec2 velocity = (i < velocityPixels.size()) ? velocityPixels[i] : Vec2{0.0f, 0.0f};
                const bool reprojectedOffscreen = std::abs(velocity.x) > settings.velocityRejectPixels ||
                                                  std::abs(velocity.y) > settings.velocityRejectPixels;
                if (relative <= settings.depthReject && !reprojectedOffscreen) {
                    Vec3 historic = history.color.pixels[i];
                    if (settings.neighbourhoodClamp) {
                        // Clamp the history to the local colour box: this is what removes the
                        // long smeared trail behind a fast-moving highlight.
                        Vec3 lo = current.pixels[i];
                        Vec3 hi = current.pixels[i];
                        for (int dy = -1; dy <= 1; ++dy) {
                            for (int dx = -1; dx <= 1; ++dx) {
                                const int sx = static_cast<int>(x) + dx;
                                const int sy = static_cast<int>(y) + dy;
                                if (sx < 0 || sy < 0 || sx >= static_cast<int>(w) || sy >= static_cast<int>(h)) continue;
                                const Vec3& c = current.at(static_cast<std::uint32_t>(sx), static_cast<std::uint32_t>(sy));
                                lo = vmin(lo, c);
                                hi = vmax(hi, c);
                            }
                        }
                        historic = {std::clamp(historic.x, lo.x, hi.x), std::clamp(historic.y, lo.y, hi.y),
                                    std::clamp(historic.z, lo.z, hi.z)};
                    }
                    result = {historic.x + (current.pixels[i].x - historic.x) * blend,
                              historic.y + (current.pixels[i].y - historic.y) * blend,
                              historic.z + (current.pixels[i].z - historic.z) * blend};
                }
            }
            out.pixels[i] = result;
        }
    }

    history.color = out;
    history.depth = depth.linearDepth;
    history.frameIndex++;
    history.valid = true;
    return out;
}

// ---------------------------------------------------------------------------
// GTAO
// ---------------------------------------------------------------------------
std::vector<float> gtaoOcclusion(const DepthNormalFrame& frame, const PostCamera& camera, const GtaoSettings& settings) {
    std::vector<float> visibility;
    if (!frame.valid()) return visibility;
    visibility.assign(frame.linearDepth.size(), 1.0f);

    const std::uint32_t w = frame.width;
    const std::uint32_t h = frame.height;
    const int slices = std::max(1, settings.slices);
    const int steps = std::max(1, settings.steps);
    const float radius = std::max(0.05f, settings.radiusMeters);

    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * w + x;
            const float depth = frame.linearDepth[i];
            if (depth <= 0.0f) continue; // background stays open

            const Vec3 normal = frame.normal[i];
            const Vec3 viewPos = viewPositionFromDepth(camera, w, h, x, y, depth);
            const Vec3 worldPos = camera.position + camera.right * viewPos.x + camera.up * viewPos.y +
                                  camera.forward * viewPos.z;
            Vec3 t1, t2;
            tangentBasis(normal, t1, t2);

            float occlusion = 0.0f;
            for (int s = 0; s < slices; ++s) {
                const float angle = (static_cast<float>(s) + 0.5f) * 6.2831853f / static_cast<float>(slices);
                const float offset = radicalInverse(static_cast<std::uint32_t>(s) + 1u, 2u) * 0.7f;
                const Vec3 dir = t1 * std::cos(angle + offset) + t2 * std::sin(angle + offset);
                for (int k = 0; k < steps; ++k) {
                    const float t = (static_cast<float>(k) + 0.5f) / static_cast<float>(steps);
                    const Vec3 probe = worldPos + dir * (radius * t) + normal * (settings.bias + radius * 0.01f);
                    float px = 0.0f, py = 0.0f, probeZ = 0.0f;
                    if (!projectToPixel(camera, w, h, probe, px, py, probeZ)) continue;
                    const auto ix = static_cast<std::uint32_t>(px + 0.5f);
                    const auto iy = static_cast<std::uint32_t>(py + 0.5f);
                    const float sceneDepth = frame.linearDepth[static_cast<std::size_t>(iy) * w + ix];
                    if (sceneDepth <= 0.0f) continue; // open sky: no occlusion
                    const float delta = probeZ - sceneDepth;
                    if (delta <= settings.bias) continue;
                    if (delta > radius * settings.depthCutoff && delta > probeZ * 0.1f) continue; // separate surface
                    const float falloff = 1.0f - clamp01(t);
                    const float contribution = clamp01(1.0f - delta / radius) * falloff;
                    occlusion += contribution;
                }
            }

            const float normalised = occlusion / (static_cast<float>(slices) * static_cast<float>(steps));
            const float open = clamp01(1.0f - normalised * settings.intensity);
            visibility[i] = std::pow(open, std::max(0.2f, settings.power));
        }
    }
    return visibility;
}

void applyOcclusion(ColorFrame& color, const std::vector<float>& visibility) {
    if (!color.valid() || visibility.size() != color.pixels.size()) return;
    for (std::size_t i = 0; i < color.pixels.size(); ++i) {
        color.pixels[i] = color.pixels[i] * std::clamp(visibility[i], 0.0f, 1.0f);
    }
}

// ---------------------------------------------------------------------------
// DOF + motion blur
// ---------------------------------------------------------------------------
float circleOfConfusion(float linearDepth, const DofSettings& settings) {
    const float s = std::max(linearDepth, 0.05f);
    const float f = std::max(1.0f, settings.focalLengthMm) * 0.001f;
    const float aperture = std::max(0.5f, settings.fStop);
    const float focus = std::max(settings.focusDistance, f * 1.5f);
    // Thin-lens CoC diameter on the sensor (m), then converted to pixels for a 24 mm-tall frame
    // rendered at `imageHeightPixels` rows.
    // Standard thin-lens CoC: c = (f^2 / (N (s - f))) * |s - s_focus| / s_focus.
    const float cocMeters = (f * f / (aperture * std::max(s - f, 1.0e-4f))) *
                            (std::abs(s - focus) / focus);
    const float pixels = cocMeters * (settings.imageHeightPixels / 0.024f);
    const float signedPixels = (s > focus) ? pixels : -pixels;
    return std::clamp(signedPixels, -settings.maxCocPixels, settings.maxCocPixels);
}

ColorFrame bokehDof(const ColorFrame& color, const std::vector<float>& depth, const DofSettings& settings,
                    int tapCount) {
    ColorFrame out = color;
    if (!color.valid() || depth.size() != color.pixels.size()) return out;
    const int taps = std::max(4, tapCount);
    const std::uint32_t w = color.width;
    const std::uint32_t h = color.height;

    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * w + x;
            const float d = depth[i];
            if (d <= 0.0f) continue;
            const float coc = circleOfConfusion(d, settings);
            const float radiusPixels = std::abs(coc) * 0.5f;
            if (radiusPixels < 0.5f) continue;

            Vec3 sum = color.pixels[i];
            float weightSum = 1.0f;
            for (int t = 0; t < taps; ++t) {
                const float r = radiusPixels * std::sqrt((static_cast<float>(t) + 0.5f) / static_cast<float>(taps));
                const float theta = static_cast<float>(t) * 2.39996323f; // golden angle
                const int sx = static_cast<int>(std::lround(static_cast<float>(x) + std::cos(theta) * r));
                const int sy = static_cast<int>(std::lround(static_cast<float>(y) + std::sin(theta) * r));
                if (sx < 0 || sy < 0 || sx >= static_cast<int>(w) || sy >= static_cast<int>(h)) continue;
                const std::size_t j = static_cast<std::size_t>(sy) * w + static_cast<std::uint32_t>(sx);
                const float sampleDepth = depth[j];
                if (sampleDepth <= 0.0f) continue;
                // A sample contributes if its own CoC is wide enough to reach this pixel
                // (scatter-as-gather); this keeps a sharp foreground from being smeared.
                const float sampleCoc = std::abs(circleOfConfusion(sampleDepth, settings));
                const float weight = std::clamp((sampleCoc - r) / std::max(sampleCoc, 1.0f) + 0.35f, 0.0f, 1.0f);
                if (weight <= 0.0f) continue;
                sum = sum + color.pixels[j] * weight;
                weightSum += weight;
            }
            out.pixels[i] = sum * (1.0f / weightSum);
        }
    }
    return out;
}

ColorFrame motionBlur(const ColorFrame& color, const std::vector<Vec2>& velocityPixels, int sampleCount) {
    ColorFrame out = color;
    if (!color.valid() || velocityPixels.size() != color.pixels.size()) return out;
    const int samples = std::max(2, sampleCount);
    const std::uint32_t w = color.width;
    const std::uint32_t h = color.height;

    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * w + x;
            const Vec2 v = velocityPixels[i];
            if (std::abs(v.x) < 0.5f && std::abs(v.y) < 0.5f) continue;
            Vec3 sum{};
            int taken = 0;
            for (int s = 0; s < samples; ++s) {
                const float t = static_cast<float>(s) / static_cast<float>(samples - 1) - 1.0f; // -1..0
                const int sx = static_cast<int>(std::lround(static_cast<float>(x) + v.x * t));
                const int sy = static_cast<int>(std::lround(static_cast<float>(y) + v.y * t));
                if (sx < 0 || sy < 0 || sx >= static_cast<int>(w) || sy >= static_cast<int>(h)) continue;
                sum = sum + color.at(static_cast<std::uint32_t>(sx), static_cast<std::uint32_t>(sy));
                ++taken;
            }
            if (taken > 0) out.pixels[i] = sum * (1.0f / static_cast<float>(taken));
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Fog
// ---------------------------------------------------------------------------
float fogOpticalDepth(Vec3 cameraPosition, Vec3 worldPosition, const FogSettings& settings) {
    const Vec3 delta = worldPosition - cameraPosition;
    const float length = sakura::length(delta);
    if (length < 1.0e-5f) return 0.0f;
    const float k = std::max(0.0f, settings.heightFalloff);
    const float rho0 = std::max(0.0f, settings.density) * std::exp(-k * (cameraPosition.y - settings.groundY));
    const float dy = delta.y;
    if (k < 1.0e-4f) return rho0 * length;
    // Integral of an exponential height profile along the (linear) camera->point segment.
    const float factor = std::abs(dy) < 1.0e-4f ? length : length * (1.0f - std::exp(-k * dy)) / (k * dy);
    return std::max(0.0f, rho0 * factor);
}

float henyeyGreenstein(float cosTheta, float g) {
    const float gg = std::clamp(g, -0.95f, 0.95f);
    const float denom = std::max(1.0e-4f, 1.0f + gg * gg - 2.0f * gg * cosTheta);
    return (1.0f - gg * gg) / (4.0f * 3.14159265f * denom * std::sqrt(denom));
}

Vec3 applyFog(Vec3 radiance, Vec3 worldPosition, const PostCamera& camera, Vec3 sunDirection,
              const FogSettings& settings) {
    const float opticalDepth = fogOpticalDepth(camera.position, worldPosition, settings);
    const float transmittance = std::exp(-opticalDepth);
    const Vec3 viewDir = normalize(worldPosition - camera.position);
    // The forward-scatter peak is what reads as a light shaft when the sun is behind the fog.
    const float phase = henyeyGreenstein(dot(viewDir, normalize(sunDirection)), settings.anisotropy) * 4.0f;
    const float sunTerm = settings.sunScatterStrength * std::max(0.0f, phase);
    const Vec3 inScatter = settings.inscatter * (1.0f + 0.75f * sunTerm);
    return radiance * transmittance + inScatter * (1.0f - transmittance);
}

// ---------------------------------------------------------------------------
// Water
// ---------------------------------------------------------------------------
namespace {
inline float wavePhase(const GerstnerWave& wave, Vec2 point, float time) {
    const float k = 6.2831853f / std::max(0.1f, wave.wavelength);
    const Vec2 dir = (sakura::length(wave.direction) > 1.0e-5f) ? normalize2(wave.direction) : Vec2{1.0f, 0.0f};
    return k * (dir.x * point.x + dir.y * point.y) - wave.speed * k * time;
}
} // namespace

float waterHeight(const std::vector<GerstnerWave>& waves, Vec2 point, float time) {
    float height = 0.0f;
    for (const GerstnerWave& wave : waves) height += wave.amplitude * std::sin(wavePhase(wave, point, time));
    return height;
}

Vec3 waterNormal(const std::vector<GerstnerWave>& waves, Vec2 point, float time) {
    Vec2 gradient{0.0f, 0.0f};
    for (const GerstnerWave& wave : waves) {
        const float k = 6.2831853f / std::max(0.1f, wave.wavelength);
        const Vec2 dir = (sakura::length(wave.direction) > 1.0e-5f) ? normalize2(wave.direction) : Vec2{1.0f, 0.0f};
        const float slope = wave.amplitude * k * std::cos(wavePhase(wave, point, time));
        gradient.x += slope * dir.x;
        gradient.y += slope * dir.y;
    }
    return normalize(Vec3{-gradient.x, 1.0f, -gradient.y});
}

float waterFoam(const std::vector<GerstnerWave>& waves, Vec2 point, float time) {
    // Gerstner crest compression: the Jacobian collapses where waves add up, and that is where
    // real foam appears. `Q * A * k` is the per-wave pinch.
    float pinch = 0.0f;
    for (const GerstnerWave& wave : waves) {
        const float k = 6.2831853f / std::max(0.1f, wave.wavelength);
        pinch += wave.steepness * wave.amplitude * k * std::sin(wavePhase(wave, point, time));
    }
    return clamp01(pinch);
}

Vec3 shadeWater(Vec3 viewDirection, Vec3 normal, Vec3 skyColor, const WaterSettings& settings) {
    const Vec3 n = normalize(normal);
    const Vec3 v = normalize(viewDirection);
    const float cosTheta = clamp01(dot(n, v));
    const float fresnel = 0.02f + 0.98f * std::pow(1.0f - cosTheta, 5.0f);
    const Vec3 reflection = skyColor * fresnel;
    const Vec3 body = mix(settings.deepColor, settings.shallowColor, std::pow(cosTheta, 0.6f));
    const Vec3 refractionTint = body * (1.0f - fresnel);
    return reflection + refractionTint;
}

// ---------------------------------------------------------------------------
// Decals
// ---------------------------------------------------------------------------
bool projectIntoDecal(const DecalInstance& decal, Vec3 worldPosition, Vec2& outUv) {
    const float c = std::cos(-decal.yawRadians);
    const float s = std::sin(-decal.yawRadians);
    const Vec3 rel = worldPosition - decal.center;
    const Vec3 local{rel.x * c - rel.z * s, rel.y, rel.x * s + rel.z * c};
    if (std::abs(local.x) > decal.halfExtent.x || std::abs(local.y) > decal.halfExtent.y ||
        std::abs(local.z) > decal.halfExtent.z) {
        return false;
    }
    outUv = {(local.x / std::max(1.0e-4f, decal.halfExtent.x)) * 0.5f + 0.5f,
             (local.z / std::max(1.0e-4f, decal.halfExtent.z)) * 0.5f + 0.5f};
    return true;
}

DecalTileBin binDecals(const std::vector<DecalInstance>& decals, const PostCamera& camera, std::uint32_t width,
                       std::uint32_t height, int tilesX, int tilesY) {
    DecalTileBin bin{};
    bin.tilesX = std::max(1, tilesX);
    bin.tilesY = std::max(1, tilesY);
    bin.tiles.assign(static_cast<std::size_t>(bin.tilesX) * bin.tilesY, {});

    for (std::size_t index = 0; index < decals.size(); ++index) {
        const DecalInstance& decal = decals[index];
        float minTileX = static_cast<float>(bin.tilesX);
        float minTileY = static_cast<float>(bin.tilesY);
        float maxTileX = -1.0f;
        float maxTileY = -1.0f;
        bool anyOnScreen = false;
        int cornersInFront = 0;
        int cornersBehind = 0;
        // Conservative bounds: the eight corners of the (rotated) projector box.
        const float c = std::cos(decal.yawRadians);
        const float s = std::sin(decal.yawRadians);
        for (int corner = 0; corner < 8; ++corner) {
            const float lx = ((corner & 1) ? 1.0f : -1.0f) * decal.halfExtent.x;
            const float ly = ((corner & 2) ? 1.0f : -1.0f) * decal.halfExtent.y;
            const float lz = ((corner & 4) ? 1.0f : -1.0f) * decal.halfExtent.z;
            const Vec3 world{decal.center.x + lx * c + lz * s, decal.center.y + ly,
                             decal.center.z - lx * s + lz * c};
            float px = 0.0f, py = 0.0f, viewZ = 0.0f;
            const bool projected = projectToPixel(camera, width, height, world, px, py, viewZ);
            if (viewZ <= camera.nearPlane) ++cornersBehind;
            else ++cornersInFront;
            if (!projected) {
                // Straddling decals are binned conservatively over the whole screen; a decal
                // entirely behind the camera is culled below instead of being smeared everywhere.
                continue;
            }
            anyOnScreen = true;
            const float tx = px / static_cast<float>(width) * static_cast<float>(bin.tilesX);
            const float ty = py / static_cast<float>(height) * static_cast<float>(bin.tilesY);
            minTileX = std::min(minTileX, tx);
            minTileY = std::min(minTileY, ty);
            maxTileX = std::max(maxTileX, tx);
            maxTileY = std::max(maxTileY, ty);
        }
        if (cornersInFront == 0 && cornersBehind > 0) continue; // fully behind the camera
        if (!anyOnScreen) {
            minTileX = minTileY = 0.0f;
            maxTileX = static_cast<float>(bin.tilesX - 1);
            maxTileY = static_cast<float>(bin.tilesY - 1);
        }
        const int x0 = std::clamp(static_cast<int>(std::floor(minTileX)), 0, bin.tilesX - 1);
        const int x1 = std::clamp(static_cast<int>(std::floor(maxTileX)), 0, bin.tilesX - 1);
        const int y0 = std::clamp(static_cast<int>(std::floor(minTileY)), 0, bin.tilesY - 1);
        const int y1 = std::clamp(static_cast<int>(std::floor(maxTileY)), 0, bin.tilesY - 1);
        for (int ty = y0; ty <= y1; ++ty) {
            for (int tx = x0; tx <= x1; ++tx) {
                bin.tiles[static_cast<std::size_t>(ty) * bin.tilesX + tx].push_back(static_cast<std::uint32_t>(index));
            }
        }
    }
    return bin;
}

// ---------------------------------------------------------------------------
// Virtual textures
// ---------------------------------------------------------------------------
VirtualTextureTable::VirtualTextureTable(std::uint32_t pageSize, std::uint32_t atlasPages)
    : pageSize_(std::max(16u, pageSize)), atlasPages_(std::max(1u, atlasPages)) {}

std::uint32_t VirtualTextureTable::makeResident(std::uint32_t texture, std::uint32_t mip, std::uint32_t x,
                                                std::uint32_t y) {
    const VtPageKey key{texture, mip, x, y};
    const auto it = pages_.find(key);
    if (it != pages_.end()) return it->second;
    const std::uint32_t slot = nextSlot_++;
    pages_.emplace(key, slot);
    return slot;
}

bool VirtualTextureTable::evict(std::uint32_t texture, std::uint32_t mip, std::uint32_t x, std::uint32_t y) {
    return pages_.erase(VtPageKey{texture, mip, x, y}) > 0u;
}

VtSamplingResult VirtualTextureTable::sample(float u, float v, std::uint32_t texture, std::uint32_t wantedMip) {
    VtSamplingResult result{};
    const std::uint32_t mip = wantedMip + (atlasOccupancy() > biasThreshold_ ? extraMips_ : 0u);
    // Virtual resolution is pageSize * 2^mip pages across; clamp so huge mips stay addressable.
    const std::uint32_t pagesPerAxis = std::max(1u, (1u << std::min(mip, 10u)));
    const auto px = static_cast<std::uint32_t>(std::clamp(u, 0.0f, 0.999999f) * static_cast<float>(pagesPerAxis));
    const auto py = static_cast<std::uint32_t>(std::clamp(v, 0.0f, 0.999999f) * static_cast<float>(pagesPerAxis));

    const auto it = pages_.find(VtPageKey{texture, mip, px, py});
    if (it != pages_.end()) {
        result.resident = true;
        result.fallbackMip = mip;
        result.atlasSlot = it->second;
        return result;
    }

    // Not resident: fall back to the finest resident ancestor page.
    for (std::uint32_t m = mip; m-- > 0u;) {
        const std::uint32_t ancestorAxis = std::max(1u, (1u << std::min(m, 10u)));
        const auto ax = static_cast<std::uint32_t>(std::clamp(u, 0.0f, 0.999999f) * static_cast<float>(ancestorAxis));
        const auto ay = static_cast<std::uint32_t>(std::clamp(v, 0.0f, 0.999999f) * static_cast<float>(ancestorAxis));
        const auto ancestor = pages_.find(VtPageKey{texture, m, ax, ay});
        if (ancestor != pages_.end()) {
            result.resident = true;
            result.fallbackMip = m;
            result.atlasSlot = ancestor->second;
            break;
        }
    }

    const VtPageKey request{texture, mip, px, py};
    const bool queued = std::any_of(feedback_.begin(), feedback_.end(),
                                    [&request](const VtPageKey& key) { return key == request; });
    if (!queued) feedback_.push_back(request);
    return result;
}

std::uint32_t vtFlatPageAxis(std::uint32_t mip) noexcept {
    return std::uint32_t{1} << std::min(mip, 10u);
}

std::uint32_t vtFlatMipOffset(std::uint32_t mip) noexcept {
    std::uint32_t offset = 0u;
    for (std::uint32_t m = 0; m < mip; ++m) {
        const std::uint32_t axis = vtFlatPageAxis(m);
        offset += axis * axis;
    }
    return offset;
}

std::uint32_t vtFlatTableSize(std::uint32_t mipCount) noexcept {
    return mipCount == 0u ? 0u : vtFlatMipOffset(mipCount);
}

std::vector<std::uint32_t> VirtualTextureTable::buildFlatPageTable(std::uint32_t texture,
                                                                  std::uint32_t mipCount) const {
    std::vector<std::uint32_t> table(vtFlatTableSize(mipCount), kVtMissingSlot);
    for (const auto& entry : pages_) {
        const VtPageKey& key = entry.first;
        if (key.texture != texture || key.mip >= mipCount) continue;
        const std::uint32_t axis = vtFlatPageAxis(key.mip);
        if (key.x >= axis || key.y >= axis) continue;
        table[vtFlatMipOffset(key.mip) + key.y * axis + key.x] = entry.second;
    }
    return table;
}

VtResolveResult vtResolveSample(const std::vector<std::uint32_t>& table, std::uint32_t wantedMip, float u,
                                float v) {
    VtResolveResult result{};
    const float clampedU = std::clamp(u, 0.0f, 0.999999f);
    const float clampedV = std::clamp(v, 0.0f, 0.999999f);
    for (std::uint32_t mip = std::min(wantedMip, 10u) + 1u; mip-- > 0u;) {
        const std::uint32_t axis = vtFlatPageAxis(mip);
        const std::uint32_t px = static_cast<std::uint32_t>(clampedU * static_cast<float>(axis));
        const std::uint32_t py = static_cast<std::uint32_t>(clampedV * static_cast<float>(axis));
        const std::uint32_t index = vtFlatMipOffset(mip) + py * axis + px;
        if (index >= table.size()) continue;
        const std::uint32_t slot = table[index];
        if (slot == kVtMissingSlot) continue;
        result.resident = true;
        result.mip = mip;
        result.atlasSlot = slot;
        result.tileX = px;
        result.tileY = py;
        result.localU = clampedU * static_cast<float>(axis) - static_cast<float>(px);
        result.localV = clampedV * static_cast<float>(axis) - static_cast<float>(py);
        return result;
    }
    return result;
}

void vtAtlasPageOrigin(std::uint32_t slot, std::uint32_t pageSize, std::uint32_t tilesPerRow,
                       std::uint32_t& x, std::uint32_t& y) noexcept {
    const std::uint32_t row = tilesPerRow == 0u ? 1u : tilesPerRow;
    x = (slot % row) * pageSize;
    y = (slot / row) * pageSize;
}

std::vector<VtPageKey> VirtualTextureTable::drainFeedback() {
    std::vector<VtPageKey> out;
    out.swap(feedback_);
    return out;
}

// ---------------------------------------------------------------------------
// Lightmap bake + soft particles
// ---------------------------------------------------------------------------
bool rayIntersectsAabb(Vec3 origin, Vec3 direction, const BakeOccluder& box, float& tMin) {
    tMin = -1.0f;
    float tNear = 0.0f;
    float tFar = std::numeric_limits<float>::max();
    const float o[3] = {origin.x, origin.y, origin.z};
    const float d[3] = {direction.x, direction.y, direction.z};
    const float lo[3] = {box.min.x, box.min.y, box.min.z};
    const float hi[3] = {box.max.x, box.max.y, box.max.z};
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(d[axis]) < 1.0e-8f) {
            if (o[axis] < lo[axis] || o[axis] > hi[axis]) return false;
            continue;
        }
        const float inv = 1.0f / d[axis];
        float t1 = (lo[axis] - o[axis]) * inv;
        float t2 = (hi[axis] - o[axis]) * inv;
        if (t1 > t2) std::swap(t1, t2);
        tNear = std::max(tNear, t1);
        tFar = std::min(tFar, t2);
        if (tNear > tFar) return false;
    }
    tMin = tNear;
    return true;
}

std::vector<BakeLight> stageBakeLights() {
    std::vector<BakeLight> lights(2);
    lights[0].isDirectional = true;
    lights[0].direction = Vec3{-0.42f, -0.80f, -0.36f};
    lights[0].color = Vec3{1.0f, 0.96f, 0.90f};
    lights[0].intensity = 0.70f;

    lights[1].position = Vec3{4.0f, 3.2f, 3.6f};
    lights[1].color = Vec3{1.0f, 0.70f, 0.42f};
    lights[1].intensity = 14.0f;
    lights[1].radius = 1.6f;
    return lights;
}

std::vector<BakeOccluder> stageBakeOccluders() {
    std::vector<BakeOccluder> occluders(1);
    // Box proxy for the ~2.2 m figure at the origin: enough to darken the floor around its feet.
    occluders[0].min = Vec3{-0.55f, 0.0f, -0.45f};
    occluders[0].max = Vec3{0.55f, 2.2f, 0.45f};
    return occluders;
}

Vec2 LightmapGrid::uvOf(Vec3 worldPosition) const noexcept {
    const Vec3 relative = worldPosition - origin;
    const float u = (extentU > 1.0e-5f) ? dot(relative, axisU) / extentU : 0.0f;
    const float v = (extentV > 1.0e-5f) ? dot(relative, axisV) / extentV : 0.0f;
    return Vec2{u, v};
}

LightmapGrid makeLightmapGrid(Vec3 origin, Vec3 axisU, Vec3 axisV, float extentU, float extentV, Vec3 normal,
                              std::uint32_t width, std::uint32_t height) {
    LightmapGrid grid;
    grid.origin = origin;
    grid.axisU = axisU;
    grid.axisV = axisV;
    grid.normal = normal;
    grid.extentU = extentU;
    grid.extentV = extentV;
    grid.width = width;
    grid.height = height;
    if (width == 0u || height == 0u) return grid;

    grid.positions.reserve(static_cast<std::size_t>(width) * height);
    grid.normals.reserve(static_cast<std::size_t>(width) * height);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            // Texel centres, so a bake never samples exactly on the boundary between two texels.
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(width);
            const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(height);
            grid.positions.push_back(origin + axisU * (u * extentU) + axisV * (v * extentV));
            grid.normals.push_back(normal);
        }
    }
    return grid;
}

float lightmapSrgbEncode(float linear) noexcept {
    const float clamped = std::clamp(linear, 0.0f, 1.0f);
    const float encoded = (clamped <= 0.0031308f) ? clamped * 12.92f
                                                  : 1.055f * std::pow(clamped, 1.0f / 2.4f) - 0.055f;
    return std::clamp(encoded, 0.0f, 1.0f);
}

std::vector<std::uint8_t> encodeLightmapRgba8(const std::vector<Vec3>& irradiance,
                                              const std::vector<float>& coverage) {
    std::vector<std::uint8_t> rgba;
    if (irradiance.empty()) return rgba;
    rgba.resize(irradiance.size() * 4u);
    for (std::size_t i = 0; i < irradiance.size(); ++i) {
        const float cover = (i < coverage.size()) ? std::clamp(coverage[i], 0.0f, 1.0f) : 1.0f;
        const Vec3& texel = irradiance[i];
        rgba[i * 4u + 0u] = static_cast<std::uint8_t>(std::lround(lightmapSrgbEncode(texel.x) * 255.0f));
        rgba[i * 4u + 1u] = static_cast<std::uint8_t>(std::lround(lightmapSrgbEncode(texel.y) * 255.0f));
        rgba[i * 4u + 2u] = static_cast<std::uint8_t>(std::lround(lightmapSrgbEncode(texel.z) * 255.0f));
        rgba[i * 4u + 3u] = static_cast<std::uint8_t>(std::lround(cover * 255.0f));
    }
    return rgba;
}

std::vector<Vec3> bakeLightmapIrradiance(const std::vector<Vec3>& positions, const std::vector<Vec3>& normals,
                                         const std::vector<BakeLight>& lights,
                                         const std::vector<BakeOccluder>& occluders, const BakeSettings& settings) {
    std::vector<Vec3> irradiance;
    if (positions.empty() || positions.size() != normals.size()) return irradiance;
    irradiance.assign(positions.size(), Vec3{});

    const int sampleCount = std::max(4, settings.hemisphereSamples);
    std::vector<Vec3> directions;
    directions.reserve(static_cast<std::size_t>(sampleCount));
    for (int i = 0; i < sampleCount; ++i) {
        // Cosine-weighted hemisphere via a stratified disk (deterministic, no RNG state).
        const float r = std::sqrt((static_cast<float>(i) + 0.5f) / static_cast<float>(sampleCount));
        const float phi = static_cast<float>(i) * 2.39996323f;
        const float x = r * std::cos(phi);
        const float y = r * std::sin(phi);
        directions.push_back({x, y, std::sqrt(std::max(0.0f, 1.0f - x * x - y * y))});
    }

    for (std::size_t t = 0; t < positions.size(); ++t) {
        const Vec3 p = positions[t];
        Vec3 n = normals[t];
        n = (sakura::length(n) > 1.0e-5f) ? normalize(n) : Vec3{0.0f, 1.0f, 0.0f};
        Vec3 t1, t2;
        tangentBasis(n, t1, t2);

        Vec3 total{};
        int unoccluded = 0;
        for (int s = 0; s < sampleCount; ++s) {
            const Vec3 local = directions[static_cast<std::size_t>(s)];
            const Vec3 dir = normalize(t1 * local.x + t2 * local.y + n * local.z);
            const Vec3 origin = p + n * settings.texelBias;
            bool blocked = false;
            for (const BakeOccluder& box : occluders) {
                float tHit = 0.0f;
                if (rayIntersectsAabb(origin, dir, box, tHit) && tHit > 1.0e-4f) {
                    blocked = true;
                    break;
                }
            }
            if (blocked) continue;
            ++unoccluded;

            for (const BakeLight& light : lights) {
                if (light.isDirectional) {
                    const Vec3 toLight = normalize(light.direction) * -1.0f;
                    const float cosNl = std::max(0.0f, dot(n, toLight));
                    if (cosNl <= 0.0f) continue;
                    // Only rays in the light's hemisphere receive the directional term.
                    if (dot(dir, toLight) <= -0.2f) continue;
                    total = total + light.color * (light.intensity * cosNl / static_cast<float>(sampleCount));
                } else {
                    const Vec3 toLight = light.position - p;
                    const float distance = std::max(1.0e-3f, sakura::length(toLight));
                    const Vec3 l = toLight * (1.0f / distance);
                    const float cosNl = std::max(0.0f, dot(n, l));
                    if (cosNl <= 0.0f) continue;
                    float attenuation = 1.0f / std::max(0.25f, distance * distance);
                    if (light.radius > 0.0f) attenuation *= std::clamp(light.radius / distance, 0.0f, 1.0f);
                    const float cosine = std::max(0.0f, dot(dir, l));
                    total = total + light.color *
                                        (light.intensity * attenuation * cosNl * cosine /
                                         static_cast<float>(sampleCount));
                }
            }
        }
        const float openness = static_cast<float>(unoccluded) / static_cast<float>(sampleCount);
        irradiance[t] = total + Vec3{settings.ambient, settings.ambient, settings.ambient} * openness;
    }
    return irradiance;
}

// ---------------------------------------------------------------------------
// Screen-space effects
// ---------------------------------------------------------------------------
bool projectToScreen(const PostCamera& camera, Vec3 worldPosition, float& u, float& v, float& viewDepth) noexcept {
    const Vec3 relative = worldPosition - camera.position;
    const float depth = dot(relative, camera.forward);
    if (depth <= camera.nearPlane) return false;
    const float tanY = std::max(camera.tanHalfFovY, 1.0e-4f);
    const float ndcX = dot(relative, camera.right) / (depth * tanY * std::max(camera.aspect, 1.0e-4f));
    const float ndcY = dot(relative, camera.up) / (depth * tanY);
    u = ndcX * 0.5f + 0.5f;
    v = 0.5f - ndcY * 0.5f;
    viewDepth = depth;
    return true;
}

namespace {

float lumaOf(Vec3 c) noexcept { return dot(c, Vec3{0.2126f, 0.7152f, 0.0722f}); }

Vec3 fetchClamped(const std::vector<Vec3>& color, std::uint32_t width, std::uint32_t height, int x, int y) {
    const int cx = std::clamp(x, 0, static_cast<int>(width) - 1);
    const int cy = std::clamp(y, 0, static_cast<int>(height) - 1);
    return color[static_cast<std::size_t>(cy) * width + static_cast<std::size_t>(cx)];
}

// Depth of the pixel under a uv in `frame`, or a large value (sky) when the uv is out of range.
float depthAt(const DepthNormalFrame& frame, std::uint32_t width, std::uint32_t height, float u, float v) {
    if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) return 1.0e30f;
    const int x = std::min(static_cast<int>(u * static_cast<float>(width)), static_cast<int>(width) - 1);
    const int y = std::min(static_cast<int>(v * static_cast<float>(height)), static_cast<int>(height) - 1);
    const float depth = frame.linearDepth[static_cast<std::size_t>(y) * width + static_cast<std::size_t>(x)];
    return depth > 0.0f ? depth : 1.0e30f;
}

} // namespace

std::vector<Vec3> fxaaFilter(const std::vector<Vec3>& color, std::uint32_t width, std::uint32_t height,
                             const FxaaSettings& settings) {
    std::vector<Vec3> out = color;
    if (color.empty() || width < 3u || height < 3u) return out;

    // Bilinear fetch in pixel space (the shader gets this from the sampler).
    const auto fetch = [&](float px, float py) {
        const float x = std::clamp(px, 0.0f, static_cast<float>(width) - 1.0f);
        const float y = std::clamp(py, 0.0f, static_cast<float>(height) - 1.0f);
        const int x0 = static_cast<int>(x);
        const int y0 = static_cast<int>(y);
        const float tx = x - static_cast<float>(x0);
        const float ty = y - static_cast<float>(y0);
        const Vec3 a = color[static_cast<std::size_t>(y0) * width + static_cast<std::size_t>(x0)];
        const Vec3 b = color[static_cast<std::size_t>(y0) * width + static_cast<std::size_t>(std::min(x0 + 1, static_cast<int>(width) - 1))];
        const Vec3 c = color[static_cast<std::size_t>(std::min(y0 + 1, static_cast<int>(height) - 1)) * width + static_cast<std::size_t>(x0)];
        const Vec3 d = color[static_cast<std::size_t>(std::min(y0 + 1, static_cast<int>(height) - 1)) * width +
                             static_cast<std::size_t>(std::min(x0 + 1, static_cast<int>(width) - 1))];
        return mix(mix(a, b, tx), mix(c, d, tx), ty);
    };

    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const float px = static_cast<float>(x);
            const float py = static_cast<float>(y);
            const Vec3 centre = fetch(px, py);
            const Vec3 north = fetch(px, py - 1.0f);
            const Vec3 south = fetch(px, py + 1.0f);
            const Vec3 west = fetch(px - 1.0f, py);
            const Vec3 east = fetch(px + 1.0f, py);
            const Vec3 northWest = fetch(px - 1.0f, py - 1.0f);
            const Vec3 northEast = fetch(px + 1.0f, py - 1.0f);
            const Vec3 southWest = fetch(px - 1.0f, py + 1.0f);
            const Vec3 southEast = fetch(px + 1.0f, py + 1.0f);

            const float lCentre = lumaOf(centre);
            const float lNorth = lumaOf(north);
            const float lSouth = lumaOf(south);
            const float lWest = lumaOf(west);
            const float lEast = lumaOf(east);
            const float lNorthWest = lumaOf(northWest);
            const float lNorthEast = lumaOf(northEast);
            const float lSouthWest = lumaOf(southWest);
            const float lSouthEast = lumaOf(southEast);

            const float lMin = std::min({lCentre, lNorth, lSouth, lWest, lEast});
            const float lMax = std::max({lCentre, lNorth, lSouth, lWest, lEast});
            if (lMax - lMin < std::max(settings.edgeThreshold, lMax * settings.relativeThreshold)) continue;

            // Same edge-direction formulation as `sampleHybridAA8` in post.frag.
            float dirX = -((lNorthWest + lNorthEast) - (lSouthWest + lSouthEast));
            float dirY = ((lNorthWest + lSouthWest) - (lNorthEast + lSouthEast));
            const float dirReduce = std::max((lNorthWest + lNorthEast + lSouthWest + lSouthEast) * 0.03125f, 1.0f / 128.0f);
            const float rcpDirMin = 1.0f / (std::min(std::abs(dirX), std::abs(dirY)) + dirReduce);
            dirX = std::clamp(dirX * rcpDirMin, -8.0f, 8.0f);
            dirY = std::clamp(dirY * rcpDirMin, -8.0f, 8.0f);

            const Vec3 rgbA = (fetch(px + dirX * (1.0f / 3.0f - 0.5f), py + dirY * (1.0f / 3.0f - 0.5f)) +
                               fetch(px + dirX * (2.0f / 3.0f - 0.5f), py + dirY * (2.0f / 3.0f - 0.5f))) * 0.5f;
            const Vec3 rgbB = rgbA * 0.5f + (fetch(px - dirX * 0.5f, py - dirY * 0.5f) +
                                             fetch(px + dirX * 0.5f, py + dirY * 0.5f)) * 0.25f;
            const Vec3 average8 = (north + south + west + east) * 0.15f +
                                  (northWest + northEast + southWest + southEast) * 0.10f;
            const float lumaB = lumaOf(rgbB);
            const Vec3 aa = (lumaB < lMin || lumaB > lMax) ? rgbA : rgbB;
            out[static_cast<std::size_t>(y) * width + x] = mix(aa, average8, settings.blendStrength * 0.1412f);
        }
    }
    return out;
}

float screenSpaceContactShadows(const DepthNormalFrame& frame, const PostCamera& camera, std::uint32_t pixelX,
                                std::uint32_t pixelY, Vec3 worldPosition, Vec3 worldNormal, Vec3 lightDirection,
                                const ContactShadowSettings& settings) {
    if (!frame.valid()) return 1.0f;
    const Vec3 light = normalize(lightDirection);
    if (length(light) < 1.0e-4f) return 1.0f;
    // Jitter the start per pixel so a low step count does not produce banding.
    const std::uint32_t hash = pixelX * 1973u + pixelY * 9277u;
    const float jitter = static_cast<float>(hash % 997u) / 997.0f;

    const Vec3 origin = worldPosition + normalize(worldNormal) * settings.normalBias;
    const int steps = std::max(2, settings.steps);
    float occlusion = 0.0f;
    float weight = 0.0f;
    for (int step = 1; step <= steps; ++step) {
        const float t = (static_cast<float>(step) + jitter) / static_cast<float>(steps);
        const Vec3 samplePoint = origin + light * (t * settings.rayLengthMeters);
        float u = 0.0f;
        float v = 0.0f;
        float viewDepth = 0.0f;
        if (!projectToScreen(camera, samplePoint, u, v, viewDepth)) break;
        if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) break;

        // DepthNormalFrame stores the distance from the camera (the g-buffer alpha convention), not the
        // view-space depth, so compare distances.
        const float marchedDepth = length(samplePoint - camera.position);
        const float storedDepth = depthAt(frame, frame.width, frame.height, u, v);
        const float delta = marchedDepth - storedDepth;
        // Occluded when the depth buffer is in front of the ray by less than the occluder thickness.
        if (delta > settings.normalBias && delta < settings.thicknessMeters) {
            occlusion += (1.0f - t) * 0.5f + 0.5f;
        }
        weight += 1.0f;
    }
    if (weight < 0.5f) return 1.0f;
    const float amount = std::clamp(occlusion / weight, 0.0f, 1.0f);
    return std::clamp(1.0f - amount * settings.strength, 0.0f, 1.0f);
}

ScreenSpaceReflectionHit screenSpaceReflection(const DepthNormalFrame& frame, const PostCamera& camera,
                                               Vec3 worldPosition, Vec3 worldNormal,
                                               const ScreenSpaceReflectionSettings& settings) {
    ScreenSpaceReflectionHit result;
    if (!frame.valid()) return result;

    const Vec3 viewDirection = normalize(worldPosition - camera.position);
    const Vec3 normal = normalize(worldNormal);
    Vec3 ray = reflect(viewDirection, normal);
    // Roughness fans the ray slightly along a deterministic spiral, so a rough surface does not mirror.
    if (settings.roughness > 1.0e-3f) {
        const Vec3 tangent = normalize(cross(normal, std::abs(normal.y) > 0.9f ? Vec3{1.0f, 0.0f, 0.0f}
                                                                              : Vec3{0.0f, 1.0f, 0.0f}));
        const Vec3 bitangent = cross(normal, tangent);
        const float angle = (static_cast<float>(frame.width) * 0.37f + static_cast<float>(frame.height) * 0.91f);
        ray = normalize(ray + (tangent * std::cos(angle) + bitangent * std::sin(angle)) * settings.roughness * 0.35f);
    }

    float previousT = 0.0f;
    const int steps = std::max(2, settings.steps);
    for (int step = 1; step <= steps; ++step) {
        const float t = settings.stepMeters * static_cast<float>(step);
        const Vec3 point = worldPosition + ray * t;
        float u = 0.0f;
        float v = 0.0f;
        float viewDepth = 0.0f;
        if (!projectToScreen(camera, point, u, v, viewDepth)) break;
        if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) break;

        const float marchedDepth = length(point - camera.position);
        const float storedDepth = depthAt(frame, frame.width, frame.height, u, v);
        if (storedDepth > 1.0e29f) continue;
        // The ray went behind the surface it is in front of: refine between this and the last step.
        if (marchedDepth > storedDepth && marchedDepth - storedDepth < settings.thicknessMeters) {
            const float edge = std::min(std::min(u, 1.0f - u), std::min(v, 1.0f - v));
            result.hit = true;
            result.u = u;
            result.v = v;
            result.distanceMeters = mix(previousT, t, 0.5f);
            result.confidence = std::clamp(edge / std::max(settings.edgeFade, 1.0e-3f), 0.0f, 1.0f);
            return result;
        }
        previousT = t;
    }
    return result;
}

float softParticleFade(float sceneDepth, float particleDepth, float softRange) {
    if (softRange <= 1.0e-5f) return (particleDepth < sceneDepth) ? 1.0f : 0.0f;
    return clamp01((sceneDepth - particleDepth) / softRange);
}

Vec3 collideParticleWithDepth(Vec3 position, Vec3 velocity, float sceneDepth, float pixelWorldSize,
                              float restitution) {
    if (sceneDepth <= 0.0f) return velocity; // nothing to hit
    if (position.z <= sceneDepth - pixelWorldSize) return velocity;
    if (velocity.z > 0.0f) return {-velocity.x * restitution, -velocity.y * restitution, -velocity.z * restitution};
    return velocity;
}

} // namespace sakura::renderer
