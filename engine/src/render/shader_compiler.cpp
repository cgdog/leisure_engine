#include "shader_compiler.h"

#include "shader_compiler_config.h"

#include <leisure/core/logger.h>
#include <leisure/core/runtime_paths.h>

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#elif defined(__APPLE__)
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace leisure {
namespace {

std::filesystem::path GetExecutableDirectory() {
    const auto paths = RuntimePaths::Discover(
        "Leisure Shader Compiler", RuntimePathOverrides{});
    return paths ? paths->ExecutableDirectory() : std::filesystem::path{};
}

bool IsExecutableFile(const std::filesystem::path& path) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) {
        return false;
    }
#ifdef _WIN32
    return true;
#else
    return access(path.c_str(), X_OK) == 0;
#endif
}

uint64_t StableHashString(std::string_view value) {
    uint64_t hash = 14695981039346656037ull;
    for (char c : value) {
        hash ^= static_cast<uint8_t>(c);
        hash *= 1099511628211ull;
    }
    return hash;
}

std::string HexHash(uint64_t value) {
    std::ostringstream stream;
    stream << std::hex << std::setw(16) << std::setfill('0') << value;
    return stream.str();
}

std::vector<RHIShaderDefine> SortedDefines(
    const std::vector<RHIShaderDefine>& defines) {
    std::vector<RHIShaderDefine> sorted = defines;
    std::sort(
        sorted.begin(), sorted.end(),
        [](const RHIShaderDefine& lhs, const RHIShaderDefine& rhs) {
            if (lhs.name != rhs.name) {
                return lhs.name < rhs.name;
            }
            return lhs.value < rhs.value;
        });
    return sorted;
}

void AppendDefineArguments(std::vector<std::string>* arguments,
                           const std::vector<RHIShaderDefine>& defines) {
    if (!arguments) {
        return;
    }
    for (const RHIShaderDefine& define : SortedDefines(defines)) {
        if (define.name.empty()) {
            continue;
        }
        std::string argument = "-D" + define.name;
        if (!define.value.empty()) {
            argument += "=" + define.value;
        }
        arguments->push_back(std::move(argument));
    }
}

const char* SlangTargetName(RHIShaderTarget target) noexcept {
    switch (target) {
        case RHIShaderTarget::DXIL:
            return "dxil";
        case RHIShaderTarget::MetalMSL:
            return "metal";
        case RHIShaderTarget::SPIRV:
            return "spirv";
        case RHIShaderTarget::Unknown:
        default:
            return nullptr;
    }
}

std::filesystem::path NormalizePathForKey(const std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::path normalized =
        std::filesystem::weakly_canonical(path, error);
    if (!error) {
        return normalized;
    }

    normalized = std::filesystem::absolute(path, error);
    if (!error) {
        return normalized.lexically_normal();
    }
    return path.lexically_normal();
}

void SkipWhitespace(std::string_view line, size_t* index) {
    while (*index < line.size() &&
           (line[*index] == ' ' || line[*index] == '\t')) {
        ++(*index);
    }
}

bool ParseIncludeDirective(std::string_view line,
                           std::filesystem::path* include_path,
                           bool* is_quoted) {
    if (!include_path || !is_quoted) {
        return false;
    }

    size_t index = 0;
    SkipWhitespace(line, &index);
    if (index >= line.size() || line[index] != '#') {
        return false;
    }
    ++index;
    SkipWhitespace(line, &index);

    constexpr std::string_view kInclude = "include";
    if (line.substr(index, kInclude.size()) != kInclude) {
        return false;
    }
    index += kInclude.size();
    SkipWhitespace(line, &index);
    if (index >= line.size()) {
        return false;
    }

    const char open = line[index];
    char close = '\0';
    if (open == '"') {
        close = '"';
        *is_quoted = true;
    } else if (open == '<') {
        close = '>';
        *is_quoted = false;
    } else {
        return false;
    }
    ++index;

    const size_t end = line.find(close, index);
    if (end == std::string_view::npos || end == index) {
        return false;
    }

    *include_path = std::string(line.substr(index, end - index));
    return true;
}

struct ShaderDependencyScanResult {
    std::vector<std::filesystem::path> dependencies;
    bool complete = true;
};

