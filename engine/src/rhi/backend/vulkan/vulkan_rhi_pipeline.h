#pragma once

#include "leisure/rhi/rhi_pipeline.h"
#include <vulkan/vulkan.h>
#include <vector>

namespace leisure {
    class IRHIDevice;
    class VulkanRHIDevice;

    /**
     * @brief Vulkan-based graphics pipeline implementation.
     */
    class VulkanRHIPipeline
        : public RHIBackendObject<RHIBackend::Vulkan, VulkanRHIPipeline,
                                  IRHIPipeline> {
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

        bool IsValid() const override { return pipeline_ != VK_NULL_HANDLE; }
        VkPipeline NativePipeline() const { return pipeline_; }

        VkPipelineLayout NativePipelineLayout() const { return pipeline_layout_; }
        VkDescriptorSetLayout NativeDescriptorSetLayout(uint32_t set_index) const;
        RHIPipelineBindPoint GetBindPoint() const override { return bind_point_; }

    private:
        bool CreateDescriptorSetLayouts(const RHIPipelineDesc& desc);
        bool CreatePipelineLayout(const RHIPipelineDesc& desc);
        bool CreateComputePipeline(const RHIPipelineDesc& desc);
        bool CreateGraphicsPipeline(const RHIPipelineDesc& desc);
        bool ValidatePushConstantLimit(VulkanRHIDevice* vulkan_device,
                                       const RHIPipelineDesc& desc) const;
        bool BuildGraphicsShaderStages(
            const RHIPipelineDesc& desc,
            std::vector<VkPipelineShaderStageCreateInfo>& shader_stages) const;
        bool BuildVertexInputState(
            const RHIPipelineDesc& desc,
            std::vector<VkVertexInputBindingDescription>& binding_descs,
            std::vector<VkVertexInputAttributeDescription>& attribute_descs,
            VkPipelineVertexInputStateCreateInfo& vertex_input) const;
        void BuildInputAssemblyState(
            const RHIPipelineDesc& desc,
            VkPipelineInputAssemblyStateCreateInfo& input_assembly) const;
        void BuildRasterizationState(
            const RHIPipelineDesc& desc,
            VkPipelineViewportStateCreateInfo& viewport_state,
            VkPipelineRasterizationStateCreateInfo& rasterizer,
            VkPipelineMultisampleStateCreateInfo& multisampling) const;
        void BuildColorBlendState(
            const RHIPipelineDesc& desc,
            std::vector<VkPipelineColorBlendAttachmentState>& blend_attachments,
            VkPipelineColorBlendStateCreateInfo& color_blending) const;
        void BuildDynamicState(
            const RHIPipelineDesc& desc,
            std::vector<VkDynamicState>& dynamic_states,
            VkPipelineDynamicStateCreateInfo& dynamic_state) const;
        void BuildDepthStencilState(
            const RHIPipelineDesc& desc,
            VkPipelineDepthStencilStateCreateInfo& depth_stencil) const;
        bool BuildRenderingInfo(
            const RHIPipelineDesc& desc,
            std::vector<VkFormat>& color_formats,
            VkPipelineRenderingCreateInfo& rendering_info) const;

        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkPipeline pipeline_ = VK_NULL_HANDLE;
        VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
        std::vector<VkDescriptorSetLayout> descriptor_set_layouts_;
        RHIPipelineBindPoint bind_point_ = RHIPipelineBindPoint::Graphics;
    };
}
