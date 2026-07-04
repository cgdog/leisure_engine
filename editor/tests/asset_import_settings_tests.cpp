#include <leisure/editor/asset_import_settings.h>
#include <leisure/serialization/save_system.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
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

TEST(EditorAssetImportSettingsTest, ReconcileAssignsDefaultsAndPreservesEdits) {
    std::vector<EditorAssetRecord> first_assets = {
        AssetRecord("models/hero.glb", EditorAssetType::GLTF, 10, 100),
        AssetRecord("textures/hero.png", EditorAssetType::Texture, 20, 200),
        AssetRecord("env/studio.hdr", EditorAssetType::Environment, 30, 300),
    };

    EditorAssetImportSettingsCache cache;
    const EditorAssetImportSettingsReconcileResult first_result =
        cache.Reconcile(first_assets);

    EXPECT_EQ(first_result.added, 3u);
    EXPECT_EQ(first_result.retained, 0u);
    EXPECT_EQ(first_result.removed, 0u);

    EditorAssetImportSettingsEntry* hero =
        cache.FindByPath("models/hero.glb");
    ASSERT_NE(hero, nullptr);
    EXPECT_FLOAT_EQ(hero->gltf_scale, 1.0f);
    EXPECT_TRUE(hero->gltf_import_materials);
    EXPECT_TRUE(hero->gltf_import_animations);
    EXPECT_FALSE(hero->gltf_generate_colliders);
    hero->gltf_scale = 0.5f;
    hero->gltf_generate_colliders = true;

    EditorAssetImportSettingsEntry* texture =
        cache.FindByPath("textures/hero.png");
    ASSERT_NE(texture, nullptr);
    EXPECT_TRUE(texture->texture_srgb);
    EXPECT_TRUE(texture->texture_generate_mipmaps);
    texture->texture_srgb = false;

    const EditorAssetImportSettingsEntry* environment =
        cache.FindByPath("env/studio.hdr");
    ASSERT_NE(environment, nullptr);
    EXPECT_EQ(environment->environment_cube_face_size, 512u);

    std::vector<EditorAssetRecord> second_assets = {
        AssetRecord("models/hero.glb", EditorAssetType::GLTF, 11, 400),
        AssetRecord("textures/hero.png", EditorAssetType::Texture, 22, 500),
    };
    const EditorAssetImportSettingsReconcileResult second_result =
        cache.Reconcile(second_assets);

    EXPECT_EQ(second_result.added, 0u);
    EXPECT_EQ(second_result.retained, 2u);
    EXPECT_EQ(second_result.removed, 1u);
    ASSERT_EQ(cache.GetEntries().size(), 2u);

    const EditorAssetImportSettingsEntry* retained_hero =
        cache.FindByPath("models/hero.glb");
    ASSERT_NE(retained_hero, nullptr);
    EXPECT_FLOAT_EQ(retained_hero->gltf_scale, 0.5f);
    EXPECT_TRUE(retained_hero->gltf_generate_colliders);
    EXPECT_EQ(retained_hero->size_bytes, 11u);
    EXPECT_EQ(retained_hero->modified_time_seconds, 400);

    const EditorAssetImportSettingsEntry* retained_texture =
        cache.FindByPath("textures/hero.png");
    ASSERT_NE(retained_texture, nullptr);
    EXPECT_FALSE(retained_texture->texture_srgb);
    EXPECT_TRUE(retained_texture->texture_generate_mipmaps);
    EXPECT_EQ(cache.FindByPath("env/studio.hdr"), nullptr);
}

