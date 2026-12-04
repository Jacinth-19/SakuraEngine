#pragma once

#include "sakura/core/Math.hpp"
#include "sakura/core/Scene.hpp"
#include "sakura/engine/BindlessRayTracing.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace sakura {

// ============================================================================
// 1. VK_EXT_mesh_shader — 64-Vertex / 124-Triangle Meshlet Builder & Cone Culler
// ============================================================================
struct Meshlet {
    std::uint32_t vertexOffset{0};
    std::uint32_t vertexCount{0};
    std::uint32_t triangleOffset{0}; // Offset in triplets (each triangle = 3 uint8 local indices)
    std::uint32_t triangleCount{0};

    Vec3 boundingSphereCenter{0.0f, 0.0f, 0.0f};
    float boundingSphereRadius{0.0f};

    // Normal cone for task-shader 1-instruction backface cluster culling:
    // Meshlet is 100% backfacing when dot(normalize(coneApex - camPos), coneAxis) >= coneCutoff
    Vec3 coneApex{0.0f, 0.0f, 0.0f};
    Vec3 coneAxis{0.0f, 1.0f, 0.0f};
    float coneCutoff{1.0f};
};

struct MeshletGeometry {
    static constexpr std::uint32_t kMaxVertices  = 64u;
    static constexpr std::uint32_t kMaxTriangles = 124u;

    std::vector<Meshlet> meshlets;
    std::vector<std::uint32_t> meshletVertices;  // Global vertex indices
    std::vector<std::uint8_t> meshletTriangles;  // Local [0..63] triangle indices (3 per tri)
};

struct MeshletCullStats {
    std::uint32_t totalMeshlets{0};
    std::uint32_t frustumCulled{0};
    std::uint32_t backfaceConeCulled{0};
    std::uint32_t hizCulled{0};
    std::uint32_t survivingMeshlets{0};
};

class MeshletClusterizer {
public:
    static MeshletGeometry buildMeshlets(const MeshData& mesh);

    static std::vector<std::uint32_t> cullMeshletsTaskShader(
        const MeshletGeometry& geom,
        const Mat4& worldMatrix,
        const Mat4& viewProj,
        Vec3 cameraPos,
        const GpuDrivenCuller* hizPyramid = nullptr,
        MeshletCullStats* outStats = nullptr);

    // Produces a mesh where each 64v/124t meshlet has a distinct pastel debug color in Vertex::color
    static MeshData buildMeshletDebugMesh(const MeshData& sourceMesh, const MeshletGeometry& geom);
};

// ============================================================================
// 2. 4-Cascade Shadow Maps (Practical Split CSM + World-Texel Snapping + PCF)
// ============================================================================
class CascadedShadowMap {
public:
    static constexpr int kCascadeCount = 4;

    explicit CascadedShadowMap(std::uint32_t resolutionPerCascade = 640u);

    void updateCascades(const Mat4& cameraView,
                        float verticalFovRad, float aspect,
                        float zNear, float zFar,
                        Vec3 dirToSun,
                        float splitLambda = 0.72f);

    void clearDepth();
    void rasterizeMesh(const MeshData& mesh, const Mat4& worldMatrix);

    // Evaluates 5-tap Vogel-disk PCF shadow visibility with smooth inter-cascade blending
    float sampleShadowVisibility(Vec3 worldPos, Vec3 worldNormal,
                                 float cameraLinearDepth,
                                 int* outPrimaryCascade = nullptr) const noexcept;

    std::uint32_t resolution() const noexcept { return res_; }
    const std::array<float, kCascadeCount>& splitFarDistances() const noexcept { return splitFar_; }
    const std::array<Mat4, kCascadeCount>& cascadeViewProjMatrices() const noexcept { return lightViewProj_; }
    const std::array<float, kCascadeCount>& cascadeWorldTexelSizes() const noexcept { return worldTexelSize_; }

