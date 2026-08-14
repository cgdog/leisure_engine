#include <leisure/editor/asset_reference.h>
#include <leisure/editor/editor_material_asset.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace leisure::editor {
namespace {

std::filesystem::path MakeTestDirectory(std::string name) {
    const auto stamp =
        std::chrono::steady_clock::now().time_since_epoch().count();
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("leisure_editor_" + name + "_" + std::to_string(stamp));
    std::filesystem::create_directories(path);
    std::error_code error;
    std::filesystem::path normalized =
        std::filesystem::weakly_canonical(path, error);
    return error ? path.lexically_normal() : normalized.lexically_normal();
}

void WriteFile(const std::filesystem::path& path) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    file << "asset";
}

EditorDocument EmptyDocument() {
    EditorDocument document = EditorDocument::CreateDefault();
    document.GetEntities().clear();
    document.SetEnvironment({});
    document.SetDirty(false);
    return document;
}

std::vector<std::string> ReferencePaths(
    const std::vector<EditorAssetReference>& references) {
    std::vector<std::string> paths;
    for (const EditorAssetReference& reference : references) {
        paths.push_back(reference.relative_path);
    }
    return paths;
}

std::vector<std::string> ReferencePointerPaths(
    const std::vector<const EditorAssetReference*>& references) {
    std::vector<std::string> paths;
    for (const EditorAssetReference* reference : references) {
        if (reference) {
            paths.push_back(reference->relative_path);
        }
    }
    return paths;
}

std::vector<std::string> AssetPaths(
    const std::vector<const EditorAssetRecord*>& assets) {
    std::vector<std::string> paths;
    for (const EditorAssetRecord* asset : assets) {
        if (asset) {
            paths.push_back(asset->relative_path);
        }
    }
    std::sort(paths.begin(), paths.end());
    return paths;
}

}  // namespace

