// Android Vulkan presenter: a real surface, a real swapchain, and the CPU reference frame uploaded
// into it.
//
// Why this shape and not "port the Vulkan renderer to Android": the renderer in src/vulkan/ is written
// against GLFW and a desktop swapchain, and moving the whole pipeline (pipelines, descriptors, passes)
// onto VK_KHR_android_surface is a project, not a step. What this does is the part that has to be right
// before any of that matters -- instance with the Android surface extension, VkSurfaceKHR from the
// ANativeWindow, device selection by present support, swapchain with the emulator's own format and
// present mode, acquire/copy/present each frame, and recreate on resize.
//
// The pixels come from the CPU renderer, uploaded through a staging buffer. So the claim this code
// supports is exactly: "Android presents through Vulkan, and what it presents is the same frame the
// captures come from." Not: "the GPU renderer runs on Android."

#include "AndroidVulkanPresenter.hpp"
#include "EvidenceLog.hpp"

#include <android/native_window.h>

#include <algorithm>
#include <array>
#include <csignal>
#include <setjmp.h>
#include <signal.h>
#include <cstdint>
#include <cstring>
#include <vector>

namespace sakura::android {
namespace {

constexpr const char* kRequiredDeviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

// A driver can hand back a mapping that is not actually usable. This emulator's SwiftShader does: it
// returns an address whose first page is not mapped, and the first pixel store is a SIGSEGV in memmove that
// kills the process over something the app cannot fix. So the mapping is probed once under a signal
// handler: an unusable mapping becomes a failed present -- which has a documented fallback -- instead of a
// dead app.
sigjmp_buf gProbeJump;
volatile std::sig_atomic_t gProbing = 0;

void probeHandler(int) {
    if (gProbing != 0) siglongjmp(gProbeJump, 1);
    std::abort();
}

bool mappingIsWritable(void* pointer, std::size_t bytes) {
    if (pointer == nullptr || bytes == 0u) return false;
    struct sigaction probe {};
    struct sigaction previousSegv {};
    struct sigaction previousBus {};
    probe.sa_handler = probeHandler;
    sigemptyset(&probe.sa_mask);
    probe.sa_flags = SA_NODEFER;
    sigaction(SIGSEGV, &probe, &previousSegv);
    sigaction(SIGBUS, &probe, &previousBus);
    volatile bool writable = false;
    gProbing = 1;
    if (sigsetjmp(gProbeJump, 1) == 0) {
        // First and last byte: the two places an under-sized or unmapped region shows up.
        auto* first = static_cast<volatile std::uint8_t*>(pointer);
        const std::uint8_t savedFirst = first[0];
        first[0] = savedFirst;
        auto* last = static_cast<volatile std::uint8_t*>(pointer) + bytes - 1u;
        const std::uint8_t savedLast = *last;
        *last = savedLast;
        writable = true;
    }
    gProbing = 0;
    sigaction(SIGSEGV, &previousSegv, nullptr);
    sigaction(SIGBUS, &previousBus, nullptr);
    return writable;
}

std::string describe(VkResult result) {
    switch (result) {
        case VK_SUCCESS: return "VK_SUCCESS";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
        case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
        case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
        case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
        case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
        case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
        default: return "VkResult(" + std::to_string(static_cast<int>(result)) + ")";
    }
}

} // namespace

VulkanPresenter::~VulkanPresenter() { shutdown(); }

bool VulkanPresenter::fail(std::string message) {
    lastError_ = std::move(message);
    shutdown();
    return false;
}

void VulkanPresenter::shutdown() {
    if (device_ != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device_);
        destroySwapchain();
        if (stagingBuffer_ != VK_NULL_HANDLE) vkDestroyBuffer(device_, stagingBuffer_, nullptr);
        if (stagingMemory_ != VK_NULL_HANDLE) vkFreeMemory(device_, stagingMemory_, nullptr);
        if (commandPool_ != VK_NULL_HANDLE) vkDestroyCommandPool(device_, commandPool_, nullptr);
        if (fence_ != VK_NULL_HANDLE) vkDestroyFence(device_, fence_, nullptr);
        if (imageAvailable_ != VK_NULL_HANDLE) vkDestroySemaphore(device_, imageAvailable_, nullptr);
        if (renderFinished_ != VK_NULL_HANDLE) vkDestroySemaphore(device_, renderFinished_, nullptr);
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
        physicalDevice_ = VK_NULL_HANDLE;
        queue_ = VK_NULL_HANDLE;
        commandBuffer_ = VK_NULL_HANDLE;
        stagingBuffer_ = VK_NULL_HANDLE;
        stagingMemory_ = VK_NULL_HANDLE;
        fence_ = VK_NULL_HANDLE;
        imageAvailable_ = VK_NULL_HANDLE;
        renderFinished_ = VK_NULL_HANDLE;
        commandPool_ = VK_NULL_HANDLE;
        stagingCapacity_ = 0;
        deviceName_.clear();
    }
    if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
    }
    if (instance_ != VK_NULL_HANDLE) {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }
    volkFinalize();
    initialized_ = false;
}

