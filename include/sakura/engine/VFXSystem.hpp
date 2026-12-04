#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"

namespace sakura {

// Port of Wicked Engine's wi::scene::WeatherComponent
struct WeatherComponent {
    enum Flags : std::uint32_t {
        EMPTY                   = 0u,
        OCEAN_ENABLED           = 1u << 0u,
        REALISTIC_SKY           = 1u << 2u,
        VOLUMETRIC_CLOUDS       = 1u << 3u,
        HEIGHT_FOG              = 1u << 4u,
        OVERRIDE_FOG_COLOR      = 1u << 6u,
    };

    std::uint32_t flags = REALISTIC_SKY | VOLUMETRIC_CLOUDS | HEIGHT_FOG;
    Vec3 sunDirection = normalize(Vec3{-0.42f, 0.72f, 0.55f});
    Vec3 sunColor{1.0f, 0.93f, 0.90f};
    float sunIntensity = 1.28f;

    Vec3 zenithSkyColor{0.34f, 0.30f, 0.56f};
    Vec3 horizonSkyColor{0.96f, 0.68f, 0.78f};
    Vec3 groundColor{0.19f, 0.16f, 0.27f};
    Vec3 ambientColor{0.36f, 0.32f, 0.44f};

    float fogStart = 7.0f;
    float fogEnd = 42.0f;
    float fogHeightSky = 0.22f;
    float cloudiness = 0.38f;
    float cloudScale = 0.0004f;
    float cloudSpeed = 0.08f;

    Vec3 windDirection{1.0f, 0.08f, 0.22f};
    float windSpeed = 1.25f;
    float windWaveSize = 0.85f;
    float windRandomness = 0.45f;

    Vec3 sampleWindAt(Vec3 worldPos, float timeSec) const noexcept;
};

// Port of Wicked Engine's wi::scene::ForceFieldComponent
struct ForceFieldComponent {
    enum class Type : std::uint32_t {
        Point = 0,
        Plane = 1,
    };

    std::string name = "SpiritVortexField";
    Type type = Type::Point;
    float gravity = -1.6f; // negative = repulsor/updraft, positive = attractor
    float range = 3.2f;
    Vec3 position{0.0f, 1.35f, 0.25f};
    Vec3 direction{0.0f, 1.0f, 0.0f};
    bool enabled = true;

    Vec3 evaluateAcceleration(Vec3 samplePos) const noexcept;
};

// Port of Wicked Engine's wi::EmittedParticleSystem
enum class ParticleShaderType : std::uint32_t {
    Soft = 0,
    SoftDistortion,
    Simple,
    SoftLighting,
    AnimeSpark,
    SakuraPetal,
};

struct EmittedParticle {
    Vec3 position{0.0f, 0.0f, 0.0f};
    Vec3 velocity{0.0f, 0.0f, 0.0f};
    Vec4 colorStart{1.0f, 0.72f, 0.86f, 1.0f};
    Vec4 colorEnd{1.0f, 0.42f, 0.68f, 0.0f};
    float age = 0.0f;
    float life = 2.0f;
    float sizeStart = 0.045f;
    float sizeEnd = 0.015f;
    float rotation = 0.0f;
    float angularVelocity = 1.5f;
    bool velocityStretch = false;
};

struct ParticleCounters {
    std::uint32_t aliveCount = 0;
    std::uint32_t deadCount = 0;
    std::uint32_t culledCount = 0;
    std::uint32_t spawnedThisFrame = 0;
};

class EmittedParticleSystem {
public:
    enum Flags : std::uint32_t {
        FLAG_EMPTY              = 0u,
        FLAG_DEBUG              = 1u << 0u,
        FLAG_PAUSED             = 1u << 1u,
        FLAG_SORTING            = 1u << 2u,
        FLAG_DEPTHCOLLISION     = 1u << 3u,
        FLAG_SPH_FLUID          = 1u << 4u,
        FLAG_FRAME_BLENDING     = 1u << 6u,
        FLAG_VELOCITY_STRETCH   = 1u << 10u,
    };

    std::string name = "SakuraPetalEmitter";
    std::uint32_t flags = FLAG_SORTING;
    ParticleShaderType shaderType = ParticleShaderType::SakuraPetal;
    std::uint32_t maxParticles = 512u;

    Vec3 emitterPosition{0.0f, 3.1f, 0.2f};
    Vec3 emitVolumeExtents{2.6f, 0.45f, 2.2f};
    Vec3 initialVelocity{-0.22f, -0.58f, 0.14f};
    float velocityRandomness = 0.42f;
    float emitRatePerSec = 28.0f;
    float lifeMin = 2.2f;
    float lifeMax = 4.2f;
    float size = 0.048f;
    float scaleEndFactor = 0.55f;
    float drag = 0.45f;
    float gravityFactor = -0.25f;
    float swirlTurbulence = 0.55f;
    Vec4 baseColor{1.0f, 0.74f, 0.86f, 0.95f};
    Vec4 tipColor{1.0f, 0.44f, 0.70f, 0.0f};

