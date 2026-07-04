#include <leisure/editor/editor_material_asset.h>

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

}  // namespace

TEST(EditorMaterialAssetTest, RoundTripsMaterialAsset) {
    const std::filesystem::path root =
        MakeTestDirectory("material_asset_roundtrip");
    const std::filesystem::path path = root / "materials" / "paint.lematerial";
    std::filesystem::create_directories(path.parent_path());

    EditorMaterialAsset material;
    material.name = "Paint";
    material.base_color = Vec4(0.2f, 0.4f, 0.8f, 0.9f);
    material.roughness = 0.35f;
    material.metallic = 0.75f;
    material.albedo_texture_path = "textures/paint.png";

    EditorMaterialAssetSerializer serializer;
    const EditorMaterialAssetSaveResult save_result =
        serializer.Save(path, material);
    ASSERT_TRUE(save_result.success) << save_result.error;

    const EditorMaterialAssetLoadResult load_result =
        serializer.Load(path);
    ASSERT_TRUE(load_result.success) << load_result.error;

    EXPECT_EQ(load_result.material.name, "Paint");
    EXPECT_FLOAT_EQ(load_result.material.base_color.x, 0.2f);
    EXPECT_FLOAT_EQ(load_result.material.base_color.y, 0.4f);
    EXPECT_FLOAT_EQ(load_result.material.base_color.z, 0.8f);
    EXPECT_FLOAT_EQ(load_result.material.base_color.w, 0.9f);
    EXPECT_FLOAT_EQ(load_result.material.roughness, 0.35f);
    EXPECT_FLOAT_EQ(load_result.material.metallic, 0.75f);
    EXPECT_EQ(load_result.material.albedo_texture_path,
              "textures/paint.png");

    std::filesystem::remove_all(root);
}

TEST(EditorMaterialAssetTest, SavesUpdatedMaterialAssetOverExistingFile) {
    const std::filesystem::path root =
        MakeTestDirectory("material_asset_update");
    const std::filesystem::path path = root / "materials" / "paint.lematerial";
    std::filesystem::create_directories(path.parent_path());

    EditorMaterialAsset material;
    material.name = "Paint";
    material.base_color = Vec4(0.2f, 0.4f, 0.8f, 1.0f);
    material.roughness = 0.35f;
    material.metallic = 0.25f;

    EditorMaterialAssetSerializer serializer;
    EditorMaterialAssetSaveResult save_result =
        serializer.Save(path, material);
    ASSERT_TRUE(save_result.success) << save_result.error;

    material.name = "Updated Paint";
    material.base_color = Vec4(0.9f, 0.7f, 0.2f, 1.0f);
    material.roughness = 0.8f;
    material.metallic = 0.6f;
    material.albedo_texture_path = "textures/updated.png";
    save_result = serializer.Save(path, material);
    ASSERT_TRUE(save_result.success) << save_result.error;

    const EditorMaterialAssetLoadResult load_result =
        serializer.Load(path);
    ASSERT_TRUE(load_result.success) << load_result.error;

    EXPECT_EQ(load_result.material.name, "Updated Paint");
    EXPECT_FLOAT_EQ(load_result.material.base_color.x, 0.9f);
    EXPECT_FLOAT_EQ(load_result.material.base_color.y, 0.7f);
    EXPECT_FLOAT_EQ(load_result.material.base_color.z, 0.2f);
    EXPECT_FLOAT_EQ(load_result.material.roughness, 0.8f);
    EXPECT_FLOAT_EQ(load_result.material.metallic, 0.6f);
    EXPECT_EQ(load_result.material.albedo_texture_path,
              "textures/updated.png");

    std::filesystem::remove_all(root);
}

TEST(EditorMaterialAssetTest, ClampsLoadedMaterialValues) {
    SerializationValue value = SerializationValue::MakeObject();
    value.Set("name", "");

    SerializationValue color = SerializationValue::MakeArray();
    color.AsArray().emplace_back(-1.0f);
    color.AsArray().emplace_back(0.5f);
    color.AsArray().emplace_back(2.0f);
    color.AsArray().emplace_back(1.5f);
    value.Set("base_color", std::move(color));
    value.Set("roughness", -5.0f);
    value.Set("metallic", 9.0f);

    EditorMaterialAsset material;
    EditorMaterialAssetSerializer serializer;
    std::string error;
    ASSERT_TRUE(serializer.FromValue(value, &material, &error)) << error;

    EXPECT_EQ(material.name, "Material");
    EXPECT_FLOAT_EQ(material.base_color.x, 0.0f);
    EXPECT_FLOAT_EQ(material.base_color.y, 0.5f);
    EXPECT_FLOAT_EQ(material.base_color.z, 1.0f);
    EXPECT_FLOAT_EQ(material.base_color.w, 1.0f);
    EXPECT_FLOAT_EQ(material.roughness, 0.04f);
    EXPECT_FLOAT_EQ(material.metallic, 1.0f);
}

