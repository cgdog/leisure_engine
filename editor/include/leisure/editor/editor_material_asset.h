#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <leisure/editor/editor_document.h>
#include <leisure/math/math.h>
#include <leisure/serialization/serialization_value.h>

namespace leisure::editor {

struct EditorMaterialAsset {
    std::string name = "Material";
    Vec4 base_color = Vec4(1.0f);
    float roughness = 0.6f;
    float metallic = 0.0f;
    std::string albedo_texture_path;
};

enum class EditorMaterialAssetPropertyType {
    Text,
    Color,
    Float,
    TexturePath,
};

struct EditorMaterialAssetPropertyDescriptor {
    std::string label;
    std::string storage_key;
    EditorMaterialAssetPropertyType type =
        EditorMaterialAssetPropertyType::Text;
    float min_value = 0.0f;
    float max_value = 0.0f;
    bool has_range = false;
};

struct EditorMaterialAssetSaveResult {
    bool success = false;
    std::string error;
};

struct EditorMaterialAssetLoadResult {
    bool success = false;
    bool used_backup = false;
    std::string error;
    EditorMaterialAsset material;
};

std::string EditorMaterialAssetPropertyTypeName(
    EditorMaterialAssetPropertyType type);

std::vector<EditorMaterialAssetPropertyDescriptor>
DescribeEditorMaterialAssetProperties();

enum class EditorMaterialAssetDraftAction {
    ApplyToSelection,
    SelectAlbedoTexture,
    SaveChanges,
    SaveAndReloadReferences,
    SaveAndApplyToSelection,
    DiscardChanges,
    ReloadSceneReferences,
    ValidateAsset,
    CreateNewMaterial,
    DuplicateMaterialAsset,
};

struct EditorMaterialAssetDraftActionDecision {
    bool enabled = true;
    std::string_view disabled_tooltip;
    std::string_view inline_message;
};

class EditorMaterialAssetSerializer {
public:
    EditorMaterialAssetSerializer();

    EditorMaterialAssetSaveResult Save(
        const std::filesystem::path& path,
        const EditorMaterialAsset& material) const;
    EditorMaterialAssetLoadResult Load(
        const std::filesystem::path& path) const;

    SerializationValue ToValue(const EditorMaterialAsset& material) const;
    bool FromValue(const SerializationValue& value,
                   EditorMaterialAsset* material,
                   std::string* error) const;
};

bool ApplyMaterialAssetToMesh(
    EditorMeshComponentData* mesh,
    const EditorMaterialAsset& material,
    std::string_view material_asset_path);

size_t ApplyMaterialAssetToDocumentMeshes(
    EditorDocument* document,
    const EditorMaterialAsset& material,
    std::string_view material_asset_path);

EditorMaterialAsset MaterialAssetFromMesh(
    const EditorMeshComponentData& mesh,
    std::string_view material_name);

EditorMaterialAsset MaterialAssetFromTexture(
    std::string_view texture_asset_path,
    std::string_view material_name = {});

std::string BuildMaterialAssetFileName(std::string_view material_name);

std::string BuildDuplicatedMaterialAssetName(std::string_view material_name);

std::filesystem::path BuildUniqueMaterialAssetPath(
    const std::filesystem::path& directory,
    std::string_view material_name);

std::string BuildMaterialAssetDirtyDraftMessage(std::string_view action);

EditorMaterialAssetDraftActionDecision DecideMaterialAssetDraftAction(
    EditorMaterialAssetDraftAction action,
    bool material_dirty,
    bool scene_editing_enabled = true);

}  // namespace leisure::editor