TEST(AssetReferenceTest, CollectsDocumentReferencesAndMissingStatus) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_references");
    WriteFile(root / "models/Hero.glb");
    WriteFile(root / "env/studio.hdr");
    WriteFile(root / "materials/Hero.lematerial");

    EditorDocument document = EmptyDocument();
    EditorEnvironmentData environment;
    environment.enabled = true;
    environment.path = "env/studio.hdr";
    document.SetEnvironment(environment);

    EditorEntity& model = document.CreateEntity("Hero");
    model.has_mesh = true;
    model.mesh.kind = "gltf";
    model.mesh.path = "./models/../models/Hero.glb";
    model.mesh.material_asset_path = "materials/Hero.lematerial";
    model.mesh.albedo_texture_path = "textures/missing.png";

    const std::vector<EditorAssetReference> references =
        CollectDocumentAssetReferences(document, root);

    ASSERT_EQ(references.size(), 4u);
    EXPECT_EQ(
        ReferencePaths(references),
        std::vector<std::string>({
            "env/studio.hdr",
            "models/Hero.glb",
            "materials/Hero.lematerial",
            "textures/missing.png",
        }));
    EXPECT_EQ(references[0].type, EditorAssetType::Environment);
    EXPECT_EQ(references[0].source_label, "Scene Environment");
    EXPECT_TRUE(references[0].source_entity_id.empty());
    EXPECT_EQ(references[0].usage_label, "Environment Map");
    EXPECT_EQ(references[0].status, EditorAssetReferenceStatus::Available);
    EXPECT_EQ(
        AssetReferenceStatusLabel(references[0].status), "available");
    EXPECT_NE(references[0].diagnostic.find("Available"),
              std::string::npos);
    EXPECT_EQ(references[0].resolution_source, "game mount");
    EXPECT_EQ(references[0].matched_asset_root, root.string());
    EXPECT_TRUE(references[0].inside_asset_root);
    EXPECT_TRUE(references[0].exists);
    EXPECT_TRUE(AssetReferenceSuggestion(references[0]).empty());
    EXPECT_TRUE(CanClearAssetReference(references[0]));
    EXPECT_EQ(AssetReferenceClearLabel(references[0]),
              "Clear Environment Reference");
    EXPECT_EQ(references[1].type, EditorAssetType::GLTF);
    EXPECT_EQ(references[1].source_label, "Hero");
    EXPECT_EQ(references[1].source_entity_id, model.id);
    EXPECT_EQ(references[1].usage_label, "glTF Model");
    EXPECT_EQ(references[1].status, EditorAssetReferenceStatus::Available);
    EXPECT_EQ(references[1].resolution_source, "game mount");
    EXPECT_EQ(references[1].matched_asset_root, root.string());
    EXPECT_TRUE(references[1].inside_asset_root);
    EXPECT_TRUE(references[1].exists);
    EXPECT_FALSE(CanClearAssetReference(references[1]));
    EXPECT_EQ(references[2].type, EditorAssetType::Material);
    EXPECT_EQ(references[2].source_label, "Hero");
    EXPECT_EQ(references[2].source_entity_id, model.id);
    EXPECT_EQ(references[2].usage_label, "Material Asset");
    EXPECT_EQ(references[2].status, EditorAssetReferenceStatus::Available);
    EXPECT_EQ(references[2].resolution_source, "game mount");
    EXPECT_EQ(references[2].matched_asset_root, root.string());
    EXPECT_TRUE(references[2].inside_asset_root);
    EXPECT_TRUE(references[2].exists);
    EXPECT_TRUE(CanClearAssetReference(references[2]));
    EXPECT_EQ(AssetReferenceClearLabel(references[2]),
              "Clear Material Asset Reference");
    EXPECT_EQ(references[3].type, EditorAssetType::Texture);
    EXPECT_EQ(references[3].source_label, "Hero");
    EXPECT_EQ(references[3].source_entity_id, model.id);
    EXPECT_EQ(references[3].usage_label, "Albedo Texture");
    EXPECT_EQ(references[3].status, EditorAssetReferenceStatus::Missing);
    EXPECT_EQ(
        AssetReferenceStatusLabel(references[3].status), "missing");
    EXPECT_NE(references[3].diagnostic.find("Missing file"),
              std::string::npos);
    EXPECT_EQ(references[3].resolution_source, "game mount");
    EXPECT_EQ(references[3].matched_asset_root, root.string());
    EXPECT_NE(references[3].diagnostic.find("inside asset root yes"),
              std::string::npos);
    EXPECT_TRUE(references[3].inside_asset_root);
    EXPECT_FALSE(references[3].exists);
    EXPECT_EQ(CountMissingAssetReferences(references), 1u);
    EXPECT_EQ(CountAssetReferenceIssues(references), 1u);
    const EditorAssetReferenceIssueSummary issue_summary =
        SummarizeAssetReferenceIssues(references);
    EXPECT_EQ(issue_summary.total_count, 4u);
    EXPECT_EQ(issue_summary.issue_count, 1u);
    EXPECT_EQ(issue_summary.missing_count, 1u);
    EXPECT_EQ(issue_summary.outside_asset_root_count, 0u);
    EXPECT_EQ(issue_summary.not_indexed_count, 0u);
    EXPECT_EQ(issue_summary.type_mismatch_count, 0u);
    EXPECT_NE(AssetReferenceSuggestion(references[3]).find("Restore"),
              std::string::npos);
    EXPECT_TRUE(CanClearAssetReference(references[3]));
    EXPECT_EQ(AssetReferenceClearLabel(references[3]),
              "Clear Albedo Texture Reference");
    EXPECT_EQ(AssetReferenceFilterLabel(
                  EditorAssetReferenceFilter::TypeMismatch),
              "Type Mismatch");
    EXPECT_TRUE(AssetReferenceMatchesFilter(
        references[3], EditorAssetReferenceFilter::Issues));
    EXPECT_FALSE(IsBrokenAssetReference(references[0]));
    EXPECT_FALSE(CanClearBrokenAssetReference(references[0]));
    EXPECT_TRUE(IsBrokenAssetReference(references[3]));
    EXPECT_TRUE(CanClearBrokenAssetReference(references[3]));
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::All),
              1u);
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::Missing),
              1u);
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::OutsideAssetRoot),
              0u);
    EXPECT_EQ(
        ReferencePointerPaths(FilterAssetReferences(
            references, EditorAssetReferenceFilter::Missing)),
        std::vector<std::string>({
            "textures/missing.png",
        }));
    EXPECT_EQ(
        ReferencePointerPaths(FilterAssetReferences(
            references, EditorAssetReferenceFilter::Issues)),
        std::vector<std::string>({
            "textures/missing.png",
        }));

    std::filesystem::remove_all(root);
}

