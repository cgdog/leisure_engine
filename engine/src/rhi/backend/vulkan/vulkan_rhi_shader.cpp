#include "vulkan_rhi_shader.h"
#include "vulkan_rhi_device.h"
#include <leisure/core/logger.h>
#include <fstream>
#include <vector>

namespace leisure {
    VulkanRHIShader::VulkanRHIShader(IRHIDevice* device, const std::string& file_path, RHIShaderStage stage)
        : stage_(stage) {
        
        logical_device_ = static_cast<VkDevice>(device->GetNativeDevice());
        
        // Read SPIRV file
        std::ifstream file(file_path, std::ios::ate | std::ios::binary);
        if (!file.is_open()) {
            LOG_ERROR("Failed to open shader file: {}", file_path);
            shader_module_ = VK_NULL_HANDLE;
            return;
        }
        
        size_t file_size = static_cast<size_t>(file.tellg());
        std::vector<char> buffer(file_size);
        file.seekg(0);
        file.read(buffer.data(), file_size);
        file.close();
        
        // Create shader module
        VkShaderModuleCreateInfo create_info{};
        create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        create_info.codeSize = buffer.size();
        create_info.pCode = reinterpret_cast<const uint32_t*>(buffer.data());
        
        if (vkCreateShaderModule(logical_device_, &create_info, nullptr, &shader_module_) != VK_SUCCESS) {
            LOG_ERROR("Failed to create Vulkan shader module from: {}", file_path);
            shader_module_ = VK_NULL_HANDLE;
        }
    }

    VulkanRHIShader::~VulkanRHIShader() {
        if (shader_module_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
            vkDestroyShaderModule(logical_device_, shader_module_, nullptr);
            shader_module_ = VK_NULL_HANDLE;
        }
    }
}
