#include <leisure/editor/asset_reference.h>

#include <algorithm>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <leisure/core/resource_path_resolver.h>
#include <leisure/editor/editor_material_asset.h>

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

std::string_view ResourceResolutionSourceLabel(
    ResourcePathResolutionSource source) {
    switch (source) {
        case ResourcePathResolutionSource::Empty:
            return "empty";
        case ResourcePathResolutionSource::Absolute:
            return "absolute";
        case ResourcePathResolutionSource::SearchPath:
            return "search path";
        case ResourcePathResolutionSource::WorkingDirectory:
            return "working directory";
        case ResourcePathResolutionSource::MissingSearchPath:
            return "missing under search path";
        case ResourcePathResolutionSource::MissingRelative:
            return "missing relative";
    }
    return "unknown";
}

bool IsAssetReferenceInsideAssetRoot(std::string_view normalized_path) {
    if (normalized_path.empty()) {
        return true;
    }

    const std::filesystem::path path{std::string(normalized_path)};
    if (path.is_absolute()) {
        return false;
    }
    for (const auto& part : path) {
        if (part == "..") {
            return false;
        }
    }
    return true;
}

ResourcePathResolver BuildAssetReferenceResolver(
    const std::filesystem::path& asset_root) {
    ResourcePathResolver resolver;
    if (!asset_root.empty()) {
        resolver.AddSearchPath(asset_root.string());
    }
    return resolver;
}

std::string BuildReferenceDiagnostic(
    std::string_view summary,
    const EditorAssetReference& reference) {
    std::ostringstream stream;
    stream << summary << " (resolved '"
           << reference.absolute_path.string() << "', source "
           << reference.resolution_source << ", exists "
           << (reference.exists ? "yes" : "no")
           << ", inside asset root "
           << (reference.inside_asset_root ? "yes" : "no");
    if (!reference.matched_asset_root.empty()) {
        stream << ", matched asset root '"
               << reference.matched_asset_root << "'";
    }
    if (reference.path_is_absolute) {
        stream << ", absolute reference yes";
    }
    if (reference.escaped_asset_root) {
        stream << ", escaped asset root yes";
    }
    stream << ")";
    return stream.str();
}

std::string EntityReferenceLabel(const EditorEntity& entity) {
    if (!entity.name.empty()) {
        return entity.name;
    }
    return entity.id.empty() ? "Entity" : entity.id;
}

EditorAssetReference BuildReference(
    const std::filesystem::path& asset_root,
    EditorAssetType type,
    std::string_view path,
    std::string source_label,
    EditorEntityId source_entity_id,
    std::string usage_label) {
    EditorAssetReference reference;
    reference.type = type;
    reference.relative_path = NormalizeAssetReferencePath(path);

    const ResourcePathResolver resolver =
        BuildAssetReferenceResolver(asset_root);
    const ResourcePathResolution resolution =
        resolver.ResolvePathWithDiagnostics(reference.relative_path);
    reference.absolute_path = resolution.resolved_path.empty()
                                  ? std::filesystem::path(reference.relative_path)
                                        .lexically_normal()
                                  : std::filesystem::path(resolution.resolved_path);
    reference.source_label = std::move(source_label);
    reference.source_entity_id = std::move(source_entity_id);
    reference.usage_label = std::move(usage_label);
    reference.resolution_source =
        std::string(ResourceResolutionSourceLabel(resolution.source));
    reference.matched_asset_root = resolution.matched_search_path;
    reference.path_is_absolute = resolution.input_absolute;
    if (!asset_root.empty()) {
        reference.inside_asset_root =
            !resolution.input_absolute && resolution.inside_search_path &&
            !resolution.escaped_search_path;
    } else {
        reference.inside_asset_root =
            IsAssetReferenceInsideAssetRoot(reference.relative_path);
    }
    reference.escaped_asset_root = resolution.escaped_search_path;

    std::error_code error;
    reference.exists =
        std::filesystem::is_regular_file(reference.absolute_path, error) &&
        !error;
    if (!reference.inside_asset_root) {
        reference.status = EditorAssetReferenceStatus::OutsideAssetRoot;
        reference.diagnostic = BuildReferenceDiagnostic(
            "Reference escapes asset root; store project asset paths "
            "relative to the asset root.",
            reference);
    } else if (reference.exists) {
        reference.status = EditorAssetReferenceStatus::Available;
        reference.diagnostic =
            BuildReferenceDiagnostic("Available", reference);
    } else {
        reference.status = EditorAssetReferenceStatus::Missing;
        reference.diagnostic =
            BuildReferenceDiagnostic("Missing file", reference);
    }
    return reference;
}