TEST(EditorMaterialAssetTest, RejectsInvalidPayloads) {
    EditorMaterialAsset material;
    EditorMaterialAssetSerializer serializer;
    std::string error;

    EXPECT_FALSE(serializer.FromValue(
        SerializationValue::MakeArray(), &material, &error));
    EXPECT_EQ(error, "Material payload is not an object");
    EXPECT_FALSE(serializer.FromValue(
        SerializationValue::MakeObject(), nullptr, &error));
    EXPECT_EQ(error, "Material output is null");
}

TEST(EditorMaterialAssetTest, NamesMaterialAssetPropertyTypes) {
    EXPECT_EQ(EditorMaterialAssetPropertyTypeName(
                  EditorMaterialAssetPropertyType::Text),
              "Text");
    EXPECT_EQ(EditorMaterialAssetPropertyTypeName(
                  EditorMaterialAssetPropertyType::Color),
              "Color");
    EXPECT_EQ(EditorMaterialAssetPropertyTypeName(
                  EditorMaterialAssetPropertyType::Float),
              "Float");
    EXPECT_EQ(EditorMaterialAssetPropertyTypeName(
                  EditorMaterialAssetPropertyType::TexturePath),
              "Texture Path");
    EXPECT_EQ(EditorMaterialAssetPropertyTypeName(
                  static_cast<EditorMaterialAssetPropertyType>(999)),
              "Unknown");
}

TEST(EditorMaterialAssetTest, DescribesEditableMaterialAssetProperties) {
    const std::vector<EditorMaterialAssetPropertyDescriptor> descriptors =
        DescribeEditorMaterialAssetProperties();

    ASSERT_EQ(descriptors.size(), 5u);
    EXPECT_EQ(descriptors[0].label, "Name");
    EXPECT_EQ(descriptors[0].storage_key, "name");
    EXPECT_EQ(descriptors[0].type,
              EditorMaterialAssetPropertyType::Text);
    EXPECT_FALSE(descriptors[0].has_range);

    EXPECT_EQ(descriptors[1].label, "Base Color");
    EXPECT_EQ(descriptors[1].storage_key, "base_color");
    EXPECT_EQ(descriptors[1].type,
              EditorMaterialAssetPropertyType::Color);
    EXPECT_TRUE(descriptors[1].has_range);
    EXPECT_FLOAT_EQ(descriptors[1].min_value, 0.0f);
    EXPECT_FLOAT_EQ(descriptors[1].max_value, 1.0f);

    EXPECT_EQ(descriptors[2].label, "Roughness");
    EXPECT_EQ(descriptors[2].storage_key, "roughness");
    EXPECT_EQ(descriptors[2].type,
              EditorMaterialAssetPropertyType::Float);
    EXPECT_TRUE(descriptors[2].has_range);
    EXPECT_FLOAT_EQ(descriptors[2].min_value, 0.04f);
    EXPECT_FLOAT_EQ(descriptors[2].max_value, 1.0f);

    EXPECT_EQ(descriptors[3].label, "Metallic");
    EXPECT_EQ(descriptors[3].storage_key, "metallic");
    EXPECT_EQ(descriptors[3].type,
              EditorMaterialAssetPropertyType::Float);
    EXPECT_TRUE(descriptors[3].has_range);
    EXPECT_FLOAT_EQ(descriptors[3].min_value, 0.0f);
    EXPECT_FLOAT_EQ(descriptors[3].max_value, 1.0f);

    EXPECT_EQ(descriptors[4].label, "Albedo Texture");
    EXPECT_EQ(descriptors[4].storage_key, "albedo_texture_path");
    EXPECT_EQ(descriptors[4].type,
              EditorMaterialAssetPropertyType::TexturePath);
    EXPECT_FALSE(descriptors[4].has_range);
}

