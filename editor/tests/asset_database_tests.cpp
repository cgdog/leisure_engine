#include <leisure/editor/asset_database.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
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

std::vector<std::string> RelativePaths(
    const std::vector<const EditorAssetRecord*>& assets) {
    std::vector<std::string> paths;
    for (const EditorAssetRecord* asset : assets) {
        if (asset) {
            paths.push_back(asset->relative_path);
        }
    }
    return paths;
}

}  // namespace

TEST(AssetDatabaseTest, ClassifiesSupportedExtensionsCaseInsensitively) {
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".lescene"),
              EditorAssetType::Scene);
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".GLB"),
              EditorAssetType::GLTF);
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".gltf"),
              EditorAssetType::GLTF);
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".PNG"),
              EditorAssetType::Texture);
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".jpeg"),
              EditorAssetType::Texture);
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".KTX2"),
              EditorAssetType::Texture);
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".HDR"),
              EditorAssetType::Environment);
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".exr"),
              EditorAssetType::Environment);
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".LEMATERIAL"),
              EditorAssetType::Material);
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".SLANG"),
              EditorAssetType::ShaderSource);
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".LESHADER"),
              EditorAssetType::Shader);
    EXPECT_EQ(AssetDatabase::ClassifyExtension(".txt"),
              EditorAssetType::Unknown);
}

TEST(AssetDatabaseTest, ScansSupportedAssetsAndDirectoryParents) {
    const std::filesystem::path root = MakeTestDirectory("asset_scan");
    WriteFile(root / "scenes/main.lescene");
    WriteFile(root / "models/characters/Hero.GLB");
    WriteFile(root / "textures/ui/Button.PNG");
    WriteFile(root / "env/studio.exr");
    WriteFile(root / "materials/default.lematerial");
    WriteFile(root / "shaders/editor.slang");
    WriteFile(root / "shaders/editor.leshader");
    WriteFile(root / "notes/readme.txt");

    AssetDatabase database;
    std::string error;
    ASSERT_TRUE(database.Scan(root, &error)) << error;

    EXPECT_EQ(database.GetAssets().size(), 7u);
    EXPECT_EQ(database.GetAssetRoot(), root);
    EXPECT_EQ(database.GetDirectories(),
              std::vector<std::string>({
                  "env",
                  "materials",
                  "models",
                  "models/characters",
                  "scenes",
                  "shaders",
                  "textures",
                  "textures/ui",
              }));

    const std::vector<std::string> all_paths =
        RelativePaths(database.Filter(""));
    EXPECT_EQ(all_paths,
              std::vector<std::string>({
                  "scenes/main.lescene",
                  "models/characters/Hero.GLB",
                  "textures/ui/Button.PNG",
                  "env/studio.exr",
                  "materials/default.lematerial",
                  "shaders/editor.leshader",
                  "shaders/editor.slang",
              }));

    const auto assets = database.Filter("Button");
    ASSERT_EQ(assets.size(), 1u);
    ASSERT_NE(assets.front(), nullptr);
    EXPECT_EQ(assets.front()->size_bytes, 5u);
    EXPECT_TRUE(assets.front()->has_modified_time);

    std::filesystem::remove_all(root);
}

TEST(AssetDatabaseTest, FiltersByTypeSearchAndDirectory) {
    const std::filesystem::path root = MakeTestDirectory("asset_filter");
    WriteFile(root / "models/Hero.glb");
    WriteFile(root / "models/props/Crate.glb");
    WriteFile(root / "textures/hero_albedo.png");
    WriteFile(root / "textures/ui/HeroIcon.png");

    AssetDatabase database;
    ASSERT_TRUE(database.Scan(root));

    EXPECT_EQ(
        RelativePaths(database.Filter("hero", EditorAssetType::Unknown)),
        std::vector<std::string>({
            "models/Hero.glb",
            "textures/hero_albedo.png",
            "textures/ui/HeroIcon.png",
        }));
    EXPECT_EQ(
        RelativePaths(database.Filter("", EditorAssetType::GLTF)),
        std::vector<std::string>({
            "models/Hero.glb",
            "models/props/Crate.glb",
        }));
    EXPECT_EQ(
        RelativePaths(database.Filter("", EditorAssetType::Unknown, "models",
                                      false)),
        std::vector<std::string>({
            "models/Hero.glb",
        }));
    EXPECT_EQ(
        RelativePaths(database.Filter("", EditorAssetType::Unknown, "models",
                                      true)),
        std::vector<std::string>({
            "models/Hero.glb",
            "models/props/Crate.glb",
        }));
    EXPECT_EQ(
        RelativePaths(database.Filter("hero", EditorAssetType::Texture,
                                      "textures", true)),
        std::vector<std::string>({
            "textures/hero_albedo.png",
            "textures/ui/HeroIcon.png",
        }));

    std::filesystem::remove_all(root);
}

