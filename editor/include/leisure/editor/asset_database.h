#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace leisure::editor {

enum class EditorAssetType {
    Unknown,
    Scene,
    GLTF,
    Texture,
    Environment,
    Material,
    Shader,
    ShaderSource,
};

enum class EditorAssetSortMode {
    TypeThenPath,
    Path,
    ModifiedNewest,
    SizeLargest,
};

struct EditorAssetRecord {
    std::filesystem::path absolute_path;
    std::string relative_path;
    std::string directory;
    std::string filename;
    std::string extension;
    EditorAssetType type = EditorAssetType::Unknown;
    uintmax_t size_bytes = 0;
    int64_t modified_time_seconds = 0;
    bool has_modified_time = false;
};

class AssetDatabase {
public:
    bool Scan(const std::filesystem::path& asset_root,
              std::string* error = nullptr);

    const std::filesystem::path& GetAssetRoot() const {
        return asset_root_;
    }
    const std::vector<EditorAssetRecord>& GetAssets() const {
        return assets_;
    }
    const std::vector<std::string>& GetDirectories() const {
        return directories_;
    }

    std::vector<const EditorAssetRecord*> Filter(
        std::string_view search_text,
        EditorAssetType type = EditorAssetType::Unknown,
        std::string_view directory = {},
        bool include_subdirectories = true) const;

    static EditorAssetType ClassifyExtension(std::string extension);
    static std::string TypeName(EditorAssetType type);

private:
    std::filesystem::path asset_root_;
    std::vector<EditorAssetRecord> assets_;
    std::vector<std::string> directories_;
};

std::vector<const EditorAssetRecord*> SortAssetRecords(
    std::vector<const EditorAssetRecord*> assets,
    EditorAssetSortMode mode);

std::string_view EditorAssetSortModeLabel(EditorAssetSortMode mode);

}  // namespace leisure::editor
