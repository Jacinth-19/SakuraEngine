// SakuraEngine -- GPU memory statistics model.
//
// Split out of `GpuMemoryAllocator.hpp` so that the editor, the tests and any TU that
// has no Vulkan dependency can format and reason about allocator numbers without
// pulling in volk or VulkanMemoryAllocator.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sakura::vulkan {

// One VMA block: a `VkDeviceMemory` the allocator carved sub-allocations out of.
struct GpuMemoryBlockStats {
    std::uint32_t memoryTypeIndex = 0u;
    std::uint64_t blockBytes = 0u;     // size of the underlying VkDeviceMemory
    std::uint64_t allocatedBytes = 0u; // bytes handed to resources from this block
    std::uint32_t allocationCount = 0u;
    bool deviceLocal = false;
};

// Snapshot of the sub-allocator, safe to copy and to format in the UI thread.
struct GpuMemoryStats {
    std::string backendName = "VulkanMemoryAllocator 3.2.1";
    std::uint64_t totalBlockBytes = 0u;
    std::uint64_t totalAllocatedBytes = 0u;
    std::uint64_t peakAllocatedBytes = 0u;
    std::uint32_t blockCount = 0u;
    std::uint32_t allocationCount = 0u;
    std::uint64_t driverBudgetBytes = 0u; // 0 when VK_EXT_memory_budget is unavailable
    std::uint64_t driverUsageBytes = 0u;
    double fragmentationRatio = 0.0;      // (blockBytes - allocatedBytes) / blockBytes
    std::vector<GpuMemoryBlockStats> blocks{};

    // Bytes the driver reports as still free inside the device-local heap.
    std::uint64_t availableBytes() const noexcept {
        return (driverBudgetBytes > driverUsageBytes) ? (driverBudgetBytes - driverUsageBytes) : 0u;
    }

    std::string statusLine() const;
};

struct GpuMemoryAllocatorConfig {
    bool useBudgetExtension = true;
    bool useDedicatedAllocationsForImages = false;
    // Preferred block size forced onto large device-local allocations. 0 keeps VMA's
    // default heuristic (256 MiB on desktop), which is what we ship.
    std::uint32_t preferredLargeHeapBlockMiB = 0u;
};

// Pure formatting helper, unit-tested without a device.
std::string describeGpuMemory(const GpuMemoryStats& stats);

// Pure budget maths shared by the panel and the tests: how much a block wastes as
// a fraction of its size, clamped to [0, 1], and 0 for an empty block.
double computeBlockFragmentation(std::uint64_t blockBytes, std::uint64_t allocatedBytes) noexcept;

} // namespace sakura::vulkan
