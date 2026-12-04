#pragma once

#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sakura::anime {

// Mirrors Wicked Engine's MaterialComponent::SHADERTYPE anime/stylized shading modes.
enum class WickedShaderType : std::uint32_t {
    PBR = 0,
    MToon = 1,
    WickedCartoon = 2,   // Wicked Engine SHADERTYPE_CARTOON (2-stage SSS wraparound + crisp cel specular)
    AnisotropicHair = 3, // Wicked Engine SHADERTYPE_PBR_ANISOTROPIC + angel-ring highlight
    ClothSheen = 4,      // Wicked Engine SHADERTYPE_PBR_CLOTH (Estevez & Kulla Charlie sheen)
    ClearcoatEye = 5,    // Wicked Engine SHADERTYPE_PBR_CLEARCOAT (cornea highlight + iris depth)
    Unlit = 6
};

// VRM 0.0 / VRMC 1.0 preset expressions supported by Wicked Engine's ExpressionComponent.
enum class ExpressionPreset : std::size_t {
    Happy = 0,
    Angry,
    Sad,
    Relaxed,
    Surprised,
    Aa,
    Ih,
    Ou,
    Ee,
    Oh,
    Blink,
    BlinkLeft,
    BlinkRight,
    LookUp,
    LookDown,
    LookLeft,
    LookRight,
    Neutral,
    Count
};

enum class ExpressionOverride : std::uint8_t {
    None = 0,
    Block = 1,
    Blend = 2
};

struct MorphTargetBinding {
    std::uint32_t meshIndex{0};
    std::uint32_t morphIndex{0};
    float weight{1.0f};
};

struct ExpressionEntry {
    std::string name;
    ExpressionPreset preset{ExpressionPreset::Neutral};
    float weight{0.0f};
    bool isBinary{false};
    ExpressionOverride overrideMouth{ExpressionOverride::None};
    ExpressionOverride overrideBlink{ExpressionOverride::None};
    ExpressionOverride overrideLook{ExpressionOverride::None};
    std::vector<MorphTargetBinding> morphBindings;

    float effectiveWeight() const noexcept {
        const float w = saturate(weight);
        return isBinary ? (w >= 0.5f ? 1.0f : 0.0f) : w;
    }
};

struct EvaluatedFacialPose {
    float blinkLeft{0.0f};
    float blinkRight{0.0f};
    float happy{0.0f};
    float angry{0.0f};
    float sad{0.0f};
    float relaxed{0.0f};
    float surprised{0.0f};
    float mouthOpen{0.0f};  // jaw drop (Aa / Oh / Surprised)
    float mouthWide{0.0f};  // smile/spread (Ih / Ee / Happy)
    float mouthRound{0.0f}; // rounded lips (Ou / Oh)
    float lookHorizontal{0.0f};
    float lookVertical{0.0f};
};

// Mirrors Wicked Engine's ExpressionComponent + Editor/ExpressionWindow controls.
struct ExpressionComponent {
    std::vector<ExpressionEntry> expressions;
    std::array<int, static_cast<std::size_t>(ExpressionPreset::Count)> presetIndices{};

    bool forceTalking{false};
    float blinkFrequency{0.32f}; // blinks per second
    float blinkLength{0.16f};    // duration of a blink in seconds
    int blinkCount{1};           // 1..4 consecutive blinks per event
    float lookFrequency{0.22f};  // look-aways per second
    float lookLength{0.85f};     // duration of look-away in seconds

    // Runtime procedural timers
    float blinkTimer{0.35f};
    float lookTimer{0.10f};
    float talkingTimer{0.0f};
    std::array<float, 4> lookWeights{0.0f, 0.0f, 0.0f, 0.0f};
    ExpressionPreset currentTalkingPhoneme{ExpressionPreset::Aa};
    std::uint32_t rngState{0x5A17C9E3u};

    static ExpressionComponent makeDefaultVrmSet();
    void setPresetWeight(ExpressionPreset preset, float weight, bool binary = false);
    void setWeight(ExpressionPreset preset, float weight) { setPresetWeight(preset, weight, false); }
    void clearEmotionWeights() {
        setPresetWeight(ExpressionPreset::Happy, 0.0f, false);
        setPresetWeight(ExpressionPreset::Angry, 0.0f, false);
        setPresetWeight(ExpressionPreset::Sad, 0.0f, false);
        setPresetWeight(ExpressionPreset::Relaxed, 0.0f, false);
        setPresetWeight(ExpressionPreset::Surprised, 0.0f, false);
        setPresetWeight(ExpressionPreset::Neutral, 0.0f, false);
    }
    float getPresetWeight(ExpressionPreset preset) const noexcept;
    void update(float dtSeconds) noexcept;
    EvaluatedFacialPose evaluatePose() const noexcept;
};