TEST(AssetReferenceTest, ResolvesReferencesAgainstAssetDatabase) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_references_database");
    WriteFile(root / "models/Hero.glb");
    WriteFile(root / "materials/Hero.lematerial");
    WriteFile(root / "textures/Hero.png");
    WriteFile(root / "textures/Unused.png");
    WriteFile(root / "env/studio.hdr");

    AssetDatabase database;
    ASSERT_TRUE(database.Scan(root));

    EditorDocument document = EmptyDocument();
    EditorEnvironmentData environment;
    environment.enabled = true;
    environment.path = "env/studio.hdr";
    document.SetEnvironment(environment);

    EditorEntity& model = document.CreateEntity("Hero");
    model.has_mesh = true;
    model.mesh.kind = "gltf";
    model.mesh.path = "models/Hero.glb";
    model.mesh.material_asset_path = "materials/Hero.lematerial";
    model.mesh.albedo_texture_path = "textures/Hero.png";

    const std::vector<EditorAssetReference> references =
        ResolveDocumentAssetReferences(document, database);

    ASSERT_EQ(references.size(), 4u);
    for (const EditorAssetReference& reference : references) {
        EXPECT_EQ(reference.status, EditorAssetReferenceStatus::Available);
        EXPECT_EQ(reference.catalog_status,
                  EditorAssetReferenceCatalogStatus::Indexed);
        EXPECT_TRUE(reference.indexed_by_asset_database);
        EXPECT_EQ(reference.indexed_type, reference.type);
        EXPECT_EQ(reference.catalog_diagnostic, "Indexed in AssetDatabase");
    }
    EXPECT_EQ(CountAssetReferenceIssues(references), 0u);

    const EditorAssetUsageSummary model_usage =
        SummarizeAssetUsage("models/Hero.glb", EditorAssetType::GLTF,
                            references);
    EXPECT_EQ(model_usage.relative_path, "models/Hero.glb");
    EXPECT_EQ(model_usage.type, EditorAssetType::GLTF);
    ASSERT_EQ(model_usage.references.size(), 1u);
    EXPECT_EQ(model_usage.issue_count, 0u);
    EXPECT_EQ(model_usage.references[0].source_label, "Hero");
    EXPECT_EQ(model_usage.references[0].source_entity_id, model.id);
    EXPECT_EQ(model_usage.references[0].usage_label, "glTF Model");

    const EditorAssetUsageSummary material_usage =
        SummarizeAssetUsage("materials/Hero.lematerial",
                            EditorAssetType::Material, references);
    EXPECT_EQ(material_usage.relative_path, "materials/Hero.lematerial");
    EXPECT_EQ(material_usage.type, EditorAssetType::Material);
    ASSERT_EQ(material_usage.references.size(), 1u);
    EXPECT_EQ(material_usage.issue_count, 0u);
    EXPECT_EQ(material_usage.references[0].source_label, "Hero");
    EXPECT_EQ(material_usage.references[0].source_entity_id, model.id);
    EXPECT_EQ(material_usage.references[0].usage_label, "Material Asset");

    const EditorAssetUsageSummary unused_usage =
        SummarizeAssetUsage("textures/Unused.png", EditorAssetType::Texture,
                            references);
    EXPECT_TRUE(unused_usage.references.empty());
    EXPECT_EQ(unused_usage.issue_count, 0u);
    EXPECT_TRUE(AssetUsageMatchesFilter(model_usage,
                                        EditorAssetUsageFilter::Used));
    EXPECT_TRUE(AssetUsageMatchesFilter(unused_usage,
                                        EditorAssetUsageFilter::Unused));
    EXPECT_FALSE(AssetUsageMatchesFilter(unused_usage,
                                         EditorAssetUsageFilter::Issues));
    EXPECT_EQ(AssetUsageFilterLabel(EditorAssetUsageFilter::Issues),
              "Issues");

    const std::vector<const EditorAssetRecord*> scanned_assets =
        database.Filter("", EditorAssetType::Unknown);
    EXPECT_EQ(
        AssetPaths(FilterAssetRecordsByUsage(
            scanned_assets, references, EditorAssetUsageFilter::All)),
        std::vector<std::string>({
            "env/studio.hdr",
            "materials/Hero.lematerial",
            "models/Hero.glb",
            "textures/Hero.png",
            "textures/Unused.png",
        }));
    EXPECT_EQ(
        AssetPaths(FilterAssetRecordsByUsage(
            scanned_assets, references, EditorAssetUsageFilter::Used)),
        std::vector<std::string>({
            "env/studio.hdr",
            "materials/Hero.lematerial",
            "models/Hero.glb",
            "textures/Hero.png",
        }));
    EXPECT_EQ(
        AssetPaths(FilterAssetRecordsByUsage(
            scanned_assets, references, EditorAssetUsageFilter::Unused)),
        std::vector<std::string>({
            "textures/Unused.png",
        }));
    EXPECT_TRUE(FilterAssetRecordsByUsage(
                    scanned_assets, references,
                    EditorAssetUsageFilter::Issues)
                    .empty());

    std::filesystem::remove_all(root);
}

