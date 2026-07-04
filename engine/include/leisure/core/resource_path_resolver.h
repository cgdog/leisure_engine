#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace leisure {

enum class ResourcePathResolutionSource {
    Empty,
    Absolute,
    SearchPath,
    WorkingDirectory,
    MissingSearchPath,
    MissingRelative,
};

struct ResourcePathResolution {
    std::string input_path;
    std::string resolved_path;
    std::string matched_search_path;
    ResourcePathResolutionSource source =
        ResourcePathResolutionSource::MissingRelative;
    bool input_absolute = false;
    bool exists = false;
    bool inside_search_path = false;
    bool escaped_search_path = false;
};

/**
 * @brief Resolves runtime asset paths against normalized search roots.
 *
 * ResourcePathResolver is intentionally independent from ResourceManager so
 * editor tooling, diagnostics, importers, and runtime loaders can share one
 * path policy without pulling in GPU resource loading.
 */
class ResourcePathResolver {
public:
    ResourcePathResolver() = default;
    explicit ResourcePathResolver(std::vector<std::string> search_paths);

    void AddSearchPath(const std::string& path);
    void SetSearchPaths(std::vector<std::string> paths);
    void ClearSearchPaths();

    const std::vector<std::string>& GetSearchPaths() const {
        return search_paths_;
    }

    /**
     * @brief Resolves an asset path using the configured search paths.
     *
     * Existing files are returned as normalized absolute paths. Missing
     * relative files return the first search-path candidate when one exists,
     * or the original normalized relative path otherwise.
     */
    std::string ResolvePath(const std::string& path) const;

    /**
     * @brief Resolves an asset path and returns structured diagnostics.
     *
     * ResolvePath(path) is equivalent to
     * ResolvePathWithDiagnostics(path).resolved_path. Diagnostics expose
     * whether the resolved path exists, which search root matched, and whether
     * the candidate stayed inside the configured asset roots.
     */
    ResourcePathResolution ResolvePathWithDiagnostics(
        const std::string& path) const;

    /**
     * @brief Returns true when path is inside any configured search root.
     */
    bool IsPathInsideSearchPaths(const std::string& path) const;

    static std::filesystem::path NormalizePath(
        const std::filesystem::path& path);
    static std::string NormalizePathString(
        const std::filesystem::path& path);
    static bool IsPathInsideRoot(const std::filesystem::path& path,
                                 const std::filesystem::path& root);

private:
    std::vector<std::string> search_paths_;
};

}  // namespace leisure
