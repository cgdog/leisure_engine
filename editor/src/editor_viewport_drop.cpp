#include <leisure/editor/editor_viewport_drop.h>

namespace leisure::editor {

EditorViewportAssetDropDecision DecideEditorViewportAssetDrop(
    EditorAssetType type) {
    switch (type) {
    case EditorAssetType::GLTF:
        return {
            .action = EditorViewportAssetDropAction::CreateGltfEntity,
            .supported = true,
        };
    case EditorAssetType::Texture:
        return {
            .action =
                EditorViewportAssetDropAction::ApplyTextureToSelection,
            .supported = true,
        };
    case EditorAssetType::Material:
        return {
            .action =
                EditorViewportAssetDropAction::ApplyMaterialToSelection,
            .supported = true,
        };
    case EditorAssetType::Environment:
        return {
            .action = EditorViewportAssetDropAction::ApplyEnvironment,
            .supported = true,
        };
    case EditorAssetType::Scene:
        return {
            .action = EditorViewportAssetDropAction::LoadScene,
            .supported = true,
        };
    case EditorAssetType::Shader:
    case EditorAssetType::ShaderSource:
    case EditorAssetType::Unknown:
        break;
    }

    return {
        .action = EditorViewportAssetDropAction::None,
        .supported = false,
        .unavailable_reason =
            "Viewport drop is not implemented for this asset type",
    };
}

std::string_view EditorViewportAssetDropActionName(
    EditorViewportAssetDropAction action) {
    switch (action) {
    case EditorViewportAssetDropAction::None:
        return "None";
    case EditorViewportAssetDropAction::CreateGltfEntity:
        return "Create glTF Entity";
    case EditorViewportAssetDropAction::ApplyTextureToSelection:
        return "Apply Texture to Selection";
    case EditorViewportAssetDropAction::ApplyMaterialToSelection:
        return "Apply Material to Selection";
    case EditorViewportAssetDropAction::ApplyEnvironment:
        return "Apply Environment";
    case EditorViewportAssetDropAction::LoadScene:
        return "Load Scene";
    }
    return "Unknown";
}

}  // namespace leisure::editor