    static Vec3 cascadeDebugTint(int cascadeIdx) noexcept;

private:
    void rasterizeTriangleInCascade(int c, const Vec4& p0, const Vec4& p1, const Vec4& p2) noexcept;
    float sampleSingleCascadePCF(int c, Vec3 worldPos, Vec3 worldNormal) const noexcept;

    std::uint32_t res_{640u};
    Vec3 dirToSun_{0.4f, 0.8f, 0.4f};
    std::array<float, kCascadeCount> splitNear_{};
    std::array<float, kCascadeCount> splitFar_{};
    std::array<float, kCascadeCount> worldTexelSize_{};
    std::array<Mat4, kCascadeCount> lightViewProj_{};
    std::array<std::vector<float>, kCascadeCount> depthMaps_{};
};

// ============================================================================
// 3. DDGI — Dynamic Diffuse Global Illumination (Octahedral Irradiance + Chebyshev Visibility)
// ============================================================================
struct DDGIVolumeDesc {
    int countX{8};
    int countY{4};
    int countZ{8};
    Vec3 origin{-5.6f, 0.25f, -5.6f};
    Vec3 spacing{1.6f, 1.05f, 1.6f};
    float hysteresis{0.86f};
    int raysPerProbe{40};
};

class DDGIVolume {
public:
    static constexpr int kIrradianceInterior = 8;
    static constexpr int kIrradianceSide     = kIrradianceInterior + 2; // 10x10 with 1px octahedral border
    static constexpr int kDistanceInterior   = 16;
    static constexpr int kDistanceSide       = kDistanceInterior + 2;   // 18x18 with 1px octahedral border

    explicit DDGIVolume(const DDGIVolumeDesc& desc = {});

    void configure(const DDGIVolumeDesc& desc);

    // Traces spherical-Fibonacci rays per probe against SceneBVH and updates octahedral irradiance + Chebyshev moments
    void updateProbes(const SceneBVH& bvh,
                      Vec3 dirToSun, Vec3 sunRadiance,
                      Vec3 skyZenith, Vec3 skyGround,
                      std::uint32_t frameIndex,
                      JobSystem* jobSystem = nullptr);

    // Leak-free trilinear + Chebyshev-visibility-weighted indirect diffuse irradiance lookup
    Vec3 sampleIndirectIrradiance(Vec3 worldPos, Vec3 worldNormal, Vec3 cameraPos) const noexcept;

    int probeCount() const noexcept { return desc_.countX * desc_.countY * desc_.countZ; }
    Vec3 probeWorldPosition(int px, int py, int pz) const noexcept;
    const DDGIVolumeDesc& descriptor() const noexcept { return desc_; }

    static Vec2 octEncode(Vec3 unitDir) noexcept;
    static Vec3 octDecode(Vec2 octMinus1To1) noexcept;

private:
    struct ProbeData {
        std::array<Vec3, kIrradianceSide * kIrradianceSide> irradiance{};
        std::array<Vec2, kDistanceSide * kDistanceSide> depthMoments{}; // (E[d], E[d^2])
        bool initialized{false};
    };

    static void copyOctahedralBorderIrradiance(ProbeData& p) noexcept;
    static void copyOctahedralBorderDistance(ProbeData& p) noexcept;
    Vec3 sampleProbeIrradianceBilinear(int probeIdx, Vec3 dir) const noexcept;
    Vec2 sampleProbeMomentsBilinear(int probeIdx, Vec3 dir) const noexcept;

    DDGIVolumeDesc desc_{};
    float maxProbeRayDist_{16.0f};
    std::vector<ProbeData> probes_;
};

// ============================================================================
// 4. Progressive Multi-Bounce Monte Carlo Path Tracer + A-Trous SVGF Denoiser
// ============================================================================
struct PathTracerSettings {
    std::uint32_t width{1280};
    std::uint32_t height{720};
    int samplesPerPixel{6};
    int maxBounces{3};
    int svfgAtrousIterations{3};
    float sunAngularRadius{0.040f};
    float fireflyClamp{9.0f};
    bool enableGlossyFloorMirror{true};
    bool stylizedAnimeOutline{true};
    bool outputHDR10PQ{false};
};

