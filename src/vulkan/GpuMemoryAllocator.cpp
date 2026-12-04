#include "sakura/vulkan/GpuMemoryAllocator.hpp"

#include <algorithm>
#include <cstring>
#include <sstream>
#include <stdexcept>

namespace sakura::vulkan {
namespace {

std::string humanBytes(std::uint64_t bytes) {
    static const char* kUnits[] = {"B", "KiB", "MiB", "GiB"};
    double value = static_cast<double>(bytes);
    int unit = 0;
    while (value >= 1024.0 && unit < 3) {
        value /= 1024.0;
        ++unit;
    }
    std::ostringstream out;
    out.setf(std::ios::fixed);
    out.precision(value >= 100.0 ? 0 : (value >= 10.0 ? 1 : 2));
    out << value << ' ' << kUnits[unit];
    return out.str();
}

} // namespace

GpuMemoryAllocator::~GpuMemoryAllocator() { shutdown(); }

bool GpuMemoryAllocator::initialize(VkInstance instance, VkPhysicalDevice physicalDevice, VkDevice device,
                                   std::uint32_t apiVersion, const GpuMemoryAllocatorConfig& config) {
    if (instance == VK_NULL_HANDLE || physicalDevice == VK_NULL_HANDLE || device == VK_NULL_HANDLE) return false;
    if (allocator_ != VK_NULL_HANDLE) shutdown();

    config_ = config;
    device_ = device;
    physicalDevice_ = physicalDevice;

    VmaAllocatorCreateInfo info{};
    info.vulkanApiVersion = apiVersion;
    info.instance = instance;
    info.physicalDevice = physicalDevice;
    info.device = device;
    // The renderer loads everything through volk, so VMA must fetch its entry points
    // dynamically instead of relying on linked-in symbols.
    info.flags = VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT;

    if (config.preferredLargeHeapBlockMiB > 0u) {
        VmaDeviceMemoryCallbacks callbacks{};
        (void)callbacks; // reserved: block logging hook
    }

    if (vmaCreateAllocator(&info, &allocator_) != VK_SUCCESS) {
        allocator_ = VK_NULL_HANDLE;
        return false;
    }

    // Budget reporting only works when the extension was actually enabled on the device.
    budgetExtensionAvailable_ = config.useBudgetExtension && info.flags != 0u;
    peakAllocatedBytes_ = 0u;
    return true;
}

void GpuMemoryAllocator::shutdown() {
    if (allocator_ != VK_NULL_HANDLE) {
        vmaDestroyAllocator(allocator_);
        allocator_ = VK_NULL_HANDLE;
    }
    device_ = VK_NULL_HANDLE;
    physicalDevice_ = VK_NULL_HANDLE;
    peakAllocatedBytes_ = 0u;
}

GpuMemoryAllocator::BufferAllocation GpuMemoryAllocator::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                                                     bool hostVisible, const std::string& name) {
    BufferAllocation result{};
    if (allocator_ == VK_NULL_HANDLE) throw std::runtime_error("GpuMemoryAllocator::createBuffer before initialize()");
    result.size = std::max<VkDeviceSize>(size, 16);
    result.hostVisible = hostVisible;
    result.name = name;

    VkBufferCreateInfo bufferInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bufferInfo.size = result.size;
    bufferInfo.usage = usage;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    VmaAllocationCreateInfo allocInfo{};
    // AUTO lets VMA decide between a dedicated block and a sub-allocation, and between
    // device-local and host-visible memory, from the usage flags below.
    allocInfo.usage = hostVisible ? VMA_MEMORY_USAGE_AUTO
                                  : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (hostVisible) {
        allocInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
                          VMA_ALLOCATION_CREATE_MAPPED_BIT;
    }

    VmaAllocationInfo allocationInfo{};
    const VkResult rc = vmaCreateBuffer(allocator_, &bufferInfo, &allocInfo, &result.buffer, &result.allocation,
                                       &allocationInfo);
    if (rc != VK_SUCCESS) {
        throw std::runtime_error("vmaCreateBuffer failed for '" + name + "' (" + std::to_string(rc) + ")");
    }
    if (name.empty() == false) vmaSetAllocationName(allocator_, result.allocation, name.c_str());
    ++nextAllocationId_;
    return result;
}

GpuMemoryAllocator::ImageAllocation GpuMemoryAllocator::createImage(const VkImageCreateInfo& imageInfo,
                                                                   bool deviceLocal, const std::string& name) {
    ImageAllocation result{};
    if (allocator_ == VK_NULL_HANDLE) throw std::runtime_error("GpuMemoryAllocator::createImage before initialize()");
    result.format = imageInfo.format;
    result.name = name;

    VmaAllocationCreateInfo allocInfo{};
    allocInfo.usage = deviceLocal ? VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE : VMA_MEMORY_USAGE_AUTO;
    if (config_.useDedicatedAllocationsForImages) {
        allocInfo.flags |= VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
    }

    VmaAllocationInfo allocationMeta{};
    const VkResult rc = vmaCreateImage(allocator_, &imageInfo, &allocInfo, &result.image, &result.allocation,
                                       &allocationMeta);
    if (rc != VK_SUCCESS) {
        throw std::runtime_error("vmaCreateImage failed for '" + name + "' (" + std::to_string(rc) + ")");
    }
    if (!name.empty()) vmaSetAllocationName(allocator_, result.allocation, name.c_str());
    ++nextAllocationId_;
    return result;
}

