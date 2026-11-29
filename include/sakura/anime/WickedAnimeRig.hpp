#pragma once

#include "sakura/anime/WickedAnimeSystems.hpp"
#include "sakura/core/Scene.hpp"

#include <cstddef>
#include <vector>

namespace sakura::anime {

MeshData makeSculptedAnimeHeadMesh(std::uint32_t rings = 32, std::uint32_t sectors = 40);
MeshData makeTaperedHairStrandMesh(std::uint32_t lengthSegments = 18, std::uint32_t radialSegments = 12,
                                   float curveBend = 0.18f);
MeshData makePleatedSkirtMesh(std::uint32_t rings = 18, std::uint32_t sectors = 64, std::uint32_t pleats = 14);
MeshData makeTaperedLimbMesh(std::uint32_t rings = 16, std::uint32_t sectors = 24,
                             float topRadius = 1.0f, float bottomRadius = 0.72f);

struct ComputedDrawCall {
    std::size_t meshIndex{0};
    std::size_t materialIndex{0};
    Mat4 worldMatrix{Mat4::identity()};
    bool castsShadow{true};
    bool drawOutline{true};
    bool isCharacter{true};
    bool isAdditiveTrail{false};
};

class WickedAnimeRig {
public:
    DemoScene scene;
    ExpressionComponent expressions;
    HumanoidComponent humanoid;
    SpringPhysicsSystem springs;
    TwoBoneIKChain leftFootIK;
    TwoBoneIKChain rightFootIK;
    RibbonTrail bladeTrail;
    WickedEditorConfig config;

    // Indexed handles for dynamic facial/humanoid animation
    int headInstance{-1};
    int leftIrisInstance{-1};
    int rightIrisInstance{-1};
    int leftPupilInstance{-1};
    int rightPupilInstance{-1};
    int leftHighlightAInstance{-1};
    int rightHighlightAInstance{-1};
    int leftHighlightBInstance{-1};
    int rightHighlightBInstance{-1};
    int leftUpperLashInstance{-1};
    int rightUpperLashInstance{-1};
    int leftBrowInstance{-1};
    int rightBrowInstance{-1};
    int mouthInstance{-1};
    int bladeInstance{-1};
    std::size_t trailMeshIndex{0};
    std::size_t trailMaterialIndex{0};

    Vec3 headWorldPosition{0.0f, 1.93f, 0.02f};
    Mat4 lastRootMatrix{Mat4::identity()};
    Mat4 lastHeadMatrix{Mat4::identity()};

    static WickedAnimeRig createShowcase();

    void applyConfig(const WickedEditorConfig& newConfig);
    void stepSimulation(float dtSeconds, float elapsedSeconds, Vec3 cameraPosition);
    std::vector<ComputedDrawCall> buildDrawCalls(float elapsedSeconds) const;
    std::vector<CapsuleOccluder> buildCapsuleOccluders() const;
};

} // namespace sakura::anime
