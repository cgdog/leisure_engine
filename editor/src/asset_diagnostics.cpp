#include <leisure/editor/asset_diagnostics.h>

#include <sstream>

#include <leisure/editor/asset_preview.h>
#include <leisure/editor/editor_project.h>

namespace leisure::editor {

std::string JoinAssetSearchPaths(
    const std::vector<std::string>& search_paths) {
    if (search_paths.empty()) {
        return "<none>";
    }

    std::ostringstream stream;
    for (size_t index = 0; index < search_paths.size(); ++index) {
        if (index > 0) {
            stream << ", ";
        }
        stream << search_paths[index];
    }
    return stream.str();
}

std::string BuildAssetResolutionDetail(
    const ResourcePathResolution& resolution,
    std::string_view search_paths) {
    std::ostringstream stream;
    stream << BuildAssetPathResolutionDetail(resolution)
           << ", search paths: " << search_paths;
    return stream.str();
}

std::string BuildAssetResolutionDetail(
    const ResourceManager& resources,
    const ResourcePathResolution& resolution) {
    return BuildAssetResolutionDetail(
        resolution, JoinAssetSearchPaths(resources.GetSearchPaths()));
}

std::string BuildAssetLoaderFailureDetail(
    ResourceManager& resources,
    std::string_view requested_path) {
    const ResourcePathResolution resolution =
        resources.ResolvePathWithDiagnostics(std::string(requested_path));
    std::ostringstream stream;
    const std::string& loader_detail = resources.GetLastError();
    if (!loader_detail.empty()) {
        stream << loader_detail << "; ";
    }
    stream << BuildAssetResolutionDetail(resources, resolution);
    return stream.str();
}

std::string BuildShaderReflectionFailureDetail(
    const EditorAssetRecord& asset,
    std::string_view entry_point) {
    std::ostringstream stream;
    stream << "Unable to reflect entry point '" << entry_point << "'. "
           << BuildEditorFileOperationDiagnostic(
                  EditorFileOperation::Load,
                  asset.absolute_path,
                  "Shader reflection failed");
    return stream.str();
}

std::string BuildEnvironmentAssetDiagnostic(
    const ResourceManager& resources,
    std::string_view requested_path) {
    const ResourcePathResolution resolution =
        resources.ResolvePathWithDiagnostics(std::string(requested_path));
    std::ostringstream stream;
    stream << "environment map ("
           << BuildAssetResolutionDetail(resources, resolution) << ")";
    return stream.str();
}

}  // namespace leisure::editor
