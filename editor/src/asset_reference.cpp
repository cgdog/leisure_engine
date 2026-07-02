#include <leisure/editor/asset_reference.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace leisure::editor {
namespace {

std::string NormalizeAssetReferencePath(std::string_view path) {
    if (path.empty()) {
        return {};
    }
    return std::filesystem::path(std::string(path))
        .lexically_normal()
        .generic_string();
}

std::filesystem::path ResolveAssetReferencePath(
    const std::filesystem::path& asset_root,
    std::string_view relative_path) {
    std::filesystem::path path{std::string(relative_path)};
    if (!path.is_absolute()) {
        path = asset_root / path;
    }
    return path.lexically_normal();
}

std::string EntityReferenceLabel(const EditorEntity& entity) {
    if (!entity.name.empty()) {
        return entity.name;
    }
    return entity.id.empty() ? "Entity" : entity.id;
}

void AddReference(std::vector<EditorAssetReference>* references,
                  const std::filesystem::path& asset_root,
                  EditorAssetType type,
                  std::string_view path,
                  std::string source_label,
                  std::string usage_label) {
    if (!references || path.empty()) {
        return;
    }

    EditorAssetReference reference;
    reference.type = type;
    reference.relative_path = NormalizeAssetReferencePath(path);
    reference.absolute_path =
        ResolveAssetReferencePath(asset_root, reference.relative_path);
    reference.source_label = std::move(source_label);
    reference.usage_label = std::move(usage_label);

    std::error_code error;
    reference.exists =
        std::filesystem::is_regular_file(reference.absolute_path, error) &&
        !error;
    references->push_back(std::move(reference));
}

}  // namespace

std::vector<EditorAssetReference> CollectDocumentAssetReferences(
    const EditorDocument& document,
    const std::filesystem::path& asset_root) {
    std::vector<EditorAssetReference> references;

    const EditorEnvironmentData& environment = document.GetEnvironment();
    if (environment.enabled && !environment.path.empty()) {
        AddReference(
            &references, asset_root, EditorAssetType::Environment,
            environment.path, "Scene Environment", "Environment Map");
    }

    for (const EditorEntity& entity : document.GetEntities()) {
        if (!entity.has_mesh) {
            continue;
        }

        const std::string source_label = EntityReferenceLabel(entity);
        if (entity.mesh.kind == "gltf" && !entity.mesh.path.empty()) {
            AddReference(
                &references, asset_root, EditorAssetType::GLTF,
                entity.mesh.path, source_label, "glTF Model");
        }
        if (!entity.mesh.albedo_texture_path.empty()) {
            AddReference(
                &references, asset_root, EditorAssetType::Texture,
                entity.mesh.albedo_texture_path, source_label,
                "Albedo Texture");
        }
    }

    return references;
}

size_t CountMissingAssetReferences(
    const std::vector<EditorAssetReference>& references) {
    return static_cast<size_t>(std::count_if(
        references.begin(), references.end(),
        [](const EditorAssetReference& reference) {
            return !reference.exists;
        }));
}

}  // namespace leisure::editor
