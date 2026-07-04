#include <leisure/editor/editor_material_asset.h>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <leisure/editor/editor_project.h>
#include <leisure/serialization/save_system.h>

namespace leisure::editor {
namespace {

constexpr uint32_t kMaterialAssetSchemaVersion = 1;

bool IsAsciiFileNameChar(unsigned char value) {
    return std::isalnum(value) || value == '_' || value == '-';
}

SerializationValue Vec4ToValue(const Vec4& value) {
    SerializationValue array = SerializationValue::MakeArray();
    array.AsArray().emplace_back(value.x);
    array.AsArray().emplace_back(value.y);
    array.AsArray().emplace_back(value.z);
    array.AsArray().emplace_back(value.w);
    return array;
}

Vec4 ValueToVec4(const SerializationValue* value,
                 const Vec4& fallback = Vec4(1.0f)) {
    if (!value || !value->IsArray()) {
        return fallback;
    }
    const auto& array = value->AsArray();
    if (array.size() < 4) {
        return fallback;
    }
    return Vec4(
        static_cast<float>(array[0].GetNumber(fallback.x)),
        static_cast<float>(array[1].GetNumber(fallback.y)),
        static_cast<float>(array[2].GetNumber(fallback.z)),
        static_cast<float>(array[3].GetNumber(fallback.w)));
}

Vec4 ClampColor(const Vec4& color) {
    return Vec4(
        std::clamp(color.x, 0.0f, 1.0f),
        std::clamp(color.y, 0.0f, 1.0f),
        std::clamp(color.z, 0.0f, 1.0f),
        std::clamp(color.w, 0.0f, 1.0f));
}

std::string NormalizeMaterialAssetReference(std::string_view path) {
    if (path.empty()) {
        return {};
    }
    return std::filesystem::path(std::string(path))
        .lexically_normal()
        .generic_string();
}

}  // namespace

EditorMaterialAssetSerializer::EditorMaterialAssetSerializer() = default;

std::string EditorMaterialAssetPropertyTypeName(
    EditorMaterialAssetPropertyType type) {
    switch (type) {
    case EditorMaterialAssetPropertyType::Text:
        return "Text";
    case EditorMaterialAssetPropertyType::Color:
        return "Color";
    case EditorMaterialAssetPropertyType::Float:
        return "Float";
    case EditorMaterialAssetPropertyType::TexturePath:
        return "Texture Path";
    }
    return "Unknown";
}

std::vector<EditorMaterialAssetPropertyDescriptor>
DescribeEditorMaterialAssetProperties() {
    return {
        {
            .label = "Name",
            .storage_key = "name",
            .type = EditorMaterialAssetPropertyType::Text,
        },
        {
            .label = "Base Color",
            .storage_key = "base_color",
            .type = EditorMaterialAssetPropertyType::Color,
            .min_value = 0.0f,
            .max_value = 1.0f,
            .has_range = true,
        },
        {
            .label = "Roughness",
            .storage_key = "roughness",
            .type = EditorMaterialAssetPropertyType::Float,
            .min_value = 0.04f,
            .max_value = 1.0f,
            .has_range = true,
        },
        {
            .label = "Metallic",
            .storage_key = "metallic",
            .type = EditorMaterialAssetPropertyType::Float,
            .min_value = 0.0f,
            .max_value = 1.0f,
            .has_range = true,
        },
        {
            .label = "Albedo Texture",
            .storage_key = "albedo_texture_path",
            .type = EditorMaterialAssetPropertyType::TexturePath,
        },
    };
}

EditorMaterialAssetSaveResult EditorMaterialAssetSerializer::Save(
    const std::filesystem::path& path,
    const EditorMaterialAsset& material) const {
    SaveSystem save_system({
        .current_schema_version = kMaterialAssetSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveOperationResult result = save_system.Save(path, ToValue(material));
    if (!result.success) {
        result.error = BuildEditorFileOperationDiagnostic(
            EditorFileOperation::Save, path, result.error);
    }
    return {
        .success = result.success,
        .error = std::move(result.error),
    };
}

EditorMaterialAssetLoadResult EditorMaterialAssetSerializer::Load(
    const std::filesystem::path& path) const {
    SaveSystem save_system({
        .current_schema_version = kMaterialAssetSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveLoadResult result = save_system.Load(path);

    EditorMaterialAssetLoadResult material_result;
    material_result.success = result.success;
    material_result.used_backup = result.used_backup;
    material_result.error = std::move(result.error);
    if (!result.success) {
        material_result.error = BuildEditorFileOperationDiagnostic(
            EditorFileOperation::Load, path, material_result.error);
        return material_result;
    }

    std::string error;
    if (!FromValue(result.payload, &material_result.material, &error)) {
        material_result.success = false;
        material_result.error = BuildEditorFileOperationDiagnostic(
            EditorFileOperation::Load, path, error);
        return material_result;
    }
    return material_result;
}

SerializationValue EditorMaterialAssetSerializer::ToValue(
    const EditorMaterialAsset& material) const {
    SerializationValue value = SerializationValue::MakeObject();
    value.Set("name", material.name);
    value.Set("base_color", Vec4ToValue(ClampColor(material.base_color)));
    value.Set("roughness", std::clamp(material.roughness, 0.04f, 1.0f));
    value.Set("metallic", std::clamp(material.metallic, 0.0f, 1.0f));
    value.Set("albedo_texture_path", material.albedo_texture_path);
    return value;
}

bool EditorMaterialAssetSerializer::FromValue(
    const SerializationValue& value,
    EditorMaterialAsset* material,
    std::string* error) const {
    if (!material) {
        if (error) {
            *error = "Material output is null";
        }
        return false;
    }
    if (!value.IsObject()) {
        if (error) {
            *error = "Material payload is not an object";
        }
        return false;
    }

    EditorMaterialAsset loaded;
    loaded.name = value.GetString("name", loaded.name);
    if (loaded.name.empty()) {
        loaded.name = "Material";
    }
    loaded.base_color =
        ClampColor(ValueToVec4(value.Find("base_color"),
                               loaded.base_color));
    loaded.roughness = std::clamp(
        static_cast<float>(value.GetNumber("roughness",
                                           loaded.roughness)),
        0.04f, 1.0f);
    loaded.metallic = std::clamp(
        static_cast<float>(value.GetNumber("metallic",
                                           loaded.metallic)),
        0.0f, 1.0f);
    loaded.albedo_texture_path =
        value.GetString("albedo_texture_path",
                        loaded.albedo_texture_path);
    *material = std::move(loaded);
    return true;
}

bool ApplyMaterialAssetToMesh(
    EditorMeshComponentData* mesh,
    const EditorMaterialAsset& material,
    std::string_view material_asset_path) {
    if (!mesh) {
        return false;
    }

    mesh->base_color = material.base_color;
    mesh->roughness = material.roughness;
    mesh->metallic = material.metallic;
    mesh->material_asset_path = std::string(material_asset_path);
    if (mesh->kind == "gltf") {
        mesh->override_material = true;
    } else {
        mesh->albedo_texture_path = material.albedo_texture_path;
    }
    return true;
}

size_t ApplyMaterialAssetToDocumentMeshes(
    EditorDocument* document,
    const EditorMaterialAsset& material,
    std::string_view material_asset_path) {
    if (!document) {
        return 0;
    }

    const std::string normalized_path =
        NormalizeMaterialAssetReference(material_asset_path);
    if (normalized_path.empty()) {
        return 0;
    }

    std::vector<EditorEntityId> matching_ids;
    for (const EditorEntity& entity : document->GetEntities()) {
        if (entity.has_mesh &&
            NormalizeMaterialAssetReference(
                entity.mesh.material_asset_path) == normalized_path) {
            matching_ids.push_back(entity.id);
        }
    }

    size_t applied_count = 0;
    for (const EditorEntityId& id : matching_ids) {
        const EditorEntity* entity = document->FindEntity(id);
        if (!entity || !entity->has_mesh) {
            continue;
        }

        EditorMeshComponentData mesh = entity->mesh;
        if (!ApplyMaterialAssetToMesh(&mesh, material, normalized_path)) {
            continue;
        }
        if (document->SetMeshComponent(id, std::move(mesh))) {
            ++applied_count;
        }
    }
    return applied_count;
}

EditorMaterialAsset MaterialAssetFromMesh(
    const EditorMeshComponentData& mesh,
    std::string_view material_name) {
    EditorMaterialAsset material;
    if (!material_name.empty()) {
        material.name = std::string(material_name);
    }
    material.base_color = mesh.base_color;
    material.roughness = mesh.roughness;
    material.metallic = mesh.metallic;
    if (mesh.kind == "procedural") {
        material.albedo_texture_path = mesh.albedo_texture_path;
    }
    return material;
}

EditorMaterialAsset MaterialAssetFromTexture(
    std::string_view texture_asset_path,
    std::string_view material_name) {
    EditorMaterialAsset material;
    if (!material_name.empty()) {
        material.name = std::string(material_name);
    } else {
        const std::string stem =
            std::filesystem::path(std::string(texture_asset_path))
                .stem()
                .string();
        if (!stem.empty()) {
            material.name = stem;
        }
    }
    material.albedo_texture_path =
        NormalizeMaterialAssetReference(texture_asset_path);
    return material;
}

std::string BuildMaterialAssetFileName(std::string_view material_name) {
    std::string file_name;
    file_name.reserve(material_name.size());
    bool previous_was_separator = false;
    for (unsigned char value : material_name) {
        if (IsAsciiFileNameChar(value)) {
            file_name.push_back(static_cast<char>(value));
            previous_was_separator = false;
            continue;
        }

        if (!file_name.empty() && !previous_was_separator) {
            file_name.push_back('_');
            previous_was_separator = true;
        }
    }

    while (!file_name.empty() && file_name.back() == '_') {
        file_name.pop_back();
    }
    if (file_name.empty()) {
        file_name = "material";
    }
    file_name += ".lematerial";
    return file_name;
}

std::string BuildDuplicatedMaterialAssetName(std::string_view material_name) {
    const auto first = std::find_if_not(
        material_name.begin(), material_name.end(),
        [](unsigned char value) { return std::isspace(value) != 0; });
    const auto last = std::find_if_not(
        material_name.rbegin(), material_name.rend(),
        [](unsigned char value) { return std::isspace(value) != 0; }).base();
    if (first >= last) {
        return "Material Copy";
    }

    std::string name(first, last);
    name += " Copy";
    return name;
}

std::filesystem::path BuildUniqueMaterialAssetPath(
    const std::filesystem::path& directory,
    std::string_view material_name) {
    const std::filesystem::path file_name =
        BuildMaterialAssetFileName(material_name);
    const std::string stem = file_name.stem().string();
    const std::string extension = file_name.extension().string();

    std::filesystem::path candidate = directory / file_name;
    for (int index = 2; index < 10000; ++index) {
        std::error_code error;
        if (!std::filesystem::exists(candidate, error)) {
            return candidate;
        }
        if (error) {
            return candidate;
        }
        candidate = directory /
            (stem + "_" + std::to_string(index) + extension);
    }
    return candidate;
}

std::string BuildMaterialAssetDirtyDraftMessage(std::string_view action) {
    std::string message = "Save or discard material changes";
    if (!action.empty()) {
        message += " before ";
        message += action;
    }
    return message;
}

EditorMaterialAssetDraftActionDecision DecideMaterialAssetDraftAction(
    EditorMaterialAssetDraftAction action,
    bool material_dirty,
    bool scene_editing_enabled) {
    EditorMaterialAssetDraftActionDecision decision;

    switch (action) {
    case EditorMaterialAssetDraftAction::ApplyToSelection:
        if (material_dirty) {
            decision.enabled = false;
            decision.disabled_tooltip =
                "Save or discard material changes before applying";
            if (scene_editing_enabled) {
                decision.inline_message =
                    "Save or discard material changes before applying";
            }
        } else if (!scene_editing_enabled) {
            decision.enabled = false;
            decision.disabled_tooltip =
                "Scene editing is disabled in Play Mode";
        }
        break;
    case EditorMaterialAssetDraftAction::SelectAlbedoTexture:
        if (material_dirty) {
            decision.enabled = false;
            decision.disabled_tooltip =
                "Save or discard material changes before selecting albedo";
            decision.inline_message =
                "Save or discard changes before selecting albedo texture";
        }
        break;
    case EditorMaterialAssetDraftAction::SaveChanges:
        if (!material_dirty) {
            decision.enabled = false;
            decision.disabled_tooltip = "No material changes to save";
        }
        break;
    case EditorMaterialAssetDraftAction::SaveAndReloadReferences:
        if (!material_dirty) {
            decision.enabled = false;
            decision.disabled_tooltip =
                "No material changes to save and reload";
        }
        break;
    case EditorMaterialAssetDraftAction::SaveAndApplyToSelection:
        if (!material_dirty) {
            decision.enabled = false;
            decision.disabled_tooltip =
                "No material changes to save and apply";
        }
        break;
    case EditorMaterialAssetDraftAction::DiscardChanges:
        if (!material_dirty) {
            decision.enabled = false;
            decision.disabled_tooltip = "No material changes to discard";
        }
        break;
    case EditorMaterialAssetDraftAction::ReloadSceneReferences:
        if (material_dirty) {
            decision.enabled = false;
            decision.disabled_tooltip =
                "Save or discard material changes before reloading references";
            decision.inline_message =
                "Save or discard changes before reloading scene references";
        }
        break;
    case EditorMaterialAssetDraftAction::ValidateAsset:
        if (material_dirty) {
            decision.enabled = false;
            decision.inline_message =
                "Save or discard material changes before validating";
        }
        break;
    case EditorMaterialAssetDraftAction::CreateNewMaterial:
        if (material_dirty) {
            decision.enabled = false;
            decision.disabled_tooltip =
                "Save or discard material changes before creating a new material";
            decision.inline_message =
                "Save or discard material changes before creating a new material";
        }
        break;
    case EditorMaterialAssetDraftAction::DuplicateMaterialAsset:
        if (material_dirty) {
            decision.enabled = false;
            decision.disabled_tooltip =
                "Save or discard material changes before duplicating";
            decision.inline_message =
                "Save or discard material changes before duplicating";
        }
        break;
    }

    return decision;
}

}  // namespace leisure::editor