void AddReference(std::vector<EditorAssetReference>* references,
                  const std::filesystem::path& asset_root,
                  EditorAssetType type,
                  std::string_view path,
                  std::string source_label,
                  EditorEntityId source_entity_id,
                  std::string usage_label) {
    if (!references || path.empty()) {
        return;
    }

    references->push_back(
        BuildReference(asset_root, type, path, std::move(source_label),
                       std::move(source_entity_id),
                       std::move(usage_label)));
}

const EditorAssetRecord* FindAssetByRelativePath(
    const AssetDatabase& asset_database, std::string_view relative_path) {
    const std::string normalized = NormalizeAssetReferencePath(relative_path);
    const auto& assets = asset_database.GetAssets();
    const auto it = std::find_if(
        assets.begin(), assets.end(),
        [&normalized](const EditorAssetRecord& asset) {
            return asset.relative_path == normalized;
        });
    return it == assets.end() ? nullptr : &(*it);
}

void AnnotateReferenceWithDatabase(
    EditorAssetReference* reference,
    const AssetDatabase& asset_database) {
    if (!reference) {
        return;
    }

    const EditorAssetRecord* asset =
        FindAssetByRelativePath(asset_database, reference->relative_path);
    if (!asset) {
        reference->catalog_status =
            EditorAssetReferenceCatalogStatus::NotIndexed;
        reference->indexed_by_asset_database = false;
        reference->indexed_type = EditorAssetType::Unknown;
        if (!reference->inside_asset_root) {
            reference->catalog_diagnostic =
                "Not indexed because the reference is outside the asset root.";
        } else if (!reference->exists) {
            reference->catalog_diagnostic =
                "Not indexed because the referenced file is missing.";
        } else {
            reference->catalog_diagnostic =
                "File exists but is not in the current AssetDatabase scan; "
                "refresh assets or check supported extensions.";
        }
        return;
    }

    reference->indexed_by_asset_database = true;
    reference->indexed_type = asset->type;
    if (asset->type != reference->type) {
        reference->catalog_status =
            EditorAssetReferenceCatalogStatus::TypeMismatch;
        reference->catalog_diagnostic =
            "Indexed as " + AssetDatabase::TypeName(asset->type) +
            ", but this reference expects " +
            AssetDatabase::TypeName(reference->type) + ".";
        return;
    }

    reference->catalog_status = EditorAssetReferenceCatalogStatus::Indexed;
    reference->catalog_diagnostic = "Indexed in AssetDatabase";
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
            environment.path, "Scene Environment", {}, "Environment Map");
    }

    for (const EditorEntity& entity : document.GetEntities()) {
        if (!entity.has_mesh) {
            continue;
        }

        const std::string source_label = EntityReferenceLabel(entity);
        if (entity.mesh.kind == "gltf" && !entity.mesh.path.empty()) {
            AddReference(
                &references, asset_root, EditorAssetType::GLTF,
                entity.mesh.path, source_label, entity.id, "glTF Model");
        }
        if (!entity.mesh.material_asset_path.empty()) {
            AddReference(
                &references, asset_root, EditorAssetType::Material,
                entity.mesh.material_asset_path, source_label, entity.id,
                "Material Asset");
        }
        if (!entity.mesh.albedo_texture_path.empty()) {
            AddReference(
                &references, asset_root, EditorAssetType::Texture,
                entity.mesh.albedo_texture_path, source_label, entity.id,
                "Albedo Texture");
        }
    }

    return references;
}

std::vector<EditorAssetReference> ResolveDocumentAssetReferences(
    const EditorDocument& document,
    const AssetDatabase& asset_database) {
    std::vector<EditorAssetReference> references =
        CollectDocumentAssetReferences(document, asset_database.GetAssetRoot());
    AnnotateAssetReferencesWithDatabase(&references, asset_database);
    return references;
}

