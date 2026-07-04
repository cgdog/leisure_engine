#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <leisure/core/resource_manager.h>
#include <leisure/core/resource_path_resolver.h>
#include <leisure/editor/asset_database.h>

namespace leisure::editor {

std::string JoinAssetSearchPaths(
    const std::vector<std::string>& search_paths);

std::string BuildAssetResolutionDetail(
    const ResourcePathResolution& resolution,
    std::string_view search_paths);

std::string BuildAssetResolutionDetail(
    const ResourceManager& resources,
    const ResourcePathResolution& resolution);

std::string BuildAssetLoaderFailureDetail(
    ResourceManager& resources,
    std::string_view requested_path);

std::string BuildShaderReflectionFailureDetail(
    const EditorAssetRecord& asset,
    std::string_view entry_point);

std::string BuildEnvironmentAssetDiagnostic(
    const ResourceManager& resources,
    std::string_view requested_path);

}  // namespace leisure::editor
