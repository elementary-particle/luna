#ifndef LUNA_RENDER_SKIA_VMA_H
#define LUNA_RENDER_SKIA_VMA_H

#include <cstdint>

#include <skia/gpu/vk/VulkanMemoryAllocator.h>
#include <vulkan/vulkan.h>

namespace luna::backend::skia {

sk_sp<skgpu::VulkanMemoryAllocator> MakeVulkanMemoryAllocator(
    VkInstance instance, VkPhysicalDevice physical_device, VkDevice device,
    PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr,
    PFN_vkGetDeviceProcAddr vkGetDeviceProcAddr, uint32_t api_version);

} // namespace luna::backend::skia

#endif
