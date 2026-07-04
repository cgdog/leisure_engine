#pragma once

#include "leisure/rhi/rhi_shader.h"
#include <vulkan/vulkan.h>

namespace leisure {
    class IRHIDevice;

    /**
     * @brief Vulkan-based shader module implementation.
     */
    class VulkanRHIShader : public IRHIShader {
    public:
        /**
         * @brief Constructs a Vulkan shader module from SPIRV file.
         * 
         * @param device RHI device for resource creation.
         * @param file_path Path to compiled SPIRV file (.spv).
         * @param stage Shader stage.
         */
        VulkanRHIShader(IRHIDevice* device,
                        const RHIShaderArtifact& artifact);
        VulkanRHIShader(IRHIDevice* device, const std::string& file_path,
                        RHIShaderStage stage);

        /**
         * @brief Destroys the shader module.
         */
        ~VulkanRHIShader() override;

        /**
         * @brief Gets the shader stage.
         */
        RHIShaderStage GetStage() const override { return stage_; }

        bool IsValid() const override { return shader_module_ != VK_NULL_HANDLE; }
        VkShaderModule NativeShaderModule() const { return shader_module_; }

    private:
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkShaderModule shader_module_ = VK_NULL_HANDLE;
        RHIShaderStage stage_;
    };
}
