#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"

namespace sakura {

enum class ShaderPinType : std::uint32_t {
    Float = 0,
    Vec2,
    Vec3,
    Vec4,
    Boolean,
    Texture2D,
};

enum class ShaderNodeCategory : std::uint8_t {
    InputGeometry = 0,
    InputBasicScene = 1,
    TextureAndUV = 2,
    Artistic = 3,
    MathBasicRange = 4,
    MathVectorTrig = 5,
    Procedural = 6,
    UtilityLogic = 7,
    AnimeStylized = 8,
    MasterStack = 9,
};

const char* shaderNodeCategoryName(ShaderNodeCategory cat) noexcept;

// Preserves 0..19 exact enum values for YAML asset compatibility while adding full Unity URP Node Library (20..62)!
enum class ShaderNodeType : std::uint32_t {
    // Legacy / Core Inputs (0..6)
    UV = 0,
    NormalVector = 1,
    ViewDirection = 2,
    LightDirection = 3,
    Time = 4,
    FloatConst = 5,
    ColorConst = 6,
    // Legacy / Core Math & Procedural (7..11)
    Add = 7,
    Multiply = 8,
    Lerp = 9,
    Dot = 10,
    VoronoiNoise = 11,
    // Anime & Stylized Nodes (12..17)
    ToonRampStep = 12,
    WickedCartoonSSS = 13,
    SdfFaceShadow = 14,
    KajiyaHairSpecular = 15,
    FresnelRim = 16,
    HalftoneScreentone = 17,
    // Master Outputs (18..19)
    AnimeToonMaster = 18,
    PBRMaster = 19,

    // --- Full Unity URP Shader Graph Expansion (20..62) ---
    // Input -> Geometry & Scene
    PositionWorld = 20,
    TangentVector = 21,
    BitangentVector = 22,
    ScreenPosition = 23,
    VertexColor = 24,
    Vector2Const = 25,
    Vector3Const = 26,
    CameraDepth = 27,
    FresnelEffect = 28,
    BlackboardProperty = 29,

    // UV & Texture Sampling (incl. Flipbook for Fire/Smoke/Plasma VFX!)
    SampleTexture2D = 30,
    TilingAndOffset = 31,
    RotateUV = 32,
    PolarCoordinates = 33,
    TwirlUV = 34,
    RadialShearUV = 35,
    FlipbookUV = 36,

    // Artistic Adjustments
    BlendColor = 37,
    Contrast = 38,
    HueShift = 39,
    Saturation = 40,
    ReplaceColor = 41,
    InvertColors = 42,
    ColorRamp = 43,

    // Math -> Basic, Range, Wave & Vector
    Subtract = 44,
    Divide = 45,
    Power = 46,
    SquareRoot = 47,
    OneMinus = 48,
    SaturateNode = 49,
    ClampNode = 50,
    SmoothstepNode = 51,
    StepNode = 52,
    FractionNode = 53,
    Posterize = 54,
    RemapNode = 55,
    SineWave = 56,
    CosineWave = 57,
    CrossProduct = 58,
    NormalizeVec = 59,

    // Procedural Shapes & Noise
    SimpleNoise = 60,
    GradientNoise = 61,
    Checkerboard = 62,
    RoundedRectangle = 63,
    EllipseShape = 64,
    PolygonHexShape = 65,

    // Utility / Channel / Logic
    SplitChannels = 66,
    CombineChannels = 67,
    BranchIf = 68,

