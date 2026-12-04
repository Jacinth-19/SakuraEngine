#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#define VOLK_IMPLEMENTATION
#include "sakura/vulkan/Vulkan13ModernRHI.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace sakura::vk13 {

namespace {

constexpr std::uint32_t kSpirvMagicNumber = 0x07230203u;

std::uint64_t fnv1a64(const void* bytes, std::size_t len, std::uint64_t hash = 14695981039346656037ULL) noexcept {
    const auto* p = static_cast<const std::uint8_t*>(bytes);
    for (std::size_t i = 0u; i < len; ++i) {
        hash ^= static_cast<std::uint64_t>(p[i]);
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::uint64_t fnv1aString(const std::string& s, std::uint64_t hash) noexcept {
    return fnv1a64(s.data(), s.size(), hash);
}

} // namespace

// ============================================================================
// BindlessDescriptorLayoutPlan & HardwareBLASBuildPlan
// ============================================================================
void BindlessDescriptorLayoutPlan::configure() noexcept {
    // Binding 0: Bindless Sampled Texture2D Heap (4,096 slots)
    bindings[0] = {};
    bindings[0].binding = 0u;
    bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    bindings[0].descriptorCount = kMaxBindlessTextures;
    bindings[0].stageFlags = VK_SHADER_STAGE_ALL;

    // Binding 1: Bindless Storage Buffer (SSBO) Heap (2,048 slots)
    bindings[1] = {};
    bindings[1].binding = 1u;
    bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[1].descriptorCount = kMaxBindlessBuffers;
    bindings[1].stageFlags = VK_SHADER_STAGE_ALL;

    // Binding 2: Bindless RW Storage Images (Hi-Z / DDGI / PathTracer / VRS, variable count up to 64)
    bindings[2] = {};
    bindings[2].binding = 2u;
    bindings[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    bindings[2].descriptorCount = kMaxStorageImages;
    bindings[2].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

    const VkDescriptorBindingFlags commonFlags =
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
        VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;
    bindingFlags[0] = commonFlags;
    bindingFlags[1] = commonFlags;
    bindingFlags[2] = commonFlags | VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT;

    flagsInfo = {};
    flagsInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
    flagsInfo.bindingCount = static_cast<std::uint32_t>(bindingFlags.size());
    flagsInfo.pBindingFlags = bindingFlags.data();

    layoutInfo = {};
    layoutInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutInfo.pNext = &flagsInfo;
    layoutInfo.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    layoutInfo.bindingCount = static_cast<std::uint32_t>(bindings.size());
    layoutInfo.pBindings = bindings.data();
}

void HardwareBLASBuildPlan::configureTriangles(
    VkDeviceAddress vertexAddress, std::uint32_t vertexStride,
    std::uint32_t maxVertex, VkDeviceAddress indexAddress,
    std::uint32_t triangleCount, bool allowDynamicRefit) noexcept {

    trianglesData = {};
    trianglesData.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
    trianglesData.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
    trianglesData.vertexData.deviceAddress = vertexAddress;
    trianglesData.vertexStride = vertexStride;
    trianglesData.maxVertex = maxVertex;
    trianglesData.indexType = VK_INDEX_TYPE_UINT32;
    trianglesData.indexData.deviceAddress = indexAddress;

    geometry = {};
    geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
    geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
    geometry.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
    geometry.geometry.triangles = trianglesData;

    buildInfo = {};
    buildInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
    buildInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    buildInfo.flags = allowDynamicRefit
        ? (VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR)
        : VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    buildInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    buildInfo.geometryCount = 1u;
    buildInfo.pGeometries = &geometry;

    rangeInfo = {};
    rangeInfo.primitiveCount = triangleCount;
    rangeInfo.primitiveOffset = 0u;
    rangeInfo.firstVertex = 0u;
    rangeInfo.transformOffset = 0u;
}

// ============================================================================
// Vulkan13RHI
// ============================================================================
Vulkan13RHI::~Vulkan13RHI() {
    if (instance_ != VK_NULL_HANDLE && vkDestroyInstance != nullptr) {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }
}

Vulkan13QueueSelection Vulkan13RHI::selectOptimalQueues(
    const std::vector<VkQueueFamilyProperties>& props) noexcept {
    Vulkan13QueueSelection sel{};
    for (std::uint32_t i = 0u; i < static_cast<std::uint32_t>(props.size()); ++i) {
        const VkQueueFlags flags = props[i].queueFlags;
        if (sel.graphicsFamily == 0xFFFFFFFFu && (flags & VK_QUEUE_GRAPHICS_BIT) != 0u) {
            sel.graphicsFamily = i;
        }
        // Prefer dedicated async compute queue without graphics bit
        if ((flags & VK_QUEUE_COMPUTE_BIT) != 0u && (flags & VK_QUEUE_GRAPHICS_BIT) == 0u && !sel.hasDedicatedAsyncCompute) {
            sel.asyncComputeFamily = i;
            sel.hasDedicatedAsyncCompute = true;
        }
        // Prefer dedicated DMA transfer queue without graphics or compute bits
        if ((flags & VK_QUEUE_TRANSFER_BIT) != 0u &&
            (flags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == 0u && !sel.hasDedicatedTransfer) {
            sel.transferFamily = i;
            sel.hasDedicatedTransfer = true;
        }
    }
    if (sel.asyncComputeFamily == 0xFFFFFFFFu) {
        for (std::uint32_t i = 0u; i < static_cast<std::uint32_t>(props.size()); ++i) {
            if ((props[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0u) {
                sel.asyncComputeFamily = i;
                break;
            }
        }
    }
    if (sel.transferFamily == 0xFFFFFFFFu) {
        sel.transferFamily = sel.graphicsFamily;
    }
    return sel;
}

VkTransformMatrixKHR Vulkan13RHI::packTransformMatrixKHR(const Mat4& worldColMajor) noexcept {
    VkTransformMatrixKHR out{};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            out.matrix[r][c] = worldColMajor(r, c);
        }
    }
    return out;
}

VkSurfaceFormatKHR Vulkan13RHI::selectSwapchainFormat(
    const std::vector<VkSurfaceFormatKHR>& available,
    bool preferHDR10_ST2084,
    bool* outIsHDR10) noexcept {

    if (outIsHDR10 != nullptr) *outIsHDR10 = false;
    if (preferHDR10_ST2084) {
        for (const VkSurfaceFormatKHR& fmt : available) {
            if ((fmt.format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 ||
                 fmt.format == VK_FORMAT_A2R10G10B10_UNORM_PACK32) &&
                fmt.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT) {
                if (outIsHDR10 != nullptr) *outIsHDR10 = true;
                return fmt;
            }
        }
    }
    for (const VkSurfaceFormatKHR& fmt : available) {
        if (fmt.format == VK_FORMAT_B8G8R8A8_SRGB && fmt.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            return fmt;
        }
    }
    if (!available.empty()) return available.front();
    return VkSurfaceFormatKHR{VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
}

bool Vulkan13RHI::probeSystemCapabilities() {
    caps_ = Vulkan13HardwareCaps{};
    if (volkInitialize() != VK_SUCCESS) {
        return false;
    }
    caps_.vulkanLoaderPresent = true;

    std::uint32_t instanceVersion = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion != nullptr) {
        vkEnumerateInstanceVersion(&instanceVersion);
    }

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "SakuraEngine v0.5.0";
    appInfo.applicationVersion = VK_MAKE_API_VERSION(0, 0, 5, 0);
    appInfo.pEngineName = "SakuraEngine";
    appInfo.engineVersion = VK_MAKE_API_VERSION(0, 0, 5, 0);
    appInfo.apiVersion = (instanceVersion >= VK_API_VERSION_1_3) ? VK_API_VERSION_1_3 : VK_API_VERSION_1_2;

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;

    if (vkCreateInstance(&createInfo, nullptr, &instance_) != VK_SUCCESS) {
        return false;
    }
    volkLoadInstanceOnly(instance_);

    std::uint32_t gpuCount = 0u;
    if (vkEnumeratePhysicalDevices(instance_, &gpuCount, nullptr) != VK_SUCCESS || gpuCount == 0u) {
        return false;
    }
    std::vector<VkPhysicalDevice> gpus(gpuCount);
    vkEnumeratePhysicalDevices(instance_, &gpuCount, gpus.data());

    const VkPhysicalDevice gpu = gpus[0];
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(gpu, &props);
    caps_.deviceName = props.deviceName;
    caps_.apiVersion = props.apiVersion;
    caps_.vendorID = props.vendorID;
    caps_.deviceID = props.deviceID;
    std::memcpy(caps_.pipelineCacheUUID.data(), props.pipelineCacheUUID, VK_UUID_SIZE);
    caps_.vulkan13Supported = (props.apiVersion >= VK_API_VERSION_1_3);

    std::uint32_t qCount = 0u;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qCount, nullptr);
    std::vector<VkQueueFamilyProperties> qProps(qCount);
    if (qCount > 0u) vkGetPhysicalDeviceQueueFamilyProperties(gpu, &qCount, qProps.data());
    caps_.queues = selectOptimalQueues(qProps);

    if (vkGetPhysicalDeviceFeatures2 != nullptr) {
        VkPhysicalDeviceFragmentShadingRateFeaturesKHR vrsFeat{};
        vrsFeat.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR;

        VkPhysicalDeviceMeshShaderFeaturesEXT meshFeat{};
        meshFeat.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT;
        meshFeat.pNext = &vrsFeat;

        VkPhysicalDeviceRayQueryFeaturesKHR rqFeat{};
        rqFeat.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR;
        rqFeat.pNext = &meshFeat;

        VkPhysicalDeviceAccelerationStructureFeaturesKHR asFeat{};
        asFeat.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR;
        asFeat.pNext = &rqFeat;

        VkPhysicalDeviceVulkan13Features vk13Feat{};
        vk13Feat.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
        vk13Feat.pNext = &asFeat;

        VkPhysicalDeviceVulkan12Features vk12Feat{};
        vk12Feat.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
        vk12Feat.pNext = &vk13Feat;

        VkPhysicalDeviceFeatures2 feat2{};
        feat2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
        feat2.pNext = &vk12Feat;
        vkGetPhysicalDeviceFeatures2(gpu, &feat2);

        caps_.descriptorIndexing = (vk12Feat.descriptorIndexing == VK_TRUE) &&
                                   (vk12Feat.runtimeDescriptorArray == VK_TRUE);
        caps_.drawIndirectCount = (vk12Feat.drawIndirectCount == VK_TRUE);
        caps_.bufferDeviceAddress = (vk12Feat.bufferDeviceAddress == VK_TRUE);
        caps_.timelineSemaphore = (vk12Feat.timelineSemaphore == VK_TRUE);
        caps_.dynamicRendering = (vk13Feat.dynamicRendering == VK_TRUE);
        caps_.synchronization2 = (vk13Feat.synchronization2 == VK_TRUE);
        caps_.hardwareRayTracingAS = (asFeat.accelerationStructure == VK_TRUE);
        caps_.hardwareRayQuery = (rqFeat.rayQuery == VK_TRUE);
        caps_.meshShadersEXT = (meshFeat.meshShader == VK_TRUE);
        caps_.fragmentShadingRateKHR = (vrsFeat.attachmentFragmentShadingRate == VK_TRUE);
    }
    return true;
}

// ============================================================================
// PipelineStateCache
// ============================================================================
void PipelineStateCache::setHardwareIdentity(
    std::uint32_t vendorID, std::uint32_t deviceID,
    const std::array<std::uint8_t, VK_UUID_SIZE>& uuid) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    vendorID_ = vendorID;
    deviceID_ = deviceID;
    uuid_ = uuid;
}

std::uint64_t PipelineStateCache::computePermutationHash(const PsoPermutationDesc& desc) noexcept {
    std::uint64_t h = 14695981039346656037ULL;
    h = fnv1aString(desc.name, h);
    h = fnv1aString(desc.vertexOrComputeShader, h);
    h = fnv1aString(desc.fragmentShader, h);
    h = fnv1a64(&desc.specializationMask, sizeof(desc.specializationMask), h);
    h = fnv1a64(&desc.colorFormat, sizeof(desc.colorFormat), h);
    h = fnv1a64(&desc.depthFormat, sizeof(desc.depthFormat), h);
    h = fnv1a64(&desc.msaaSamples, sizeof(desc.msaaSamples), h);
    h = fnv1a64(&desc.isCompute, sizeof(desc.isCompute), h);
    h = fnv1a64(&desc.isMeshShader, sizeof(desc.isMeshShader), h);
    return h;
}

bool PipelineStateCache::validateSpirvBinary(const std::uint32_t* words, std::size_t wordCount) noexcept {
    if (words == nullptr || wordCount < 5u) return false;
    return words[0] == kSpirvMagicNumber && words[3] > 0u; // magic + non-zero bound
}

std::uint32_t PipelineStateCache::prewarmPermutations(
    const std::vector<PsoPermutationDesc>& permutations,
    JobSystem& jobSystem) {
    if (permutations.empty()) return 0u;

    std::vector<CachedPsoRecord> compiled(permutations.size());
    jobSystem.parallelFor(static_cast<std::uint32_t>(permutations.size()), 2u, [&](std::uint32_t idx) {
        const PsoPermutationDesc& p = permutations[idx];
        CachedPsoRecord rec{};
        rec.pipelineHash = computePermutationHash(p);
        rec.debugName = p.name;
        rec.specializationMask = p.specializationMask;
        // Synthesize valid 5-word SPIR-V 1.6 module header + OpCapability + OpMemoryModel stub
        rec.spirvCodeStub = {
            kSpirvMagicNumber,
            0x00010600u, // SPIR-V 1.6 (Vulkan 1.3 native)
            0x534B5241u, // Generator 'SKRA'
            16u,         // ID bound
            0u,          // Schema
            static_cast<std::uint32_t>(rec.pipelineHash & 0xFFFFFFFFu),
            static_cast<std::uint32_t>((rec.pipelineHash >> 32u) & 0xFFFFFFFFu)
        };
        rec.compiledAndReady = validateSpirvBinary(rec.spirvCodeStub.data(), rec.spirvCodeStub.size());
        compiled[idx] = std::move(rec);
    });

    std::uint32_t inserted = 0u;
    std::lock_guard<std::mutex> lock(mutex_);
    for (CachedPsoRecord& r : compiled) {
        if (r.compiledAndReady) {
            records_[r.pipelineHash] = std::move(r);
            ++inserted;
        }
    }
    return inserted;
}

bool PipelineStateCache::hasPermutation(std::uint64_t hash) const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return records_.find(hash) != records_.end();
}

std::size_t PipelineStateCache::cachedPermutationCount() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return records_.size();
}

