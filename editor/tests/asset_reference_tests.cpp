#include <leisure/editor/asset_reference.h>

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

}  // namespace

TEST(AssetReferenceTest, CollectsDocumentReferencesAndMissingStatus) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_references");
    WriteFile(root / "models/Hero.glb");
    WriteFile(root / "env/studio.hdr");

    EditorDocument document = EmptyDocument();
    EditorEnvironmentData environment;
    environment.enabled = true;
    environment.path = "env/studio.hdr";
    document.SetEnvironment(environment);

    EditorEntity& model = document.CreateEntity("Hero");
    model.has_mesh = true;
    model.mesh.kind = "gltf";
    model.mesh.path = "./models/../models/Hero.glb";
    model.mesh.albedo_texture_path = "textures/missing.png";

    const std::vector<EditorAssetReference> references =
        CollectDocumentAssetReferences(document, root);

    ASSERT_EQ(references.size(), 3u);
    EXPECT_EQ(
        ReferencePaths(references),
        std::vector<std::string>({
            "env/studio.hdr",
            "models/Hero.glb",
            "textures/missing.png",
        }));
    EXPECT_EQ(references[0].type, EditorAssetType::Environment);
    EXPECT_EQ(references[0].source_label, "Scene Environment");
    EXPECT_EQ(references[0].usage_label, "Environment Map");
    EXPECT_TRUE(references[0].exists);
    EXPECT_EQ(references[1].type, EditorAssetType::GLTF);
    EXPECT_EQ(references[1].source_label, "Hero");
    EXPECT_EQ(references[1].usage_label, "glTF Model");
    EXPECT_TRUE(references[1].exists);
    EXPECT_EQ(references[2].type, EditorAssetType::Texture);
    EXPECT_EQ(references[2].source_label, "Hero");
    EXPECT_EQ(references[2].usage_label, "Albedo Texture");
    EXPECT_FALSE(references[2].exists);
    EXPECT_EQ(CountMissingAssetReferences(references), 1u);

    std::filesystem::remove_all(root);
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