    // Unity URP Master Stack Outputs
    URPLitMaster = 69,
    URPUnlitMaster = 70,
    SciFiHologramMaster = 71,
    SunFlareGlare = 72,   // URP-style optical sun-flare glare/starburst node (tint + intensity -> glare)
};

struct UrpNodeCatalogEntry {
    ShaderNodeType type;
    ShaderNodeCategory category;
    const char* displayName;
    const char* tooltip;
};

struct ShaderBlackboardProperty {
    std::string name = "BaseTint";
    std::string referenceName = "_BaseTint";
    ShaderPinType type = ShaderPinType::Vec4;
    Vec4 value{1.0f, 0.78f, 0.86f, 1.0f};
    float minLimit = 0.0f;
    float maxLimit = 1.0f;
    std::string texturePath;
    bool exposed = true;
};

struct ShaderPin {
    std::uint32_t id = 0;
    std::string name;
    ShaderPinType type = ShaderPinType::Vec3;
    bool isOutput = false;
    Vec4 defaultValue{0.0f, 0.0f, 0.0f, 1.0f};
};

struct ShaderNode {
    std::uint32_t id = 0;
    std::string title;
    ShaderNodeType type = ShaderNodeType::ColorConst;
    float posX = 40.0f;
    float posY = 40.0f;
    Vec4 param0{1.0f, 0.78f, 0.72f, 1.0f};   // primary color / tiling / scale / thresholds
    Vec4 param1{0.85f, 0.52f, 0.50f, 0.50f};  // secondary color / offset /cols-rows-speed
    std::string stringParam;                  // blackboard property ref or texture asset path
    bool previewExpanded = true;              // Unity URP inline per-node preview box!
    std::vector<ShaderPin> inputs;
    std::vector<ShaderPin> outputs;
};

struct ShaderLink {
    std::uint32_t id = 0;
    std::uint32_t fromNode = 0;
    std::uint32_t fromPin = 0;
    std::uint32_t toNode = 0;
    std::uint32_t toPin = 0;
};

struct ShaderEvalContext {
    Vec3 worldPos{0.0f, 0.0f, 0.0f};
    Vec2 uv{0.5f, 0.5f};
    Vec3 normal{0.0f, 0.0f, 1.0f};
    Vec3 tangent{1.0f, 0.0f, 0.0f};
    Vec3 viewDir{0.0f, 0.0f, 1.0f};
    Vec3 lightDir = normalize(Vec3{-0.42f, 0.72f, 0.55f});
    Vec4 vertexColor{1.0f, 1.0f, 1.0f, 1.0f};
    Vec2 screenUV{0.5f, 0.5f};
    float sceneDepth = 2.5f;
    float time = 0.0f;
    const std::unordered_map<std::string, Vec4>* materialOverrides = nullptr;
    const ImageData* boundSpriteAtlas = nullptr;
};

class ShaderGraph {
public:
    std::string name = "SakuraToonSkinSDF";
    bool isSciFiCategory = false;
    std::vector<ShaderBlackboardProperty> blackboard;

    static const std::vector<UrpNodeCatalogEntry>& allUrpNodeCatalog();
    static ShaderNodeCategory categoryOf(ShaderNodeType type) noexcept;

    std::uint32_t addNode(ShaderNodeType type, float x, float y, const std::string& customTitle = {});
    bool removeNode(std::uint32_t nodeId);
    std::uint32_t addBlackboardProperty(const ShaderBlackboardProperty& prop);
    const ShaderBlackboardProperty* findBlackboardProperty(const std::string& nameOrRef) const noexcept;

    bool connect(std::uint32_t fromNode, std::uint32_t fromPinIdx, std::uint32_t toNode, std::uint32_t toPinIdx);

    // Unity-parity link editing: "retargeting" re-points an already-connected input to a new source
    // (one link per input), and "Add Input" grows the master stack with a brand new input slot.
    bool retargetInput(std::uint32_t toNode, std::size_t toPinIdx,
                       std::uint32_t newFromNode, std::size_t newFromPinIdx);
    std::uint32_t addMasterInput(std::uint32_t masterNodeId, const std::string& pinName,
                                 ShaderPinType type, Vec4 defaultValue = {0.0f, 0.0f, 0.0f, 1.0f});
    std::uint32_t addMasterOutput(std::uint32_t masterNodeId, const std::string& pinName, ShaderPinType type);
    bool hasIncomingLink(std::uint32_t toNode, std::size_t toPinIdx) const noexcept;
    std::uint32_t incomingSourceNode(std::uint32_t toNode, std::size_t toPinIdx) const noexcept;
    static bool isMasterNodeType(ShaderNodeType type) noexcept;
    bool disconnectTo(std::uint32_t toNode, std::uint32_t toPinIdx);
    void clear() noexcept {
        nodes_.clear();
        links_.clear();
        blackboard.clear();
        nextId_ = 1u;
    }
    bool removeLinkById(std::uint32_t linkId) {
        for (auto it = links_.begin(); it != links_.end(); ++it) {
            if (it->id == linkId) {
                links_.erase(it);
                return true;
            }
        }
        return false;
    }