TEST(AssetDatabaseTest, SortsAssetRecordsBySelectedMode) {
    EditorAssetRecord scene;
    scene.relative_path = "scenes/main.lescene";
    scene.type = EditorAssetType::Scene;
    scene.size_bytes = 30;
    scene.modified_time_seconds = 100;
    scene.has_modified_time = true;

    EditorAssetRecord texture;
    texture.relative_path = "textures/albedo.png";
    texture.type = EditorAssetType::Texture;
    texture.size_bytes = 90;
    texture.modified_time_seconds = 300;
    texture.has_modified_time = true;

    EditorAssetRecord gltf;
    gltf.relative_path = "models/hero.glb";
    gltf.type = EditorAssetType::GLTF;
    gltf.size_bytes = 60;
    gltf.modified_time_seconds = 200;
    gltf.has_modified_time = true;

    const std::vector<const EditorAssetRecord*> records = {
        &texture,
        &scene,
        &gltf,
    };

    EXPECT_EQ(RelativePaths(SortAssetRecords(
                  records, EditorAssetSortMode::TypeThenPath)),
              std::vector<std::string>({
                  "scenes/main.lescene",
                  "models/hero.glb",
                  "textures/albedo.png",
              }));
    EXPECT_EQ(RelativePaths(SortAssetRecords(
                  records, EditorAssetSortMode::Path)),
              std::vector<std::string>({
                  "models/hero.glb",
                  "scenes/main.lescene",
                  "textures/albedo.png",
              }));
    EXPECT_EQ(RelativePaths(SortAssetRecords(
                  records, EditorAssetSortMode::ModifiedNewest)),
              std::vector<std::string>({
                  "textures/albedo.png",
                  "models/hero.glb",
                  "scenes/main.lescene",
              }));
    EXPECT_EQ(RelativePaths(SortAssetRecords(
                  records, EditorAssetSortMode::SizeLargest)),
              std::vector<std::string>({
                  "textures/albedo.png",
                  "models/hero.glb",
                  "scenes/main.lescene",
              }));

    EXPECT_EQ(EditorAssetSortModeLabel(EditorAssetSortMode::TypeThenPath),
              "Type/Path");
    EXPECT_EQ(EditorAssetSortModeLabel(EditorAssetSortMode::ModifiedNewest),
              "Newest");
}

TEST(AssetDatabaseTest, MissingRootScansAsEmptyDatabase) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_missing_root");
    std::filesystem::remove_all(root);

    AssetDatabase database;
    std::string error = "unchanged";

    EXPECT_TRUE(database.Scan(root, &error));
    EXPECT_TRUE(database.GetAssets().empty());
    EXPECT_TRUE(database.GetDirectories().empty());
    EXPECT_EQ(error, "unchanged");
}

TEST(AssetDatabaseTest, NonDirectoryRootReportsError) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_non_directory");
    const std::filesystem::path file_path = root / "not_a_directory";
    WriteFile(file_path);

    AssetDatabase database;
    std::string error;

    EXPECT_FALSE(database.Scan(file_path, &error));
    EXPECT_EQ(error, "Asset root is not a directory");

    std::filesystem::remove_all(root);
}

}  // namespace leisure::editor