TEST(AssetReferenceTest, BuildsMaterialTextureDependencyGraph) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_dependency_graph");
    WriteFile(root / "textures/Paint.png");

    EditorMaterialAsset material;
    material.name = "Paint";
    material.albedo_texture_path = "textures/Paint.png";
    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetSaveResult save_result =
        serializer.Save(root / "materials/Paint.lematerial", material);
    ASSERT_TRUE(save_result.success) << save_result.error;

    AssetDatabase database;
    ASSERT_TRUE(database.Scan(root));

    const EditorAssetDependencyGraph graph =
        BuildAssetDependencyGraph(database);
    EXPECT_TRUE(graph.diagnostics.empty());
    ASSERT_EQ(graph.edges.size(), 1u);

    const EditorAssetDependencyEdge& edge = graph.edges[0];
    EXPECT_EQ(edge.source_path, "materials/Paint.lematerial");
    EXPECT_EQ(edge.source_type, EditorAssetType::Material);
    EXPECT_EQ(edge.target.relative_path, "textures/Paint.png");
    EXPECT_EQ(edge.target.type, EditorAssetType::Texture);
    EXPECT_EQ(edge.target.usage_label, "Albedo Texture");
    EXPECT_EQ(edge.target.source_label, "materials/Paint.lematerial");
    EXPECT_EQ(edge.target.status, EditorAssetReferenceStatus::Available);
    EXPECT_EQ(edge.target.catalog_status,
              EditorAssetReferenceCatalogStatus::Indexed);
    EXPECT_EQ(CountAssetDependencyIssues(graph), 0u);

    const std::vector<const EditorAssetDependencyEdge*> dependencies =
        FindAssetDependencies(graph, "materials/./Paint.lematerial");
    ASSERT_EQ(dependencies.size(), 1u);
    EXPECT_EQ(dependencies[0], &edge);

    const std::vector<const EditorAssetDependencyEdge*> dependents =
        FindAssetDependents(graph, "textures/./Paint.png");
    ASSERT_EQ(dependents.size(), 1u);
    EXPECT_EQ(dependents[0], &edge);

    std::filesystem::remove_all(root);
}

