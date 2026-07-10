#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace leisure {

/** Explicit physical-root overrides used when constructing RuntimePaths. */
struct RuntimePathOverrides {
    /** Overrides the directory containing the packaged resources directory. */
    std::optional<std::filesystem::path> runtime_root;
    /** Overrides the read-only engine resource root. */
    std::optional<std::filesystem::path> engine_resource_root;
    /** Overrides the read-only game resource root. */
    std::optional<std::filesystem::path> game_resource_root;
    /** Overrides the writable per-application user-data root. */
    std::optional<std::filesystem::path> user_data_root;
    /** Overrides the writable per-application disposable-cache root. */
    std::optional<std::filesystem::path> cache_root;
    /** Overrides the writable per-application log root. */
    std::optional<std::filesystem::path> log_root;
};

/**
 * Describes the process executable, packaged resources, and writable
 * per-application directories without consulting the working directory.
 */
class RuntimePaths {
public:
    /**
     * Discovers the current executable through the host operating system and
     * constructs the standard runtime layout.
     *
     * @param application_name Stable, non-empty single directory component.
     * @param overrides Explicit physical-root overrides for tools and tests.
     * @param error Receives a diagnostic when discovery fails.
     */
    static std::optional<RuntimePaths> Discover(
        const std::string& application_name,
        const RuntimePathOverrides& overrides,
        std::string* error = nullptr);

    /**
     * Constructs paths from a known executable path. This is intended for
     * launchers, embedded hosts, and deterministic tests.
     *
     * @param application_name Stable, non-empty single directory component.
     * @param executable_path Absolute path to the host executable.
     * @param overrides Explicit physical-root overrides.
     * @param error Receives a diagnostic when validation fails.
     */
    static std::optional<RuntimePaths> FromExecutable(
        const std::string& application_name,
        const std::filesystem::path& executable_path,
        const RuntimePathOverrides& overrides,
        std::string* error = nullptr);

    /** Returns the normalized absolute executable file path. */
    const std::filesystem::path& ExecutablePath() const {
        return executable_path_;
    }

    /** Returns the directory containing the executable file. */
    const std::filesystem::path& ExecutableDirectory() const {
        return executable_directory_;
    }

    /** Returns the root containing the packaged `resources` directory. */
    const std::filesystem::path& RuntimeRoot() const { return runtime_root_; }

    /** Returns the read-only root mounted as `engine://`. */
    const std::filesystem::path& EngineResourceRoot() const {
        return engine_resource_root_;
    }

    /** Returns the read-only root mounted as `game://`. */
    const std::filesystem::path& GameResourceRoot() const {
        return game_resource_root_;
    }

    /** Returns the writable root mounted as `user://`. */
    const std::filesystem::path& UserDataRoot() const {
        return user_data_root_;
    }

    /** Returns the writable root mounted as `cache://`. */
    const std::filesystem::path& CacheRoot() const { return cache_root_; }

    /** Returns the writable application log directory. */
    const std::filesystem::path& LogRoot() const { return log_root_; }

    /**
     * Creates the user-data, cache, and log roots.
     *
     * @param error Receives the failing path and operating-system diagnostic.
     * @return true when all writable roots exist after the call.
     */
    bool EnsureWritableDirectories(std::string* error = nullptr) const;

private:
    std::filesystem::path executable_path_;
    std::filesystem::path executable_directory_;
    std::filesystem::path runtime_root_;
    std::filesystem::path engine_resource_root_;
    std::filesystem::path game_resource_root_;
    std::filesystem::path user_data_root_;
    std::filesystem::path cache_root_;
    std::filesystem::path log_root_;
};

}  // namespace leisure