void VulkanPresenter::destroySwapchain() {
    if (device_ == VK_NULL_HANDLE) return;
    for (VkImageView view : imageViews_) {
        if (view != VK_NULL_HANDLE) vkDestroyImageView(device_, view, nullptr);
    }
    imageViews_.clear();
    images_.clear();
    if (swapchain_ != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }
}

bool VulkanPresenter::init(ANativeWindow* window) {
    shutdown();
    if (window == nullptr) return fail("no ANativeWindow");
    window_ = window;

    if (volkInitialize() != VK_SUCCESS) {
        return fail("no Vulkan loader on this device (volkInitialize failed)");
    }

    // 1. Instance. Android needs exactly the surface extension; unlike MoltenVK there is no portability
    //    opt-in to ask for.
    std::uint32_t extensionCount = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr);
    std::vector<VkExtensionProperties> extensions(extensionCount);
    vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, extensions.data());
    const auto hasExtension = [&extensions](const char* name) {
        return std::any_of(extensions.begin(), extensions.end(),
                           [name](const VkExtensionProperties& e) { return std::strcmp(e.extensionName, name) == 0; });
    };
    if (!hasExtension(VK_KHR_SURFACE_EXTENSION_NAME) || !hasExtension(VK_KHR_ANDROID_SURFACE_EXTENSION_NAME)) {
        return fail("the device's Vulkan loader has no VK_KHR_android_surface");
    }
    const std::array<const char*, 2> instanceExtensions{VK_KHR_SURFACE_EXTENSION_NAME,
                                                        VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "SakuraEngine";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 10, 9);
    appInfo.pEngineName = "SakuraEngine";
    appInfo.engineVersion = VK_MAKE_VERSION(0, 10, 9);
    appInfo.apiVersion = VK_API_VERSION_1_1;

    VkInstanceCreateInfo instanceInfo{};
    instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    instanceInfo.pApplicationInfo = &appInfo;
    instanceInfo.enabledExtensionCount = static_cast<std::uint32_t>(instanceExtensions.size());
    instanceInfo.ppEnabledExtensionNames = instanceExtensions.data();
    VkResult result = vkCreateInstance(&instanceInfo, nullptr, &instance_);
    if (result != VK_SUCCESS) return fail("vkCreateInstance: " + describe(result));
    volkLoadInstance(instance_);

    // 2. Surface from the window the activity owns.
    VkAndroidSurfaceCreateInfoKHR surfaceInfo{};
    surfaceInfo.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
    surfaceInfo.window = window;
    result = vkCreateAndroidSurfaceKHR(instance_, &surfaceInfo, nullptr, &surface_);
    if (result != VK_SUCCESS) return fail("vkCreateAndroidSurfaceKHR: " + describe(result));

    // 3. A physical device that can both draw and present to that surface.
    std::uint32_t deviceCount = 0;
    vkEnumeratePhysicalDevices(instance_, &deviceCount, nullptr);
    if (deviceCount == 0u) return fail("no Vulkan physical devices");
    std::vector<VkPhysicalDevice> devices(deviceCount);
    vkEnumeratePhysicalDevices(instance_, &deviceCount, devices.data());

    for (VkPhysicalDevice candidate : devices) {
        std::uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, families.data());
        for (std::uint32_t i = 0; i < familyCount; ++i) {
            VkBool32 presentSupport = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface_, &presentSupport);
            if ((families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0u && presentSupport == VK_TRUE) {
                physicalDevice_ = candidate;
                queueFamily_ = i;
                break;
            }
        }
        if (physicalDevice_ != VK_NULL_HANDLE) break;
    }
    if (physicalDevice_ == VK_NULL_HANDLE) return fail("no Vulkan queue family can present to the window");

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physicalDevice_, &properties);
    deviceName_ = properties.deviceName;

    // 4. Logical device: swapchain support, one queue.
    float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{};
    queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueInfo.queueFamilyIndex = queueFamily_;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;

    VkDeviceCreateInfo deviceInfo{};
    deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    deviceInfo.queueCreateInfoCount = 1;
    deviceInfo.pQueueCreateInfos = &queueInfo;
    deviceInfo.enabledExtensionCount = 1;
    deviceInfo.ppEnabledExtensionNames = kRequiredDeviceExtensions;
    result = vkCreateDevice(physicalDevice_, &deviceInfo, nullptr, &device_);
    if (result != VK_SUCCESS) return fail("vkCreateDevice: " + describe(result));
    volkLoadDevice(device_);
    vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);

    VkCommandPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = queueFamily_;
    result = vkCreateCommandPool(device_, &poolInfo, nullptr, &commandPool_);
    if (result != VK_SUCCESS) return fail("vkCreateCommandPool: " + describe(result));

    VkCommandBufferAllocateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    bufferInfo.commandPool = commandPool_;
    bufferInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    bufferInfo.commandBufferCount = 1;
    result = vkAllocateCommandBuffers(device_, &bufferInfo, &commandBuffer_);
    if (result != VK_SUCCESS) return fail("vkAllocateCommandBuffers: " + describe(result));

    // Signalled, so the first frame's wait returns immediately instead of waiting on work that was
    // never submitted.
    VkFenceCreateInfo fenceInfo{};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    result = vkCreateFence(device_, &fenceInfo, nullptr, &fence_);
    if (result != VK_SUCCESS) return fail("vkCreateFence: " + describe(result));

    VkSemaphoreCreateInfo semaphoreInfo{};
    semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    result = vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &imageAvailable_);
    if (result != VK_SUCCESS) return fail("vkCreateSemaphore: " + describe(result));
    result = vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &renderFinished_);
    if (result != VK_SUCCESS) return fail("vkCreateSemaphore: " + describe(result));

    if (!createSwapchain()) return false;
    initialized_ = true;
    return true;
}

