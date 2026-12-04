// SakuraEngine -- GPU sub-allocator built on VulkanMemoryAllocator (VMA).
//
// Until v0.9.2 every buffer and image in `VulkanRenderer` called `vkAllocateMemory`
// for its exact `VkMemoryRequirements` size. A 1.3 renderer with hundreds of
// transient buffers then fragments device memory and hits `VK_ERROR_OUT_OF_DEVICE_MEMORY`
// long before the heap is actually full. This wrapper hands buffer/image creation to
// VMA 3.2.1, which sub-allocates from large blocks with a TLSF allocator, picks the
// memory type itself (`VMA_MEMORY_USAGE_AUTO`), and can put staging buffers in
// `VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | HOST_COHERENT` while keeping everything else
// device-local.
//
// Diagnostics: `stats()` reports what the editor's GPU panel shows -- total bytes
// handed to the device, allocation/block counts, the driver budget when
// `VK_EXT_memory_budget` is present, and per-block fragmentation.

#pragma once

#include <volk.h>

#include "vk_mem_alloc.h"

#include "sakura/vulkan/GpuMemoryModel.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sakura::vulkan {

class GpuMemoryAllocator {
public:
    struct BufferAllocation {
        VkBuffer buffer = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        VkDeviceSize size = 0u;
        bool hostVisible = false;
        std::string name{};

        bool valid() const noexcept { return buffer != VK_NULL_HANDLE && allocation != VK_NULL_HANDLE; }
    };

    struct ImageAllocation {
        VkImage image = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
        std::string name{};

        bool valid() const noexcept { return image != VK_NULL_HANDLE && allocation != VK_NULL_HANDLE; }
    };

    GpuMemoryAllocator() = default;
    ~GpuMemoryAllocator();

    GpuMemoryAllocator(const GpuMemoryAllocator&) = delete;
    GpuMemoryAllocator& operator=(const GpuMemoryAllocator&) = delete;

    // The allocator owns no Vulkan object; the renderer still destroys the device.
    bool initialize(VkInstance instance, VkPhysicalDevice physicalDevice, VkDevice device,
                    std::uint32_t apiVersion = VK_API_VERSION_1_3,
                    const GpuMemoryAllocatorConfig& config = {});
    void shutdown();

    bool ready() const noexcept { return allocator_ != VK_NULL_HANDLE; }
    VmaAllocator handle() const noexcept { return allocator_; }

    BufferAllocation createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible,
                                  const std::string& name = {});
    ImageAllocation createImage(const VkImageCreateInfo& imageInfo, bool deviceLocal,
                                const std::string& name = {});

    // Maps a host-visible buffer, memcpy's `bytes`, flushes when the memory is not
    // coherent, and unmaps. Throws std::runtime_error on VMA failure.
    void writeBuffer(const BufferAllocation& allocation, const void* source, VkDeviceSize bytes);

    // Copies `bytes` from a host-visible allocation back to the CPU (invalidates first, so a coherent
    // or non-coherent allocation both work). Used by the virtual-texture feedback readback.
    void readBuffer(const BufferAllocation& allocation, void* destination, VkDeviceSize bytes);

    void destroyBuffer(BufferAllocation& allocation);
    void destroyImage(ImageAllocation& image);

    // Records a frame boundary so VMA can pick up budget deltas.
    void beginFrame(std::uint64_t frameIndex);

    GpuMemoryStats stats() const;
    std::string statusLine() const { return stats().statusLine(); }

private:
    VmaAllocator allocator_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    GpuMemoryAllocatorConfig config_{};
    bool budgetExtensionAvailable_ = false;
    mutable std::uint64_t peakAllocatedBytes_ = 0u;
    std::uint32_t nextAllocationId_ = 1u;
};

} // namespace sakura::vulkan
