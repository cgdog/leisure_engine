#pragma once

#include <string_view>

#include <leisure/editor/asset_database.h>

namespace leisure::editor {

enum class EditorViewportAssetDropAction {
    None,
    CreateGltfEntity,
    ApplyTextureToSelection,
    ApplyMaterialToSelection,
    ApplyEnvironment,
    LoadScene,
};

struct EditorViewportAssetDropDecision {
    EditorViewportAssetDropAction action =
        EditorViewportAssetDropAction::None;
    bool supported = false;
    std::string_view unavailable_reason;
};

EditorViewportAssetDropDecision DecideEditorViewportAssetDrop(
    EditorAssetType type);

std::string_view EditorViewportAssetDropActionName(
    EditorViewportAssetDropAction action);

}  // namespace leisure::editor