TEST(EditorAssetImportSettingsTest, SavesAndLoadsSettings) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_import_settings_roundtrip");
    const std::filesystem::path settings_path =
        EditorAssetImportSettingsPath(root);

    std::vector<EditorAssetRecord> assets = {
        AssetRecord("models/hero.glb", EditorAssetType::GLTF, 64, 1000),
        AssetRecord("textures/hero.png", EditorAssetType::Texture, 128, 2000),
    };
    EditorAssetImportSettingsCache cache;
    cache.Reconcile(assets);
    ASSERT_NE(cache.FindByPath("models/hero.glb"), nullptr);
    cache.FindByPath("models/hero.glb")->gltf_scale = 2.0f;
    cache.FindByPath("models/hero.glb")->gltf_import_animations = false;
    ASSERT_NE(cache.FindByPath("textures/hero.png"), nullptr);
    cache.FindByPath("textures/hero.png")->texture_generate_mipmaps = false;

    std::string error;
    ASSERT_TRUE(cache.Save(settings_path, &error)) << error;
    ASSERT_TRUE(std::filesystem::exists(settings_path));

    EditorAssetImportSettingsCache loaded;
    ASSERT_TRUE(loaded.Load(settings_path, &error)) << error;
    ASSERT_EQ(loaded.GetEntries().size(), 2u);

    const EditorAssetImportSettingsEntry* hero =
        loaded.FindByPath("models/hero.glb");
    ASSERT_NE(hero, nullptr);
    EXPECT_EQ(hero->type, EditorAssetType::GLTF);
    EXPECT_FLOAT_EQ(hero->gltf_scale, 2.0f);
    EXPECT_FALSE(hero->gltf_import_animations);
    EXPECT_EQ(hero->size_bytes, 64u);
    EXPECT_TRUE(hero->has_modified_time);

    const EditorAssetImportSettingsEntry* texture =
        loaded.FindByPath("textures/hero.png");
    ASSERT_NE(texture, nullptr);
    EXPECT_EQ(texture->type, EditorAssetType::Texture);
    EXPECT_FALSE(texture->texture_generate_mipmaps);

    std::filesystem::remove_all(root);
}

TEST(EditorAssetImportSettingsTest, ResetToDefaultsRestoresSettings) {
    EditorAssetRecord texture =
        AssetRecord("textures/hero.png", EditorAssetType::Texture, 42, 900);
    EditorAssetImportSettingsCache cache;
    std::vector<EditorAssetRecord> assets = {texture};
    cache.Reconcile(assets);

    EditorAssetImportSettingsEntry* entry =
        cache.FindByPath("textures/hero.png");
    ASSERT_NE(entry, nullptr);
    entry->texture_srgb = false;
    entry->texture_generate_mipmaps = false;

    texture.size_bytes = 84;
    texture.modified_time_seconds = 1200;
    ASSERT_TRUE(cache.ResetToDefaults(texture));

    const EditorAssetImportSettingsEntry* reset =
        cache.FindByPath("textures/hero.png");
    ASSERT_NE(reset, nullptr);
    EXPECT_TRUE(reset->texture_srgb);
    EXPECT_TRUE(reset->texture_generate_mipmaps);
    EXPECT_EQ(reset->size_bytes, 84u);
    EXPECT_EQ(reset->modified_time_seconds, 1200);

    EditorAssetRecord gltf =
        AssetRecord("models/hero.glb", EditorAssetType::GLTF, 64, 100);
    ASSERT_TRUE(cache.ResetToDefaults(gltf));
    const EditorAssetImportSettingsEntry* inserted =
        cache.FindByPath("models/hero.glb");
    ASSERT_NE(inserted, nullptr);
    EXPECT_FLOAT_EQ(inserted->gltf_scale, 1.0f);
    EXPECT_TRUE(inserted->gltf_import_materials);
    EXPECT_TRUE(inserted->gltf_import_animations);
    EXPECT_FALSE(inserted->gltf_generate_colliders);
    EXPECT_FALSE(cache.ResetToDefaults(EditorAssetRecord{}));
}