// VRM Humanoid bones matching Wicked Engine's HumanoidComponent::HumanoidBone.
enum class HumanoidBone : std::size_t {
    Hips = 0,
    Spine,
    Chest,
    UpperChest,
    Neck,
    Head,
    LeftEye,
    RightEye,
    Jaw,
    LeftUpperArm,
    LeftLowerArm,
    LeftHand,
    RightUpperArm,
    RightLowerArm,
    RightHand,
    LeftUpperLeg,
    LeftLowerLeg,
    LeftFoot,
    RightUpperLeg,
    RightLowerLeg,
    RightFoot,
    Count
};

// Mirrors Wicked Engine's HumanoidComponent + Editor/HumanoidWindow controls.
struct HumanoidComponent {
    std::array<int, static_cast<std::size_t>(HumanoidBone::Count)> boneInstances{};
    bool lookAtEnabled{true};
    bool capsuleShadowEnabled{true};
    bool ragdollEnabled{false};
    Vec3 lookAtTarget{0.45f, 2.02f, 2.8f};
    float defaultFacing{1.0f}; // +Z forward

    Vec2 headRotationMax{radians(55.0f), radians(30.0f)}; // horizontal, vertical radians
    float headRotationSpeed{0.16f};
    Vec2 eyeRotationMax{radians(20.0f), radians(14.0f)};
    float eyeRotationSpeed{0.28f};

    float headSize{1.0f};
    float armSpacing{0.0f};
    float legSpacing{0.0f};

    Quat headDeltaRotation{Quat::identity()};
    Quat leftEyeDeltaRotation{Quat::identity()};
    Quat rightEyeDeltaRotation{Quat::identity()};

    HumanoidComponent();
    void updateLookAt(Vec3 headWorldPos, Quat characterRootRot, float dtSeconds) noexcept;
};

// Mirrors Wicked Engine's ColliderComponent (Sphere, Capsule, Plane) for VRM SpringBones.
enum class ColliderShape : std::uint8_t {
    Sphere = 0,
    Capsule = 1,
    Plane = 2
};

struct SpringCollider {
    std::string name;
    ColliderShape shape{ColliderShape::Sphere};
    Vec3 offset{0.0f, 0.0f, 0.0f}; // center for Sphere/Plane, base for Capsule
    Vec3 tail{0.0f, 0.0f, 0.0f};   // tip for Capsule, normal for Plane
    float radius{0.12f};
    int parentBoneInstance{-1};    // -1 = character root space

    // Computed world-space state
    Vec3 worldCenter{};
    Vec3 worldTail{};
    float worldRadius{0.12f};

    Vec3 resolveSphereCollision(Vec3 point, float hitRadius) const noexcept;
};

// Mirrors Wicked Engine's SpringComponent + Editor/SpringWindow controls.
struct SpringNode {
    std::string name;
    int drawInstanceIndex{-1};
    int parentSpringIndex{-1}; // -1 = anchored to character/head transform
    Vec3 localAnchor{};        // anchor in parent/head/character space
    Vec3 restBoneAxis{0.0f, -0.22f, 0.0f};
    float boneLength{0.22f};

    float stiffnessForce{0.38f};
    float dragForce{0.24f};
    float windForce{0.55f};
    float gravityPower{0.22f};
    Vec3 gravityDir{0.0f, -1.0f, 0.0f};
    float hitRadius{0.065f};
    bool gravityEnabled{true};
    bool disabled{false};

    // Runtime Verlet state (world space)
    bool initialized{false};
    Vec3 worldRoot{};
    Vec3 currentTail{};
    Vec3 prevTail{};
    Quat currentRotation{Quat::identity()};
};

struct WeatherWind {
    Vec3 direction{0.86f, 0.12f, 0.48f};
    float speed{3.4f};
    float waveSize{1.35f};
    float turbulence{0.35f};
};

class SpringPhysicsSystem {
public:
    std::vector<SpringNode> nodes;
    std::vector<SpringCollider> colliders;
    WeatherWind wind{};

    void resetAll(const Mat4& rootTransform, const Mat4& headTransform) noexcept;
    void step(float dtSeconds, float elapsedSeconds,
              const Mat4& rootTransform, const Mat4& headTransform) noexcept;
};

// Mirrors Wicked Engine's InverseKinematicsComponent + Character foot placement.
// Analytic (law-of-cosines) two-bone solution. Single source of truth for both the rig chain
// below and any standalone solver: exact, iteration-free, and with an explicit reach report so
// gameplay can tell "the target is out of range" from "the knee is just bent".
struct TwoBoneIkResult {
    Vec3 jointPosition{};   // elbow / knee
    Vec3 endPosition{};     // wrist / ankle actually reached
    Vec3 poleDirection{};   // unit bend direction inside the chain plane
    bool reachable = false; // false when the chain had to clamp to full extension
    float extension = 0.0f; // 0 = fully folded, 1 = straight
};

