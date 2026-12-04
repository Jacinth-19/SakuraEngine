// The single translation unit that instantiates VulkanMemoryAllocator.
//
// The renderer resolves every Vulkan entry point through volk (see VulkanRenderer.cpp),
// so VMA is told not to link against static Vulkan symbols and to fetch what it needs
// from the loader instead. `vkGetInstanceProcAddr` / `vkGetDeviceProcAddr` are volk's
// loaded function pointers.
#include <volk.h>

#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#define VMA_IMPLEMENTATION
#define VMA_DEBUG_INITIALIZE_ALLOCATIONS 0
#include "vk_mem_alloc.h"