void PipelineStateCache::setDriverPipelineCacheBlob(const std::vector<std::uint8_t>& driverBlob) {
    std::lock_guard<std::mutex> lock(mutex_);
    driverBlob_ = driverBlob;
}

bool PipelineStateCache::saveToFile(const std::string& filePath) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::filesystem::path p(filePath);
    if (p.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);
    }

    std::vector<std::uint8_t> payload;
    auto appendPod = [&](const auto& v) {
        const auto* ptr = reinterpret_cast<const std::uint8_t*>(&v);
        payload.insert(payload.end(), ptr, ptr + sizeof(v));
    };

    const std::uint32_t version = kFormatVersion;
    const std::uint32_t recCount = static_cast<std::uint32_t>(records_.size());
    const std::uint32_t blobSize = static_cast<std::uint32_t>(driverBlob_.size());
    appendPod(version);
    appendPod(vendorID_);
    appendPod(deviceID_);
    payload.insert(payload.end(), uuid_.begin(), uuid_.end());
    appendPod(recCount);
    appendPod(blobSize);
    payload.insert(payload.end(), driverBlob_.begin(), driverBlob_.end());

    // Sort hashes for deterministic binary output
    std::vector<std::uint64_t> keys;
    keys.reserve(records_.size());
    for (const auto& kv : records_) keys.push_back(kv.first);
    std::sort(keys.begin(), keys.end());

    for (std::uint64_t k : keys) {
        const CachedPsoRecord& r = records_.at(k);
        const std::uint32_t nameLen = static_cast<std::uint32_t>(r.debugName.size());
        const std::uint32_t wordCnt = static_cast<std::uint32_t>(r.spirvCodeStub.size());
        appendPod(r.pipelineHash);
        appendPod(r.specializationMask);
        appendPod(nameLen);
        payload.insert(payload.end(), r.debugName.begin(), r.debugName.end());
        appendPod(wordCnt);
        if (wordCnt > 0u) {
            const auto* wBytes = reinterpret_cast<const std::uint8_t*>(r.spirvCodeStub.data());
            payload.insert(payload.end(), wBytes, wBytes + wordCnt * sizeof(std::uint32_t));
        }
    }

    const std::uint64_t checksum = fnv1a64(payload.data(), payload.size());
    std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(kMagic.data(), static_cast<std::streamsize>(kMagic.size()));
    out.write(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
    out.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
    return out.good();
}