    static EmittedParticleSystem makeSakuraPetalPreset();
    static EmittedParticleSystem makeSpiritSlashSparkPreset();
    static EmittedParticleSystem makeCelestialAuraPreset();

    void burst(int count, Vec3 worldPos, Vec4 colorOverride = {0.0f, 0.0f, 0.0f, 0.0f});
    void restart();
    void updateCPU(float dt, float timeSec, const WeatherComponent& weather,
                   const std::vector<ForceFieldComponent>& forceFields, Vec3 cameraPos);

    // Builds camera-facing / velocity-stretched billboard quads for Vulkan & SoftwareRenderer
    MeshData buildBillboardMesh(Vec3 cameraPos, Vec3 cameraUp = {0.0f, 1.0f, 0.0f}) const;

    ParticleCounters getStatistics() const noexcept { return stats_; }
    const std::vector<EmittedParticle>& particles() const noexcept { return particles_; }

private:
    void spawnOne(Vec3 pos, Vec4 colorOverride);

    std::vector<EmittedParticle> particles_;
    float emitAccumulator_ = 0.0f;
    std::uint32_t rngState_ = 0x5A17C9E3u;
    ParticleCounters stats_{};
};

// Port of Wicked Engine's wi::HairParticleSystem (surface-scattered anime grass / shrine petals)
struct HairStrandBlade {
    Vec3 rootPos{0.0f, 0.0f, 0.0f};
    Vec3 tipPos{0.0f, 0.18f, 0.0f};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    float length = 0.18f;
    float width = 0.022f;
    Vec3 color{0.34f, 0.62f, 0.44f};
};

class HairParticleSystem {
public:
    std::string name = "ShrineBlossomMeadow";
    std::uint32_t strandCount = 120u;
    float stiffness = 9.0f;
    float windBendScale = 0.14f;
    float radiusInner = 1.25f;
    float radiusOuter = 3.80f;
    bool enabled = true;

    void regenerateRing(std::uint32_t seed = 1337u);
    void updateCPU(float dt, float timeSec, const WeatherComponent& weather, Vec3 characterFeetPos);
    MeshData buildMesh() const;
    const std::vector<HairStrandBlade>& strands() const noexcept { return strands_; }

private:
    std::vector<HairStrandBlade> strands_;
};

// Missed AAA Anime Rendering Extensions (Genshin / Guilty Gear / Honkai / Manga Post-FX)
struct AnimeAdvancedRenderFeatures {
    // 1. 2D Signed-Distance-Field (SDF) Face Threshold Lighting
    bool sdfFaceShadowEnabled = true;
    float sdfFaceSoftness = 0.055f;
    Vec3 headForward{0.0f, 0.0f, 1.0f};
    Vec3 headRight{1.0f, 0.0f, 0.0f};
    Vec3 headCenter{0.0f, 1.93f, 0.02f};

    // 2. Stencil-Masked "See-Through" Eyes & Brows Over Hair Bangs
    bool stencilSeeThroughEyes = true;
    float bangOverEyeOpacity = 0.40f; // Bangs become softly translucent over eye/lash/brow pixels

    // 3. Depth-Offset Screen-Space Hair-to-Face Cast Fringe Shadows
    bool screenSpaceHairShadow = true;
    float hairShadowPixelOffset = 7.5f;
    Vec3 hairShadowTint{0.72f, 0.55f, 0.68f};

    // 4. Kajiya-Kay Dual-Shift Specular + View-Space MatCap "Angel Ring"
    bool kajiyaDualHairSheen = true;
    float primaryShift = -0.16f;
    float secondaryShift = 0.26f;
    float matcapAngelRingIntensity = 0.65f;
    Vec3 secondarySpecTint{1.0f, 0.62f, 0.84f};

    // 5. Anime Post-Process FX Suite (Speed Lines, Impact Frames, Kuwahara Painterly BG, Halftone Screentones)
    bool kuwaharaBackground = true;
    int kuwaharaRadius = 3;
    bool radialSpeedLines = false;
    float speedLineIntensity = 0.62f;
    bool halftoneScreentones = false;
    float screentoneScale = 165.0f;
    bool impactFrameFlash = false;
    bool impactFrameInverted = false;
};

// Evaluates analytical 2D anime SDF cheek/nose shadow threshold for smooth artifact-free face cel shading
float evaluateAnimeSdfFaceShadow(Vec3 worldPos, const AnimeAdvancedRenderFeatures& features, Vec3 lightDir) noexcept;

} // namespace sakura
