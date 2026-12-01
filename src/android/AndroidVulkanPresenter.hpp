// Android Vulkan presenter -- see AndroidVulkanPresenter.cpp for what this deliberately is and is not.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// volk must be the first Vulkan header: it redefines the entry points as function pointers, so a
// <vulkan/vulkan.h> that came first (with prototypes) makes every one of them a "redefinition as
// different kind of symbol". This header is included before anything else Vulkan-ish for that reason.
#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR
#endif
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <volk.h>

struct ANativeWindow;

#include "sakura/renderer/SoftwareRenderer.hpp"

namespace sakura::android {

class VulkanPresenter {
public:
    VulkanPresenter() = default;
    ~VulkanPresenter();

    VulkanPresenter(const VulkanPresenter&) = delete;
    VulkanPresenter& operator=(const VulkanPresenter&) = delete;

    // Creates instance, surface, device and swapchain for the given window. Returns false and leaves
    // lastError() explaining why when the device cannot present through Vulkan, which is a normal
    // outcome on an emulator without a GPU driver: the caller falls back to the CPU blit path.
    bool init(ANativeWindow* window);
    void shutdown();

    // Pixels are scaled into the swapchain image and presented. False on a device loss or an
    // unrecoverable swapchain state; the caller may fall back to the CPU path.
    bool present(const sakura::renderer::ImageRGBA8& image);

    bool valid() const { return initialized_; }
    const std::string& lastError() const { return lastError_; }
    const std::string& deviceName() const { return deviceName_; }
    std::uint32_t width() const { return stageWidth_; }
    std::uint32_t height() const { return stageHeight_; }

private:
    bool fail(std::string message);
    bool createSwapchain();
    void destroySwapchain();
    bool ensureStaging(std::size_t bytes);

    // The window the surface was created from; the swapchain extent falls back to its size.
    ANativeWindow* window_{nullptr};
    VkInstance instance_{VK_NULL_HANDLE};
    VkSurfaceKHR surface_{VK_NULL_HANDLE};
    VkPhysicalDevice physicalDevice_{VK_NULL_HANDLE};
    VkDevice device_{VK_NULL_HANDLE};
    VkQueue queue_{VK_NULL_HANDLE};
    std::uint32_t queueFamily_{0};
    VkSwapchainKHR swapchain_{VK_NULL_HANDLE};
    std::vector<VkImage> images_;
    std::vector<VkImageView> imageViews_;
    VkCommandPool commandPool_{VK_NULL_HANDLE};
    VkCommandBuffer commandBuffer_{VK_NULL_HANDLE};
    // One frame in flight. The fence covers the submitted work; the semaphores carry "image is ready"
    // from acquire to the copy and "rendering is done" from the submit to the present. Using the fence
    // for both acquire and submit (as an earlier version did) hands the next frame an already-signalled
    // fence, which is undefined behaviour and aborts SwiftShader outright.
    VkFence fence_{VK_NULL_HANDLE};
    VkSemaphore imageAvailable_{VK_NULL_HANDLE};
    VkSemaphore renderFinished_{VK_NULL_HANDLE};
    VkBuffer stagingBuffer_{VK_NULL_HANDLE};
    VkDeviceMemory stagingMemory_{VK_NULL_HANDLE};
    std::size_t stagingCapacity_{0};

    VkFormat swapchainFormat_{VK_FORMAT_UNDEFINED};
    std::uint32_t stageWidth_{0};
    std::uint32_t stageHeight_{0};
    bool bgra_{false};
    bool initialized_{false};
    std::string lastError_;
    std::string deviceName_;
};

} // namespace sakura::android
