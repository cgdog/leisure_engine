#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace leisure {
    /**
     * @brief Abstract interface for shader module management.
     * 
     * Provides a backend-independent abstraction for:
     * - Loading shader source files (.slang)
     * - Compiling shaders to target format (SPIR-V, MSL, DXIL)
     * - Managing compiled shader modules
     * - Caching compilation results
     */
    class IShaderModule {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IShaderModule() = default;

        /**
         * @brief Loads and compiles a shader from source file.
         * 
         * @param filepath Path to the .slang source file.
         * @param entry_point Entry point function name (e.g., "main").
         * @return true if loading and compilation succeeds.
         */
        virtual bool LoadFromFile(const std::string& filepath, const std::string& entry_point) = 0;

        /**
         * @brief Gets the compiled shader bytecode.
         * 
         * @return const std::vector<uint32_t>& Compiled SPIR-V code (for Vulkan).
         */
        virtual const std::vector<uint32_t>& GetBytecode() const = 0;

        /**
         * @brief Gets the shader stage type.
         * 
         * @return uint32_t Shader stage (VK_SHADER_STAGE_VERTEX_BIT, etc.).
         */
        virtual uint32_t GetStage() const = 0;

        /**
         * @brief Gets the entry point name.
         * 
         * @return const std::string& Entry point function name.
         */
        virtual const std::string& GetEntryPoint() const = 0;

    protected:
        IShaderModule() = default;
    };
}