void ScanShaderDependencies(
    const std::filesystem::path& source_path,
    std::unordered_set<std::string>* scanned_files,
    std::unordered_set<std::string>* emitted_dependencies,
    ShaderDependencyScanResult* result) {
    if (!scanned_files || !emitted_dependencies || !result) {
        return;
    }

    const std::filesystem::path normalized_source =
        NormalizePathForKey(source_path);
    const std::string source_key = normalized_source.string();
    if (!scanned_files->insert(source_key).second) {
        return;
    }

    std::ifstream file(normalized_source);
    if (!file) {
        result->complete = false;
        return;
    }

    std::string line;
    while (std::getline(file, line)) {
        std::filesystem::path include_path;
        bool is_quoted = false;
        if (!ParseIncludeDirective(line, &include_path, &is_quoted)) {
            continue;
        }

        const std::filesystem::path resolved_include =
            NormalizePathForKey(normalized_source.parent_path() /
                                include_path);
        std::error_code error;
        if (!std::filesystem::is_regular_file(resolved_include, error)) {
            if (is_quoted) {
                result->complete = false;
            }
            continue;
        }

        const std::string dependency_key = resolved_include.string();
        if (emitted_dependencies->insert(dependency_key).second) {
            result->dependencies.push_back(resolved_include);
        }
        ScanShaderDependencies(
            resolved_include, scanned_files, emitted_dependencies, result);
    }
}

struct ArtifactCacheFile {
    std::filesystem::path path;
    std::filesystem::file_time_type last_write_time;
    uintmax_t size = 0;
};

bool RemoveArtifactCacheFile(const ArtifactCacheFile& file,
                             ShaderArtifactCacheCleanupResult* result) {
    if (!result) {
        return false;
    }

    std::error_code error;
    if (!std::filesystem::remove(file.path, error)) {
        return false;
    }
    ++result->removed_files;
    result->removed_bytes += file.size;
    return true;
}

bool IsInArtifactCacheDirectory(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::path cache_directory =
        std::filesystem::weakly_canonical(
            ShaderCompiler::BuildArtifactCacheDirectory(), error);
    if (error) {
        return false;
    }
    const std::filesystem::path parent =
        std::filesystem::weakly_canonical(path.parent_path(), error);
    if (error) {
        return false;
    }
    return parent == cache_directory;
}

void CleanupArtifactCacheOnceIfNeeded(
    const std::filesystem::path& artifact_path) {
    if (!IsInArtifactCacheDirectory(artifact_path)) {
        return;
    }

    static std::once_flag cleanup_once;
    std::call_once(cleanup_once, [] {
        const ShaderArtifactCacheCleanupResult result =
            ShaderCompiler::CleanupArtifactCache();
        if (result.removed_files > 0) {
            LOG_DEBUG(
                "Cleaned {} shader artifact cache files ({} bytes)",
                result.removed_files,
                result.removed_bytes);
        }
    });
}

#ifdef _WIN32
bool Utf8ToWide(const std::string& text, std::wstring* result) {
    if (!result) {
        return false;
    }
    if (text.empty()) {
        result->clear();
        return true;
    }
    const int length = MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
        nullptr, 0);
    if (length <= 0) {
        return false;
    }
    result->assign(static_cast<size_t>(length), L'\0');
    const int converted = MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
        result->data(), length);
    return converted == length;
}
#endif

template <typename T>
ShaderCompilerResult<T> ShaderSuccess(T value) {
    ShaderCompilerResult<T> result;
    result.value = std::move(value);
    return result;
}

template <typename T>
ShaderCompilerResult<T> ShaderFailure(ShaderCompilerError error,
                                      std::string message) {
    ShaderCompilerResult<T> result;
    result.error = error;
    result.message = std::move(message);
    return result;
}

ShaderCompilerResult<std::string> ReadTextFile(
    const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file) {
        return ShaderFailure<std::string>(
            ShaderCompilerError::ArtifactReadFailed,
            "Cannot open shader artifact: " + path.string());
    }
    std::ostringstream stream;
    stream << file.rdbuf();
    if (file.bad()) {
        return ShaderFailure<std::string>(
            ShaderCompilerError::ArtifactReadFailed,
            "Failed to read shader artifact: " + path.string());
    }
    return ShaderSuccess(stream.str());
}

}  // namespace

std::filesystem::path ShaderCompiler::BuildArtifactCacheDirectory() {
    return std::filesystem::temp_directory_path() /
        "leisure_engine_shader_artifacts";
}

std::filesystem::path ShaderCompiler::BuildArtifactCachePath(
    const std::string& cache_key,
    const std::string& extension) {
    std::string normalized_extension = extension;
    if (!normalized_extension.empty() && normalized_extension.front() != '.') {
        normalized_extension.insert(normalized_extension.begin(), '.');
    }

    const std::string hash = HexHash(StableHashString(cache_key));
    return BuildArtifactCacheDirectory() /
        (hash + normalized_extension);
}

