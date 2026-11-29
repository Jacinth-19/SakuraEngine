#pragma once

#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/core/Scene.hpp"
#include "sakura/engine/BindlessRayTracing.hpp"
#include "sakura/engine/VFXSystem.hpp"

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

struct RenderFrameSettings {
    std::uint32_t width{1280};
    std::uint32_t height{720};
    bool supersample2x{true};
    float elapsedSeconds{2.4f};
    CameraSetup camera{};
    RenderDebugView debugView{RenderDebugView::FinalLit};

    // Sky / lighting mood preset: 0 = Sakura Twilight, 1 = Golden Sunset Shrine, 2 = Moonlit Cyber Stage
    int skyMood{0};

    // Advanced AAA Anime features (SDF face lighting, stencil see-through bangs, hair cast shadows, speed lines, etc.)
    AnimeAdvancedRenderFeatures advancedAnime{};

    // Optional live Wicked VFX meshes (EmittedParticleSystem billboards & HairParticleSystem meadow strands)
    const std::vector<MeshData>* extraAdditiveVfxMeshes{nullptr};
    const MeshData* hairMeadowMesh{nullptr};

    // Phase-4 Production World, Hybrid BVH Ray-Tracing, Clustered Forward+ & NavMesh Debug
    const std::vector<MeshData>* extraOpaqueWorldMeshes{nullptr}; // Multi-biome Terrain, Torii Gate, Jolt Rigid Bodies
    const SceneBVH* hybridRayBvh{nullptr};                        // SAH BVH for ray-traced soft shadows, RTAO & glossy reflections
    bool enableHybridRayTracing{false};
    float reflectionRoughness{0.035f};
    const ClusteredLightGrid* clusteredLights{nullptr};           // 16x9x24 Forward+ clustered point lights
    const std::vector<Vec3>* navPathDebug{nullptr};               // Funnel-smoothed NavMesh A* path overlay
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
