#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <leisure/editor/asset_database.h>
#include <leisure/editor/editor_document.h>

namespace leisure::editor {

struct EditorAssetReference {
    EditorAssetType type = EditorAssetType::Unknown;
    std::string relative_path;
    std::filesystem::path absolute_path;
    std::string source_label;
    std::string usage_label;
    bool exists = false;
};

std::vector<EditorAssetReference> CollectDocumentAssetReferences(
    const EditorDocument& document,
    const std::filesystem::path& asset_root);

size_t CountMissingAssetReferences(
    const std::vector<EditorAssetReference>& references);

}  // namespace leisure::editor