std::filesystem::path ShaderCompiler::BuildArtifactCachePath(
    const RHIShaderArtifact& artifact,
    const std::string& extension) {
    return BuildArtifactCachePath(
        BuildRHIShaderArtifactCacheKey(artifact), extension);
}

bool ShaderCompiler::IsCachedArtifactCurrent(
    const std::filesystem::path& source_path,
    const std::filesystem::path& artifact_path) {
    std::error_code error;
    if (artifact_path.empty() ||
        !std::filesystem::is_regular_file(artifact_path, error)) {
        return false;
    }
    if (source_path.empty() ||
        !std::filesystem::is_regular_file(source_path, error)) {
        return false;
    }

    const auto source_time =
        std::filesystem::last_write_time(source_path, error);
    if (error) {
        return false;
    }
    const auto artifact_time =
        std::filesystem::last_write_time(artifact_path, error);
    if (error) {
        return false;
    }
    if (artifact_time < source_time) {
        return false;
    }

    std::unordered_set<std::string> scanned_files;
    std::unordered_set<std::string> emitted_dependencies;
    ShaderDependencyScanResult scan_result;
    ScanShaderDependencies(
        source_path, &scanned_files, &emitted_dependencies, &scan_result);
    if (!scan_result.complete) {
        return false;
    }

    for (const std::filesystem::path& dependency :
         scan_result.dependencies) {
        const auto dependency_time =
            std::filesystem::last_write_time(dependency, error);
        if (error || artifact_time < dependency_time) {
            return false;
        }
    }

    return true;
}

std::vector<std::filesystem::path> ShaderCompiler::CollectSourceDependencies(
    const std::filesystem::path& source_path) {
    std::unordered_set<std::string> scanned_files;
    std::unordered_set<std::string> emitted_dependencies;
    ShaderDependencyScanResult scan_result;
    ScanShaderDependencies(
        source_path, &scanned_files, &emitted_dependencies, &scan_result);
    return scan_result.dependencies;
}

ShaderArtifactCacheCleanupResult ShaderCompiler::CleanupArtifactCache(
    const ShaderArtifactCacheCleanupOptions& options) {
    return CleanupArtifactCache(BuildArtifactCacheDirectory(), options);
}

ShaderArtifactCacheCleanupResult ShaderCompiler::CleanupArtifactCache(
    const std::filesystem::path& cache_directory,
    const ShaderArtifactCacheCleanupOptions& options) {
    ShaderArtifactCacheCleanupResult result;

    std::error_code error;
    if (!std::filesystem::exists(cache_directory, error)) {
        result.cache_directory_missing = true;
        return result;
    }
    if (!std::filesystem::is_directory(cache_directory, error)) {
        return result;
    }

    std::vector<ArtifactCacheFile> remaining_files;
    const auto now = std::filesystem::file_time_type::clock::now();
    const auto age_cutoff = now - options.max_age;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(cache_directory, error)) {
        if (error) {
            break;
        }
        const bool is_regular_file = entry.is_regular_file(error);
        if (error) {
            error.clear();
            continue;
        }
        if (!is_regular_file) {
            continue;
        }

        ArtifactCacheFile file;
        file.path = entry.path();
        file.last_write_time = entry.last_write_time(error);
        if (error) {
            error.clear();
            continue;
        }
        file.size = entry.file_size(error);
        if (error) {
            error.clear();
            continue;
        }

        ++result.scanned_files;
        result.scanned_bytes += file.size;
        if (file.last_write_time < age_cutoff) {
            RemoveArtifactCacheFile(file, &result);
            continue;
        }
        remaining_files.push_back(file);
    }

    uintmax_t remaining_bytes =
        result.scanned_bytes > result.removed_bytes
            ? result.scanned_bytes - result.removed_bytes
            : 0;
    if (remaining_bytes <= options.max_total_bytes) {
        return result;
    }

    std::sort(
        remaining_files.begin(), remaining_files.end(),
        [](const ArtifactCacheFile& lhs, const ArtifactCacheFile& rhs) {
            if (lhs.last_write_time != rhs.last_write_time) {
                return lhs.last_write_time < rhs.last_write_time;
            }
            return lhs.path.string() < rhs.path.string();
        });

    for (const ArtifactCacheFile& file : remaining_files) {
        if (remaining_bytes <= options.max_total_bytes) {
            break;
        }
        if (RemoveArtifactCacheFile(file, &result)) {
            remaining_bytes =
                remaining_bytes > file.size ? remaining_bytes - file.size : 0;
        }
    }

    return result;
}

