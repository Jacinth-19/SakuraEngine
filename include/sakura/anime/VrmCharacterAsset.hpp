#pragma once

#include "sakura/anime/WickedAnimeSystems.hpp"
#include "sakura/core/Scene.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace sakura::anime {

enum class VrmAlphaMode : std::uint8_t {
    Opaque = 0,
    Mask   = 1,
    Blend  = 2,
};

enum class VrmSurfaceCategory : std::uint8_t {
    Generic       = 0,
    FaceSkin      = 1,
    BodySkin      = 2,
    EyeWhite      = 3,
    EyeIris       = 4,
    EyeHighlight  = 5,
    FaceBrow      = 6,
    FaceLashLine  = 7,
    FaceMouth     = 8,
    HairFrontBang = 9,
    HairBack      = 10,
    Cloth         = 11,
};

struct VrmTextureRGBA {
    std::string name;
    std::uint32_t width = 0u;
    std::uint32_t height = 0u;
    bool srgb = true;
    std::vector<std::uint8_t> pixels; // RGBA8

    bool valid() const noexcept { return width > 0u && height > 0u && pixels.size() == static_cast<std::size_t>(width) * height * 4u; }
    Vec4 sampleBilinear(Vec2 uv, bool decodeSrgbToLinear = true) const noexcept;
};

// Artist-authored 256x256 2D Signed Distance Field (SDF) Face Threshold Map
// Interpolated by (dot(headForward, lightDir), dot(headRight, lightDir)) for triangle-free anime face cel-shading
struct SdfFaceThresholdMap {
    std::uint32_t width = 256u;
    std::uint32_t height = 256u;
    std::vector<float> texels; // [0..1] light-angle threshold values

    static SdfFaceThresholdMap createAnimeAuthoringPreset(std::uint32_t resolution = 256u);
    float sampleBilinear(float u, float v) const noexcept;
    float evaluateShadow(Vec3 worldPos, Vec3 headCenter, Vec3 headForward, Vec3 headRight,
                         Vec3 lightDir, float softness = 0.045f, float faceRadiusX = 0.098f,
                         float faceHalfHeight = 0.115f) const noexcept;
};

struct VrmMaterialInfo {
    std::string name;
    VrmAlphaMode alphaMode = VrmAlphaMode::Opaque;
    VrmSurfaceCategory category = VrmSurfaceCategory::Generic;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;

    int baseTextureIndex = -1;
    int shadeTextureIndex = -1;
    int matcapTextureIndex = -1;
    int specularNoiseTexIndex = -1;
    int outlineWidthTexIndex = -1;

    Vec4 baseColor{1.0f, 1.0f, 1.0f, 1.0f};
    Vec4 shadeColor{0.88f, 0.78f, 0.84f, 1.0f};
    Vec4 outlineColor{0.24f, 0.09f, 0.13f, 1.0f};
    float outlineWidthMeters = 0.0016f;
    float shadeShift = -0.15f;
    float shadeToony = 0.90f;

    // Full MToon 1.0 Parity Parameters
    float giEqualization = 0.86f; // flattens curved normal indirect GI variation on anime skin/cloth
    Vec3 parametricRimColor{0.96f, 0.76f, 0.88f};
    float parametricRimFresnelPower = 4.2f;
    float parametricRimLift = 0.03f;
    float rimLightingMix = 0.65f; // 0 = unlit rim, 1 = sun-lit masked rim
    Vec3 matcapTint{1.0f, 1.0f, 1.0f};
    float uvScrollSpeedX = 0.0f;
    float uvScrollSpeedY = 0.0f;
    float uvRotationSpeed = 0.0f;
    std::uint8_t outlineWidthMode = 1u; // 0=None, 1=WorldCoordinates, 2=ScreenCoordinates
    float outlineLightingMix = 0.85f;
};

struct VrmMorphTargetDelta {
    std::vector<Vec3> positionDeltas;
    std::vector<Vec3> normalDeltas;
};

struct VrmExpressionMorphBinding {
    ExpressionPreset preset = ExpressionPreset::Neutral;
    int meshIndex = 0;
    int targetIndex = 0;
    float weightScale = 1.0f;
};

struct VrmSourceMesh {
    std::string name;
    int skinIndex = -1;
    std::vector<Vertex> restVertices;
    // Feature #5: Baked seam-free smooth normals (TEXCOORD_1/Tangent equivalent) + Vertex-Color Outline Masks:
    // mask.x (R) = outline width multiplier, mask.y (G) = Z-offset bias, mask.z (B) = shadow threshold bias
    std::vector<Vec3> bakedSmoothNormals;
    std::vector<Vec3> vertexOutlineMasks;

    std::vector<VrmMorphTargetDelta> morphTargets;

    struct SubmeshPrimitive {
        std::size_t vrmMaterialIndex = 0u;
        std::size_t sceneMeshSlot = 0u;
        std::size_t sceneMaterialSlot = 0u;
        std::vector<std::uint32_t> indices;
    };
    std::vector<SubmeshPrimitive> submeshes;

