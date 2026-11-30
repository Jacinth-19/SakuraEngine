#pragma once

#include "sakura/core/Math.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sakura {

struct PointLightGPU {
    Vec4 posRadius;
    Vec4 colorInt;
};

struct AreaLightGPU {
    Vec4 centerWidth;
    Vec4 normalHeight;
    Vec4 rightAxis;
    Vec4 colorInt;
};

// Keep this field order in sync with the superset SceneUBO in the GLSL files.
// Smaller shader-stage blocks intentionally consume only the prefix they need.
struct alignas(16) SceneUniform {
    Mat4 view;
    Mat4 proj;
    Mat4 viewProj;
    Mat4 lightViewProj;
    Vec4 cameraPos;
    Vec4 lightDir;
    Vec4 lightColor;
    Vec4 fillLightDir;
    Vec4 fillLightColor;
    Vec4 backLightDir;
    Vec4 backLightColor;
    Vec4 ambientColor;
    Vec4 fogColor;
    Vec4 skyTopColor;
    Vec4 skyHorizonColor;
    Vec4 skyGroundColor;
    Vec4 renderParams0;
    Vec4 renderParams1;
    Vec4 outlineOverride;
    Vec4 rimTintOverride;
    Vec4 viewportSize;
    UVec4 debugParams;
    Vec4 envParams;
    Vec4 selectionOutline;
    UVec4 lightCounts;
    PointLightGPU pointLights[6];
    AreaLightGPU areaLights[4];
};

struct alignas(16) MaterialUniform {
    Vec4 baseColorFactor;
    Vec4 shadeColorFactor;
    Vec4 rimColorFactor;
    Vec4 emissiveFactor;
    Vec4 outlineColorFactor;
    Vec4 params0;
    Vec4 params1;
    UVec4 flags;
};

struct alignas(16) DrawPushConstants {
    Mat4 model;
    std::uint32_t skinOffset{0};
    std::uint32_t hasSkin{0};
    std::uint32_t vertexCount{0};
    std::uint32_t morphDeltaOffset{0};
    std::uint32_t morphWeightOffset{0};
    std::uint32_t activeMorphCount{0};
    std::uint32_t pad0{0};      // outline-selection flag
    std::uint32_t toonParams{0}; // 1 = apply the 2D SDF face shadow (was an unused pad)
    Vec4 vfxParams;
    Vec4 vfxTint;
};

struct alignas(16) PostParams {
    Vec4 texelSize;
    Vec4 grade0;
    Vec4 grade1;
    UVec4 flags;
    Vec4 dofParams;
    Vec4 colorGrade2;
};

struct alignas(16) BillboardPushConstants {
    Vec4 posSize;
    Vec4 colorTint;
    Vec4 params;
};

struct Vertex {
    float position[3]{};
    float normal[3]{};
    float uv[2]{};
    float color[4]{1.0f, 1.0f, 1.0f, 1.0f};
    std::uint32_t joints[4]{};
    float weights[4]{1.0f, 0.0f, 0.0f, 0.0f};
};

struct ImageData {
    std::uint32_t width{0};
    std::uint32_t height{0};
    bool srgb{true};
    std::vector<std::uint8_t> pixels; // RGBA8
};

struct MeshData {
    std::string name;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    // Baked seam-free smooth normals (TEXCOORD_1/Tangent equivalent) + Vertex-Color Outline Masks (R=width, G=zBias, B=shadowBias)
    std::vector<Vec3> smoothNormals;
    std::vector<Vec3> outlineMasks;
};

struct Transform {
    Vec3 position{};
    Vec3 rotation{}; // radians, applied X then Y then Z
    Vec3 scale{1.0f, 1.0f, 1.0f};

    Mat4 matrix() const noexcept;
};

struct MaterialDefinition {
    std::string name;
    MaterialUniform uniform{};
};

struct DrawInstance {
    std::size_t mesh{0};
    std::size_t material{0};
    Transform transform{};
    bool followsCharacter{true};
    bool castsShadow{true};
    bool drawOutline{true};
    float animationAmount{0.0f};
};

struct DemoScene {
    std::vector<MeshData> meshes;
    std::vector<MaterialDefinition> materials;
    std::vector<DrawInstance> instances;
};

static_assert(sizeof(Vec4) == 16);
static_assert(sizeof(UVec4) == 16);
static_assert(sizeof(Mat4) == 64);
static_assert(sizeof(Vertex) == 80);
static_assert(sizeof(PointLightGPU) == 32);
static_assert(sizeof(AreaLightGPU) == 64);
static_assert(sizeof(SceneUniform) == 1040);
static_assert(offsetof(SceneUniform, debugParams) == 528);
static_assert(offsetof(SceneUniform, lightCounts) == 576);
static_assert(offsetof(SceneUniform, pointLights) == 592);
static_assert(offsetof(SceneUniform, areaLights) == 784);
static_assert(sizeof(MaterialUniform) == 128);
static_assert(offsetof(MaterialUniform, flags) == 112);
static_assert(sizeof(DrawPushConstants) == 128);
static_assert(offsetof(DrawPushConstants, vfxParams) == 96);
static_assert(sizeof(PostParams) == 96);
static_assert(offsetof(PostParams, flags) == 48);
static_assert(sizeof(BillboardPushConstants) == 48);

MeshData makeUvSphere(std::uint32_t rings = 24, std::uint32_t sectors = 32);
DemoScene makeDemoScene();

} // namespace sakura