class AnimePathTracer {
public:
    void resizeAndReset(std::uint32_t width, std::uint32_t height);

    // Accumulates `settings.samplesPerPixel` progressive Monte Carlo samples per pixel
    void traceProgressiveSamples(const SceneBVH& bvh,
                                 Vec3 cameraPos, Vec3 cameraTarget, float verticalFovDeg,
                                 Vec3 dirToSun, Vec3 sunRadiance,
                                 Vec3 skyZenith, Vec3 skyHorizon, Vec3 skyGround,
                                 const std::vector<DynamicPointLight>& emissiveLanterns,
                                 const PathTracerSettings& settings,
                                 JobSystem* jobSystem = nullptr);

    // Runs 3-pass Edge-Stopping A-Trous Wavelet SVGF denoiser + albedo remodulation + AgX/HDR10 tone-mapping
    std::vector<std::uint8_t> resolveDenoisedRGBA8(const PathTracerSettings& settings) const;

    std::uint32_t accumulatedSamples() const noexcept { return totalAccumulatedSpp_; }
    std::uint32_t width() const noexcept { return width_; }
    std::uint32_t height() const noexcept { return height_; }

private:
    std::uint32_t width_{0};
    std::uint32_t height_{0};
    std::uint32_t totalAccumulatedSpp_{0};

    std::vector<Vec3> accumRadiance_;
    std::vector<Vec3> gAlbedo_;
    std::vector<Vec3> gEmission_;
    std::vector<Vec3> gNormal_;
    std::vector<float> gDepth_;
    std::vector<std::uint32_t> gInstanceId_;
};

// ============================================================================
// 5. Variable-Rate Shading (VK_KHR_fragment_shading_rate 16x16 Adaptive Classifier)
// ============================================================================
enum class ShadingRate : std::uint8_t {
    Rate1x1 = 0, // Full shading rate (Anime face/eyes/outlines/HUD)
    Rate1x2 = 1, // Horizontal edge detail
    Rate2x1 = 2, // Vertical edge detail
    Rate2x2 = 3, // Medium detail terrain/props
    Rate4x4 = 4  // Coarse flat sky/distant hills (1/16th fragment invocations!)
};

struct VrsTelemetry {
    std::uint32_t tileGridW{0};
    std::uint32_t tileGridH{0};
    std::uint32_t tiles1x1{0};
    std::uint32_t tiles1x2_2x1{0};
    std::uint32_t tiles2x2{0};
    std::uint32_t tiles4x4{0};
    float savedFragmentPercent{0.0f};
};

class VariableRateShadingImage {
public:
    static constexpr std::uint32_t kTileSize = 16u;

    void classifyFrame(const std::uint8_t* rgba8Pixels,
                       const float* linearDepth,
                       const std::uint8_t* heroStencilMask,
                       std::uint32_t width, std::uint32_t height);

    ShadingRate tileRate(std::uint32_t tileX, std::uint32_t tileY) const noexcept;
    const VrsTelemetry& telemetry() const noexcept { return stats_; }

    void compositeHeatmapOverlay(std::uint8_t* rgba8Pixels,
                                 std::uint32_t width, std::uint32_t height,
                                 float opacity = 0.34f) const noexcept;

private:
    std::vector<ShadingRate> tileRates_;
    VrsTelemetry stats_{};
};

// ============================================================================
// 6. Streaming Sparse Virtual Textures (16K x 16K Page Table + Feedback + LRU Cache)
// ============================================================================
struct VirtualTexturePageId {
    std::uint16_t pageX{0};
    std::uint16_t pageY{0};
    std::uint8_t mip{0};

