#pragma once

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <volk.h>

#include "sakura/core/Math.hpp"
#include "sakura/engine/WorldTerrainStreaming.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace sakura::vk13 {

struct Vulkan13QueueSelection {
    std::uint32_t graphicsFamily{0xFFFFFFFFu};
    std::uint32_t asyncComputeFamily{0xFFFFFFFFu};
    std::uint32_t transferFamily{0xFFFFFFFFu};
    bool hasDedicatedAsyncCompute{false};
    bool hasDedicatedTransfer{false};
};

struct Vulkan13HardwareCaps {
    bool vulkanLoaderPresent{false};
    bool vulkan13Supported{false};
    std::string deviceName{"Headless Reference / Vulkan 1.3 RHI Ready"};
    std::uint32_t apiVersion{VK_API_VERSION_1_3};
    std::uint32_t vendorID{0x10DEu};
    std::uint32_t deviceID{0x2684u};
    std::array<std::uint8_t, VK_UUID_SIZE> pipelineCacheUUID{};

    // Vulkan 1.2 / 1.3 + Hardware Feature Flags
    bool descriptorIndexing{false};
    bool drawIndirectCount{false};
    bool bufferDeviceAddress{false};
    bool timelineSemaphore{false};
    bool dynamicRendering{false};
    bool synchronization2{false};
    bool hardwareRayTracingAS{false};   // VK_KHR_acceleration_structure
    bool hardwareRayQuery{false};       // VK_KHR_ray_query
    bool meshShadersEXT{false};         // VK_EXT_mesh_shader
    bool fragmentShadingRateKHR{false}; // VK_KHR_fragment_shading_rate
    Vulkan13QueueSelection queues{};
};

// ============================================================================
// 1. Vulkan 1.3 Descriptor Indexing, Timeline Semaphore, BLAS/TLAS & HDR10 Builders
// ============================================================================
struct BindlessDescriptorLayoutPlan {
    static constexpr std::uint32_t kMaxBindlessTextures = 4096u;
    static constexpr std::uint32_t kMaxBindlessBuffers  = 2048u;
    static constexpr std::uint32_t kMaxStorageImages    = 64u;

    std::array<VkDescriptorSetLayoutBinding, 3> bindings{};
    std::array<VkDescriptorBindingFlags, 3> bindingFlags{};
    VkDescriptorSetLayoutBindingFlagsCreateInfo flagsInfo{};
    VkDescriptorSetLayoutCreateInfo layoutInfo{};

    void configure() noexcept;
};

struct HardwareBLASBuildPlan {
    VkAccelerationStructureGeometryTrianglesDataKHR trianglesData{};
    VkAccelerationStructureGeometryKHR geometry{};
    VkAccelerationStructureBuildGeometryInfoKHR buildInfo{};
    VkAccelerationStructureBuildRangeInfoKHR rangeInfo{};

    void configureTriangles(VkDeviceAddress vertexAddress, std::uint32_t vertexStride,
                            std::uint32_t maxVertex, VkDeviceAddress indexAddress,
                            std::uint32_t triangleCount, bool allowDynamicRefit) noexcept;
};

class Vulkan13RHI {
public:
    Vulkan13RHI() = default;
    ~Vulkan13RHI();

    Vulkan13RHI(const Vulkan13RHI&) = delete;
    Vulkan13RHI& operator=(const Vulkan13RHI&) = delete;

    // Probes system Vulkan 1.3 ICD via volk (safe in headless CI containers without GPU drivers)
    bool probeSystemCapabilities();

    const Vulkan13HardwareCaps& capabilities() const noexcept { return caps_; }

    static Vulkan13QueueSelection selectOptimalQueues(
        const std::vector<VkQueueFamilyProperties>& props) noexcept;

    static VkTransformMatrixKHR packTransformMatrixKHR(const Mat4& worldColMajor) noexcept;

    static VkSurfaceFormatKHR selectSwapchainFormat(
        const std::vector<VkSurfaceFormatKHR>& available,
        bool preferHDR10_ST2084,
        bool* outIsHDR10 = nullptr) noexcept;

private:
    Vulkan13HardwareCaps caps_{};
    VkInstance instance_{VK_NULL_HANDLE};
};

// ============================================================================
// 2. PSO Caching, SPIR-V Validation & Multi-Threaded Pre-Warming (VkPipelineCache)
// ============================================================================
struct PsoPermutationDesc {
    std::string name;
    std::string vertexOrComputeShader;
    std::string fragmentShader;
    std::uint32_t specializationMask{0};
    VkFormat colorFormat{VK_FORMAT_R16G16B16A16_SFLOAT};
    VkFormat depthFormat{VK_FORMAT_D32_SFLOAT_S8_UINT};
    std::uint32_t msaaSamples{1};
    bool isCompute{false};
    bool isMeshShader{false};
};