TwoBoneIkResult solveTwoBoneIk(Vec3 rootPosition, Vec3 targetPosition, float upperLength,
                               float lowerLength, Vec3 poleTarget, float softnessMeters = 0.0f);

struct TwoBoneIKChain {
    std::string name;
    Vec3 rootPos{};
    Vec3 midPos{};
    Vec3 endPos{};
    Vec3 poleVector{0.0f, 0.0f, 1.0f};
    Vec3 targetPos{};
    float upperLength{0.38f};
    float lowerLength{0.38f};
    std::uint32_t iterationCount{8};
    bool enabled{true};

    void solve() noexcept;
};

// Mirrors Wicked Engine's wi::TrailRenderer for camera-facing / oriented anime ribbons & slashes.
struct TrailPoint {
    Vec3 position{};
    float width{0.12f};
    Vec4 color{1.0f, 0.55f, 0.78f, 1.0f};
};

class RibbonTrail {
public:
    std::vector<TrailPoint> points;
    std::vector<std::size_t> cutIndices;
    Vec4 baseTint{1.0f, 0.62f, 0.84f, 0.92f};
    std::uint32_t subdivision{6};

    void clear() noexcept;
    void addPoint(Vec3 position, float width, Vec4 color = {1.0f, 1.0f, 1.0f, 1.0f});
    void cut();
    void fade(float amount) noexcept;
    MeshData buildCameraFacingMesh(Vec3 cameraPosition) const;
};

// Mirrors Wicked Engine's capsuleShadowHF.hlsli analytical soft capsule shadow & reflection blocker.
struct CapsuleOccluder {
    Vec3 pointA{};
    Vec3 pointB{};
    float radius{0.18f};
};

float sphericalCapsIntersection(float cosCap1, float cosCap2, float cap2Radians, float cosDistance) noexcept;
float directionalOcclusionSphere(Vec3 pos, Vec3 sphereCenter, float sphereRadius, Vec3 coneDirUnit, float coneAngleRadians) noexcept;
float directionalOcclusionCapsule(Vec3 pos, const CapsuleOccluder& capsule, Vec3 coneDirUnit, float coneAngleRadians) noexcept;

// Mirrors Wicked Engine's VRM_ToonMaterialCustomize & VRM 0.0/1.0 JSON extension loader.
struct VrmImportSummary {
    bool isVrm0{false};
    bool isVrm1{false};
    std::string title;
    std::string author;
    std::size_t expressionCount{0};
    std::size_t springBoneCount{0};
    std::size_t colliderCount{0};
    std::size_t humanoidBoneCount{0};
    std::size_t mtoonMaterialCount{0};
};

void customizeVrmToonMaterial(const std::string& materialName, MaterialDefinition& material, bool& castsShadow);
VrmImportSummary parseVrmJsonMetadata(const std::string& jsonText,
                                      ExpressionComponent* outExpressions = nullptr,
                                      SpringPhysicsSystem* outSprings = nullptr);

// Mirrors Wicked Engine's Editor window states (GraphicsWindow, SpringWindow, ExpressionWindow, HumanoidWindow, WeatherWindow).
struct WickedEditorConfig {
    // ExpressionWindow
    ExpressionPreset activeEmotion{ExpressionPreset::Happy};
    float emotionWeight{0.72f};
    bool binaryExpression{false};
    bool forceTalking{false};
    float blinkFrequency{0.34f};

    // SpringWindow
    bool springsEnabled{true};
    float springStiffnessMultiplier{1.0f};
    float springDragMultiplier{1.0f};
    float springWindMultiplier{1.0f};
    float springGravityMultiplier{1.0f};

    // HumanoidWindow
    bool lookAtEnabled{true};
    Vec3 lookAtTarget{0.42f, 2.00f, 2.85f};
    float headScale{1.0f};
    float armSpacing{0.04f};

    // GraphicsWindow (Anime / Cartoon extensions)
    bool cartoonSobelOutline{true};
    float outlineThreshold{0.11f};
    float outlineThickness{1.35f};
    Vec4 outlineColor{0.08f, 0.04f, 0.13f, 0.92f};

    bool capsuleShadowsEnabled{true};
    float capsuleShadowFade{0.18f};
    float capsuleShadowAngleDeg{34.0f};

    bool lightShaftsEnabled{true};
    float lightShaftsDensity{0.42f};
    bool ribbonTrailsEnabled{true};
    bool blushEnabled{true};
    bool dofEnabled{false};
    int toneMapMode{1}; // 0=ACES, 1=AgX, 2=Uchimura, 3=Uncharted2, 4=Reinhard, 5=Neutral
    int qualityTier{2}; // 0=Mobile, 1=Laptop, 2=High-end
    int vfxMode{0};
    bool drawDebugGizmos{false};
};

const char* expressionPresetName(ExpressionPreset preset) noexcept;
const char* wickedShaderTypeName(WickedShaderType type) noexcept;

} // namespace sakura::anime
