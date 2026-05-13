#include "vulkan_shader_module.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/render/shader_compiler.h"
#include <spdlog/spdlog.h>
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
            : rhi_device_(device)
            , logical_device_(static_cast<VkDevice>(device->GetNativeDevice()))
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
                // Compile Slang to SPIR-V
                bytecode_ = ShaderCompiler::CompileSlangToSPIRV(filepath, entry_point);
                
                // Determine shader stage from filename or extension
                if (filepath.find(".vert") != std::string::npos || 
                    filepath.find("vertex") != std::string::npos) {
                    stage_ = VK_SHADER_STAGE_VERTEX_BIT;
                } else if (filepath.find(".frag") != std::string::npos ||
                          filepath.find("fragment") != std::string::npos ||
                          filepath.find("pixel") != std::string::npos) {
                    stage_ = VK_SHADER_STAGE_FRAGMENT_BIT;
                } else {
                    SPDLOG_WARN("Cannot determine shader stage from filename: {}", filepath);
                    stage_ = VK_SHADER_STAGE_VERTEX_BIT; // Default to vertex
                }
                
                // Create Vulkan shader module
                VkShaderModuleCreateInfo create_info{};
                create_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
                create_info.codeSize = bytecode_.size() * sizeof(uint32_t);
                create_info.pCode = bytecode_.data();
                
                if (vkCreateShaderModule(logical_device_, &create_info, nullptr, &shader_module_) != VK_SUCCESS) {
                    SPDLOG_ERROR("Failed to create Vulkan shader module");
                    return false;
                }
                
                SPDLOG_DEBUG("Shader module created: {} (stage: {}, size: {} bytes)", 
                           filepath, stage_, bytecode_.size() * sizeof(uint32_t));
                return true;
                
            } catch (const std::exception& e) {
                SPDLOG_ERROR("Failed to load shader: {} - {}", filepath, e.what());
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

        /**
         * @brief Gets the native Vulkan shader module handle.
         * 
         * @return void* VkShaderModule pointer.
         */
        void* GetNativeHandle() const {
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
        IRHIDevice* rhi_device_ = nullptr;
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

    void* VulkanShaderModule::GetNativeHandle() const {
        return impl_->GetNativeHandle();
    }
}
