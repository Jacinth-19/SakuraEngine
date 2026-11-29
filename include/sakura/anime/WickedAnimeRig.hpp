#pragma once

#include "sakura/anime/VrmCharacterAsset.hpp"
#include "sakura/anime/WickedAnimeSystems.hpp"
#include "sakura/core/Scene.hpp"

#include <cstddef>
#include <memory>
#include <vector>

namespace sakura::anime {

MeshData makeSculptedAnimeHeadMesh(std::uint32_t rings = 32, std::uint32_t sectors = 40);
MeshData makeTaperedHairStrandMesh(std::uint32_t lengthSegments = 18, std::uint32_t radialSegments = 12,
                                   float curveBend = 0.18f);
MeshData makePleatedSkirtMesh(std::uint32_t rings = 18, std::uint32_t sectors = 64, std::uint32_t pleats = 14);
MeshData makeTaperedLimbMesh(std::uint32_t rings = 16, std::uint32_t sectors = 24,
                             float topRadius = 1.0f, float bottomRadius = 0.72f);
MeshData makeHardEdgedKatanaBladeMesh(float length = 0.88f, float width = 0.032f, float thickness = 0.010f);

struct ComputedDrawCall {
    std::size_t meshIndex{0};
    std::size_t materialIndex{0};
    int vrmMaterialIndex{-1}; // >= 0 when backed by a real VRM material + embedded textures
    Mat4 worldMatrix{Mat4::identity()};
    bool castsShadow{true};
    bool drawOutline{true};
    bool isCharacter{true};
    bool isAdditiveTrail{false};
};

class WickedAnimeRig {
public:
    DemoScene scene;
    std::shared_ptr<VrmCharacterAsset> vrmCharacter;
    ExpressionComponent expressions;
    HumanoidComponent humanoid;
    SpringPhysicsSystem springs;
    TwoBoneIKChain leftFootIK;
    TwoBoneIKChain rightFootIK;
    RibbonTrail bladeTrail;
    WickedEditorConfig config;

    // Feature #6: Guilty Gear / ArcSys Perspective-Foreshortening & Smear-Frame Controls
    bool swordSlashActionMode{false};
    float actionSlashPhase{0.95f};

    // Multi-Character VRM Party Instancing Transform & Stage Flag
    Vec3 rootWorldPosition{0.0f, 0.0f, 0.0f};
    float rootYawRadians{0.0f};
    bool renderEnvironment{true};

    // Indexed handles for katana & trail instances
    int hiltInstance{-1};
    int tsubaInstance{-1};
    int bladeInstance{-1};
    std::size_t trailMeshIndex{0};
    std::size_t trailMaterialIndex{0};
    std::vector<ComputedDrawCall> vrmSubmeshDraws;

    Vec3 headWorldPosition{0.0f, 1.54f, 0.0f};
    Vec3 headForwardWorld{0.0f, 0.0f, 1.0f};
    Vec3 headRightWorld{1.0f, 0.0f, 0.0f};
    Mat4 lastRootMatrix{Mat4::identity()};
    Mat4 lastHeadMatrix{Mat4::identity()};
    Mat4 lastRightHandMatrix{Mat4::identity()};

    static WickedAnimeRig createShowcase();

    void applyConfig(const WickedEditorConfig& newConfig);
    void stepSimulation(float dtSeconds, float elapsedSeconds, Vec3 cameraPosition);
    std::vector<ComputedDrawCall> buildDrawCalls(float elapsedSeconds) const;
    std::vector<CapsuleOccluder> buildCapsuleOccluders() const;
};

} // namespace sakura::anime
