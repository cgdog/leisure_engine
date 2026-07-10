#include <leisure/editor/asset_manifest.h>
#include <leisure/serialization/save_system.h>

#include <chrono>
#include <filesystem>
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

EditorAssetRecord AssetRecord(
    std::string relative_path, EditorAssetType type,
    uintmax_t size_bytes = 4, int64_t modified_time_seconds = 10) {
    EditorAssetRecord record;
    record.relative_path = std::move(relative_path);
    record.type = type;
    record.size_bytes = size_bytes;
    record.modified_time_seconds = modified_time_seconds;
    record.has_modified_time = true;
    return record;
}

}  // namespace

TEST(EditorAssetManifestTest, ReconcileAssignsStableGuids) {
    std::vector<EditorAssetRecord> first_assets = {
        AssetRecord("models/hero.glb", EditorAssetType::GLTF, 10, 100),
        AssetRecord("textures/hero.png", EditorAssetType::Texture, 20, 200),
    };

    EditorAssetManifest manifest;
    const EditorAssetManifestReconcileResult first_result =
        manifest.Reconcile(first_assets);

    EXPECT_EQ(first_result.added, 2u);
    EXPECT_EQ(first_result.retained, 0u);
    EXPECT_EQ(first_result.removed, 0u);
    ASSERT_EQ(manifest.GetEntries().size(), 2u);

    const std::string hero_guid =
        manifest.FindByPath("models/hero.glb")->guid;
    const std::string texture_guid =
        manifest.FindByPath("textures/hero.png")->guid;
    EXPECT_FALSE(hero_guid.empty());
    EXPECT_FALSE(texture_guid.empty());
    EXPECT_NE(hero_guid, texture_guid);

    std::vector<EditorAssetRecord> second_assets = {
        AssetRecord("models/hero.glb", EditorAssetType::GLTF, 11, 300),
        AssetRecord("materials/hero.lematerial",
                    EditorAssetType::Material, 12, 400),
    };
    const EditorAssetManifestReconcileResult second_result =
        manifest.Reconcile(second_assets);

    EXPECT_EQ(second_result.added, 1u);
    EXPECT_EQ(second_result.retained, 1u);
    EXPECT_EQ(second_result.removed, 1u);
    ASSERT_EQ(manifest.GetEntries().size(), 2u);

    const EditorAssetManifestEntry* retained =
        manifest.FindByPath("models/hero.glb");
    ASSERT_NE(retained, nullptr);
    EXPECT_EQ(retained->guid, hero_guid);
    EXPECT_EQ(retained->size_bytes, 11u);
    EXPECT_EQ(retained->modified_time_seconds, 300);
    EXPECT_EQ(retained->type, EditorAssetType::GLTF);
    EXPECT_EQ(manifest.FindByPath("textures/hero.png"), nullptr);

    const EditorAssetManifestEntry* material =
        manifest.FindByPath("materials/hero.lematerial");
    ASSERT_NE(material, nullptr);
    EXPECT_FALSE(material->guid.empty());
    EXPECT_NE(material->guid, hero_guid);
    EXPECT_EQ(manifest.FindByGuid(material->guid), material);
}

TEST(EditorAssetManifestTest, SavesAndLoadsManifest) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_manifest_roundtrip");
    const std::filesystem::path manifest_path = EditorAssetManifestPath(root);

    std::vector<EditorAssetRecord> assets = {
        AssetRecord("scenes/main.lescene", EditorAssetType::Scene, 64, 1000),
        AssetRecord("shaders/editor.slang", EditorAssetType::ShaderSource, 128, 2000),
    };
    EditorAssetManifest manifest;
    manifest.Reconcile(assets);

    std::string error;
    ASSERT_TRUE(manifest.Save(manifest_path, &error)) << error;
    ASSERT_TRUE(std::filesystem::exists(manifest_path));

    EditorAssetManifest loaded;
    ASSERT_TRUE(loaded.Load(manifest_path, &error)) << error;
    ASSERT_EQ(loaded.GetEntries().size(), 2u);

    const EditorAssetManifestEntry* scene =
        loaded.FindByPath("scenes/main.lescene");
    ASSERT_NE(scene, nullptr);
    EXPECT_EQ(scene->type, EditorAssetType::Scene);
    EXPECT_EQ(scene->size_bytes, 64u);
    EXPECT_TRUE(scene->has_modified_time);
    EXPECT_EQ(scene->guid,
              manifest.FindByPath("scenes/main.lescene")->guid);

    const EditorAssetManifestEntry* shader =
        loaded.FindByPath("shaders/editor.slang");
    ASSERT_NE(shader, nullptr);
    EXPECT_EQ(loaded.FindByGuid(shader->guid), shader);

    std::filesystem::remove_all(root);
}