bool VulkanPresenter::createSwapchain() {
    VkSurfaceCapabilitiesKHR capabilities{};
    VkResult result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice_, surface_, &capabilities);
    if (result != VK_SUCCESS) return fail("vkGetPhysicalDeviceSurfaceCapabilitiesKHR: " + describe(result));

    std::uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &formatCount, nullptr);
    if (formatCount == 0u) return fail("the surface reports no formats");
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physicalDevice_, surface_, &formatCount, formats.data());

    // Prefer an 8-bit RGBA/LDR format: the CPU renderer produces RGBA8, so the copy needs no conversion.
    VkSurfaceFormatKHR chosen = formats.front();
    for (const VkSurfaceFormatKHR& candidate : formats) {
        if (candidate.format == VK_FORMAT_R8G8B8A8_UNORM || candidate.format == VK_FORMAT_R8G8B8A8_SRGB) {
            chosen = candidate;
            break;
        }
    }
    swapchainFormat_ = chosen.format;
    // The CPU renderer is RGBA8; a BGRA swapchain is handled by a channel swap in the upload.
    bgra_ = chosen.format == VK_FORMAT_B8G8R8A8_UNORM || chosen.format == VK_FORMAT_B8G8R8A8_SRGB;

    // A surface that reports 0xFFFFFFFF for currentExtent expects the application to choose, which on
    // Android means "the window's size".
    stageWidth_ = capabilities.currentExtent.width != 0xFFFFFFFFu
                      ? capabilities.currentExtent.width
                      : static_cast<std::uint32_t>(ANativeWindow_getWidth(window_));
    stageHeight_ = capabilities.currentExtent.height != 0xFFFFFFFFu
                       ? capabilities.currentExtent.height
                       : static_cast<std::uint32_t>(ANativeWindow_getHeight(window_));
    stageWidth_ = std::clamp(stageWidth_, capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
    stageHeight_ = std::clamp(stageHeight_, capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
    if (stageWidth_ == 0u || stageHeight_ == 0u) return fail("the surface has a zero-sized extent");

    const std::uint32_t imageCount = std::min(capabilities.minImageCount + 1u,
                                              capabilities.maxImageCount == 0u ? capabilities.minImageCount + 1u
                                                                               : capabilities.maxImageCount);

    VkSwapchainCreateInfoKHR swapInfo{};
    swapInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    swapInfo.surface = surface_;
    swapInfo.minImageCount = imageCount;
    swapInfo.imageFormat = chosen.format;
    swapInfo.imageColorSpace = chosen.colorSpace;
    swapInfo.imageExtent = {stageWidth_, stageHeight_};
    swapInfo.imageArrayLayers = 1;
    swapInfo.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    swapInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    // A ROTATE_90 surface hands back a swapchain image that is 1080 wide and 1920 tall in memory while the
    // surface reports 1920x1080. A copy that walks rows at the reported pitch then writes each 7680-byte row
    // into a 4320-byte pitch -- a corrupted frame at best. Identity is preferred whenever the surface allows
    // it; the compositor still shows the frame the right way up.
    const VkSurfaceTransformFlagBitsKHR requestedTransform =
        (capabilities.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) != 0
            ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
            : capabilities.currentTransform;
    swapInfo.preTransform = requestedTransform;
    swapInfo.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    // FIFO is supported by every surface and costs no tearing; the emulator's SwiftShader honours it.
    swapInfo.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    swapInfo.clipped = VK_TRUE;
    result = vkCreateSwapchainKHR(device_, &swapInfo, nullptr, &swapchain_);
    if (result != VK_SUCCESS) return fail("vkCreateSwapchainKHR: " + describe(result));

    // What the driver actually built, not what was requested: a format with fewer than four bytes per pixel
    // would make an 8 MB upload run off the end of the image, which is the shape of the crash this is
    // chasing.
    logEvidence("vulkan swapchain: " + std::to_string(stageWidth_) + "x" + std::to_string(stageHeight_) +
                " format " + std::to_string(static_cast<int>(chosen.format)) + " colourSpace " +
                std::to_string(static_cast<int>(chosen.colorSpace)) + " transform " +
                std::to_string(static_cast<int>(capabilities.currentTransform)) + "/asked " +
                std::to_string(static_cast<int>(requestedTransform)) + " images " +
                std::to_string(imageCount) + (bgra_ ? " bgra" : " rgba"));

    std::uint32_t swapImageCount = 0;
    vkGetSwapchainImagesKHR(device_, swapchain_, &swapImageCount, nullptr);
    images_.resize(swapImageCount);
    vkGetSwapchainImagesKHR(device_, swapchain_, &swapImageCount, images_.data());

    imageViews_.resize(images_.size(), VK_NULL_HANDLE);
    for (std::size_t i = 0; i < images_.size(); ++i) {
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = images_[i];
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = chosen.format;
        viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        result = vkCreateImageView(device_, &viewInfo, nullptr, &imageViews_[i]);
        if (result != VK_SUCCESS) return fail("vkCreateImageView: " + describe(result));
    }
    return true;
}

bool VulkanPresenter::ensureStaging(std::size_t bytes) {
    if (stagingBuffer_ != VK_NULL_HANDLE && stagingCapacity_ >= bytes) return true;
    if (stagingBuffer_ != VK_NULL_HANDLE) {
        vkDestroyBuffer(device_, stagingBuffer_, nullptr);
        stagingBuffer_ = VK_NULL_HANDLE;
    }
    if (stagingMemory_ != VK_NULL_HANDLE) {
        vkFreeMemory(device_, stagingMemory_, nullptr);
        stagingMemory_ = VK_NULL_HANDLE;
    }
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = bytes;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult result = vkCreateBuffer(device_, &bufferInfo, nullptr, &stagingBuffer_);
    if (result != VK_SUCCESS) return fail("vkCreateBuffer(staging): " + describe(result));

    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device_, stagingBuffer_, &requirements);
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice_, &memory);
    std::uint32_t typeIndex = 0xFFFFFFFFu;
    const VkMemoryPropertyFlags wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for (std::uint32_t i = 0; i < memory.memoryTypeCount; ++i) {
        if ((requirements.memoryTypeBits & (1u << i)) != 0u &&
            (memory.memoryTypes[i].propertyFlags & wanted) == wanted) {
            typeIndex = i;
            break;
        }
    }
    if (typeIndex == 0xFFFFFFFFu) return fail("no host-visible, coherent memory for the staging buffer");

    VkMemoryAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = typeIndex;
    result = vkAllocateMemory(device_, &allocateInfo, nullptr, &stagingMemory_);
    if (result != VK_SUCCESS) return fail("vkAllocateMemory(staging): " + describe(result));
    result = vkBindBufferMemory(device_, stagingBuffer_, stagingMemory_, 0);
    if (result != VK_SUCCESS) return fail("vkBindBufferMemory: " + describe(result));
    stagingCapacity_ = bytes;
    return true;
}