    bool topologicalSort(std::vector<std::uint32_t>& sortedNodeIds) const;
    Vec4 evaluateSurface(const ShaderEvalContext& ctx) const;
    std::string compileToGLSL() const;
    std::vector<std::uint8_t> renderPreviewSphereRGBA(
        std::uint32_t size = 128u,
        float timeSec = 0.6f,
        const std::unordered_map<std::string, Vec4>* overrides = nullptr,
        const ImageData* optionalTex = nullptr) const;

    // Non-Sci-Fi Stylized, Anime & Nature ShaderGraph Presets
    static ShaderGraph makeAnimeSkinSdfPreset();
    static ShaderGraph makeCelestialHairAngelRingPreset();
    static ShaderGraph makeSpiritBladeAuraPreset();
    static ShaderGraph makeNatureFireEmberFlipbookPreset();
    static ShaderGraph makeStylizedWaterCausticsPreset();

    // Sci-Fi URP ShaderGraph Presets (Hologram, Hex Plasma Forcefield, Phase Dissolve)
    static ShaderGraph makeSciFiCyberHologramPreset();
    static ShaderGraph makeSciFiPlasmaForcefieldPreset();
    static ShaderGraph makeSciFiPhaseDissolvePreset();

    const std::vector<ShaderNode>& nodes() const noexcept { return nodes_; }
    std::vector<ShaderNode>& nodesMut() noexcept { return nodes_; }
    const std::vector<ShaderLink>& links() const noexcept { return links_; }

private:
    const ShaderNode* findNode(std::uint32_t id) const noexcept;

    std::vector<ShaderNode> nodes_;
    std::vector<ShaderLink> links_;
    std::uint32_t nextId_ = 1u;
};

// ============================================================================
// Unity-Style Material Asset & Scene Material Binding Registry
// Create a ShaderGraph -> Assign it to a Material -> Assign Material to any GameObject!
// ============================================================================
struct MaterialAsset {
    std::string uid = "uid://mat_default";
    std::string name = "Mat_SakuraPorcelain";
    std::string shaderGraphName = "SakuraToonSkin_SDF";
    std::string mainTexturePath;
    bool transparent = false;
    bool doubleSided = false;
    float alphaClipThreshold = 0.05f;
    float emissionMultiplier = 1.0f;
    std::unordered_map<std::string, Vec4> propertyOverrides;

    Vec4 getPropertyOrDefault(const ShaderBlackboardProperty& prop) const noexcept;
    void setProperty(const std::string& refName, Vec4 val) { propertyOverrides[refName] = val; }
};

class MaterialRegistry {
public:
    MaterialRegistry();

    void registerDefaults(const std::vector<ShaderGraph>& graphs);

    std::size_t createMaterial(const std::string& name, const std::string& shaderGraphName);
    MaterialAsset* findByName(const std::string& name) noexcept;
    const MaterialAsset* findByName(const std::string& name) const noexcept;
    const std::vector<MaterialAsset>& materials() const noexcept { return materials_; }
    std::vector<MaterialAsset>& materialsMut() noexcept { return materials_; }

    // Assigns a MaterialAsset by name onto an ECS GameObject/Entity!
    void assignMaterialToEntity(std::uint32_t entityId, const std::string& materialName);
    std::string getEntityMaterialName(std::uint32_t entityId) const;
    const std::unordered_map<std::uint32_t, std::string>& entityAssignments() const noexcept { return entityMaterials_; }

    // Evaluates the assigned Material + ShaderGraph directly onto a 3D MeshData (for live viewport rendering!)
    static void shadeMeshWithMaterial(MeshData& mesh,
                                      const Mat4& worldTransform,
                                      const MaterialAsset& mat,
                                      const ShaderGraph& graph,
                                      Vec3 cameraWorldPos,
                                      Vec3 lightDir,
                                      float elapsedSeconds,
                                      const ImageData* optionalAtlas = nullptr);

    bool saveMaterialsYaml(const std::string& path = "assets/materials/project_materials.sakumat.yaml") const;
    bool loadMaterialsYaml(const std::string& path = "assets/materials/project_materials.sakumat.yaml");

private:
    std::vector<MaterialAsset> materials_;
    std::unordered_map<std::uint32_t, std::string> entityMaterials_;
    std::uint32_t nextUidCounter_ = 100u;
};

} // namespace sakura
