#include "vulkan_rhi_shader.h"
#include "vulkan_rhi_device.h"
#include <leisure/core/logger.h>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

namespace leisure {
namespace {

std::vector<uint32_t> ReadSPIRVFile(const std::string& file_path) {
    std::ifstream file(file_path, std::ios::ate | std::ios::binary);
    if (!file.is_open()) {
        LOG_ERROR("Failed to open Vulkan shader artifact: {}", file_path);
        return {};
    }

    const std::streamsize file_size = file.tellg();
    if (file_size <= 0 ||
        file_size % static_cast<std::streamsize>(sizeof(uint32_t)) != 0) {
        LOG_ERROR("Invalid Vulkan shader artifact size: {} bytes ({})",
                  file_size, file_path);
        return {};
    }

    std::vector<uint32_t> buffer(
        static_cast<size_t>(file_size) / sizeof(uint32_t));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(buffer.data()), file_size)) {
        LOG_ERROR("Failed to read Vulkan shader artifact: {}", file_path);
        return {};
    }
    return buffer;
}

}  // namespace

    VulkanRHIShader::VulkanRHIShader(
        IRHIDevice* device, const RHIShaderArtifact& artifact)
        : stage_(artifact.stage) {
        
        logical_device_ = static_cast<VulkanRHIDevice*>(device)->NativeDevice();

        if (artifact.target != RHIShaderTarget::BackendDefault &&
            artifact.target != RHIShaderTarget::SPIRV) {
            LOG_WARN("Creating Vulkan shader from non-SPIR-V artifact target");
        }

        std::vector<uint32_t> file_bytecode;
        const std::vector<uint32_t>* bytecode = &artifact.spirv_bytecode;
        if (bytecode->empty()) {
            if (artifact.compiled_path.empty()) {
                LOG_ERROR(
                    "Vulkan shader artifact missing SPIR-V bytecode and path "
                    "(source='{}', entry='{}')",
                    artifact.source_path, artifact.entry_point);
                shader_module_ = VK_NULL_HANDLE;
                return;
            }
            file_bytecode = ReadSPIRVFile(artifact.compiled_path);
            bytecode = &file_bytecode;
        }
        if (bytecode->empty()) {
            shader_module_ = VK_NULL_HANDLE;
            return;
        }

        VkShaderModuleCreateInfo create_info{};
        create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        create_info.codeSize = bytecode->size() * sizeof(uint32_t);
        create_info.pCode = bytecode->data();
        
        if (vkCreateShaderModule(logical_device_, &create_info, nullptr, &shader_module_) != VK_SUCCESS) {
            LOG_ERROR(
                "Failed to create Vulkan shader module from artifact: {}",
                artifact.compiled_path.empty() ? artifact.source_path :
                                                 artifact.compiled_path);
            shader_module_ = VK_NULL_HANDLE;
        }
    }

    VulkanRHIShader::VulkanRHIShader(
        IRHIDevice* device, const std::string& file_path,
        RHIShaderStage stage)
        : VulkanRHIShader(
              device, RHIShaderArtifact{.stage = stage,
                                        .target = RHIShaderTarget::SPIRV,
                                        .compiled_path = file_path}) {}

    VulkanRHIShader::~VulkanRHIShader() {
        if (shader_module_ != VK_NULL_HANDLE && logical_device_ != VK_NULL_HANDLE) {
            vkDestroyShaderModule(logical_device_, shader_module_, nullptr);
            shader_module_ = VK_NULL_HANDLE;
        }
    }
}
