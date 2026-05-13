#include "leisure/render/shader_compiler.h"
#include <spdlog/spdlog.h>
#include <fstream>
#include <cstdlib>
#include <stdexcept>

#ifdef _WIN32
    #include <windows.h>
#else
    #include <unistd.h>
    #include <sys/stat.h>
#endif

namespace leisure {
    std::string ShaderCompiler::GetSlangcPath() {
        // Check environment variable first
        const char* vulkan_sdk = std::getenv("VULKAN_SDK");
        if (vulkan_sdk) {
            std::string path = std::string(vulkan_sdk) + "/bin/slangc";
            
            // Check if file exists
            struct stat buffer;
            if (stat(path.c_str(), &buffer) == 0) {
                SPDLOG_DEBUG("Found slangc at: {}", path);
                return path;
            }
        }
        
        // Fallback to common locations
        std::vector<std::string> candidates = {
            "/usr/local/bin/slangc",
            "/opt/homebrew/bin/slangc",
            "/usr/bin/slangc"
        };
        
        for (const auto& path : candidates) {
            struct stat buffer;
            if (stat(path.c_str(), &buffer) == 0) {
                SPDLOG_DEBUG("Found slangc at: {}", path);
                return path;
            }
        }
        
        SPDLOG_ERROR("slangc compiler not found. Please set VULKAN_SDK environment variable.");
        return "slangc"; // Assume it's in PATH
    }

    int ShaderCompiler::ExecuteCommand(const std::string& command) {
        SPDLOG_DEBUG("Executing command: {}", command);
        int result = std::system(command.c_str());
        return result;
    }

    std::vector<uint32_t> ShaderCompiler::CompileSlangToSPIRV(
        const std::string& input_path,
        const std::string& entry_point,
        const std::string& output_path
    ) {
        std::string slangc = GetSlangcPath();
        
        // Determine output file
        std::string spv_output = output_path;
        if (spv_output.empty()) {
            // Generate temporary output file
            spv_output = "/tmp/shader_" + std::to_string(std::hash<std::string>{}(input_path)) + ".spv";
        }
        
        // Build compilation command
        // slangc input.slang -target spirv -entry main -o output.spv
        std::string command = slangc + " \"" + input_path + 
                             "\" -target spirv" +
                             " -entry " + entry_point +
                             " -o \"" + spv_output + "\"";
        
        SPDLOG_INFO("Compiling shader: {} -> {}", input_path, spv_output);
        
        int result = ExecuteCommand(command);
        if (result != 0) {
            SPDLOG_ERROR("Shader compilation failed with exit code: {}", result);
            throw std::runtime_error("Shader compilation failed: " + input_path);
        }
        
        // Read compiled SPIR-V
        std::vector<uint32_t> bytecode = ReadSPIRVFile(spv_output);
        
        SPDLOG_INFO("Shader compiled successfully: {} bytes", bytecode.size() * sizeof(uint32_t));
        
        return bytecode;
    }

    std::vector<uint32_t> ShaderCompiler::ReadSPIRVFile(const std::string& filepath) {
        std::ifstream file(filepath, std::ios::binary | std::ios::ate);
        if (!file.is_open()) {
            SPDLOG_ERROR("Failed to open SPIR-V file: {}", filepath);
            throw std::runtime_error("Cannot open SPIR-V file: " + filepath);
        }
        
        std::streamsize size = file.tellg();
        file.seekg(0, std::ios::beg);
        
        if (size % sizeof(uint32_t) != 0) {
            SPDLOG_ERROR("Invalid SPIR-V file size: {} bytes", size);
            throw std::runtime_error("Invalid SPIR-V file size");
        }
        
        std::vector<uint32_t> bytecode(size / sizeof(uint32_t));
        if (!file.read(reinterpret_cast<char*>(bytecode.data()), size)) {
            SPDLOG_ERROR("Failed to read SPIR-V file: {}", filepath);
            throw std::runtime_error("Failed to read SPIR-V file");
        }
        
        file.close();
        return bytecode;
    }
}
