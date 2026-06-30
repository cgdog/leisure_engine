#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace leisure {

class ShaderCompiler {
public:
    static std::vector<uint32_t> CompileSlangToSPIRV(
        const std::string& input_path,
        const std::string& entry_point,
        const std::string& output_path = "");

    static std::string CompileSlangToMSL(
        const std::string& input_path,
        const std::string& entry_point,
        const std::string& output_path = "");

    static std::vector<uint32_t> ReadSPIRVFile(
        const std::string& filepath);

private:
    static std::filesystem::path GetSlangcPath();
    static int ExecuteCompiler(
        const std::filesystem::path& executable,
        const std::vector<std::string>& arguments);
};

}  // namespace leisure