TEST(EditorAssetManifestTest, SyncCreatesAndUpdatesManifestFile) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_manifest_sync");
    const std::filesystem::path manifest_path = EditorAssetManifestPath(root);

    std::vector<EditorAssetRecord> first_assets = {
        AssetRecord("models/hero.glb", EditorAssetType::GLTF, 10, 100),
        AssetRecord("textures/hero.png", EditorAssetType::Texture, 20, 200),
    };
    EditorAssetManifest manifest;
    EditorAssetManifestSyncResult first_result;
    ASSERT_TRUE(SyncEditorAssetManifest(
        root, first_assets, &manifest, &first_result)) <<
        first_result.save_error;
    EXPECT_FALSE(first_result.loaded_existing);
    EXPECT_TRUE(first_result.saved);
    EXPECT_EQ(first_result.reconcile.added, 2u);
    EXPECT_EQ(first_result.reconcile.retained, 0u);
    EXPECT_EQ(first_result.reconcile.removed, 0u);
    ASSERT_TRUE(std::filesystem::exists(manifest_path));
    const std::string hero_guid =
        manifest.FindByPath("models/hero.glb")->guid;

    std::vector<EditorAssetRecord> second_assets = {
        AssetRecord("models/hero.glb", EditorAssetType::GLTF, 11, 300),
        AssetRecord("materials/hero.lematerial",
                    EditorAssetType::Material, 12, 400),
    };
    EditorAssetManifest loaded_manifest;
    EditorAssetManifestSyncResult second_result;
    ASSERT_TRUE(SyncEditorAssetManifest(
        root, second_assets, &loaded_manifest, &second_result)) <<
        second_result.save_error;
    EXPECT_TRUE(second_result.loaded_existing);
    EXPECT_TRUE(second_result.saved);
    EXPECT_EQ(second_result.reconcile.added, 1u);
    EXPECT_EQ(second_result.reconcile.retained, 1u);
    EXPECT_EQ(second_result.reconcile.removed, 1u);
    const EditorAssetManifestEntry* retained =
        loaded_manifest.FindByPath("models/hero.glb");
    ASSERT_NE(retained, nullptr);
    EXPECT_EQ(retained->guid, hero_guid);
    EXPECT_EQ(retained->size_bytes, 11u);
    EXPECT_EQ(loaded_manifest.FindByPath("textures/hero.png"), nullptr);

    EditorAssetManifest disk_manifest;
    std::string error;
    ASSERT_TRUE(disk_manifest.Load(manifest_path, &error)) << error;
    ASSERT_NE(disk_manifest.FindByPath("materials/hero.lematerial"),
              nullptr);
    EXPECT_EQ(disk_manifest.FindByPath("models/hero.glb")->guid,
              hero_guid);

    std::filesystem::remove_all(root);
}

TEST(EditorAssetManifestTest, LoadRejectsInvalidPayload) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_manifest_invalid");
    const std::filesystem::path manifest_path = EditorAssetManifestPath(root);

    SaveSystem save_system({
        .current_schema_version = 1,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    const SaveOperationResult save_result =
        save_system.Save(manifest_path, SerializationValue::MakeArray());
    ASSERT_TRUE(save_result.success) << save_result.error;

    EditorAssetManifest manifest;
    std::string error;
    EXPECT_FALSE(manifest.Load(manifest_path, &error));
    EXPECT_EQ(error, "Asset manifest payload is not an object");

    std::filesystem::remove_all(root);
}

TEST(EditorAssetManifestTest, SyncRegeneratesInvalidManifest) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_manifest_sync_invalid");
    const std::filesystem::path manifest_path = EditorAssetManifestPath(root);

    SaveSystem save_system({
        .current_schema_version = 1,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    const SaveOperationResult save_result =
        save_system.Save(manifest_path, SerializationValue::MakeArray());
    ASSERT_TRUE(save_result.success) << save_result.error;

    std::vector<EditorAssetRecord> assets = {
        AssetRecord("scenes/main.lescene", EditorAssetType::Scene, 32, 500),
    };
    EditorAssetManifest manifest;
    EditorAssetManifestSyncResult sync_result;
    ASSERT_TRUE(SyncEditorAssetManifest(
        root, assets, &manifest, &sync_result)) << sync_result.save_error;
    EXPECT_FALSE(sync_result.loaded_existing);
    EXPECT_TRUE(sync_result.regenerated_after_load_failure);
    EXPECT_EQ(sync_result.load_error,
              "Asset manifest payload is not an object");
    EXPECT_TRUE(sync_result.saved);
    EXPECT_EQ(sync_result.reconcile.added, 1u);
    ASSERT_NE(manifest.FindByPath("scenes/main.lescene"), nullptr);

    EditorAssetManifest loaded;
    std::string error;
    ASSERT_TRUE(loaded.Load(manifest_path, &error)) << error;
    ASSERT_NE(loaded.FindByPath("scenes/main.lescene"), nullptr);

    std::filesystem::remove_all(root);
}

}  // namespace leisure::editor
