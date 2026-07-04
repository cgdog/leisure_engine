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

struct EditorAssetManifestEntry {
    std::string guid;
    std::string relative_path;
    EditorAssetType type = EditorAssetType::Unknown;
    uintmax_t size_bytes = 0;
    int64_t modified_time_seconds = 0;
    bool has_modified_time = false;
};

struct EditorAssetManifestReconcileResult {
    size_t added = 0;
    size_t retained = 0;
    size_t removed = 0;
};

struct EditorAssetManifestSyncResult {
    bool loaded_existing = false;
    bool regenerated_after_load_failure = false;
    bool saved = false;
    EditorAssetManifestReconcileResult reconcile;
    std::string load_error;
    std::string save_error;
};

class EditorAssetManifest {
public:
    bool Load(const std::filesystem::path& path, std::string* error = nullptr);
    bool Save(const std::filesystem::path& path, std::string* error = nullptr)
        const;

    EditorAssetManifestReconcileResult Reconcile(
        std::span<const EditorAssetRecord> assets);

    const std::vector<EditorAssetManifestEntry>& GetEntries() const {
        return entries_;
    }

    const EditorAssetManifestEntry* FindByGuid(
        std::string_view guid) const;
    const EditorAssetManifestEntry* FindByPath(
        std::string_view relative_path) const;

private:
    std::vector<EditorAssetManifestEntry> entries_;
};

std::filesystem::path EditorAssetManifestPath(
    const std::filesystem::path& asset_root);

bool SyncEditorAssetManifest(
    const std::filesystem::path& asset_root,
    std::span<const EditorAssetRecord> assets,
    EditorAssetManifest* manifest,
    EditorAssetManifestSyncResult* result = nullptr);

}  // namespace leisure::editor