void AnnotateAssetReferencesWithDatabase(
    std::vector<EditorAssetReference>* references,
    const AssetDatabase& asset_database) {
    if (!references) {
        return;
    }
    for (EditorAssetReference& reference : *references) {
        AnnotateReferenceWithDatabase(&reference, asset_database);
    }
}

EditorAssetUsageSummary SummarizeAssetUsage(
    std::string_view relative_path,
    EditorAssetType type,
    const std::vector<EditorAssetReference>& references) {
    EditorAssetUsageSummary summary;
    summary.relative_path = NormalizeAssetReferencePath(relative_path);
    summary.type = type;

    for (const EditorAssetReference& reference : references) {
        if (reference.relative_path != summary.relative_path) {
            continue;
        }
        summary.references.push_back(reference);
        if (HasAssetReferenceIssue(reference)) {
            ++summary.issue_count;
        }
    }
    return summary;
}

bool AssetUsageMatchesFilter(
    const EditorAssetUsageSummary& usage,
    EditorAssetUsageFilter filter) {
    switch (filter) {
        case EditorAssetUsageFilter::All:
            return true;
        case EditorAssetUsageFilter::Used:
            return !usage.references.empty();
        case EditorAssetUsageFilter::Unused:
            return usage.references.empty();
        case EditorAssetUsageFilter::Issues:
            return usage.issue_count > 0;
    }
    return true;
}

std::vector<const EditorAssetRecord*> FilterAssetRecordsByUsage(
    const std::vector<const EditorAssetRecord*>& assets,
    const std::vector<EditorAssetReference>& references,
    EditorAssetUsageFilter filter) {
    if (filter == EditorAssetUsageFilter::All) {
        return assets;
    }

    std::vector<const EditorAssetRecord*> filtered;
    filtered.reserve(assets.size());
    for (const EditorAssetRecord* asset : assets) {
        if (!asset) {
            continue;
        }
        const EditorAssetUsageSummary usage =
            SummarizeAssetUsage(asset->relative_path, asset->type,
                                references);
        if (AssetUsageMatchesFilter(usage, filter)) {
            filtered.push_back(asset);
        }
    }
    return filtered;
}

bool AssetReferenceMatchesFilter(
    const EditorAssetReference& reference,
    EditorAssetReferenceFilter filter) {
    switch (filter) {
        case EditorAssetReferenceFilter::All:
            return true;
        case EditorAssetReferenceFilter::Issues:
            return HasAssetReferenceIssue(reference);
        case EditorAssetReferenceFilter::Missing:
            return reference.status == EditorAssetReferenceStatus::Missing;
        case EditorAssetReferenceFilter::OutsideAssetRoot:
            return reference.status ==
                   EditorAssetReferenceStatus::OutsideAssetRoot;
        case EditorAssetReferenceFilter::NotIndexed:
            return reference.catalog_status ==
                   EditorAssetReferenceCatalogStatus::NotIndexed;
        case EditorAssetReferenceFilter::TypeMismatch:
            return reference.catalog_status ==
                   EditorAssetReferenceCatalogStatus::TypeMismatch;
    }
    return true;
}

std::vector<const EditorAssetReference*> FilterAssetReferences(
    const std::vector<EditorAssetReference>& references,
    EditorAssetReferenceFilter filter) {
    std::vector<const EditorAssetReference*> filtered;
    filtered.reserve(references.size());
    for (const EditorAssetReference& reference : references) {
        if (AssetReferenceMatchesFilter(reference, filter)) {
            filtered.push_back(&reference);
        }
    }
    return filtered;
}

EditorAssetDependencyGraph BuildAssetDependencyGraph(
    const AssetDatabase& asset_database) {
    EditorAssetDependencyGraph graph;
    EditorMaterialAssetSerializer material_serializer;

    for (const EditorAssetRecord& asset : asset_database.GetAssets()) {
        if (asset.type != EditorAssetType::Material) {
            continue;
        }

        const EditorMaterialAssetLoadResult load_result =
            material_serializer.Load(asset.absolute_path);
        if (!load_result.success) {
            graph.diagnostics.push_back(EditorAssetDependencyDiagnostic{
                .source_path = asset.relative_path,
                .source_type = asset.type,
                .message =
                    load_result.error.empty() ?
                        "Failed to load material asset dependencies" :
                        "Failed to load material asset dependencies: " +
                            load_result.error,
            });
            continue;
        }

        if (load_result.material.albedo_texture_path.empty()) {
            continue;
        }

        EditorAssetReference target = BuildReference(
            asset_database.GetAssetRoot(), EditorAssetType::Texture,
            load_result.material.albedo_texture_path, asset.relative_path,
            {}, "Albedo Texture");
        AnnotateReferenceWithDatabase(&target, asset_database);
        graph.edges.push_back(EditorAssetDependencyEdge{
            .source_path = asset.relative_path,
            .source_type = asset.type,
            .target = std::move(target),
        });
    }

    return graph;
}

