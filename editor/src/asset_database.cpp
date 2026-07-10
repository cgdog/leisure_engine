#include <leisure/editor/asset_database.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <system_error>
#include <utility>

namespace leisure::editor {
namespace {

std::string ToLower(std::string value) {
    std::transform(
        value.begin(), value.end(), value.begin(),
        [](unsigned char character) {
            return static_cast<char>(std::tolower(character));
        });
    return value;
}

std::string NormalizeRelativePath(std::filesystem::path path) {
    path = path.lexically_normal();
    return path.generic_string();
}

bool ContainsCaseInsensitive(
    std::string_view haystack, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    return ToLower(std::string(haystack)).find(
        ToLower(std::string(needle))) != std::string::npos;
}

void AddDirectoryWithParents(
    std::string directory, std::vector<std::string>* directories) {
    if (!directories || directory.empty()) {
        return;
    }

    std::filesystem::path path(directory);
    std::filesystem::path current;
    for (const auto& part : path) {
        current /= part;
        const std::string normalized = NormalizeRelativePath(current);
        if (normalized.empty()) {
            continue;
        }
        directories->push_back(normalized);
    }
}

bool DirectoryMatches(std::string_view asset_directory,
                      std::string_view selected_directory,
                      bool include_subdirectories) {
    if (selected_directory.empty()) {
        return true;
    }
    if (asset_directory == selected_directory) {
        return true;
    }
    if (!include_subdirectories) {
        return false;
    }
    if (asset_directory.size() <= selected_directory.size() ||
        asset_directory.substr(0, selected_directory.size()) !=
            selected_directory) {
        return false;
    }
    return asset_directory[selected_directory.size()] == '/';
}

bool AssetPathLess(const EditorAssetRecord* lhs,
                   const EditorAssetRecord* rhs) {
    if (!lhs || !rhs) {
        return lhs != nullptr;
    }
    if (lhs->relative_path != rhs->relative_path) {
        return lhs->relative_path < rhs->relative_path;
    }
    return static_cast<int>(lhs->type) < static_cast<int>(rhs->type);
}

bool AssetTypeThenPathLess(const EditorAssetRecord* lhs,
                           const EditorAssetRecord* rhs) {
    if (!lhs || !rhs) {
        return lhs != nullptr;
    }
    if (lhs->type != rhs->type) {
        return static_cast<int>(lhs->type) < static_cast<int>(rhs->type);
    }
    return lhs->relative_path < rhs->relative_path;
}

bool AssetModifiedNewestLess(const EditorAssetRecord* lhs,
                             const EditorAssetRecord* rhs) {
    if (!lhs || !rhs) {
        return lhs != nullptr;
    }
    if (lhs->has_modified_time != rhs->has_modified_time) {
        return lhs->has_modified_time;
    }
    if (lhs->has_modified_time &&
        lhs->modified_time_seconds != rhs->modified_time_seconds) {
        return lhs->modified_time_seconds > rhs->modified_time_seconds;
    }
    return AssetPathLess(lhs, rhs);
}

bool AssetSizeLargestLess(const EditorAssetRecord* lhs,
                          const EditorAssetRecord* rhs) {
    if (!lhs || !rhs) {
        return lhs != nullptr;
    }
    if (lhs->size_bytes != rhs->size_bytes) {
        return lhs->size_bytes > rhs->size_bytes;
    }
    return AssetPathLess(lhs, rhs);
}

}  // namespace

bool AssetDatabase::Scan(
    const std::filesystem::path& asset_root, std::string* error) {
    assets_.clear();
    directories_.clear();
    asset_root_ = asset_root;

    std::error_code fs_error;
    if (!std::filesystem::exists(asset_root_, fs_error)) {
        return true;
    }
    if (fs_error || !std::filesystem::is_directory(asset_root_, fs_error)) {
        if (error) {
            *error = fs_error ? fs_error.message() :
                "Asset root is not a directory";
        }
        return false;
    }

    for (std::filesystem::recursive_directory_iterator it(
             asset_root_, std::filesystem::directory_options::skip_permission_denied,
             fs_error);
         !fs_error && it != std::filesystem::recursive_directory_iterator();
         it.increment(fs_error)) {
        if (!it->is_regular_file(fs_error)) {
            continue;
        }

        const std::filesystem::path absolute_path = it->path();
        const std::string extension =
            ToLower(absolute_path.extension().string());
        const EditorAssetType type = ClassifyExtension(extension);
        if (type == EditorAssetType::Unknown) {
            continue;
        }

        EditorAssetRecord record;
        record.absolute_path = absolute_path;
        record.relative_path = NormalizeRelativePath(
            std::filesystem::relative(absolute_path, asset_root_, fs_error));
        if (fs_error) {
            record.relative_path = absolute_path.filename().generic_string();
            fs_error.clear();
        }
        record.directory = NormalizeRelativePath(
            std::filesystem::path(record.relative_path).parent_path());
        record.filename = absolute_path.filename().string();
        record.extension = extension;
        record.type = type;
        record.size_bytes = std::filesystem::file_size(
            absolute_path, fs_error);
        if (fs_error) {
            record.size_bytes = 0;
            fs_error.clear();
        }
        const std::filesystem::file_time_type modified_time =
            std::filesystem::last_write_time(absolute_path, fs_error);
        if (!fs_error) {
            const auto file_clock_delta =
                modified_time - std::filesystem::file_time_type::clock::now();
            const auto system_modified_time =
                std::chrono::system_clock::now() +
                std::chrono::duration_cast<
                    std::chrono::system_clock::duration>(file_clock_delta);
            record.modified_time_seconds =
                std::chrono::duration_cast<std::chrono::seconds>(
                    system_modified_time.time_since_epoch()).count();
            record.has_modified_time = true;
        } else {
            record.modified_time_seconds = 0;
            record.has_modified_time = false;
            fs_error.clear();
        }
        AddDirectoryWithParents(record.directory, &directories_);
        assets_.push_back(std::move(record));
    }

    if (fs_error) {
        if (error) {
            *error = fs_error.message();
        }
        return false;
    }

    std::sort(
        assets_.begin(), assets_.end(),
        [](const EditorAssetRecord& lhs, const EditorAssetRecord& rhs) {
            if (lhs.type != rhs.type) {
                return static_cast<int>(lhs.type) <
                       static_cast<int>(rhs.type);
            }
            return lhs.relative_path < rhs.relative_path;
        });
    std::sort(directories_.begin(), directories_.end());
    directories_.erase(
        std::unique(directories_.begin(), directories_.end()),
        directories_.end());
    return true;
}

std::vector<const EditorAssetRecord*> AssetDatabase::Filter(
    std::string_view search_text, EditorAssetType type,
    std::string_view directory, bool include_subdirectories) const {
    std::vector<const EditorAssetRecord*> results;
    for (const EditorAssetRecord& asset : assets_) {
        if (type != EditorAssetType::Unknown && asset.type != type) {
            continue;
        }
        if (!DirectoryMatches(
                asset.directory, directory, include_subdirectories)) {
            continue;
        }
        if (!ContainsCaseInsensitive(asset.relative_path, search_text) &&
            !ContainsCaseInsensitive(asset.filename, search_text)) {
            continue;
        }
        results.push_back(&asset);
    }
    return results;
}

EditorAssetType AssetDatabase::ClassifyExtension(std::string extension) {
    extension = ToLower(std::move(extension));
    if (extension == ".lescene") {
        return EditorAssetType::Scene;
    }
    if (extension == ".gltf" || extension == ".glb") {
        return EditorAssetType::GLTF;
    }
    if (extension == ".png" || extension == ".jpg" ||
        extension == ".jpeg" || extension == ".ktx2") {
        return EditorAssetType::Texture;
    }
    if (extension == ".hdr" || extension == ".exr") {
        return EditorAssetType::Environment;
    }
    if (extension == ".lematerial") {
        return EditorAssetType::Material;
    }
    if (extension == ".leshader") {
        return EditorAssetType::Shader;
    }
    if (extension == ".slang") {
        return EditorAssetType::ShaderSource;
    }
    return EditorAssetType::Unknown;
}

std::string AssetDatabase::TypeName(EditorAssetType type) {
    switch (type) {
        case EditorAssetType::Scene:
            return "Scene";
        case EditorAssetType::GLTF:
            return "glTF";
        case EditorAssetType::Texture:
            return "Texture";
        case EditorAssetType::Environment:
            return "Environment";
        case EditorAssetType::Material:
            return "Material";
        case EditorAssetType::Shader:
            return "Shader";
        case EditorAssetType::ShaderSource:
            return "Shader Source";
        case EditorAssetType::Unknown:
        default:
            return "Unknown";
    }
}

std::vector<const EditorAssetRecord*> SortAssetRecords(
    std::vector<const EditorAssetRecord*> assets,
    EditorAssetSortMode mode) {
    switch (mode) {
        case EditorAssetSortMode::Path:
            std::sort(assets.begin(), assets.end(), AssetPathLess);
            break;
        case EditorAssetSortMode::ModifiedNewest:
            std::sort(assets.begin(), assets.end(), AssetModifiedNewestLess);
            break;
        case EditorAssetSortMode::SizeLargest:
            std::sort(assets.begin(), assets.end(), AssetSizeLargestLess);
            break;
        case EditorAssetSortMode::TypeThenPath:
        default:
            std::sort(assets.begin(), assets.end(), AssetTypeThenPathLess);
            break;
    }
    return assets;
}

std::string_view EditorAssetSortModeLabel(EditorAssetSortMode mode) {
    switch (mode) {
        case EditorAssetSortMode::TypeThenPath:
            return "Type/Path";
        case EditorAssetSortMode::Path:
            return "Path";
        case EditorAssetSortMode::ModifiedNewest:
            return "Newest";
        case EditorAssetSortMode::SizeLargest:
            return "Largest";
    }
    return "Type/Path";
}

}  // namespace leisure::editor
