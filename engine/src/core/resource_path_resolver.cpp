#include "leisure/core/resource_path_resolver.h"

#include <filesystem>
#include <system_error>
#include <utility>

namespace leisure {
namespace {

std::string FindContainingSearchPath(
    const std::vector<std::string>& search_paths,
    const std::filesystem::path& path) {
    for (const std::string& root : search_paths) {
        if (ResourcePathResolver::IsPathInsideRoot(path, root)) {
            return root;
        }
    }
    return {};
}

}  // namespace

ResourcePathResolver::ResourcePathResolver(
    std::vector<std::string> search_paths) {
    SetSearchPaths(std::move(search_paths));
}

void ResourcePathResolver::AddSearchPath(const std::string& path) {
    if (path.empty()) {
        return;
    }
    search_paths_.push_back(NormalizePathString(path));
}

void ResourcePathResolver::SetSearchPaths(std::vector<std::string> paths) {
    search_paths_.clear();
    for (const std::string& path : paths) {
        AddSearchPath(path);
    }
}

void ResourcePathResolver::ClearSearchPaths() {
    search_paths_.clear();
}

std::string ResourcePathResolver::ResolvePath(
    const std::string& path) const {
    return ResolvePathWithDiagnostics(path).resolved_path;
}

ResourcePathResolution ResourcePathResolver::ResolvePathWithDiagnostics(
    const std::string& path) const {
    ResourcePathResolution resolution;
    resolution.input_path = path;
    if (path.empty()) {
        resolution.source = ResourcePathResolutionSource::Empty;
        return resolution;
    }

    const std::filesystem::path input(path);
    resolution.input_absolute = input.is_absolute();
    if (input.is_absolute()) {
        resolution.resolved_path = NormalizePathString(input);
        resolution.exists = std::filesystem::exists(resolution.resolved_path);
        resolution.source = ResourcePathResolutionSource::Absolute;
        resolution.matched_search_path =
            FindContainingSearchPath(search_paths_, resolution.resolved_path);
        resolution.inside_search_path =
            !resolution.matched_search_path.empty();
        return resolution;
    }

    for (const std::string& root : search_paths_) {
        const std::filesystem::path candidate =
            std::filesystem::path(root) / input;
        if (std::filesystem::exists(candidate)) {
            resolution.resolved_path = NormalizePathString(candidate);
            resolution.exists = true;
            resolution.source = ResourcePathResolutionSource::SearchPath;
            resolution.matched_search_path = root;
            resolution.inside_search_path =
                IsPathInsideRoot(resolution.resolved_path, root);
            resolution.escaped_search_path =
                !resolution.inside_search_path;
            return resolution;
        }
    }

    if (std::filesystem::exists(input)) {
        resolution.resolved_path = NormalizePathString(input);
        resolution.exists = true;
        resolution.source = ResourcePathResolutionSource::WorkingDirectory;
        resolution.matched_search_path =
            FindContainingSearchPath(search_paths_, resolution.resolved_path);
        resolution.inside_search_path =
            !resolution.matched_search_path.empty();
        return resolution;
    }

    if (!search_paths_.empty()) {
        const std::string& root = search_paths_.front();
        resolution.resolved_path = (std::filesystem::path(root) / input)
            .lexically_normal()
            .string();
        resolution.source = ResourcePathResolutionSource::MissingSearchPath;
        resolution.matched_search_path = root;
        resolution.inside_search_path =
            IsPathInsideRoot(resolution.resolved_path, root);
        resolution.escaped_search_path =
            !resolution.inside_search_path;
        return resolution;
    }

    resolution.resolved_path = input.lexically_normal().string();
    resolution.source = ResourcePathResolutionSource::MissingRelative;
    return resolution;
}

bool ResourcePathResolver::IsPathInsideSearchPaths(
    const std::string& path) const {
    return !FindContainingSearchPath(search_paths_, path).empty();
}

std::filesystem::path ResourcePathResolver::NormalizePath(
    const std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::path normalized =
        std::filesystem::weakly_canonical(path, error);
    if (error) {
        normalized = path;
        if (!normalized.is_absolute()) {
            normalized = std::filesystem::absolute(normalized, error);
            if (error) {
                normalized = path;
            }
        }
        normalized = normalized.lexically_normal();
    }
    return normalized;
}

std::string ResourcePathResolver::NormalizePathString(
    const std::filesystem::path& path) {
    return NormalizePath(path).string();
}

bool ResourcePathResolver::IsPathInsideRoot(
    const std::filesystem::path& path,
    const std::filesystem::path& root) {
    if (path.empty() || root.empty()) {
        return false;
    }

    const std::filesystem::path normalized_path = NormalizePath(path);
    const std::filesystem::path normalized_root = NormalizePath(root);
    if (normalized_path == normalized_root) {
        return true;
    }

    const std::filesystem::path relative =
        normalized_path.lexically_relative(normalized_root);
    if (relative.empty() || relative.is_absolute()) {
        return false;
    }

    const auto first = relative.begin();
    return first != relative.end() && *first != "..";
}

}  // namespace leisure
