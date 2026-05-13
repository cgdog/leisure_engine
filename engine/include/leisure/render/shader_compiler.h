#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace leisure {
    /**
     * @brief Utility class for compiling Slang shaders.
     * 
     * Handles:
     * - Invoking slangc compiler
     * - Reading compiled SPIR-V bytecode
     * - Caching compilation results
     */
    class ShaderCompiler {
    public:
        /**
         * @brief Compiles a Slang shader file to SPIR-V.
         * 
         * @param input_path Path to .slang source file.
         * @param entry_point Entry point function name.
         * @param output_path Path for output SPIR-V file (optional, for caching).
         * @return std::vector<uint32_t> Compiled SPIR-V bytecode.
         */
        static std::vector<uint32_t> CompileSlangToSPIRV(
            const std::string& input_path,
            const std::string& entry_point,
            const std::string& output_path = ""
        );

        /**
         * @brief Reads SPIR-V binary file.
         * 
         * @param filepath Path to .spv file.
         * @return std::vector<uint32_t> SPIR-V bytecode.
         */
        static std::vector<uint32_t> ReadSPIRVFile(const std::string& filepath);

        /**
         * @brief Gets the slangc compiler path.
         * 
         * @return std::string Path to slangc executable.
         */
        static std::string GetSlangcPath();

    private:
        /**
         * @brief Executes a shell command and returns output.
         * 
         * @param command Command to execute.
         * @return int Exit code (0 for success).
         */
        static int ExecuteCommand(const std::string& command);
    };
}