    bool operator==(const VirtualTexturePageId& o) const noexcept {
        return pageX == o.pageX && pageY == o.pageY && mip == o.mip;
    }
};

struct VirtualTextureTelemetry {
    std::uint32_t residentPages{0};
    std::uint32_t physicalCapacityPages{0};
    std::uint32_t streamedPagesTotal{0};
    std::uint32_t evictedPagesTotal{0};
    std::uint32_t pendingFeedbackRequests{0};
};

class VirtualTextureSystem {
public:
    static constexpr std::uint32_t kVirtualSizeTexels = 16384u;
    static constexpr std::uint32_t kPageSizeTexels    = 128u;
    static constexpr std::uint32_t kMipCount          = 8u; // Mip 0: 128x128 pages .. Mip 7: 1x1 page

    explicit VirtualTextureSystem(std::uint32_t maxPhysicalPages = 128u);

    // Records GPU UV + screen-space derivative mip demand into the virtual feedback buffer
    void recordFeedback(float u, float v, float footprintTexels);

    // Streams highest-priority requested pages via JobSystem and updates page-table indirection + LRU
    std::uint32_t updateStreaming(std::uint32_t maxUploadsThisFrame, JobSystem& jobSystem);

    // Samples virtual texture using page-table indirection, falling back to coarsest resident mip seamlessly
    Vec3 sampleVirtualTexture(float u, float v, std::uint8_t desiredMip,
                              std::uint8_t* outSampledMip = nullptr) noexcept;

    VirtualTextureTelemetry telemetry() const noexcept;

private:
    struct PhysicalSlot {
        bool occupied{false};
        VirtualTexturePageId page{};
        std::uint64_t lastUsedTick{0};
        std::vector<std::uint8_t> rgbaPixels; // 128x128 RGBA8
    };

    static std::uint32_t packKey(VirtualTexturePageId id) noexcept {
        return (static_cast<std::uint32_t>(id.mip) << 28u) |
               (static_cast<std::uint32_t>(id.pageY & 0x3FFFu) << 14u) |
               static_cast<std::uint32_t>(id.pageX & 0x3FFFu);
    }
    static void synthesizeProceduralShrineTile(VirtualTexturePageId id, std::vector<std::uint8_t>& outRgba);
    void installPageInSlot(std::uint32_t slotIdx, VirtualTexturePageId id, std::vector<std::uint8_t>&& pixels);

    std::uint32_t capacity_{128u};
    std::uint64_t tickCounter_{1};
    std::vector<PhysicalSlot> physicalAtlas_;
    std::unordered_map<std::uint32_t, std::uint32_t> pageTable_; // packedKey -> physicalSlot
    std::vector<std::uint32_t> pendingFeedbackKeys_;
    std::uint32_t streamedTotal_{0};
    std::uint32_t evictedTotal_{0};
};

// ============================================================================
// 7. HDR10 Output Pipeline (Rec.709 -> ITU-R BT.2020 + SMPTE ST.2084 PQ + R10G10B10A2)
// ============================================================================
class HDR10OutputEncoder {
public:
    static Vec3 rec709ToRec2020(Vec3 linearRec709) noexcept;
    static Vec3 encodeST2084PQ(Vec3 nitsRec2020) noexcept;
    static Vec3 decodeST2084PQ(Vec3 pqSignal01) noexcept;

    // Converts scene-linear Rec.709 HDR color into packed 10-bit A2B10G10R10_UNORM_PACK32 HDR10 word
    static std::uint32_t packHDR10_A2B10G10R10(Vec3 linearSceneRec709,
                                               float paperWhiteNits = 203.0f,
                                               float peakLuminanceNits = 1000.0f) noexcept;

    // False-color nit luminance scope for SDR inspection of HDR10 dynamic range (0..1000 nits)
    static Vec3 falseColorNitHeatmap(float luminanceNits) noexcept;
};

} // namespace sakura
