#include <leisure/editor/asset_import_settings.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <system_error>
#include <utility>

#include <leisure/serialization/save_system.h>

namespace leisure::editor {
namespace {

constexpr uint32_t kAssetImportSettingsSchemaVersion = 1;
constexpr const char* kAssetImportSettingsFileName = ".leimportsettings";

std::string AssetTypeToSettingsString(EditorAssetType type) {
    switch (type) {
        case EditorAssetType::Scene:
            return "Scene";
        case EditorAssetType::GLTF:
            return "GLTF";
        case EditorAssetType::Texture:
            return "Texture";
        case EditorAssetType::Environment:
            return "Environment";
        case EditorAssetType::Material:
            return "Material";
        case EditorAssetType::Shader:
            return "Shader";
        case EditorAssetType::ShaderSource:
            return "ShaderSource";
        case EditorAssetType::Unknown:
        default:
            return "Unknown";
    }
}

EditorAssetType AssetTypeFromSettingsString(const std::string& value) {
    if (value == "Scene") {
        return EditorAssetType::Scene;
    }
    if (value == "GLTF") {
        return EditorAssetType::GLTF;
    }
    if (value == "Texture") {
        return EditorAssetType::Texture;
    }
    if (value == "Environment") {
        return EditorAssetType::Environment;
    }
    if (value == "Material") {
        return EditorAssetType::Material;
    }
    if (value == "Shader") {
        return EditorAssetType::Shader;
    }
    if (value == "ShaderSource") {
        return EditorAssetType::ShaderSource;
    }
    return EditorAssetType::Unknown;
}

EditorAssetImportSettingsEntry DefaultEntryForAsset(
    const EditorAssetRecord& asset) {
    EditorAssetImportSettingsEntry entry;
    entry.relative_path = asset.relative_path;
    entry.type = asset.type;
    entry.size_bytes = asset.size_bytes;
    entry.modified_time_seconds = asset.modified_time_seconds;
    entry.has_modified_time = asset.has_modified_time;
    return entry;
}

EditorAssetImportSettingsEntry EntryFromAsset(
    const EditorAssetRecord& asset,
    EditorAssetImportSettingsEntry settings) {
    settings.relative_path = asset.relative_path;
    settings.type = asset.type;
    settings.size_bytes = asset.size_bytes;
    settings.modified_time_seconds = asset.modified_time_seconds;
    settings.has_modified_time = asset.has_modified_time;
    return settings;
}

SerializationValue EntryToValue(
    const EditorAssetImportSettingsEntry& entry) {
    SerializationValue value = SerializationValue::MakeObject();
    value.Set("path", entry.relative_path);
    value.Set("type", AssetTypeToSettingsString(entry.type));
    value.Set("size_bytes", static_cast<int64_t>(entry.size_bytes));
    value.Set("modified_time_seconds", entry.modified_time_seconds);
    value.Set("has_modified_time", entry.has_modified_time);
    value.Set("texture_srgb", entry.texture_srgb);
    value.Set("texture_generate_mipmaps",
              entry.texture_generate_mipmaps);
    value.Set("gltf_scale", entry.gltf_scale);
    value.Set("gltf_import_materials", entry.gltf_import_materials);
    value.Set("gltf_import_animations", entry.gltf_import_animations);
    value.Set("gltf_generate_colliders", entry.gltf_generate_colliders);
    value.Set("environment_cube_face_size",
              entry.environment_cube_face_size);
    return value;
}

EditorAssetImportSettingsEntry EntryFromValue(
    const SerializationValue& value) {
    EditorAssetImportSettingsEntry entry;
    if (!value.IsObject()) {
        return entry;
    }
    entry.relative_path = value.GetString("path", "");
    entry.type = AssetTypeFromSettingsString(
        value.GetString("type", "Unknown"));
    entry.size_bytes = static_cast<uintmax_t>(
        std::max<int64_t>(0, value.GetInteger("size_bytes", 0)));
    entry.modified_time_seconds =
        value.GetInteger("modified_time_seconds", 0);
    entry.has_modified_time =
        value.GetBoolean("has_modified_time", false);
    entry.texture_srgb = value.GetBoolean("texture_srgb", true);
    entry.texture_generate_mipmaps =
        value.GetBoolean("texture_generate_mipmaps", true);
    entry.gltf_scale = std::clamp(
        static_cast<float>(value.GetNumber("gltf_scale", 1.0)),
        0.001f, 1000.0f);
    entry.gltf_import_materials =
        value.GetBoolean("gltf_import_materials", true);
    entry.gltf_import_animations =
        value.GetBoolean("gltf_import_animations", true);
    entry.gltf_generate_colliders =
        value.GetBoolean("gltf_generate_colliders", false);
    entry.environment_cube_face_size = static_cast<uint32_t>(
        std::clamp<int64_t>(
            value.GetInteger("environment_cube_face_size", 512),
            16, 8192));
    return entry;
}

SerializationValue SettingsToValue(
    const std::vector<EditorAssetImportSettingsEntry>& entries) {
    SerializationValue root = SerializationValue::MakeObject();
    SerializationValue assets = SerializationValue::MakeArray();
    for (const EditorAssetImportSettingsEntry& entry : entries) {
        if (entry.relative_path.empty()) {
            continue;
        }
        assets.AsArray().push_back(EntryToValue(entry));
    }
    root.Set("assets", std::move(assets));
    return root;
}

bool SettingsFromValue(
    const SerializationValue& value,
    std::vector<EditorAssetImportSettingsEntry>* entries,
    std::string* error) {
    if (!entries) {
        if (error) {
            *error = "Asset import settings output is null";
        }
        return false;
    }
    if (!value.IsObject()) {
        if (error) {
            *error = "Asset import settings payload is not an object";
        }
        return false;
    }
    const SerializationValue* assets = value.Find("assets");
    if (!assets || !assets->IsArray()) {
        if (error) {
            *error =
                "Asset import settings payload does not contain an assets array";
        }
        return false;
    }

    std::vector<EditorAssetImportSettingsEntry> loaded;
    std::set<std::string> seen_paths;
    for (const SerializationValue& asset : assets->AsArray()) {
        EditorAssetImportSettingsEntry entry = EntryFromValue(asset);
        if (entry.relative_path.empty() ||
            seen_paths.contains(entry.relative_path)) {
            continue;
        }
        seen_paths.insert(entry.relative_path);
        loaded.push_back(std::move(entry));
    }

    std::sort(
        loaded.begin(), loaded.end(),
        [](const EditorAssetImportSettingsEntry& lhs,
           const EditorAssetImportSettingsEntry& rhs) {
            return lhs.relative_path < rhs.relative_path;
        });
    *entries = std::move(loaded);
    return true;
}

}  // namespace

bool EditorAssetImportSettingsCache::Load(
    const std::filesystem::path& path, std::string* error) {
    SaveSystem save_system({
        .current_schema_version = kAssetImportSettingsSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveLoadResult result = save_system.Load(path);
    if (!result.success) {
        if (error) {
            *error = std::move(result.error);
        }
        return false;
    }

    std::vector<EditorAssetImportSettingsEntry> loaded;
    std::string parse_error;
    if (!SettingsFromValue(result.payload, &loaded, &parse_error)) {
        if (error) {
            *error = std::move(parse_error);
        }
        return false;
    }
    entries_ = std::move(loaded);
    return true;
}

bool EditorAssetImportSettingsCache::Save(
    const std::filesystem::path& path, std::string* error) const {
    SaveSystem save_system({
        .current_schema_version = kAssetImportSettingsSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveOperationResult result =
        save_system.Save(path, SettingsToValue(entries_));
    if (!result.success && error) {
        *error = std::move(result.error);
    }
    return result.success;
}

EditorAssetImportSettingsReconcileResult
EditorAssetImportSettingsCache::Reconcile(
    std::span<const EditorAssetRecord> assets) {
    std::map<std::string, EditorAssetImportSettingsEntry> existing_by_path;
    for (const EditorAssetImportSettingsEntry& entry : entries_) {
        if (!entry.relative_path.empty()) {
            existing_by_path[entry.relative_path] = entry;
        }
    }

    std::vector<EditorAssetImportSettingsEntry> reconciled;
    reconciled.reserve(assets.size());

    EditorAssetImportSettingsReconcileResult result;
    for (const EditorAssetRecord& asset : assets) {
        if (asset.relative_path.empty()) {
            continue;
        }

        const auto existing = existing_by_path.find(asset.relative_path);
        if (existing != existing_by_path.end()) {
            reconciled.push_back(EntryFromAsset(asset, existing->second));
            ++result.retained;
        } else {
            reconciled.push_back(DefaultEntryForAsset(asset));
            ++result.added;
        }
    }

    result.removed = entries_.size() >= result.retained ?
        entries_.size() - result.retained : 0;
    entries_ = std::move(reconciled);
    std::sort(
        entries_.begin(), entries_.end(),
        [](const EditorAssetImportSettingsEntry& lhs,
           const EditorAssetImportSettingsEntry& rhs) {
            return lhs.relative_path < rhs.relative_path;
        });
    return result;
}

bool EditorAssetImportSettingsCache::ResetToDefaults(
    const EditorAssetRecord& asset) {
    if (asset.relative_path.empty()) {
        return false;
    }

    EditorAssetImportSettingsEntry defaults = DefaultEntryForAsset(asset);
    if (EditorAssetImportSettingsEntry* existing =
            FindByPath(asset.relative_path)) {
        *existing = std::move(defaults);
    } else {
        entries_.push_back(std::move(defaults));
    }
    std::sort(
        entries_.begin(), entries_.end(),
        [](const EditorAssetImportSettingsEntry& lhs,
           const EditorAssetImportSettingsEntry& rhs) {
            return lhs.relative_path < rhs.relative_path;
        });
    return true;
}

EditorAssetImportSettingsEntry
EditorAssetImportSettingsCache::GetEffectiveSettings(
    const EditorAssetRecord& asset) const {
    if (const EditorAssetImportSettingsEntry* existing =
            FindByPath(asset.relative_path)) {
        return EntryFromAsset(asset, *existing);
    }
    return DefaultEntryForAsset(asset);
}

const EditorAssetImportSettingsEntry*
EditorAssetImportSettingsCache::FindByPath(
    std::string_view relative_path) const {
    const auto it = std::find_if(
        entries_.begin(), entries_.end(),
        [relative_path](const EditorAssetImportSettingsEntry& entry) {
            return entry.relative_path == relative_path;
        });
    return it == entries_.end() ? nullptr : &*it;
}

EditorAssetImportSettingsEntry* EditorAssetImportSettingsCache::FindByPath(
    std::string_view relative_path) {
    const auto it = std::find_if(
        entries_.begin(), entries_.end(),
        [relative_path](const EditorAssetImportSettingsEntry& entry) {
            return entry.relative_path == relative_path;
        });
    return it == entries_.end() ? nullptr : &*it;
}

std::filesystem::path EditorAssetImportSettingsPath(
    const std::filesystem::path& asset_root) {
    return asset_root / kAssetImportSettingsFileName;
}

bool SyncEditorAssetImportSettings(
    const std::filesystem::path& asset_root,
    std::span<const EditorAssetRecord> assets,
    EditorAssetImportSettingsCache* cache,
    EditorAssetImportSettingsSyncResult* result) {
    EditorAssetImportSettingsSyncResult sync_result;
    if (!cache) {
        sync_result.save_error = "Asset import settings output is null";
        if (result) {
            *result = std::move(sync_result);
        }
        return false;
    }

    EditorAssetImportSettingsCache next_cache;
    const std::filesystem::path settings_path =
        EditorAssetImportSettingsPath(asset_root);
    std::error_code exists_error;
    const bool settings_exists =
        std::filesystem::exists(settings_path, exists_error);
    if (exists_error) {
        sync_result.load_error =
            "Failed to inspect asset import settings: " +
            exists_error.message();
    } else if (settings_exists) {
        std::string load_error;
        if (next_cache.Load(settings_path, &load_error)) {
            sync_result.loaded_existing = true;
        } else {
            sync_result.load_error = std::move(load_error);
            sync_result.regenerated_after_load_failure = true;
            next_cache = EditorAssetImportSettingsCache();
        }
    }

    sync_result.reconcile = next_cache.Reconcile(assets);
    std::string save_error;
    sync_result.saved = next_cache.Save(settings_path, &save_error);
    if (!sync_result.saved) {
        sync_result.save_error = std::move(save_error);
    }

    *cache = std::move(next_cache);
    const bool success = sync_result.saved;
    if (result) {
        *result = std::move(sync_result);
    }
    return success;
}

}  // namespace leisure::editor
