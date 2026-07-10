#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace leisure {

/** Outcome category produced while resolving a resource path. */
enum class ResourcePathResolutionSource {
    Empty,
    Absolute,
    SearchPath,
    WorkingDirectory,
    MissingSearchPath,
    MissingRelative,
};

/** Detailed result of resolving one application-supplied resource path. */
struct ResourcePathResolution {
    /** Original path supplied by the caller. */
    std::string input_path;
    /** Normalized path selected by the resolution policy. */
    std::string resolved_path;
    /** Search root that matched or supplied the selected candidate. */
    std::string matched_search_path;
    /** Branch of the resolution policy that produced the result. */
    ResourcePathResolutionSource source =
        ResourcePathResolutionSource::MissingRelative;
    /** True when input_path was absolute. */
    bool input_absolute = false;
    /** True when resolved_path currently exists. */
    bool exists = false;
    /** True when resolved_path is contained by a configured search root. */
    bool inside_search_path = false;
    /** True when normalization escaped an intended search root. */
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
    /** Creates a resolver without search roots. */
    ResourcePathResolver() = default;
    /** Creates a resolver using the supplied search roots in priority order. */
    explicit ResourcePathResolver(std::vector<std::string> search_paths);

    /** Appends a normalized search root if it is not already present. */
    void AddSearchPath(const std::string& path);
    /** Replaces all search roots while preserving their supplied priority. */
    void SetSearchPaths(std::vector<std::string> paths);
    /** Removes all configured search roots. */
    void ClearSearchPaths();

    /** Returns normalized search roots in resolution priority order. */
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

    /** Lexically normalizes a filesystem path. */
    static std::filesystem::path NormalizePath(
        const std::filesystem::path& path);
    /** Returns the generic string form of NormalizePath(path). */
    static std::string NormalizePathString(
        const std::filesystem::path& path);
    /** Returns whether path is equal to or contained by root. */
    static bool IsPathInsideRoot(const std::filesystem::path& path,
                                 const std::filesystem::path& root);

private:
    std::vector<std::string> search_paths_;
};

}  // namespace leisure
