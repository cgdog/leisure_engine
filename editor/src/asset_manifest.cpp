#include <leisure/editor/asset_manifest.h>

#include <algorithm>
#include <filesystem>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <system_error>
#include <utility>

#include <leisure/serialization/save_system.h>

namespace leisure::editor {
namespace {

constexpr uint32_t kAssetManifestSchemaVersion = 1;
constexpr const char* kAssetManifestFileName = ".leassetmanifest";

std::string AssetTypeToManifestString(EditorAssetType type) {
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

EditorAssetType AssetTypeFromManifestString(const std::string& value) {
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

std::string Fnv1a64Hex(std::string_view value) {
    uint64_t hash = 14695981039346656037ull;
    for (const unsigned char byte : value) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    std::ostringstream stream;
    stream << std::hex << std::setfill('0') << std::setw(16) << hash;
    return stream.str();
}

std::string BuildGuidSeed(
    std::string_view relative_path, uint32_t collision_index) {
    if (collision_index == 0) {
        return std::string(relative_path);
    }
    return std::string(relative_path) + "#" +
           std::to_string(collision_index);
}

std::string GenerateAssetGuid(
    std::string_view relative_path, const std::set<std::string>& used_guids) {
    for (uint32_t collision_index = 0;; ++collision_index) {
        const std::string candidate =
            "asset-" + Fnv1a64Hex(
                BuildGuidSeed(relative_path, collision_index));
        if (!used_guids.contains(candidate)) {
            return candidate;
        }
    }
}

SerializationValue EntryToValue(const EditorAssetManifestEntry& entry) {
    SerializationValue value = SerializationValue::MakeObject();
    value.Set("guid", entry.guid);
    value.Set("path", entry.relative_path);
    value.Set("type", AssetTypeToManifestString(entry.type));
    value.Set("size_bytes", static_cast<int64_t>(entry.size_bytes));
    value.Set("modified_time_seconds", entry.modified_time_seconds);
    value.Set("has_modified_time", entry.has_modified_time);
    return value;
}

EditorAssetManifestEntry EntryFromValue(const SerializationValue& value) {
    EditorAssetManifestEntry entry;
    if (!value.IsObject()) {
        return entry;
    }
    entry.guid = value.GetString("guid", "");
    entry.relative_path = value.GetString("path", "");
    entry.type = AssetTypeFromManifestString(
        value.GetString("type", "Unknown"));
    entry.size_bytes = static_cast<uintmax_t>(
        std::max<int64_t>(0, value.GetInteger("size_bytes", 0)));
    entry.modified_time_seconds =
        value.GetInteger("modified_time_seconds", 0);
    entry.has_modified_time =
        value.GetBoolean("has_modified_time", false);
    return entry;
}

SerializationValue ManifestToValue(
    const std::vector<EditorAssetManifestEntry>& entries) {
    SerializationValue root = SerializationValue::MakeObject();
    SerializationValue assets = SerializationValue::MakeArray();
    for (const EditorAssetManifestEntry& entry : entries) {
        if (entry.guid.empty() || entry.relative_path.empty()) {
            continue;
        }
        assets.AsArray().push_back(EntryToValue(entry));
    }
    root.Set("assets", std::move(assets));
    return root;
}

bool ManifestFromValue(
    const SerializationValue& value,
    std::vector<EditorAssetManifestEntry>* entries,
    std::string* error) {
    if (!entries) {
        if (error) {
            *error = "Asset manifest output is null";
        }
        return false;
    }
    if (!value.IsObject()) {
        if (error) {
            *error = "Asset manifest payload is not an object";
        }
        return false;
    }
    const SerializationValue* assets = value.Find("assets");
    if (!assets || !assets->IsArray()) {
        if (error) {
            *error = "Asset manifest payload does not contain an assets array";
        }
        return false;
    }

    std::vector<EditorAssetManifestEntry> loaded;
    std::set<std::string> seen_guids;
    std::set<std::string> seen_paths;
    for (const SerializationValue& asset : assets->AsArray()) {
        EditorAssetManifestEntry entry = EntryFromValue(asset);
        if (entry.guid.empty() || entry.relative_path.empty()) {
            continue;
        }
        if (seen_guids.contains(entry.guid) ||
            seen_paths.contains(entry.relative_path)) {
            continue;
        }
        seen_guids.insert(entry.guid);
        seen_paths.insert(entry.relative_path);
        loaded.push_back(std::move(entry));
    }

    std::sort(
        loaded.begin(), loaded.end(),
        [](const EditorAssetManifestEntry& lhs,
           const EditorAssetManifestEntry& rhs) {
            return lhs.relative_path < rhs.relative_path;
        });
    *entries = std::move(loaded);
    return true;
}

EditorAssetManifestEntry EntryFromAsset(
    const EditorAssetRecord& asset, std::string guid) {
    return EditorAssetManifestEntry{
        .guid = std::move(guid),
        .relative_path = asset.relative_path,
        .type = asset.type,
        .size_bytes = asset.size_bytes,
        .modified_time_seconds = asset.modified_time_seconds,
        .has_modified_time = asset.has_modified_time,
    };
}

}  // namespace

bool EditorAssetManifest::Load(
    const std::filesystem::path& path, std::string* error) {
    SaveSystem save_system({
        .current_schema_version = kAssetManifestSchemaVersion,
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

    std::vector<EditorAssetManifestEntry> loaded;
    std::string parse_error;
    if (!ManifestFromValue(result.payload, &loaded, &parse_error)) {
        if (error) {
            *error = std::move(parse_error);
        }
        return false;
    }
    entries_ = std::move(loaded);
    return true;
}

bool EditorAssetManifest::Save(
    const std::filesystem::path& path, std::string* error) const {
    SaveSystem save_system({
        .current_schema_version = kAssetManifestSchemaVersion,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveOperationResult result =
        save_system.Save(path, ManifestToValue(entries_));
    if (!result.success && error) {
        *error = std::move(result.error);
    }
    return result.success;
}

EditorAssetManifestReconcileResult EditorAssetManifest::Reconcile(
    std::span<const EditorAssetRecord> assets) {
    std::map<std::string, EditorAssetManifestEntry> existing_by_path;
    for (const EditorAssetManifestEntry& entry : entries_) {
        if (!entry.relative_path.empty() && !entry.guid.empty()) {
            existing_by_path[entry.relative_path] = entry;
        }
    }

    std::set<std::string> used_guids;
    std::vector<EditorAssetManifestEntry> reconciled;
    reconciled.reserve(assets.size());

    EditorAssetManifestReconcileResult result;
    for (const EditorAssetRecord& asset : assets) {
        if (asset.relative_path.empty()) {
            continue;
        }

        std::string guid;
        if (const auto existing = existing_by_path.find(asset.relative_path);
            existing != existing_by_path.end() &&
            !used_guids.contains(existing->second.guid)) {
            guid = existing->second.guid;
            ++result.retained;
        } else {
            guid = GenerateAssetGuid(asset.relative_path, used_guids);
            ++result.added;
        }
        used_guids.insert(guid);
        reconciled.push_back(EntryFromAsset(asset, std::move(guid)));
    }

    result.removed = entries_.size() >= result.retained ?
        entries_.size() - result.retained : 0;
    entries_ = std::move(reconciled);
    std::sort(
        entries_.begin(), entries_.end(),
        [](const EditorAssetManifestEntry& lhs,
           const EditorAssetManifestEntry& rhs) {
            return lhs.relative_path < rhs.relative_path;
        });
    return result;
}

const EditorAssetManifestEntry* EditorAssetManifest::FindByGuid(
    std::string_view guid) const {
    const auto it = std::find_if(
        entries_.begin(), entries_.end(),
        [guid](const EditorAssetManifestEntry& entry) {
            return entry.guid == guid;
        });
    return it == entries_.end() ? nullptr : &*it;
}

const EditorAssetManifestEntry* EditorAssetManifest::FindByPath(
    std::string_view relative_path) const {
    const auto it = std::find_if(
        entries_.begin(), entries_.end(),
        [relative_path](const EditorAssetManifestEntry& entry) {
            return entry.relative_path == relative_path;
        });
    return it == entries_.end() ? nullptr : &*it;
}

std::filesystem::path EditorAssetManifestPath(
    const std::filesystem::path& asset_root) {
    return asset_root / kAssetManifestFileName;
}

bool SyncEditorAssetManifest(
    const std::filesystem::path& asset_root,
    std::span<const EditorAssetRecord> assets,
    EditorAssetManifest* manifest,
    EditorAssetManifestSyncResult* result) {
    EditorAssetManifestSyncResult sync_result;
    if (!manifest) {
        sync_result.save_error = "Asset manifest output is null";
        if (result) {
            *result = std::move(sync_result);
        }
        return false;
    }

    EditorAssetManifest next_manifest;
    const std::filesystem::path manifest_path =
        EditorAssetManifestPath(asset_root);
    std::error_code exists_error;
    const bool manifest_exists =
        std::filesystem::exists(manifest_path, exists_error);
    if (exists_error) {
        sync_result.load_error =
            "Failed to inspect asset manifest: " +
            exists_error.message();
    } else if (manifest_exists) {
        std::string load_error;
        if (next_manifest.Load(manifest_path, &load_error)) {
            sync_result.loaded_existing = true;
        } else {
            sync_result.load_error = std::move(load_error);
            sync_result.regenerated_after_load_failure = true;
            next_manifest = EditorAssetManifest();
        }
    }

    sync_result.reconcile = next_manifest.Reconcile(assets);
    std::string save_error;
    sync_result.saved = next_manifest.Save(manifest_path, &save_error);
    if (!sync_result.saved) {
        sync_result.save_error = std::move(save_error);
    }

    *manifest = std::move(next_manifest);
    const bool success = sync_result.saved;
    if (result) {
        *result = std::move(sync_result);
    }
    return success;
}

}  // namespace leisure::editor