TEST(EditorMaterialAssetTest, AppliesMaterialToProceduralMesh) {
    EditorMaterialAsset material;
    material.base_color = Vec4(0.1f, 0.2f, 0.3f, 0.4f);
    material.roughness = 0.25f;
    material.metallic = 0.5f;
    material.albedo_texture_path = "textures/paint.png";

    EditorMeshComponentData mesh;
    mesh.kind = "procedural";

    ASSERT_TRUE(ApplyMaterialAssetToMesh(
        &mesh, material, "materials/paint.lematerial"));

    EXPECT_EQ(mesh.material_asset_path, "materials/paint.lematerial");
    EXPECT_EQ(mesh.albedo_texture_path, "textures/paint.png");
    EXPECT_FLOAT_EQ(mesh.base_color.x, 0.1f);
    EXPECT_FLOAT_EQ(mesh.base_color.y, 0.2f);
    EXPECT_FLOAT_EQ(mesh.base_color.z, 0.3f);
    EXPECT_FLOAT_EQ(mesh.base_color.w, 0.4f);
    EXPECT_FLOAT_EQ(mesh.roughness, 0.25f);
    EXPECT_FLOAT_EQ(mesh.metallic, 0.5f);
}

TEST(EditorMaterialAssetTest, AppliesMaterialToGltfMeshAsOverride) {
    EditorMaterialAsset material;
    material.base_color = Vec4(0.9f, 0.8f, 0.7f, 1.0f);
    material.roughness = 0.45f;
    material.metallic = 0.2f;
    material.albedo_texture_path = "textures/ignored.png";

    EditorMeshComponentData mesh;
    mesh.kind = "gltf";
    mesh.override_material = false;
    mesh.albedo_texture_path = "textures/existing.png";

    ASSERT_TRUE(ApplyMaterialAssetToMesh(
        &mesh, material, "materials/helmet.lematerial"));

    EXPECT_TRUE(mesh.override_material);
    EXPECT_EQ(mesh.material_asset_path, "materials/helmet.lematerial");
    EXPECT_EQ(mesh.albedo_texture_path, "textures/existing.png");
    EXPECT_FLOAT_EQ(mesh.base_color.x, 0.9f);
    EXPECT_FLOAT_EQ(mesh.base_color.y, 0.8f);
    EXPECT_FLOAT_EQ(mesh.base_color.z, 0.7f);
    EXPECT_FLOAT_EQ(mesh.base_color.w, 1.0f);
    EXPECT_FLOAT_EQ(mesh.roughness, 0.45f);
    EXPECT_FLOAT_EQ(mesh.metallic, 0.2f);
}

TEST(EditorMaterialAssetTest, RejectsNullMeshApplyTarget) {
    EditorMaterialAsset material;
    EXPECT_FALSE(ApplyMaterialAssetToMesh(
        nullptr, material, "materials/null.lematerial"));
}

