#include "sakura/platform/Platform.hpp"
#include "sakura/vulkan/Application.hpp"

#include "sakura/anime/WickedAnimeRig.hpp"
#include "sakura/core/Scene.hpp"
#include "sakura/engine/RmlUiSystem.hpp"
#include "sakura/engine/TextureImport.hpp"
#include "sakura/engine/TextureUpload.hpp"
#include "sakura/renderer/PostProcessStack.hpp"
#include "sakura/renderer/AnimeSky.hpp"
#include "sakura/renderer/ProceduralMeshes.hpp"
#include "sakura/renderer/SurfaceLibrary.hpp"
#include "sakura/vulkan/GpuMemoryAllocator.hpp"
#include "sakura/vulkan/Vulkan13ModernRHI.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#ifndef SAKURA_SHADER_DIR
#define SAKURA_SHADER_DIR "shaders"
#endif
#ifndef SAKURA_WINDOW_TITLE
#define SAKURA_WINDOW_TITLE "SakuraEngine — Anime Rendering Lab"
#endif

namespace sakura {
namespace {

constexpr std::uint32_t kWindowWidth = 1280;
constexpr std::uint32_t kWindowHeight = 720;
constexpr std::uint32_t kFramesInFlight = 2;
constexpr std::uint32_t kShadowMapSize = 1536;
constexpr std::uint32_t kMaxMaterialCount = 32;
constexpr float kPi = 3.14159265358979323846f;

void checkVk(VkResult result, const char* operation) {
    if (result != VK_SUCCESS) {
        throw std::runtime_error(std::string(operation) + " failed with VkResult " + std::to_string(result));
    }
}

VKAPI_ATTR VkBool32 VKAPI_CALL debugCallback(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                               VkDebugUtilsMessageTypeFlagsEXT,
                                               const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
                                               void*) {
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        std::cerr << "[Vulkan] " << (callbackData && callbackData->pMessage ? callbackData->pMessage : "validation message") << '\n';
    }
    return VK_FALSE;
}

struct QueueFamilies {
    std::optional<std::uint32_t> graphics;
    std::optional<std::uint32_t> present;
    std::optional<std::uint32_t> asyncCompute;
    bool complete() const noexcept { return graphics.has_value() && present.has_value(); }
};

struct BufferResource {
    // Owned by GpuMemoryAllocator (a VMA sub-allocation), not a bare VkDeviceMemory.
    sakura::vulkan::GpuMemoryAllocator::BufferAllocation allocation{};
    VkBuffer buffer{VK_NULL_HANDLE}; // mirrors allocation.buffer for bind calls
    VkDeviceSize size{0};
    bool hostVisible{false};
};

struct ImageResource {
    sakura::vulkan::GpuMemoryAllocator::ImageAllocation allocation{};
    VkImage image{VK_NULL_HANDLE};
    VkImageView view{VK_NULL_HANDLE};
    VkFormat format{VK_FORMAT_UNDEFINED};
};

struct TextureResource {
    ImageResource image;
    VkSampler sampler{VK_NULL_HANDLE};
};

struct MeshResource {
    BufferResource vertices;
    BufferResource indices;
    std::uint32_t indexCount{0};
    std::uint32_t vertexCount{0};
};

struct MaterialResource {
    BufferResource uniform;
    VkDescriptorSet descriptor{VK_NULL_HANDLE};
};

struct FrameResource {
    VkCommandBuffer commandBuffer{VK_NULL_HANDLE};
    VkSemaphore imageAvailable{VK_NULL_HANDLE};
    VkFence inFlight{VK_NULL_HANDLE};
    BufferResource sceneUniform;
    BufferResource rmlUiVertices;
    BufferResource rmlUiIndices;
    std::uint32_t rmlUiBatchCount{0};
    VkDescriptorSet sceneSet{VK_NULL_HANDLE};
    VkDescriptorSet postSet{VK_NULL_HANDLE};
};

class VulkanRenderer {
public:
    VulkanRenderer() = default;
    VulkanRenderer(const VulkanRenderer&) = delete;
    VulkanRenderer& operator=(const VulkanRenderer&) = delete;
    ~VulkanRenderer() { cleanup(); }

    int run() {
        initWindow();
        initVulkan();
        gameLoop();
        return 0;
    }

private:
    GLFWwindow* window_{nullptr};
    bool glfwInitialized_{false};
    bool framebufferResized_{false};
    bool validationEnabled_{false};
    std::vector<bool> previousKeys_;

    VkInstance instance_{VK_NULL_HANDLE};
    VkDebugUtilsMessengerEXT debugMessenger_{VK_NULL_HANDLE};
    VkSurfaceKHR surface_{VK_NULL_HANDLE};
    VkPhysicalDevice physicalDevice_{VK_NULL_HANDLE};
    VkDevice device_{VK_NULL_HANDLE};
    // Sub-allocates every buffer/image from large device-memory blocks (VMA 3.2.1).
    std::unique_ptr<sakura::vulkan::GpuMemoryAllocator> gpuMemory_;
    // VkPhysicalDeviceFeatures::textureCompressionBC (queried in createDevice).
    bool bcTextureSupport_{false};
    // Compressed textures uploaded from .sakutex and kept resident for material binding.
    std::vector<TextureResource> compressedTextures_;
    VkQueue graphicsQueue_{VK_NULL_HANDLE};
    VkQueue presentQueue_{VK_NULL_HANDLE};
    VkQueue asyncComputeQueue_{VK_NULL_HANDLE};
    VkSemaphore asyncComputeTimeline_{VK_NULL_HANDLE};
    VkPipelineCache pipelineCache_{VK_NULL_HANDLE};
    VkDescriptorSetLayout bindlessSetLayout_{VK_NULL_HANDLE};
    bool bindlessIndexingActive_{false};
    bool timelineSemaphoreActive_{false};
    bool hdr10SwapchainRequested_{false};
    bool hdr10SwapchainActive_{false};
    QueueFamilies queueFamilies_{};

    VkSwapchainKHR swapchain_{VK_NULL_HANDLE};
    std::vector<VkImage> swapchainImages_;
    std::vector<VkImageView> swapchainImageViews_;
    std::vector<VkFramebuffer> postFramebuffers_;
    VkFormat swapchainFormat_{VK_FORMAT_UNDEFINED};
    VkColorSpaceKHR swapchainColorSpace_{VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    VkExtent2D swapchainExtent_{};

    VkFormat depthFormat_{VK_FORMAT_UNDEFINED};
    VkFormat hdrFormat_{VK_FORMAT_UNDEFINED};
    VkRenderPass shadowRenderPass_{VK_NULL_HANDLE};
    VkRenderPass sceneRenderPass_{VK_NULL_HANDLE};
    std::size_t carIndex_{0};
    std::size_t carMaterialIndex_{0};
    VkRenderPass postRenderPass_{VK_NULL_HANDLE};
    VkFramebuffer shadowFramebuffer_{VK_NULL_HANDLE};
    VkFramebuffer sceneFramebuffer_{VK_NULL_HANDLE};

    VkDescriptorSetLayout sceneSetLayout_{VK_NULL_HANDLE};
    VkDescriptorSetLayout skinSetLayout_{VK_NULL_HANDLE};
    VkDescriptorSetLayout materialSetLayout_{VK_NULL_HANDLE};
    VkDescriptorSetLayout postSetLayout_{VK_NULL_HANDLE};
    VkDescriptorSetLayout billboardSetLayout_{VK_NULL_HANDLE};
    // Second billboard pass: its own layout (the g-buffer depth), its own render pass (colour only,
    // because the scene pass's depth attachment cannot be sampled from inside it) and its own draw.
    VkDescriptorSetLayout softBillboardSetLayout_{VK_NULL_HANDLE};
    VkDescriptorSet softBillboardSet_{VK_NULL_HANDLE};
    VkRenderPass softRenderPass_{VK_NULL_HANDLE};
    VkFramebuffer softFramebuffer_{VK_NULL_HANDLE};
    VkPipeline softBillboardPipeline_{VK_NULL_HANDLE};
    VkDescriptorSetLayout rmlUiSetLayout_{VK_NULL_HANDLE};
    VkDescriptorPool descriptorPool_{VK_NULL_HANDLE};
    VkDescriptorSet skinSet_{VK_NULL_HANDLE};
    VkDescriptorSet billboardSet_{VK_NULL_HANDLE};
    VkDescriptorSet rmlUiWhiteSet_{VK_NULL_HANDLE};

    VkPipelineLayout modelPipelineLayout_{VK_NULL_HANDLE};
    VkPipelineLayout scenePipelineLayout_{VK_NULL_HANDLE};
    VkPipelineLayout billboardPipelineLayout_{VK_NULL_HANDLE};
    VkPipelineLayout postPipelineLayout_{VK_NULL_HANDLE};
    VkPipelineLayout rmlUiPipelineLayout_{VK_NULL_HANDLE};
    VkPipeline shadowPipeline_{VK_NULL_HANDLE};
    VkPipeline skyPipeline_{VK_NULL_HANDLE};
    VkPipeline floorPipeline_{VK_NULL_HANDLE};
    VkPipeline waterPipeline_{VK_NULL_HANDLE};
    bool waterEnabled_{true};   // SAKURA_VULKAN_WATER=0 hides the plain
    bool decalsEnabled_{true};  // SAKURA_VULKAN_DECALS=0 hides the projected decals

    // Projected decals live in the composite: the depth buffer supplies a world position per pixel,
    // so a decal wraps whatever geometry its volume intersects (the scene pass has no prepass depth
    // to clip against, and sampling an attachment it is writing would be a feedback loop).
    struct PostDecalGpu {
        Mat4 worldToDecal{};
        Vec4 tint{};
        Vec4 params{};   // x = shape id: 0 ring, 1 burst, 2 chevron
    };
    struct PostDecalHeader {
        std::uint32_t count{0};
        std::uint32_t pad0{0};
        std::uint32_t pad1{0};
        std::uint32_t pad2{0};
    };
    static_assert(sizeof(PostDecalGpu) == 96, "post.frag DecalGpu stride drifted");
    static_assert(sizeof(PostDecalHeader) == 16, "post.frag decal header drifted");
    static constexpr std::uint32_t kMaxPostDecals = 16;
    std::array<BufferResource, kFramesInFlight> postDecalBuffer_{};

    // --- virtual texturing: CPU residency -> flat page table -> GPU sampling --------------------
    struct VtPushConstants {
        Vec2 imageSize{};
        std::uint32_t wantedMip{0};
        std::uint32_t pageSize{0};
        std::uint32_t tilesPerRow{0};
        std::uint32_t atlasSize{0};
        std::uint32_t maxFeedback{0};
        std::uint32_t pad0{0};
    };
    static_assert(sizeof(VtPushConstants) == 32, "vt_sample.comp push-constant layout drifted");
    static_assert(sizeof(renderer::VtPageKey) == 16, "VtPageKey must stay four uints wide");

    bool vtEnabled_{true};               // SAKURA_VULKAN_VT=0 keeps the plain watermark
    bool vtReady_{false};
    // Baked lightmap: the CPU bake -> TextureUpload plan -> material sampler path. The stage bounds
    // below are duplicated in vrm.frag (lightmapUv), so keep them in step with the shader.
    static constexpr std::uint32_t kLightmapResolution = 32u;
    static constexpr float kLightmapHalfExtent = 8.0f;
    static constexpr float kLightmapPlaneHeight = 0.03f;
    TextureResource lightmapTexture_{};
    bool lightmapReady_{false};
    // Content layer (v0.10.3): one environment map for sky + reflections + IBL, and per-material
    // procedural albedo / normal / roughness+AO maps so the material samplers stop being 1x1 white.
    TextureResource envRadiance_{};
    TextureResource envIrradiance_{};
    bool contentLayerReady_{false};
    struct MaterialSurface {
        TextureResource albedo{};
        TextureResource normal{};
        TextureResource roughnessAo{};
    };
    std::vector<MaterialSurface> materialSurfaces_;
    std::uint32_t vtPageSize_{128};
    std::uint32_t vtTilesPerRow_{8};
    std::uint32_t vtAtlasSize_{1024};
    std::uint32_t vtResolvedSize_{512};
    static constexpr std::uint32_t kMaxVtFeedback = 4096;
    std::vector<std::uint32_t> vtFeedbackReadback_{};
    renderer::VirtualTextureTable vtTable_{128, 64};
    TextureResource vtAtlas_{};
    ImageResource vtResolved_{};
    BufferResource vtPageTable_{};
    BufferResource vtFeedback_{};
    VkDescriptorSetLayout vtSetLayout_{VK_NULL_HANDLE};
    VkPipelineLayout vtPipelineLayout_{VK_NULL_HANDLE};
    VkPipeline vtPipeline_{VK_NULL_HANDLE};
    VkDescriptorSet vtSet_{VK_NULL_HANDLE};
    std::vector<std::uint32_t> vtFlatTable_{};
    VkPipeline vrmPipeline_{VK_NULL_HANDLE};
    VkPipeline vrmVfxPipeline_{VK_NULL_HANDLE};
    VkPipeline outlinePipeline_{VK_NULL_HANDLE};
    VkPipeline billboardPipeline_{VK_NULL_HANDLE};
    VkPipeline postPipeline_{VK_NULL_HANDLE};
    VkPipeline rmlUiPipeline_{VK_NULL_HANDLE};
    RmlUiSystem rmlHud_{};
    bool showRmlHudOverlay_{true};
    struct RmlAtlasGpuEntry {
        TextureResource texture;
        VkDescriptorSet descriptor{VK_NULL_HANDLE};
    };
    std::unordered_map<std::uint64_t, RmlAtlasGpuEntry> rmlUiAtlasCache_;
    RmlGpuDrawStream latestRmlGpuStream_{};

    VkCommandPool commandPool_{VK_NULL_HANDLE};
    std::array<FrameResource, kFramesInFlight> frames_{};
    std::vector<VkFence> imagesInFlight_;
    std::vector<VkSemaphore> presentReady_;
    std::uint32_t currentFrame_{0};

    ImageResource shadowMap_{};
    ImageResource hdrScene_{};
    ImageResource hdrGBuffer_{};
    ImageResource sceneDepth_{};

    // --- compute post-fx chain: GTAO -> bokeh DOF (applies the occlusion) -> TAA resolve ------
    struct PostFxRig {
        Mat4 previousViewProj{};
        Mat4 currentViewProj{};
        Mat4 inverseViewProj{};
        Vec4 cameraPosition{};
    };
    struct PostFxVelocityPush {
        Vec2 imageSize{};
        std::int32_t pad0{0};
        std::int32_t pad1{0};
    };
    struct PostFxGtaoPush {
        Vec2 imageSize{};
        float radius{1.2f};          // GtaoSettings defaults, kept in sync with the CPU reference
        float bias{0.02f};
        float intensity{1.6f};
        float power{1.8f};
        std::int32_t slices{6};
        std::int32_t steps{4};
        float depthCutoff{0.25f};
        std::int32_t pad0{0};
    };
    struct PostFxDofPush {
        Vec2 imageSize{};
        float focusDistance{4.6f};
        float focalLengthMm{50.0f};  // DofSettings defaults
        float fStop{2.0f};
        float maxCocPixels{5.5f};
        float imageHeightPixels{720.0f};
        std::int32_t tapCount{16};
        std::int32_t pad0{0};
        std::int32_t pad1{0}; // GLSL rounds the block up to the vec2 alignment
    };
    struct PostFxTaaPush {
        Vec2 imageSize{};
        float historyBlend{0.10f};   // TaaSettings defaults: weight of the new frame
        float depthReject{0.02f};
        float velocityReject{24.0f};
        std::int32_t neighbourhoodClamp{1};
        std::int32_t historyValid{0};
        std::int32_t pad0{0};
        std::int32_t pad1{0};
        std::int32_t pad2{0}; // GLSL rounds the block up to the vec2 alignment
    };
    static_assert(sizeof(PostFxGtaoPush) == 40, "post_gtao.comp push-constant layout drifted");
    static_assert(sizeof(PostFxDofPush) == 40, "post_bokeh_dof.comp push-constant layout drifted");
    static_assert(sizeof(PostFxTaaPush) == 40, "taa_resolve.comp push-constant layout drifted");

    bool postFxEnabled_{true};
    bool postFxReady_{false};
    bool postFxHistoryValid_{false};
    std::uint32_t postFxParity_{0};
    VkDescriptorSet postFxFrameSet_{VK_NULL_HANDLE};
    Mat4 previousViewProjection_{};
    bool previousViewProjectionValid_{false};
    ImageResource postFxVelocity_{};
    ImageResource postFxAo_{};
    ImageResource postFxDofColor_{};
    std::array<ImageResource, 2> postFxResolved_{};
    std::array<ImageResource, 2> postFxHistoryDepth_{};
    VkDescriptorSetLayout postFxVelocitySetLayout_{VK_NULL_HANDLE};
    VkDescriptorSetLayout postFxGtaoSetLayout_{VK_NULL_HANDLE};
    VkDescriptorSetLayout postFxDofSetLayout_{VK_NULL_HANDLE};
    VkDescriptorSetLayout postFxTaaSetLayout_{VK_NULL_HANDLE};
    VkPipelineLayout postFxVelocityPipelineLayout_{VK_NULL_HANDLE};
    VkPipelineLayout postFxGtaoPipelineLayout_{VK_NULL_HANDLE};
    VkPipelineLayout postFxDofPipelineLayout_{VK_NULL_HANDLE};
    VkPipelineLayout postFxTaaPipelineLayout_{VK_NULL_HANDLE};
    VkPipeline postFxVelocityPipeline_{VK_NULL_HANDLE};
    VkPipeline postFxGtaoPipeline_{VK_NULL_HANDLE};
    VkPipeline postFxDofPipeline_{VK_NULL_HANDLE};
    VkPipeline postFxTaaPipeline_{VK_NULL_HANDLE};
    std::array<BufferResource, kFramesInFlight> postFxRig_{};
    std::array<VkDescriptorSet, kFramesInFlight> postFxVelocitySet_{};
    std::array<VkDescriptorSet, kFramesInFlight> postFxGtaoSet_{};
    VkDescriptorSet postFxDofSet_{VK_NULL_HANDLE};
    std::array<std::array<VkDescriptorSet, 2>, kFramesInFlight> postFxTaaSet_{};
    std::array<std::array<VkDescriptorSet, 3>, kFramesInFlight> postFxCompositeSet_{};
    VkSampler shadowSampler_{VK_NULL_HANDLE};
    VkSampler offscreenSampler_{VK_NULL_HANDLE};
    VkSampler postShadowSampler_{VK_NULL_HANDLE};

    TextureResource whiteTexture_{};
    TextureResource flatNormalTexture_{};
    TextureResource matcapTexture_{};
    TextureResource studioMatcapTexture_{};
    TextureResource noiseTexture_{};
    TextureResource spriteTexture_{};

    BufferResource skinBuffer_{};
    BufferResource morphBuffer_{};
    BufferResource activeMorphBuffer_{};
    anime::WickedAnimeRig animeRig_{};
    DemoScene demoScene_{};
    std::vector<anime::ComputedDrawCall> currentDraws_{};
    std::vector<MeshResource> meshes_;
    std::vector<MaterialResource> materials_;

    float orbitYaw_{0.36f};
    float orbitPitch_{0.18f};
    float orbitDistance_{4.6f};
    int debugMode_{0};
    int vfxType_{0};
    int toneMapMode_{1};
    int rtxTier_{2};
    int emotionIndex_{0};
    bool pulseEnabled_{false};
    bool matcapEnabled_{false};
    bool blushEnabled_{true};
    bool dofEnabled_{false};
    bool shadowsEnabled_{true};
    bool capsuleShadowsEnabled_{true};
    bool cartoonOutlineEnabled_{true};
    bool lookAtCameraEnabled_{true};
    bool aaEnabled_{true};
    // The anime sky model: the renderer owns the clock, and every sky colour, the key light and the
    // shadow frustum are derived from it (renderer::animeSkyPalette / animeSkyLighting).
    renderer::AnimeSkySettings skySettings_{};
    // v0.10.7: the volumetric cloud deck. When it is on, sky.frag's analytic band is switched off and
    // post.frag marches renderer::CloudLayerSettings instead, so the sky never carries two cloud models.
    bool volumetricCloudsEnabled_{false};
    float volumetricCloudCoverage_{0.66f};

    void initWindow() {
        if (glfwInit() != GLFW_TRUE) {
            throw std::runtime_error("GLFW initialization failed. Install a GLFW 3.3+ runtime and ensure a display is available.");
        }
        glfwInitialized_ = true;
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
        window_ = glfwCreateWindow(static_cast<int>(kWindowWidth), static_cast<int>(kWindowHeight), SAKURA_WINDOW_TITLE, nullptr, nullptr);
        if (!window_) throw std::runtime_error("Could not create the SakuraEngine window.");
        glfwSetWindowUserPointer(window_, this);
        glfwSetFramebufferSizeCallback(window_, [](GLFWwindow* window, int, int) {
            auto* self = static_cast<VulkanRenderer*>(glfwGetWindowUserPointer(window));
            if (self) self->framebufferResized_ = true;
        });
        previousKeys_.assign(GLFW_KEY_LAST + 1, false);
    }

    void initVulkan() {
        createInstance();
        checkVk(glfwCreateWindowSurface(instance_, window_, nullptr, &surface_), "glfwCreateWindowSurface");
        pickPhysicalDevice();
        createLogicalDevice();
        createSwapchain();
        createSwapchainImageViews();
        createCommandPool();
        chooseRenderFormats();
        createOffscreenTargets(true);
        createRenderPasses();
        createDescriptorSetLayouts();
        createPipelineLayouts();
        createDescriptorPool();
        createTextures();
        createDemoResources();
        createFrameResources();
        createMaterialResources();
        createFramebuffers();
        allocateAndWriteDescriptors();
        createPipelines();
        createSyncObjects();
        imagesInFlight_.assign(swapchainImages_.size(), VK_NULL_HANDLE);
    }

    static bool containsLayer(const std::vector<VkLayerProperties>& layers, const char* requested) {
        return std::any_of(layers.begin(), layers.end(), [requested](const VkLayerProperties& layer) {
            return std::strcmp(layer.layerName, requested) == 0;
        });
    }

    static bool containsInstanceExtension(const std::vector<VkExtensionProperties>& extensions, const char* requested) {
        return std::any_of(extensions.begin(), extensions.end(), [requested](const VkExtensionProperties& extension) {
            return std::strcmp(extension.extensionName, requested) == 0;
        });
    }

    void createInstance() {
        std::cout << sakura::platform::platformSummary() << "\n";
        checkVk(volkInitialize(), "volkInitialize");
        std::uint32_t loaderApi = VK_API_VERSION_1_2;
        if (vkEnumerateInstanceVersion) vkEnumerateInstanceVersion(&loaderApi);

        VkApplicationInfo appInfo{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        appInfo.pApplicationName = "SakuraEngine";
        appInfo.applicationVersion = VK_MAKE_API_VERSION(0, 0, 5, 0);
        appInfo.pEngineName = "SakuraEngine";
        appInfo.engineVersion = VK_MAKE_API_VERSION(0, 0, 5, 0);
        appInfo.apiVersion = (loaderApi >= VK_API_VERSION_1_3) ? VK_API_VERSION_1_3 : VK_API_VERSION_1_2;

        std::uint32_t extensionCount = 0;
        checkVk(vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr), "vkEnumerateInstanceExtensionProperties");
        std::vector<VkExtensionProperties> availableExtensions(extensionCount);
        checkVk(vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, availableExtensions.data()), "vkEnumerateInstanceExtensionProperties");

        std::uint32_t glfwExtensionCount = 0;
        const char** glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwExtensionCount);
        if (!glfwExtensions || glfwExtensionCount == 0) throw std::runtime_error("GLFW did not provide Vulkan instance extensions.");
        std::vector<const char*> extensions(glfwExtensions, glfwExtensions + glfwExtensionCount);

        // macOS has no native Vulkan: MoltenVK is a *portability* implementation, and the loader reports
        // zero devices unless the application asks for VK_KHR_portability_enumeration and sets the
        // matching create flag. `platform::` owns that knowledge so this file carries no #ifdefs.
        bool enumeratePortability = false;
        for (const std::string& required : sakura::platform::requiredVulkanInstanceExtensions()) {
            if (!containsInstanceExtension(availableExtensions, required.c_str())) {
                std::cout << "Platform extension unavailable: " << required << "\n";
                continue;
            }
            extensions.push_back(required.c_str());
            if (required == "VK_KHR_portability_enumeration") enumeratePortability = true;
        }


        std::uint32_t layerCount = 0;
        checkVk(vkEnumerateInstanceLayerProperties(&layerCount, nullptr), "vkEnumerateInstanceLayerProperties");
        std::vector<VkLayerProperties> layers(layerCount);
        checkVk(vkEnumerateInstanceLayerProperties(&layerCount, layers.data()), "vkEnumerateInstanceLayerProperties");
        const char* validationLayer = "VK_LAYER_KHRONOS_validation";
        validationEnabled_ = containsLayer(layers, validationLayer);

