#include "shader_compiler.h"

#include "shader_compiler_config.h"

#include <leisure/core/logger.h>

#include <chrono>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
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
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(
        nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length > 0 && length < buffer.size()) {
        buffer.resize(length);
        return std::filesystem::path(buffer).parent_path();
    }
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) == 0) {
        std::error_code error;
        const auto executable =
            std::filesystem::weakly_canonical(buffer.c_str(), error);
        if (!error) {
            return executable.parent_path();
        }
        return std::filesystem::path(buffer.c_str()).parent_path();
    }
#elif defined(__linux__)
    std::string buffer(4096, '\0');
    const ssize_t length =
        readlink("/proc/self/exe", buffer.data(), buffer.size() - 1);
    if (length > 0) {
        buffer.resize(static_cast<size_t>(length));
        return std::filesystem::path(buffer).parent_path();
    }
#endif
    return {};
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

#ifdef _WIN32
std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int length = MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
        nullptr, 0);
    if (length <= 0) {
        throw std::runtime_error("Failed to convert process argument to UTF-16");
    }
    std::wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
        result.data(), length);
    return result;
}
#endif

}  // namespace

std::filesystem::path ShaderCompiler::GetSlangcPath() {
    const std::filesystem::path executable_directory =
        GetExecutableDirectory();
    if (!executable_directory.empty()) {
        const auto bundled_slangc =
            executable_directory / LEISURE_SLANGC_FILENAME;
        if (IsExecutableFile(bundled_slangc)) {
            LOG_DEBUG("Using bundled slangc: {}", bundled_slangc.string());
            return bundled_slangc;
        }
    }

    const std::filesystem::path configured_slangc =
        LEISURE_BUILD_SLANGC_PATH;
    if (IsExecutableFile(configured_slangc)) {
        LOG_DEBUG(
            "Using CMake-configured slangc: {}",
            configured_slangc.string());
        return configured_slangc;
    }

    throw std::runtime_error(
        "slangc is unavailable. The CMake-configured compiler was '" +
        configured_slangc.string() +
        "', and no bundled compiler was found beside the executable.");
}

int ShaderCompiler::ExecuteCompiler(
    const std::filesystem::path& executable,
    const std::vector<std::string>& arguments) {
    LOG_DEBUG("Executing compiler: {}", executable.string());

#ifdef _WIN32
    std::vector<std::wstring> wide_arguments;
    wide_arguments.reserve(arguments.size() + 1);
    wide_arguments.push_back(executable.wstring());
    for (const std::string& argument : arguments) {
        wide_arguments.push_back(Utf8ToWide(argument));
    }

    std::vector<const wchar_t*> argument_pointers;
    argument_pointers.reserve(wide_arguments.size() + 1);
    for (const std::wstring& argument : wide_arguments) {
        argument_pointers.push_back(argument.c_str());
    }
    argument_pointers.push_back(nullptr);

    const intptr_t result = _wspawnv(
        _P_WAIT, executable.c_str(), argument_pointers.data());
    return result == -1 ? errno : static_cast<int>(result);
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
        return spawn_result;
    }

    int status = 0;
    if (waitpid(process_id, &status, 0) < 0) {
        return errno;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return status;
#endif
}

std::vector<uint32_t> ShaderCompiler::CompileSlangToSPIRV(
    const std::string& input_path,
    const std::string& entry_point,
    const std::string& output_path) {
    const std::filesystem::path slangc = GetSlangcPath();
    const bool uses_temporary_output = output_path.empty();

    std::filesystem::path spv_output = output_path;
    if (uses_temporary_output) {
        const auto timestamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        const auto hash = std::hash<std::string>{}(
            input_path + entry_point + std::to_string(timestamp));
        spv_output = std::filesystem::temp_directory_path() /
            ("leisure_shader_" + std::to_string(hash) + ".spv");
    }

    const std::vector<std::string> arguments = {
        input_path,
        "-target",
        "spirv",
        "-entry",
        entry_point,
        "-o",
        spv_output.string(),
    };

    LOG_INFO(
        "Compiling shader: {} -> {}", input_path, spv_output.string());

    try {
        const int result = ExecuteCompiler(slangc, arguments);
        if (result != 0) {
            throw std::runtime_error(
                "Shader compilation failed with exit code " +
                std::to_string(result) + ": " + input_path);
        }

        std::vector<uint32_t> bytecode =
            ReadSPIRVFile(spv_output.string());
        LOG_INFO(
            "Shader compiled successfully: {} bytes",
            bytecode.size() * sizeof(uint32_t));

        if (uses_temporary_output) {
            std::error_code error;
            std::filesystem::remove(spv_output, error);
        }
        return bytecode;
    } catch (...) {
        if (uses_temporary_output) {
            std::error_code error;
            std::filesystem::remove(spv_output, error);
        }
        throw;
    }
}

std::string ShaderCompiler::CompileSlangToMSL(
    const std::string& input_path,
    const std::string& entry_point,
    const std::string& output_path) {
    const std::filesystem::path slangc = GetSlangcPath();
    const bool uses_temporary_output = output_path.empty();

    std::filesystem::path msl_output = output_path;
    if (uses_temporary_output) {
        const auto timestamp =
            std::chrono::steady_clock::now().time_since_epoch().count();
        const auto hash = std::hash<std::string>{}(
            input_path + entry_point + std::to_string(timestamp));
        msl_output = std::filesystem::temp_directory_path() /
            ("leisure_shader_" + std::to_string(hash) + ".metal");
    }

    const std::vector<std::string> arguments = {
        input_path,
        "-target",
        "metal",
        "-entry",
        entry_point,
        "-DLE_SHADER_TARGET_METAL=1",
        "-DLE_SHADER_TARGET_VULKAN=0",
        "-o",
        msl_output.string(),
    };

    LOG_INFO(
        "Compiling Metal shader: {} -> {}", input_path,
        msl_output.string());

    try {
        const int result = ExecuteCompiler(slangc, arguments);
        if (result != 0) {
            throw std::runtime_error(
                "Metal shader compilation failed with exit code " +
                std::to_string(result) + ": " + input_path);
        }

        std::ifstream file(msl_output);
        if (!file) {
            throw std::runtime_error(
                "Cannot open generated Metal shader: " +
                msl_output.string());
        }
        std::ostringstream stream;
        stream << file.rdbuf();
        std::string source = stream.str();

        if (uses_temporary_output) {
            std::error_code error;
            std::filesystem::remove(msl_output, error);
        }
        return source;
    } catch (...) {
        if (uses_temporary_output) {
            std::error_code error;
            std::filesystem::remove(msl_output, error);
        }
        throw;
    }
}

std::vector<uint32_t> ShaderCompiler::ReadSPIRVFile(
    const std::string& filepath) {
    std::ifstream file(filepath, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        LOG_ERROR("Failed to open SPIR-V file: {}", filepath);
        throw std::runtime_error("Cannot open SPIR-V file: " + filepath);
    }

    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    if (size < 0 || size % sizeof(uint32_t) != 0) {
        LOG_ERROR("Invalid SPIR-V file size: {} bytes", size);
        throw std::runtime_error("Invalid SPIR-V file size");
    }

    std::vector<uint32_t> bytecode(
        static_cast<size_t>(size) / sizeof(uint32_t));
    if (!file.read(reinterpret_cast<char*>(bytecode.data()), size)) {
        LOG_ERROR("Failed to read SPIR-V file: {}", filepath);
        throw std::runtime_error("Failed to read SPIR-V file");
    }

    return bytecode;
}

}  // namespace leisure