std::vector<const EditorAssetDependencyEdge*> FindAssetDependencies(
    const EditorAssetDependencyGraph& graph,
    std::string_view source_path) {
    const std::string normalized = NormalizeAssetReferencePath(source_path);
    std::vector<const EditorAssetDependencyEdge*> edges;
    for (const EditorAssetDependencyEdge& edge : graph.edges) {
        if (edge.source_path == normalized) {
            edges.push_back(&edge);
        }
    }
    return edges;
}

std::vector<const EditorAssetDependencyEdge*> FindAssetDependents(
    const EditorAssetDependencyGraph& graph,
    std::string_view target_path) {
    const std::string normalized = NormalizeAssetReferencePath(target_path);
    std::vector<const EditorAssetDependencyEdge*> edges;
    for (const EditorAssetDependencyEdge& edge : graph.edges) {
        if (edge.target.relative_path == normalized) {
            edges.push_back(&edge);
        }
    }
    return edges;
}

size_t CountAssetDependencyIssues(
    const EditorAssetDependencyGraph& graph) {
    size_t count = graph.diagnostics.size();
    for (const EditorAssetDependencyEdge& edge : graph.edges) {
        if (HasAssetReferenceIssue(edge.target)) {
            ++count;
        }
    }
    return count;
}

size_t CountMissingAssetReferences(
    const std::vector<EditorAssetReference>& references) {
    return static_cast<size_t>(std::count_if(
        references.begin(), references.end(),
        [](const EditorAssetReference& reference) {
            return reference.status == EditorAssetReferenceStatus::Missing;
        }));
}

size_t CountAssetReferenceIssues(
    const std::vector<EditorAssetReference>& references) {
    return static_cast<size_t>(std::count_if(
        references.begin(), references.end(),
        [](const EditorAssetReference& reference) {
            return HasAssetReferenceIssue(reference);
        }));
}

EditorAssetReferenceIssueSummary SummarizeAssetReferenceIssues(
    const std::vector<EditorAssetReference>& references) {
    EditorAssetReferenceIssueSummary summary;
    summary.total_count = references.size();

    for (const EditorAssetReference& reference : references) {
        if (HasAssetReferenceIssue(reference)) {
            ++summary.issue_count;
        }
        if (reference.status == EditorAssetReferenceStatus::Missing) {
            ++summary.missing_count;
        }
        if (reference.status ==
            EditorAssetReferenceStatus::OutsideAssetRoot) {
            ++summary.outside_asset_root_count;
        }
        if (reference.catalog_status ==
            EditorAssetReferenceCatalogStatus::NotIndexed) {
            ++summary.not_indexed_count;
        }
        if (reference.catalog_status ==
            EditorAssetReferenceCatalogStatus::TypeMismatch) {
            ++summary.type_mismatch_count;
        }
    }

    return summary;
}

bool HasAssetReferenceIssue(const EditorAssetReference& reference) {
    return reference.status != EditorAssetReferenceStatus::Available ||
           reference.catalog_status ==
               EditorAssetReferenceCatalogStatus::NotIndexed ||
           reference.catalog_status ==
               EditorAssetReferenceCatalogStatus::TypeMismatch;
}

bool IsBrokenAssetReference(const EditorAssetReference& reference) {
    return reference.status == EditorAssetReferenceStatus::Missing ||
           reference.status == EditorAssetReferenceStatus::OutsideAssetRoot;
}

