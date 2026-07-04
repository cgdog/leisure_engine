#pragma once

#include <cstdint>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <leisure/editor/asset_database.h>

namespace leisure::editor {

struct EditorAssetImportSettingsEntry {
    std::string relative_path;
    EditorAssetType type = EditorAssetType::Unknown;
    uintmax_t size_bytes = 0;
    int64_t modified_time_seconds = 0;
    bool has_modified_time = false;

    bool texture_srgb = true;
    bool texture_generate_mipmaps = true;

    float gltf_scale = 1.0f;
    bool gltf_import_materials = true;
    bool gltf_import_animations = true;
    bool gltf_generate_colliders = false;

    uint32_t environment_cube_face_size = 512;
};

struct EditorAssetImportSettingsReconcileResult {
    size_t added = 0;
    size_t retained = 0;
    size_t removed = 0;
};

struct EditorAssetImportSettingsSyncResult {
    bool loaded_existing = false;
    bool regenerated_after_load_failure = false;
    bool saved = false;
    EditorAssetImportSettingsReconcileResult reconcile;
    std::string load_error;
    std::string save_error;
};

class EditorAssetImportSettingsCache {
public:
    bool Load(const std::filesystem::path& path,
              std::string* error = nullptr);
    bool Save(const std::filesystem::path& path,
              std::string* error = nullptr) const;

    EditorAssetImportSettingsReconcileResult Reconcile(
        std::span<const EditorAssetRecord> assets);
    bool ResetToDefaults(const EditorAssetRecord& asset);
    EditorAssetImportSettingsEntry GetEffectiveSettings(
        const EditorAssetRecord& asset) const;

    const std::vector<EditorAssetImportSettingsEntry>& GetEntries() const {
        return entries_;
    }

    const EditorAssetImportSettingsEntry* FindByPath(
        std::string_view relative_path) const;
    EditorAssetImportSettingsEntry* FindByPath(
        std::string_view relative_path);

private:
    std::vector<EditorAssetImportSettingsEntry> entries_;
};

std::filesystem::path EditorAssetImportSettingsPath(
    const std::filesystem::path& asset_root);

bool SyncEditorAssetImportSettings(
    const std::filesystem::path& asset_root,
    std::span<const EditorAssetRecord> assets,
    EditorAssetImportSettingsCache* cache,
    EditorAssetImportSettingsSyncResult* result = nullptr);

}  // namespace leisure::editor
