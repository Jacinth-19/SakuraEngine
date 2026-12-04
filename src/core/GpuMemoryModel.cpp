#include "sakura/vulkan/GpuMemoryModel.hpp"

#include <algorithm>
#include <sstream>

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

double computeBlockFragmentation(std::uint64_t blockBytes, std::uint64_t allocatedBytes) noexcept {
    if (blockBytes == 0u) return 0.0;
    if (allocatedBytes >= blockBytes) return 0.0;
    return static_cast<double>(blockBytes - allocatedBytes) / static_cast<double>(blockBytes);
}

std::string describeGpuMemory(const GpuMemoryStats& stats) {
    std::ostringstream out;
    out << stats.backendName << " | blocks " << stats.blockCount << " (" << humanBytes(stats.totalBlockBytes)
        << ") | in use " << humanBytes(stats.totalAllocatedBytes) << " in " << stats.allocationCount
        << " allocations | peak " << humanBytes(stats.peakAllocatedBytes) << " | frag "
        << static_cast<int>(stats.fragmentationRatio * 100.0) << '%';
    if (stats.driverBudgetBytes > 0u) {
        out << " | budget " << humanBytes(stats.driverUsageBytes) << '/' << humanBytes(stats.driverBudgetBytes);
    } else {
        out << " | budget n/a (VK_EXT_memory_budget off)";
    }
    return out.str();
}

std::string GpuMemoryStats::statusLine() const { return describeGpuMemory(*this); }


} // namespace sakura::vulkan