TEST(EditorAssetImportSettingsTest, EffectiveSettingsFallbackAndRefreshMetadata) {
    EditorAssetImportSettingsCache cache;
    EditorAssetRecord texture =
        AssetRecord("textures/hero.png", EditorAssetType::Texture, 42, 900);

    const EditorAssetImportSettingsEntry defaults =
        cache.GetEffectiveSettings(texture);
    EXPECT_EQ(defaults.relative_path, "textures/hero.png");
    EXPECT_EQ(defaults.type, EditorAssetType::Texture);
    EXPECT_TRUE(defaults.texture_srgb);
    EXPECT_TRUE(defaults.texture_generate_mipmaps);
    EXPECT_EQ(defaults.size_bytes, 42u);

    std::vector<EditorAssetRecord> assets = {texture};
    cache.Reconcile(assets);
    EditorAssetImportSettingsEntry* entry =
        cache.FindByPath("textures/hero.png");
    ASSERT_NE(entry, nullptr);
    entry->texture_srgb = false;
    entry->texture_generate_mipmaps = false;

    texture.size_bytes = 84;
    texture.modified_time_seconds = 1200;
    const EditorAssetImportSettingsEntry effective =
        cache.GetEffectiveSettings(texture);
    EXPECT_FALSE(effective.texture_srgb);
    EXPECT_FALSE(effective.texture_generate_mipmaps);
    EXPECT_EQ(effective.size_bytes, 84u);
    EXPECT_EQ(effective.modified_time_seconds, 1200);
}

TEST(EditorAssetImportSettingsTest, LoadRejectsInvalidPayload) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_import_settings_invalid");
    const std::filesystem::path settings_path =
        EditorAssetImportSettingsPath(root);

    SaveSystem save_system({
        .current_schema_version = 1,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    const SaveOperationResult save_result =
        save_system.Save(settings_path, SerializationValue::MakeArray());
    ASSERT_TRUE(save_result.success) << save_result.error;

    EditorAssetImportSettingsCache cache;
    std::string error;
    EXPECT_FALSE(cache.Load(settings_path, &error));
    EXPECT_EQ(error, "Asset import settings payload is not an object");

    std::filesystem::remove_all(root);
}

TEST(EditorAssetImportSettingsTest, SyncCreatesAndRegeneratesSettingsFile) {
    const std::filesystem::path root =
        MakeTestDirectory("asset_import_settings_sync");
    const std::filesystem::path settings_path =
        EditorAssetImportSettingsPath(root);

    SaveSystem save_system({
        .current_schema_version = 1,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    const SaveOperationResult invalid_save_result =
        save_system.Save(settings_path, SerializationValue::MakeArray());
    ASSERT_TRUE(invalid_save_result.success) <<
        invalid_save_result.error;

    std::vector<EditorAssetRecord> assets = {
        AssetRecord("textures/paint.png", EditorAssetType::Texture, 12, 300),
    };
    EditorAssetImportSettingsCache cache;
    EditorAssetImportSettingsSyncResult sync_result;
    ASSERT_TRUE(SyncEditorAssetImportSettings(
        root, assets, &cache, &sync_result)) << sync_result.save_error;
    EXPECT_FALSE(sync_result.loaded_existing);
    EXPECT_TRUE(sync_result.regenerated_after_load_failure);
    EXPECT_EQ(sync_result.load_error,
              "Asset import settings payload is not an object");
    EXPECT_TRUE(sync_result.saved);
    EXPECT_EQ(sync_result.reconcile.added, 1u);
    ASSERT_NE(cache.FindByPath("textures/paint.png"), nullptr);

    EditorAssetImportSettingsCache loaded;
    std::string error;
    ASSERT_TRUE(loaded.Load(settings_path, &error)) << error;
    ASSERT_NE(loaded.FindByPath("textures/paint.png"), nullptr);

    EditorAssetImportSettingsCache refreshed;
    EditorAssetImportSettingsSyncResult second_result;
    ASSERT_TRUE(SyncEditorAssetImportSettings(
        root, assets, &refreshed, &second_result)) <<
        second_result.save_error;
    EXPECT_TRUE(second_result.loaded_existing);
    EXPECT_EQ(second_result.reconcile.added, 0u);
    EXPECT_EQ(second_result.reconcile.retained, 1u);

    std::filesystem::remove_all(root);
}

}  // namespace leisure::editor