TEST(AssetReferenceTest, DependencyGraphReportsMissingMaterialTexture) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_dependency_graph_missing");

    EditorMaterialAsset material;
    material.name = "Paint";
    material.albedo_texture_path = "textures/Missing.png";
    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetSaveResult save_result =
        serializer.Save(root / "materials/Paint.lematerial", material);
    ASSERT_TRUE(save_result.success) << save_result.error;

    AssetDatabase database;
    ASSERT_TRUE(database.Scan(root));

    const EditorAssetDependencyGraph graph =
        BuildAssetDependencyGraph(database);
    EXPECT_TRUE(graph.diagnostics.empty());
    ASSERT_EQ(graph.edges.size(), 1u);

    const EditorAssetDependencyEdge& edge = graph.edges[0];
    EXPECT_EQ(edge.target.relative_path, "textures/Missing.png");
    EXPECT_EQ(edge.target.status, EditorAssetReferenceStatus::Missing);
    EXPECT_EQ(edge.target.catalog_status,
              EditorAssetReferenceCatalogStatus::NotIndexed);
    EXPECT_TRUE(HasAssetReferenceIssue(edge.target));
    EXPECT_EQ(CountAssetDependencyIssues(graph), 1u);
    EXPECT_NE(AssetReferenceSuggestion(edge.target).find("Restore"),
              std::string::npos);

    std::filesystem::remove_all(root);
}

TEST(AssetReferenceTest, MaterialReferencesCanBeClearedWhenBroken) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_references_missing_material");

    EditorDocument document = EmptyDocument();
    EditorEntity& model = document.CreateEntity("Painted");
    model.has_mesh = true;
    model.mesh.kind = "procedural";
    model.mesh.name = "cube";
    model.mesh.material_asset_path = "materials/Missing.lematerial";

    const std::vector<EditorAssetReference> references =
        CollectDocumentAssetReferences(document, root);

    ASSERT_EQ(references.size(), 1u);
    EXPECT_EQ(references[0].type, EditorAssetType::Material);
    EXPECT_EQ(references[0].source_label, "Painted");
    EXPECT_EQ(references[0].source_entity_id, model.id);
    EXPECT_EQ(references[0].usage_label, "Material Asset");
    EXPECT_EQ(references[0].status, EditorAssetReferenceStatus::Missing);
    EXPECT_TRUE(IsBrokenAssetReference(references[0]));
    EXPECT_TRUE(CanClearAssetReference(references[0]));
    EXPECT_TRUE(CanClearBrokenAssetReference(references[0]));
    EXPECT_EQ(AssetReferenceClearLabel(references[0]),
              "Clear Material Asset Reference");
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::Missing),
              1u);

    std::filesystem::remove_all(root);
}

TEST(AssetReferenceTest, FlagsAvailableReferencesMissingFromAssetDatabase) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_references_stale_database");

    AssetDatabase database;
    ASSERT_TRUE(database.Scan(root));
    WriteFile(root / "textures/Late.png");

    EditorDocument document = EmptyDocument();
    EditorEntity& model = document.CreateEntity("Hero");
    model.has_mesh = true;
    model.mesh.kind = "procedural";
    model.mesh.name = "cube";
    model.mesh.albedo_texture_path = "textures/Late.png";

    const std::vector<EditorAssetReference> references =
        ResolveDocumentAssetReferences(document, database);

    ASSERT_EQ(references.size(), 1u);
    EXPECT_EQ(references[0].status, EditorAssetReferenceStatus::Available);
    EXPECT_EQ(references[0].catalog_status,
              EditorAssetReferenceCatalogStatus::NotIndexed);
    EXPECT_FALSE(references[0].indexed_by_asset_database);
    EXPECT_EQ(references[0].indexed_type, EditorAssetType::Unknown);
    EXPECT_NE(
        references[0].catalog_diagnostic.find("not in the current"),
        std::string::npos);
    EXPECT_EQ(
        AssetReferenceCatalogStatusLabel(references[0].catalog_status),
        "not indexed");
    EXPECT_EQ(CountAssetReferenceIssues(references), 1u);
    const EditorAssetReferenceIssueSummary issue_summary =
        SummarizeAssetReferenceIssues(references);
    EXPECT_EQ(issue_summary.total_count, 1u);
    EXPECT_EQ(issue_summary.issue_count, 1u);
    EXPECT_EQ(issue_summary.missing_count, 0u);
    EXPECT_EQ(issue_summary.outside_asset_root_count, 0u);
    EXPECT_EQ(issue_summary.not_indexed_count, 1u);
    EXPECT_EQ(issue_summary.type_mismatch_count, 0u);
    EXPECT_FALSE(IsBrokenAssetReference(references[0]));
    EXPECT_FALSE(CanClearBrokenAssetReference(references[0]));
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::All),
              0u);
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::NotIndexed),
              0u);
    EXPECT_NE(AssetReferenceSuggestion(references[0]).find("Refresh"),
              std::string::npos);
    EXPECT_EQ(
        ReferencePointerPaths(FilterAssetReferences(
            references, EditorAssetReferenceFilter::NotIndexed)),
        std::vector<std::string>({
            "textures/Late.png",
        }));

    std::filesystem::remove_all(root);
}