struct CachedPsoRecord {
    std::uint64_t pipelineHash{0};
    std::string debugName;
    std::uint32_t specializationMask{0};
    bool compiledAndReady{false};
    std::vector<std::uint32_t> spirvCodeStub;
};

class PipelineStateCache {
public:
    static constexpr std::array<char, 8> kMagic{{'S', 'K', 'P', 'S', 'O', '1', '3', '\0'}};
    static constexpr std::uint32_t kFormatVersion = 1u;

    void setHardwareIdentity(std::uint32_t vendorID, std::uint32_t deviceID,
                             const std::array<std::uint8_t, VK_UUID_SIZE>& uuid) noexcept;

    static std::uint64_t computePermutationHash(const PsoPermutationDesc& desc) noexcept;
    static bool validateSpirvBinary(const std::uint32_t* words, std::size_t wordCount) noexcept;

    // Compiles / pre-warms a batch of graphics, compute & mesh-shader permutations in parallel via JobSystem
    std::uint32_t prewarmPermutations(const std::vector<PsoPermutationDesc>& permutations,
                                      JobSystem& jobSystem);

    bool hasPermutation(std::uint64_t hash) const noexcept;
    std::size_t cachedPermutationCount() const noexcept;

    void setDriverPipelineCacheBlob(const std::vector<std::uint8_t>& driverBlob);
    const std::vector<std::uint8_t>& driverPipelineCacheBlob() const noexcept { return driverBlob_; }

    bool saveToFile(const std::string& filePath) const;
    bool loadFromFile(const std::string& filePath);

    static std::vector<PsoPermutationDesc> defaultSakuraEnginePermutations();

private:
    std::uint32_t vendorID_{0x10DEu};
    std::uint32_t deviceID_{0x2684u};
    std::array<std::uint8_t, VK_UUID_SIZE> uuid_{{
        0x53, 0x41, 0x4B, 0x55, 0x52, 0x41, 0x5F, 0x56,
        0x4B, 0x31, 0x33, 0x5F, 0x50, 0x53, 0x4F, 0x31}};
    mutable std::mutex mutex_;
    std::unordered_map<std::uint64_t, CachedPsoRecord> records_;
    std::vector<std::uint8_t> driverBlob_;
};

// ============================================================================
// 3. Async Compute Queue + Timeline Semaphore Frame-Graph Scheduler
// ============================================================================
struct AsyncComputePassStats {
    std::string passName;
    std::uint64_t signalTimelineValue{0};
    std::uint64_t waitTimelineValue{0};
    double durationMilliseconds{0.0};
};

class AsyncComputeScheduler {
public:
    struct PassWork {
        std::string name;
        std::uint64_t waitTimelineValue{0};
        std::function<void()> execute;
    };

    void resetFrame() noexcept;

    // Schedules an async compute workload and returns its monotonic VkSemaphore timeline signal value
    std::uint64_t enqueueComputePass(const std::string& name, std::uint64_t waitValue,
                                     std::function<void()> work);

    // Executes queued async compute passes across JobSystem worker threads concurrently with graphics CSM
    void executeQueuedPasses(JobSystem& jobSystem, const std::function<void()>& concurrentGraphicsPass = {});

    std::uint64_t currentTimelineValue() const noexcept { return timelineCounter_; }
    const std::vector<AsyncComputePassStats>& lastFrameStats() const noexcept { return stats_; }

    static VkTimelineSemaphoreSubmitInfo makeTimelineSubmitInfo(
        const std::uint64_t* waitValues, std::uint32_t waitCount,
        const std::uint64_t* signalValues, std::uint32_t signalCount) noexcept;

private:
    std::uint64_t timelineCounter_{0};
    std::vector<PassWork> pending_;
    std::vector<AsyncComputePassStats> stats_;
};

// ============================================================================
// 4. Hardware Vulkan 2D RmlUi Subpass Pipeline Plan (shaders/rmlui_2d.{vert,frag})
// ============================================================================
struct RmlUiVulkanPushConstants {
    float invViewportSize[2]{1.0f / 1920.0f, 1.0f / 1080.0f};
    float translatePx[2]{0.0f, 0.0f};
    std::uint32_t hasTexture{1u};
    float dpScale{1.0f};
};

struct RmlUiVulkan2DPassPlan {
    VkVertexInputBindingDescription bindingDesc{};
    std::array<VkVertexInputAttributeDescription, 3> attributeDescs{};
    VkPipelineColorBlendAttachmentState premultipliedBlend{};
    VkPushConstantRange pushConstantRange{};

    void configure(std::uint32_t vertexStrideBytes = 20u) noexcept;
    static VkRect2D clampScissorToFramebuffer(
        std::int32_t sx, std::int32_t sy, std::uint32_t sw, std::uint32_t sh,
        std::uint32_t fbWidth, std::uint32_t fbHeight) noexcept;
};

} // namespace sakura::vk13
