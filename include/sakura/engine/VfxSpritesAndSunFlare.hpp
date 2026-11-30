#pragma once

#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace sakura {

enum class VfxSpriteKind : std::uint8_t {
    FireFlameFlipbook = 0,
    SmokePlumeFlipbook = 1,
    SciFiPlasmaFlipbook = 2,
    SakuraMagicBurst = 3,
    ShockwaveSparks = 4,
    // --- v0.9.0 AAA flipbook expansion: the complete "basic VFX" starter library ---
    ExplosionFireball = 5,
    ElectricArcZap = 6,
    DustPuff = 7,
    WaterSplashCrown = 8,
    EmberMote = 9,
    SwordSlashArc = 10,
    HealSparkle = 11,
    LensGlint = 12,
    Count = 13
};

const char* vfxSpriteKindName(VfxSpriteKind kind) noexcept;
const char* vfxSpriteDefaultPath(VfxSpriteKind kind) noexcept;

class VfxSpriteAtlasLibrary {
public:
    void generateAllAtlases(std::uint32_t atlasResolution = 256u);
    bool exportAllPngsToDisk(const std::string& folder = "assets/textures/vfx") const;

    const ImageData& atlas(VfxSpriteKind kind) const noexcept;
    bool isGenerated() const noexcept { return generated_; }

    // Samples a 4x4 flipbook frame with bilinear filtering & optional frame-to-frame sub-UV blend!
    static Vec4 sampleFlipbookFrame(const ImageData& atlas, Vec2 localUV, float normalizedLife,
                                    int cols = 4, int rows = 4) noexcept;

private:
    bool generated_ = false;
    std::vector<ImageData> atlases_;
};

enum class AaaVfxPreset : std::uint8_t {
    CampfireFlameAndSmoke = 0,     // Non-Sci-Fi: Roaring Fire + Volumetric Smoke Plume + Hot Sparks
    ExplosionFireballShockwave = 1,// Non-Sci-Fi: Fireball Burst + Shockwave Ring + Debris Sparks
    SakuraMysticVortex = 2,        // Non-Sci-Fi: Swirling Sakura Magic Runes + Petals
    SciFiPlasmaCoreAnomaly = 3,    // Sci-Fi: Cyan/Magenta Plasma Singularity + Electric Arcs
    SciFiHexShieldImpact = 4,      // Sci-Fi: Hexagonal Forcefield Ripple + Ionized Sparks
    SciFiThrusterIonPlume = 5,     // Sci-Fi: Focused Blue-White Ion Jet + Heat Haze
    // --- v0.9.0 complete basic-VFX kit ---
    ExplosionFireballBurst = 6,    // Non-Sci-Fi: Rolling fireball + smoke + debris
    DustKickUp = 7,                // Non-Sci-Fi: Ground dust / footstep kick-up
    WaterSplashBurst = 8,          // Non-Sci-Fi: Crown splash + droplets
    SwordSlashTrail = 9,           // Non-Sci-Fi: Crescent katana slash trail + sparks
    EmberRiseDrift = 10,           // Non-Sci-Fi: Drifting amber embers
    HealSparkleAura = 11,          // Non-Sci-Fi: Rising healing sparkles
    ElectricArcDischarge = 12,     // Sci-Fi: Forks of electric plasma arc
};

const char* aaaVfxPresetName(AaaVfxPreset preset) noexcept;

struct FlipbookParticle {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 velocity{0.0f, 1.0f, 0.0f};
    float age = 0.0f;
    float lifetime = 1.2f;
    float startSize = 0.35f;
    float endSize = 0.75f;
    float rotation = 0.0f;
    float angularVel = 0.6f;
    VfxSpriteKind spriteKind = VfxSpriteKind::FireFlameFlipbook;
    Vec4 colorStart{1.0f, 0.85f, 0.45f, 0.95f};
    Vec4 colorEnd{0.85f, 0.18f, 0.06f, 0.0f};
    bool additive = true;
    bool velocityStretch = false;
};

class FlipbookVfxEmitter {
public:
    std::string name = "Campfire_FireAndSmoke";
    AaaVfxPreset preset = AaaVfxPreset::CampfireFlameAndSmoke;
    Vec3 worldPosition{0.0f, 0.15f, -0.65f};
    float emissionScale = 1.0f;
    float turbulenceStrength = 0.85f;
    bool enabled = true;

    static FlipbookVfxEmitter createPreset(AaaVfxPreset preset, Vec3 worldPos = {0.0f, 0.2f, 0.0f});

    void burst(int count = 24);
    void update(float dtSeconds, float elapsedSeconds);

    // Builds 3D camera-facing mesh quads AND/OR composites rich textured flipbook sprites onto RGBA8!
    MeshData buildFallbackBillboardMesh(Vec3 cameraPos) const;
    void compositeFlipbookSpritesOnto(renderer::ImageRGBA8& targetImage,
                                      const Mat4& viewProj,
                                      Vec3 cameraPos,
                                      const VfxSpriteAtlasLibrary& library) const;

    const std::vector<FlipbookParticle>& particles() const noexcept { return particles_; }
    std::size_t activeParticleCount() const noexcept { return particles_.size(); }

private:
    void spawnSingleParticle(bool burstMode);

    std::uint32_t rng_ = 0x9E3779B9u;
    float spawnAccum_ = 0.0f;
    std::vector<FlipbookParticle> particles_;
};

// ============================================================================
// Procedural Optical Sun Flare & Anamorphic Lens Ghosts (Unity URP Lens Flare)
// ============================================================================
struct SunFlareSettings {
    bool enabled = true;
    Vec3 sunDirection = normalize(Vec3{-0.42f, 0.56f, -0.71f}); // Direction FROM scene TOWARD sun
    Vec3 flareTint{1.0f, 0.84f, 0.64f};
    Vec3 anamorphicTint{0.42f, 0.80f, 1.0f};
    float intensity = 0.88f;
    float starburstRays = 12.0f;
    float ghostIntensity = 0.55f;
    float anamorphicStreak = 0.48f;
};

class SunFlareSystem {
public:
    SunFlareSettings settings{};

    // Projects directional sun into screen UV; optionally checks SceneBVH occlusion ray!
    // Composites solar corona, 12-blade starburst, 5 chromatic hexagonal aperture ghosts & anamorphic streak!
    bool renderOnto(renderer::ImageRGBA8& targetImage,
                    const Mat4& viewMatrix,
                    const Mat4& projMatrix,
                    Vec3 cameraWorldPos,
                    const SceneBVH* optionalOccluderBvh = nullptr) const;
};

} // namespace sakura
