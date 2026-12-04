#pragma once

#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/core/Scene.hpp"
#include "sakura/engine/BindlessRayTracing.hpp"
#include "sakura/engine/GpuModernRendering.hpp"
#include "sakura/engine/VFXSystem.hpp"
#include "sakura/renderer/AnimeSky.hpp"
#include "sakura/renderer/Volumetrics.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace sakura::renderer {

struct CameraSetup {
    Vec3 position{0.42f, 1.58f, 3.85f};
    Vec3 target{0.0f, 1.38f, 0.0f};
    float verticalFovDeg{44.0f};
};

enum class RenderDebugView : std::uint32_t {
    FinalLit = 0,
    ToonAndCapsuleShadow = 1,
    WorldNormalsAndSobel = 2,
    DepthAndSSAO = 3,
    WickedGizmoOverlay = 4
};

// One soft billboard: a camera-facing sprite whose alpha fades with the distance to the geometry
// behind it, so a puff of mist dies into the surface it touches instead of cutting a hard edge
// across it. This is the CPU mirror of the second billboard pass in `VulkanRenderer`.
struct SoftParticle {
    Vec3 position{};
    float size = 0.35f;      // world radius
    Vec3 colour{1.0f, 1.0f, 1.0f};
    float alpha = 0.5f;
    float softRange = 0.55f; // metres of fade at the intersection
};

struct RenderFrameSettings {
    std::uint32_t width{1280};
    std::uint32_t height{720};
    bool supersample2x{true};
    float elapsedSeconds{2.4f};
    CameraSetup camera{};
    RenderDebugView debugView{RenderDebugView::FinalLit};

    // Sky / lighting mood preset: 0 = Sakura Twilight, 1 = Golden Sunset Shrine, 2 = Moonlit Cyber Stage
    int skyMood{0};
    // Any hour of the day, not just the three presets: when set, this replaces the mood entirely.
    const AnimeSkySettings* skyOverride{nullptr};

    // Advanced AAA Anime features (SDF face lighting, stencil see-through bangs, hair cast shadows, speed lines, etc.)
    AnimeAdvancedRenderFeatures advancedAnime{};

    // v0.10.7: a volumetric cloud layer, marched at quarter resolution once per frame and composited
    // over sky pixels. When set, it replaces the analytic cloud band in renderer::animeSkyRadiance.
    const CloudLayerSettings* cloudLayer{nullptr};
    // v0.10.7: caustics on the wet stage floor, plus the planar-reflection ray for the mirror.
    const CausticsSettings* caustics{nullptr};
    bool planarReflection{false};

    // Optional live Wicked VFX meshes (EmittedParticleSystem billboards & HairParticleSystem meadow strands)
    // Second billboard pass: depth-faded sprites drawn after the opaque scene, back to front.
    const std::vector<SoftParticle>* softParticles{nullptr};
    const std::vector<MeshData>* extraAdditiveVfxMeshes{nullptr};
    const MeshData* hairMeadowMesh{nullptr};

    // Phase-4 & Part-1 GPU-Driven Rendering, CSM, DDGI, Clustered 4096-Light Forward+, Meshlets, VRS & HDR10
    const std::vector<MeshData>* extraOpaqueWorldMeshes{nullptr};
    const SceneBVH* hybridRayBvh{nullptr};
    bool enableHybridRayTracing{false};
    float reflectionRoughness{0.035f};
    const ClusteredLightGrid* clusteredLights{nullptr};
    const std::vector<Vec3>* navPathDebug{nullptr};

    // Part-1 Hardware Rendering Breadth Extensions
    const CascadedShadowMap* cascadedShadows{nullptr};
    bool visualizeCSMCascades{false};
    const DDGIVolume* ddgiVolume{nullptr};
    float ddgiBounceIntensity{0.62f};
    bool drawDDGIProbeGizmos{false};
    bool visualizeMeshletClusters{false};
    bool visualizeVRSHeatmap{false};
    VrsTelemetry* outVrsTelemetry{nullptr};
    bool visualizeHDR10NitScope{false}; // Split-screen HDR10 ST.2084 PQ nit scope on right half

    // v0.6.0 Multi-Character VRM Party Instancing (e.g. Kaguya Azure & Homura Crimson flanking Victoria!)
    const std::vector<const anime::WickedAnimeRig*>* companionPartyRigs{nullptr};
};

struct ImageRGBA8 {
    std::uint32_t width{0};
    std::uint32_t height{0};
    std::vector<std::uint8_t> pixels; // RGBA8 row-major, top-to-bottom
};

class SoftwareRenderer {
public:
    ImageRGBA8 renderFrame(const anime::WickedAnimeRig& rig, const RenderFrameSettings& settings) const;
    static ImageRGBA8 composeQuadBreakdown(const ImageRGBA8& topLeft, const ImageRGBA8& topRight,
                                           const ImageRGBA8& bottomLeft, const ImageRGBA8& bottomRight,
                                           const char* labelTL = "1: FINAL LIT + AGX + RIBBON TRAIL",
                                           const char* labelTR = "2: WICKED CARTOON SSS + CAPSULE SHADOW",
                                           const char* labelBL = "3: G-BUFFER NORMALS + SOBEL OUTLINE",
                                           const char* labelBR = "4: SPRINGBONES + COLLIDERS + LOOKAT + IK");
    static bool savePng(const std::string& path, const ImageRGBA8& image);
};

} // namespace sakura::renderer
