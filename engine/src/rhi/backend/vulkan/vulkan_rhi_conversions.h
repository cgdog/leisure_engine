#pragma once

#include "leisure/rhi/rhi_constants.h"
#include "leisure/rhi/rhi_descriptor.h"

#include <vulkan/vulkan.h>

namespace leisure {

inline VkShaderStageFlags ToVkShaderStages(uint32_t stage_flags) {
    VkShaderStageFlags result = 0;
    if (stage_flags & ShaderStage::Vertex) {
        result |= VK_SHADER_STAGE_VERTEX_BIT;
    }
    if (stage_flags & ShaderStage::Fragment) {
        result |= VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    if (stage_flags & ShaderStage::Compute) {
        result |= VK_SHADER_STAGE_COMPUTE_BIT;
    }
    return result;
}

inline VkDescriptorType ToVkDescriptorType(RHIDescriptorType type) {
    switch (type) {
        case RHIDescriptorType::CombinedImageSampler:
            return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        case RHIDescriptorType::UniformBuffer:
            return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        case RHIDescriptorType::ReadOnlyStorageBuffer:
        case RHIDescriptorType::ReadWriteStorageBuffer:
            return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    }
    return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
}

}  // namespace leisure
