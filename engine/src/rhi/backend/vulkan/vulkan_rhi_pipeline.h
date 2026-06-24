#pragma once

#include "leisure/rhi/rhi_pipeline.h"
#include <vulkan/vulkan.h>
#include <vector>

namespace leisure {
    class IRHIDevice;

    /**
     * @brief Vulkan-based graphics pipeline implementation.
     */
    class VulkanRHIPipeline : public IRHIPipeline {
    public:
        /**
         * @brief Constructs a Vulkan graphics pipeline.
         * 
         * @param device RHI device for resource creation.
         * @param desc Pipeline creation description.
         */
        VulkanRHIPipeline(IRHIDevice* device, const RHIPipelineDesc& desc);

        /**
         * @brief Destroys the pipeline.
         */
        ~VulkanRHIPipeline() override;

        /**
         * @brief Gets the native Vulkan pipeline handle.
         */
        void* GetNativeHandle() const override { return pipeline_; }

        /**
         * @brief Gets the native pipeline layout handle.
         */
        void* GetNativePipelineLayout() const override { return pipeline_layout_; }

        /**
         * @brief Gets the native descriptor set layout handle.
         */
        void* GetNativeDescriptorSetLayout() const override { return descriptor_set_layout_; }
        void* GetNativeDescriptorSetLayout(uint32_t set_index) const override;
        RHIPipelineBindPoint GetBindPoint() const override { return bind_point_; }

    private:
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkPipeline pipeline_ = VK_NULL_HANDLE;
        VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
        VkDescriptorSetLayout descriptor_set_layout_ = VK_NULL_HANDLE;
        std::vector<VkDescriptorSetLayout> descriptor_set_layouts_;
        RHIPipelineBindPoint bind_point_ = RHIPipelineBindPoint::Graphics;
    };
}
