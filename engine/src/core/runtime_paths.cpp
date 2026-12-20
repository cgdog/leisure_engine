#include "leisure/core/runtime_paths.h"
#include "core/utf8_path.h"

#include <array>
#include <cstdlib>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

namespace leisure {
namespace {

void SetError(std::string* destination, std::string message) {
    if (destination) {
        *destination = std::move(message);
    }
}

std::filesystem::path Normalize(const std::filesystem::path& path) {
    std::error_code error;
    auto normalized = std::filesystem::weakly_canonical(path, error);
    return error ? path.lexically_normal() : normalized;
}

std::optional<std::filesystem::path> DiscoverExecutable(std::string* error) {
#ifdef _WIN32
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(
        nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length > 0 && length < buffer.size()) {
        buffer.resize(length);
        return Normalize(buffer);
    }
    SetError(error, "GetModuleFileNameW failed to discover the executable");
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buffer(size, '\0');
    if (size > 0 && _NSGetExecutablePath(buffer.data(), &size) == 0) {
        return Normalize(buffer.c_str());
    }
    SetError(error, "_NSGetExecutablePath failed to discover the executable");
#elif defined(__EMSCRIPTEN__)
    // The package mounts resources at /resources in the virtual file system,
    // independently of the URL and the name of the generated wasm module.
    (void)error;
    return std::filesystem::path("/leisure.wasm");
#elif defined(__linux__)
    std::array<char, 4096> buffer{};
    const ssize_t length =
        readlink("/proc/self/exe", buffer.data(), buffer.size() - 1);
    if (length > 0) {
        return Normalize(std::filesystem::path(
            std::string(buffer.data(), static_cast<size_t>(length))));
    }
    SetError(error, "readlink(/proc/self/exe) failed to discover the executable");
#else
    SetError(error, "executable discovery is unsupported on this platform");
#endif
    return std::nullopt;
}

std::optional<std::filesystem::path> HomeDirectory() {
#ifdef _WIN32
    char* value = nullptr;
    size_t value_size = 0;
    if (_dupenv_s(&value, &value_size, "USERPROFILE") == 0 && value &&
        value_size > 1) {
        const std::filesystem::path home = Normalize(value);
        std::free(value);
        return home;
    }
    std::free(value);
#else
    if (const char* value = std::getenv("HOME")) {
        return Normalize(value);
    }
#endif
    return std::nullopt;
}

std::filesystem::path DefaultRuntimeRoot(
    const std::filesystem::path& executable_directory) {
#ifdef __APPLE__
    if (executable_directory.filename() == "MacOS" &&
        executable_directory.parent_path().filename() == "Contents") {
        return executable_directory.parent_path();
    }
#endif
    return executable_directory;
}

bool CreateDirectory(const std::filesystem::path& path, std::string* error) {
    std::error_code filesystem_error;
    std::filesystem::create_directories(path, filesystem_error);
    if (!filesystem_error) {
        return true;
    }
    SetError(error, "failed to create '" + PathToUtf8(path) + "': " +
                        filesystem_error.message());
    return false;
}

}  // namespace

std::optional<RuntimePaths> RuntimePaths::Discover(
    const std::string& application_name,
    const RuntimePathOverrides& overrides,
    std::string* error) {
    const auto executable = DiscoverExecutable(error);
    if (!executable) {
        return std::nullopt;
    }
    return FromExecutable(application_name, *executable, overrides, error);
}

std::optional<RuntimePaths> RuntimePaths::FromExecutable(
    const std::string& application_name,
    const std::filesystem::path& executable_path,
    const RuntimePathOverrides& overrides,
    std::string* error) {
    const std::filesystem::path application_component(application_name);
    if (application_name.empty() || application_component.is_absolute() ||
        application_component.has_parent_path() || application_name == "." ||
        application_name == "..") {
        SetError(error,
                 "application_name must be a non-empty single path component");
        return std::nullopt;
    }
    if (executable_path.empty() || !executable_path.is_absolute()) {
        SetError(error, "executable_path must be an absolute path");
        return std::nullopt;
    }

    const auto home = HomeDirectory();
    if ((!overrides.user_data_root || !overrides.cache_root ||
         !overrides.log_root) && !home) {
        SetError(error, "the current user's home directory is unavailable");
        return std::nullopt;
    }

    RuntimePaths result;
    result.executable_path_ = Normalize(executable_path);
    result.executable_directory_ = result.executable_path_.parent_path();
    result.runtime_root_ = Normalize(overrides.runtime_root.value_or(
        DefaultRuntimeRoot(result.executable_directory_)));
    const auto resources = result.runtime_root_ / "resources";
    result.engine_resource_root_ = Normalize(
        overrides.engine_resource_root.value_or(resources / "engine"));
    result.game_resource_root_ = Normalize(
        overrides.game_resource_root.value_or(resources / "game"));

    const std::filesystem::path home_path = home.value_or(
        std::filesystem::path{});
#ifdef _WIN32
    const auto default_user = home_path / "AppData" / "Roaming" / application_name;
    const auto default_cache = home_path / "AppData" / "Local" /
                               application_name / "Cache";
#elif defined(__APPLE__)
    const auto default_user =
        home_path / "Library" / "Application Support" / application_name;
    const auto default_cache =
        home_path / "Library" / "Caches" / application_name;
#else
    const char* xdg_data = std::getenv("XDG_DATA_HOME");
    const char* xdg_cache = std::getenv("XDG_CACHE_HOME");
    const auto default_user = xdg_data
        ? std::filesystem::path(xdg_data) / application_name
        : home_path / ".local" / "share" / application_name;
    const auto default_cache = xdg_cache
        ? std::filesystem::path(xdg_cache) / application_name
        : home_path / ".cache" / application_name;
#endif

    result.user_data_root_ =
        Normalize(overrides.user_data_root.value_or(default_user));
    result.cache_root_ = Normalize(overrides.cache_root.value_or(default_cache));
    result.log_root_ = Normalize(
        overrides.log_root.value_or(result.user_data_root_ / "logs"));
    return result;
}

bool RuntimePaths::EnsureWritableDirectories(std::string* error) const {
    return CreateDirectory(user_data_root_, error) &&
           CreateDirectory(cache_root_, error) &&
           CreateDirectory(log_root_, error);
}

}  // namespace leisure
