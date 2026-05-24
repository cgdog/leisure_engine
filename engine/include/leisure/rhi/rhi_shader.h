#pragma once

#include <memory>
#include <string>
#include <cstdint>

namespace leisure {
    class IRHIDevice;

    /**
     * @brief Shader stage enumeration.
     */
    enum class RHIShaderStage : uint32_t {
        Vertex,
        Fragment,
        // TODO: Add more stages (Geometry, Tessellation, Compute, etc.)
    };

    /**
     * @brief Abstract interface for RHI shader module.
     * 
     * Provides a backend-independent abstraction for compiled shader modules.
     */
    class IRHIShader {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHIShader() = default;

        /**
         * @brief Gets the shader stage.
         * 
         * @return RHIShaderStage Shader stage.
         */
        virtual RHIShaderStage GetStage() const = 0;

        /**
         * @brief Gets the native handle (backend-specific).
         * 
         * @return void* Native handle (VkShaderModule for Vulkan, id<MTLFunction> for Metal, etc.).
         */
        virtual void* GetNativeHandle() const = 0;

    protected:
        IRHIShader() = default;
    };

    /**
     * @brief Factory function to create a backend-specific shader from compiled SPIRV/Slang binary.
     * 
     * @param device RHI device for resource creation.
     * @param file_path Path to compiled shader binary (.spv or .slangbin).
     * @param stage Shader stage.
     * @return std::unique_ptr<IRHIShader> Backend-specific shader implementation.
     */
    std::unique_ptr<IRHIShader> CreateRHIShader(IRHIDevice* device, const std::string& file_path, RHIShaderStage stage);
}
