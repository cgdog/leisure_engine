#include "vulkan_rhi_descriptor.h"
#include "vulkan_rhi_buffer.h"
#include "vulkan_rhi_device.h"
#include "vulkan_rhi_pipeline.h"
#include "vulkan_rhi_texture.h"
#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_pipeline.h"
#include <leisure/core/logger.h>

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

    VulkanRHIBindGroupLayout::VulkanRHIBindGroupLayout(
        IRHIDevice* device,
        const std::vector<RHIBindGroupLayoutBinding>& bindings) {

        logical_device_ = static_cast<VulkanRHIDevice*>(device)->NativeDevice();
        bindings_ = bindings;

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
            LOG_ERROR("Failed to create descriptor set layout");
            layout_ = VK_NULL_HANDLE;
        }
    }

    VulkanRHIBindGroupLayout::~VulkanRHIBindGroupLayout() {
        if (layout_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(logical_device_, layout_, nullptr);
            layout_ = VK_NULL_HANDLE;
        }
    }

    // ========== DescriptorPool ==========

    VulkanRHIBindGroupPool::VulkanRHIBindGroupPool(
        IRHIDevice* device,
        uint32_t max_sets,
        const std::vector<RHIDescriptorType>& pool_types) {

        logical_device_ = static_cast<VulkanRHIDevice*>(device)->NativeDevice();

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
            LOG_ERROR("Failed to create descriptor pool");
            pool_ = VK_NULL_HANDLE;
        }
    }

    VulkanRHIBindGroupPool::~VulkanRHIBindGroupPool() {
        if (pool_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
            vkDestroyDescriptorPool(logical_device_, pool_, nullptr);
            pool_ = VK_NULL_HANDLE;
        }
    }

    VkDescriptorSet VulkanRHIBindGroupPool::AllocateDescriptorSet(
        VkDescriptorSetLayout layout) {
        if (layout == VK_NULL_HANDLE || pool_ == VK_NULL_HANDLE) {
            return VK_NULL_HANDLE;
        }

        VkDescriptorSetAllocateInfo alloc_info{};
        alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        alloc_info.descriptorPool = pool_;
        alloc_info.descriptorSetCount = 1;
        alloc_info.pSetLayouts = &layout;

        VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
        if (vkAllocateDescriptorSets(logical_device_, &alloc_info, &descriptor_set) != VK_SUCCESS) {
            LOG_ERROR("Failed to allocate descriptor set");
            return VK_NULL_HANDLE;
        }
        return descriptor_set;
    }

    std::unique_ptr<IRHIBindGroup>
    VulkanRHIBindGroupPool::AllocateBindGroupWithNativeLayout(
        VkDescriptorSetLayout layout) {
        VkDescriptorSet descriptor_set = AllocateDescriptorSet(layout);
        if (descriptor_set == VK_NULL_HANDLE) {
            return nullptr;
        }
        return std::make_unique<VulkanRHIBindGroup>(descriptor_set);
    }

    std::unique_ptr<IRHIBindGroup> VulkanRHIBindGroupPool::AllocateBindGroup(
        IRHIBindGroupLayout* layout) {
        auto* vulkan_layout = dynamic_cast<VulkanRHIBindGroupLayout*>(layout);
        if (!vulkan_layout || !vulkan_layout->IsValid()) {
            LOG_ERROR("Vulkan bind-group allocation received an invalid or non-Vulkan layout");
            return nullptr;
        }
        return AllocateBindGroupWithNativeLayout(vulkan_layout->NativeLayout());
    }

    std::unique_ptr<IRHIBindGroup> VulkanRHIBindGroupPool::AllocateBindGroup(
        IRHIPipeline* pipeline, uint32_t set_index) {
        if (!pipeline) {
            return nullptr;
        }
        auto* vulkan_pipeline = dynamic_cast<VulkanRHIPipeline*>(pipeline);
        if (!vulkan_pipeline) {
            return nullptr;
        }
        return AllocateBindGroupWithNativeLayout(
            vulkan_pipeline->NativeDescriptorSetLayout(set_index));
    }

    void VulkanRHIBindGroupPool::WriteImageSampler(
        IRHIBindGroup* bind_group, uint32_t binding, IRHITexture* texture,
        IRHISampler* sampler) {
        auto* vulkan_bind_group = dynamic_cast<VulkanRHIBindGroup*>(bind_group);
        if (!vulkan_bind_group || !vulkan_bind_group->IsValid()) {
            LOG_ERROR("Vulkan descriptor sampler write received an invalid or non-Vulkan bind group");
            return;
        }
        WriteImageSampler(
            vulkan_bind_group->NativeDescriptorSet(), binding, texture, sampler);
    }

    void VulkanRHIBindGroupPool::WriteImageSampler(VkDescriptorSet descriptor_set, uint32_t binding,
                                                    IRHITexture* texture, IRHISampler* sampler) {
        if (descriptor_set == VK_NULL_HANDLE || !texture || !sampler) return;
        auto* vulkan_sampler = dynamic_cast<VulkanRHISampler*>(sampler);
        if (!vulkan_sampler || !vulkan_sampler->IsValid()) {
            LOG_ERROR("Vulkan descriptor sampler write received an invalid or non-Vulkan sampler");
            return;
        }

        VkDescriptorImageInfo image_info{};
        image_info.imageLayout =
            texture->GetFormat() == RHITextureFormat::D32_SFLOAT ?
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL :
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        auto* vulkan_texture = dynamic_cast<VulkanRHITexture*>(texture);
        if (!vulkan_texture || !vulkan_texture->IsValid()) {
            LOG_ERROR("Vulkan descriptor image write received an invalid or non-Vulkan texture");
            return;
        }
        image_info.imageView = vulkan_texture->NativeImageView();
        image_info.sampler = vulkan_sampler->NativeSampler();

        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = descriptor_set;
        write.dstBinding = binding;
        write.dstArrayElement = 0;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.descriptorCount = 1;
        write.pImageInfo = &image_info;

        vkUpdateDescriptorSets(logical_device_, 1, &write, 0, nullptr);
    }

    void VulkanRHIBindGroupPool::WriteBuffer(
        IRHIBindGroup* bind_group, uint32_t binding, IRHIBuffer* buffer,
        size_t offset, size_t range, RHIDescriptorType descriptor_type) {
        auto* vulkan_bind_group = dynamic_cast<VulkanRHIBindGroup*>(bind_group);
        if (!vulkan_bind_group || !vulkan_bind_group->IsValid()) {
            LOG_ERROR("Vulkan descriptor buffer write received an invalid or non-Vulkan bind group");
            return;
        }
        WriteBuffer(
            vulkan_bind_group->NativeDescriptorSet(), binding, buffer, offset,
            range, descriptor_type);
    }

    void VulkanRHIBindGroupPool::WriteBuffer(VkDescriptorSet descriptor_set, uint32_t binding,
                                              IRHIBuffer* buffer, size_t offset, size_t range,
                                              RHIDescriptorType descriptor_type) {
        if (descriptor_set == VK_NULL_HANDLE || !buffer) return;
        auto* vulkan_buffer = dynamic_cast<VulkanRHIBuffer*>(buffer);
        if (!vulkan_buffer || !vulkan_buffer->IsValid()) {
            LOG_ERROR("Vulkan descriptor buffer write received an invalid or non-Vulkan buffer");
            return;
        }
        if (offset > buffer->GetSize()) {
            LOG_ERROR("Descriptor buffer offset out of range: offset={}, size={}", offset, buffer->GetSize());
            return;
        }

        VkDescriptorBufferInfo buffer_info{};
        buffer_info.buffer = vulkan_buffer->NativeBuffer();
        buffer_info.offset = offset;
        buffer_info.range = range == 0 ? buffer->GetSize() - offset : range;

        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = descriptor_set;
        write.dstBinding = binding;
        write.dstArrayElement = 0;
        write.descriptorType = ToVkDescriptorType(descriptor_type);
        write.descriptorCount = 1;
        write.pBufferInfo = &buffer_info;

        vkUpdateDescriptorSets(logical_device_, 1, &write, 0, nullptr);
    }

    void VulkanRHIBindGroupPool::Reset() {
        if (pool_ != VK_NULL_HANDLE) {
            vkResetDescriptorPool(logical_device_, pool_, 0);
        }
    }

    void VulkanRHIBindGroupPool::FreeBindGroup(IRHIBindGroup* bind_group) {
        auto* vulkan_bind_group = dynamic_cast<VulkanRHIBindGroup*>(bind_group);
        if (!vulkan_bind_group) {
            return;
        }
        FreeDescriptorSet(vulkan_bind_group->ReleaseNativeDescriptorSet());
    }

    void VulkanRHIBindGroupPool::FreeDescriptorSet(VkDescriptorSet descriptor_set) {
        if (pool_ != VK_NULL_HANDLE && descriptor_set != VK_NULL_HANDLE) {
            vkFreeDescriptorSets(logical_device_, pool_, 1, &descriptor_set);
        }
    }
}
