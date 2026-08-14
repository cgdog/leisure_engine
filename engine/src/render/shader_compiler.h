#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "leisure/rhi/rhi_shader.h"

namespace leisure {

struct ShaderCompileOptions {
    std::vector<RHIShaderDefine> defines;
    bool enable_debug_info = false;
    bool force_recompile = false;
};

struct ShaderArtifactCacheCleanupOptions {
    std::chrono::seconds max_age = std::chrono::seconds{60 * 60 * 24 * 30};
    uintmax_t max_total_bytes = 256ull * 1024ull * 1024ull;
};

struct ShaderArtifactCacheCleanupResult {
    size_t scanned_files = 0;
    size_t removed_files = 0;
    uintmax_t scanned_bytes = 0;
    uintmax_t removed_bytes = 0;
    bool cache_directory_missing = false;
};

enum class ShaderCompilerError : uint8_t {
    None,
    InvalidTarget,
    CompilerUnavailable,
    ArgumentEncodingFailed,
    ProcessLaunchFailed,
    CompilationFailed,
    ArtifactReadFailed,
};

template <typename T>
struct ShaderCompilerResult {
    T value{};
    ShaderCompilerError error = ShaderCompilerError::None;
    std::string message;

    [[nodiscard]] bool HasValue() const noexcept {
        return error == ShaderCompilerError::None;
    }

    explicit operator bool() const noexcept { return HasValue(); }
};

class ShaderCompiler {
public:
    static ShaderCompilerResult<std::vector<uint8_t>> CompileSlangToBinary(
        const std::string& input_path,
        RHIShaderTarget target,
        const std::string& entry_point,
        const std::string& output_path = "",
        const ShaderCompileOptions& options = {});

    static ShaderCompilerResult<std::string> CompileSlangToMSL(
        const std::string& input_path,
        const std::string& entry_point,
        const std::string& output_path = "",
        const ShaderCompileOptions& options = {});

    static ShaderCompilerResult<std::vector<uint8_t>> ReadBinaryFile(
        const std::string& filepath);

    static std::filesystem::path BuildArtifactCacheDirectory();

    static std::filesystem::path BuildArtifactCachePath(
        const std::string& cache_key,
        const std::string& extension);

    static std::filesystem::path BuildArtifactCachePath(
        const RHIShaderArtifact& artifact,
        const std::string& extension);

    static bool IsCachedArtifactCurrent(
        const std::filesystem::path& source_path,
        const std::filesystem::path& artifact_path);

    static std::vector<std::filesystem::path> CollectSourceDependencies(
        const std::filesystem::path& source_path);

    static ShaderArtifactCacheCleanupResult CleanupArtifactCache(
        const ShaderArtifactCacheCleanupOptions& options = {});

    static ShaderArtifactCacheCleanupResult CleanupArtifactCache(
        const std::filesystem::path& cache_directory,
        const ShaderArtifactCacheCleanupOptions& options = {});

    static ShaderCompilerResult<std::vector<std::string>>
    BuildSlangCompileArguments(
        const std::string& input_path,
        RHIShaderTarget target,
        const std::string& entry_point,
        const std::string& output_path,
        const ShaderCompileOptions& options = {});

private:
    static ShaderCompilerResult<std::filesystem::path> GetSlangcPath();
    static ShaderCompilerResult<int> ExecuteCompiler(
        const std::filesystem::path& executable,
        const std::vector<std::string>& arguments);
};

}  // namespace leisure
