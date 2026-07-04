#include "vulkan_shader_module.h"
#include "shader_compiler.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_shader.h"
#include "rhi/backend/vulkan/vulkan_rhi_device.h"
#include <leisure/core/logger.h>
#include <vulkan/vulkan.h>

namespace leisure {
    class VulkanShaderModule::Impl {
    public:
        /**
         * @brief Constructs the implementation.
         * 
         * @param device RHI device for resource creation.
         */
        Impl(IRHIDevice* device)
            : logical_device_(static_cast<VulkanRHIDevice*>(device)->NativeDevice())
            , shader_module_(VK_NULL_HANDLE)
            , stage_(0) {
        }

        /**
         * @brief Destroys the implementation and frees resources.
         */
        ~Impl() {
            Cleanup();
        }

        /**
         * @brief Loads and compiles a shader from source file.
         * 
         * @param filepath Path to the .slang source file.
         * @param entry_point Entry point function name.
         * @return true if loading and compilation succeeds.
         */
        bool LoadFromFile(const std::string& filepath, const std::string& entry_point) {
            entry_point_ = entry_point;
            
            try {
                // Determine shader stage from filename or extension
                RHIShaderStage artifact_stage = RHIShaderStage::Vertex;
                if (filepath.find(".vert") != std::string::npos || 
                    filepath.find("vertex") != std::string::npos) {
                    stage_ = VK_SHADER_STAGE_VERTEX_BIT;
                    artifact_stage = RHIShaderStage::Vertex;
                } else if (filepath.find(".frag") != std::string::npos ||
                          filepath.find("fragment") != std::string::npos ||
                          filepath.find("pixel") != std::string::npos) {
                    stage_ = VK_SHADER_STAGE_FRAGMENT_BIT;
                    artifact_stage = RHIShaderStage::Fragment;
                } else {
                    LOG_WARN("Cannot determine shader stage from filename: {}", filepath);
                    stage_ = VK_SHADER_STAGE_VERTEX_BIT; // Default to vertex
                }

                RHIShaderArtifact artifact;
                artifact.stage = artifact_stage;
                artifact.target = RHIShaderTarget::SPIRV;
                artifact.source_path = filepath;
                artifact.entry_point = entry_point;

                const std::filesystem::path cached_spv_path =
                    ShaderCompiler::BuildArtifactCachePath(artifact, ".spv");

                // Compile Slang to SPIR-V
                bytecode_ = ShaderCompiler::CompileSlangToSPIRV(
                    filepath, entry_point, cached_spv_path.string());
                
                // Create Vulkan shader module
                VkShaderModuleCreateInfo create_info{};
                create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
                create_info.codeSize = bytecode_.size() * sizeof(uint32_t);
                create_info.pCode = bytecode_.data();
                
                if (vkCreateShaderModule(logical_device_, &create_info, nullptr, &shader_module_) != VK_SUCCESS) {
                    LOG_ERROR("Failed to create Vulkan shader module");
                    return false;
                }
                
                LOG_DEBUG("Shader module created: {} (stage: {}, size: {} bytes)", 
                           filepath, stage_, bytecode_.size() * sizeof(uint32_t));
                return true;
                
            } catch (const std::exception& e) {
                LOG_ERROR("Failed to load shader: {} - {}", filepath, e.what());
                return false;
            }
        }

        /**
         * @brief Gets the compiled shader bytecode.
         * 
         * @return const std::vector<uint32_t>& Compiled SPIR-V code.
         */
        const std::vector<uint32_t>& GetBytecode() const {
            return bytecode_;
        }

        /**
         * @brief Gets the shader stage type.
         * 
         * @return uint32_t Shader stage.
         */
        uint32_t GetStage() const {
            return stage_;
        }

        /**
         * @brief Gets the entry point name.
         * 
         * @return const std::string& Entry point function name.
         */
        const std::string& GetEntryPoint() const {
            return entry_point_;
        }

        VkShaderModule NativeShaderModule() const {
            return shader_module_;
        }

        /**
         * @brief Cleans up all resources.
         */
        void Cleanup() {
            if (shader_module_ != VK_NULL_HANDLE) {
                vkDestroyShaderModule(logical_device_, shader_module_, nullptr);
                shader_module_ = VK_NULL_HANDLE;
            }
            
            bytecode_.clear();
            entry_point_.clear();
            stage_ = 0;
        }

    private:
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkShaderModule shader_module_ = VK_NULL_HANDLE;
        std::vector<uint32_t> bytecode_;
        std::string entry_point_;
        uint32_t stage_ = 0;
    };

    VulkanShaderModule::VulkanShaderModule(IRHIDevice* device)
        : impl_(std::make_unique<Impl>(device)) {
    }

    VulkanShaderModule::~VulkanShaderModule() = default;

    bool VulkanShaderModule::LoadFromFile(const std::string& filepath, const std::string& entry_point) {
        return impl_->LoadFromFile(filepath, entry_point);
    }

    const std::vector<uint32_t>& VulkanShaderModule::GetBytecode() const {
        return impl_->GetBytecode();
    }

    uint32_t VulkanShaderModule::GetStage() const {
        return impl_->GetStage();
    }

    const std::string& VulkanShaderModule::GetEntryPoint() const {
        return impl_->GetEntryPoint();
    }

    VkShaderModule VulkanShaderModule::NativeShaderModule() const {
        return impl_->NativeShaderModule();
    }
}