TEST(AssetReferenceTest, FlagsAssetDatabaseTypeMismatches) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_references_type_mismatch");
    WriteFile(root / "textures/NotAModel.png");

    AssetDatabase database;
    ASSERT_TRUE(database.Scan(root));

    EditorDocument document = EmptyDocument();
    EditorEntity& model = document.CreateEntity("Mismatched");
    model.has_mesh = true;
    model.mesh.kind = "gltf";
    model.mesh.path = "textures/NotAModel.png";

    const std::vector<EditorAssetReference> references =
        ResolveDocumentAssetReferences(document, database);

    ASSERT_EQ(references.size(), 1u);
    EXPECT_EQ(references[0].status, EditorAssetReferenceStatus::Available);
    EXPECT_EQ(references[0].catalog_status,
              EditorAssetReferenceCatalogStatus::TypeMismatch);
    EXPECT_TRUE(references[0].indexed_by_asset_database);
    EXPECT_EQ(references[0].indexed_type, EditorAssetType::Texture);
    EXPECT_NE(
        references[0].catalog_diagnostic.find("Indexed as Texture"),
        std::string::npos);
    EXPECT_EQ(
        AssetReferenceCatalogStatusLabel(references[0].catalog_status),
        "type mismatch");
    EXPECT_EQ(CountAssetReferenceIssues(references), 1u);
    const EditorAssetReferenceIssueSummary issue_summary =
        SummarizeAssetReferenceIssues(references);
    EXPECT_EQ(issue_summary.total_count, 1u);
    EXPECT_EQ(issue_summary.issue_count, 1u);
    EXPECT_EQ(issue_summary.missing_count, 0u);
    EXPECT_EQ(issue_summary.outside_asset_root_count, 0u);
    EXPECT_EQ(issue_summary.not_indexed_count, 0u);
    EXPECT_EQ(issue_summary.type_mismatch_count, 1u);
    EXPECT_FALSE(IsBrokenAssetReference(references[0]));
    EXPECT_FALSE(CanClearBrokenAssetReference(references[0]));
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::All),
              0u);
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::TypeMismatch),
              0u);
    EXPECT_NE(AssetReferenceSuggestion(references[0]).find("Use a glTF"),
              std::string::npos);
    EXPECT_FALSE(CanClearAssetReference(references[0]));

    const EditorAssetUsageSummary usage =
        SummarizeAssetUsage("textures/NotAModel.png",
                            EditorAssetType::Texture, references);
    ASSERT_EQ(usage.references.size(), 1u);
    EXPECT_EQ(usage.issue_count, 1u);
    EXPECT_EQ(usage.references[0].source_entity_id, model.id);
    EXPECT_EQ(usage.references[0].usage_label, "glTF Model");
    EXPECT_TRUE(AssetUsageMatchesFilter(usage,
                                        EditorAssetUsageFilter::Issues));
    EXPECT_EQ(
        ReferencePointerPaths(FilterAssetReferences(
            references, EditorAssetReferenceFilter::TypeMismatch)),
        std::vector<std::string>({
            "textures/NotAModel.png",
        }));

    const std::vector<const EditorAssetRecord*> scanned_assets =
        database.Filter("", EditorAssetType::Unknown);
    EXPECT_EQ(
        AssetPaths(FilterAssetRecordsByUsage(
            scanned_assets, references, EditorAssetUsageFilter::Issues)),
        std::vector<std::string>({
            "textures/NotAModel.png",
        }));

    std::filesystem::remove_all(root);
}

