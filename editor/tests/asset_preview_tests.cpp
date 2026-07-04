#include <leisure/editor/asset_preview.h>

#include <gtest/gtest.h>

#include <string>
#include <utility>

namespace leisure::editor {
namespace {

EditorAssetRecord MakePreviewAssetRecord(
    std::string relative_path,
    EditorAssetType type,
    uintmax_t size_bytes = 128,
    int64_t modified_time_seconds = 42) {
    EditorAssetRecord asset;
    asset.relative_path = std::move(relative_path);
    asset.type = type;
    asset.size_bytes = size_bytes;
    asset.modified_time_seconds = modified_time_seconds;
    asset.has_modified_time = true;
    return asset;
}

}  // namespace

TEST(AssetPreviewTest, BuildsSourceStampFromAssetRecord) {
    const EditorAssetRecord asset =
        MakePreviewAssetRecord("textures/albedo.png",
                               EditorAssetType::Texture,
                               4096,
                               12345);

    const EditorAssetPreviewSourceStamp stamp =
        MakeAssetPreviewSourceStamp(asset);

    EXPECT_EQ(stamp.size_bytes, 4096u);
    EXPECT_EQ(stamp.modified_time_seconds, 12345);
    EXPECT_TRUE(stamp.has_modified_time);
    EXPECT_TRUE(AssetPreviewSourceStampMatches(stamp, stamp));
}

TEST(AssetPreviewTest, PreviewCacheStoresSuccessfulEntriesByAssetStamp) {
    const EditorAssetRecord asset =
        MakePreviewAssetRecord("textures/albedo.png",
                               EditorAssetType::Texture);
    EditorAssetPreviewCache cache(4);

    EditorAssetPreviewCacheEntry entry;
    entry.success = true;
    entry.status = "Ready";
    entry.texture = 7;
    entry.width = 64;
    entry.height = 32;
    cache.Store(asset, entry);

    const EditorAssetPreviewCacheEntry* cached = cache.Find(asset);

    ASSERT_NE(cached, nullptr);
    EXPECT_TRUE(cached->success);
    EXPECT_EQ(cached->relative_path, asset.relative_path);
    EXPECT_EQ(cached->type, EditorAssetType::Texture);
    EXPECT_EQ(cached->texture, 7u);
    EXPECT_EQ(cached->width, 64u);
    EXPECT_EQ(cached->height, 32u);
    EXPECT_EQ(cached->status, "Ready");
}

TEST(AssetPreviewTest, PreviewCacheStoresFailureEntries) {
    const EditorAssetRecord asset =
        MakePreviewAssetRecord("models/broken.glb",
                               EditorAssetType::GLTF);
    EditorAssetPreviewCache cache(4);

    EditorAssetPreviewCacheEntry entry;
    entry.success = false;
    entry.status = "glTF preview failed to load";
    cache.Store(asset, entry);

    const EditorAssetPreviewCacheEntry* cached = cache.Find(asset);

    ASSERT_NE(cached, nullptr);
    EXPECT_FALSE(cached->success);
    EXPECT_EQ(cached->status, "glTF preview failed to load");
}

TEST(AssetPreviewTest, PreviewCacheInvalidatesWhenAssetStampChanges) {
    EditorAssetRecord asset =
        MakePreviewAssetRecord("materials/paint.lematerial",
                               EditorAssetType::Material,
                               32,
                               11);
    EditorAssetPreviewCache cache(4);

    EditorAssetPreviewCacheEntry entry;
    entry.success = true;
    entry.status = "Ready";
    entry.material_name = "Paint";
    cache.Store(asset, entry);

    asset.size_bytes = 40;

    EXPECT_EQ(cache.Find(asset), nullptr);
    EXPECT_EQ(cache.Size(), 0u);
}

TEST(AssetPreviewTest, PreviewCacheSeparatesSamePathDifferentTypes) {
    const EditorAssetRecord texture =
        MakePreviewAssetRecord("shared/source.dat",
                               EditorAssetType::Texture);
    const EditorAssetRecord material =
        MakePreviewAssetRecord("shared/source.dat",
                               EditorAssetType::Material);
    EditorAssetPreviewCache cache(4);

    EditorAssetPreviewCacheEntry texture_entry;
    texture_entry.success = true;
    texture_entry.status = "Texture";
    cache.Store(texture, texture_entry);

    EditorAssetPreviewCacheEntry material_entry;
    material_entry.success = true;
    material_entry.status = "Material";
    cache.Store(material, material_entry);

    ASSERT_NE(cache.Find(texture), nullptr);
    ASSERT_NE(cache.Find(material), nullptr);
    EXPECT_EQ(cache.Find(texture)->status, "Texture");
    EXPECT_EQ(cache.Find(material)->status, "Material");
}

TEST(AssetPreviewTest, PreviewCacheEvictsLeastRecentlyUsedEntry) {
    const EditorAssetRecord first =
        MakePreviewAssetRecord("a.png", EditorAssetType::Texture);
    const EditorAssetRecord second =
        MakePreviewAssetRecord("b.png", EditorAssetType::Texture);
    const EditorAssetRecord third =
        MakePreviewAssetRecord("c.png", EditorAssetType::Texture);
    EditorAssetPreviewCache cache(2);

    EditorAssetPreviewCacheEntry entry;
    entry.success = true;
    cache.Store(first, entry);
    cache.Store(second, entry);
    ASSERT_NE(cache.Find(first), nullptr);
    cache.Store(third, entry);

    EXPECT_NE(cache.Find(first), nullptr);
    EXPECT_EQ(cache.Find(second), nullptr);
    EXPECT_NE(cache.Find(third), nullptr);
}

TEST(AssetPreviewTest, PreviewCacheCanInvalidateByPathOrType) {
    const EditorAssetRecord texture =
        MakePreviewAssetRecord("shared/source.dat",
                               EditorAssetType::Texture);
    const EditorAssetRecord material =
        MakePreviewAssetRecord("shared/source.dat",
                               EditorAssetType::Material);
    EditorAssetPreviewCache cache(4);

    EditorAssetPreviewCacheEntry entry;
    entry.success = true;
    cache.Store(texture, entry);
    cache.Store(material, entry);

    cache.Invalidate(texture.relative_path, EditorAssetType::Texture);
    EXPECT_EQ(cache.Find(texture), nullptr);
    EXPECT_NE(cache.Find(material), nullptr);

    cache.Invalidate(material.relative_path);
    EXPECT_EQ(cache.Find(material), nullptr);
}

TEST(AssetPreviewTest, PreviewCacheClearRemovesAllEntries) {
    const EditorAssetRecord texture =
        MakePreviewAssetRecord("textures/a.png",
                               EditorAssetType::Texture);
    const EditorAssetRecord material =
        MakePreviewAssetRecord("materials/a.lematerial",
                               EditorAssetType::Material);
    EditorAssetPreviewCache cache(4);

    EditorAssetPreviewCacheEntry entry;
    entry.success = true;
    cache.Store(texture, entry);
    cache.Store(material, entry);
    ASSERT_EQ(cache.Size(), 2u);

    cache.Clear();

    EXPECT_EQ(cache.Size(), 0u);
    EXPECT_EQ(cache.Find(texture), nullptr);
    EXPECT_EQ(cache.Find(material), nullptr);
}

TEST(AssetPreviewTest, PreviewCacheStoresSceneSummaryFields) {
    const EditorAssetRecord scene =
        MakePreviewAssetRecord("scenes/level.lescene",
                               EditorAssetType::Scene);
    EditorAssetPreviewCache cache(4);

    EditorAssetPreviewCacheEntry entry;
    entry.success = true;
    entry.status = "Ready";
    entry.scene_name = "Level";
    entry.scene_active_camera_id = "camera";
    entry.scene_environment_path = "env/studio.exr";
    entry.scene_entity_count = 8;
    entry.scene_visible_entity_count = 6;
    entry.scene_mesh_count = 3;
    entry.scene_camera_count = 1;
    entry.scene_light_count = 2;
    entry.scene_physics_body_count = 4;
    entry.scene_environment_enabled = true;
    entry.scene_used_backup = true;
    cache.Store(scene, entry);

    const EditorAssetPreviewCacheEntry* cached = cache.Find(scene);

    ASSERT_NE(cached, nullptr);
    EXPECT_EQ(cached->scene_name, "Level");
    EXPECT_EQ(cached->scene_active_camera_id, "camera");
    EXPECT_EQ(cached->scene_environment_path, "env/studio.exr");
    EXPECT_EQ(cached->scene_entity_count, 8u);
    EXPECT_EQ(cached->scene_visible_entity_count, 6u);
    EXPECT_EQ(cached->scene_mesh_count, 3u);
    EXPECT_EQ(cached->scene_camera_count, 1u);
    EXPECT_EQ(cached->scene_light_count, 2u);
    EXPECT_EQ(cached->scene_physics_body_count, 4u);
    EXPECT_TRUE(cached->scene_environment_enabled);
    EXPECT_TRUE(cached->scene_used_backup);
}

TEST(AssetPreviewTest, PreviewCacheStoresShaderLayoutFields) {
    const EditorAssetRecord shader =
        MakePreviewAssetRecord("shaders/material.slang",
                               EditorAssetType::Shader);
    EditorAssetPreviewCache cache(4);

    EditorAssetPreviewCacheEntry entry;
    entry.success = true;
    entry.status = "Ready";
    entry.shader_entry_point = "main";
    entry.shader_stage = "Fragment";
    entry.shader_push_constant_size = 32;
    entry.shader_property_count = 1;
    entry.shader_texture_count = 1;
    entry.shader_descriptor_count = 2;
    entry.shader_properties.push_back({
        "baseColor", "Vector4", 0, 16});
    entry.shader_textures.push_back({"gAlbedo", 0, 3});
    entry.shader_descriptors.push_back({
        "gData", "StorageBuffer", "Unknown", 0, 4, 1});
    cache.Store(shader, entry);

    const EditorAssetPreviewCacheEntry* cached = cache.Find(shader);

    ASSERT_NE(cached, nullptr);
    EXPECT_EQ(cached->shader_entry_point, "main");
    EXPECT_EQ(cached->shader_stage, "Fragment");
    EXPECT_EQ(cached->shader_push_constant_size, 32u);
    ASSERT_EQ(cached->shader_properties.size(), 1u);
    EXPECT_EQ(cached->shader_properties[0].name, "baseColor");
    EXPECT_EQ(cached->shader_properties[0].type, "Vector4");
    ASSERT_EQ(cached->shader_textures.size(), 1u);
    EXPECT_EQ(cached->shader_textures[0].name, "gAlbedo");
    ASSERT_EQ(cached->shader_descriptors.size(), 1u);
    EXPECT_EQ(cached->shader_descriptors[0].type, "StorageBuffer");
}

TEST(AssetPreviewTest, NamesShaderLayoutTypes) {
    EXPECT_EQ(ShaderPropertyTypeName(ShaderPropertyType::Float), "Float");
    EXPECT_EQ(ShaderPropertyTypeName(ShaderPropertyType::Vector4),
              "Vector4");
    EXPECT_EQ(ShaderPropertyTypeName(ShaderPropertyType::Unknown),
              "Unknown");
    EXPECT_EQ(ShaderTextureDimensionName(ShaderTextureDimension::Texture2D),
              "Texture2D");
    EXPECT_EQ(ShaderTextureDimensionName(ShaderTextureDimension::TextureCube),
              "TextureCube");
    EXPECT_EQ(ShaderTextureDimensionName(ShaderTextureDimension::Unknown),
              "Unknown");
    EXPECT_EQ(ShaderDescriptorTypeName(
                  RHIDescriptorType::CombinedImageSampler),
              "CombinedImageSampler");
    EXPECT_EQ(ShaderDescriptorTypeName(RHIDescriptorType::UniformBuffer),
              "UniformBuffer");
    EXPECT_EQ(ShaderDescriptorTypeName(RHIDescriptorType::StorageBuffer),
              "StorageBuffer");
}

TEST(AssetPreviewTest, BuildsShaderLayoutPreviewDetails) {
    ShaderLayout layout;
    layout.push_constant_properties.push_back({
        "modelMatrix", ShaderPropertyType::Matrix4, 0, 64});
    layout.texture_bindings.push_back({"gAlbedo", 2, 0});
    layout.descriptor_bindings.push_back({
        "gAlbedo",
        2,
        0,
        RHIDescriptorType::CombinedImageSampler,
        ShaderTextureDimension::Texture2D,
        1,
        0,
    });
    layout.descriptor_bindings.push_back({
        "gInstanceData",
        5,
        0,
        RHIDescriptorType::StorageBuffer,
        ShaderTextureDimension::Unknown,
        1,
        0,
    });

    const EditorShaderLayoutPreview preview =
        BuildShaderLayoutPreview(layout);

    ASSERT_EQ(preview.properties.size(), 1u);
    EXPECT_EQ(preview.properties[0].name, "modelMatrix");
    EXPECT_EQ(preview.properties[0].type, "Matrix4");
    EXPECT_EQ(preview.properties[0].size, 64u);
    ASSERT_EQ(preview.textures.size(), 1u);
    EXPECT_EQ(preview.textures[0].name, "gAlbedo");
    EXPECT_EQ(preview.textures[0].binding, 2u);
    ASSERT_EQ(preview.descriptors.size(), 2u);
    EXPECT_EQ(preview.descriptors[0].type, "CombinedImageSampler");
    EXPECT_EQ(preview.descriptors[0].texture_dimension, "Texture2D");
    EXPECT_EQ(preview.descriptors[1].name, "gInstanceData");
    EXPECT_EQ(preview.descriptors[1].type, "StorageBuffer");
}

TEST(AssetPreviewTest, FitsWideImageWithinAvailableWidth) {
    const EditorAssetPreviewSize size =
        FitAssetPreviewImage(400, 200, 160.0f, 120.0f);

    EXPECT_FLOAT_EQ(size.width, 160.0f);
    EXPECT_FLOAT_EQ(size.height, 80.0f);
}

TEST(AssetPreviewTest, FitsTallImageWithinMaxHeight) {
    const EditorAssetPreviewSize size =
        FitAssetPreviewImage(100, 400, 160.0f, 120.0f);

    EXPECT_FLOAT_EQ(size.width, 30.0f);
    EXPECT_FLOAT_EQ(size.height, 120.0f);
}

TEST(AssetPreviewTest, UsesSquareFallbackForUnknownSourceSize) {
    const EditorAssetPreviewSize size =
        FitAssetPreviewImage(0, 0, 160.0f, 120.0f, 96.0f);

    EXPECT_FLOAT_EQ(size.width, 96.0f);
    EXPECT_FLOAT_EQ(size.height, 96.0f);
}

TEST(AssetPreviewTest, ClampsFallbackToAvailableSpace) {
    const EditorAssetPreviewSize size =
        FitAssetPreviewImage(0, 0, 64.0f, 48.0f, 96.0f);

    EXPECT_FLOAT_EQ(size.width, 48.0f);
    EXPECT_FLOAT_EQ(size.height, 48.0f);
}

TEST(AssetPreviewTest, ReturnsEmptySizeForNoSpace) {
    EXPECT_FLOAT_EQ(FitAssetPreviewImage(128, 128, 0.0f, 120.0f).width,
                    0.0f);
    EXPECT_FLOAT_EQ(FitAssetPreviewImage(128, 128, 160.0f, 0.0f).height,
                    0.0f);
}

TEST(AssetPreviewTest, SupportsTextureAndEnvironmentImagePreviews) {
    EXPECT_TRUE(CanPreviewAssetAsImage(EditorAssetType::Texture));
    EXPECT_TRUE(CanPreviewAssetAsImage(EditorAssetType::Environment));
    EXPECT_FALSE(CanPreviewAssetAsImage(EditorAssetType::GLTF));
    EXPECT_FALSE(CanPreviewAssetAsImage(EditorAssetType::Material));
    EXPECT_FALSE(CanPreviewAssetAsImage(EditorAssetType::Scene));
    EXPECT_FALSE(CanPreviewAssetAsImage(EditorAssetType::Shader));
    EXPECT_FALSE(CanPreviewAssetAsImage(EditorAssetType::Unknown));
}

TEST(AssetPreviewTest, BuildsPathResolutionDetail) {
    ResourcePathResolution resolution;
    resolution.input_path = "textures/missing.png";
    resolution.resolved_path = "/project/assets/textures/missing.png";
    resolution.matched_search_path = "/project/assets";
    resolution.source = ResourcePathResolutionSource::MissingSearchPath;
    resolution.exists = false;
    resolution.inside_search_path = true;

    const std::string detail = BuildAssetPathResolutionDetail(resolution);

    EXPECT_NE(detail.find("requested 'textures/missing.png'"),
              std::string::npos);
    EXPECT_NE(detail.find("source missing under search path"),
              std::string::npos);
    EXPECT_NE(detail.find("exists no"), std::string::npos);
    EXPECT_NE(detail.find("inside search path yes"), std::string::npos);
    EXPECT_NE(detail.find("matched search path '/project/assets'"),
              std::string::npos);
}

TEST(AssetPreviewTest, PathResolutionDetailReportsAbsoluteAndEscapedPaths) {
    ResourcePathResolution resolution;
    resolution.input_path = "../outside.png";
    resolution.resolved_path = "/project/outside.png";
    resolution.matched_search_path = "/project/assets";
    resolution.source = ResourcePathResolutionSource::SearchPath;
    resolution.exists = true;
    resolution.inside_search_path = false;
    resolution.escaped_search_path = true;

    std::string detail = BuildAssetPathResolutionDetail(resolution);

    EXPECT_NE(detail.find("escaped search path yes"), std::string::npos);

    resolution.input_path = "/tmp/outside.png";
    resolution.resolved_path = "/tmp/outside.png";
    resolution.matched_search_path.clear();
    resolution.source = ResourcePathResolutionSource::Absolute;
    resolution.input_absolute = true;
    resolution.escaped_search_path = false;

    detail = BuildAssetPathResolutionDetail(resolution);

    EXPECT_NE(detail.find("source absolute"), std::string::npos);
    EXPECT_NE(detail.find("absolute reference yes"), std::string::npos);
}

TEST(AssetPreviewTest, ProjectsBoundsIntoPreviewCanvas) {
    const EditorAssetBoundsPreview preview = ProjectAssetBoundsPreview(
        -1.0f, -0.5f, -2.0f,
        3.0f, 1.5f, 2.0f,
        180.0f, 120.0f);

    ASSERT_TRUE(preview.valid);
    for (const EditorAssetBoundsPreviewPoint& corner : preview.corners) {
        EXPECT_GE(corner.x, 0.0f);
        EXPECT_LE(corner.x, 180.0f);
        EXPECT_GE(corner.y, 0.0f);
        EXPECT_LE(corner.y, 120.0f);
    }
}

TEST(AssetPreviewTest, ProjectsDegenerateBoundsAtCanvasCenter) {
    const EditorAssetBoundsPreview preview = ProjectAssetBoundsPreview(
        2.0f, 3.0f, 4.0f,
        2.0f, 3.0f, 4.0f,
        100.0f, 80.0f);

    ASSERT_TRUE(preview.valid);
    for (const EditorAssetBoundsPreviewPoint& corner : preview.corners) {
        EXPECT_FLOAT_EQ(corner.x, 50.0f);
        EXPECT_FLOAT_EQ(corner.y, 40.0f);
    }
}

TEST(AssetPreviewTest, RejectsUnavailableBoundsPreviewSpace) {
    EXPECT_FALSE(ProjectAssetBoundsPreview(
                     -1.0f, -1.0f, -1.0f,
                     1.0f, 1.0f, 1.0f,
                     0.0f, 80.0f)
                     .valid);
    EXPECT_FALSE(ProjectAssetBoundsPreview(
                     -1.0f, -1.0f, -1.0f,
                     1.0f, 1.0f, 1.0f,
                     120.0f, 0.0f)
                     .valid);
}

}  // namespace leisure::editor
