#pragma once

#include "leisure/render/shader_module.h"
#include <memory>
#include <string>
#include <vector>
#include <cstdint>

namespace leisure {
    class IRHIDevice;

    /**
     * @brief Vulkan-based shader module implementation.
     * 
     * Implements IShaderModule interface using Vulkan API.
     * Supports Slang shader compilation to SPIR-V.
     */
    class VulkanShaderModule : public IShaderModule {
    public:
        /**
         * @brief Constructs a VulkanShaderModule object.
         * 
         * @param device RHI device for resource creation.
         */
        VulkanShaderModule(IRHIDevice* device);

        /**
         * @brief Destroys the VulkanShaderModule object.
         */
        ~VulkanShaderModule() override;

        /**
         * @brief Loads and compiles a shader from source file.
         * 
         * @param filepath Path to the .slang source file.
         * @param entry_point Entry point function name (e.g., "main").
         * @return true if loading and compilation succeeds.
         */
        bool LoadFromFile(const std::string& filepath, const std::string& entry_point) override;

        /**
         * @brief Gets the compiled shader bytecode.
         * 
         * @return const std::vector<uint32_t>& Compiled SPIR-V code.
         */
        const std::vector<uint32_t>& GetBytecode() const override;

        /**
         * @brief Gets the shader stage type.
         * 
         * @return uint32_t Shader stage (VK_SHADER_STAGE_VERTEX_BIT, etc.).
         */
        uint32_t GetStage() const override;

        /**
         * @brief Gets the entry point name.
         * 
         * @return const std::string& Entry point function name.
         */
        const std::string& GetEntryPoint() const override;

        /**
         * @brief Gets the native Vulkan shader module handle.
         * 
         * @return void* VkShaderModule pointer.
         */
        void* GetNativeHandle() const;

    private:
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