TEST(EditorMaterialAssetTest, AppliesMaterialToMatchingDocumentMeshes) {
    EditorDocument document;

    EditorEntity& floor = document.CreateEntity("Floor");
    const EditorEntityId floor_id = floor.id;
    EditorMeshComponentData floor_mesh;
    floor_mesh.kind = "procedural";
    floor_mesh.material_asset_path = "materials/Paint.lematerial";
    ASSERT_TRUE(document.AddMeshComponent(floor_id, floor_mesh));

    EditorEntity& helmet = document.CreateEntity("Helmet");
    const EditorEntityId helmet_id = helmet.id;
    EditorMeshComponentData helmet_mesh;
    helmet_mesh.kind = "gltf";
    helmet_mesh.material_asset_path =
        "materials/../materials/Paint.lematerial";
    helmet_mesh.override_material = false;
    helmet_mesh.albedo_texture_path = "textures/original.png";
    ASSERT_TRUE(document.AddMeshComponent(helmet_id, helmet_mesh));

    EditorEntity& other = document.CreateEntity("Other");
    const EditorEntityId other_id = other.id;
    EditorMeshComponentData other_mesh;
    other_mesh.kind = "procedural";
    other_mesh.material_asset_path = "materials/Other.lematerial";
    other_mesh.base_color = Vec4(0.0f, 0.0f, 0.0f, 1.0f);
    ASSERT_TRUE(document.AddMeshComponent(other_id, other_mesh));

    EditorMaterialAsset material;
    material.base_color = Vec4(0.8f, 0.6f, 0.4f, 1.0f);
    material.roughness = 0.2f;
    material.metallic = 0.9f;
    material.albedo_texture_path = "textures/paint.png";

    const size_t applied_count = ApplyMaterialAssetToDocumentMeshes(
        &document, material, "materials/Paint.lematerial");

    EXPECT_EQ(applied_count, 2u);

    const EditorEntity* updated_floor = document.FindEntity(floor_id);
    ASSERT_NE(updated_floor, nullptr);
    EXPECT_EQ(updated_floor->mesh.material_asset_path,
              "materials/Paint.lematerial");
    EXPECT_EQ(updated_floor->mesh.albedo_texture_path,
              "textures/paint.png");
    EXPECT_FLOAT_EQ(updated_floor->mesh.base_color.x, 0.8f);
    EXPECT_FLOAT_EQ(updated_floor->mesh.roughness, 0.2f);
    EXPECT_FLOAT_EQ(updated_floor->mesh.metallic, 0.9f);

    const EditorEntity* updated_helmet = document.FindEntity(helmet_id);
    ASSERT_NE(updated_helmet, nullptr);
    EXPECT_TRUE(updated_helmet->mesh.override_material);
    EXPECT_EQ(updated_helmet->mesh.material_asset_path,
              "materials/Paint.lematerial");
    EXPECT_EQ(updated_helmet->mesh.albedo_texture_path,
              "textures/original.png");
    EXPECT_FLOAT_EQ(updated_helmet->mesh.base_color.x, 0.8f);
    EXPECT_FLOAT_EQ(updated_helmet->mesh.roughness, 0.2f);
    EXPECT_FLOAT_EQ(updated_helmet->mesh.metallic, 0.9f);

    const EditorEntity* unchanged_other = document.FindEntity(other_id);
    ASSERT_NE(unchanged_other, nullptr);
    EXPECT_EQ(unchanged_other->mesh.material_asset_path,
              "materials/Other.lematerial");
    EXPECT_FLOAT_EQ(unchanged_other->mesh.base_color.x, 0.0f);
}

TEST(EditorMaterialAssetTest, RejectsInvalidDocumentApplyTargets) {
    EditorMaterialAsset material;
    EditorDocument document;
    EXPECT_EQ(ApplyMaterialAssetToDocumentMeshes(
                  nullptr, material, "materials/null.lematerial"),
              0u);
    EXPECT_EQ(ApplyMaterialAssetToDocumentMeshes(&document, material, ""),
              0u);
}

TEST(EditorMaterialAssetTest, CreatesMaterialAssetFromProceduralMesh) {
    EditorMeshComponentData mesh;
    mesh.kind = "procedural";
    mesh.base_color = Vec4(0.2f, 0.3f, 0.4f, 0.8f);
    mesh.roughness = 0.55f;
    mesh.metallic = 0.15f;
    mesh.albedo_texture_path = "textures/floor.png";

    const EditorMaterialAsset material =
        MaterialAssetFromMesh(mesh, "Floor Paint");

    EXPECT_EQ(material.name, "Floor Paint");
    EXPECT_EQ(material.albedo_texture_path, "textures/floor.png");
    EXPECT_FLOAT_EQ(material.base_color.x, 0.2f);
    EXPECT_FLOAT_EQ(material.base_color.y, 0.3f);
    EXPECT_FLOAT_EQ(material.base_color.z, 0.4f);
    EXPECT_FLOAT_EQ(material.base_color.w, 0.8f);
    EXPECT_FLOAT_EQ(material.roughness, 0.55f);
    EXPECT_FLOAT_EQ(material.metallic, 0.15f);
}

TEST(EditorMaterialAssetTest, CreatesMaterialAssetFromGltfMeshWithoutAlbedo) {
    EditorMeshComponentData mesh;
    mesh.kind = "gltf";
    mesh.base_color = Vec4(0.7f, 0.6f, 0.5f, 1.0f);
    mesh.roughness = 0.25f;
    mesh.metallic = 0.85f;
    mesh.albedo_texture_path = "textures/source.png";

    const EditorMaterialAsset material =
        MaterialAssetFromMesh(mesh, "");

    EXPECT_EQ(material.name, "Material");
    EXPECT_TRUE(material.albedo_texture_path.empty());
    EXPECT_FLOAT_EQ(material.base_color.x, 0.7f);
    EXPECT_FLOAT_EQ(material.base_color.y, 0.6f);
    EXPECT_FLOAT_EQ(material.base_color.z, 0.5f);
    EXPECT_FLOAT_EQ(material.roughness, 0.25f);
    EXPECT_FLOAT_EQ(material.metallic, 0.85f);
}