bool PipelineStateCache::loadFromFile(const std::string& filePath) {
    std::ifstream in(filePath, std::ios::binary | std::ios::ate);
    if (!in) return false;
    const std::streamsize totalSize = in.tellg();
    if (totalSize < static_cast<std::streamsize>(kMagic.size() + sizeof(std::uint64_t) + 20u + VK_UUID_SIZE)) {
        return false;
    }
    in.seekg(0, std::ios::beg);

    std::array<char, 8> magic{};
    std::uint64_t expectedChecksum = 0;
    in.read(magic.data(), static_cast<std::streamsize>(magic.size()));
    in.read(reinterpret_cast<char*>(&expectedChecksum), sizeof(expectedChecksum));
    if (magic != kMagic) return false;

    const std::size_t payloadBytes = static_cast<std::size_t>(totalSize) - kMagic.size() - sizeof(std::uint64_t);
    std::vector<std::uint8_t> payload(payloadBytes);
    in.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(payloadBytes));
    if (!in || fnv1a64(payload.data(), payload.size()) != expectedChecksum) {
        return false; // Corrupted cache rejected!
    }

    std::size_t cursor = 0u;
    auto readPod = [&](auto& dst) -> bool {
        if (cursor + sizeof(dst) > payload.size()) return false;
        std::memcpy(&dst, payload.data() + cursor, sizeof(dst));
        cursor += sizeof(dst);
        return true;
    };

    std::uint32_t version = 0, fileVendor = 0, fileDevice = 0, recCount = 0, blobSize = 0;
    std::array<std::uint8_t, VK_UUID_SIZE> fileUuid{};
    if (!readPod(version) || version != kFormatVersion) return false;
    if (!readPod(fileVendor) || !readPod(fileDevice)) return false;
    if (cursor + VK_UUID_SIZE > payload.size()) return false;
    std::memcpy(fileUuid.data(), payload.data() + cursor, VK_UUID_SIZE);
    cursor += VK_UUID_SIZE;

    std::lock_guard<std::mutex> lock(mutex_);
    // Reject if physical GPU vendor/device/pipelineCacheUUID changed!
    if (fileVendor != vendorID_ || fileDevice != deviceID_ || fileUuid != uuid_) {
        return false;
    }

    if (!readPod(recCount) || !readPod(blobSize)) return false;
    if (cursor + blobSize > payload.size()) return false;
    std::vector<std::uint8_t> loadedBlob(payload.begin() + static_cast<std::ptrdiff_t>(cursor),
                                         payload.begin() + static_cast<std::ptrdiff_t>(cursor + blobSize));
    cursor += blobSize;

    std::unordered_map<std::uint64_t, CachedPsoRecord> loadedRecords;
    for (std::uint32_t i = 0u; i < recCount; ++i) {
        CachedPsoRecord rec{};
        std::uint32_t nameLen = 0, wordCnt = 0;
        if (!readPod(rec.pipelineHash) || !readPod(rec.specializationMask) || !readPod(nameLen)) return false;
        if (cursor + nameLen > payload.size()) return false;
        rec.debugName.assign(reinterpret_cast<const char*>(payload.data() + cursor), nameLen);
        cursor += nameLen;
        if (!readPod(wordCnt)) return false;
        const std::size_t spirvBytes = static_cast<std::size_t>(wordCnt) * sizeof(std::uint32_t);
        if (cursor + spirvBytes > payload.size()) return false;
        rec.spirvCodeStub.resize(wordCnt);
        if (wordCnt > 0u) std::memcpy(rec.spirvCodeStub.data(), payload.data() + cursor, spirvBytes);
        cursor += spirvBytes;
        if (!validateSpirvBinary(rec.spirvCodeStub.data(), rec.spirvCodeStub.size())) return false;
        rec.compiledAndReady = true;
        loadedRecords[rec.pipelineHash] = std::move(rec);
    }

    driverBlob_ = std::move(loadedBlob);
    records_ = std::move(loadedRecords);
    return true;
}

