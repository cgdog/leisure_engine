#pragma once

#include <filesystem>
#include <string>

namespace leisure::examples {

inline std::filesystem::path ExecutableDir(const char* argv0) {
    std::filesystem::path executable_path =
        (argv0 && argv0[0] != '\0') ? std::filesystem::path(argv0) : std::filesystem::current_path();

    if (!executable_path.is_absolute()) {
        executable_path = std::filesystem::current_path() / executable_path;
    }

    std::error_code error;
    std::filesystem::path canonical_path = std::filesystem::weakly_canonical(executable_path, error);
    if (!error) {
        executable_path = canonical_path;
    }

    if (executable_path.has_parent_path()) {
        return executable_path.parent_path();
    }
    return std::filesystem::current_path();
}

inline std::string ShaderPath(const char* argv0, const std::string& shader_name) {
    return (ExecutableDir(argv0) / "shaders" / shader_name).string();
}

inline std::string AssetPath(const char* argv0, const std::string& group, const std::string& asset_name) {
    return (ExecutableDir(argv0) / "assets" / group / asset_name).string();
}

} // namespace leisure::examples