ShaderCompilerResult<std::vector<std::string>>
ShaderCompiler::BuildSlangCompileArguments(
    const std::string& input_path,
    RHIShaderTarget target,
    const std::string& entry_point,
    const std::string& output_path,
    const ShaderCompileOptions& options) {
    const char* target_name = SlangTargetName(target);
    if (!target_name) {
        return ShaderFailure<std::vector<std::string>>(
            ShaderCompilerError::InvalidTarget,
            "A concrete Slang shader target is required");
    }
    std::vector<std::string> arguments = {
        input_path,
        "-target",
        target_name,
         "-entry",
         entry_point,
         "-matrix-layout-column-major",
    };
    if (options.enable_debug_info) {
        arguments.push_back("-g");
    }
    if (target == RHIShaderTarget::MetalMSL) {
        arguments.push_back("-DLE_SHADER_TARGET_METAL=1");
        arguments.push_back("-DLE_SHADER_TARGET_VULKAN=0");
        arguments.push_back("-Wno-40100");
    } else if (target == RHIShaderTarget::DXIL) {
        arguments.push_back("-profile");
        arguments.push_back("sm_6_0");
        arguments.push_back("-DLE_SHADER_TARGET_D3D12=1");
        arguments.push_back("-DLE_SHADER_TARGET_VULKAN=0");
        arguments.push_back("-DLE_SHADER_TARGET_METAL=0");
    } else if (target == RHIShaderTarget::SPIRV) {
        arguments.push_back("-DLE_SHADER_TARGET_VULKAN=1");
        arguments.push_back("-DLE_SHADER_TARGET_METAL=0");
        arguments.push_back("-DLE_SHADER_TARGET_D3D12=0");
    }
    AppendDefineArguments(&arguments, options.defines);
    arguments.push_back("-o");
    arguments.push_back(output_path);
    return ShaderSuccess(std::move(arguments));
}

ShaderCompilerResult<std::filesystem::path> ShaderCompiler::GetSlangcPath() {
    const std::filesystem::path executable_directory =
        GetExecutableDirectory();
    if (!executable_directory.empty()) {
        const auto bundled_slangc =
            executable_directory / LEISURE_SLANGC_FILENAME;
        if (IsExecutableFile(bundled_slangc)) {
            LOG_DEBUG("Using bundled slangc: {}", bundled_slangc.string());
            return ShaderSuccess(bundled_slangc);
        }
    }

    const std::filesystem::path configured_slangc =
        LEISURE_BUILD_SLANGC_PATH;
    if (IsExecutableFile(configured_slangc)) {
        LOG_DEBUG(
            "Using CMake-configured slangc: {}",
            configured_slangc.string());
        return ShaderSuccess(configured_slangc);
    }

    return ShaderFailure<std::filesystem::path>(
        ShaderCompilerError::CompilerUnavailable,
        "slangc is unavailable. The CMake-configured compiler was '" +
        configured_slangc.string() +
        "', and no bundled compiler was found beside the executable.");
}