TEST(AssetReferenceTest, FlagsReferencesOutsideAssetRoot) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_references_outside");
    const std::filesystem::path outside_file =
        root.parent_path() / (root.filename().string() + "_outside.png");
    WriteFile(outside_file);

    EditorDocument document = EmptyDocument();
    EditorEntity& model = document.CreateEntity("Escaping Model");
    model.has_mesh = true;
    model.mesh.kind = "gltf";
    model.mesh.path = "../" + outside_file.filename().generic_string();
    model.mesh.albedo_texture_path = outside_file.string();

    const std::vector<EditorAssetReference> references =
        CollectDocumentAssetReferences(document, root);

    ASSERT_EQ(references.size(), 2u);
    for (const EditorAssetReference& reference : references) {
        EXPECT_EQ(reference.status,
                  EditorAssetReferenceStatus::OutsideAssetRoot);
        EXPECT_EQ(
            AssetReferenceStatusLabel(reference.status),
            "outside asset root");
        EXPECT_FALSE(reference.inside_asset_root);
        EXPECT_TRUE(reference.exists);
        EXPECT_NE(
            reference.diagnostic.find("escapes asset root"),
            std::string::npos);
        EXPECT_NE(AssetReferenceSuggestion(reference).find("Move or copy"),
                  std::string::npos);
    }
    EXPECT_EQ(references[0].resolution_source, "mount escape");
    EXPECT_EQ(references[0].matched_asset_root, root.string());
    EXPECT_TRUE(references[0].escaped_asset_root);
    EXPECT_FALSE(references[0].path_is_absolute);
    EXPECT_NE(references[0].diagnostic.find("escaped asset root yes"),
              std::string::npos);
    EXPECT_EQ(references[1].resolution_source,
              "invalid logical identifier");
    EXPECT_TRUE(references[1].path_is_absolute);
    EXPECT_EQ(references[1].matched_asset_root, root.string());
    EXPECT_NE(references[1].diagnostic.find("absolute reference yes"),
              std::string::npos);
    EXPECT_EQ(CountMissingAssetReferences(references), 0u);
    EXPECT_EQ(CountAssetReferenceIssues(references), 2u);
    const EditorAssetReferenceIssueSummary issue_summary =
        SummarizeAssetReferenceIssues(references);
    EXPECT_EQ(issue_summary.total_count, 2u);
    EXPECT_EQ(issue_summary.issue_count, 2u);
    EXPECT_EQ(issue_summary.missing_count, 0u);
    EXPECT_EQ(issue_summary.outside_asset_root_count, 2u);
    EXPECT_EQ(issue_summary.not_indexed_count, 0u);
    EXPECT_EQ(issue_summary.type_mismatch_count, 0u);
    EXPECT_TRUE(IsBrokenAssetReference(references[0]));
    EXPECT_FALSE(CanClearBrokenAssetReference(references[0]));
    EXPECT_TRUE(IsBrokenAssetReference(references[1]));
    EXPECT_TRUE(CanClearBrokenAssetReference(references[1]));
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::All),
              1u);
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::Issues),
              1u);
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::OutsideAssetRoot),
              1u);
    EXPECT_EQ(CountClearableBrokenAssetReferences(
                  references, EditorAssetReferenceFilter::Missing),
              0u);
    EXPECT_EQ(
        ReferencePointerPaths(FilterAssetReferences(
            references, EditorAssetReferenceFilter::OutsideAssetRoot)),
        std::vector<std::string>({
            "../" + outside_file.filename().generic_string(),
            outside_file.generic_string(),
        }));
    EXPECT_TRUE(FilterAssetReferences(
                    references, EditorAssetReferenceFilter::Missing)
                    .empty());

    std::filesystem::remove_all(root);
    std::filesystem::remove(outside_file);
}

TEST(AssetReferenceTest, IgnoresEmptyAndProceduralReferences) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_references_empty");

    EditorDocument document = EmptyDocument();
    EditorEnvironmentData environment;
    environment.enabled = true;
    document.SetEnvironment(environment);

    EditorEntity& cube = document.CreateEntity("Cube");
    cube.has_mesh = true;
    cube.mesh.kind = "procedural";
    cube.mesh.name = "cube";

    EXPECT_TRUE(CollectDocumentAssetReferences(document, root).empty());

    std::filesystem::remove_all(root);
}

}  // namespace leisure::editor