std::string AssetReferenceSuggestion(
    const EditorAssetReference& reference) {
    if (reference.status == EditorAssetReferenceStatus::OutsideAssetRoot) {
        return "Move or copy the file under the asset root, then update "
               "the scene reference to a normalized relative path.";
    }
    if (reference.status == EditorAssetReferenceStatus::Missing) {
        return "Restore the missing file under the asset root, or update "
               "or clear the reference on the source entity.";
    }
    if (reference.catalog_status ==
        EditorAssetReferenceCatalogStatus::TypeMismatch) {
        return "Use a " + AssetDatabase::TypeName(reference.type) +
               " asset for this reference, or edit the component field; "
               "the indexed file is " +
               AssetDatabase::TypeName(reference.indexed_type) + ".";
    }
    if (reference.catalog_status ==
        EditorAssetReferenceCatalogStatus::NotIndexed) {
        return "Refresh Asset Browser; if the file is still absent, "
               "check the file extension and asset root.";
    }
    return {};
}

bool CanClearAssetReference(const EditorAssetReference& reference) {
    if (reference.type == EditorAssetType::Environment &&
        reference.usage_label == "Environment Map") {
        return true;
    }
    if (reference.type == EditorAssetType::Texture &&
        reference.usage_label == "Albedo Texture") {
        return !reference.source_entity_id.empty();
    }
    return reference.type == EditorAssetType::Material &&
           reference.usage_label == "Material Asset" &&
           !reference.source_entity_id.empty();
}

bool CanClearBrokenAssetReference(const EditorAssetReference& reference) {
    return IsBrokenAssetReference(reference) &&
           CanClearAssetReference(reference);
}

size_t CountClearableBrokenAssetReferences(
    const std::vector<EditorAssetReference>& references,
    EditorAssetReferenceFilter filter) {
    return static_cast<size_t>(std::count_if(
        references.begin(), references.end(),
        [filter](const EditorAssetReference& reference) {
            return CanClearBrokenAssetReference(reference) &&
                   AssetReferenceMatchesFilter(reference, filter);
        }));
}

std::string_view AssetReferenceClearLabel(
    const EditorAssetReference& reference) {
    if (reference.type == EditorAssetType::Environment &&
        reference.usage_label == "Environment Map") {
        return "Clear Environment Reference";
    }
    if (reference.type == EditorAssetType::Texture &&
        reference.usage_label == "Albedo Texture") {
        return "Clear Albedo Texture Reference";
    }
    if (reference.type == EditorAssetType::Material &&
        reference.usage_label == "Material Asset") {
        return "Clear Material Asset Reference";
    }
    return "Clear Reference";
}

std::string_view AssetReferenceStatusLabel(
    EditorAssetReferenceStatus status) {
    switch (status) {
        case EditorAssetReferenceStatus::Available:
            return "available";
        case EditorAssetReferenceStatus::Missing:
            return "missing";
        case EditorAssetReferenceStatus::OutsideAssetRoot:
            return "outside asset root";
    }
    return "missing";
}

std::string_view AssetReferenceCatalogStatusLabel(
    EditorAssetReferenceCatalogStatus status) {
    switch (status) {
        case EditorAssetReferenceCatalogStatus::Unknown:
            return "unknown";
        case EditorAssetReferenceCatalogStatus::Indexed:
            return "indexed";
        case EditorAssetReferenceCatalogStatus::NotIndexed:
            return "not indexed";
        case EditorAssetReferenceCatalogStatus::TypeMismatch:
            return "type mismatch";
    }
    return "unknown";
}

std::string_view AssetUsageFilterLabel(EditorAssetUsageFilter filter) {
    switch (filter) {
        case EditorAssetUsageFilter::All:
            return "All";
        case EditorAssetUsageFilter::Used:
            return "Used";
        case EditorAssetUsageFilter::Unused:
            return "Unused";
        case EditorAssetUsageFilter::Issues:
            return "Issues";
    }
    return "All";
}

std::string_view AssetReferenceFilterLabel(
    EditorAssetReferenceFilter filter) {
    switch (filter) {
        case EditorAssetReferenceFilter::All:
            return "All";
        case EditorAssetReferenceFilter::Issues:
            return "Issues";
        case EditorAssetReferenceFilter::Missing:
            return "Missing";
        case EditorAssetReferenceFilter::OutsideAssetRoot:
            return "Outside Root";
        case EditorAssetReferenceFilter::NotIndexed:
            return "Not Indexed";
        case EditorAssetReferenceFilter::TypeMismatch:
            return "Type Mismatch";
    }
    return "All";
}

}  // namespace leisure::editor
