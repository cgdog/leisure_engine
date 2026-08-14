#pragma once

#include "leisure/rhi/rhi_descriptor.h"
#include <vulkan/vulkan.h>

namespace leisure {
    class IRHIDevice;

    class VulkanRHIBindGroupLayout
        : public RHIBackendObject<RHIBackend::Vulkan,
                                  VulkanRHIBindGroupLayout,
                                  IRHIBindGroupLayout> {
    public:
        VulkanRHIBindGroupLayout(IRHIDevice* device,
                                     const std::vector<RHIBindGroupLayoutBinding>& bindings);
        ~VulkanRHIBindGroupLayout() override;

        bool IsValid() const override { return layout_ != VK_NULL_HANDLE; }
        VkDescriptorSetLayout NativeLayout() const { return layout_; }
        const std::vector<RHIBindGroupLayoutBinding>& GetBindings()
            const override {
            return bindings_;
        }

    private:
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
        std::vector<RHIBindGroupLayoutBinding> bindings_;
    };

    class VulkanRHIBindGroup final
        : public RHIBackendObject<RHIBackend::Vulkan, VulkanRHIBindGroup,
                                  IRHIBindGroup> {
    public:
        explicit VulkanRHIBindGroup(VkDescriptorSet descriptor_set)
            : descriptor_set_(descriptor_set) {}

        bool IsValid() const override {
            return descriptor_set_ != VK_NULL_HANDLE;
        }
        VkDescriptorSet NativeDescriptorSet() const { return descriptor_set_; }
        VkDescriptorSet ReleaseNativeDescriptorSet() {
            VkDescriptorSet descriptor_set = descriptor_set_;
            descriptor_set_ = VK_NULL_HANDLE;
            return descriptor_set;
        }

    private:
        VkDescriptorSet descriptor_set_ = VK_NULL_HANDLE;
    };

    class VulkanRHIBindGroupPool
        : public RHIBackendObject<RHIBackend::Vulkan,
                                  VulkanRHIBindGroupPool,
                                  IRHIBindGroupPool> {
    public:
        VulkanRHIBindGroupPool(IRHIDevice* device,
                                uint32_t max_sets,
                                const std::vector<RHIDescriptorType>& pool_types);
        ~VulkanRHIBindGroupPool() override;

        std::unique_ptr<IRHIBindGroup> AllocateBindGroup(
            IRHIBindGroupLayout* layout) override;
        std::unique_ptr<IRHIBindGroup> AllocateBindGroup(
            IRHIPipeline* pipeline, uint32_t set_index) override;
        void WriteImageSampler(IRHIBindGroup* bind_group, uint32_t binding,
                               IRHITexture* texture,
                               IRHISampler* sampler) override;
        void WriteBuffer(IRHIBindGroup* bind_group, uint32_t binding,
                         IRHIBuffer* buffer, size_t offset, size_t range,
                         RHIDescriptorType descriptor_type) override;
        void FreeBindGroup(IRHIBindGroup* bind_group) override;
        void Reset() override;

    private:
        std::unique_ptr<IRHIBindGroup> AllocateBindGroupWithNativeLayout(
            VkDescriptorSetLayout layout);
        VkDescriptorSet AllocateDescriptorSet(VkDescriptorSetLayout layout);
        void WriteImageSampler(VkDescriptorSet descriptor_set, uint32_t binding,
                               IRHITexture* texture, IRHISampler* sampler);
        void WriteBuffer(VkDescriptorSet descriptor_set, uint32_t binding,
                         IRHIBuffer* buffer, size_t offset, size_t range,
                         RHIDescriptorType descriptor_type);
        void FreeDescriptorSet(VkDescriptorSet descriptor_set);

        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkDescriptorPool pool_ = VK_NULL_HANDLE;
    };
}
