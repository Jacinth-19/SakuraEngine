#pragma once

#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sakura {

struct AABB {
    Vec3 min{1.0e30f, 1.0e30f, 1.0e30f};
    Vec3 max{-1.0e30f, -1.0e30f, -1.0e30f};

    void expand(Vec3 p) noexcept {
        min.x = std::min(min.x, p.x); min.y = std::min(min.y, p.y); min.z = std::min(min.z, p.z);
        max.x = std::max(max.x, p.x); max.y = std::max(max.y, p.y); max.z = std::max(max.z, p.z);
    }
    void expand(const AABB& b) noexcept {
        min.x = std::min(min.x, b.min.x); min.y = std::min(min.y, b.min.y); min.z = std::min(min.z, b.min.z);
        max.x = std::max(max.x, b.max.x); max.y = std::max(max.y, b.max.y); max.z = std::max(max.z, b.max.z);
    }
    Vec3 center() const noexcept { return (min + max) * 0.5f; }
    Vec3 extent() const noexcept { return (max - min) * 0.5f; }
    float surfaceArea() const noexcept {
        const Vec3 d{ std::max(0.0f, max.x - min.x), std::max(0.0f, max.y - min.y), std::max(0.0f, max.z - min.z) };
        return 2.0f * (d.x * d.y + d.y * d.z + d.z * d.x);
    }
};

struct Ray {
    Vec3 origin{0.0f, 0.0f, 0.0f};
    Vec3 direction{0.0f, 0.0f, -1.0f};
    float tMin{1.0e-4f};
    float tMax{1.0e30f};
};

struct RayHit {
    bool hit{false};
    float t{1.0e30f};
    Vec3 position{};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    Vec3 baseColor{0.8f, 0.8f, 0.8f};
    Vec3 emission{0.0f, 0.0f, 0.0f};
    float roughness{0.65f};
    float metallic{0.0f};
    std::uint32_t entityOrInstanceId{0xFFFFFFFFu};
    std::uint32_t triangleIndex{0};
};

// ============================================================================
// 1. Bindless Descriptor Table + Multi-Draw Indirect (MDI) Command Builder
//    Mirrors VK_EXT_descriptor_indexing / Wicked Engine Bindless RHI layout
// ============================================================================
struct BindlessHandle {
    std::uint32_t slot{0xFFFFFFFFu};
    std::uint32_t generation{0};
    bool valid() const noexcept { return slot != 0xFFFFFFFFu; }
};

struct DrawIndexedIndirectCommand {
    std::uint32_t indexCount{0};
    std::uint32_t instanceCount{1};
    std::uint32_t firstIndex{0};
    std::int32_t  vertexOffset{0};
    std::uint32_t firstInstance{0};
};

class BindlessResourceTable {
public:
    static constexpr std::uint32_t kMaxTextures = 4096u;
    static constexpr std::uint32_t kMaxBuffers  = 2048u;

    BindlessResourceTable();

    BindlessHandle registerTexture(const std::string& debugName, std::uint32_t width, std::uint32_t height);
    void releaseTexture(BindlessHandle handle);
    bool isTextureValid(BindlessHandle handle) const noexcept;

    BindlessHandle registerBuffer(const std::string& debugName, std::size_t byteSize);
    bool isBufferValid(BindlessHandle handle) const noexcept;

    std::uint32_t activeTextureCount() const noexcept { return activeTextures_; }
    std::uint32_t activeBufferCount() const noexcept { return activeBuffers_; }

private:
    struct SlotEntry {
        std::uint32_t generation{1};
        bool occupied{false};
        std::string name;
        std::size_t metaSize{0};
    };
    std::vector<SlotEntry> textureSlots_;
    std::vector<SlotEntry> bufferSlots_;
    std::vector<std::uint32_t> freeTextureSlots_;
    std::vector<std::uint32_t> freeBufferSlots_;
    std::uint32_t activeTextures_{0};
    std::uint32_t activeBuffers_{0};
};

// ============================================================================
// 2. GPU-Style Frustum + Hierarchical-Z (Hi-Z) Depth Pyramid Occlusion Culler
// ============================================================================
struct CullableInstance {
    AABB worldBounds{};
    std::uint32_t indexCount{0};
    std::uint32_t firstIndex{0};
    std::int32_t vertexOffset{0};
    std::uint32_t userInstanceId{0};
};

struct GpuCullTelemetry {
    std::uint32_t totalSubmitted{0};
    std::uint32_t frustumPassed{0};
    std::uint32_t hizOccluded{0};
    std::uint32_t visibleDrawCount{0};
    std::uint32_t hizMipLevels{0};
};

class GpuDrivenCuller {
public:
    void buildHiZPyramid(const float* depthBuffer, std::uint32_t width, std::uint32_t height);

    std::vector<DrawIndexedIndirectCommand> cullAndBuildMDI(
        const std::vector<CullableInstance>& instances,
        const Mat4& viewProj,
        GpuCullTelemetry* outStats = nullptr) const;

    std::uint32_t mipCount() const noexcept { return static_cast<std::uint32_t>(mips_.size()); }
    float sampleMaxDepth(std::uint32_t mip, int x, int y) const noexcept;

private:
    struct HiZMip {
        std::uint32_t width{0};
        std::uint32_t height{0};
        std::vector<float> maxDepth;
    };
    std::vector<HiZMip> mips_;
};