    // Runtime buffers for LBS skinning & Feature #6 Motion-Vector Smear-Frame Extrusion
    std::vector<Vec3> prevSkinnedPositions;
    bool hasPrevPositions = false;
};

struct VrmNode {
    std::string name;
    int parent = -1;
    std::vector<int> children;
    Vec3 restTranslation{0.0f, 0.0f, 0.0f};
    Quat restRotation{Quat::identity()};
    Vec3 restScale{1.0f, 1.0f, 1.0f};

    Vec3 animTranslation{0.0f, 0.0f, 0.0f};
    Quat animRotation{Quat::identity()};
    Vec3 animScale{1.0f, 1.0f, 1.0f};
    Mat4 extraBoneModifier{Mat4::identity()}; // Feature #6: ArcSys camera-axis foreshortening matrix
    Mat4 localMatrix{Mat4::identity()};
    Mat4 worldMatrix{Mat4::identity()};
};

struct VrmSkin {
    std::vector<int> joints;
    std::vector<Mat4> inverseBindMatrices;
};

struct VrmSpringBoneChain {
    int nodeIndex = -1;
    float stiffness = 0.55f;
    float dragForce = 0.28f;
    float gravityPower = 0.12f;
    float hitRadius = 0.03f;
    float boneLength = 0.12f;
    Vec3 localChildDir{0.0f, -1.0f, 0.0f};
    bool initialized = false;
    Vec3 currentTailWorld{};
    Vec3 prevTailWorld{};
};

// Feature #6: Guilty Gear / ArcSys Perspective-Foreshortening & Smear-Frame Bone Modifiers
struct ArcSysBoneSmearModifier {
    bool enablePerspectiveForeshortening = false;
    float foregroundLimbScale = 1.38f;  // Enlarges sword hand / reaching limb along camera axis
    float perpendicularExpand = 1.16f;

    bool enableMotionSmearFrames = false;
    float smearVelocityScale = 0.55f;   // Trailing-edge vertex extrusion length
    float smearMaxStretchMeters = 0.22f;

    static Mat4 computeCameraForeshorteningMatrix(Vec3 boneWorldPos, Vec3 cameraWorldPos,
                                                  float depthScale, float orthoScale) noexcept;
};

// Per-vertex smooth-normal & outline channel mask baker (usable on both VRM and hard-edged OBJ/katana meshes)
void bakeSmoothOutlineNormalsAndMasks(const std::vector<Vertex>& vertices,
                                      const std::vector<std::uint32_t>& indices,
                                      std::vector<Vec3>& outSmoothNormals,
                                      std::vector<Vec3>& outOutlineMasks,
                                      const VrmTextureRGBA* outlineWidthMaskTex = nullptr);

struct VrmWorldColliderSphere {
    Vec3 center{0.0f, 0.0f, 0.0f};
    float radius = 0.10f;
};

class VrmCharacterAsset {
public:
    std::string title = "Victoria Rubin";
    std::string licenseName = "CC0";
    std::string sourcePath;
    bool loaded = false;
    bool facesNegativeZInRest = true; // VRM 0.0 faces -Z in glTF rest space; rotated 180 deg around Y

    std::vector<VrmTextureRGBA> textures;
    std::vector<VrmMaterialInfo> materials;
    std::vector<VrmNode> nodes;
    std::vector<VrmSkin> skins;
    std::vector<VrmSourceMesh> meshes;
    std::vector<VrmExpressionMorphBinding> morphBindings;
    std::vector<VrmSpringBoneChain> springChains;
    std::vector<VrmWorldColliderSphere> externalWorldColliders; // Live Jolt Physics v5 coupled colliders!
    std::unordered_map<std::string, int> humanoidNodeMap; // e.g. "hips", "head", "rightUpperArm", "rightHand"

    SdfFaceThresholdMap sdfFaceMap;
    ArcSysBoneSmearModifier arcSysModifier{};

    // Resolves default asset path ("assets/models/Victoria_Rubin.vrm") across CWD / parent dirs
    static std::string resolveDefaultVrmPath();
    bool loadFromFile(const std::string& path);

    int findHumanoidNode(const std::string& vrmBoneName) const noexcept;
    Vec3 getNodeWorldPosition(int nodeIdx, const Mat4& characterRootWorld) const noexcept;

    // Steps skeletal pose, VRM morph targets, VRM spring bones, ArcSys foreshortening & smear frames,
    // and writes skinned vertices + baked smooth normals directly into DemoScene mesh slots!
    void updateAndSkinToScene(DemoScene& scene,
                              const Mat4& characterRootWorld,
                              const ExpressionComponent& expressions,
                              const HumanoidComponent& humanoid,
                              const WeatherWind& wind,
                              float dtSeconds,
                              float elapsedSeconds,
                              Vec3 cameraWorldPos,
                              bool swordSlashActionPose = false,
                              float actionSlashPhase = 0.0f);
};

} // namespace sakura::anime