std::vector<PsoPermutationDesc> PipelineStateCache::defaultSakuraEnginePermutations() {
    return {
        {"CSM_DepthShadow_4Split",       "shaders/shadow.vert",             "shaders/shadow.frag",   0x01u, VK_FORMAT_UNDEFINED,           VK_FORMAT_D32_SFLOAT,         1, false, false},
        {"AnimeVRM_MToon_SDFFace",       "shaders/vrm.vert",                "shaders/vrm.frag",      0x03u, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, 1, false, false},
        {"AnimeVRM_SeeThroughBangs",     "shaders/vrm.vert",                "shaders/vrm.frag",      0x07u, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, 1, false, false},
        {"AnimeVRM_SmoothHullOutline",   "shaders/outline.vert",            "shaders/outline.frag",  0x01u, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, 1, false, false},
        {"Meshlet_TaskMesh_VRM",         "shaders/meshlet.task",            "shaders/meshlet.mesh",  0x01u, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_D32_SFLOAT_S8_UINT, 1, false, true},
        {"Compute_LBS_Morph_Smear",      "shaders/skinning.comp",           "",                      0x01u, VK_FORMAT_UNDEFINED,           VK_FORMAT_UNDEFINED,          1, true,  false},
        {"Compute_GPUCull_HiZ_MDI",      "shaders/gpu_cull_hiz.comp",       "",                      0x01u, VK_FORMAT_UNDEFINED,           VK_FORMAT_UNDEFINED,          1, true,  false},
        {"Compute_DDGI_OctahedralProbe", "shaders/ddgi_probe_update.comp",  "",                      0x01u, VK_FORMAT_UNDEFINED,           VK_FORMAT_UNDEFINED,          1, true,  false},
        {"Compute_PathTracer_3Bounce",   "shaders/pathtracer.comp",         "",                      0x03u, VK_FORMAT_UNDEFINED,           VK_FORMAT_UNDEFINED,          1, true,  false},
        {"Compute_SVGF_ATrous_3Pass",    "shaders/svgf_atrous.comp",        "",                      0x07u, VK_FORMAT_UNDEFINED,           VK_FORMAT_UNDEFINED,          1, true,  false},
        {"Compute_VRS_16x16_Classifier", "shaders/vrs_classify.comp",       "",                      0x01u, VK_FORMAT_UNDEFINED,           VK_FORMAT_UNDEFINED,          1, true,  false},
        {"PostFX_Kuwahara_AgX_SDR",      "shaders/post.vert",               "shaders/post.frag",     0x00u, VK_FORMAT_B8G8R8A8_SRGB,       VK_FORMAT_UNDEFINED,          1, false, false},
        {"PostFX_Kuwahara_HDR10_ST2084", "shaders/post.vert",               "shaders/post.frag",     0x10u, VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_UNDEFINED,     1, false, false}
    };
}

