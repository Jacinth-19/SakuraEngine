// Android Vulkan presenter -- see AndroidVulkanPresenter.cpp for what this deliberately is and is not.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <vulkan/vulkan.h>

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
    VkFence fence_{VK_NULL_HANDLE};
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
