#pragma once

#include "sakura/anime/VrmCharacterAsset.hpp"
#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/engine/JoltPhysicsSystem.hpp"
#include "sakura/renderer/SoftwareRenderer.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sakura::anime {

// ============================================================================
// 1. 3D-Mesh-Topology-Driven 2D EDT Signed Distance Field (SDF) Face Map Baker
// ============================================================================
struct TopologySdfBakeStats {
    std::uint32_t resolution{256u};
    std::uint32_t angleSlices{32u};
    std::uint32_t faceTrianglesRasterized{0u};
    std::uint32_t coveredFaceTexels{0u};
    float minThreshold{0.0f};
    float maxThreshold{1.0f};
};

class TopologyFaceSdfBaker {
public:
    // Exact O(W*H) Felzenszwalb-Huttenlocher 2D Euclidean Distance Transform (squared distance -> pixels)
    static std::vector<float> computeSignedDistance2D(const std::vector<std::uint8_t>& insideMask,
                                                      std::uint32_t width,
                                                      std::uint32_t height);

    // Extracts 3D FaceSkin mesh topology & normals from a loaded VRM asset, sweeps N azimuth light angles,
    // computes exact 2D EDT signed distances per angle, and integrates a smooth 256x256 SDF threshold map!
    static SdfFaceThresholdMap bakeFromVrmTopology(const VrmCharacterAsset& vrm,
                                                   std::uint32_t resolution = 256u,
                                                   std::uint32_t angleSlices = 32u,
                                                   TopologySdfBakeStats* outStats = nullptr);

    // Renders a 512x256 diagnostic preview (Left: SDF heatmap + contour isolines, Right: 4-angle cel shadow sweep)
    static renderer::ImageRGBA8 renderDiagnosticPreview(const SdfFaceThresholdMap& sdfMap);
};

// ============================================================================
// 2. Jolt Physics v5 <-> VRM Verlet SpringBone World Collider Bridge
// ============================================================================
class JoltSpringBoneBridge {
public:
    static std::size_t syncCollidersToVrm(const JoltPhysicsWorld& joltWorld,
                                          VrmCharacterAsset& targetVrm,
                                          Vec3 characterRootPos = {0.0f, 0.0f, 0.0f},
                                          float maxCaptureRadius = 4.5f);
};

// ============================================================================
// 3. YAML-Backed ArcSys Foreshortening & Smear-Frame Timeline Clip
// ============================================================================
struct ArcSysKeyframe {
    float timeSec{0.0f};
    float foregroundLimbScale{1.0f};
    float perpendicularExpand{1.0f};
    float smearVelocityScale{0.0f};
    float slashPhase{0.0f};
    float rimLiftBoost{0.03f};
    ExpressionPreset expression{ExpressionPreset::Happy};
};

class ArcSysTimelineClip {
public:
    std::string clipName{"ArcSys_Crimson_Spirit_Finisher"};
    float durationSec{1.60f};
    bool looping{true};
    std::vector<ArcSysKeyframe> keyframes;

    static ArcSysTimelineClip createCrimsonFinisherPreset();

    ArcSysKeyframe evaluate(float timeSec) const noexcept;
    void applyToRig(WickedAnimeRig& rig, float timeSec) const;

    std::string toYaml() const;
    bool fromYaml(const std::string& yamlText);
    bool saveToFile(const std::string& path) const;
    bool loadFromFile(const std::string& path);
};

// ============================================================================
// 4. Multi-Character VRM Party Instancing Director (3-Heroine Squad)
// ============================================================================
struct PartyHeroineMember {
    std::string codeName;
    std::string roleTitle;
    Vec3 outfitTint{1.0f, 1.0f, 1.0f};
    Vec3 rimAuraColor{1.0f, 0.78f, 0.88f};
    std::unique_ptr<WickedAnimeRig> rig;
};

class VrmPartyDirector {
public:
    void initializeThreeHeroineParty(WickedAnimeRig& leadVictoriaRig);
    void stepParty(WickedAnimeRig& leadVictoriaRig,
                   const JoltPhysicsWorld* optionalJoltWorld,
                   float dtSeconds,
                   float elapsedSeconds,
                   Vec3 cameraPosition);

    const std::vector<const WickedAnimeRig*>& companionRigPointers() const noexcept { return companionPtrs_; }
    const std::vector<PartyHeroineMember>& companions() const noexcept { return companions_; }
    const TopologySdfBakeStats& sdfBakeStats() const noexcept { return sdfStats_; }
    const SdfFaceThresholdMap& bakedTopologySdf() const noexcept { return bakedFaceSdf_; }
    bool isInitialized() const noexcept { return initialized_; }

private:
    static void applyMToonPaletteVariant(WickedAnimeRig& targetRig,
                                         Vec3 clothTint,
                                         Vec3 hairTint,
                                         Vec3 rimColor,
                                         Vec3 matcapTint,
                                         float uvScrollX);

    bool initialized_{false};
    SdfFaceThresholdMap bakedFaceSdf_{};
    TopologySdfBakeStats sdfStats_{};
    std::vector<PartyHeroineMember> companions_;
    std::vector<const WickedAnimeRig*> companionPtrs_;
};

} // namespace sakura::anime
