#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <leisure/editor/asset_database.h>
#include <leisure/editor/editor_document.h>

namespace leisure::editor {

enum class EditorAssetReferenceStatus {
    Available,
    Missing,
    OutsideAssetRoot,
};

enum class EditorAssetReferenceCatalogStatus {
    Unknown,
    Indexed,
    NotIndexed,
    TypeMismatch,
};

struct EditorAssetReference {
    EditorAssetType type = EditorAssetType::Unknown;
    EditorAssetReferenceStatus status =
        EditorAssetReferenceStatus::Missing;
    EditorAssetReferenceCatalogStatus catalog_status =
        EditorAssetReferenceCatalogStatus::Unknown;
    std::string relative_path;
    std::filesystem::path absolute_path;
    std::string source_label;
    EditorEntityId source_entity_id;
    std::string usage_label;
    std::string diagnostic;
    std::string catalog_diagnostic;
    std::string resolution_source;
    std::string matched_asset_root;
    bool exists = false;
    bool inside_asset_root = true;
    bool escaped_asset_root = false;
    bool path_is_absolute = false;
    bool indexed_by_asset_database = false;
    EditorAssetType indexed_type = EditorAssetType::Unknown;
};

struct EditorAssetUsageSummary {
    std::string relative_path;
    EditorAssetType type = EditorAssetType::Unknown;
    std::vector<EditorAssetReference> references;
    size_t issue_count = 0;
};

struct EditorAssetReferenceIssueSummary {
    size_t total_count = 0;
    size_t issue_count = 0;
    size_t missing_count = 0;
    size_t outside_asset_root_count = 0;
    size_t not_indexed_count = 0;
    size_t type_mismatch_count = 0;
};

struct EditorAssetDependencyEdge {
    std::string source_path;
    EditorAssetType source_type = EditorAssetType::Unknown;
    EditorAssetReference target;
};

struct EditorAssetDependencyDiagnostic {
    std::string source_path;
    EditorAssetType source_type = EditorAssetType::Unknown;
    std::string message;
};

struct EditorAssetDependencyGraph {
    std::vector<EditorAssetDependencyEdge> edges;
    std::vector<EditorAssetDependencyDiagnostic> diagnostics;
};

enum class EditorAssetUsageFilter {
    All,
    Used,
    Unused,
    Issues,
};

enum class EditorAssetReferenceFilter {
    All,
    Issues,
    Missing,
    OutsideAssetRoot,
    NotIndexed,
    TypeMismatch,
};

std::vector<EditorAssetReference> CollectDocumentAssetReferences(
    const EditorDocument& document,
    const std::filesystem::path& asset_root);
std::vector<EditorAssetReference> ResolveDocumentAssetReferences(
    const EditorDocument& document,
    const AssetDatabase& asset_database);
void AnnotateAssetReferencesWithDatabase(
    std::vector<EditorAssetReference>* references,
    const AssetDatabase& asset_database);
EditorAssetUsageSummary SummarizeAssetUsage(
    std::string_view relative_path,
    EditorAssetType type,
    const std::vector<EditorAssetReference>& references);
bool AssetUsageMatchesFilter(
    const EditorAssetUsageSummary& usage,
    EditorAssetUsageFilter filter);
std::vector<const EditorAssetRecord*> FilterAssetRecordsByUsage(
    const std::vector<const EditorAssetRecord*>& assets,
    const std::vector<EditorAssetReference>& references,
    EditorAssetUsageFilter filter);
bool AssetReferenceMatchesFilter(
    const EditorAssetReference& reference,
    EditorAssetReferenceFilter filter);
std::vector<const EditorAssetReference*> FilterAssetReferences(
    const std::vector<EditorAssetReference>& references,
    EditorAssetReferenceFilter filter);

EditorAssetDependencyGraph BuildAssetDependencyGraph(
    const AssetDatabase& asset_database);
std::vector<const EditorAssetDependencyEdge*> FindAssetDependencies(
    const EditorAssetDependencyGraph& graph,
    std::string_view source_path);
std::vector<const EditorAssetDependencyEdge*> FindAssetDependents(
    const EditorAssetDependencyGraph& graph,
    std::string_view target_path);
size_t CountAssetDependencyIssues(
    const EditorAssetDependencyGraph& graph);

size_t CountMissingAssetReferences(
    const std::vector<EditorAssetReference>& references);
size_t CountAssetReferenceIssues(
    const std::vector<EditorAssetReference>& references);
EditorAssetReferenceIssueSummary SummarizeAssetReferenceIssues(
    const std::vector<EditorAssetReference>& references);
bool HasAssetReferenceIssue(const EditorAssetReference& reference);
bool IsBrokenAssetReference(const EditorAssetReference& reference);
std::string AssetReferenceSuggestion(
    const EditorAssetReference& reference);
bool CanClearAssetReference(const EditorAssetReference& reference);
bool CanClearBrokenAssetReference(const EditorAssetReference& reference);
size_t CountClearableBrokenAssetReferences(
    const std::vector<EditorAssetReference>& references,
    EditorAssetReferenceFilter filter);
std::string_view AssetReferenceClearLabel(
    const EditorAssetReference& reference);
std::string_view AssetReferenceStatusLabel(
    EditorAssetReferenceStatus status);
std::string_view AssetReferenceCatalogStatusLabel(
    EditorAssetReferenceCatalogStatus status);
std::string_view AssetUsageFilterLabel(EditorAssetUsageFilter filter);
std::string_view AssetReferenceFilterLabel(
    EditorAssetReferenceFilter filter);

}  // namespace leisure::editor