// ============================================================================
// 3. Clustered Forward+ 3D Froxel Light Grid (16 x 9 x 24, up to 4,096+ Lights)
//    Compact std430-compatible (offset, count) headers + flat uint32 index pool
// ============================================================================
struct DynamicPointLight {
    Vec3 position{0.0f, 1.5f, 0.0f};
    float radius{3.5f};
    Vec3 color{1.0f, 0.6f, 0.8f};
    float intensity{1.2f};
    // Optional spot-light cone (cosOuter <= -0.999f means omnidirectional point light)
    Vec3 spotDirection{0.0f, -1.0f, 0.0f};
    float spotCosOuter{-1.0f};
    float spotCosInner{-0.85f};
};

struct alignas(8) ClusterFroxelHeader {
    std::uint32_t offset{0};
    std::uint32_t count{0};
};

class ClusteredLightGrid {
public:
    static constexpr std::uint32_t kGridX = 16u;
    static constexpr std::uint32_t kGridY = 9u;
    static constexpr std::uint32_t kGridZ = 24u;
    static constexpr std::uint32_t kTotalClusters = kGridX * kGridY * kGridZ;
    static constexpr std::uint32_t kMaxDynamicLights = 4096u;
    static constexpr std::uint32_t kMaxLightsPerCluster = 128u;

    void assignLights(const std::vector<DynamicPointLight>& lights,
                      const Mat4& view, float verticalFovRad, float aspect,
                      float zNear, float zFar);

    Vec3 evaluateClusterLights(Vec3 worldPos, Vec3 worldNormal, const Mat4& view,
                               std::uint32_t screenX, std::uint32_t screenY,
                               std::uint32_t viewportW, std::uint32_t viewportH,
                               float zNear, float zFar) const noexcept;

    std::uint32_t nonEmptyClusterCount() const noexcept { return nonEmptyClusters_; }
    std::uint32_t activeLightCount() const noexcept { return static_cast<std::uint32_t>(lights_.size()); }
    std::size_t totalLightIndexReferences() const noexcept { return compactLightIndices_.size(); }
    const std::array<ClusterFroxelHeader, kTotalClusters>& froxelHeaders() const noexcept { return headers_; }
    const std::vector<std::uint32_t>& compactLightIndices() const noexcept { return compactLightIndices_; }

    static std::vector<DynamicPointLight> generateShrineLanternSwarm(std::uint32_t lightCount, float elapsedSeconds);

private:
    std::vector<DynamicPointLight> lights_;
    std::array<ClusterFroxelHeader, kTotalClusters> headers_{};
    std::vector<std::uint32_t> compactLightIndices_;
    std::uint32_t nonEmptyClusters_{0};
};

// ============================================================================
// 4. Surface-Area-Heuristic (SAH) Scene BVH + Hybrid Ray-Tracing
//    (Ray-Traced Soft Sun Shadows, RTAO, Glossy Reflections, DDGI & Path Tracer)
// ============================================================================
struct BVHTriangle {
    Vec3 v0{}, v1{}, v2{};
    Vec3 n0{0.0f, 1.0f, 0.0f}, n1{0.0f, 1.0f, 0.0f}, n2{0.0f, 1.0f, 0.0f};
    Vec2 uv0{}, uv1{}, uv2{};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    Vec3 albedo{0.8f, 0.8f, 0.8f};
    Vec3 emission{0.0f, 0.0f, 0.0f};
    float roughness{0.65f};
    float metallic{0.0f};
    float alphaCutoff{0.0f};
    const ImageData* baseTexture{nullptr};
    std::uint32_t instanceId{0xFFFFFFFFu};
};

struct BVHNode {
    AABB bounds{};
    std::uint32_t leftFirst{0};  // left child index if triCount == 0, else first primitive index
    std::uint32_t triCount{0};   // > 0 means leaf node
};

class SceneBVH {
public:
    void clear();
    void appendMesh(const MeshData& mesh, const Mat4& worldMatrix, Vec3 albedoTint, std::uint32_t instanceId,
                    Vec3 emission = {0.0f, 0.0f, 0.0f}, float roughness = 0.65f, float metallic = 0.0f,
                    const ImageData* baseTexture = nullptr, bool useVertexColorAlbedo = false,
                    float alphaCutoff = 0.0f);
    void buildSAH();

    RayHit raycastClosest(const Ray& ray) const noexcept;
    bool raycastAny(const Ray& ray) const noexcept;

    // Hybrid Ray-Tracing Evaluators (used in post/lighting passes)
    float traceSoftSunShadow(Vec3 worldPos, Vec3 worldNormal, Vec3 sunDirUnit, float sunAngularRadius,
                             std::uint32_t sampleSeed, int rays = 2) const noexcept;
    float traceAmbientOcclusion(Vec3 worldPos, Vec3 worldNormal, float radiusMeters,
                                std::uint32_t sampleSeed, int rays = 2) const noexcept;
    bool traceGlossyReflection(Vec3 worldPos, Vec3 reflectDir, float maxDist, Vec3& outReflectedColor,
                               float& outHitDist) const noexcept;

    std::size_t nodeCount() const noexcept { return nodes_.size(); }
    std::size_t triangleCount() const noexcept { return tris_.size(); }
    bool empty() const noexcept { return nodes_.empty() || tris_.empty(); }
    const std::vector<BVHNode>& nodes() const noexcept { return nodes_; }
    const std::vector<BVHTriangle>& triangles() const noexcept { return tris_; }

    static Ray unprojectScreenRay(float mouseX, float mouseY, float viewportW, float viewportH,
                                  const Mat4& invViewProj) noexcept;

private:
    void subdivideNode(std::uint32_t nodeIdx, int depth);

    std::vector<BVHTriangle> tris_;
    std::vector<std::uint32_t> triIndices_;
    std::vector<BVHNode> nodes_;
};

} // namespace sakura
