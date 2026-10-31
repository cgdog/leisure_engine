#include "vulkan_rhi_shader.h"
#include "vulkan_rhi_device.h"
#include "core/utf8_path.h"
#include <leisure/core/logger.h>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace leisure {
namespace {

std::vector<uint8_t> ReadBinaryFile(const std::string& file_path) {
    std::ifstream file(PathFromUtf8(file_path), std::ios::ate | std::ios::binary);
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

    std::vector<uint8_t> buffer(static_cast<size_t>(file_size));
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

        if (artifact.target != RHIShaderTarget::SPIRV) {
            LOG_ERROR("Vulkan requires an explicitly typed SPIR-V artifact");
            return;
        }

        std::vector<uint8_t> file_bytecode;
        const std::vector<uint8_t>* bytecode = &artifact.binary;
        if (bytecode->empty()) {
            if (artifact.artifact_path.empty()) {
                LOG_ERROR(
                    "Vulkan shader artifact missing SPIR-V bytecode and path "
                    "(source='{}', entry='{}')",
                    artifact.source_path, artifact.entry_point);
                shader_module_ = VK_NULL_HANDLE;
                return;
            }
            file_bytecode = ReadBinaryFile(artifact.artifact_path);
            bytecode = &file_bytecode;
        }
        if (bytecode->empty() || bytecode->size() % sizeof(uint32_t) != 0) {
            LOG_ERROR("Vulkan SPIR-V artifact has invalid byte size: {}",
                      bytecode->size());
            shader_module_ = VK_NULL_HANDLE;
            return;
        }

        std::vector<uint32_t> aligned_bytecode(
            bytecode->size() / sizeof(uint32_t));
        std::memcpy(aligned_bytecode.data(), bytecode->data(),
                    bytecode->size());

        VkShaderModuleCreateInfo create_info{};
        create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        create_info.codeSize = bytecode->size();
        create_info.pCode = aligned_bytecode.data();
        
        if (vkCreateShaderModule(logical_device_, &create_info, nullptr, &shader_module_) != VK_SUCCESS) {
            LOG_ERROR(
                "Failed to create Vulkan shader module from artifact: {}",
                artifact.artifact_path.empty() ? artifact.source_path :
                                                 artifact.artifact_path);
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