        const bool debugUtilsAvailable = containsInstanceExtension(availableExtensions, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        if (validationEnabled_ && debugUtilsAvailable) extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

        VkDebugUtilsMessengerCreateInfoEXT debugInfo{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        debugInfo.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        debugInfo.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                                VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        debugInfo.pfnUserCallback = debugCallback;

        VkInstanceCreateInfo createInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        createInfo.pApplicationInfo = &appInfo;
        if (enumeratePortability) {
            createInfo.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
            std::cout << "Vulkan portability enumeration: enabled (MoltenVK)\n";
        }
        createInfo.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
        createInfo.ppEnabledExtensionNames = extensions.data();
        if (validationEnabled_) {
            createInfo.enabledLayerCount = 1;
            createInfo.ppEnabledLayerNames = &validationLayer;
            if (debugUtilsAvailable) createInfo.pNext = &debugInfo;
            std::cout << "Validation layer: enabled\n";
        } else {
            std::cout << "Validation layer: unavailable (continuing without it)\n";
        }
        checkVk(vkCreateInstance(&createInfo, nullptr, &instance_), "vkCreateInstance");
        volkLoadInstance(instance_);

        if (validationEnabled_ && debugUtilsAvailable) {
            const auto createMessenger = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
            if (createMessenger) checkVk(createMessenger(instance_, &debugInfo, nullptr, &debugMessenger_), "vkCreateDebugUtilsMessengerEXT");
        }
    }

    QueueFamilies findQueueFamilies(VkPhysicalDevice device) const {
        QueueFamilies result;
        std::uint32_t count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &count, families.data());
        for (std::uint32_t i = 0; i < count; ++i) {
            if (families[i].queueCount > 0 && (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) result.graphics = i;
            if (families[i].queueCount > 0 && (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) &&
                !(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && !result.asyncCompute.has_value()) {
                result.asyncCompute = i;
            }
            VkBool32 presentSupport = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(device, i, surface_, &presentSupport);
            if (families[i].queueCount > 0 && presentSupport) result.present = i;
        }
        if (!result.asyncCompute.has_value()) result.asyncCompute = result.graphics;
        return result;
    }

    bool supportsDeviceExtensions(VkPhysicalDevice device) const {
        std::uint32_t count = 0;
        vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
        std::vector<VkExtensionProperties> extensions(count);
        vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());
        return std::any_of(extensions.begin(), extensions.end(), [](const VkExtensionProperties& extension) {
            return std::strcmp(extension.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
        });
    }

    bool hasSwapchainSupport(VkPhysicalDevice device) const {
        std::uint32_t formatCount = 0;
        std::uint32_t presentCount = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface_, &formatCount, nullptr);
        vkGetPhysicalDeviceSurfacePresentModesKHR(device, surface_, &presentCount, nullptr);
        return formatCount > 0 && presentCount > 0;
    }

    bool isDeviceSuitable(VkPhysicalDevice device) const {
        const QueueFamilies families = findQueueFamilies(device);
        if (!families.complete() || !supportsDeviceExtensions(device) || !hasSwapchainSupport(device)) return false;
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(device, &properties);
        if (properties.apiVersion < VK_API_VERSION_1_2 ||
            properties.limits.maxPushConstantsSize < sizeof(DrawPushConstants) ||
            properties.limits.maxColorAttachments < 2) return false;

        VkFormatProperties hdrProperties{};
        vkGetPhysicalDeviceFormatProperties(device, VK_FORMAT_R16G16B16A16_SFLOAT, &hdrProperties);
        const VkFormatFeatureFlags hdrNeeded = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
        if ((hdrProperties.optimalTilingFeatures & hdrNeeded) != hdrNeeded) {
            vkGetPhysicalDeviceFormatProperties(device, VK_FORMAT_R32G32B32A32_SFLOAT, &hdrProperties);
            if ((hdrProperties.optimalTilingFeatures & hdrNeeded) != hdrNeeded) return false;
        }
        constexpr std::array<VkFormat, 3> depthCandidates{
            VK_FORMAT_D32_SFLOAT, VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D16_UNORM};
        const VkFormatFeatureFlags depthNeeded = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        bool depthSupported = false;
        for (VkFormat format : depthCandidates) {
            VkFormatProperties depthProperties{};
            vkGetPhysicalDeviceFormatProperties(device, format, &depthProperties);
            depthSupported = depthSupported || ((depthProperties.optimalTilingFeatures & depthNeeded) == depthNeeded);
        }
        return depthSupported;
    }

    void pickPhysicalDevice() {
        std::uint32_t count = 0;
        checkVk(vkEnumeratePhysicalDevices(instance_, &count, nullptr), "vkEnumeratePhysicalDevices");
        if (count == 0) throw std::runtime_error("No Vulkan-capable GPU or software device was found.");
        std::vector<VkPhysicalDevice> devices(count);
        checkVk(vkEnumeratePhysicalDevices(instance_, &count, devices.data()), "vkEnumeratePhysicalDevices");

        for (VkPhysicalDevice candidate : devices) {
            if (isDeviceSuitable(candidate)) {
                physicalDevice_ = candidate;
                queueFamilies_ = findQueueFamilies(candidate);
                break;
            }
        }
        if (physicalDevice_ == VK_NULL_HANDLE) throw std::runtime_error("No device supports graphics, presentation, swapchains and the required HDR render targets.");

        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physicalDevice_, &properties);
        std::cout << "Vulkan device: " << properties.deviceName << " (API "
                  << VK_VERSION_MAJOR(properties.apiVersion) << '.' << VK_VERSION_MINOR(properties.apiVersion) << ")\n";
    }

    void createLogicalDevice() {
        std::set<std::uint32_t> uniqueFamilies{queueFamilies_.graphics.value(), queueFamilies_.present.value()};
        if (queueFamilies_.asyncCompute.has_value()) uniqueFamilies.insert(queueFamilies_.asyncCompute.value());
        const float priority = 1.0f;
        std::vector<VkDeviceQueueCreateInfo> queueInfos;
        for (std::uint32_t family : uniqueFamilies) {
            VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
            queueInfo.queueFamilyIndex = family;
            queueInfo.queueCount = 1;
            queueInfo.pQueuePriorities = &priority;
            queueInfos.push_back(queueInfo);
        }

        VkPhysicalDeviceProperties devProps{};
        vkGetPhysicalDeviceProperties(physicalDevice_, &devProps);
        const bool gpuIs13 = (devProps.apiVersion >= VK_API_VERSION_1_3);

        VkPhysicalDeviceVulkan13Features avail13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceVulkan12Features avail12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        avail12.pNext = gpuIs13 ? &avail13 : nullptr;
        VkPhysicalDeviceFeatures2 availFeat2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        availFeat2.pNext = &avail12;
        if (vkGetPhysicalDeviceFeatures2) vkGetPhysicalDeviceFeatures2(physicalDevice_, &availFeat2);

        VkPhysicalDeviceVulkan13Features enable13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        enable13.dynamicRendering = avail13.dynamicRendering;
        enable13.synchronization2 = avail13.synchronization2;

        VkPhysicalDeviceVulkan12Features enable12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        enable12.pNext = gpuIs13 ? &enable13 : nullptr;
        enable12.descriptorIndexing = avail12.descriptorIndexing;
        enable12.shaderSampledImageArrayNonUniformIndexing = avail12.shaderSampledImageArrayNonUniformIndexing;
        enable12.descriptorBindingPartiallyBound = avail12.descriptorBindingPartiallyBound;
        enable12.descriptorBindingSampledImageUpdateAfterBind = avail12.descriptorBindingSampledImageUpdateAfterBind;
        enable12.descriptorBindingStorageImageUpdateAfterBind = avail12.descriptorBindingStorageImageUpdateAfterBind;
        enable12.descriptorBindingStorageBufferUpdateAfterBind = avail12.descriptorBindingStorageBufferUpdateAfterBind;
        enable12.descriptorBindingVariableDescriptorCount = avail12.descriptorBindingVariableDescriptorCount;
        enable12.runtimeDescriptorArray = avail12.runtimeDescriptorArray;
        enable12.drawIndirectCount = avail12.drawIndirectCount;
        enable12.bufferDeviceAddress = avail12.bufferDeviceAddress;
        enable12.timelineSemaphore = avail12.timelineSemaphore;

        bindlessIndexingActive_ = (enable12.descriptorIndexing == VK_TRUE) &&
                                  (enable12.descriptorBindingPartiallyBound == VK_TRUE) &&
                                  (enable12.descriptorBindingSampledImageUpdateAfterBind == VK_TRUE);
        timelineSemaphoreActive_ = (enable12.timelineSemaphore == VK_TRUE);

        VkPhysicalDeviceFeatures features{};
        // Block-compressed (BC1/BC3/BC5/BC7) sampler access is an optional core feature: ask for
        // it only when the adapter reports it, and remember the answer so .sakutex uploads can
        // fail with a clear message instead of creating an invalid image.
        features.textureCompressionBC = availFeat2.features.textureCompressionBC;
        bcTextureSupport_ = (features.textureCompressionBC == VK_TRUE);
        const char* extensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        VkDeviceCreateInfo createInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        createInfo.pNext = &enable12;
        createInfo.queueCreateInfoCount = static_cast<std::uint32_t>(queueInfos.size());
        createInfo.pQueueCreateInfos = queueInfos.data();
        createInfo.pEnabledFeatures = &features;
        createInfo.enabledExtensionCount = 1;
        createInfo.ppEnabledExtensionNames = extensions;
        checkVk(vkCreateDevice(physicalDevice_, &createInfo, nullptr, &device_), "vkCreateDevice");
        volkLoadDevice(device_);

        gpuMemory_ = std::make_unique<sakura::vulkan::GpuMemoryAllocator>();
        if (!gpuMemory_->initialize(instance_, physicalDevice_, device_, VK_API_VERSION_1_3)) {
            throw std::runtime_error("VulkanMemoryAllocator initialization failed.");
        }
        // Load any pre-baked .sakutex files (assets/textures/compressed/*.sakutex). Missing
        // directory is not an error: the engine ships without baked textures.
        if (bcTextureSupport_) {
            std::error_code dirEc;
            const std::filesystem::path dir = "assets/textures/compressed";
            if (std::filesystem::exists(dir, dirEc)) {
                for (const auto& entry : std::filesystem::directory_iterator(dir, dirEc)) {
                    if (!entry.is_regular_file() || entry.path().extension() != ".sakutex") continue;
                    TextureResource texture{};
                    std::string uploadError;
                    if (uploadCompressedTexture(entry.path().string(), texture, uploadError)) {
                        compressedTextures_.push_back(texture);
                    } else {
                        std::cerr << "[SakuraEngine Vulkan] .sakutex rejected (" << entry.path().string()
                                  << "): " << uploadError << '\n';
                    }
                }
            }
        }

        std::cout << "[SakuraEngine Vulkan 1.3] GPU memory backend: " << gpuMemory_->statusLine() << '\n';

        vkGetDeviceQueue(device_, queueFamilies_.graphics.value(), 0, &graphicsQueue_);
        vkGetDeviceQueue(device_, queueFamilies_.present.value(), 0, &presentQueue_);
        if (queueFamilies_.asyncCompute.has_value()) {
            vkGetDeviceQueue(device_, queueFamilies_.asyncCompute.value(), 0, &asyncComputeQueue_);
        }

        if (timelineSemaphoreActive_) {
            VkSemaphoreTypeCreateInfo timelineType{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
            timelineType.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
            timelineType.initialValue = 0;
            VkSemaphoreCreateInfo semInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            semInfo.pNext = &timelineType;
            checkVk(vkCreateSemaphore(device_, &semInfo, nullptr, &asyncComputeTimeline_), "vkCreateSemaphore(timeline)");
        }

        if (bindlessIndexingActive_) {
            vk13::BindlessDescriptorLayoutPlan bindlessPlan{};
            bindlessPlan.configure();
            checkVk(vkCreateDescriptorSetLayout(device_, &bindlessPlan.layoutInfo, nullptr, &bindlessSetLayout_),
                    "vkCreateDescriptorSetLayout(bindless)");
        }

        // Load or create persistent VkPipelineCache via PipelineStateCache
        std::array<std::uint8_t, VK_UUID_SIZE> devUuid{};
        std::memcpy(devUuid.data(), devProps.pipelineCacheUUID, VK_UUID_SIZE);
        vk13::PipelineStateCache diskPsoCache{};
        diskPsoCache.setHardwareIdentity(devProps.vendorID, devProps.deviceID, devUuid);
        diskPsoCache.loadFromFile("build/cache/sakura_vk13_pipeline.cache");

        VkPipelineCacheCreateInfo cacheInfo{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
        cacheInfo.initialDataSize = diskPsoCache.driverPipelineCacheBlob().size();
        cacheInfo.pInitialData = cacheInfo.initialDataSize > 0 ? diskPsoCache.driverPipelineCacheBlob().data() : nullptr;
        checkVk(vkCreatePipelineCache(device_, &cacheInfo, nullptr, &pipelineCache_), "vkCreatePipelineCache");
    }

    VkSurfaceFormatKHR chooseSurfaceFormat(const std::vector<VkSurfaceFormatKHR>& formats) {
        if (formats.size() == 1 && formats.front().format == VK_FORMAT_UNDEFINED) {
            hdr10SwapchainActive_ = false;
            return {VK_FORMAT_B8G8R8A8_SRGB, formats.front().colorSpace};
        }
        return vk13::Vulkan13RHI::selectSwapchainFormat(formats, hdr10SwapchainRequested_, &hdr10SwapchainActive_);
    }

    VkPresentModeKHR choosePresentMode(const std::vector<VkPresentModeKHR>& modes) const {
        if (std::find(modes.begin(), modes.end(), VK_PRESENT_MODE_MAILBOX_KHR) != modes.end()) return VK_PRESENT_MODE_MAILBOX_KHR;
        return VK_PRESENT_MODE_FIFO_KHR;
    }

    VkExtent2D chooseExtent(const VkSurfaceCapabilitiesKHR& capabilities) const {
        if (capabilities.currentExtent.width != std::numeric_limits<std::uint32_t>::max()) return capabilities.currentExtent;
        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(window_, &width, &height);
        VkExtent2D extent{static_cast<std::uint32_t>(std::max(width, 1)), static_cast<std::uint32_t>(std::max(height, 1))};
        extent.width = std::clamp(extent.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
        extent.height = std::clamp(extent.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
        return extent;
    }

    void createSwapchain() {
        VkSurfaceCapabilitiesKHR capabilities{};
        checkVk(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice_, surface_, &capabilities), "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
        if ((capabilities.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) == 0) {
            throw std::runtime_error("The window surface cannot be used as a color attachment.");
        }
        std::uint32_t formatCount = 0;
        checkVk(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &formatCount, nullptr), "vkGetPhysicalDeviceSurfaceFormatsKHR");
        std::vector<VkSurfaceFormatKHR> formats(formatCount);
        checkVk(vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &formatCount, formats.data()), "vkGetPhysicalDeviceSurfaceFormatsKHR");
        std::uint32_t modeCount = 0;
        checkVk(vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice_, surface_, &modeCount, nullptr), "vkGetPhysicalDeviceSurfacePresentModesKHR");
        std::vector<VkPresentModeKHR> modes(modeCount);
        checkVk(vkGetPhysicalDeviceSurfacePresentModesKHR(physicalDevice_, surface_, &modeCount, modes.data()), "vkGetPhysicalDeviceSurfacePresentModesKHR");

        const VkSurfaceFormatKHR surfaceFormat = chooseSurfaceFormat(formats);
        swapchainFormat_ = surfaceFormat.format;
        swapchainColorSpace_ = surfaceFormat.colorSpace;
        swapchainExtent_ = chooseExtent(capabilities);
        std::uint32_t imageCount = capabilities.minImageCount + 1;
        if (capabilities.maxImageCount > 0) imageCount = std::min(imageCount, capabilities.maxImageCount);

        VkSwapchainCreateInfoKHR createInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        createInfo.surface = surface_;
        createInfo.minImageCount = imageCount;
        createInfo.imageFormat = swapchainFormat_;
        createInfo.imageColorSpace = swapchainColorSpace_;
        createInfo.imageExtent = swapchainExtent_;
        createInfo.imageArrayLayers = 1;
        createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        const std::uint32_t familyIndices[] = {queueFamilies_.graphics.value(), queueFamilies_.present.value()};
        if (queueFamilies_.graphics != queueFamilies_.present) {
            createInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
            createInfo.queueFamilyIndexCount = 2;
            createInfo.pQueueFamilyIndices = familyIndices;
        } else {
            createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        }
        createInfo.preTransform = capabilities.currentTransform;
        if (capabilities.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) {
            createInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        } else {
            constexpr std::array<VkCompositeAlphaFlagBitsKHR, 4> alphaModes{
                VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
                VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
                VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR};
            bool selected = false;
            for (auto mode : alphaModes) {
                if (capabilities.supportedCompositeAlpha & mode) {
                    createInfo.compositeAlpha = mode;
                    selected = true;
                    break;
                }
            }
            if (!selected) throw std::runtime_error("Surface reports no supported composite-alpha mode.");
        }
        createInfo.presentMode = choosePresentMode(modes);
        createInfo.clipped = VK_TRUE;
        createInfo.oldSwapchain = VK_NULL_HANDLE;
        checkVk(vkCreateSwapchainKHR(device_, &createInfo, nullptr, &swapchain_), "vkCreateSwapchainKHR");
        checkVk(vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, nullptr), "vkGetSwapchainImagesKHR");
        swapchainImages_.resize(imageCount);
        checkVk(vkGetSwapchainImagesKHR(device_, swapchain_, &imageCount, swapchainImages_.data()), "vkGetSwapchainImagesKHR");
        std::cout << "Swapchain: " << swapchainExtent_.width << 'x' << swapchainExtent_.height << " / " << imageCount << " images\n";
    }

    void createSwapchainImageViews() {
        swapchainImageViews_.resize(swapchainImages_.size(), VK_NULL_HANDLE);
        for (std::size_t i = 0; i < swapchainImages_.size(); ++i) {
            VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            viewInfo.image = swapchainImages_[i];
            viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
            viewInfo.format = swapchainFormat_;
            viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            viewInfo.subresourceRange.baseMipLevel = 0;
            viewInfo.subresourceRange.levelCount = 1;
            viewInfo.subresourceRange.baseArrayLayer = 0;
            viewInfo.subresourceRange.layerCount = 1;
            checkVk(vkCreateImageView(device_, &viewInfo, nullptr, &swapchainImageViews_[i]), "vkCreateImageView(swapchain)");
        }
    }

    void createCommandPool() {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.queueFamilyIndex = queueFamilies_.graphics.value();
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT | VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        checkVk(vkCreateCommandPool(device_, &poolInfo, nullptr, &commandPool_), "vkCreateCommandPool");
    }

    void chooseRenderFormats() {
        constexpr std::array<VkFormat, 2> hdrCandidates{VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT};
        for (VkFormat candidate : hdrCandidates) {
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(physicalDevice_, candidate, &properties);
            constexpr VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
                VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
            if ((properties.optimalTilingFeatures & needed) == needed) {
                hdrFormat_ = candidate;
                break;
            }
        }
        if (hdrFormat_ == VK_FORMAT_UNDEFINED) throw std::runtime_error("No sampled HDR color-attachment format is supported.");

        constexpr std::array<VkFormat, 3> depthCandidates{
            VK_FORMAT_D32_SFLOAT, VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D16_UNORM};
        for (VkFormat candidate : depthCandidates) {
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(physicalDevice_, candidate, &properties);
            const VkFormatFeatureFlags required = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
            if ((properties.optimalTilingFeatures & required) == required) {
                depthFormat_ = candidate;
                break;
            }
        }
        if (depthFormat_ == VK_FORMAT_UNDEFINED) throw std::runtime_error("No depth attachment format is supported.");
        std::cout << "HDR format: " << static_cast<int>(hdrFormat_) << ", depth format: " << static_cast<int>(depthFormat_) << '\n';
    }

    std::uint32_t findMemoryType(std::uint32_t typeFilter, VkMemoryPropertyFlags properties) const {
        VkPhysicalDeviceMemoryProperties memoryProperties{};
        vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memoryProperties);
        for (std::uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i) {
            if ((typeFilter & (1u << i)) && (memoryProperties.memoryTypes[i].propertyFlags & properties) == properties) return i;
        }
        throw std::runtime_error("Could not find a Vulkan memory type with the requested properties.");
    }