ShaderCompilerResult<int> ShaderCompiler::ExecuteCompiler(
    const std::filesystem::path& executable,
    const std::vector<std::string>& arguments) {
    LOG_DEBUG("Executing compiler: {}", executable.string());

#ifdef _WIN32
    std::vector<std::wstring> wide_arguments;
    wide_arguments.reserve(arguments.size() + 1);
    wide_arguments.push_back(executable.wstring());
    for (const std::string& argument : arguments) {
        std::wstring wide_argument;
        if (!Utf8ToWide(argument, &wide_argument)) {
            return ShaderFailure<int>(
                ShaderCompilerError::ArgumentEncodingFailed,
                "Failed to convert compiler argument to UTF-16");
        }
        wide_arguments.push_back(std::move(wide_argument));
    }

    std::vector<const wchar_t*> argument_pointers;
    argument_pointers.reserve(wide_arguments.size() + 1);
    for (const std::wstring& argument : wide_arguments) {
        argument_pointers.push_back(argument.c_str());
    }
    argument_pointers.push_back(nullptr);

    const intptr_t result = _wspawnv(
        _P_WAIT, executable.c_str(), argument_pointers.data());
    if (result == -1) {
        return ShaderFailure<int>(
            ShaderCompilerError::ProcessLaunchFailed,
            "Failed to launch shader compiler (error " +
                std::to_string(errno) + ")");
    }
    return ShaderSuccess(static_cast<int>(result));
#else
    std::vector<std::string> process_arguments;
    process_arguments.reserve(arguments.size() + 1);
    process_arguments.push_back(executable.string());
    process_arguments.insert(
        process_arguments.end(), arguments.begin(), arguments.end());

    std::vector<char*> argument_pointers;
    argument_pointers.reserve(process_arguments.size() + 1);
    for (std::string& argument : process_arguments) {
        argument_pointers.push_back(argument.data());
    }
    argument_pointers.push_back(nullptr);

    const std::string library_directory =
        executable.parent_path().string();
#ifdef __APPLE__
    constexpr const char* kLibraryPathVariable = "DYLD_LIBRARY_PATH";
#else
    constexpr const char* kLibraryPathVariable = "LD_LIBRARY_PATH";
#endif
    const std::string library_path_prefix =
        std::string(kLibraryPathVariable) + "=";
    std::vector<std::string> environment;
    bool library_path_replaced = false;
    for (char** current = environ; current && *current; ++current) {
        std::string value(*current);
        if (value.starts_with(library_path_prefix)) {
            const std::string existing =
                value.substr(library_path_prefix.size());
            value = library_path_prefix + library_directory;
            if (!existing.empty()) {
                value += ":" + existing;
            }
            library_path_replaced = true;
        }
        environment.push_back(std::move(value));
    }
    if (!library_path_replaced) {
        environment.push_back(
            library_path_prefix + library_directory);
    }

    std::vector<char*> environment_pointers;
    environment_pointers.reserve(environment.size() + 1);
    for (std::string& value : environment) {
        environment_pointers.push_back(value.data());
    }
    environment_pointers.push_back(nullptr);

    pid_t process_id = 0;
    const int spawn_result = posix_spawn(
        &process_id, executable.c_str(), nullptr, nullptr,
        argument_pointers.data(), environment_pointers.data());
    if (spawn_result != 0) {
        return ShaderFailure<int>(
            ShaderCompilerError::ProcessLaunchFailed,
            "Failed to launch shader compiler (error " +
                std::to_string(spawn_result) + ")");
    }

    int status = 0;
    if (waitpid(process_id, &status, 0) < 0) {
        return ShaderFailure<int>(
            ShaderCompilerError::ProcessLaunchFailed,
            "Failed to wait for shader compiler (error " +
                std::to_string(errno) + ")");
    }
    if (WIFEXITED(status)) {
        return ShaderSuccess(WEXITSTATUS(status));
    }
    if (WIFSIGNALED(status)) {
        return ShaderSuccess(128 + WTERMSIG(status));
    }
    return ShaderSuccess(status);
#endif
}

ShaderCompilerResult<std::vector<uint8_t>>
ShaderCompiler::CompileSlangToBinary(
    const std::string& input_path,
    RHIShaderTarget target,
    const std::string& entry_point,
    const std::string& output_path,
    const ShaderCompileOptions& options) {
    const bool uses_temporary_output = output_path.empty();

    if (target != RHIShaderTarget::SPIRV &&
        target != RHIShaderTarget::DXIL) {
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::InvalidTarget,
            "CompileSlangToBinary requires SPIR-V or DXIL target");
    }
    const auto slangc_result = GetSlangcPath();
    if (!slangc_result) {
        return ShaderFailure<std::vector<uint8_t>>(
            slangc_result.error, slangc_result.message);
    }
    const std::filesystem::path& slangc = slangc_result.value;
    std::filesystem::path binary_output = output_path;
    if (uses_temporary_output) {
        const auto timestamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        const auto hash = std::hash<std::string>{}(
            input_path + entry_point + std::to_string(timestamp));
        const char* extension =
            target == RHIShaderTarget::DXIL ? ".dxil" : ".spv";
        binary_output = std::filesystem::temp_directory_path() /
            ("leisure_shader_" + std::to_string(hash) + extension);
    } else {
        CleanupArtifactCacheOnceIfNeeded(binary_output);
        if (!options.force_recompile &&
            IsCachedArtifactCurrent(input_path, binary_output)) {
            LOG_DEBUG("Using cached shader artifact: {}",
                      binary_output.string());
            return ReadBinaryFile(binary_output.string());
        }
        if (binary_output.has_parent_path()) {
            std::error_code error;
            std::filesystem::create_directories(
                binary_output.parent_path(), error);
        }
    }

    const auto arguments =
        BuildSlangCompileArguments(
            input_path,
            target,
            entry_point,
            binary_output.string(),
            options);

    if (!arguments) {
        return ShaderFailure<std::vector<uint8_t>>(
            arguments.error, arguments.message);
    }

    LOG_INFO(
        "Compiling shader: {} -> {}", input_path, binary_output.string());

    const auto execution = ExecuteCompiler(slangc, arguments.value);
    if (!execution || execution.value != 0) {
        if (uses_temporary_output) {
            std::error_code error;
            std::filesystem::remove(binary_output, error);
        }
        if (!execution) {
            return ShaderFailure<std::vector<uint8_t>>(
                execution.error, execution.message);
        }
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::CompilationFailed,
            "Shader compilation failed with exit code " +
                std::to_string(execution.value) + ": " + input_path);
    }

    auto bytecode = ReadBinaryFile(binary_output.string());
    if (uses_temporary_output) {
        std::error_code error;
        std::filesystem::remove(binary_output, error);
    }
    if (!bytecode) {
        return bytecode;
    }
    LOG_INFO("Shader compiled successfully: {} bytes", bytecode.value.size());
    return bytecode;
}