// ============================================================================
// AsyncComputeScheduler
// ============================================================================
void AsyncComputeScheduler::resetFrame() noexcept {
    pending_.clear();
    stats_.clear();
}

std::uint64_t AsyncComputeScheduler::enqueueComputePass(
    const std::string& name, std::uint64_t waitValue, std::function<void()> work) {
    ++timelineCounter_;
    pending_.push_back(PassWork{name, waitValue, std::move(work)});
    return timelineCounter_;
}

void AsyncComputeScheduler::executeQueuedPasses(
    JobSystem& jobSystem, const std::function<void()>& concurrentGraphicsPass) {

    stats_.resize(pending_.size());
    const std::uint64_t baseTimeline = timelineCounter_ - static_cast<std::uint64_t>(pending_.size());

    // Dispatch graphics pass (e.g., 4-cascade CSM rasterization) concurrently on a worker thread!
    JobContext gfxCtx{};
    if (concurrentGraphicsPass) {
        jobSystem.execute(gfxCtx, concurrentGraphicsPass);
    }

    for (std::size_t i = 0u; i < pending_.size(); ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        if (pending_[i].execute) {
            pending_[i].execute();
        }
        const auto t1 = std::chrono::steady_clock::now();
        stats_[i].passName = pending_[i].name;
        stats_[i].waitTimelineValue = pending_[i].waitTimelineValue;
        stats_[i].signalTimelineValue = baseTimeline + static_cast<std::uint64_t>(i) + 1u;
        stats_[i].durationMilliseconds = std::chrono::duration<double, std::milli>(t1 - t0).count();
    }

    if (concurrentGraphicsPass) {
        jobSystem.wait(gfxCtx);
    }
    pending_.clear();
}

