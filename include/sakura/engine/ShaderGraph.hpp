#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sakura/core/Math.hpp"

namespace sakura {

enum class ShaderPinType : std::uint32_t {
    Float = 0,
    Vec2,
    Vec3,
    Vec4,
};

enum class ShaderNodeType : std::uint32_t {
    // Inputs
    UV = 0,
    NormalVector,
    ViewDirection,
    LightDirection,
    Time,
    FloatConst,
    ColorConst,
    // Math & Procedural
    Add,
    Multiply,
    Lerp,
    Dot,
    VoronoiNoise,
    // Anime & Stylized Nodes
    ToonRampStep,
    WickedCartoonSSS,
    SdfFaceShadow,
    KajiyaHairSpecular,
    FresnelRim,
    HalftoneScreentone,
    // Master Outputs
    AnimeToonMaster,
    PBRMaster,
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
    Vec4 param0{1.0f, 0.78f, 0.72f, 1.0f}; // color / thresholds / shift
    Vec4 param1{0.85f, 0.52f, 0.50f, 0.50f}; // shadow tint / sss / power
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
    Vec2 uv{0.5f, 0.5f};
    Vec3 normal{0.0f, 0.0f, 1.0f};
    Vec3 tangent{1.0f, 0.0f, 0.0f};
    Vec3 viewDir{0.0f, 0.0f, 1.0f};
    Vec3 lightDir = normalize(Vec3{-0.42f, 0.72f, 0.55f});
    float time = 0.0f;
};

class ShaderGraph {
public:
    std::string name = "SakuraToonSkinSDF";

    std::uint32_t addNode(ShaderNodeType type, float x, float y, const std::string& customTitle = {});
    bool connect(std::uint32_t fromNode, std::uint32_t fromPinIdx, std::uint32_t toNode, std::uint32_t toPinIdx);
    bool disconnectTo(std::uint32_t toNode, std::uint32_t toPinIdx);
    void clear() noexcept {
        nodes_.clear();
        links_.clear();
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
    std::vector<std::uint8_t> renderPreviewSphereRGBA(std::uint32_t size = 128u, float timeSec = 0.6f) const;

    static ShaderGraph makeAnimeSkinSdfPreset();
    static ShaderGraph makeCelestialHairAngelRingPreset();
    static ShaderGraph makeSpiritBladeAuraPreset();

    const std::vector<ShaderNode>& nodes() const noexcept { return nodes_; }
    std::vector<ShaderNode>& nodesMut() noexcept { return nodes_; }
    const std::vector<ShaderLink>& links() const noexcept { return links_; }

private:
    const ShaderNode* findNode(std::uint32_t id) const noexcept;

    std::vector<ShaderNode> nodes_;
    std::vector<ShaderLink> links_;
    std::uint32_t nextId_ = 1u;
};

} // namespace sakura
