#include "vulkan_rhi_descriptor.h"
#include "vulkan_rhi_texture.h"
#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_device.h"
#include <spdlog/spdlog.h>

namespace leisure {

    static VkDescriptorType ToVkDescriptorType(RHIDescriptorType type) {
        switch (type) {
            case RHIDescriptorType::CombinedImageSampler: return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            case RHIDescriptorType::UniformBuffer:        return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
            case RHIDescriptorType::StorageBuffer:        return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            default: return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        }
    }

    // ========== DescriptorSetLayout ==========

    VulkanRHIDescriptorSetLayout::VulkanRHIDescriptorSetLayout(
        IRHIDevice* device,
        const std::vector<RHIDescriptorSetLayoutBinding>& bindings) {

        logical_device_ = static_cast<VkDevice>(device->GetNativeDevice());

        std::vector<VkDescriptorSetLayoutBinding> vk_bindings;
        vk_bindings.reserve(bindings.size());
        for (const auto& b : bindings) {
            VkDescriptorSetLayoutBinding vk_b{};
            vk_b.binding = b.binding;
            vk_b.descriptorType = ToVkDescriptorType(b.descriptor_type);
            vk_b.descriptorCount = b.descriptor_count;
            vk_b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
            if (b.stage_flags != 0) {
                vk_b.stageFlags = b.stage_flags;
            }
            vk_bindings.push_back(vk_b);
        }

        VkDescriptorSetLayoutCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        info.bindingCount = static_cast<uint32_t>(vk_bindings.size());
        info.pBindings = vk_bindings.data();

        if (vkCreateDescriptorSetLayout(logical_device_, &info, nullptr, &layout_) != VK_SUCCESS) {
            SPDLOG_ERROR("Failed to create descriptor set layout");
            layout_ = VK_NULL_HANDLE;
        }
    }

    VulkanRHIDescriptorSetLayout::~VulkanRHIDescriptorSetLayout() {
        if (layout_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(logical_device_, layout_, nullptr);
            layout_ = VK_NULL_HANDLE;
        }
    }

    // ========== DescriptorPool ==========

    VulkanRHIDescriptorPool::VulkanRHIDescriptorPool(
        IRHIDevice* device,
        uint32_t max_sets,
        const std::vector<RHIDescriptorType>& pool_types) {

        logical_device_ = static_cast<VkDevice>(device->GetNativeDevice());

        std::vector<VkDescriptorPoolSize> pool_sizes;
        pool_sizes.reserve(pool_types.size());
        for (const auto& t : pool_types) {
            VkDescriptorPoolSize ps{};
            ps.type = ToVkDescriptorType(t);
            ps.descriptorCount = max_sets;
            pool_sizes.push_back(ps);
        }

        VkDescriptorPoolCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        info.maxSets = max_sets;
        info.poolSizeCount = static_cast<uint32_t>(pool_sizes.size());
        info.pPoolSizes = pool_sizes.data();

        if (vkCreateDescriptorPool(logical_device_, &info, nullptr, &pool_) != VK_SUCCESS) {
            SPDLOG_ERROR("Failed to create descriptor pool");
            pool_ = VK_NULL_HANDLE;
        }
    }

    VulkanRHIDescriptorPool::~VulkanRHIDescriptorPool() {
        if (pool_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
            vkDestroyDescriptorPool(logical_device_, pool_, nullptr);
            pool_ = VK_NULL_HANDLE;
        }
    }

    void* VulkanRHIDescriptorPool::AllocateDescriptorSet(IRHIDescriptorSetLayout* layout) {
        if (!layout || pool_ == VK_NULL_HANDLE) return nullptr;
        return AllocateDescriptorSetWithRawLayout(layout->GetNativeHandle());
    }

    void* VulkanRHIDescriptorPool::AllocateDescriptorSetWithRawLayout(void* raw_layout) {
        if (!raw_layout || pool_ == VK_NULL_HANDLE) return nullptr;

        VkDescriptorSetLayout vk_layout = static_cast<VkDescriptorSetLayout>(raw_layout);

        VkDescriptorSetAllocateInfo alloc_info{};
        alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        alloc_info.descriptorPool = pool_;
        alloc_info.descriptorSetCount = 1;
        alloc_info.pSetLayouts = &vk_layout;

        VkDescriptorSet descriptor_set;
        if (vkAllocateDescriptorSets(logical_device_, &alloc_info, &descriptor_set) != VK_SUCCESS) {
            SPDLOG_ERROR("Failed to allocate descriptor set");
            return nullptr;
        }
        return descriptor_set;
    }

    void VulkanRHIDescriptorPool::WriteImageSampler(void* descriptor_set, uint32_t binding,
                                                    IRHITexture* texture, IRHISampler* sampler) {
        if (!descriptor_set || !texture || !sampler) return;

        VkDescriptorImageInfo image_info{};
        image_info.imageLayout =
            texture->GetFormat() == RHITextureFormat::D32_SFLOAT ?
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL :
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        image_info.imageView = static_cast<VkImageView>(texture->GetNativeImageView());
        image_info.sampler = static_cast<VkSampler>(sampler->GetNativeHandle());

        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = static_cast<VkDescriptorSet>(descriptor_set);
        write.dstBinding = binding;
        write.dstArrayElement = 0;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.descriptorCount = 1;
        write.pImageInfo = &image_info;

        vkUpdateDescriptorSets(logical_device_, 1, &write, 0, nullptr);
    }

    void VulkanRHIDescriptorPool::WriteBuffer(void* descriptor_set, uint32_t binding,
                                              IRHIBuffer* buffer, size_t offset, size_t range,
                                              RHIDescriptorType descriptor_type) {
        if (!descriptor_set || !buffer) return;
        if (offset > buffer->GetSize()) {
            SPDLOG_ERROR("Descriptor buffer offset out of range: offset={}, size={}", offset, buffer->GetSize());
            return;
        }

        VkDescriptorBufferInfo buffer_info{};
        buffer_info.buffer = static_cast<VkBuffer>(buffer->GetNativeHandle());
        buffer_info.offset = offset;
        buffer_info.range = range == 0 ? buffer->GetSize() - offset : range;

        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = static_cast<VkDescriptorSet>(descriptor_set);
        write.dstBinding = binding;
        write.dstArrayElement = 0;
        write.descriptorType = ToVkDescriptorType(descriptor_type);
        write.descriptorCount = 1;
        write.pBufferInfo = &buffer_info;

        vkUpdateDescriptorSets(logical_device_, 1, &write, 0, nullptr);
    }

    void VulkanRHIDescriptorPool::Reset() {
        if (pool_ != VK_NULL_HANDLE) {
            vkResetDescriptorPool(logical_device_, pool_, 0);
        }
    }

    void VulkanRHIDescriptorPool::FreeDescriptorSet(void* descriptor_set) {
        if (pool_ != VK_NULL_HANDLE && descriptor_set) {
            VkDescriptorSet vk_set = static_cast<VkDescriptorSet>(descriptor_set);
            vkFreeDescriptorSets(logical_device_, pool_, 1, &vk_set);
        }
    }
}
