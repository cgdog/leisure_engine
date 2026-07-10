#pragma once

#include <string>
#include <string_view>
#include <leisure/core/resource_manager.h>
#include <leisure/editor/asset_database.h>

namespace leisure::editor {

std::string BuildAssetResolutionDetail(
    const ResourceLocation& location);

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