TEST(EditorMaterialAssetTest, CreatesMaterialAssetFromTexturePath) {
    const EditorMaterialAsset material =
        MaterialAssetFromTexture("textures/Wood Base.png");

    EXPECT_EQ(material.name, "Wood Base");
    EXPECT_EQ(material.albedo_texture_path, "textures/Wood Base.png");
    EXPECT_FLOAT_EQ(material.base_color.x, 1.0f);
    EXPECT_FLOAT_EQ(material.roughness, 0.6f);
    EXPECT_FLOAT_EQ(material.metallic, 0.0f);
}

TEST(EditorMaterialAssetTest, CreatesMaterialAssetFromTextureWithName) {
    const EditorMaterialAsset material =
        MaterialAssetFromTexture("textures/paint/../paint/base.png",
                                 "Painted Wall");

    EXPECT_EQ(material.name, "Painted Wall");
    EXPECT_EQ(material.albedo_texture_path, "textures/paint/base.png");
}

TEST(EditorMaterialAssetTest, BuildsSafeMaterialAssetFileName) {
    EXPECT_EQ(BuildMaterialAssetFileName("Hero Paint!"),
              "Hero_Paint.lematerial");
    EXPECT_EQ(BuildMaterialAssetFileName("  ***  "),
              "material.lematerial");
    EXPECT_EQ(BuildMaterialAssetFileName("mat-01_brush"),
              "mat-01_brush.lematerial");
}

TEST(EditorMaterialAssetTest, BuildsDuplicatedMaterialAssetName) {
    EXPECT_EQ(BuildDuplicatedMaterialAssetName("Hero Paint"),
              "Hero Paint Copy");
    EXPECT_EQ(BuildDuplicatedMaterialAssetName("  Trimmed Paint  "),
              "Trimmed Paint Copy");
    EXPECT_EQ(BuildDuplicatedMaterialAssetName(" \t "),
              "Material Copy");
}

TEST(EditorMaterialAssetTest, BuildsUniqueMaterialAssetPath) {
    const std::filesystem::path root =
        MakeTestDirectory("material_asset_unique_path");

    const std::filesystem::path first =
        BuildUniqueMaterialAssetPath(root, "Hero Paint!");
    EXPECT_EQ(first.filename().generic_string(), "Hero_Paint.lematerial");

    std::ofstream(first).put('\n');

    const std::filesystem::path second =
        BuildUniqueMaterialAssetPath(root, "Hero Paint!");
    EXPECT_EQ(second.filename().generic_string(), "Hero_Paint_2.lematerial");
}

TEST(EditorMaterialAssetTest, BuildsDirtyDraftActionMessages) {
    EXPECT_EQ(BuildMaterialAssetDirtyDraftMessage("opening a project"),
              "Save or discard material changes before opening a project");
    EXPECT_EQ(BuildMaterialAssetDirtyDraftMessage(""),
              "Save or discard material changes");
}

TEST(EditorMaterialAssetTest, MaterialDraftCleanActionsAreEnabled) {
    EXPECT_TRUE(DecideMaterialAssetDraftAction(
                    EditorMaterialAssetDraftAction::ApplyToSelection,
                    false, true)
                    .enabled);
    EXPECT_TRUE(DecideMaterialAssetDraftAction(
                    EditorMaterialAssetDraftAction::SelectAlbedoTexture,
                    false)
                    .enabled);
    EXPECT_TRUE(DecideMaterialAssetDraftAction(
                    EditorMaterialAssetDraftAction::ReloadSceneReferences,
                    false)
                    .enabled);
    EXPECT_TRUE(DecideMaterialAssetDraftAction(
                    EditorMaterialAssetDraftAction::ValidateAsset,
                    false)
                    .enabled);
    EXPECT_TRUE(DecideMaterialAssetDraftAction(
                    EditorMaterialAssetDraftAction::CreateNewMaterial,
                    false)
                    .enabled);
    EXPECT_TRUE(DecideMaterialAssetDraftAction(
                    EditorMaterialAssetDraftAction::DuplicateMaterialAsset,
                    false)
                    .enabled);
}