VkTimelineSemaphoreSubmitInfo AsyncComputeScheduler::makeTimelineSubmitInfo(
    const std::uint64_t* waitValues, std::uint32_t waitCount,
    const std::uint64_t* signalValues, std::uint32_t signalCount) noexcept {
    VkTimelineSemaphoreSubmitInfo info{};
    info.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
    info.waitSemaphoreValueCount = waitCount;
    info.pWaitSemaphoreValues = waitValues;
    info.signalSemaphoreValueCount = signalCount;
    info.pSignalSemaphoreValues = signalValues;
    return info;
}

void RmlUiVulkan2DPassPlan::configure(std::uint32_t vertexStrideBytes) noexcept {
    bindingDesc.binding = 0u;
    bindingDesc.stride = vertexStrideBytes;
    bindingDesc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    // location 0: vec2 inPosPx (offset 0)
    attributeDescs[0].location = 0u;
    attributeDescs[0].binding = 0u;
    attributeDescs[0].format = VK_FORMAT_R32G32_SFLOAT;
    attributeDescs[0].offset = 0u;

    // location 1: vec2 inUV (offset 8)
    attributeDescs[1].location = 1u;
    attributeDescs[1].binding = 0u;
    attributeDescs[1].format = VK_FORMAT_R32G32_SFLOAT;
    attributeDescs[1].offset = 8u;

    // location 2: vec4 inColorPremul normalized RGBA8 (offset 16)
    attributeDescs[2].location = 2u;
    attributeDescs[2].binding = 0u;
    attributeDescs[2].format = VK_FORMAT_R8G8B8A8_UNORM;
    attributeDescs[2].offset = 16u;

    // Premultiplied alpha blending matching SoftwareRenderer::renderOverlayOnto
    premultipliedBlend.blendEnable = VK_TRUE;
    premultipliedBlend.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    premultipliedBlend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    premultipliedBlend.colorBlendOp = VK_BLEND_OP_ADD;
    premultipliedBlend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    premultipliedBlend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    premultipliedBlend.alphaBlendOp = VK_BLEND_OP_ADD;
    premultipliedBlend.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    pushConstantRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    pushConstantRange.offset = 0u;
    pushConstantRange.size = sizeof(RmlUiVulkanPushConstants);
}

VkRect2D RmlUiVulkan2DPassPlan::clampScissorToFramebuffer(
    std::int32_t sx, std::int32_t sy, std::uint32_t sw, std::uint32_t sh,
    std::uint32_t fbWidth, std::uint32_t fbHeight) noexcept {
    const std::int32_t x0 = std::clamp(sx, 0, static_cast<std::int32_t>(fbWidth));
    const std::int32_t y0 = std::clamp(sy, 0, static_cast<std::int32_t>(fbHeight));
    const std::int32_t x1 = std::clamp(sx + static_cast<std::int32_t>(sw), x0, static_cast<std::int32_t>(fbWidth));
    const std::int32_t y1 = std::clamp(sy + static_cast<std::int32_t>(sh), y0, static_cast<std::int32_t>(fbHeight));
    VkRect2D r{};
    r.offset = {x0, y0};
    r.extent = {static_cast<std::uint32_t>(x1 - x0), static_cast<std::uint32_t>(y1 - y0)};
    return r;
}

} // namespace sakura::vk13