    BufferResource createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties,
                                const char* label = "buffer") {
        BufferResource result;
        const bool hostVisible = (properties & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0;
        result.hostVisible = hostVisible;
        // VMA owns the memory: it sub-allocates from large blocks, picks the memory type
        // from the usage flags, and keeps host-visible staging buffers coherent.
        result.allocation = gpuMemory_->createBuffer(size, usage, hostVisible, label);
        result.buffer = result.allocation.buffer;
        result.size = result.allocation.size;
        return result;
    }

    void writeBuffer(const BufferResource& buffer, const void* source, VkDeviceSize bytes) {
        if (bytes > buffer.size) throw std::runtime_error("CPU write exceeds Vulkan buffer allocation.");
        gpuMemory_->writeBuffer(buffer.allocation, source, bytes);
    }

    void destroyBuffer(BufferResource& buffer) noexcept {
        if (gpuMemory_ != nullptr) gpuMemory_->destroyBuffer(buffer.allocation);
        buffer = {};
    }

    ImageResource createImage(std::uint32_t width, std::uint32_t height, VkFormat format,
                              VkImageUsageFlags usage, VkImageAspectFlags aspect, const char* label = "image") {
        ImageResource result;
        result.format = format;
        VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.extent = {width, height, 1};
        imageInfo.mipLevels = 1;
        imageInfo.arrayLayers = 1;
        imageInfo.format = format;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        imageInfo.usage = usage;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        result.allocation = gpuMemory_->createImage(imageInfo, true, label);
        result.image = result.allocation.image;

        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = result.image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format;
        viewInfo.subresourceRange.aspectMask = aspect;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;
        checkVk(vkCreateImageView(device_, &viewInfo, nullptr, &result.view), "vkCreateImageView(image)");
        return result;
    }

    // Same as createImage() but for a full mip chain (used by block-compressed textures).
    ImageResource createImageWithMips(std::uint32_t width, std::uint32_t height, std::uint32_t mipLevels,
                                      VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect,
                                      const char* label = "mipped image") {
        ImageResource result;
        result.format = format;
        VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        imageInfo.imageType = VK_IMAGE_TYPE_2D;
        imageInfo.extent = {width, height, 1};
        imageInfo.mipLevels = std::max(1u, mipLevels);
        imageInfo.arrayLayers = 1;
        imageInfo.format = format;
        imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        imageInfo.usage = usage;
        imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
        imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        result.allocation = gpuMemory_->createImage(imageInfo, true, label);
        result.image = result.allocation.image;

        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = result.image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format;
        viewInfo.subresourceRange.aspectMask = aspect;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = imageInfo.mipLevels;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;
        checkVk(vkCreateImageView(device_, &viewInfo, nullptr, &result.view), "vkCreateImageView(mipped image)");
        return result;
    }

    static VkFormat vkFormatForGpuTexture(sakura::GpuTextureFormat format, bool srgb) {
        switch (format) {
        case sakura::GpuTextureFormat::Bc1Unorm:   return srgb ? VK_FORMAT_BC1_RGBA_SRGB_BLOCK : VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
        case sakura::GpuTextureFormat::Bc3Unorm:   return srgb ? VK_FORMAT_BC3_SRGB_BLOCK : VK_FORMAT_BC3_UNORM_BLOCK;
        case sakura::GpuTextureFormat::Bc5Unorm:   return VK_FORMAT_BC5_UNORM_BLOCK;
        case sakura::GpuTextureFormat::Bc7Unorm:   return srgb ? VK_FORMAT_BC7_SRGB_BLOCK : VK_FORMAT_BC7_UNORM_BLOCK;
        case sakura::GpuTextureFormat::Rgba8Unorm:
        default:                                   return srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
        }
    }

    // Uploads a `.sakutex` (BC7/BC1/BC3/BC5/RGBA8 + full mip chain) straight into a mipmapped
    // image: one staging buffer holds every level, each level is one VkBufferImageCopy. The
    // destination format comes from TextureUpload's plan, so an adapter without
    // textureCompressionBC fails here with a readable message instead of at draw time.
    bool uploadCompressedTexture(const std::string& sakutexPath, TextureResource& outTexture,
                                 std::string& error) {
        sakura::ImportedTexture imported{};
        if (!sakura::TextureImporter::loadFromFile(sakutexPath, imported, error)) return false;
        const sakura::TextureUploadPlan plan = sakura::planTextureUpload(imported);
        if (!plan.valid) {
            error = "texture upload plan rejected the asset: " + plan.error;
            return false;
        }
        if (plan.requiresTextureCompressionBC && !bcTextureSupport_) {
            error = "adapter does not expose textureCompressionBC, cannot sample " +
                    std::string(sakura::gpuTextureFormatVulkanName(plan.format));
            return false;
        }

        // sRGB is the right choice for albedo/UI colour, UNORM for normal/data maps.
        const bool srgb = (imported.format != sakura::TextureFormat::Bc5);
        const VkFormat vkFormat = vkFormatForGpuTexture(plan.format, srgb);

        BufferResource staging{};
        staging.allocation = gpuMemory_->createBuffer(static_cast<std::uint64_t>(plan.totalBytes),
                                                      VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true,
                                                      "texture staging");
        staging.buffer = staging.allocation.buffer;
        staging.size = static_cast<VkDeviceSize>(plan.totalBytes);
        staging.hostVisible = true;
        gpuMemory_->writeBuffer(staging.allocation, imported.payload.data(), plan.totalBytes);

        outTexture = {};
        outTexture.image = createImageWithMips(plan.width, plan.height, plan.mipLevels, vkFormat,
                                               VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                               VK_IMAGE_ASPECT_COLOR_BIT, "sakutex");
        immediateSubmit([&](VkCommandBuffer commandBuffer) {
            VkImageMemoryBarrier toDst{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            toDst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            toDst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            toDst.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toDst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toDst.image = outTexture.image.image;
            toDst.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            toDst.subresourceRange.baseMipLevel = 0;
            toDst.subresourceRange.levelCount = plan.mipLevels;
            toDst.subresourceRange.layerCount = 1;
            toDst.srcAccessMask = 0;
            toDst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toDst);

            std::vector<VkBufferImageCopy> regions;
            regions.reserve(plan.levels.size());
            for (const sakura::TextureMipRange& level : plan.levels) {
                VkBufferImageCopy region{};
                region.bufferOffset = level.bufferOffset;
                // Block-compressed rows are tightly packed, so row/image strides stay 0.
                region.bufferRowLength = 0;
                region.bufferImageHeight = 0;
                region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                region.imageSubresource.mipLevel = level.level;
                region.imageSubresource.baseArrayLayer = 0;
                region.imageSubresource.layerCount = 1;
                region.imageOffset = {0, 0, 0};
                region.imageExtent = {level.width, level.height, 1};
                regions.push_back(region);
            }
            vkCmdCopyBufferToImage(commandBuffer, staging.buffer, outTexture.image.image,
                                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   static_cast<std::uint32_t>(regions.size()), regions.data());

            VkImageMemoryBarrier toSampled{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            toSampled.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            toSampled.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            toSampled.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toSampled.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toSampled.image = outTexture.image.image;
            toSampled.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            toSampled.subresourceRange.baseMipLevel = 0;
            toSampled.subresourceRange.levelCount = plan.mipLevels;
            toSampled.subresourceRange.layerCount = 1;
            toSampled.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            toSampled.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                                 &toSampled);
        });
        destroyBuffer(staging);
        outTexture.sampler = createColorSampler(VK_SAMPLER_ADDRESS_MODE_REPEAT);

        std::cout << "[SakuraEngine Vulkan] GPU texture: " << plan.describe() << " <- " << sakutexPath << '\n';
        return true;
    }

    void destroyImage(ImageResource& image) noexcept {
        if (device_ != VK_NULL_HANDLE && image.view != VK_NULL_HANDLE) vkDestroyImageView(device_, image.view, nullptr);
        if (gpuMemory_ != nullptr) gpuMemory_->destroyImage(image.allocation);
        image = {};
    }

    template <typename Recorder>
    void immediateSubmit(Recorder&& recorder) {
        VkCommandBuffer commandBuffer = VK_NULL_HANDLE;
        VkCommandBufferAllocateInfo allocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocation.commandPool = commandPool_;
        allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocation.commandBufferCount = 1;
        checkVk(vkAllocateCommandBuffers(device_, &allocation, &commandBuffer), "vkAllocateCommandBuffers(immediate)");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        checkVk(vkBeginCommandBuffer(commandBuffer, &begin), "vkBeginCommandBuffer(immediate)");
        recorder(commandBuffer);
        checkVk(vkEndCommandBuffer(commandBuffer), "vkEndCommandBuffer(immediate)");
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &commandBuffer;
        checkVk(vkQueueSubmit(graphicsQueue_, 1, &submit, VK_NULL_HANDLE), "vkQueueSubmit(immediate)");
        checkVk(vkQueueWaitIdle(graphicsQueue_), "vkQueueWaitIdle(immediate)");
        vkFreeCommandBuffers(device_, commandPool_, 1, &commandBuffer);
    }

    void cmdImageBarrier(VkCommandBuffer commandBuffer, VkImage image, VkImageAspectFlags aspect,
                         VkImageLayout oldLayout, VkImageLayout newLayout,
                         VkPipelineStageFlags srcStage, VkPipelineStageFlags dstStage,
                         VkAccessFlags srcAccess, VkAccessFlags dstAccess) const {
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.oldLayout = oldLayout;
        barrier.newLayout = newLayout;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = image;
        barrier.subresourceRange.aspectMask = aspect;
        barrier.subresourceRange.baseMipLevel = 0;
        barrier.subresourceRange.levelCount = 1;
        barrier.subresourceRange.baseArrayLayer = 0;
        barrier.subresourceRange.layerCount = 1;
        barrier.srcAccessMask = srcAccess;
        barrier.dstAccessMask = dstAccess;
        vkCmdPipelineBarrier(commandBuffer, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    }

    void initializeImageLayout(ImageResource& image, VkImageLayout newLayout,
                               VkPipelineStageFlags dstStage, VkAccessFlags dstAccess,
                               VkImageAspectFlags aspect) {
        immediateSubmit([&](VkCommandBuffer commandBuffer) {
            cmdImageBarrier(commandBuffer, image.image, aspect, VK_IMAGE_LAYOUT_UNDEFINED, newLayout,
                            VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, dstStage, 0, dstAccess);
        });
    }

    void createOffscreenTargets(bool createShadow) {
        if (createShadow) {
            shadowMap_ = createImage(kShadowMapSize, kShadowMapSize, depthFormat_,
                VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                VK_IMAGE_ASPECT_DEPTH_BIT);
            initializeImageLayout(shadowMap_, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
            VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            samplerInfo.magFilter = VK_FILTER_NEAREST;
            samplerInfo.minFilter = VK_FILTER_NEAREST;
            samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
            samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
            samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
            samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
            samplerInfo.mipLodBias = 0.0f;
            samplerInfo.anisotropyEnable = VK_FALSE;
            samplerInfo.compareEnable = VK_FALSE;
            samplerInfo.minLod = 0.0f;
            samplerInfo.maxLod = 0.0f;
            samplerInfo.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
            checkVk(vkCreateSampler(device_, &samplerInfo, nullptr, &shadowSampler_), "vkCreateSampler(shadow)");
        }

        hdrScene_ = createImage(swapchainExtent_.width, swapchainExtent_.height, hdrFormat_,
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        hdrGBuffer_ = createImage(swapchainExtent_.width, swapchainExtent_.height, hdrFormat_,
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        sceneDepth_ = createImage(swapchainExtent_.width, swapchainExtent_.height, depthFormat_,
            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
        initializeImageLayout(hdrScene_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        initializeImageLayout(hdrGBuffer_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        initializeImageLayout(sceneDepth_, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
            VK_IMAGE_ASPECT_DEPTH_BIT);
    }

    void createRenderPasses() {
        VkAttachmentDescription shadowAttachment{};
        shadowAttachment.format = depthFormat_;
        shadowAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
        shadowAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        shadowAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        shadowAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        shadowAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        shadowAttachment.initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        shadowAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        VkAttachmentReference shadowDepthRef{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription shadowSubpass{};
        shadowSubpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        shadowSubpass.pDepthStencilAttachment = &shadowDepthRef;
        std::array<VkSubpassDependency, 2> shadowDependencies{};
        shadowDependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        shadowDependencies[0].dstSubpass = 0;
        shadowDependencies[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        shadowDependencies[0].dstStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        shadowDependencies[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
        shadowDependencies[0].dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        shadowDependencies[1].srcSubpass = 0;
        shadowDependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        shadowDependencies[1].srcStageMask = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        shadowDependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        shadowDependencies[1].srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        shadowDependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo shadowInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        shadowInfo.attachmentCount = 1;
        shadowInfo.pAttachments = &shadowAttachment;
        shadowInfo.subpassCount = 1;
        shadowInfo.pSubpasses = &shadowSubpass;
        shadowInfo.dependencyCount = static_cast<std::uint32_t>(shadowDependencies.size());
        shadowInfo.pDependencies = shadowDependencies.data();
        checkVk(vkCreateRenderPass(device_, &shadowInfo, nullptr, &shadowRenderPass_), "vkCreateRenderPass(shadow)");

        std::array<VkAttachmentDescription, 3> sceneAttachments{};
        for (std::size_t i = 0; i < 2; ++i) {
            sceneAttachments[i].format = hdrFormat_;
            sceneAttachments[i].samples = VK_SAMPLE_COUNT_1_BIT;
            sceneAttachments[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            sceneAttachments[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            sceneAttachments[i].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            sceneAttachments[i].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            sceneAttachments[i].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            sceneAttachments[i].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        sceneAttachments[2].format = depthFormat_;
        sceneAttachments[2].samples = VK_SAMPLE_COUNT_1_BIT;
        sceneAttachments[2].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        sceneAttachments[2].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        sceneAttachments[2].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        sceneAttachments[2].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        sceneAttachments[2].initialLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        sceneAttachments[2].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        std::array<VkAttachmentReference, 2> sceneColorRefs{{
            {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL},
            {1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}}};
        VkAttachmentReference sceneDepthRef{2, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sceneSubpass{};
        sceneSubpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sceneSubpass.colorAttachmentCount = static_cast<std::uint32_t>(sceneColorRefs.size());
        sceneSubpass.pColorAttachments = sceneColorRefs.data();
        sceneSubpass.pDepthStencilAttachment = &sceneDepthRef;
        std::array<VkSubpassDependency, 2> sceneDependencies{};
        sceneDependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        sceneDependencies[0].dstSubpass = 0;
        sceneDependencies[0].srcStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        sceneDependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        sceneDependencies[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        sceneDependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        sceneDependencies[1].srcSubpass = 0;
        sceneDependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        sceneDependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        sceneDependencies[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        sceneDependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        sceneDependencies[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo sceneInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        sceneInfo.attachmentCount = static_cast<std::uint32_t>(sceneAttachments.size());
        sceneInfo.pAttachments = sceneAttachments.data();
        sceneInfo.subpassCount = 1;
        sceneInfo.pSubpasses = &sceneSubpass;
        sceneInfo.dependencyCount = static_cast<std::uint32_t>(sceneDependencies.size());
        sceneInfo.pDependencies = sceneDependencies.data();
        checkVk(vkCreateRenderPass(device_, &sceneInfo, nullptr, &sceneRenderPass_), "vkCreateRenderPass(scene)");

        // Second billboard pass: one colour attachment (the HDR scene, loaded), no depth. Loading the
        // colour is what makes it a second pass rather than a second guess.
        VkAttachmentDescription softAttachment{};
        softAttachment.format = hdrFormat_;
        softAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
        softAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        softAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        softAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        softAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        softAttachment.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        softAttachment.finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        VkAttachmentReference softColour{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription softSubpass{};
        softSubpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        softSubpass.colorAttachmentCount = 1;
        softSubpass.pColorAttachments = &softColour;
        VkSubpassDependency softDep{};
        softDep.srcSubpass = VK_SUBPASS_EXTERNAL;
        softDep.dstSubpass = 0;
        softDep.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        softDep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        softDep.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
        softDep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
        VkRenderPassCreateInfo softInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        softInfo.attachmentCount = 1;
        softInfo.pAttachments = &softAttachment;
        softInfo.subpassCount = 1;
        softInfo.pSubpasses = &softSubpass;
        softInfo.dependencyCount = 1;
        softInfo.pDependencies = &softDep;
        checkVk(vkCreateRenderPass(device_, &softInfo, nullptr, &softRenderPass_), "vkCreateRenderPass(softBillboard)");

        VkAttachmentDescription postAttachment{};
        postAttachment.format = swapchainFormat_;
        postAttachment.samples = VK_SAMPLE_COUNT_1_BIT;
        postAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        postAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        postAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        postAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        postAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        postAttachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        VkAttachmentReference postColorRef{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription postSubpass{};
        postSubpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        postSubpass.colorAttachmentCount = 1;
        postSubpass.pColorAttachments = &postColorRef;
        std::array<VkSubpassDependency, 2> postDependencies{};
        postDependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
        postDependencies[0].dstSubpass = 0;
        postDependencies[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        postDependencies[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        postDependencies[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        postDependencies[1].srcSubpass = 0;
        postDependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
        postDependencies[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        postDependencies[1].dstStageMask = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
        postDependencies[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo postInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        postInfo.attachmentCount = 1;
        postInfo.pAttachments = &postAttachment;
        postInfo.subpassCount = 1;
        postInfo.pSubpasses = &postSubpass;
        postInfo.dependencyCount = static_cast<std::uint32_t>(postDependencies.size());
        postInfo.pDependencies = postDependencies.data();
        checkVk(vkCreateRenderPass(device_, &postInfo, nullptr, &postRenderPass_), "vkCreateRenderPass(post)");
    }

    void createDescriptorSetLayouts() {
        std::array<VkDescriptorSetLayoutBinding, 7> sceneBindings{};
        sceneBindings[0].binding = 0;
        sceneBindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        sceneBindings[0].descriptorCount = 1;
        sceneBindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        // 1 = sun shadow, 2 = studio matcap, 3 = studio noise, 4 = virtual-texture resolve,
        // 5 = environment radiance (prefiltered mips), 6 = environment irradiance.
        for (std::uint32_t binding = 1; binding <= 6; ++binding) {
            sceneBindings[binding].binding = binding;
            sceneBindings[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            sceneBindings[binding].descriptorCount = 1;
            sceneBindings[binding].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        VkDescriptorSetLayoutCreateInfo sceneInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        sceneInfo.bindingCount = static_cast<std::uint32_t>(sceneBindings.size());
        sceneInfo.pBindings = sceneBindings.data();
        checkVk(vkCreateDescriptorSetLayout(device_, &sceneInfo, nullptr, &sceneSetLayout_), "vkCreateDescriptorSetLayout(scene)");

        std::array<VkDescriptorSetLayoutBinding, 3> skinBindings{};
        for (std::uint32_t i = 0; i < skinBindings.size(); ++i) {
            skinBindings[i].binding = i;
            skinBindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            skinBindings[i].descriptorCount = 1;
            skinBindings[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
        }
        VkDescriptorSetLayoutCreateInfo skinInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        skinInfo.bindingCount = static_cast<std::uint32_t>(skinBindings.size());
        skinInfo.pBindings = skinBindings.data();
        checkVk(vkCreateDescriptorSetLayout(device_, &skinInfo, nullptr, &skinSetLayout_), "vkCreateDescriptorSetLayout(skin)");

        std::array<VkDescriptorSetLayoutBinding, 9> materialBindings{};
        materialBindings[0].binding = 0;
        materialBindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        materialBindings[0].descriptorCount = 1;
        materialBindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        // 1 base colour, 2 shade, 3 normal, 4 emissive, 5 rim, 6 matcap, 7 baked lightmap,
        // 8 roughness (r) + ambient occlusion (g).
        for (std::uint32_t binding = 1; binding <= 8; ++binding) {
            materialBindings[binding].binding = binding;
            materialBindings[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            materialBindings[binding].descriptorCount = 1;
            materialBindings[binding].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        VkDescriptorSetLayoutCreateInfo materialInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        materialInfo.bindingCount = static_cast<std::uint32_t>(materialBindings.size());
        materialInfo.pBindings = materialBindings.data();
        checkVk(vkCreateDescriptorSetLayout(device_, &materialInfo, nullptr, &materialSetLayout_), "vkCreateDescriptorSetLayout(material)");

        std::array<VkDescriptorSetLayoutBinding, 6> postBindings{};
        postBindings[0].binding = 0;
        postBindings[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        postBindings[0].descriptorCount = 1;
        postBindings[0].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        postBindings[1] = postBindings[0];
        postBindings[1].binding = 1;
        postBindings[2].binding = 2;
        postBindings[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        postBindings[2].descriptorCount = 1;
        postBindings[2].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        postBindings[3] = postBindings[0];
        postBindings[3].binding = 3;   // sun shadow map, for the light-shaft march
        postBindings[4].binding = 4;
        postBindings[4].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        postBindings[4].descriptorCount = 1;
        postBindings[4].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;   // projected decals
        postBindings[5].binding = 5;
        postBindings[5].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        postBindings[5].descriptorCount = 1;
        postBindings[5].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;   // environment radiance (SSR fallback)
        VkDescriptorSetLayoutCreateInfo postInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        postInfo.bindingCount = static_cast<std::uint32_t>(postBindings.size());
        postInfo.pBindings = postBindings.data();
        checkVk(vkCreateDescriptorSetLayout(device_, &postInfo, nullptr, &postSetLayout_), "vkCreateDescriptorSetLayout(post)");

        VkDescriptorSetLayoutBinding billboardBinding{};
        billboardBinding.binding = 1;
        billboardBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        billboardBinding.descriptorCount = 1;
        billboardBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo billboardInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        billboardInfo.bindingCount = 1;
        billboardInfo.pBindings = &billboardBinding;
        checkVk(vkCreateDescriptorSetLayout(device_, &billboardInfo, nullptr, &billboardSetLayout_), "vkCreateDescriptorSetLayout(billboard)");

        VkDescriptorSetLayoutBinding softBinding{};
        softBinding.binding = 0;
        softBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        softBinding.descriptorCount = 1;
        softBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;   // g-buffer depth, for the soft fade
        VkDescriptorSetLayoutCreateInfo softLayoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        softLayoutInfo.bindingCount = 1;
        softLayoutInfo.pBindings = &softBinding;
        checkVk(vkCreateDescriptorSetLayout(device_, &softLayoutInfo, nullptr, &softBillboardSetLayout_),
                "vkCreateDescriptorSetLayout(softBillboard)");

        VkDescriptorSetLayoutBinding rmlBinding{};
        rmlBinding.binding = 0;
        rmlBinding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        rmlBinding.descriptorCount = 1;
        rmlBinding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo rmlInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        rmlInfo.bindingCount = 1;
        rmlInfo.pBindings = &rmlBinding;
        checkVk(vkCreateDescriptorSetLayout(device_, &rmlInfo, nullptr, &rmlUiSetLayout_), "vkCreateDescriptorSetLayout(rmlUi)");
    }

    void createPipelineLayouts() {
        const std::array<VkDescriptorSetLayout, 3> modelLayouts{sceneSetLayout_, skinSetLayout_, materialSetLayout_};
        VkPushConstantRange modelPush{};
        modelPush.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        modelPush.offset = 0;
        modelPush.size = sizeof(DrawPushConstants);
        VkPipelineLayoutCreateInfo modelInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        modelInfo.setLayoutCount = static_cast<std::uint32_t>(modelLayouts.size());
        modelInfo.pSetLayouts = modelLayouts.data();
        modelInfo.pushConstantRangeCount = 1;
        modelInfo.pPushConstantRanges = &modelPush;
        checkVk(vkCreatePipelineLayout(device_, &modelInfo, nullptr, &modelPipelineLayout_), "vkCreatePipelineLayout(model)");

        VkPipelineLayoutCreateInfo sceneInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        sceneInfo.setLayoutCount = 1;
        sceneInfo.pSetLayouts = &sceneSetLayout_;
        checkVk(vkCreatePipelineLayout(device_, &sceneInfo, nullptr, &scenePipelineLayout_), "vkCreatePipelineLayout(scene)");


        const std::array<VkDescriptorSetLayout, 2> billboardLayouts{sceneSetLayout_, billboardSetLayout_};
        VkPushConstantRange billboardPush{};
        billboardPush.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        billboardPush.offset = 0;
        billboardPush.size = sizeof(BillboardPushConstants);
        VkPipelineLayoutCreateInfo billboardInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        billboardInfo.setLayoutCount = static_cast<std::uint32_t>(billboardLayouts.size());
        billboardInfo.pSetLayouts = billboardLayouts.data();
        billboardInfo.pushConstantRangeCount = 1;
        billboardInfo.pPushConstantRanges = &billboardPush;
        checkVk(vkCreatePipelineLayout(device_, &billboardInfo, nullptr, &billboardPipelineLayout_), "vkCreatePipelineLayout(billboard)");

        VkPushConstantRange postPush{};
        postPush.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        postPush.offset = 0;
        postPush.size = sizeof(PostParams);
        VkPipelineLayoutCreateInfo postLayoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        postLayoutInfo.setLayoutCount = 1;
        postLayoutInfo.pSetLayouts = &postSetLayout_;
        postLayoutInfo.pushConstantRangeCount = 1;
        postLayoutInfo.pPushConstantRanges = &postPush;
        checkVk(vkCreatePipelineLayout(device_, &postLayoutInfo, nullptr, &postPipelineLayout_), "vkCreatePipelineLayout(post)");

        VkPushConstantRange rmlPush{};
        rmlPush.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        rmlPush.offset = 0;
        rmlPush.size = sizeof(vk13::RmlUiVulkanPushConstants);
        VkPipelineLayoutCreateInfo rmlLayoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        rmlLayoutInfo.setLayoutCount = 1;
        rmlLayoutInfo.pSetLayouts = &rmlUiSetLayout_;
        rmlLayoutInfo.pushConstantRangeCount = 1;
        rmlLayoutInfo.pPushConstantRanges = &rmlPush;
        checkVk(vkCreatePipelineLayout(device_, &rmlLayoutInfo, nullptr, &rmlUiPipelineLayout_), "vkCreatePipelineLayout(rmlUi)");
    }

    void createDescriptorPool() {
        const std::array<VkDescriptorPoolSize, 3> poolSizes{{
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 64},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 256},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 16}}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = 64;
        poolInfo.poolSizeCount = static_cast<std::uint32_t>(poolSizes.size());
        poolInfo.pPoolSizes = poolSizes.data();
        checkVk(vkCreateDescriptorPool(device_, &poolInfo, nullptr, &descriptorPool_), "vkCreateDescriptorPool");
    }

    VkSampler createColorSampler(VkSamplerAddressMode addressMode) {
        VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        samplerInfo.magFilter = VK_FILTER_LINEAR;
        samplerInfo.minFilter = VK_FILTER_LINEAR;
        samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        samplerInfo.addressModeU = addressMode;
        samplerInfo.addressModeV = addressMode;
        samplerInfo.addressModeW = addressMode;
        samplerInfo.mipLodBias = 0.0f;
        samplerInfo.anisotropyEnable = VK_FALSE;
        samplerInfo.maxAnisotropy = 1.0f;
        samplerInfo.compareEnable = VK_FALSE;
        samplerInfo.minLod = 0.0f;
        samplerInfo.maxLod = 0.0f;
        samplerInfo.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
        samplerInfo.unnormalizedCoordinates = VK_FALSE;
        VkSampler sampler = VK_NULL_HANDLE;
        checkVk(vkCreateSampler(device_, &samplerInfo, nullptr, &sampler), "vkCreateSampler(color)");
        return sampler;
    }

    TextureResource createTexture(std::uint32_t width, std::uint32_t height,
                                  const std::vector<std::uint8_t>& rgba, VkFormat format,
                                  VkSamplerAddressMode addressMode = VK_SAMPLER_ADDRESS_MODE_REPEAT) {
        const VkDeviceSize byteCount = static_cast<VkDeviceSize>(width) * height * 4;
        if (rgba.size() != byteCount) throw std::runtime_error("Procedural texture byte count does not match its extent.");
        BufferResource staging = createBuffer(byteCount, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        writeBuffer(staging, rgba.data(), byteCount);
        TextureResource texture;
        texture.image = createImage(width, height, format,
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        immediateSubmit([&](VkCommandBuffer commandBuffer) {
            cmdImageBarrier(commandBuffer, texture.image.image, VK_IMAGE_ASPECT_COLOR_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                0, VK_ACCESS_TRANSFER_WRITE_BIT);
            VkBufferImageCopy region{};
            region.bufferOffset = 0;
            region.bufferRowLength = 0;
            region.bufferImageHeight = 0;
            region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            region.imageSubresource.mipLevel = 0;
            region.imageSubresource.baseArrayLayer = 0;
            region.imageSubresource.layerCount = 1;
            region.imageOffset = {0, 0, 0};
            region.imageExtent = {width, height, 1};
            vkCmdCopyBufferToImage(commandBuffer, staging.buffer, texture.image.image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            cmdImageBarrier(commandBuffer, texture.image.image, VK_IMAGE_ASPECT_COLOR_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
        });
        destroyBuffer(staging);
        texture.sampler = createColorSampler(addressMode);
        return texture;
    }

    static std::vector<std::uint8_t> makeMatcap(bool cool) {
        constexpr std::uint32_t size = 64;
        std::vector<std::uint8_t> pixels(size * size * 4);
        for (std::uint32_t y = 0; y < size; ++y) {
            for (std::uint32_t x = 0; x < size; ++x) {
                const float nx = (static_cast<float>(x) / (size - 1)) * 2.0f - 1.0f;
                const float ny = 1.0f - (static_cast<float>(y) / (size - 1)) * 2.0f;
                const float r2 = nx * nx + ny * ny;
                const float rim = std::max(0.0f, 1.0f - r2);
                const float hx = nx + 0.28f;
                const float hy = ny - 0.34f;
                const float highlight = std::exp(-(hx * hx + hy * hy) * 23.0f);
                const float warm = cool ? 0.0f : 1.0f;
                const float red = 0.14f + rim * (cool ? 0.12f : 0.24f) + highlight * (0.66f + warm * 0.08f);
                const float green = 0.18f + rim * 0.24f + highlight * 0.72f;
                const float blue = 0.28f + rim * (cool ? 0.36f : 0.20f) + highlight * 0.80f;
                const std::size_t i = (static_cast<std::size_t>(y) * size + x) * 4;
                pixels[i + 0] = static_cast<std::uint8_t>(std::clamp(red, 0.0f, 1.0f) * 255.0f);
                pixels[i + 1] = static_cast<std::uint8_t>(std::clamp(green, 0.0f, 1.0f) * 255.0f);
                pixels[i + 2] = static_cast<std::uint8_t>(std::clamp(blue, 0.0f, 1.0f) * 255.0f);
                pixels[i + 3] = 255;
            }
        }
        return pixels;
    }

    static std::vector<std::uint8_t> makeNoiseTexture() {
        constexpr std::uint32_t size = 64;
        std::vector<std::uint8_t> pixels(size * size * 4);
        for (std::uint32_t y = 0; y < size; ++y) {
            for (std::uint32_t x = 0; x < size; ++x) {
                std::uint32_t value = x * 747796405u + y * 2891336453u + 277803737u;
                value = ((value >> ((value >> 28u) + 4u)) ^ value) * 277803737u;
                value = (value >> 22u) ^ value;
                const std::uint8_t n = static_cast<std::uint8_t>(value & 0xffu);
                const std::size_t i = (static_cast<std::size_t>(y) * size + x) * 4;
                pixels[i + 0] = n;
                pixels[i + 1] = static_cast<std::uint8_t>((n * 73u + x * 29u) & 0xffu);
                pixels[i + 2] = static_cast<std::uint8_t>((n * 31u + y * 47u) & 0xffu);
                pixels[i + 3] = 255;
            }
        }
        return pixels;
    }

    void createTextures() {
        const std::vector<std::uint8_t> white{255, 255, 255, 255};
        const std::vector<std::uint8_t> flatNormal{128, 128, 255, 255};
        whiteTexture_ = createTexture(1, 1, white, VK_FORMAT_R8G8B8A8_SRGB);
        flatNormalTexture_ = createTexture(1, 1, flatNormal, VK_FORMAT_R8G8B8A8_UNORM);
        matcapTexture_ = createTexture(64, 64, makeMatcap(false), VK_FORMAT_R8G8B8A8_SRGB, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        studioMatcapTexture_ = createTexture(64, 64, makeMatcap(true), VK_FORMAT_R8G8B8A8_SRGB, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        noiseTexture_ = createTexture(64, 64, makeNoiseTexture(), VK_FORMAT_R8G8B8A8_UNORM);
        spriteTexture_ = createTexture(1, 1, std::vector<std::uint8_t>{255, 220, 238, 255}, VK_FORMAT_R8G8B8A8_SRGB,
            VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        offscreenSampler_ = createColorSampler(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);

        // Depth images are not guaranteed to support linear filtering, and the shaft march only needs
        // a binary lit/shadowed answer, so this sampler is nearest + opaque-white outside the frustum.
        VkSamplerCreateInfo postShadowInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        postShadowInfo.magFilter = VK_FILTER_NEAREST;
        postShadowInfo.minFilter = VK_FILTER_NEAREST;
        postShadowInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        postShadowInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        postShadowInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        postShadowInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        postShadowInfo.anisotropyEnable = VK_FALSE;
        postShadowInfo.compareEnable = VK_FALSE;
        postShadowInfo.minLod = 0.0f;
        postShadowInfo.maxLod = 0.0f;
        postShadowInfo.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
        checkVk(vkCreateSampler(device_, &postShadowInfo, nullptr, &postShadowSampler_), "vkCreateSampler(postShadow)");
    }

    void createDemoResources() {
        animeRig_ = anime::WickedAnimeRig::createShowcase();
        demoScene_ = animeRig_.scene;

        // The sports car joins the demo scene as a real prop: the procedural mesh is baked into world
        // space (yaw + placement) and gets its own material, so it is drawn, shadowed and outlined by
        // the same paths as the character.
        {
            renderer::SportsCarSpec carSpec = renderer::makeSportsCarSpec();
            carSpec.origin = {2.35f, 0.0f, -0.45f};
            carSpec.yawDegrees = -24.0f;
            const renderer::SportsCarParts car = renderer::makeSportsCar(carSpec);
            MeshData carMesh = car.mesh;
            carMesh.name = "SportsCar";
            carIndex_ = demoScene_.meshes.size();
            demoScene_.meshes.push_back(std::move(carMesh));

            MaterialDefinition carMaterial{};
            carMaterial.uniform.baseColorFactor = {1.0f, 1.0f, 1.0f, 1.0f};
            carMaterial.uniform.shadeColorFactor = {0.34f, 0.10f, 0.16f, 1.0f};
            carMaterial.uniform.rimColorFactor = {0.92f, 0.66f, 0.36f, 0.85f};
            carMaterial.uniform.emissiveFactor = {0.0f, 0.0f, 0.0f, 1.0f};
            carIndex_ = demoScene_.meshes.size() - 1u;
            carMaterialIndex_ = demoScene_.materials.size();
            demoScene_.materials.push_back(carMaterial);
        }
        if (demoScene_.materials.size() > kMaxMaterialCount) throw std::runtime_error("Demo exceeds the configured material descriptor budget.");
        meshes_.reserve(demoScene_.meshes.size());
        for (std::size_t i = 0; i < demoScene_.meshes.size(); ++i) {
            const MeshData& mesh = demoScene_.meshes[i];
            const bool dynamicTrail = (i == animeRig_.trailMeshIndex);
            if (!dynamicTrail && (mesh.vertices.empty() || mesh.indices.empty())) {
                throw std::runtime_error("A demo mesh has no geometry.");
            }
            MeshResource gpu;
            gpu.vertexCount = static_cast<std::uint32_t>(mesh.vertices.size());
            gpu.indexCount = static_cast<std::uint32_t>(mesh.indices.size());
            const std::size_t vCap = dynamicTrail ? std::max<std::size_t>(mesh.vertices.size(), 512u) : mesh.vertices.size();
            const std::size_t iCap = dynamicTrail ? std::max<std::size_t>(mesh.indices.size(), 2048u) : mesh.indices.size();
            const VkMemoryPropertyFlags hostMemory = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            gpu.vertices = createBuffer(sizeof(Vertex) * vCap, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, hostMemory);
            gpu.indices = createBuffer(sizeof(std::uint32_t) * iCap, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, hostMemory);
            if (!mesh.vertices.empty()) writeBuffer(gpu.vertices, mesh.vertices.data(), sizeof(Vertex) * mesh.vertices.size());
            if (!mesh.indices.empty()) writeBuffer(gpu.indices, mesh.indices.data(), sizeof(std::uint32_t) * mesh.indices.size());
            meshes_.push_back(gpu);
        }
    }

    void createFrameResources() {
        std::array<VkCommandBuffer, kFramesInFlight> commandBuffers{};
        VkCommandBufferAllocateInfo allocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocation.commandPool = commandPool_;
        allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocation.commandBufferCount = kFramesInFlight;
        checkVk(vkAllocateCommandBuffers(device_, &allocation, commandBuffers.data()), "vkAllocateCommandBuffers(frames)");

        for (std::uint32_t i = 0; i < kFramesInFlight; ++i) {
            frames_[i].commandBuffer = commandBuffers[i];
            frames_[i].sceneUniform = createBuffer(sizeof(SceneUniform), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            frames_[i].rmlUiVertices = createBuffer(sizeof(RmlGpuVertex) * 8192u, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            frames_[i].rmlUiIndices = createBuffer(sizeof(std::uint32_t) * 24576u, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            postDecalBuffer_[i] = createBuffer(sizeof(PostDecalHeader) + kMaxPostDecals * sizeof(PostDecalGpu),
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        }
        rmlHud_.initialize(static_cast<int>(swapchainExtent_.width), static_cast<int>(swapchainExtent_.height));

        const Mat4 identity = Mat4::identity();
        skinBuffer_ = createBuffer(sizeof(Mat4), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        writeBuffer(skinBuffer_, &identity, sizeof(identity));
        const std::array<Vec4, 2> zeroDeltas{};
        morphBuffer_ = createBuffer(sizeof(zeroDeltas), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        writeBuffer(morphBuffer_, zeroDeltas.data(), sizeof(zeroDeltas));
        const std::array<std::uint32_t, 2> emptyMorphs{};
        activeMorphBuffer_ = createBuffer(sizeof(emptyMorphs), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        writeBuffer(activeMorphBuffer_, emptyMorphs.data(), sizeof(emptyMorphs));
    }

    void createMaterialResources() {
        materials_.reserve(demoScene_.materials.size());
        for (const MaterialDefinition& definition : demoScene_.materials) {
            MaterialResource material;
            material.uniform = createBuffer(sizeof(MaterialUniform), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            writeBuffer(material.uniform, &definition.uniform, sizeof(MaterialUniform));
            materials_.push_back(material);
        }
    }

    void createFramebuffers() {
        const std::array<VkImageView, 1> shadowAttachments{shadowMap_.view};
        VkFramebufferCreateInfo shadowInfo{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        shadowInfo.renderPass = shadowRenderPass_;
        shadowInfo.attachmentCount = 1;
        shadowInfo.pAttachments = shadowAttachments.data();
        shadowInfo.width = kShadowMapSize;
        shadowInfo.height = kShadowMapSize;
        shadowInfo.layers = 1;
        checkVk(vkCreateFramebuffer(device_, &shadowInfo, nullptr, &shadowFramebuffer_), "vkCreateFramebuffer(shadow)");

        const std::array<VkImageView, 3> sceneAttachments{hdrScene_.view, hdrGBuffer_.view, sceneDepth_.view};
        VkFramebufferCreateInfo sceneInfo{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        sceneInfo.renderPass = sceneRenderPass_;
        sceneInfo.attachmentCount = static_cast<std::uint32_t>(sceneAttachments.size());
        sceneInfo.pAttachments = sceneAttachments.data();
        sceneInfo.width = swapchainExtent_.width;
        sceneInfo.height = swapchainExtent_.height;
        sceneInfo.layers = 1;
        checkVk(vkCreateFramebuffer(device_, &sceneInfo, nullptr, &sceneFramebuffer_), "vkCreateFramebuffer(scene)");

        const std::array<VkImageView, 1> softAttachments{hdrScene_.view};
        VkFramebufferCreateInfo softFbInfo{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        softFbInfo.renderPass = softRenderPass_;
        softFbInfo.attachmentCount = 1;
        softFbInfo.pAttachments = softAttachments.data();
        softFbInfo.width = swapchainExtent_.width;
        softFbInfo.height = swapchainExtent_.height;
        softFbInfo.layers = 1;
        checkVk(vkCreateFramebuffer(device_, &softFbInfo, nullptr, &softFramebuffer_), "vkCreateFramebuffer(softBillboard)");

        postFramebuffers_.resize(swapchainImageViews_.size(), VK_NULL_HANDLE);
        for (std::size_t i = 0; i < swapchainImageViews_.size(); ++i) {
            VkFramebufferCreateInfo postInfo{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            postInfo.renderPass = postRenderPass_;
            postInfo.attachmentCount = 1;
            postInfo.pAttachments = &swapchainImageViews_[i];
            postInfo.width = swapchainExtent_.width;
            postInfo.height = swapchainExtent_.height;
            postInfo.layers = 1;
            checkVk(vkCreateFramebuffer(device_, &postInfo, nullptr, &postFramebuffers_[i]), "vkCreateFramebuffer(post)");
        }
    }

    VkDescriptorImageInfo textureDescriptor(const TextureResource& texture) const {
        VkDescriptorImageInfo info{};
        info.sampler = texture.sampler;
        info.imageView = texture.image.view;
        info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        return info;
    }

    VkDescriptorImageInfo shadowDescriptor() const {
        VkDescriptorImageInfo info{};
        info.sampler = shadowSampler_;
        info.imageView = shadowMap_.view;
        info.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        return info;
    }

    VkDescriptorImageInfo offscreenDescriptor(const ImageResource& image) const {
        VkDescriptorImageInfo info{};
        info.sampler = offscreenSampler_;
        info.imageView = image.view;
        info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        return info;
    }

    VkDescriptorSet allocateDescriptorSet(VkDescriptorSetLayout layout) {
        VkDescriptorSet set = VK_NULL_HANDLE;
        VkDescriptorSetAllocateInfo allocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocation.descriptorPool = descriptorPool_;
        allocation.descriptorSetCount = 1;
        allocation.pSetLayouts = &layout;
        checkVk(vkAllocateDescriptorSets(device_, &allocation, &set), "vkAllocateDescriptorSets");
        return set;
    }

    void allocateAndWriteDescriptors() {
        skinSet_ = allocateDescriptorSet(skinSetLayout_);
        const std::array<VkDescriptorBufferInfo, 3> skinInfos{{
            {skinBuffer_.buffer, 0, skinBuffer_.size},
            {morphBuffer_.buffer, 0, morphBuffer_.size},
            {activeMorphBuffer_.buffer, 0, activeMorphBuffer_.size}}};
        std::array<VkWriteDescriptorSet, 3> skinWrites{};
        for (std::uint32_t i = 0; i < skinWrites.size(); ++i) {
            skinWrites[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            skinWrites[i].dstSet = skinSet_;
            skinWrites[i].dstBinding = i;
            skinWrites[i].descriptorCount = 1;
            skinWrites[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            skinWrites[i].pBufferInfo = &skinInfos[i];
        }
        vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(skinWrites.size()), skinWrites.data(), 0, nullptr);

        billboardSet_ = allocateDescriptorSet(billboardSetLayout_);
        const VkDescriptorImageInfo spriteInfo = textureDescriptor(spriteTexture_);
        VkWriteDescriptorSet billboardWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        billboardWrite.dstSet = billboardSet_;
        billboardWrite.dstBinding = 1;
        billboardWrite.descriptorCount = 1;
        billboardWrite.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        billboardWrite.pImageInfo = &spriteInfo;
        vkUpdateDescriptorSets(device_, 1, &billboardWrite, 0, nullptr);

        softBillboardSet_ = allocateDescriptorSet(softBillboardSetLayout_);
        const VkDescriptorImageInfo gBufferInfo = offscreenDescriptor(hdrGBuffer_);
        VkWriteDescriptorSet softWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        softWrite.dstSet = softBillboardSet_;
        softWrite.dstBinding = 0;
        softWrite.descriptorCount = 1;
        softWrite.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        softWrite.pImageInfo = &gBufferInfo;
        vkUpdateDescriptorSets(device_, 1, &softWrite, 0, nullptr);

        rmlUiWhiteSet_ = allocateDescriptorSet(rmlUiSetLayout_);
        const VkDescriptorImageInfo whiteUiInfo = textureDescriptor(whiteTexture_);
        VkWriteDescriptorSet rmlWhiteWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        rmlWhiteWrite.dstSet = rmlUiWhiteSet_;
        rmlWhiteWrite.dstBinding = 0;
        rmlWhiteWrite.descriptorCount = 1;
        rmlWhiteWrite.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        rmlWhiteWrite.pImageInfo = &whiteUiInfo;
        vkUpdateDescriptorSets(device_, 1, &rmlWhiteWrite, 0, nullptr);

        for (FrameResource& frame : frames_) {
            frame.sceneSet = allocateDescriptorSet(sceneSetLayout_);
            frame.postSet = allocateDescriptorSet(postSetLayout_);
        }
        for (MaterialResource& material : materials_) material.descriptor = allocateDescriptorSet(materialSetLayout_);
        updateDescriptorContents();
    }

    void updateDescriptorContents() {
        const VkDescriptorImageInfo shadowInfo = shadowDescriptor();
        const VkDescriptorImageInfo studioInfo = textureDescriptor(studioMatcapTexture_);
        const VkDescriptorImageInfo noiseInfo = textureDescriptor(noiseTexture_);
        const VkDescriptorImageInfo hdrInfo = offscreenDescriptor(hdrScene_);
        const VkDescriptorImageInfo gbufferInfo = offscreenDescriptor(hdrGBuffer_);
        const VkDescriptorImageInfo baseInfo = textureDescriptor(whiteTexture_);
        const VkDescriptorImageInfo normalInfo = textureDescriptor(flatNormalTexture_);
        const VkDescriptorImageInfo matcapInfo = textureDescriptor(matcapTexture_);

        for (FrameResource& frame : frames_) {
            VkDescriptorBufferInfo sceneBufferInfo{frame.sceneUniform.buffer, 0, sizeof(SceneUniform)};
            std::array<VkWriteDescriptorSet, 7> sceneWrites{};
            sceneWrites[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            sceneWrites[0].dstSet = frame.sceneSet;
            sceneWrites[0].dstBinding = 0;
            sceneWrites[0].descriptorCount = 1;
            sceneWrites[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            sceneWrites[0].pBufferInfo = &sceneBufferInfo;
            VkDescriptorImageInfo vtResolvedInfo{};
            if (vtReady_ && vtResolved_.image != VK_NULL_HANDLE) {
                vtResolvedInfo.sampler = offscreenSampler_;
                vtResolvedInfo.imageView = vtResolved_.view;
                vtResolvedInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
            } else {
                vtResolvedInfo = textureDescriptor(whiteTexture_);
            }
            const VkDescriptorImageInfo envRadianceInfo = (contentLayerReady_ && envRadiance_.image.image != VK_NULL_HANDLE)
                ? textureDescriptor(envRadiance_) : baseInfo;
            const VkDescriptorImageInfo envIrradianceInfo = (contentLayerReady_ && envIrradiance_.image.image != VK_NULL_HANDLE)
                ? textureDescriptor(envIrradiance_) : baseInfo;
            const std::array<const VkDescriptorImageInfo*, 6> sceneImages{&shadowInfo, &studioInfo, &noiseInfo,
                                                                          &vtResolvedInfo, &envRadianceInfo,
                                                                          &envIrradianceInfo};
            for (std::uint32_t binding = 1; binding <= 6; ++binding) {
                sceneWrites[binding] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                sceneWrites[binding].dstSet = frame.sceneSet;
                sceneWrites[binding].dstBinding = binding;
                sceneWrites[binding].descriptorCount = 1;
                sceneWrites[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                sceneWrites[binding].pImageInfo = sceneImages[binding - 1];
            }
            vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(sceneWrites.size()), sceneWrites.data(), 0, nullptr);

            VkDescriptorImageInfo shadowInfo = offscreenDescriptor(shadowMap_);
            shadowInfo.sampler = postShadowSampler_;
            shadowInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
            VkDescriptorBufferInfo decalInfo{postDecalBuffer_[static_cast<std::size_t>(&frame - frames_.data())].buffer, 0,
                sizeof(PostDecalHeader) + kMaxPostDecals * sizeof(PostDecalGpu)};
            std::array<VkWriteDescriptorSet, 6> postWrites{};
            postWrites[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            postWrites[0].dstSet = frame.postSet;
            postWrites[0].dstBinding = 0;
            postWrites[0].descriptorCount = 1;
            postWrites[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            postWrites[0].pImageInfo = &hdrInfo;
            postWrites[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            postWrites[1].dstSet = frame.postSet;
            postWrites[1].dstBinding = 1;
            postWrites[1].descriptorCount = 1;
            postWrites[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            postWrites[1].pImageInfo = &gbufferInfo;
            postWrites[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            postWrites[2].dstSet = frame.postSet;
            postWrites[2].dstBinding = 2;
            postWrites[2].descriptorCount = 1;
            postWrites[2].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            postWrites[2].pBufferInfo = &sceneBufferInfo;
            postWrites[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            postWrites[3].dstSet = frame.postSet;
            postWrites[3].dstBinding = 3;
            postWrites[3].descriptorCount = 1;
            postWrites[3].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            postWrites[3].pImageInfo = &shadowInfo;
            postWrites[4] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            postWrites[4].dstSet = frame.postSet;
            postWrites[4].dstBinding = 4;
            postWrites[4].descriptorCount = 1;
            postWrites[4].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            postWrites[4].pBufferInfo = &decalInfo;
            // 5: environment radiance, the fallback a screen-space reflection falls back to when its ray
            // leaves the screen.
            const VkDescriptorImageInfo postEnvInfo = envRadiance_.image.image != VK_NULL_HANDLE
                ? textureDescriptor(envRadiance_) : baseInfo;
            postWrites[5] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            postWrites[5].dstSet = frame.postSet;
            postWrites[5].dstBinding = 5;
            postWrites[5].descriptorCount = 1;
            postWrites[5].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            postWrites[5].pImageInfo = &postEnvInfo;
            vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(postWrites.size()), postWrites.data(), 0, nullptr);
        }

        for (std::size_t i = 0; i < materials_.size(); ++i) {
            VkDescriptorBufferInfo materialBufferInfo{materials_[i].uniform.buffer, 0, sizeof(MaterialUniform)};
            const VkDescriptorImageInfo lightmapInfo =
                lightmapReady_ ? textureDescriptor(lightmapTexture_) : baseInfo;
            // Per-material surfaces when the content layer exists: binding 1 = albedo, 3 = normal,
            // 8 = roughness/AO. Without it the slots keep the 1x1 placeholders.
            VkDescriptorImageInfo materialBase = baseInfo;
            VkDescriptorImageInfo materialNormal = normalInfo;
            VkDescriptorImageInfo materialRoughAo = baseInfo;
            if (contentLayerReady_ && i < materialSurfaces_.size() &&
                materialSurfaces_[i].albedo.image.image != VK_NULL_HANDLE) {
                materialBase = textureDescriptor(materialSurfaces_[i].albedo);
                materialNormal = textureDescriptor(materialSurfaces_[i].normal);
                materialRoughAo = textureDescriptor(materialSurfaces_[i].roughnessAo);
            }
            const std::array<VkDescriptorImageInfo, 8> materialImages{
                materialBase, baseInfo, materialNormal, baseInfo, baseInfo, matcapInfo, lightmapInfo, materialRoughAo};
            std::array<VkWriteDescriptorSet, 9> materialWrites{};
            materialWrites[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            materialWrites[0].dstSet = materials_[i].descriptor;
            materialWrites[0].dstBinding = 0;
            materialWrites[0].descriptorCount = 1;
            materialWrites[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            materialWrites[0].pBufferInfo = &materialBufferInfo;
            for (std::uint32_t binding = 1; binding <= 8; ++binding) {
                materialWrites[binding] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                materialWrites[binding].dstSet = materials_[i].descriptor;
                materialWrites[binding].dstBinding = binding;
                materialWrites[binding].descriptorCount = 1;
                materialWrites[binding].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                materialWrites[binding].pImageInfo = &materialImages[binding - 1];
            }
            vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(materialWrites.size()), materialWrites.data(), 0, nullptr);
        }
    }

    VkShaderModule createShaderModule(const std::string& filename) const {
        const std::filesystem::path path = std::filesystem::path(SAKURA_SHADER_DIR) / (filename + ".spv");
        std::ifstream file(path, std::ios::ate | std::ios::binary);
        if (!file) throw std::runtime_error("Could not open shader bytecode: " + path.string());
        const std::streamsize fileSize = file.tellg();
        if (fileSize <= 0 || fileSize % 4 != 0) throw std::runtime_error("Invalid SPIR-V file size: " + path.string());
        std::vector<std::uint32_t> code(static_cast<std::size_t>(fileSize) / sizeof(std::uint32_t));
        file.seekg(0);
        file.read(reinterpret_cast<char*>(code.data()), fileSize);
        if (!file) throw std::runtime_error("Could not read shader bytecode: " + path.string());
        VkShaderModuleCreateInfo createInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        createInfo.codeSize = static_cast<std::size_t>(fileSize);
        createInfo.pCode = code.data();
        VkShaderModule module = VK_NULL_HANDLE;
        checkVk(vkCreateShaderModule(device_, &createInfo, nullptr, &module), "vkCreateShaderModule");
        return module;
    }

    VkPipeline createGraphicsPipeline(const char* vertexFile, const char* fragmentFile,
                                     VkPipelineLayout layout, VkRenderPass renderPass,
                                     bool useMeshVertexInput, std::uint32_t colorAttachmentCount,
                                     bool depthTest, bool depthWrite, VkCompareOp depthCompare,
                                     VkCullModeFlags cullMode, bool depthBias,
                                     const std::vector<VkPipelineColorBlendAttachmentState>& blendAttachments) {
        VkShaderModule vertexModule = createShaderModule(vertexFile);
        VkShaderModule fragmentModule = VK_NULL_HANDLE;
        try {
            fragmentModule = createShaderModule(fragmentFile);
            const std::array<VkPipelineShaderStageCreateInfo, 2> stages{{
                {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vertexModule, "main", nullptr},
                {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fragmentModule, "main", nullptr}}};

            VkVertexInputBindingDescription binding{};
            binding.binding = 0;
            binding.stride = sizeof(Vertex);
            binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
            std::array<VkVertexInputAttributeDescription, 6> attributes{{
                {0, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, position))},
                {1, 0, VK_FORMAT_R32G32B32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, normal))},
                {2, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, uv))},
                {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, color))},
                {4, 0, VK_FORMAT_R32G32B32A32_UINT, static_cast<std::uint32_t>(offsetof(Vertex, joints))},
                {5, 0, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, weights))}}};
            VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
            if (useMeshVertexInput) {
                vertexInput.vertexBindingDescriptionCount = 1;
                vertexInput.pVertexBindingDescriptions = &binding;
                vertexInput.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(attributes.size());
                vertexInput.pVertexAttributeDescriptions = attributes.data();
            }

            VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
            assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            assembly.primitiveRestartEnable = VK_FALSE;
            VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
            viewport.viewportCount = 1;
            viewport.scissorCount = 1;
            VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
            raster.depthClampEnable = VK_FALSE;
            raster.rasterizerDiscardEnable = VK_FALSE;
            raster.polygonMode = VK_POLYGON_MODE_FILL;
            raster.cullMode = cullMode;
            raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
            raster.depthBiasEnable = depthBias ? VK_TRUE : VK_FALSE;
            raster.depthBiasConstantFactor = depthBias ? 1.15f : 0.0f;
            raster.depthBiasClamp = 0.0f;
            raster.depthBiasSlopeFactor = depthBias ? 1.65f : 0.0f;
            raster.lineWidth = 1.0f;
            VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
            multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
            VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
            depth.depthTestEnable = depthTest ? VK_TRUE : VK_FALSE;
            depth.depthWriteEnable = depthWrite ? VK_TRUE : VK_FALSE;
            depth.depthCompareOp = depthCompare;
            depth.depthBoundsTestEnable = VK_FALSE;
            depth.stencilTestEnable = VK_FALSE;

            VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
            blend.logicOpEnable = VK_FALSE;
            blend.attachmentCount = colorAttachmentCount;
            blend.pAttachments = blendAttachments.empty() ? nullptr : blendAttachments.data();
            const std::array<VkDynamicState, 2> dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
            VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
            dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
            dynamic.pDynamicStates = dynamicStates.data();

            VkGraphicsPipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
            pipelineInfo.stageCount = static_cast<std::uint32_t>(stages.size());
            pipelineInfo.pStages = stages.data();
            pipelineInfo.pVertexInputState = &vertexInput;
            pipelineInfo.pInputAssemblyState = &assembly;
            pipelineInfo.pViewportState = &viewport;
            pipelineInfo.pRasterizationState = &raster;
            pipelineInfo.pMultisampleState = &multisample;
            pipelineInfo.pDepthStencilState = &depth;
            pipelineInfo.pColorBlendState = &blend;
            pipelineInfo.pDynamicState = &dynamic;
            pipelineInfo.layout = layout;
            pipelineInfo.renderPass = renderPass;
            pipelineInfo.subpass = 0;

            VkPipeline pipeline = VK_NULL_HANDLE;
            checkVk(vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &pipelineInfo, nullptr, &pipeline), "vkCreateGraphicsPipelines");
            vkDestroyShaderModule(device_, fragmentModule, nullptr);
            vkDestroyShaderModule(device_, vertexModule, nullptr);
            return pipeline;
        } catch (...) {
            if (fragmentModule != VK_NULL_HANDLE) vkDestroyShaderModule(device_, fragmentModule, nullptr);
            if (vertexModule != VK_NULL_HANDLE) vkDestroyShaderModule(device_, vertexModule, nullptr);
            throw;
        }
    }

    static VkPipelineColorBlendAttachmentState opaqueBlendState() {
        VkPipelineColorBlendAttachmentState state{};
        state.blendEnable = VK_FALSE;
        state.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        return state;
    }

    static VkPipelineColorBlendAttachmentState alphaBlendState() {
        VkPipelineColorBlendAttachmentState state{};
        state.blendEnable = VK_TRUE;
        state.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        state.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        state.colorBlendOp = VK_BLEND_OP_ADD;
        state.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        state.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        state.alphaBlendOp = VK_BLEND_OP_ADD;
        state.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        return state;
    }

    void createPipelines() {
        if (const char* flag = std::getenv("SAKURA_VULKAN_WATER")) {
            waterEnabled_ = std::string(flag) != "0" && std::string(flag) != "false";
        }
        if (const char* flag = std::getenv("SAKURA_VULKAN_DECALS")) {
            decalsEnabled_ = std::string(flag) != "0" && std::string(flag) != "false";
        }
        const std::vector<VkPipelineColorBlendAttachmentState> oneColor{opaqueBlendState()};
        const std::vector<VkPipelineColorBlendAttachmentState> twoOpaque{opaqueBlendState(), opaqueBlendState()};
        std::vector<VkPipelineColorBlendAttachmentState> floorBlend{alphaBlendState(), opaqueBlendState()};
        std::vector<VkPipelineColorBlendAttachmentState> vrmBlend{alphaBlendState(), opaqueBlendState()};
        std::vector<VkPipelineColorBlendAttachmentState> vrmVfxBlend{alphaBlendState(), opaqueBlendState()};
        vrmVfxBlend[1].colorWriteMask = 0;
        std::vector<VkPipelineColorBlendAttachmentState> billboardBlend{alphaBlendState(), opaqueBlendState()};
        billboardBlend[1].colorWriteMask = 0;

        shadowPipeline_ = createGraphicsPipeline("shadow.vert", "shadow.frag", modelPipelineLayout_, shadowRenderPass_,
            true, 0, true, true, VK_COMPARE_OP_LESS, VK_CULL_MODE_NONE, true, {});
        skyPipeline_ = createGraphicsPipeline("post.vert", "sky.frag", scenePipelineLayout_, sceneRenderPass_,
            false, 2, false, false, VK_COMPARE_OP_ALWAYS, VK_CULL_MODE_NONE, false, twoOpaque);
        floorPipeline_ = createGraphicsPipeline("floor.vert", "floor.frag", scenePipelineLayout_, sceneRenderPass_,
            false, 2, true, true, VK_COMPARE_OP_LESS_OR_EQUAL, VK_CULL_MODE_NONE, false, floorBlend);
        if (waterEnabled_) {
            waterPipeline_ = createGraphicsPipeline("water.vert", "water.frag", scenePipelineLayout_, sceneRenderPass_,
                false, 2, true, true, VK_COMPARE_OP_LESS_OR_EQUAL, VK_CULL_MODE_NONE, false, twoOpaque);
        }
        vrmPipeline_ = createGraphicsPipeline("vrm.vert", "vrm.frag", modelPipelineLayout_, sceneRenderPass_,
            true, 2, true, true, VK_COMPARE_OP_LESS, VK_CULL_MODE_NONE, false, vrmBlend);
        vrmVfxPipeline_ = createGraphicsPipeline("vrm.vert", "vrm.frag", modelPipelineLayout_, sceneRenderPass_,
            true, 2, true, false, VK_COMPARE_OP_LESS, VK_CULL_MODE_NONE, false, vrmVfxBlend);
        outlinePipeline_ = createGraphicsPipeline("outline.vert", "outline.frag", modelPipelineLayout_, sceneRenderPass_,
            true, 2, true, false, VK_COMPARE_OP_LESS_OR_EQUAL, VK_CULL_MODE_FRONT_BIT, false, twoOpaque);
        softBillboardPipeline_ = createGraphicsPipeline("softBillboard.vert", "softBillboard.frag", billboardPipelineLayout_,
            softRenderPass_, false, 1, false, false, VK_COMPARE_OP_ALWAYS, VK_CULL_MODE_NONE, false, oneColor);
        billboardPipeline_ = createGraphicsPipeline("billboard.vert", "billboard.frag", billboardPipelineLayout_, sceneRenderPass_,
            false, 2, true, false, VK_COMPARE_OP_LESS_OR_EQUAL, VK_CULL_MODE_NONE, false, billboardBlend);
        postPipeline_ = createGraphicsPipeline("post.vert", "post.frag", postPipelineLayout_, postRenderPass_,
            false, 1, false, false, VK_COMPARE_OP_ALWAYS, VK_CULL_MODE_NONE, false, oneColor);

        // Create RmlUi 2D Premultiplied-Alpha Vulkan Pipeline (RmlGpuVertex 20-byte layout)
        {
            vk13::RmlUiVulkan2DPassPlan uiPlan{};
            uiPlan.configure(sizeof(RmlGpuVertex));
            VkShaderModule uiVert = createShaderModule("rmlui_2d.vert");
            VkShaderModule uiFrag = VK_NULL_HANDLE;
            try {
                uiFrag = createShaderModule("rmlui_2d.frag");
                const std::array<VkPipelineShaderStageCreateInfo, 2> stages{{
                    {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, uiVert, "main", nullptr},
                    {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, uiFrag, "main", nullptr}}};
                VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
                vi.vertexBindingDescriptionCount = 1;
                vi.pVertexBindingDescriptions = &uiPlan.bindingDesc;
                vi.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(uiPlan.attributeDescs.size());
                vi.pVertexAttributeDescriptions = uiPlan.attributeDescs.data();
                VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
                ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
                VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
                vp.viewportCount = 1;
                vp.scissorCount = 1;
                VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
                rs.polygonMode = VK_POLYGON_MODE_FILL;
                rs.cullMode = VK_CULL_MODE_NONE;
                rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
                rs.lineWidth = 1.0f;
                VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
                ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
                VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
                VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
                cb.attachmentCount = 1;
                cb.pAttachments = &uiPlan.premultipliedBlend;
                const std::array<VkDynamicState, 2> dynStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
                VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
                dyn.dynamicStateCount = static_cast<std::uint32_t>(dynStates.size());
                dyn.pDynamicStates = dynStates.data();
                VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
                gp.stageCount = 2;
                gp.pStages = stages.data();
                gp.pVertexInputState = &vi;
                gp.pInputAssemblyState = &ia;
                gp.pViewportState = &vp;
                gp.pRasterizationState = &rs;
                gp.pMultisampleState = &ms;
                gp.pDepthStencilState = &ds;
                gp.pColorBlendState = &cb;
                gp.pDynamicState = &dyn;
                gp.layout = rmlUiPipelineLayout_;
                gp.renderPass = postRenderPass_;
                gp.subpass = 0;
                checkVk(vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &gp, nullptr, &rmlUiPipeline_), "vkCreateGraphicsPipelines(rmlUi)");
                vkDestroyShaderModule(device_, uiFrag, nullptr);
                vkDestroyShaderModule(device_, uiVert, nullptr);
            } catch (...) {
                if (uiFrag != VK_NULL_HANDLE) vkDestroyShaderModule(device_, uiFrag, nullptr);
                if (uiVert != VK_NULL_HANDLE) vkDestroyShaderModule(device_, uiVert, nullptr);
                throw;
            }
        }

        ensurePostFxChain();
        ensureVirtualTexture();
        ensureContentLayer();
        ensureLightmap();
    }

    // ---------------------------------------------------------------------------------------
    // Virtual texturing: the CPU residency map becomes a flat page table the GPU can index, the
    // atlas is baked here, and vt_sample.comp resolves the sampled colour into vtResolved_, which the
    // water material reads. Misses are appended to a feedback buffer that is drained one frame
    // later and turned into new resident pages -- the loop that was CPU-only before.
    // ---------------------------------------------------------------------------------------
    static std::vector<std::uint8_t> makeVirtualTextureAtlas(std::uint32_t pageSize, std::uint32_t tilesPerRow) {
        const std::uint32_t atlasSize = pageSize * tilesPerRow;
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(atlasSize) * atlasSize * 4u, 255u);
        for (std::uint32_t tileY = 0; tileY < tilesPerRow; ++tileY) {
            for (std::uint32_t tileX = 0; tileX < tilesPerRow; ++tileX) {
                const std::uint32_t slot = tileY * tilesPerRow + tileX;
                const float hue = static_cast<float>(slot % 8u) / 8.0f;
                const float baseR = 0.35f + 0.55f * std::abs(std::sin(hue * 3.14159f));
                const float baseG = 0.30f + 0.55f * std::abs(std::sin(hue * 3.14159f + 2.0f));
                const float baseB = 0.45f + 0.45f * std::abs(std::sin(hue * 3.14159f + 4.0f));
                for (std::uint32_t y = 0; y < pageSize; ++y) {
                    for (std::uint32_t x = 0; x < pageSize; ++x) {
                        const float fx = (static_cast<float>(x) + 0.5f) / static_cast<float>(pageSize) - 0.5f;
                        const float fy = (static_cast<float>(y) + 0.5f) / static_cast<float>(pageSize) - 0.5f;
                        const float rings = 0.5f + 0.5f * std::sin(std::sqrt(fx * fx + fy * fy) * 42.0f);
                        const std::size_t index = (static_cast<std::size_t>(tileY * pageSize + y) * atlasSize +
                                                   static_cast<std::size_t>(tileX * pageSize + x)) * 4u;
                        pixels[index + 0] = static_cast<std::uint8_t>(255.0f * std::clamp(baseR * (0.55f + 0.45f * rings), 0.0f, 1.0f));
                        pixels[index + 1] = static_cast<std::uint8_t>(255.0f * std::clamp(baseG * (0.55f + 0.45f * rings), 0.0f, 1.0f));
                        pixels[index + 2] = static_cast<std::uint8_t>(255.0f * std::clamp(baseB * (0.55f + 0.45f * rings), 0.0f, 1.0f));
                        pixels[index + 3] = 255u;
                    }
                }
            }
        }
        return pixels;
    }

    // Seeds a residency pattern that exercises both paths: mip 0 fully resident, mip 1 partially,
    // everything finer than that missing so the ancestor walk and the feedback queue both fire.
    void seedVirtualTextureResidency() {
        constexpr std::uint32_t kMip0Axis = 4;
        for (std::uint32_t y = 0; y < kMip0Axis; ++y) {
            for (std::uint32_t x = 0; x < kMip0Axis; ++x) vtTable_.makeResident(0u, 0u, x, y);
        }
        vtTable_.makeResident(0u, 1u, 0u, 0u);
        vtTable_.makeResident(0u, 1u, 1u, 1u);
    }

    void uploadVtPageTable() {
        vtFlatTable_ = vtTable_.buildFlatPageTable(0u, 5u);
        if (vtPageTable_.buffer == VK_NULL_HANDLE) return;
        const VkDeviceSize bytes = std::min<VkDeviceSize>(vtPageTable_.size,
                                                         static_cast<VkDeviceSize>(vtFlatTable_.size() * sizeof(std::uint32_t)));
        writeBuffer(vtPageTable_, vtFlatTable_.data(), bytes);
    }

    // Reads last frame's requests, turns them into residency, and re-uploads the table.
    void drainVtFeedback() {
        if (!vtReady_ || vtFeedback_.buffer == VK_NULL_HANDLE) return;
        vtFeedbackReadback_.assign(1u + kMaxVtFeedback, 0u);
        gpuMemory_->readBuffer(vtFeedback_.allocation, vtFeedbackReadback_.data(),
            sizeof(std::uint32_t) * vtFeedbackReadback_.size());
        const auto* header = vtFeedbackReadback_.data();
        const std::uint32_t count = std::min(header[0], kMaxVtFeedback);
        if (count == 0u) return;
        bool changed = false;
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::uint32_t key = header[1 + i];
            const std::uint32_t mip = (key >> 20u) & 0x3FFu;
            const std::uint32_t y = (key >> 10u) & 0x3FFu;
            const std::uint32_t x = key & 0x3FFu;
            if (mip > 10u) continue;
            vtTable_.makeResident(0u, mip, x, y);
            changed = true;
        }
        if (changed) uploadVtPageTable();
    }

    void ensureVirtualTexture() {
        vtReady_ = false;
        vtEnabled_ = true;
        if (const char* flag = std::getenv("SAKURA_VULKAN_VT")) {
            vtEnabled_ = std::string(flag) != "0" && std::string(flag) != "false";
        }
        if (!vtEnabled_) {
            std::cout << "[vulkan] GPU virtual-texture sampling disabled (SAKURA_VULKAN_VT=0)\n";
            return;
        }
        if (device_ == VK_NULL_HANDLE || descriptorPool_ == VK_NULL_HANDLE) return;

        try {
            if (vtAtlas_.image.image == VK_NULL_HANDLE) {
                vtAtlasSize_ = vtPageSize_ * vtTilesPerRow_;
                vtAtlas_ = createTexture(vtAtlasSize_, vtAtlasSize_,
                    makeVirtualTextureAtlas(vtPageSize_, vtTilesPerRow_), VK_FORMAT_R8G8B8A8_UNORM,
                    VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
            }
            if (vtResolved_.image == VK_NULL_HANDLE) {
                vtResolved_ = createImage(vtResolvedSize_, vtResolvedSize_, VK_FORMAT_R8G8B8A8_UNORM,
                    VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT,
                    "vt.resolved");
                initializeImageLayout(vtResolved_, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
            }
            if (vtFeedback_.buffer == VK_NULL_HANDLE) {
                vtFeedback_ = createBuffer(sizeof(std::uint32_t) * (1u + kMaxVtFeedback),
                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, "vt.feedback");
                std::vector<std::uint32_t> zeroed(1u + kMaxVtFeedback, 0u);
                writeBuffer(vtFeedback_, zeroed.data(), sizeof(std::uint32_t) * zeroed.size());
            }
            if (vtPageTable_.buffer == VK_NULL_HANDLE) {
                const std::uint32_t entries = renderer::vtFlatTableSize(5u);
                vtPageTable_ = createBuffer(sizeof(std::uint32_t) * entries, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, "vt.pagetable");
                seedVirtualTextureResidency();
                uploadVtPageTable();
            }
            if (vtSetLayout_ == VK_NULL_HANDLE) {
                const std::array<VkDescriptorType, 4> types{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                    VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                    VK_DESCRIPTOR_TYPE_STORAGE_BUFFER};
                vtSetLayout_ = createPostFxSetLayout({types.begin(), types.end()});
                vtPipelineLayout_ = createPostFxPipelineLayout(vtSetLayout_, sizeof(VtPushConstants));
            }
            if (vtPipeline_ == VK_NULL_HANDLE) vtPipeline_ = createComputePipeline("vt_sample", vtPipelineLayout_);
            if (vtSet_ == VK_NULL_HANDLE) vtSet_ = allocateDescriptorSet(vtSetLayout_);

            // Descriptor contents are rewritten every time so a swapchain resize cannot leave the set
            // pointing at destroyed views.
            VkDescriptorImageInfo atlasInfo{};
            atlasInfo.sampler = vtAtlas_.sampler;
            atlasInfo.imageView = vtAtlas_.image.view;
            atlasInfo.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            VkDescriptorImageInfo resolvedInfo{};
            resolvedInfo.imageView = vtResolved_.view;
            resolvedInfo.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
            VkDescriptorBufferInfo tableInfo{vtPageTable_.buffer, 0, vtPageTable_.size};
            const VkDescriptorBufferInfo feedbackInfo{vtFeedback_.buffer, 0, vtFeedback_.size};
            const std::array<VkWriteDescriptorSet, 4> writes{
                postFxWrite(vtSet_, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &atlasInfo, nullptr),
                postFxWrite(vtSet_, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &tableInfo),
                postFxWrite(vtSet_, 2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &resolvedInfo, nullptr),
                postFxWrite(vtSet_, 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &feedbackInfo)};
            vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);

            vtReady_ = true;
            std::cout << "[vulkan] GPU virtual texturing ready: " << vtFlatTable_.size()
                      << " page-table entries, " << vtTable_.residentCount() << " resident pages\n";
        } catch (const std::exception& error) {
            std::cerr << "[vulkan] GPU virtual texturing unavailable (" << error.what()
                      << "); the water material keeps its procedural detail\n";
            vtReady_ = false;
        }
    }

    // Dispatches the resolve into vtResolved_ and clears the feedback counter for this frame.
    // ---------------------------------------------------------------------------------------
    // Content layer (v0.10.3): environment radiance + irradiance and per-material surface maps.
    // ---------------------------------------------------------------------------------------
    VkSampler createEnvironmentSampler(std::uint32_t mipLevels) {
        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = VK_FILTER_LINEAR;
        info.minFilter = VK_FILTER_LINEAR;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;      // longitude wraps
        info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; // latitude does not
        info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.minLod = 0.0f;
        info.maxLod = static_cast<float>(mipLevels > 0u ? mipLevels - 1u : 0u);
        info.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
        VkSampler sampler = VK_NULL_HANDLE;
        checkVk(vkCreateSampler(device_, &info, nullptr, &sampler), "vkCreateSampler(environment)");
        return sampler;
    }

    // Uploads a real mip chain: every level is its own VkBufferImageCopy at its own extent, so the
    // GPU's trilinear sampler walks the prefiltered roughness levels the CPU built.
    TextureResource createMippedTexture(const std::vector<const std::vector<std::uint8_t>*>& levels,
                                        std::uint32_t width, std::uint32_t height, VkFormat format) {
        std::vector<std::uint8_t> packed;
        std::size_t total = 0;
        for (const std::vector<std::uint8_t>* level : levels) total += level->size();
        packed.reserve(total);
        for (const std::vector<std::uint8_t>* level : levels) packed.insert(packed.end(), level->begin(), level->end());

        BufferResource staging = createBuffer(total, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        writeBuffer(staging, packed.data(), static_cast<VkDeviceSize>(total));

        TextureResource texture;
        texture.image = createImageWithMips(width, height, static_cast<std::uint32_t>(levels.size()), format,
            VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, "environment");
        immediateSubmit([&](VkCommandBuffer commandBuffer) {
            cmdImageBarrier(commandBuffer, texture.image.image, VK_IMAGE_ASPECT_COLOR_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
            VkDeviceSize offset = 0;
            for (std::uint32_t level = 0; level < levels.size(); ++level) {
                VkBufferImageCopy region{};
                region.bufferOffset = offset;
                region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                region.imageSubresource.mipLevel = level;
                region.imageSubresource.layerCount = 1;
                region.imageExtent = {std::max(1u, width >> level), std::max(1u, height >> level), 1};
                vkCmdCopyBufferToImage(commandBuffer, staging.buffer, texture.image.image,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
                offset += static_cast<VkDeviceSize>(levels[level]->size());
            }
            cmdImageBarrier(commandBuffer, texture.image.image, VK_IMAGE_ASPECT_COLOR_BIT,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
        });
        destroyBuffer(staging);
        texture.sampler = createEnvironmentSampler(static_cast<std::uint32_t>(levels.size()));
        return texture;
    }

    void ensureContentLayer() {
        if (contentLayerReady_ || device_ == VK_NULL_HANDLE) return;
        try {
            // The studio sky, identical to the values updateSceneUniforms() writes, so the sky quad,
            // the reflections and the IBL all describe one environment.
            const sakura::Vec3 skyTop{0.075f, 0.11f, 0.28f};
            const sakura::Vec3 skyHorizon{0.82f, 0.46f, 0.57f};
            const sakura::Vec3 skyGround{0.085f, 0.11f, 0.19f};
            const sakura::Vec3 keyDir = sakura::normalize(sakura::Vec3{-4.8f, 7.0f, 5.5f} - sakura::Vec3{0.0f, 1.0f, 0.0f});

            const sakura::renderer::EnvironmentMap radiance = sakura::renderer::makeSkyRadiance(
                256u, 128u, skyTop, skyHorizon, skyGround, keyDir, sakura::Vec3{1.0f, 0.82f, 0.68f}, 8u, 5.0f, 700.0f);
            if (!radiance.valid()) throw std::runtime_error("environment radiance generation failed");

            std::vector<const std::vector<std::uint8_t>*> radianceLevels;
            for (const auto& level : radiance.levels) radianceLevels.push_back(&level.pixels);
            envRadiance_ = createMippedTexture(radianceLevels, radiance.width, radiance.height, VK_FORMAT_R8G8B8A8_SRGB);

            // Diffuse irradiance: the cosine convolution of a small copy of the sky.
            const sakura::renderer::EnvironmentMap small = sakura::renderer::makeSkyRadiance(
                48u, 24u, skyTop, skyHorizon, skyGround, keyDir, sakura::Vec3{1.0f, 0.82f, 0.68f}, 1u, 5.0f, 700.0f);
            const std::vector<sakura::Vec3> irradiance = sakura::renderer::irradianceEquirect(small, 32u, 16u);
            std::vector<std::uint8_t> irradianceBytes =
                sakura::renderer::encodeEquirectRgba8(irradiance);
            envIrradiance_ = createTexture(32u, 16u, irradianceBytes, VK_FORMAT_R8G8B8A8_SRGB,
                                           VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);

            // Per-material surfaces: the map carries detail, the material colour factor still tints it.
            materialSurfaces_.assign(materials_.size(), {});
            for (std::size_t i = 0; i < materials_.size(); ++i) {
                const sakura::renderer::SurfaceSet set = sakura::renderer::makeSurfaceSet(
                    128u, static_cast<std::uint32_t>(i) * 7919u + 13u, 6.0f, 0.35f,
                    sakura::Vec3{1.0f, 0.97f, 0.94f});
                materialSurfaces_[i].albedo = createTexture(128u, 128u, set.albedo, VK_FORMAT_R8G8B8A8_UNORM);
                materialSurfaces_[i].normal = createTexture(128u, 128u, set.normal, VK_FORMAT_R8G8B8A8_UNORM);
                materialSurfaces_[i].roughnessAo = createTexture(128u, 128u, set.roughnessAo, VK_FORMAT_R8G8B8A8_UNORM);
            }

            contentLayerReady_ = true;
            std::cout << "[vulkan] content layer ready: environment " << radiance.width << "x" << radiance.height
                      << " x" << radiance.mipCount() << " levels (" << radiance.totalBytes() << " B), irradiance 32x16, "
                      << materialSurfaces_.size() << " materials x 3 surface maps (128x128)\n";
        } catch (const std::exception& error) {
            std::cerr << "[vulkan] content layer unavailable (" << error.what() << "); materials fall back to white\n";
            contentLayerReady_ = false;
        }
    }

    // ---------------------------------------------------------------------------------------
    // Baked lightmap: bakeLightmapIrradiance() -> encodeLightmapRgba8() -> planTextureUpload() ->
    // a sampled material texture. The bake is a real hemisphere bake (occluders supported); the demo
    // scene bakes the light rig over the stage plane with no occluder geometry wired in, which the
    // docs state rather than hide.
    // ---------------------------------------------------------------------------------------
    void ensureLightmap() {
        if (lightmapReady_) return;
        if (device_ == VK_NULL_HANDLE) return;
        try {
            const sakura::Vec3 up{0.0f, 1.0f, 0.0f};
            const sakura::renderer::LightmapGrid grid = sakura::renderer::makeLightmapGrid(
                sakura::Vec3{-kLightmapHalfExtent, kLightmapPlaneHeight, -kLightmapHalfExtent},
                sakura::Vec3{1.0f, 0.0f, 0.0f}, sakura::Vec3{0.0f, 0.0f, 1.0f},
                kLightmapHalfExtent * 2.0f, kLightmapHalfExtent * 2.0f, up,
                kLightmapResolution, kLightmapResolution);

            const std::vector<sakura::renderer::BakeLight> lights = sakura::renderer::stageBakeLights();
            const std::vector<sakura::renderer::BakeOccluder> occluders = sakura::renderer::stageBakeOccluders();

            sakura::renderer::BakeSettings bake{};
            bake.hemisphereSamples = 32;
            bake.ambient = 0.0f;
            const std::vector<sakura::Vec3> irradiance = sakura::renderer::bakeLightmapIrradiance(
                grid.positions, grid.normals, lights, occluders, bake);
            if (irradiance.size() != grid.positions.size()) throw std::runtime_error("lightmap bake produced no texels");

            const std::vector<std::uint8_t> rgba = sakura::renderer::encodeLightmapRgba8(irradiance, {});
            sakura::ImportedTexture imported{};
            imported.width = grid.width;
            imported.height = grid.height;
            imported.format = sakura::TextureFormat::Rgba8;
            imported.sourceChannelCount = 4;
            imported.mips.push_back({grid.width, grid.height, 0u, static_cast<std::uint32_t>(rgba.size())});
            imported.payload = rgba;

            const sakura::TextureUploadPlan plan = sakura::planTextureUpload(imported);
            if (!plan.valid) throw std::runtime_error("lightmap upload plan rejected the bake: " + plan.error);
            if (plan.totalBytes != rgba.size()) throw std::runtime_error("lightmap upload plan sized the bake wrong");

            // The bake is colour, so sRGB; the plan supplies the extent and the format family.
            lightmapTexture_ = createTexture(plan.width, plan.height, imported.payload,
                vkFormatForGpuTexture(plan.format, true), VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
            lightmapReady_ = lightmapTexture_.image.image != VK_NULL_HANDLE;

            float peak = 0.0f;
            for (const sakura::Vec3& texel : irradiance) peak = std::max({peak, texel.x, texel.y, texel.z});
            std::cout << "[vulkan] lightmap baked: " << plan.width << "x" << plan.height << " "
                      << sakura::gpuTextureFormatVulkanName(plan.format) << ", " << plan.totalBytes
                      << " bytes through the TextureUpload plan, peak irradiance " << peak << "\n";
        } catch (const std::exception& error) {
            std::cerr << "[vulkan] lightmap bake unavailable (" << error.what()
                      << "); materials keep the analytic ambient term\n";
            lightmapReady_ = false;
        }
    }

    void recordVirtualTextureSampling(VkCommandBuffer commandBuffer) {
        if (!vtReady_ || vtPipeline_ == VK_NULL_HANDLE) return;
        // Reset the atomic counter: the shader appends this frame's misses on top.
        const std::uint32_t zero = 0u;
        writeBuffer(vtFeedback_, &zero, sizeof(zero));
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);

        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, vtPipeline_);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, vtPipelineLayout_, 0, 1, &vtSet_, 0, nullptr);
        VtPushConstants push{};
        push.imageSize = {static_cast<float>(vtResolvedSize_), static_cast<float>(vtResolvedSize_)};
        push.wantedMip = 2u;
        push.pageSize = vtPageSize_;
        push.tilesPerRow = vtTilesPerRow_;
        push.atlasSize = vtAtlasSize_;
        push.maxFeedback = kMaxVtFeedback;
        vkCmdPushConstants(commandBuffer, vtPipelineLayout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
        vkCmdDispatch(commandBuffer, (vtResolvedSize_ + 7u) / 8u, (vtResolvedSize_ + 7u) / 8u, 1);

        VkMemoryBarrier toFragment{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        toFragment.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        toFragment.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &toFragment, 0, nullptr, 0, nullptr);
    }

    // ---------------------------------------------------------------------------------------
    // Compute post-fx chain: GTAO -> bokeh DOF (which also applies the occlusion) -> TAA resolve.
    //
    // The passes run between the scene render pass and the tone-mapped composite, and the composite
    // then samples the chain's resolved RGBA16F image instead of the raw scene colour. Set
    // SAKURA_VULKAN_POSTFX=0 to keep the in-shader approximations; a missing .spv or a failed
    // pipeline create falls back the same way instead of taking the frame down.
    // ---------------------------------------------------------------------------------------
    VkDescriptorSetLayout createPostFxSetLayout(const std::vector<VkDescriptorType>& types) {
        std::vector<VkDescriptorSetLayoutBinding> bindings(types.size());
        for (std::size_t i = 0; i < types.size(); ++i) {
            bindings[i].binding = static_cast<std::uint32_t>(i);
            bindings[i].descriptorType = types[i];
            bindings[i].descriptorCount = 1;
            bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        }
        VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        info.bindingCount = static_cast<std::uint32_t>(bindings.size());
        info.pBindings = bindings.data();
        VkDescriptorSetLayout layout = VK_NULL_HANDLE;
        checkVk(vkCreateDescriptorSetLayout(device_, &info, nullptr, &layout), "vkCreateDescriptorSetLayout(postFx)");
        return layout;
    }

    VkPipelineLayout createPostFxPipelineLayout(VkDescriptorSetLayout setLayout, std::uint32_t pushSize) {
        VkPushConstantRange range{};
        range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        range.offset = 0;
        range.size = pushSize;
        VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        info.setLayoutCount = 1;
        info.pSetLayouts = &setLayout;
        info.pushConstantRangeCount = 1;
        info.pPushConstantRanges = &range;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        checkVk(vkCreatePipelineLayout(device_, &info, nullptr, &layout), "vkCreatePipelineLayout(postFx)");
        return layout;
    }

    VkPipeline createComputePipeline(const std::string& file, VkPipelineLayout layout) {
        VkShaderModule module = createShaderModule(file);
        VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        info.stage.module = module;
        info.stage.pName = "main";
        info.layout = layout;
        VkPipeline pipeline = VK_NULL_HANDLE;
        const VkResult result = vkCreateComputePipelines(device_, pipelineCache_, 1, &info, nullptr, &pipeline);
        vkDestroyShaderModule(device_, module, nullptr);
        checkVk(result, "vkCreateComputePipelines(postFx)");
        return pipeline;
    }

    // Post-fx images live in VK_IMAGE_LAYOUT_GENERAL for their whole life: they are written with
    // imageStore and sampled straight afterwards, and skipping the per-frame layout round-trips
    // keeps the barrier list down to memory barriers between dispatches.
    VkDescriptorImageInfo postFxSampledInfo(const ImageResource& image) const {
        VkDescriptorImageInfo info{};
        info.sampler = offscreenSampler_;
        info.imageView = image.view;
        info.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        return info;
    }

    VkDescriptorImageInfo postFxStorageInfo(const ImageResource& image) const {
        VkDescriptorImageInfo info{};
        info.imageView = image.view;
        info.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        return info;
    }

    static VkWriteDescriptorSet postFxWrite(VkDescriptorSet set, std::uint32_t binding, VkDescriptorType type,
                                            const VkDescriptorImageInfo* image, const VkDescriptorBufferInfo* buffer) {
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = set;
        write.dstBinding = binding;
        write.descriptorCount = 1;
        write.descriptorType = type;
        write.pImageInfo = image;
        write.pBufferInfo = buffer;
        return write;
    }

    void createPostFxImages() {
        const std::uint32_t width = std::max(1u, swapchainExtent_.width);
        const std::uint32_t height = std::max(1u, swapchainExtent_.height);
        const VkImageUsageFlags usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        postFxVelocity_ = createImage(width, height, VK_FORMAT_R16G16_SFLOAT, usage, VK_IMAGE_ASPECT_COLOR_BIT, "postfx.motion");
        postFxAo_ = createImage(width, height, VK_FORMAT_R32_SFLOAT, usage, VK_IMAGE_ASPECT_COLOR_BIT, "postfx.ao");
        postFxDofColor_ = createImage(width, height, hdrFormat_, usage, VK_IMAGE_ASPECT_COLOR_BIT, "postfx.color");
        for (std::size_t i = 0; i < postFxResolved_.size(); ++i) {
            postFxResolved_[i] = createImage(width, height, hdrFormat_, usage, VK_IMAGE_ASPECT_COLOR_BIT, "postfx.resolved");
            postFxHistoryDepth_[i] = createImage(width, height, VK_FORMAT_R32_SFLOAT, usage, VK_IMAGE_ASPECT_COLOR_BIT, "postfx.history");
        }
        const std::array<ImageResource*, 7> images{&postFxVelocity_, &postFxAo_, &postFxDofColor_,
            &postFxResolved_[0], &postFxResolved_[1], &postFxHistoryDepth_[0], &postFxHistoryDepth_[1]};
        for (ImageResource* image : images) {
            initializeImageLayout(*image, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        }
        for (std::size_t f = 0; f < postFxRig_.size(); ++f) {
            if (postFxRig_[f].buffer != VK_NULL_HANDLE) continue;
            postFxRig_[f] = createBuffer(sizeof(PostFxRig), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        }
        postFxHistoryValid_ = false;
        postFxParity_ = 0;
    }

    void writePostFxDescriptors() {
        const VkDescriptorImageInfo gbufferSample = offscreenDescriptor(hdrGBuffer_);
        const VkDescriptorImageInfo sceneSample = offscreenDescriptor(hdrScene_);
        const VkDescriptorImageInfo velocityStore = postFxStorageInfo(postFxVelocity_);
        const VkDescriptorImageInfo aoStore = postFxStorageInfo(postFxAo_);
        const VkDescriptorImageInfo aoSample = postFxSampledInfo(postFxAo_);
        const VkDescriptorImageInfo dofStore = postFxStorageInfo(postFxDofColor_);
        const VkDescriptorImageInfo dofSample = postFxSampledInfo(postFxDofColor_);
        const VkDescriptorImageInfo velocitySample = postFxSampledInfo(postFxVelocity_);
        const std::array<VkDescriptorImageInfo, 2> resolvedStore{postFxStorageInfo(postFxResolved_[0]),
                                                                 postFxStorageInfo(postFxResolved_[1])};
        const std::array<VkDescriptorImageInfo, 2> resolvedSample{postFxSampledInfo(postFxResolved_[0]),
                                                                  postFxSampledInfo(postFxResolved_[1])};
        const std::array<VkDescriptorImageInfo, 2> historyDepthStore{postFxStorageInfo(postFxHistoryDepth_[0]),
                                                                     postFxStorageInfo(postFxHistoryDepth_[1])};
        const std::array<VkDescriptorImageInfo, 2> historyDepthSample{postFxSampledInfo(postFxHistoryDepth_[0]),
                                                                      postFxSampledInfo(postFxHistoryDepth_[1])};

        VkDescriptorImageInfo shadowSample = offscreenDescriptor(shadowMap_);
        shadowSample.sampler = postShadowSampler_;
        shadowSample.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

        for (std::size_t f = 0; f < postFxRig_.size(); ++f) {
            const VkDescriptorBufferInfo rigInfo{postFxRig_[f].buffer, 0, sizeof(PostFxRig)};
            const VkDescriptorBufferInfo decalInfo{postDecalBuffer_[f].buffer, 0,
                sizeof(PostDecalHeader) + kMaxPostDecals * sizeof(PostDecalGpu)};

            std::array<VkWriteDescriptorSet, 3> motionWrites{};
            motionWrites[0] = postFxWrite(postFxVelocitySet_[f], 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &gbufferSample, nullptr);
            motionWrites[1] = postFxWrite(postFxVelocitySet_[f], 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &velocityStore, nullptr);
            motionWrites[2] = postFxWrite(postFxVelocitySet_[f], 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &rigInfo);
            vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(motionWrites.size()), motionWrites.data(), 0, nullptr);

            std::array<VkWriteDescriptorSet, 3> gtaoWrites{};
            gtaoWrites[0] = postFxWrite(postFxGtaoSet_[f], 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &gbufferSample, nullptr);
            gtaoWrites[1] = postFxWrite(postFxGtaoSet_[f], 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &aoStore, nullptr);
            gtaoWrites[2] = postFxWrite(postFxGtaoSet_[f], 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &rigInfo);
            vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(gtaoWrites.size()), gtaoWrites.data(), 0, nullptr);

            // Two TAA variants per frame: parity decides which resolved image is the history.
            for (std::uint32_t parity = 0; parity < 2; ++parity) {
                std::array<VkWriteDescriptorSet, 7> taaWrites{};
                taaWrites[0] = postFxWrite(postFxTaaSet_[f][parity], 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &dofSample, nullptr);
                taaWrites[1] = postFxWrite(postFxTaaSet_[f][parity], 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &resolvedSample[parity ^ 1u], nullptr);
                taaWrites[2] = postFxWrite(postFxTaaSet_[f][parity], 2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &gbufferSample, nullptr);
                taaWrites[3] = postFxWrite(postFxTaaSet_[f][parity], 3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &historyDepthSample[parity ^ 1u], nullptr);
                taaWrites[4] = postFxWrite(postFxTaaSet_[f][parity], 4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &velocitySample, nullptr);
                taaWrites[5] = postFxWrite(postFxTaaSet_[f][parity], 5, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &resolvedStore[parity], nullptr);
                taaWrites[6] = postFxWrite(postFxTaaSet_[f][parity], 6, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &historyDepthStore[parity], nullptr);
                vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(taaWrites.size()), taaWrites.data(), 0, nullptr);
            }

            // Composite variants: [0] = DOF only, [1] = resolved[0], [2] = resolved[1].
            const VkDescriptorBufferInfo sceneBufferInfo{frames_[f].sceneUniform.buffer, 0, sizeof(SceneUniform)};
            std::array<const VkDescriptorImageInfo*, 3> compositeColors{&dofSample, &resolvedSample[0], &resolvedSample[1]};
            for (std::uint32_t variant = 0; variant < 3; ++variant) {
    std::array<VkWriteDescriptorSet, 5> compositeWrites{};
                compositeWrites[0] = postFxWrite(postFxCompositeSet_[f][variant], 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, compositeColors[variant], nullptr);
                compositeWrites[1] = postFxWrite(postFxCompositeSet_[f][variant], 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &gbufferSample, nullptr);
                compositeWrites[2] = postFxWrite(postFxCompositeSet_[f][variant], 2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &sceneBufferInfo);
                compositeWrites[3] = postFxWrite(postFxCompositeSet_[f][variant], 3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &shadowSample, nullptr);
                compositeWrites[4] = postFxWrite(postFxCompositeSet_[f][variant], 4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &decalInfo);
                vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(compositeWrites.size()), compositeWrites.data(), 0, nullptr);
            }
        }

        std::array<VkWriteDescriptorSet, 4> dofWrites{};
        dofWrites[0] = postFxWrite(postFxDofSet_, 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &sceneSample, nullptr);
        dofWrites[1] = postFxWrite(postFxDofSet_, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &gbufferSample, nullptr);
        dofWrites[2] = postFxWrite(postFxDofSet_, 2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &dofStore, nullptr);
        dofWrites[3] = postFxWrite(postFxDofSet_, 3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &aoSample, nullptr);
        vkUpdateDescriptorSets(device_, static_cast<std::uint32_t>(dofWrites.size()), dofWrites.data(), 0, nullptr);
    }

    void ensurePostFxChain() {
        postFxReady_ = false;
        postFxEnabled_ = true;
        if (const char* flag = std::getenv("SAKURA_VULKAN_POSTFX")) {
            postFxEnabled_ = std::string(flag) != "0" && std::string(flag) != "false";
        }
        if (device_ == VK_NULL_HANDLE || descriptorPool_ == VK_NULL_HANDLE || offscreenSampler_ == VK_NULL_HANDLE) return;
        if (!postFxEnabled_) {
            std::cout << "[vulkan] compute post-fx disabled (SAKURA_VULKAN_POSTFX=0)\n";
            return;
        }

        try {
            createPostFxLayouts();
            createPostFxImages();
            destroyPostFxPipelines();

            postFxVelocityPipeline_ = createComputePipeline("post_velocity", postFxVelocityPipelineLayout_);
            postFxGtaoPipeline_ = createComputePipeline("post_gtao", postFxGtaoPipelineLayout_);
            postFxDofPipeline_ = createComputePipeline("post_bokeh_dof", postFxDofPipelineLayout_);
            postFxTaaPipeline_ = createComputePipeline("taa_resolve", postFxTaaPipelineLayout_);

            for (std::size_t f = 0; f < postFxRig_.size(); ++f) {
                if (postFxVelocitySet_[f] == VK_NULL_HANDLE) postFxVelocitySet_[f] = allocateDescriptorSet(postFxVelocitySetLayout_);
                if (postFxGtaoSet_[f] == VK_NULL_HANDLE) postFxGtaoSet_[f] = allocateDescriptorSet(postFxGtaoSetLayout_);
                for (std::uint32_t parity = 0; parity < 2; ++parity) {
                    if (postFxTaaSet_[f][parity] == VK_NULL_HANDLE) postFxTaaSet_[f][parity] = allocateDescriptorSet(postFxTaaSetLayout_);
                }
                for (std::uint32_t variant = 0; variant < 3; ++variant) {
                    if (postFxCompositeSet_[f][variant] == VK_NULL_HANDLE) {
                        postFxCompositeSet_[f][variant] = allocateDescriptorSet(postSetLayout_);
                    }
                }
            }
            if (postFxDofSet_ == VK_NULL_HANDLE) postFxDofSet_ = allocateDescriptorSet(postFxDofSetLayout_);

            writePostFxDescriptors();
            postFxReady_ = true;
            std::cout << "[vulkan] compute post-fx chain ready: GTAO + bokeh DOF + TAA\n";
        } catch (const std::exception& error) {
            std::cerr << "[vulkan] compute post-fx unavailable (" << error.what()
                      << "); falling back to the in-shader passes\n";
            destroyPostFxPipelines();
            postFxReady_ = false;
        }
    }

    void createPostFxLayouts() {
        if (postFxVelocitySetLayout_ != VK_NULL_HANDLE) return;
        const VkDescriptorType samplerType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        const VkDescriptorType storageType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        const VkDescriptorType bufferType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        postFxVelocitySetLayout_ = createPostFxSetLayout({samplerType, storageType, bufferType});
        postFxGtaoSetLayout_ = createPostFxSetLayout({samplerType, storageType, bufferType});
        postFxDofSetLayout_ = createPostFxSetLayout({samplerType, samplerType, storageType, samplerType});
        postFxTaaSetLayout_ = createPostFxSetLayout({samplerType, samplerType, samplerType, samplerType,
                                                     samplerType, storageType, storageType});
        postFxVelocityPipelineLayout_ = createPostFxPipelineLayout(postFxVelocitySetLayout_, sizeof(PostFxVelocityPush));
        postFxGtaoPipelineLayout_ = createPostFxPipelineLayout(postFxGtaoSetLayout_, sizeof(PostFxGtaoPush));
        postFxDofPipelineLayout_ = createPostFxPipelineLayout(postFxDofSetLayout_, sizeof(PostFxDofPush));
        postFxTaaPipelineLayout_ = createPostFxPipelineLayout(postFxTaaSetLayout_, sizeof(PostFxTaaPush));
    }

    void destroyPostFxPipelines() noexcept {
        if (device_ == VK_NULL_HANDLE) return;
        const std::array<VkPipeline*, 4> pipelines{&postFxVelocityPipeline_, &postFxGtaoPipeline_,
                                                   &postFxDofPipeline_, &postFxTaaPipeline_};
        for (VkPipeline* pipeline : pipelines) {
            if (*pipeline != VK_NULL_HANDLE) vkDestroyPipeline(device_, *pipeline, nullptr);
            *pipeline = VK_NULL_HANDLE;
        }
    }

    void destroyPostFxImages() noexcept {
        for (ImageResource& image : postFxResolved_) destroyImage(image);
        for (ImageResource& image : postFxHistoryDepth_) destroyImage(image);
        destroyImage(postFxVelocity_);
        destroyImage(postFxAo_);
        destroyImage(postFxDofColor_);
        postFxHistoryValid_ = false;
    }

    void destroyPostFxResources() noexcept {
        destroyPostFxPipelines();
        if (device_ != VK_NULL_HANDLE) {
            const std::array<VkDescriptorSetLayout*, 4> setLayouts{&postFxVelocitySetLayout_, &postFxGtaoSetLayout_,
                                                                    &postFxDofSetLayout_, &postFxTaaSetLayout_};
            for (VkDescriptorSetLayout* layout : setLayouts) {
                if (*layout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(device_, *layout, nullptr);
                *layout = VK_NULL_HANDLE;
            }
            const std::array<VkPipelineLayout*, 4> pipelineLayouts{&postFxVelocityPipelineLayout_, &postFxGtaoPipelineLayout_,
                                                                   &postFxDofPipelineLayout_, &postFxTaaPipelineLayout_};
            for (VkPipelineLayout* layout : pipelineLayouts) {
                if (*layout != VK_NULL_HANDLE) vkDestroyPipelineLayout(device_, *layout, nullptr);
                *layout = VK_NULL_HANDLE;
            }
        }
        for (BufferResource& buffer : postFxRig_) destroyBuffer(buffer);
        postFxReady_ = false;
    }

    bool postFxActive() const noexcept { return postFxReady_ && postFxEnabled_; }

    // Records the chain. Called between the scene pass and the composite, with the G-buffer and the
    // scene colour already in SHADER_READ_ONLY_OPTIMAL.
    // Six stickers on the stage floor. Kept data-side (not baked into the shader) so the same set can
    // later come from a scene node list; `SAKURA_VULKAN_DECALS=0` writes a zero count instead.
    void writePostDecalBuffer(std::size_t frameIndex) {
        struct DemoDecal {
            Vec3 center;
            float size;
            float yawRadians;
            Vec4 tint;
            std::uint32_t shape;
        };
        const std::array<DemoDecal, 6> decals{{
            {{-4.2f, 0.03f, 2.6f}, 1.15f, 0.35f, {0.90f, 0.15f, 0.25f, 0.85f}, 0u},
            {{3.7f, 0.03f, -3.1f}, 1.35f, -0.6f, {0.16f, 0.84f, 0.77f, 0.80f}, 1u},
            {{0.2f, 0.03f, 4.4f}, 1.05f, 0.0f, {0.96f, 0.73f, 0.23f, 0.78f}, 2u},
            {{4.9f, 0.03f, 2.2f}, 0.90f, 1.1f, {0.78f, 0.66f, 1.00f, 0.72f}, 0u},
            {{-3.9f, 0.03f, -4.0f}, 1.20f, -0.25f, {0.98f, 0.55f, 0.62f, 0.70f}, 1u},
            {{-1.6f, 0.03f, -1.9f}, 0.85f, 0.8f, {0.62f, 0.92f, 0.99f, 0.66f}, 2u},
        }};

        PostDecalHeader header{};
        header.count = decalsEnabled_ ? static_cast<std::uint32_t>(decals.size()) : 0u;
        std::array<PostDecalGpu, kMaxPostDecals> items{};
        for (std::size_t i = 0; i < decals.size() && i < items.size(); ++i) {
            const DemoDecal& decal = decals[i];
            // The volume is a flattened cube: wide on the floor, shallow vertically, so the sticker
            // also climbs the bottom of anything standing inside it.
            const Mat4 toWorld = translation(decal.center) * rotationY(decal.yawRadians) *
                                 scaling({decal.size, decal.size * 0.35f, decal.size});
            items[i].worldToDecal = inverse(toWorld);
            items[i].tint = decal.tint;
            items[i].params = {static_cast<float>(decal.shape), 0.0f, 0.0f, 0.0f};
        }
        // One upload: header then the stride-aligned decal array.
        std::vector<std::uint8_t> payload(sizeof(PostDecalHeader) + sizeof(items));
        std::memcpy(payload.data(), &header, sizeof(header));
        std::memcpy(payload.data() + sizeof(PostDecalHeader), items.data(), sizeof(items));
        writeBuffer(postDecalBuffer_[frameIndex], payload.data(), payload.size());
    }

    void recordPostFx(VkCommandBuffer commandBuffer, std::size_t frameIndex, float elapsedSeconds) {
        const SceneUniform scene = makeSceneUniform(elapsedSeconds);
        PostFxRig rig{};
        rig.previousViewProj = previousViewProjectionValid_ ? previousViewProjection_ : scene.viewProj;
        rig.currentViewProj = scene.viewProj;
        rig.inverseViewProj = inverse(scene.viewProj);
        rig.cameraPosition = scene.cameraPos;
        writeBuffer(postFxRig_[frameIndex], &rig, sizeof(rig));

        const std::uint32_t width = std::max(1u, swapchainExtent_.width);
        const std::uint32_t height = std::max(1u, swapchainExtent_.height);
        const std::uint32_t groupsX = (width + 7u) / 8u;
        const std::uint32_t groupsY = (height + 7u) / 8u;
        const bool runTaa = aaEnabled_;

        VkMemoryBarrier readyForCompute{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        readyForCompute.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT;
        readyForCompute.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(commandBuffer,
            VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &readyForCompute, 0, nullptr, 0, nullptr);

        const auto computeToCompute = [&]() {
            VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
            vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
        };

        // 1. camera motion vectors from the previous frame's view-projection
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, postFxVelocityPipeline_);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, postFxVelocityPipelineLayout_,
            0, 1, &postFxVelocitySet_[frameIndex], 0, nullptr);
        PostFxVelocityPush motionPush{};
        motionPush.imageSize = {static_cast<float>(width), static_cast<float>(height)};
        vkCmdPushConstants(commandBuffer, postFxVelocityPipelineLayout_, VK_SHADER_STAGE_COMPUTE_BIT,
            0, sizeof(motionPush), &motionPush);
        vkCmdDispatch(commandBuffer, groupsX, groupsY, 1);
        computeToCompute();

        // 2. GTAO visibility
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, postFxGtaoPipeline_);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, postFxGtaoPipelineLayout_,
            0, 1, &postFxGtaoSet_[frameIndex], 0, nullptr);
        PostFxGtaoPush gtaoPush{};
        gtaoPush.imageSize = {static_cast<float>(width), static_cast<float>(height)};
        vkCmdPushConstants(commandBuffer, postFxGtaoPipelineLayout_, VK_SHADER_STAGE_COMPUTE_BIT,
            0, sizeof(gtaoPush), &gtaoPush);
        vkCmdDispatch(commandBuffer, groupsX, groupsY, 1);
        computeToCompute();

        // 3. bokeh DOF, which also multiplies the occlusion into the frame
        vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, postFxDofPipeline_);
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, postFxDofPipelineLayout_,
            0, 1, &postFxDofSet_, 0, nullptr);
        PostFxDofPush dofPush{};
        dofPush.imageSize = {static_cast<float>(width), static_cast<float>(height)};
        dofPush.maxCocPixels = 5.5f; // matches makePostParams() so toggling the chain does not jump
        dofPush.imageHeightPixels = static_cast<float>(height);
        vkCmdPushConstants(commandBuffer, postFxDofPipelineLayout_, VK_SHADER_STAGE_COMPUTE_BIT,
            0, sizeof(dofPush), &dofPush);
        vkCmdDispatch(commandBuffer, groupsX, groupsY, 1);
        computeToCompute();

        if (runTaa) {
            // 4. TAA resolve: history = the other parity, written two frames ago
            const std::uint32_t parity = postFxParity_;
            vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, postFxTaaPipeline_);
            vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_COMPUTE, postFxTaaPipelineLayout_,
                0, 1, &postFxTaaSet_[frameIndex][parity], 0, nullptr);
            PostFxTaaPush taaPush{};
            taaPush.imageSize = {static_cast<float>(width), static_cast<float>(height)};
            taaPush.historyValid = postFxHistoryValid_ ? 1 : 0;
            vkCmdPushConstants(commandBuffer, postFxTaaPipelineLayout_, VK_SHADER_STAGE_COMPUTE_BIT,
                0, sizeof(taaPush), &taaPush);
            vkCmdDispatch(commandBuffer, groupsX, groupsY, 1);
            postFxHistoryValid_ = true;
            postFxFrameSet_ = postFxCompositeSet_[frameIndex][1 + parity];
        } else {
            postFxFrameSet_ = postFxCompositeSet_[frameIndex][0];
        }

        VkMemoryBarrier computeToComposite{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        computeToComposite.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        computeToComposite.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(commandBuffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &computeToComposite, 0, nullptr, 0, nullptr);

        previousViewProjection_ = scene.viewProj;
        previousViewProjectionValid_ = true;
        if (runTaa) postFxParity_ ^= 1u;
    }

    void createPresentReadySemaphores() {
        VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        presentReady_.assign(swapchainImages_.size(), VK_NULL_HANDLE);
        for (VkSemaphore& semaphore : presentReady_) {
            checkVk(vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &semaphore), "vkCreateSemaphore(presentReady)");
        }
    }

    void destroyPresentReadySemaphores() noexcept {
        if (device_ != VK_NULL_HANDLE) {
            for (VkSemaphore semaphore : presentReady_) {
                if (semaphore != VK_NULL_HANDLE) vkDestroySemaphore(device_, semaphore, nullptr);
            }
        }
        presentReady_.clear();
    }

    void createSyncObjects() {
        VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        for (FrameResource& frame : frames_) {
            checkVk(vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &frame.imageAvailable), "vkCreateSemaphore(imageAvailable)");
            checkVk(vkCreateFence(device_, &fenceInfo, nullptr, &frame.inFlight), "vkCreateFence");
        }
        createPresentReadySemaphores();
    }

    bool keyDown(int key) const {
        return window_ && glfwGetKey(window_, key) == GLFW_PRESS;
    }

    bool keyPressed(int key) {
        if (key < 0 || key >= static_cast<int>(previousKeys_.size())) return false;
        const bool down = keyDown(key);
        const bool pressed = down && !previousKeys_[static_cast<std::size_t>(key)];
        previousKeys_[static_cast<std::size_t>(key)] = down;
        return pressed;
    }

    void updateInput(float deltaSeconds) {
        if (keyPressed(GLFW_KEY_ESCAPE)) glfwSetWindowShouldClose(window_, GLFW_TRUE);
        if (keyPressed(GLFW_KEY_F1)) debugMode_ = (debugMode_ + 1) % 8;
        if (keyPressed(GLFW_KEY_F2)) rtxTier_ = (rtxTier_ + 1) % 3;
        if (keyPressed(GLFW_KEY_V)) vfxType_ = (vfxType_ + 1) % 7;
        if (keyPressed(GLFW_KEY_0)) vfxType_ = 0;
        for (int key = GLFW_KEY_1; key <= GLFW_KEY_6; ++key) {
            if (keyPressed(key)) vfxType_ = key - GLFW_KEY_0;
        }
        if (keyPressed(GLFW_KEY_T)) {
            toneMapMode_ = (toneMapMode_ + 1) % 7;
            hdr10SwapchainRequested_ = (toneMapMode_ == 6);
        }
        if (keyPressed(GLFW_KEY_K)) {
            // The clock: half an hour per press, wrapping around the day. Everything in the sky, the
            // key light and the shadow frustum follows.
            skySettings_.timeOfDayHours += 0.5f;
            if (skySettings_.timeOfDayHours < 0.0f) skySettings_.timeOfDayHours += 24.0f;
            if (skySettings_.timeOfDayHours >= 24.0f) skySettings_.timeOfDayHours -= 24.0f;
        }
        if (keyPressed(GLFW_KEY_J)) {
            // J rewinds the clock by half an hour (K advances it).
            skySettings_.timeOfDayHours -= 0.5f;
            if (skySettings_.timeOfDayHours < 0.0f) skySettings_.timeOfDayHours += 24.0f;
        }
        if (keyPressed(GLFW_KEY_M)) matcapEnabled_ = !matcapEnabled_;
        if (keyPressed(GLFW_KEY_B)) blushEnabled_ = !blushEnabled_;
        if (keyPressed(GLFW_KEY_G)) dofEnabled_ = !dofEnabled_;
        if (keyPressed(GLFW_KEY_H)) shadowsEnabled_ = !shadowsEnabled_;
        if (keyPressed(GLFW_KEY_P)) pulseEnabled_ = !pulseEnabled_;
        if (keyPressed(GLFW_KEY_A)) aaEnabled_ = !aaEnabled_;
        if (keyPressed(GLFW_KEY_C)) capsuleShadowsEnabled_ = !capsuleShadowsEnabled_;
        if (keyPressed(GLFW_KEY_O)) cartoonOutlineEnabled_ = !cartoonOutlineEnabled_;
        if (keyPressed(GLFW_KEY_L)) lookAtCameraEnabled_ = !lookAtCameraEnabled_;
        if (keyPressed(GLFW_KEY_F)) animeRig_.expressions.forceTalking = !animeRig_.expressions.forceTalking;
        if (keyPressed(GLFW_KEY_R)) animeRig_.springs.resetAll(animeRig_.lastRootMatrix, animeRig_.lastHeadMatrix);
        if (keyPressed(GLFW_KEY_E)) {
            static constexpr std::array<anime::ExpressionPreset, 6> kPresets{
                anime::ExpressionPreset::Happy, anime::ExpressionPreset::Surprised,
                anime::ExpressionPreset::Angry, anime::ExpressionPreset::Sad,
                anime::ExpressionPreset::Relaxed, anime::ExpressionPreset::Neutral};
            emotionIndex_ = (emotionIndex_ + 1) % static_cast<int>(kPresets.size());
            animeRig_.config.activeEmotion = kPresets[static_cast<std::size_t>(emotionIndex_)];
            animeRig_.applyConfig(animeRig_.config);
        }

        const float cameraSpeed = 1.15f * deltaSeconds;
        if (keyDown(GLFW_KEY_LEFT)) orbitYaw_ -= cameraSpeed;
        if (keyDown(GLFW_KEY_RIGHT) || keyDown(GLFW_KEY_D)) orbitYaw_ += cameraSpeed;
        if (keyDown(GLFW_KEY_UP)) orbitPitch_ = std::min(1.15f, orbitPitch_ + cameraSpeed);
        if (keyDown(GLFW_KEY_DOWN)) orbitPitch_ = std::max(-0.12f, orbitPitch_ - cameraSpeed);
        if (keyDown(GLFW_KEY_W)) orbitDistance_ = std::max(2.2f, orbitDistance_ - deltaSeconds * 2.0f);
        if (keyDown(GLFW_KEY_S)) orbitDistance_ = std::min(10.5f, orbitDistance_ + deltaSeconds * 2.0f);
    }

    Vec3 currentCameraPosition() const noexcept {
        const Vec3 target{0.0f, 1.38f, 0.0f};
        const float cp = std::cos(orbitPitch_);
        return {
            target.x + std::sin(orbitYaw_) * cp * orbitDistance_,
            target.y + std::sin(orbitPitch_) * orbitDistance_,
            target.z + std::cos(orbitYaw_) * cp * orbitDistance_};
    }

    SceneUniform makeSceneUniform(float elapsedSeconds) const {
        SceneUniform scene{};
        const Vec3 target{0.0f, 1.38f, 0.0f};
        const Vec3 cameraPosition = currentCameraPosition();
        const float aspect = static_cast<float>(swapchainExtent_.width) / static_cast<float>(std::max(swapchainExtent_.height, 1u));
        scene.view = lookAt(cameraPosition, target, {0.0f, 1.0f, 0.0f});
        scene.proj = perspective(radians(50.0f), aspect, 0.1f, 100.0f);
        scene.viewProj = scene.proj * scene.view;

        // Everything below is the anime sky model's output: the renderer owns the clock, not the colours.
        const renderer::AnimeSkyPalette skyPalette = renderer::animeSkyPalette(skySettings_);
        const renderer::AnimeSkyLighting skyLight = renderer::animeSkyLighting(skySettings_);
        const Vec3 lightTarget{0.0f, 1.0f, 0.0f};
        const Vec3 lightPosition = lightTarget + skyLight.keyDirection * 12.0f;
        const Mat4 lightView = lookAt(lightPosition, lightTarget, {0.0f, 1.0f, 0.0f});
        const Mat4 lightProjection = orthographic(-5.2f, 5.2f, -5.2f, 5.2f, 0.1f, 24.0f);
        scene.lightViewProj = lightProjection * lightView;

        scene.cameraPos = {cameraPosition.x, cameraPosition.y, cameraPosition.z, 1.0f};
        scene.lightDir = {skyLight.keyDirection.x, skyLight.keyDirection.y, skyLight.keyDirection.z, 0.0016f};
        scene.lightColor = {skyLight.keyColour.x, skyLight.keyColour.y, skyLight.keyColour.z, skyLight.keyIntensity};
        scene.fillLightDir = {-skyLight.keyDirection.x * 0.6f + 0.42f, 0.38f, -skyLight.keyDirection.z * 0.6f + 0.36f, 1.10f};
        scene.fillLightColor = {skyLight.fillColour.x, skyLight.fillColour.y, skyLight.fillColour.z, 0.78f};
        scene.backLightDir = {-0.36f, 0.52f, -0.76f, shadowsEnabled_ ? 0.82f : 0.0f};
        scene.backLightColor = {0.30f, 0.43f, 0.92f, 0.76f};
        scene.ambientColor = {skyLight.ambientColour.x, skyLight.ambientColour.y, skyLight.ambientColour.z, 0.70f};
        const Vec3 fogColour = mix(skyPalette.horizon, skyPalette.zenith, 0.55f);
        scene.fogColor = {fogColour.x, fogColour.y, fogColour.z, 0.012f};
        scene.skyTopColor = {skyPalette.zenith.x, skyPalette.zenith.y, skyPalette.zenith.z,
                             capsuleShadowsEnabled_ ? 0.82f : 0.0f};
        // .a carries the night factor to sky.frag: that shader never looks at the clock, it is told
        // how dark it is by the same model the CPU uses.
        scene.skyHorizonColor = {skyPalette.horizon.x, skyPalette.horizon.y, skyPalette.horizon.z,
                                 skyPalette.nightFactor};
        scene.skyGroundColor = {skyPalette.ground.x, skyPalette.ground.y, skyPalette.ground.z, 0.24f};
        // .z is the analytic cloud band's cover; it goes to zero when the volumetric deck is on.
        scene.renderParams0 = {1.25f, 1.15f, volumetricCloudsEnabled_ ? 0.0f : skySettings_.cloudCover, 0.58f};
        const float beat = pulseEnabled_ ? (0.5f + 0.5f * std::sin(elapsedSeconds * 4.2f)) : 0.0f;
        scene.renderParams1 = {1.15f, 0.95f, 1.0f, beat};
        scene.outlineOverride = {0.075f, 0.045f, 0.13f, cartoonOutlineEnabled_ ? 1.35f : 0.0f};
        scene.rimTintOverride = {0.60f, 0.76f, 1.0f, 0.16f};
        scene.viewportSize = {static_cast<float>(swapchainExtent_.width), static_cast<float>(swapchainExtent_.height),
            1.0f / static_cast<float>(swapchainExtent_.width), 1.0f / static_cast<float>(swapchainExtent_.height)};
        scene.debugParams = {static_cast<std::uint32_t>(debugMode_), 0u, shadowsEnabled_ ? 1u : 0u, matcapEnabled_ ? 1u : 0u};
        scene.envParams = {elapsedSeconds, volumetricCloudsEnabled_ ? volumetricCloudCoverage_ : 0.0f,
                           skySettings_.sunDiscScale,
                           skySettings_.starIntensity * skyPalette.nightFactor + 0.02f};
        scene.selectionOutline = {1.0f, 0.43f, 0.08f, 1.0f};
        // .w carries the moon phase in [0,255]; sky.frag decodes it to give the moon a terminator.
        const std::uint32_t moonPhaseByte = static_cast<std::uint32_t>(
            std::clamp(skySettings_.moonPhase, 0.0f, 1.0f) * 255.0f);
        scene.lightCounts = {1u, 1u, static_cast<std::uint32_t>(rtxTier_), moonPhaseByte};

        scene.pointLights[0].posRadius = {0.92f, 2.45f, 1.75f, 4.25f};
        scene.pointLights[0].colorInt = {1.0f, 0.30f, 0.47f, 1.70f};
        scene.areaLights[0].centerWidth = {-2.65f, 3.35f, 1.35f, 1.15f};
        scene.areaLights[0].normalHeight = {0.48f, -0.72f, -0.48f, 0.72f};
        scene.areaLights[0].rightAxis = {1.0f, 0.0f, 0.0f, 0.0f};
        scene.areaLights[0].colorInt = {0.28f, 0.54f, 1.0f, 1.05f};
        return scene;
    }

    PostParams makePostParams() const {
        const float width = static_cast<float>(swapchainExtent_.width);
        const float height = static_cast<float>(swapchainExtent_.height);
        PostParams params{};
        params.texelSize = {1.0f / width, 1.0f / height, width, height};
        const bool swapchainIsSrgb = swapchainFormat_ == VK_FORMAT_B8G8R8A8_SRGB || swapchainFormat_ == VK_FORMAT_R8G8B8A8_SRGB;
        params.grade0 = {1.12f, 1.04f, 1.08f, swapchainIsSrgb ? 1.0f : 2.2f};
        params.grade1 = {0.32f, 1.05f, 0.17f, 0.0f};
        params.flags = {static_cast<std::uint32_t>(toneMapMode_), aaEnabled_ ? 1u : 0u, 0u, 0u};
        params.dofParams = {dofEnabled_ ? 1.0f : 0.0f, 4.6f, 3.2f, 5.5f};
        params.colorGrade2 = {0.07f, 0.015f, 0.025f, 0.38f};
        return params;
    }

    DrawPushConstants makeComputedDrawPush(const anime::ComputedDrawCall& call, float elapsedSeconds,
                                           bool outlineSelection = false) const {
        DrawPushConstants push{};
        push.model = call.worldMatrix;
        push.vertexCount = meshes_[call.meshIndex].vertexCount;
        push.pad0 = outlineSelection ? 1u : 0u;
        const int activeVfx = call.isCharacter ? vfxType_ : 0;
        const float dissolve = activeVfx == 3 ? 0.26f + 0.12f * (0.5f + 0.5f * std::sin(elapsedSeconds * 0.7f)) : 0.0f;
        push.vfxParams = {static_cast<float>(activeVfx), dissolve, 0.92f,
                          (call.isCharacter && blushEnabled_) ? 0.72f : 0.0f};
        push.vfxTint = {0.19f, 0.86f, 1.0f, animeRig_.headWorldPosition.y};
        // The 2D SDF face shadow needs a VRM character with an SDF face texture; characters
        // without one keep the plain toon ramp.
        push.toonParams = (call.isCharacter && animeRig_.vrmCharacter) ? 1u : 0u;
        return push;
    }

    void bindSceneDescriptor(VkCommandBuffer commandBuffer, VkPipelineLayout layout, const FrameResource& frame) const {
        vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &frame.sceneSet, 0, nullptr);
    }

    void bindModelDescriptors(VkCommandBuffer commandBuffer, VkPipelineLayout layout, const FrameResource& frame,
                              VkDescriptorSet materialSet, bool bindAll) const {
        if (bindAll) {
            const std::array<VkDescriptorSet, 3> sets{frame.sceneSet, skinSet_, materialSet};
            vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0,
                static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
        } else {
            vkCmdBindDescriptorSets(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 2, 1, &materialSet, 0, nullptr);
        }
    }

    void bindMesh(VkCommandBuffer commandBuffer, const MeshResource& mesh) const {
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(commandBuffer, 0, 1, &mesh.vertices.buffer, &offset);
        vkCmdBindIndexBuffer(commandBuffer, mesh.indices.buffer, 0, VK_INDEX_TYPE_UINT32);
    }

    void setViewportAndScissor(VkCommandBuffer commandBuffer, VkExtent2D extent) const {
        VkViewport viewport{};
        viewport.x = 0.0f;
        viewport.y = 0.0f;
        viewport.width = static_cast<float>(extent.width);
        viewport.height = static_cast<float>(extent.height);
        viewport.minDepth = 0.0f;
        viewport.maxDepth = 1.0f;
        VkRect2D scissor{{0, 0}, extent};
        vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
        vkCmdSetScissor(commandBuffer, 0, 1, &scissor);
    }

    void recordCommandBuffer(FrameResource& frame, std::uint32_t imageIndex, float elapsedSeconds) {
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = 0;
        checkVk(vkBeginCommandBuffer(frame.commandBuffer, &begin), "vkBeginCommandBuffer(frame)");

        // Virtual texturing: fold the previous frame's page misses into the residency map, then
        // resolve the atlas through it for the materials that sample it.
        if (vtReady_) {
            drainVtFeedback();
            recordVirtualTextureSampling(frame.commandBuffer);
        }

        cmdImageBarrier(frame.commandBuffer, shadowMap_.image, VK_IMAGE_ASPECT_DEPTH_BIT,
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
            VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
        VkClearValue shadowClear{};
        shadowClear.depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo shadowBegin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        shadowBegin.renderPass = shadowRenderPass_;
        shadowBegin.framebuffer = shadowFramebuffer_;
        shadowBegin.renderArea = {{0, 0}, {kShadowMapSize, kShadowMapSize}};
        shadowBegin.clearValueCount = 1;
        shadowBegin.pClearValues = &shadowClear;
        vkCmdBeginRenderPass(frame.commandBuffer, &shadowBegin, VK_SUBPASS_CONTENTS_INLINE);
        setViewportAndScissor(frame.commandBuffer, {kShadowMapSize, kShadowMapSize});
        vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipeline_);
        const std::array<VkDescriptorSet, 2> shadowSets{frame.sceneSet, skinSet_};
        vkCmdBindDescriptorSets(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, modelPipelineLayout_, 0,
            static_cast<std::uint32_t>(shadowSets.size()), shadowSets.data(), 0, nullptr);
        for (const anime::ComputedDrawCall& call : currentDraws_) {
            if (!call.castsShadow || vfxType_ == 2) continue;
            const MeshResource& mesh = meshes_[call.meshIndex];
            if (mesh.indexCount == 0) continue;
            bindMesh(frame.commandBuffer, mesh);
            vkCmdBindDescriptorSets(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, modelPipelineLayout_, 2,
                1, &materials_[call.materialIndex].descriptor, 0, nullptr);
            DrawPushConstants push = makeComputedDrawPush(call, elapsedSeconds);
            push.vfxParams = {};
            vkCmdPushConstants(frame.commandBuffer, modelPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0, sizeof(push), &push);
            vkCmdDrawIndexed(frame.commandBuffer, mesh.indexCount, 1, 0, 0, 0);
        }
        vkCmdEndRenderPass(frame.commandBuffer);

        cmdImageBarrier(frame.commandBuffer, hdrScene_.image, VK_IMAGE_ASPECT_COLOR_BIT,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
        cmdImageBarrier(frame.commandBuffer, hdrGBuffer_.image, VK_IMAGE_ASPECT_COLOR_BIT,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);

        std::array<VkClearValue, 3> sceneClears{};
        sceneClears[0].color = {{0.05f, 0.07f, 0.14f, 1.0f}};
        sceneClears[1].color = {{0.0f, 1.0f, 0.0f, 500.0f}};
        sceneClears[2].depthStencil = {1.0f, 0};
        VkRenderPassBeginInfo sceneBegin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        sceneBegin.renderPass = sceneRenderPass_;
        sceneBegin.framebuffer = sceneFramebuffer_;
        sceneBegin.renderArea = {{0, 0}, swapchainExtent_};
        sceneBegin.clearValueCount = static_cast<std::uint32_t>(sceneClears.size());
        sceneBegin.pClearValues = sceneClears.data();
        vkCmdBeginRenderPass(frame.commandBuffer, &sceneBegin, VK_SUBPASS_CONTENTS_INLINE);
        setViewportAndScissor(frame.commandBuffer, swapchainExtent_);

        vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPipeline_);
        bindSceneDescriptor(frame.commandBuffer, scenePipelineLayout_, frame);
        vkCmdDraw(frame.commandBuffer, 3, 1, 0, 0);

        vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, floorPipeline_);
        bindSceneDescriptor(frame.commandBuffer, scenePipelineLayout_, frame);
        vkCmdDraw(frame.commandBuffer, 6, 1, 0, 0);

        // Stylized water plain around the stage: one procedural grid, Gerstner-displaced.
        if (waterPipeline_ != VK_NULL_HANDLE) {
            constexpr std::uint32_t kWaterGridQuads = 128;
            vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, waterPipeline_);
            bindSceneDescriptor(frame.commandBuffer, scenePipelineLayout_, frame);
            vkCmdDraw(frame.commandBuffer, kWaterGridQuads * kWaterGridQuads * 6u, 1, 0, 0);
        }

        const VkPipeline activeVrmPipeline = (vfxType_ == 1 || vfxType_ == 2) ? vrmVfxPipeline_ : vrmPipeline_;
        vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, activeVrmPipeline);
        const std::array<VkDescriptorSet, 2> baseModelSets{frame.sceneSet, skinSet_};
        vkCmdBindDescriptorSets(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, modelPipelineLayout_, 0,
            static_cast<std::uint32_t>(baseModelSets.size()), baseModelSets.data(), 0, nullptr);
        for (const anime::ComputedDrawCall& call : currentDraws_) {
            const MeshResource& mesh = meshes_[call.meshIndex];
            if (mesh.indexCount == 0) continue;
            if (call.isAdditiveTrail) {
                vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vrmVfxPipeline_);
            }
            bindMesh(frame.commandBuffer, mesh);
            vkCmdBindDescriptorSets(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, modelPipelineLayout_, 2,
                1, &materials_[call.materialIndex].descriptor, 0, nullptr);
            const DrawPushConstants push = makeComputedDrawPush(call, elapsedSeconds);
            vkCmdPushConstants(frame.commandBuffer, modelPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0, sizeof(push), &push);
            vkCmdDrawIndexed(frame.commandBuffer, mesh.indexCount, 1, 0, 0, 0);
            if (call.isAdditiveTrail) {
                vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, activeVrmPipeline);
            }
        }

        vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, outlinePipeline_);
        vkCmdBindDescriptorSets(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, modelPipelineLayout_, 0,
            static_cast<std::uint32_t>(baseModelSets.size()), baseModelSets.data(), 0, nullptr);
        for (const anime::ComputedDrawCall& call : currentDraws_) {
            if (!call.drawOutline) continue;
            const MeshResource& mesh = meshes_[call.meshIndex];
            if (mesh.indexCount == 0) continue;
            bindMesh(frame.commandBuffer, mesh);
            vkCmdBindDescriptorSets(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, modelPipelineLayout_, 2,
                1, &materials_[call.materialIndex].descriptor, 0, nullptr);
            const DrawPushConstants push = makeComputedDrawPush(call, elapsedSeconds);
            vkCmdPushConstants(frame.commandBuffer, modelPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0, sizeof(push), &push);
            vkCmdDrawIndexed(frame.commandBuffer, mesh.indexCount, 1, 0, 0, 0);
        }

        vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, billboardPipeline_);
        const std::array<VkDescriptorSet, 2> billboardSets{frame.sceneSet, billboardSet_};
        vkCmdBindDescriptorSets(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, billboardPipelineLayout_, 0,
            static_cast<std::uint32_t>(billboardSets.size()), billboardSets.data(), 0, nullptr);
        for (int i = 0; i < 10; ++i) {
            const float phase = elapsedSeconds * 0.42f + static_cast<float>(i) * 2.3999632f;
            const float heightCycle = std::fmod(static_cast<float>(i) * 0.31f + elapsedSeconds * 0.25f, 2.25f);
            BillboardPushConstants petal{};
            petal.posSize = {std::sin(phase) * 0.78f, 0.48f + heightCycle, std::cos(phase) * 0.68f, 0.060f + 0.012f * static_cast<float>(i % 3)};
            const bool warmPetal = (i % 3) == 0;
            petal.colorTint = warmPetal ? Vec4{1.0f, 0.72f, 0.80f, 0.78f} : Vec4{0.92f, 0.82f, 1.0f, 0.72f};
            petal.params = {phase + elapsedSeconds * 0.8f, 0.85f + 0.2f * std::sin(phase), 1.0f, 0.0f};
            vkCmdPushConstants(frame.commandBuffer, billboardPipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                0, sizeof(petal), &petal);
            vkCmdDraw(frame.commandBuffer, 6, 1, 0, 0);
        }
        vkCmdEndRenderPass(frame.commandBuffer);

        // ------------------------------------------------------------------
        // Second billboard pass: soft particles.
        //
        // The scene pass has ended, so hdrGBuffer_ is no longer an attachment and can be sampled --
        // which is exactly what a billboard drawn *inside* the scene pass cannot do. Its final layout
        // from the scene render pass is SHADER_READ_ONLY_OPTIMAL, so the fade reads real depth and the
        // puffs dissolve into the floor instead of cutting a hard edge across it.
        // ------------------------------------------------------------------
        if (softBillboardPipeline_ != VK_NULL_HANDLE && softFramebuffer_ != VK_NULL_HANDLE) {
            cmdImageBarrier(frame.commandBuffer, hdrScene_.image, VK_IMAGE_ASPECT_COLOR_BIT,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);

            VkRenderPassBeginInfo softBegin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            softBegin.renderPass = softRenderPass_;
            softBegin.framebuffer = softFramebuffer_;
            softBegin.renderArea = {{0, 0}, swapchainExtent_};
            softBegin.clearValueCount = 0;
            softBegin.pClearValues = nullptr;
            vkCmdBeginRenderPass(frame.commandBuffer, &softBegin, VK_SUBPASS_CONTENTS_INLINE);
            setViewportAndScissor(frame.commandBuffer, swapchainExtent_);
            vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, softBillboardPipeline_);
            const std::array<VkDescriptorSet, 2> softSets{frame.sceneSet, softBillboardSet_};
            vkCmdBindDescriptorSets(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, billboardPipelineLayout_, 0,
                static_cast<std::uint32_t>(softSets.size()), softSets.data(), 0, nullptr);

            // Steam and stage mist: a drifting ring plus a column, all of it intersecting the floor and
            // the props, which is the only geometry that can show what the fade does.
            for (int i = 0; i < 14; ++i) {
                const float phase = elapsedSeconds * 0.30f + static_cast<float>(i) * 2.3999632f;
                const float drift = std::fmod(static_cast<float>(i) * 0.37f + elapsedSeconds * 0.12f, 1.6f);
                BillboardPushConstants puff{};
                puff.posSize = {std::cos(phase) * 2.15f, 0.22f + drift * 0.55f, std::sin(phase) * 1.85f,
                                0.34f + 0.10f * static_cast<float>(i % 3)};
                puff.colorTint = {0.94f, 0.93f, 1.0f, 0.30f};
                puff.params = {phase * 0.4f, 1.35f, 1.0f, 0.65f};   // w = soft range in metres
                vkCmdPushConstants(frame.commandBuffer, billboardPipelineLayout_,
                    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(puff), &puff);
                vkCmdDraw(frame.commandBuffer, 6, 1, 0, 0);
            }
            for (int i = 0; i < 6; ++i) {
                BillboardPushConstants steam{};
                const float t = static_cast<float>(i) / 6.0f;
                steam.posSize = {2.35f - 1.1f * t, 0.16f + t * 0.85f, -1.15f - t * 0.5f, 0.42f + 0.18f * t};
                steam.colorTint = {1.0f, 0.97f, 0.94f, 0.26f * (1.0f - t)};
                steam.params = {0.0f, 1.15f, 1.0f, 0.85f};
                vkCmdPushConstants(frame.commandBuffer, billboardPipelineLayout_,
                    VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(steam), &steam);
                vkCmdDraw(frame.commandBuffer, 6, 1, 0, 0);
            }
            vkCmdEndRenderPass(frame.commandBuffer);
        }

        // Compute post-fx chain (GTAO -> bokeh DOF -> TAA), when it came up on this device.
        VkDescriptorSet compositeSet = frame.postSet;
        if (postFxActive()) {
            recordPostFx(frame.commandBuffer, currentFrame_, elapsedSeconds);
            if (postFxFrameSet_ != VK_NULL_HANDLE) compositeSet = postFxFrameSet_;
        }

        VkClearValue postClear{};
        postClear.color = {{0.0f, 0.0f, 0.0f, 1.0f}};
        VkRenderPassBeginInfo postBegin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        postBegin.renderPass = postRenderPass_;
        postBegin.framebuffer = postFramebuffers_[imageIndex];
        postBegin.renderArea = {{0, 0}, swapchainExtent_};
        postBegin.clearValueCount = 1;
        postBegin.pClearValues = &postClear;
        vkCmdBeginRenderPass(frame.commandBuffer, &postBegin, VK_SUBPASS_CONTENTS_INLINE);
        setViewportAndScissor(frame.commandBuffer, swapchainExtent_);
        vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, postPipeline_);
        vkCmdBindDescriptorSets(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, postPipelineLayout_, 0,
            1, &compositeSet, 0, nullptr);
        const PostParams post = makePostParams();
        vkCmdPushConstants(frame.commandBuffer, postPipelineLayout_, VK_SHADER_STAGE_FRAGMENT_BIT,
            0, sizeof(post), &post);
        vkCmdDraw(frame.commandBuffer, 3, 1, 0, 0);

        // Dual-Backend RmlUi 2D Vulkan Post-Tonemap Subpass (Premultiplied Alpha + Scissor Clip)
        if (showRmlHudOverlay_ && rmlUiPipeline_ != VK_NULL_HANDLE) {
            const RmlGpuDrawStream& uiStream = latestRmlGpuStream_;
            if (!uiStream.vertices.empty() && !uiStream.indices.empty() &&
                uiStream.vertices.size() <= 8192u && uiStream.indices.size() <= 24576u) {
                vkCmdBindPipeline(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, rmlUiPipeline_);
                const VkDeviceSize zeroOffset = 0;
                vkCmdBindVertexBuffers(frame.commandBuffer, 0, 1, &frame.rmlUiVertices.buffer, &zeroOffset);
                vkCmdBindIndexBuffer(frame.commandBuffer, frame.rmlUiIndices.buffer, 0, VK_INDEX_TYPE_UINT32);
                const float invW = 1.0f / static_cast<float>(std::max(1u, swapchainExtent_.width));
                const float invH = 1.0f / static_cast<float>(std::max(1u, swapchainExtent_.height));
                for (const RmlGpuDrawCommand& cmd : uiStream.commands) {
                    if (cmd.indexCount == 0u) continue;
                    const VkRect2D sc = vk13::RmlUiVulkan2DPassPlan::clampScissorToFramebuffer(
                        cmd.scissorX, cmd.scissorY, cmd.scissorW, cmd.scissorH,
                        swapchainExtent_.width, swapchainExtent_.height);
                    vkCmdSetScissor(frame.commandBuffer, 0, 1, &sc);
                    VkDescriptorSet texSet = rmlUiWhiteSet_;
                    if (cmd.textureHandle != 0u) {
                        const auto it = rmlUiAtlasCache_.find(cmd.textureHandle);
                        if (it != rmlUiAtlasCache_.end() && it->second.descriptor != VK_NULL_HANDLE) {
                            texSet = it->second.descriptor;
                        }
                    }
                    vkCmdBindDescriptorSets(frame.commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, rmlUiPipelineLayout_,
                                            0, 1, &texSet, 0, nullptr);
                    vk13::RmlUiVulkanPushConstants uiPush{};
                    uiPush.invViewportSize[0] = invW;
                    uiPush.invViewportSize[1] = invH;
                    uiPush.translatePx[0] = 0.0f;
                    uiPush.translatePx[1] = 0.0f;
                    uiPush.hasTexture = (cmd.textureHandle != 0u) ? 1u : 0u;
                    uiPush.dpScale = uiStream.dpRatio;
                    vkCmdPushConstants(frame.commandBuffer, rmlUiPipelineLayout_,
                                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                       0, sizeof(uiPush), &uiPush);
                    vkCmdDrawIndexed(frame.commandBuffer, cmd.indexCount, 1u, cmd.indexOffset, 0, 0u);
                }
            }
        }

        vkCmdEndRenderPass(frame.commandBuffer);
        checkVk(vkEndCommandBuffer(frame.commandBuffer), "vkEndCommandBuffer(frame)");
    }

    void prepareRmlUiGpuStream(FrameResource& frame, float elapsedSeconds) {
        if (!showRmlHudOverlay_) return;
        rmlHud_.resizeViewport(static_cast<int>(swapchainExtent_.width), static_cast<int>(swapchainExtent_.height));
        AnimeHudDataModel hud{};
        hud.animState = animeRig_.swordSlashActionMode ? "HeavyFinisher_Smear" : "VRM_Interactive_Live";
        hud.netRollbackStatus = "Vulkan 1.3 RHI + Dual-Backend RmlUi 6.2";
        rmlHud_.updateDataModel(hud, elapsedSeconds);
        rmlHud_.captureGpuDrawStream(latestRmlGpuStream_, swapchainExtent_.width, swapchainExtent_.height);
        const RmlGpuDrawStream& uiStream = latestRmlGpuStream_;
        for (const RmlGpuTextureDesc& td : uiStream.boundTextures) {
            if (td.textureHandle == 0u || td.rgbaPremulPixels == nullptr || td.width == 0u || td.height == 0u) continue;
            if (rmlUiAtlasCache_.find(td.textureHandle) == rmlUiAtlasCache_.end()) {
                std::vector<std::uint8_t> pixels(td.rgbaPremulPixels,
                    td.rgbaPremulPixels + static_cast<std::size_t>(td.width) * static_cast<std::size_t>(td.height) * 4u);
                RmlAtlasGpuEntry entry{};
                entry.texture = createTexture(td.width, td.height,
                                              pixels, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
                entry.descriptor = allocateDescriptorSet(rmlUiSetLayout_);
                const VkDescriptorImageInfo info = textureDescriptor(entry.texture);
                VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                write.dstSet = entry.descriptor;
                write.dstBinding = 0;
                write.descriptorCount = 1;
                write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
                write.pImageInfo = &info;
                vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
                rmlUiAtlasCache_.emplace(td.textureHandle, std::move(entry));
            }
        }
        if (!uiStream.vertices.empty() && uiStream.vertices.size() <= 8192u) {
            writeBuffer(frame.rmlUiVertices, uiStream.vertices.data(), sizeof(RmlGpuVertex) * uiStream.vertices.size());
        }
        if (!uiStream.indices.empty() && uiStream.indices.size() <= 24576u) {
            writeBuffer(frame.rmlUiIndices, uiStream.indices.data(), sizeof(std::uint32_t) * uiStream.indices.size());
        }
        frame.rmlUiBatchCount = static_cast<std::uint32_t>(uiStream.commands.size());
    }

    void drawFrame(float elapsedSeconds) {
        FrameResource& frame = frames_[currentFrame_];
        checkVk(vkWaitForFences(device_, 1, &frame.inFlight, VK_TRUE, UINT64_MAX), "vkWaitForFences(frame)");

        std::uint32_t imageIndex = 0;
        const VkResult acquire = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX,
            frame.imageAvailable, VK_NULL_HANDLE, &imageIndex);
        if (acquire == VK_ERROR_OUT_OF_DATE_KHR) {
            recreateSwapchain();
            return;
        }
        if (acquire != VK_SUCCESS && acquire != VK_SUBOPTIMAL_KHR) checkVk(acquire, "vkAcquireNextImageKHR");
        if (imageIndex >= imagesInFlight_.size()) throw std::runtime_error("Swapchain returned an invalid image index.");
        if (imagesInFlight_[imageIndex] != VK_NULL_HANDLE) {
            checkVk(vkWaitForFences(device_, 1, &imagesInFlight_[imageIndex], VK_TRUE, UINT64_MAX), "vkWaitForFences(swapchain image)");
        }
        imagesInFlight_[imageIndex] = frame.inFlight;

        const SceneUniform scene = makeSceneUniform(elapsedSeconds);
        writeBuffer(frame.sceneUniform, &scene, sizeof(scene));
        writePostDecalBuffer(static_cast<std::size_t>(&frame - frames_.data()));
        prepareRmlUiGpuStream(frame, elapsedSeconds);
        checkVk(vkResetFences(device_, 1, &frame.inFlight), "vkResetFences");
        checkVk(vkResetCommandBuffer(frame.commandBuffer, 0), "vkResetCommandBuffer");
        recordCommandBuffer(frame, imageIndex, elapsedSeconds);

        const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &frame.imageAvailable;
        submit.pWaitDstStageMask = &waitStage;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &frame.commandBuffer;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &presentReady_[imageIndex];
        checkVk(vkQueueSubmit(graphicsQueue_, 1, &submit, frame.inFlight), "vkQueueSubmit(frame)");

        VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &presentReady_[imageIndex];
        present.swapchainCount = 1;
        present.pSwapchains = &swapchain_;
        present.pImageIndices = &imageIndex;
        const VkResult result = vkQueuePresentKHR(presentQueue_, &present);
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR || framebufferResized_ || acquire == VK_SUBOPTIMAL_KHR) {
            recreateSwapchain();
        } else if (result != VK_SUCCESS) {
            checkVk(result, "vkQueuePresentKHR");
        }
        currentFrame_ = (currentFrame_ + 1) % kFramesInFlight;
    }

    void gameLoop() {
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        auto previous = start;
        auto titleUpdate = start;
        std::uint32_t frames = 0;
        float fps = 0.0f;
        while (!glfwWindowShouldClose(window_)) {
            glfwPollEvents();
            const auto now = Clock::now();
            const float delta = std::clamp(std::chrono::duration<float>(now - previous).count(), 0.0f, 0.05f);
            previous = now;
            const float elapsed = std::chrono::duration<float>(now - start).count();
            updateInput(delta);
            const Vec3 camPos = currentCameraPosition();
            animeRig_.humanoid.lookAtEnabled = lookAtCameraEnabled_;
            if (lookAtCameraEnabled_) animeRig_.humanoid.lookAtTarget = camPos;
            animeRig_.stepSimulation(delta, elapsed, camPos);
            currentDraws_ = animeRig_.buildDrawCalls(elapsed);
            if (!meshes_.empty() && carIndex_ < meshes_.size()) {
                anime::ComputedDrawCall carCall{};
                carCall.meshIndex = carIndex_;
                carCall.materialIndex = carMaterialIndex_;
                carCall.worldMatrix = Mat4::identity();   // baked into world space already
                carCall.isCharacter = false;
                carCall.castsShadow = true;
                carCall.drawOutline = true;
                currentDraws_.push_back(carCall);
            }
            const MeshData& trailMesh = animeRig_.scene.meshes[animeRig_.trailMeshIndex];
            if (trailMesh.vertices.size() <= 512u && trailMesh.indices.size() <= 2048u) {
                meshes_[animeRig_.trailMeshIndex].vertexCount = static_cast<std::uint32_t>(trailMesh.vertices.size());
                meshes_[animeRig_.trailMeshIndex].indexCount = static_cast<std::uint32_t>(trailMesh.indices.size());
                if (!trailMesh.vertices.empty()) {
                    writeBuffer(meshes_[animeRig_.trailMeshIndex].vertices, trailMesh.vertices.data(),
                        sizeof(Vertex) * trailMesh.vertices.size());
                }
                if (!trailMesh.indices.empty()) {
                    writeBuffer(meshes_[animeRig_.trailMeshIndex].indices, trailMesh.indices.data(),
                        sizeof(std::uint32_t) * trailMesh.indices.size());
                }
            }
            drawFrame(elapsed);
            ++frames;
            if (std::chrono::duration<float>(now - titleUpdate).count() >= 0.75f) {
                fps = static_cast<float>(frames) / std::max(std::chrono::duration<float>(now - titleUpdate).count(), 0.01f);
                frames = 0;
                titleUpdate = now;
                static constexpr std::array<const char*, 7> toneNames{
                    "ACES", "AgX", "Uchimura", "Uncharted2", "Reinhard", "Neutral", "HDR10 ST.2084 PQ"};
                static constexpr std::array<const char*, 3> tierNames{"Mobile", "Laptop", "High-end"};
                const std::string title = std::string(SAKURA_WINDOW_TITLE) + " | " + toneNames[static_cast<std::size_t>(toneMapMode_)] +
                    " | " + tierNames[static_cast<std::size_t>(rtxTier_)] + " | FX " + std::to_string(vfxType_) +
                    " | " + std::to_string(static_cast<int>(fps)) + " FPS";
                glfwSetWindowTitle(window_, title.c_str());
            }
        }
        if (device_ != VK_NULL_HANDLE) vkDeviceWaitIdle(device_);
    }

    void destroyPipelines() noexcept {
        if (device_ == VK_NULL_HANDLE) return;
        const std::array<VkPipeline*, 11> pipelines{
            &shadowPipeline_, &skyPipeline_, &floorPipeline_, &waterPipeline_, &vrmPipeline_, &vrmVfxPipeline_,
            &outlinePipeline_, &billboardPipeline_, &softBillboardPipeline_, &postPipeline_, &rmlUiPipeline_};
        for (VkPipeline* pipeline : pipelines) {
            if (*pipeline != VK_NULL_HANDLE) vkDestroyPipeline(device_, *pipeline, nullptr);
            *pipeline = VK_NULL_HANDLE;
        }
        destroyPostFxPipelines();
    }

    void destroyFramebuffers() noexcept {
        if (device_ == VK_NULL_HANDLE) return;
        for (VkFramebuffer framebuffer : postFramebuffers_) {
            if (framebuffer != VK_NULL_HANDLE) vkDestroyFramebuffer(device_, framebuffer, nullptr);
        }
        postFramebuffers_.clear();
        if (sceneFramebuffer_ != VK_NULL_HANDLE) vkDestroyFramebuffer(device_, sceneFramebuffer_, nullptr);
        if (shadowFramebuffer_ != VK_NULL_HANDLE) vkDestroyFramebuffer(device_, shadowFramebuffer_, nullptr);
        if (softFramebuffer_ != VK_NULL_HANDLE) vkDestroyFramebuffer(device_, softFramebuffer_, nullptr);
        sceneFramebuffer_ = VK_NULL_HANDLE;
        shadowFramebuffer_ = VK_NULL_HANDLE;
        softFramebuffer_ = VK_NULL_HANDLE;
    }

    void destroyRenderPasses() noexcept {
        if (device_ == VK_NULL_HANDLE) return;
        if (postRenderPass_ != VK_NULL_HANDLE) vkDestroyRenderPass(device_, postRenderPass_, nullptr);
        if (sceneRenderPass_ != VK_NULL_HANDLE) vkDestroyRenderPass(device_, sceneRenderPass_, nullptr);
        if (softRenderPass_ != VK_NULL_HANDLE) vkDestroyRenderPass(device_, softRenderPass_, nullptr);
        if (shadowRenderPass_ != VK_NULL_HANDLE) vkDestroyRenderPass(device_, shadowRenderPass_, nullptr);
        postRenderPass_ = sceneRenderPass_ = shadowRenderPass_ = VK_NULL_HANDLE;
        softRenderPass_ = VK_NULL_HANDLE;
    }

    void destroySwapchainViewsAndSwapchain() noexcept {
        if (device_ == VK_NULL_HANDLE) return;
        for (VkImageView view : swapchainImageViews_) {
            if (view != VK_NULL_HANDLE) vkDestroyImageView(device_, view, nullptr);
        }
        swapchainImageViews_.clear();
        swapchainImages_.clear();
        if (swapchain_ != VK_NULL_HANDLE) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }

    void destroySceneSizeTargets() noexcept {
        destroyImage(hdrScene_);
        destroyImage(hdrGBuffer_);
        destroyImage(sceneDepth_);
        destroyPostFxImages();
    }

    void recreateSwapchain() {
        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(window_, &width, &height);
        while ((width == 0 || height == 0) && !glfwWindowShouldClose(window_)) {
            glfwWaitEvents();
            glfwGetFramebufferSize(window_, &width, &height);
        }
        if (glfwWindowShouldClose(window_)) return;
        checkVk(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle(resize)");
        destroyPipelines();
        destroyFramebuffers();
        destroyRenderPasses();
        destroySceneSizeTargets();
        destroyPresentReadySemaphores();
        destroySwapchainViewsAndSwapchain();
        createSwapchain();
        createSwapchainImageViews();
        createPresentReadySemaphores();
        createOffscreenTargets(false);
        createRenderPasses();
        createFramebuffers();
        updateDescriptorContents();
        createPipelines();
        imagesInFlight_.assign(swapchainImages_.size(), VK_NULL_HANDLE);
        framebufferResized_ = false;
    }

    void destroyTexture(TextureResource& texture) noexcept {
        if (device_ != VK_NULL_HANDLE && texture.sampler != VK_NULL_HANDLE) vkDestroySampler(device_, texture.sampler, nullptr);
        texture.sampler = VK_NULL_HANDLE;
        destroyImage(texture.image);
    }

    void cleanup() noexcept {
        if (device_ != VK_NULL_HANDLE) vkDeviceWaitIdle(device_);
        destroyPostFxResources();
        destroyPipelines();
        destroyFramebuffers();
        destroyRenderPasses();

        if (device_ != VK_NULL_HANDLE && pipelineCache_ != VK_NULL_HANDLE) {
            std::size_t blobBytes = 0;
            if (vkGetPipelineCacheData(device_, pipelineCache_, &blobBytes, nullptr) == VK_SUCCESS && blobBytes > 0) {
                std::vector<std::uint8_t> blob(blobBytes);
                if (vkGetPipelineCacheData(device_, pipelineCache_, &blobBytes, blob.data()) == VK_SUCCESS) {
                    VkPhysicalDeviceProperties devProps{};
                    vkGetPhysicalDeviceProperties(physicalDevice_, &devProps);
                    std::array<std::uint8_t, VK_UUID_SIZE> devUuid{};
                    std::memcpy(devUuid.data(), devProps.pipelineCacheUUID, VK_UUID_SIZE);
                    vk13::PipelineStateCache diskPsoCache{};
                    diskPsoCache.setHardwareIdentity(devProps.vendorID, devProps.deviceID, devUuid);
                    diskPsoCache.setDriverPipelineCacheBlob(blob);
                    diskPsoCache.saveToFile("build/cache/sakura_vk13_pipeline.cache");
                }
            }
            vkDestroyPipelineCache(device_, pipelineCache_, nullptr);
            pipelineCache_ = VK_NULL_HANDLE;
        }
        if (device_ != VK_NULL_HANDLE && bindlessSetLayout_ != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(device_, bindlessSetLayout_, nullptr);
            bindlessSetLayout_ = VK_NULL_HANDLE;
        }
        if (device_ != VK_NULL_HANDLE && asyncComputeTimeline_ != VK_NULL_HANDLE) {
            vkDestroySemaphore(device_, asyncComputeTimeline_, nullptr);
            asyncComputeTimeline_ = VK_NULL_HANDLE;
        }

        if (device_ != VK_NULL_HANDLE && modelPipelineLayout_ != VK_NULL_HANDLE) vkDestroyPipelineLayout(device_, modelPipelineLayout_, nullptr);
        if (device_ != VK_NULL_HANDLE && scenePipelineLayout_ != VK_NULL_HANDLE) vkDestroyPipelineLayout(device_, scenePipelineLayout_, nullptr);
        if (device_ != VK_NULL_HANDLE && billboardPipelineLayout_ != VK_NULL_HANDLE) vkDestroyPipelineLayout(device_, billboardPipelineLayout_, nullptr);
        if (device_ != VK_NULL_HANDLE && postPipelineLayout_ != VK_NULL_HANDLE) vkDestroyPipelineLayout(device_, postPipelineLayout_, nullptr);
        if (device_ != VK_NULL_HANDLE && rmlUiPipelineLayout_ != VK_NULL_HANDLE) vkDestroyPipelineLayout(device_, rmlUiPipelineLayout_, nullptr);
        modelPipelineLayout_ = scenePipelineLayout_ = billboardPipelineLayout_ = postPipelineLayout_ = rmlUiPipelineLayout_ = VK_NULL_HANDLE;

        if (device_ != VK_NULL_HANDLE && descriptorPool_ != VK_NULL_HANDLE) vkDestroyDescriptorPool(device_, descriptorPool_, nullptr);
        descriptorPool_ = VK_NULL_HANDLE;
        const std::array<VkDescriptorSetLayout*, 7> layouts{
            &sceneSetLayout_, &skinSetLayout_, &materialSetLayout_, &postSetLayout_, &billboardSetLayout_,
            &softBillboardSetLayout_, &rmlUiSetLayout_};
        if (device_ != VK_NULL_HANDLE) {
            for (VkDescriptorSetLayout* layout : layouts) {
                if (*layout != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(device_, *layout, nullptr);
                *layout = VK_NULL_HANDLE;
            }
        }

        if (device_ != VK_NULL_HANDLE) {
            for (auto& kv : rmlUiAtlasCache_) {
                destroyTexture(kv.second.texture);
            }
            rmlUiAtlasCache_.clear();
            for (FrameResource& frame : frames_) {
                if (frame.imageAvailable != VK_NULL_HANDLE) vkDestroySemaphore(device_, frame.imageAvailable, nullptr);
                if (frame.inFlight != VK_NULL_HANDLE) vkDestroyFence(device_, frame.imageAvailable != VK_NULL_HANDLE ? frame.inFlight : frame.inFlight, nullptr);
                frame.imageAvailable = VK_NULL_HANDLE;
                frame.inFlight = VK_NULL_HANDLE;
                destroyBuffer(frame.sceneUniform);
                destroyBuffer(frame.rmlUiVertices);
                destroyBuffer(frame.rmlUiIndices);
                destroyBuffer(postDecalBuffer_[static_cast<std::size_t>(&frame - frames_.data())]);
            }
            for (MeshResource& mesh : meshes_) {
                destroyBuffer(mesh.vertices);
                destroyBuffer(mesh.indices);
            }
            meshes_.clear();
            for (MaterialResource& material : materials_) destroyBuffer(material.uniform);
            materials_.clear();
            destroyBuffer(skinBuffer_);
            destroyBuffer(morphBuffer_);
            destroyBuffer(activeMorphBuffer_);

            destroyTexture(whiteTexture_);
            destroyTexture(flatNormalTexture_);
            destroyTexture(matcapTexture_);
            destroyTexture(studioMatcapTexture_);
            destroyTexture(noiseTexture_);
            destroyTexture(spriteTexture_);
            destroyTexture(lightmapTexture_);
            lightmapReady_ = false;
            // Content layer: one environment pair plus three surface maps per material.
            destroyTexture(envRadiance_);
            destroyTexture(envIrradiance_);
            for (MaterialSurface& surface : materialSurfaces_) {
                destroyTexture(surface.albedo);
                destroyTexture(surface.normal);
                destroyTexture(surface.roughnessAo);
            }
            materialSurfaces_.clear();
            contentLayerReady_ = false;
            // Virtual texturing owns an atlas, a resolved image, two buffers and a compute pipeline.
            destroyTexture(vtAtlas_);
            destroyImage(vtResolved_);
            destroyBuffer(vtPageTable_);
            destroyBuffer(vtFeedback_);
            if (vtPipeline_ != VK_NULL_HANDLE) vkDestroyPipeline(device_, vtPipeline_, nullptr);
            if (vtPipelineLayout_ != VK_NULL_HANDLE) vkDestroyPipelineLayout(device_, vtPipelineLayout_, nullptr);
            if (vtSetLayout_ != VK_NULL_HANDLE) vkDestroyDescriptorSetLayout(device_, vtSetLayout_, nullptr);
            vtPipeline_ = VK_NULL_HANDLE;
            vtPipelineLayout_ = VK_NULL_HANDLE;
            vtSetLayout_ = VK_NULL_HANDLE;
            vtSet_ = VK_NULL_HANDLE;
            vtReady_ = false;
            if (shadowSampler_ != VK_NULL_HANDLE) vkDestroySampler(device_, shadowSampler_, nullptr);
            if (offscreenSampler_ != VK_NULL_HANDLE) vkDestroySampler(device_, offscreenSampler_, nullptr);
            if (postShadowSampler_ != VK_NULL_HANDLE) vkDestroySampler(device_, postShadowSampler_, nullptr);
            shadowSampler_ = offscreenSampler_ = postShadowSampler_ = VK_NULL_HANDLE;
            destroyImage(shadowMap_);
            destroySceneSizeTargets();
            destroyPresentReadySemaphores();
            destroySwapchainViewsAndSwapchain();
            for (TextureResource& texture : compressedTextures_) {
                if (texture.sampler != VK_NULL_HANDLE) vkDestroySampler(device_, texture.sampler, nullptr);
                destroyImage(texture.image);
            }
            compressedTextures_.clear();
            if (commandPool_ != VK_NULL_HANDLE) vkDestroyCommandPool(device_, commandPool_, nullptr);
            commandPool_ = VK_NULL_HANDLE;
            // The allocator must go before the device it belongs to.
            if (gpuMemory_) gpuMemory_->shutdown();
            vkDestroyDevice(device_, nullptr);
            device_ = VK_NULL_HANDLE;
        }

        if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
        if (debugMessenger_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
            const auto destroyMessenger = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
            if (destroyMessenger) destroyMessenger(instance_, debugMessenger_, nullptr);
        }
        debugMessenger_ = VK_NULL_HANDLE;
        if (instance_ != VK_NULL_HANDLE) vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
        if (window_) glfwDestroyWindow(window_);
        window_ = nullptr;
        if (glfwInitialized_) glfwTerminate();
        glfwInitialized_ = false;
    }
};

} // namespace

int runApplication() {
    VulkanRenderer renderer;
    return renderer.run();
}

} // namespace sakura