ShaderCompilerResult<std::string> ShaderCompiler::CompileSlangToMSL(
    const std::string& input_path,
    const std::string& entry_point,
    const std::string& output_path,
    const ShaderCompileOptions& options) {
    const bool uses_temporary_output = output_path.empty();

    const auto slangc_result = GetSlangcPath();
    if (!slangc_result) {
        return ShaderFailure<std::string>(
            slangc_result.error, slangc_result.message);
    }
    const std::filesystem::path& slangc = slangc_result.value;

    std::filesystem::path msl_output = output_path;
    if (uses_temporary_output) {
        const auto timestamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        const auto hash = std::hash<std::string>{}(
            input_path + entry_point + std::to_string(timestamp));
        msl_output = std::filesystem::temp_directory_path() /
            ("leisure_shader_" + std::to_string(hash) + ".metal");
    } else {
        CleanupArtifactCacheOnceIfNeeded(msl_output);
        if (!options.force_recompile &&
            IsCachedArtifactCurrent(input_path, msl_output)) {
            LOG_DEBUG("Using cached Metal shader artifact: {}",
                      msl_output.string());
            return ReadTextFile(msl_output);
        }
        if (msl_output.has_parent_path()) {
            std::error_code error;
            std::filesystem::create_directories(
                msl_output.parent_path(), error);
        }
    }

    const auto arguments =
        BuildSlangCompileArguments(
            input_path,
            RHIShaderTarget::MetalMSL,
            entry_point,
            msl_output.string(),
            options);

    if (!arguments) {
        return ShaderFailure<std::string>(arguments.error, arguments.message);
    }

    LOG_INFO(
        "Compiling Metal shader: {} -> {}", input_path,
        msl_output.string());

    const auto execution = ExecuteCompiler(slangc, arguments.value);
    if (!execution || execution.value != 0) {
        if (uses_temporary_output) {
            std::error_code error;
            std::filesystem::remove(msl_output, error);
        }
        if (!execution) {
            return ShaderFailure<std::string>(
                execution.error, execution.message);
        }
        return ShaderFailure<std::string>(
            ShaderCompilerError::CompilationFailed,
            "Metal shader compilation failed with exit code " +
                std::to_string(execution.value) + ": " + input_path);
    }

    auto source = ReadTextFile(msl_output);
    if (uses_temporary_output) {
        std::error_code error;
        std::filesystem::remove(msl_output, error);
    }
    return source;
}

ShaderCompilerResult<std::vector<uint8_t>> ShaderCompiler::ReadBinaryFile(
    const std::string& filepath) {
    std::ifstream file(filepath, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        LOG_ERROR("Failed to open shader artifact: {}", filepath);
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::ArtifactReadFailed,
            "Cannot open shader artifact: " + filepath);
    }

    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    if (size <= 0) {
        LOG_ERROR("Invalid shader artifact size: {} bytes", size);
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::ArtifactReadFailed,
            "Invalid shader artifact size: " + filepath);
    }

    std::vector<uint8_t> bytecode(static_cast<size_t>(size));
    if (!file.read(reinterpret_cast<char*>(bytecode.data()), size)) {
        LOG_ERROR("Failed to read shader artifact: {}", filepath);
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::ArtifactReadFailed,
            "Failed to read shader artifact: " + filepath);
    }

    return ShaderSuccess(std::move(bytecode));
}

}  // namespace leisure