void GpuMemoryAllocator::writeBuffer(const BufferAllocation& allocation, const void* source, VkDeviceSize bytes) {
    if (!allocation.valid()) throw std::runtime_error("writeBuffer on an invalid allocation");
    if (bytes > allocation.size) throw std::runtime_error("CPU write exceeds the Vulkan buffer allocation");
    void* mapped = nullptr;
    if (vmaMapMemory(allocator_, allocation.allocation, &mapped) != VK_SUCCESS || mapped == nullptr) {
        throw std::runtime_error("vmaMapMemory failed for '" + allocation.name + "'");
    }
    std::memcpy(mapped, source, static_cast<std::size_t>(bytes));
    vmaFlushAllocation(allocator_, allocation.allocation, 0, bytes);
    vmaUnmapMemory(allocator_, allocation.allocation);
}

void GpuMemoryAllocator::readBuffer(const BufferAllocation& allocation, void* destination, VkDeviceSize bytes) {
    if (!allocation.valid()) throw std::runtime_error("readBuffer on an invalid allocation");
    if (bytes > allocation.size) throw std::runtime_error("CPU read exceeds the Vulkan buffer allocation");
    void* mapped = nullptr;
    if (vmaMapMemory(allocator_, allocation.allocation, &mapped) != VK_SUCCESS || mapped == nullptr) {
        throw std::runtime_error("vmaMapMemory failed for '" + allocation.name + "'");
    }
    vmaInvalidateAllocation(allocator_, allocation.allocation, 0, bytes);
    std::memcpy(destination, mapped, static_cast<std::size_t>(bytes));
    vmaUnmapMemory(allocator_, allocation.allocation);
}

void GpuMemoryAllocator::destroyBuffer(BufferAllocation& allocation) {
    if (allocator_ != VK_NULL_HANDLE && allocation.buffer != VK_NULL_HANDLE) {
        vmaDestroyBuffer(allocator_, allocation.buffer, allocation.allocation);
    }
    allocation = {};
}

void GpuMemoryAllocator::destroyImage(ImageAllocation& image) {
    if (allocator_ != VK_NULL_HANDLE && image.image != VK_NULL_HANDLE) {
        vmaDestroyImage(allocator_, image.image, image.allocation);
    }
    image = {};
}

void GpuMemoryAllocator::beginFrame(std::uint64_t frameIndex) {
    if (allocator_ == VK_NULL_HANDLE) return;
    vmaSetCurrentFrameIndex(allocator_, static_cast<std::uint32_t>(frameIndex));
}

GpuMemoryStats GpuMemoryAllocator::stats() const {
    GpuMemoryStats out{};
    if (allocator_ == VK_NULL_HANDLE) {
        out.backendName += " (not initialized)";
        return out;
    }

    VmaBudget budgets[VK_MAX_MEMORY_HEAPS]{};
    vmaGetHeapBudgets(allocator_, budgets);

    VmaTotalStatistics totals{};
    vmaCalculateStatistics(allocator_, &totals);

    out.blockCount = totals.total.statistics.blockCount;
    out.allocationCount = totals.total.statistics.allocationCount;
    out.totalAllocatedBytes = totals.total.statistics.allocationBytes;
    out.totalBlockBytes = totals.total.statistics.blockBytes;
    out.fragmentationRatio = computeBlockFragmentation(out.totalBlockBytes, out.totalAllocatedBytes);
    peakAllocatedBytes_ = std::max(peakAllocatedBytes_, out.totalAllocatedBytes);
    out.peakAllocatedBytes = peakAllocatedBytes_;

    if (budgetExtensionAvailable_) {
        for (std::uint32_t heap = 0; heap < VK_MAX_MEMORY_HEAPS; ++heap) {
            const VmaBudget& budget = budgets[heap];
            if (budget.statistics.blockBytes == 0u && budget.budget == 0u) continue;
            out.driverBudgetBytes += budget.budget;
            out.driverUsageBytes += budget.usage;
        }
    }

    // Surface the largest heaps: that is where fragmentation actually lives.
    out.blocks.reserve(8);
    for (std::uint32_t heap = 0; heap < VK_MAX_MEMORY_HEAPS; ++heap) {
        const auto& heapStats = totals.memoryHeap[heap];
        if (heapStats.statistics.blockCount == 0u) continue;
        GpuMemoryBlockStats block{};
        block.memoryTypeIndex = heap;
        block.blockBytes = heapStats.statistics.blockBytes;
        block.allocatedBytes = heapStats.statistics.allocationBytes;
        block.allocationCount = heapStats.statistics.blockCount;
        block.deviceLocal = true;
        out.blocks.push_back(block);
    }
    std::sort(out.blocks.begin(), out.blocks.end(), [](const GpuMemoryBlockStats& a, const GpuMemoryBlockStats& b) {
        return a.blockBytes > b.blockBytes;
    });
    if (out.blocks.size() > 8u) out.blocks.resize(8u);
    return out;
}

} // namespace sakura::vulkan
