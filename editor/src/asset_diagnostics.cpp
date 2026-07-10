#include <leisure/editor/asset_diagnostics.h>

#include <sstream>

#include <leisure/editor/asset_preview.h>
#include <leisure/editor/editor_project.h>

namespace leisure::editor {

std::string BuildAssetResolutionDetail(
    const ResourceLocation& location) {
    return BuildAssetPathResolutionDetail(location);
}

std::string BuildAssetLoaderFailureDetail(
    ResourceManager& resources,
    std::string_view requested_path) {
    const ResourceLocation location = resources.Locate(requested_path);
    std::ostringstream stream;
    const std::string& loader_detail = resources.GetLastError();
    if (!loader_detail.empty()) {
        stream << loader_detail << "; ";
    }
    stream << BuildAssetResolutionDetail(location);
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
    const ResourceLocation location = resources.Locate(requested_path);
    std::ostringstream stream;
    stream << "environment map ("
           << BuildAssetResolutionDetail(location) << ")";
    return stream.str();
}

}  // namespace leisure::editor
