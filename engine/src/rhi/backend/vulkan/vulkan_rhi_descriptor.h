#pragma once

#include "leisure/rhi/rhi_descriptor.h"
#include <vulkan/vulkan.h>

namespace leisure {
    class IRHIDevice;

    class VulkanRHIDescriptorSetLayout : public IRHIDescriptorSetLayout {
    public:
        VulkanRHIDescriptorSetLayout(IRHIDevice* device,
                                     const std::vector<RHIDescriptorSetLayoutBinding>& bindings);
        ~VulkanRHIDescriptorSetLayout() override;

        void* GetNativeHandle() const override { return layout_; }

    private:
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
    };

    class VulkanRHIDescriptorPool : public IRHIDescriptorPool {
    public:
        VulkanRHIDescriptorPool(IRHIDevice* device,
                                uint32_t max_sets,
                                const std::vector<RHIDescriptorType>& pool_types);
        ~VulkanRHIDescriptorPool() override;

        void* AllocateDescriptorSet(IRHIDescriptorSetLayout* layout) override;
        void* AllocateDescriptorSetWithRawLayout(void* raw_layout) override;
        void WriteImageSampler(void* descriptor_set, uint32_t binding,
                               IRHITexture* texture, IRHISampler* sampler) override;
        void WriteBuffer(void* descriptor_set, uint32_t binding,
                         IRHIBuffer* buffer, size_t offset, size_t range,
                         RHIDescriptorType descriptor_type) override;
        void Reset() override;
        void FreeDescriptorSet(void* descriptor_set) override;

    private:
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkDescriptorPool pool_ = VK_NULL_HANDLE;
    };
}
