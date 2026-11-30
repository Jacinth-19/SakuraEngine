// SakuraEngine -- the content layer the shading has been missing.
//
// Until now every material sampler in the engine was fed a 1x1 white texel and every "reflection"
// was an analytic sky gradient. That is why the studio reads as a test scene: the shading maths was
// there, the surfaces were placeholders. This header is the fix's CPU half:
//
//   * `SurfaceSet`  -- deterministic procedural albedo / normal / roughness+AO maps per material, so
//                      the existing material samplers (which the shaders already read) carry detail
//                      instead of white.
//   * `EnvironmentMap` -- a lat-long radiance map generated from the studio sky and the key light,
//                      with prefiltered mips so `textureLod()` approximates a roughness convolution,
//                      plus a cosine-convolved irradiance map for ambient. One environment serves the
//                      sky quad, the floor reflections and every material's IBL, so they cannot
//                      disagree with each other.
//
// Everything here is pure CPU and deterministic: the unit tests regenerate the same bytes and the
// Vulkan renderer uploads exactly what the tests check.

#pragma once

#include "sakura/core/Math.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace sakura::renderer {

// ---------------------------------------------------------------------------
// Procedural PBR surfaces
// ---------------------------------------------------------------------------
struct SurfaceSet {
    std::uint32_t size = 0;
    // RGBA8. Albedo is authored around mid grey so a material colour factor still tints it.
    std::vector<std::uint8_t> albedo;
    // RGBA8 tangent-space normal (xyz = (n * 0.5 + 0.5) * 255, a = 255).
    std::vector<std::uint8_t> normal;
    // RGBA8: r = roughness, g = ambient occlusion, b = height, a = 255.
    std::vector<std::uint8_t> roughnessAo;

    bool valid() const noexcept;
    std::size_t byteCount() const noexcept { return albedo.size() + normal.size() + roughnessAo.size(); }
};

// `weaveCells` sets the scale of the large cell pattern, `grain` the amplitude of the fine noise that
// breaks up specular highlights, `tint` biases the albedo (skin/coat/gold read differently).
SurfaceSet makeSurfaceSet(std::uint32_t size, std::uint32_t seed, float weaveCells = 6.0f,
                          float grain = 0.35f, Vec3 tint = Vec3{1.0f, 1.0f, 1.0f});

// ---------------------------------------------------------------------------
// Environment (lat-long equirectangular)
//   u = 0.5 + atan2(dir.z, dir.x) / (2*pi)     (wraps at +-pi)
//   v = 0.5 - asin(clamp(dir.y, -1, 1)) / pi   (0 = +Y row, 1 = -Y row)
// The GLSL side (`dirToEquirect` in the shaders) uses exactly these constants.
// ---------------------------------------------------------------------------
constexpr float kInvTwoPi = 0.15915494309f;
constexpr float kInvPi = 0.31830988618f;

void directionToEquirect(Vec3 direction, float& u, float& v) noexcept;
Vec3 equirectToDirection(float u, float v) noexcept;

// One mip level. Levels halve in extent like a real mip chain, so a Vulkan upload can copy each
// level with its own extent and the GPU's trilinear sampler can walk the chain.
struct EnvironmentLevel {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // RGBA8, sRGB-encoded radiance. Higher levels are progressively blurred *and* smaller, so the
    // sampler's trilinear filtering between them is a roughness convolution.
    std::vector<std::uint8_t> pixels;
};

struct EnvironmentMap {
    std::uint32_t width = 0;  // level 0
    std::uint32_t height = 0;
    std::vector<EnvironmentLevel> levels;

    std::uint32_t mipCount() const noexcept { return static_cast<std::uint32_t>(levels.size()); }
    std::size_t totalBytes() const noexcept;
    bool valid() const noexcept { return width != 0u && height != 0u && !levels.empty(); }
};

// Studio sky + a sun disc, with `mipLevels` prefiltered levels. `sunIntensity` multiplies the disc and
// its glow; `sunSharpness` tightens the disc (higher = smaller).
EnvironmentMap makeSkyRadiance(std::uint32_t width, std::uint32_t height, Vec3 zenith, Vec3 horizon,
                               Vec3 ground, Vec3 sunDirection, Vec3 sunColor, std::uint32_t mipLevels = 9u,
                               float sunIntensity = 6.0f, float sunSharpness = 900.0f);

// A single-colour environment, used by the tests to prove the convolution is energy preserving.
EnvironmentMap makeUniformEnvironment(std::uint32_t width, std::uint32_t height, Vec3 colour);

// CPU bilinear lookup with mip blending -- the reference the shader's `textureLod` must agree with.
Vec3 sampleEquirect(const EnvironmentMap& map, Vec3 direction, float lod = 0.0f) noexcept;

// Cosine-weighted irradiance (what a diffuse surface integrates), returned as linear texels.
std::vector<Vec3> irradianceEquirect(const EnvironmentMap& radiance, std::uint32_t width, std::uint32_t height);

// Same sRGB encoding the lightmap bake uses, so both go through one code path.
std::vector<std::uint8_t> encodeEquirectRgba8(const std::vector<Vec3>& texels);

} // namespace sakura::renderer