bool VulkanPresenter::present(const sakura::renderer::ImageRGBA8& image) {
    if (!initialized_ || image.pixels.empty()) return false;
    if (device_ == VK_NULL_HANDLE) return false;
    // The upload loop indexes image.pixels as width*height*4 bytes. It crashed the emulator with a
    // SIGSEGV in memmove -- a frame whose pixels were shorter than the dimensions it declared, read past
    // the end. A wrong frame is a present that did not happen, not a dead process.
    if (image.width == 0u || image.height == 0u) {
        return fail("the frame has zero width or height");
    }
    if (image.pixels.size() < static_cast<std::size_t>(image.width) * image.height * 4u) {
        return fail("the frame is " + std::to_string(image.pixels.size()) + " bytes but declares " +
                    std::to_string(image.width) + "x" + std::to_string(image.height));
    }

    // Wait for the previous frame before touching anything it might still be using.
    if (vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX) != VK_SUCCESS) return false;

    std::uint32_t imageIndex = 0;
    VkResult result = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, imageAvailable_, VK_NULL_HANDLE, &imageIndex);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) {
        vkDeviceWaitIdle(device_);
        destroySwapchain();
        return createSwapchain();
    }
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) return false;
    // The fence is still signalled from the previous frame; only now is it safe to reuse.
    vkResetFences(device_, 1, &fence_);

    // Upload the CPU frame, scaled to the swapchain extent, into the staging buffer.
    const std::size_t bytes = static_cast<std::size_t>(stageWidth_) * stageHeight_ * 4u;
    if (!ensureStaging(bytes)) return false;
    if (bytes > stagingCapacity_) return fail("the staging buffer is smaller than the frame");

    // The emulator refuses this upload with a SIGSEGV inside memmove, and every value that could be wrong
    // here is a number -- so print them once. Whatever the next run says is worth more than another guess:
    // extent vs frame vs capacity, all from the same frame, all in the boot log a crash cannot eat.
    static bool uploadDoneLogged = false;
    static bool recordLogged = false;
    static bool submitLogged = false;
    static bool uploadLogged = false;
    if (!uploadLogged) {
        uploadLogged = true;
        logEvidence("vulkan upload: swapchain " + std::to_string(stageWidth_) + "x" + std::to_string(stageHeight_) +
                    " frame " + std::to_string(image.width) + "x" + std::to_string(image.height) + " (" +
                    std::to_string(image.pixels.size()) + " bytes) staging capacity " +
                    std::to_string(stagingCapacity_) + " bytes, needs " + std::to_string(bytes));
    }
    if (bytes == 0u) return fail("the staging upload has zero bytes");

    void* mapped = nullptr;
    // VK_WHOLE_SIZE, not `bytes`: a driver is free to treat a sized mapping as its own range, and the
    // allocation is already exactly the staging size.
    if (vkMapMemory(device_, stagingMemory_, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS ||
        mapped == nullptr) {
        return fail("vkMapMemory(staging) returned no usable pointer");
    }
    auto* destination = static_cast<std::uint8_t*>(mapped);
    const std::size_t rowBytes = static_cast<std::size_t>(stageWidth_) * 4u;
    if (rowBytes > bytes || static_cast<std::size_t>(stageHeight_) * rowBytes > bytes) {
        vkUnmapMemory(device_, stagingMemory_);
        // Never write past the mapping to find out what would have happened.
        return fail("the staging upload would write past the buffer: " + std::to_string(rowBytes) + " B rows, " +
                    std::to_string(bytes) + " B total");
    }
    static bool rowsLogged = false;
    const bool firstFrame = !rowsLogged;
    logEvidence("vulkan upload: mapping " + std::to_string(reinterpret_cast<std::uintptr_t>(mapped)) + " for " +
                std::to_string(bytes) + " bytes, rows of " + std::to_string(rowBytes));
    if (!mappingIsWritable(mapped, bytes)) {
        vkUnmapMemory(device_, stagingMemory_);
        // fail() tears the presenter down, so android_main switches to the window buffer and keeps drawing.
        return fail("the driver's staging mapping at " +
                    std::to_string(reinterpret_cast<std::uintptr_t>(mapped)) + " is not writable (" +
                    std::to_string(bytes) + " bytes): the CPU frame cannot reach the swapchain on this driver");
    }
    for (std::uint32_t y = 0; y < stageHeight_; ++y) {
        // A crash inside this loop leaves no trace of its own, so the progress marks below bound it: the last
        // row printed is the last row that completed.
        if (firstFrame && y % 256u == 0u) {
            logEvidence("vulkan upload: row " + std::to_string(y) + " of " + std::to_string(stageHeight_));
        }
        const std::uint32_t sourceY = static_cast<std::uint32_t>(static_cast<std::uint64_t>(y) * image.height / stageHeight_);
        const std::uint8_t* sourceRow = image.pixels.data() + static_cast<std::size_t>(sourceY) * image.width * 4u;
        std::uint8_t* destinationRow = destination + static_cast<std::size_t>(y) * rowBytes;
        for (std::uint32_t x = 0; x < stageWidth_; ++x) {
            const std::uint32_t sourceX = static_cast<std::uint32_t>(static_cast<std::uint64_t>(x) * image.width / stageWidth_);
            const std::uint8_t* src = sourceRow + static_cast<std::size_t>(sourceX) * 4u;
            std::uint8_t* dst = destinationRow + static_cast<std::size_t>(x) * 4u;
            if (bgra_) {
                dst[0] = src[2];
                dst[1] = src[1];
                dst[2] = src[0];
                dst[3] = src[3];
            } else {
                std::memcpy(dst, src, 4u);
            }
        }
    }
    rowsLogged = true;
    vkUnmapMemory(device_, stagingMemory_);
    if (!uploadDoneLogged) {
        uploadDoneLogged = true;
        logEvidence("vulkan upload: copied");
    }

    vkResetCommandBuffer(commandBuffer_, 0);
    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(commandBuffer_, &beginInfo) != VK_SUCCESS) return false;

    VkImageMemoryBarrier toTransfer{};
    toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    toTransfer.srcAccessMask = 0;
    toTransfer.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toTransfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toTransfer.image = images_[imageIndex];
    toTransfer.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0,
                         nullptr, 0, nullptr, 1, &toTransfer);

    VkBufferImageCopy region{};
    region.bufferOffset = 0;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageOffset = {0, 0, 0};
    region.imageExtent = {stageWidth_, stageHeight_, 1};
    vkCmdCopyBufferToImage(commandBuffer_, stagingBuffer_, images_[imageIndex],
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    VkImageMemoryBarrier toPresent = toTransfer;
    toPresent.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    toPresent.dstAccessMask = 0;
    toPresent.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    toPresent.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier(commandBuffer_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0,
                         nullptr, 0, nullptr, 1, &toPresent);

    if (vkEndCommandBuffer(commandBuffer_) != VK_SUCCESS) return false;
    if (!recordLogged) {
        recordLogged = true;
        logEvidence("vulkan record: commands recorded");
    }

    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = &imageAvailable_;
    submitInfo.pWaitDstStageMask = &waitStage;
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = &renderFinished_;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &commandBuffer_;
    if (vkQueueSubmit(queue_, 1, &submitInfo, fence_) != VK_SUCCESS) return false;
    if (!submitLogged) {
        submitLogged = true;
        logEvidence("vulkan submit: returned");
    }

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = &renderFinished_;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &swapchain_;
    presentInfo.pImageIndices = &imageIndex;
    result = vkQueuePresentKHR(queue_, &presentInfo);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        vkDeviceWaitIdle(device_);
        destroySwapchain();
        // A present that did not happen leaves renderFinished_ signalled, and signalling an already
        // signalled semaphore is a validation error (and a hang on some drivers). Recreate the pair.
        if (renderFinished_ != VK_NULL_HANDLE) {
            vkDestroySemaphore(device_, renderFinished_, nullptr);
            renderFinished_ = VK_NULL_HANDLE;
        }
        if (imageAvailable_ != VK_NULL_HANDLE) {
            vkDestroySemaphore(device_, imageAvailable_, nullptr);
            imageAvailable_ = VK_NULL_HANDLE;
        }
        VkSemaphoreCreateInfo semaphoreInfo{};
        semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        if (vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &imageAvailable_) != VK_SUCCESS ||
            vkCreateSemaphore(device_, &semaphoreInfo, nullptr, &renderFinished_) != VK_SUCCESS) {
            return fail("recreating the frame semaphores failed");
        }
        return createSwapchain();
    }
    // The first few presents, to bound where a crash lands: a run that logs 1..4 and then stops died on
    // the fifth, which is a different bug from one that never logs a first present at all.
    static int presentsLogged = 0;
    if (result == VK_SUCCESS && presentsLogged < 5) {
        ++presentsLogged;
        logEvidence("vulkan present " + std::to_string(presentsLogged) + " queued at " +
                    std::to_string(stageWidth_) + "x" + std::to_string(stageHeight_));
    }
    return result == VK_SUCCESS;
}

} // namespace sakura::android