TEST(EditorMaterialAssetTest, MaterialDraftDirtyBlocksStaleActions) {
    const EditorMaterialAssetDraftActionDecision apply =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::ApplyToSelection,
            true, true);
    EXPECT_FALSE(apply.enabled);
    EXPECT_EQ(apply.disabled_tooltip,
              "Save or discard material changes before applying");
    EXPECT_EQ(apply.inline_message,
              "Save or discard material changes before applying");

    const EditorMaterialAssetDraftActionDecision select_albedo =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::SelectAlbedoTexture,
            true);
    EXPECT_FALSE(select_albedo.enabled);
    EXPECT_EQ(select_albedo.disabled_tooltip,
              "Save or discard material changes before selecting albedo");
    EXPECT_EQ(select_albedo.inline_message,
              "Save or discard changes before selecting albedo texture");

    const EditorMaterialAssetDraftActionDecision reload =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::ReloadSceneReferences,
            true);
    EXPECT_FALSE(reload.enabled);
    EXPECT_EQ(reload.disabled_tooltip,
              "Save or discard material changes before reloading references");
    EXPECT_EQ(reload.inline_message,
              "Save or discard changes before reloading scene references");

    const EditorMaterialAssetDraftActionDecision validate =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::ValidateAsset,
            true);
    EXPECT_FALSE(validate.enabled);
    EXPECT_EQ(validate.inline_message,
              "Save or discard material changes before validating");

    const EditorMaterialAssetDraftActionDecision create =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::CreateNewMaterial,
            true);
    EXPECT_FALSE(create.enabled);
    EXPECT_EQ(create.inline_message,
              "Save or discard material changes before creating a new material");

    const EditorMaterialAssetDraftActionDecision duplicate =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::DuplicateMaterialAsset,
            true);
    EXPECT_FALSE(duplicate.enabled);
    EXPECT_EQ(duplicate.disabled_tooltip,
              "Save or discard material changes before duplicating");
    EXPECT_EQ(duplicate.inline_message,
              "Save or discard material changes before duplicating");
}

TEST(EditorMaterialAssetTest, MaterialDraftCleanDisablesSaveOnlyActions) {
    const EditorMaterialAssetDraftActionDecision save =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::SaveChanges,
            false);
    EXPECT_FALSE(save.enabled);
    EXPECT_EQ(save.disabled_tooltip, "No material changes to save");

    const EditorMaterialAssetDraftActionDecision save_reload =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::SaveAndReloadReferences,
            false);
    EXPECT_FALSE(save_reload.enabled);
    EXPECT_EQ(save_reload.disabled_tooltip,
              "No material changes to save and reload");

    const EditorMaterialAssetDraftActionDecision save_apply =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::SaveAndApplyToSelection,
            false);
    EXPECT_FALSE(save_apply.enabled);
    EXPECT_EQ(save_apply.disabled_tooltip,
              "No material changes to save and apply");

    const EditorMaterialAssetDraftActionDecision discard =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::DiscardChanges,
            false);
    EXPECT_FALSE(discard.enabled);
    EXPECT_EQ(discard.disabled_tooltip, "No material changes to discard");

    EXPECT_TRUE(DecideMaterialAssetDraftAction(
                    EditorMaterialAssetDraftAction::SaveChanges,
                    true)
                    .enabled);
}

TEST(EditorMaterialAssetTest, MaterialDraftApplyPreservesPlayModePriority) {
    const EditorMaterialAssetDraftActionDecision clean_play =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::ApplyToSelection,
            false, false);
    EXPECT_FALSE(clean_play.enabled);
    EXPECT_EQ(clean_play.disabled_tooltip,
              "Scene editing is disabled in Play Mode");
    EXPECT_TRUE(clean_play.inline_message.empty());

    const EditorMaterialAssetDraftActionDecision dirty_play =
        DecideMaterialAssetDraftAction(
            EditorMaterialAssetDraftAction::ApplyToSelection,
            true, false);
    EXPECT_FALSE(dirty_play.enabled);
    EXPECT_EQ(dirty_play.disabled_tooltip,
              "Save or discard material changes before applying");
    EXPECT_TRUE(dirty_play.inline_message.empty());
}

}  // namespace leisure::editor
