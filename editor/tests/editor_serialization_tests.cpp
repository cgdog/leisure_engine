#include <leisure/editor/editor_document.h>
#include <leisure/editor/editor_project.h>
#include <leisure/editor/scene_serializer.h>
#include <leisure/serialization/save_system.h>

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

void ExpectVec3Near(const Vec3& actual, const Vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, 0.0001f);
    EXPECT_NEAR(actual.y, expected.y, 0.0001f);
    EXPECT_NEAR(actual.z, expected.z, 0.0001f);
}

void ExpectVec4Near(const Vec4& actual, const Vec4& expected) {
    EXPECT_NEAR(actual.x, expected.x, 0.0001f);
    EXPECT_NEAR(actual.y, expected.y, 0.0001f);
    EXPECT_NEAR(actual.z, expected.z, 0.0001f);
    EXPECT_NEAR(actual.w, expected.w, 0.0001f);
}

SerializationValue Vec3Value(float x, float y, float z) {
    SerializationValue value = SerializationValue::MakeArray();
    value.AsArray().emplace_back(x);
    value.AsArray().emplace_back(y);
    value.AsArray().emplace_back(z);
    return value;
}

}  // namespace

TEST(ProjectSerializerTest, SavesAndLoadsProjectFile) {
    const std::filesystem::path root = MakeTestDirectory("project_roundtrip");
    const std::filesystem::path project_file = EditorProjectFilePath(root);

    EditorProject project = EditorProject::CreateDefault(root);
    project.name = "Serialization Test";
    project.asset_root = "game_assets";
    project.startup_scene = "scenes/main.lescene";
    project.last_open_scene = "scenes/last_open.lescene";

    ProjectSerializer serializer;
    ProjectSaveResult save_result = serializer.Save(project_file, project);
    ASSERT_TRUE(save_result.success) << save_result.error;
    ASSERT_TRUE(std::filesystem::exists(project_file));

    ProjectLoadResult load_result = serializer.Load(project_file);
    ASSERT_TRUE(load_result.success) << load_result.error;
    EXPECT_FALSE(load_result.used_backup);
    EXPECT_EQ(load_result.project.name, project.name);
    EXPECT_EQ(load_result.project.root.lexically_normal(),
              root.lexically_normal());
    EXPECT_EQ(load_result.project.asset_root, project.asset_root);
    EXPECT_EQ(load_result.project.startup_scene, project.startup_scene);
    EXPECT_EQ(load_result.project.last_open_scene, project.last_open_scene);

    std::filesystem::remove_all(root);
}

TEST(ProjectPathTest, NormalizesProjectRootFromProjectFilePath) {
    const std::filesystem::path root = MakeTestDirectory("project_root_input");
    const std::filesystem::path project_file = EditorProjectFilePath(root);

    EXPECT_EQ(NormalizeProjectRootInput(root).lexically_normal(),
              root.lexically_normal());
    EXPECT_EQ(NormalizeProjectRootInput(project_file).lexically_normal(),
              root.lexically_normal());

    std::filesystem::remove_all(root);
}

TEST(ProjectPathTest, ResolvesAndStoresProjectRelativePaths) {
    const std::filesystem::path root =
        MakeTestDirectory("project_path_roundtrip");
    const std::filesystem::path relative_asset = "assets/textures/albedo.png";
    const std::filesystem::path absolute_asset = root / relative_asset;
    const std::filesystem::path external_asset =
        root.parent_path() / "outside_project" / "albedo.png";

    EXPECT_EQ(ResolveProjectPath(root, relative_asset),
              absolute_asset.lexically_normal());
    EXPECT_EQ(MakeProjectRelativePath(root, absolute_asset), relative_asset);
    EXPECT_EQ(MakeProjectRelativePath(root, external_asset),
              external_asset.lexically_normal());

    std::filesystem::remove_all(root);
}

TEST(ProjectPathTest, NormalizesRecentProjectList) {
    const std::filesystem::path root =
        MakeTestDirectory("recent_project_list");
    const std::filesystem::path project_a = root / "ProjectA";
    const std::filesystem::path project_b = root / "ProjectB";
    const std::filesystem::path project_c = root / "ProjectC";
    std::filesystem::create_directories(project_a);
    std::filesystem::create_directories(project_b);
    std::filesystem::create_directories(project_c);
    {
        std::ofstream file(EditorProjectFilePath(project_a),
                           std::ios::binary);
        file << "{}";
    }

    const std::vector<std::string> recent = NormalizeRecentProjectList(
        {
            EditorProjectFilePath(project_a).string(),
            "",
            project_b.string(),
            project_a.string(),
            project_c.string(),
        },
        2);

    ASSERT_EQ(recent.size(), 2u);
    EXPECT_EQ(recent[0], project_a.lexically_normal().string());
    EXPECT_EQ(recent[1], project_b.lexically_normal().string());

    std::filesystem::remove_all(root);
}

TEST(ProjectPathTest, AddsRecentProjectToFrontAndTrimsList) {
    const std::filesystem::path root =
        MakeTestDirectory("recent_project_add");
    const std::filesystem::path project_a = root / "ProjectA";
    const std::filesystem::path project_b = root / "ProjectB";
    const std::filesystem::path project_c = root / "ProjectC";
    const std::filesystem::path project_d = root / "ProjectD";
    std::filesystem::create_directories(project_a);
    std::filesystem::create_directories(project_b);
    std::filesystem::create_directories(project_c);
    std::filesystem::create_directories(project_d);
    {
        std::ofstream file(EditorProjectFilePath(project_a),
                           std::ios::binary);
        file << "{}";
    }

    std::vector<std::string> recent = {
        EditorProjectFilePath(project_a).string(),
        project_b.lexically_normal().string(),
        project_c.lexically_normal().string(),
    };

    AddRecentProjectPath(&recent, project_b, 3);
    EXPECT_EQ(recent,
              std::vector<std::string>({
                  project_b.lexically_normal().string(),
                  project_a.lexically_normal().string(),
                  project_c.lexically_normal().string(),
              }));

    AddRecentProjectPath(&recent, project_d, 3);
    EXPECT_EQ(recent,
              std::vector<std::string>({
                  project_d.lexically_normal().string(),
                  project_b.lexically_normal().string(),
                  project_a.lexically_normal().string(),
              }));

    AddRecentProjectPath(&recent, {}, 3);
    EXPECT_EQ(recent,
              std::vector<std::string>({
                  project_d.lexically_normal().string(),
                  project_b.lexically_normal().string(),
                  project_a.lexically_normal().string(),
              }));

    std::filesystem::remove_all(root);
}

TEST(ProjectPathTest, RemovesRecentProjectByNormalizedRoot) {
    const std::filesystem::path root =
        MakeTestDirectory("recent_project_remove");
    const std::filesystem::path project_a = root / "ProjectA";
    const std::filesystem::path project_b = root / "ProjectB";
    const std::filesystem::path project_c = root / "ProjectC";
    std::filesystem::create_directories(project_a);
    std::filesystem::create_directories(project_b);
    std::filesystem::create_directories(project_c);

    std::vector<std::string> recent = {
        project_a.lexically_normal().string(),
        project_b.lexically_normal().string(),
        project_c.lexically_normal().string(),
    };

    RemoveRecentProjectPath(&recent, EditorProjectFilePath(project_b));
    EXPECT_EQ(recent,
              std::vector<std::string>({
                  project_a.lexically_normal().string(),
                  project_c.lexically_normal().string(),
              }));

    RemoveRecentProjectPath(&recent, root / "MissingProject");
    EXPECT_EQ(recent,
              std::vector<std::string>({
                  project_a.lexically_normal().string(),
                  project_c.lexically_normal().string(),
              }));

    std::filesystem::remove_all(root);
}

TEST(EditorSettingsSerializerTest, SavesAndLoadsRecentProjects) {
    const std::filesystem::path root =
        MakeTestDirectory("editor_settings_roundtrip");
    const std::filesystem::path settings_path =
        root / "editor_settings.json";
    const std::filesystem::path project_a = root / "ProjectA";
    const std::filesystem::path project_b = root / "ProjectB";
    std::filesystem::create_directories(project_a);
    std::filesystem::create_directories(project_b);
    {
        std::ofstream file(EditorProjectFilePath(project_a),
                           std::ios::binary);
        file << "{}";
    }

    EditorSettings settings;
    settings.recent_projects = {
        EditorProjectFilePath(project_a).string(),
        project_b.string(),
        project_a.string(),
    };

    EditorSettingsSerializer serializer;
    const EditorSettingsSaveResult save_result =
        serializer.Save(settings_path, settings);
    ASSERT_TRUE(save_result.success) << save_result.error;

    const EditorSettingsLoadResult load_result =
        serializer.Load(settings_path);
    ASSERT_TRUE(load_result.success) << load_result.error;
    EXPECT_FALSE(load_result.used_backup);
    EXPECT_EQ(load_result.settings.recent_projects,
              std::vector<std::string>({
                  project_a.lexically_normal().string(),
                  project_b.lexically_normal().string(),
              }));

    std::filesystem::remove_all(root);
}

TEST(EditorSettingsSerializerTest, RejectsInvalidPayloads) {
    EditorSettings settings;
    EditorSettingsSerializer serializer;
    std::string error;

    EXPECT_FALSE(serializer.FromValue(
        SerializationValue::MakeArray(), &settings, &error));
    EXPECT_EQ(error, "Editor settings payload is not an object");
    EXPECT_FALSE(serializer.FromValue(
        SerializationValue::MakeObject(), nullptr, &error));
    EXPECT_EQ(error, "Editor settings output is null");
}

TEST(EditorSettingsFileDiagnosticTest, DescribesDirectoryLoadTargets) {
    const std::filesystem::path root =
        MakeTestDirectory("settings_file_diagnostic_load");

    const std::string diagnostic =
        BuildEditorSettingsFileOperationDiagnostic(
            EditorFileOperation::Load, root, "Save file does not exist");

    EXPECT_NE(diagnostic.find("Failed to load"), std::string::npos);
    EXPECT_NE(diagnostic.find(root.generic_string()), std::string::npos);
    EXPECT_NE(diagnostic.find("target type: directory"), std::string::npos);
    EXPECT_NE(diagnostic.find("choose a file path"), std::string::npos);

    std::filesystem::remove_all(root);
}

TEST(EditorSettingsSerializerTest, LoadFailureIncludesSettingsDiagnostic) {
    const std::filesystem::path root =
        MakeTestDirectory("settings_load_diagnostic");
    const std::filesystem::path settings_path =
        root / "missing" / "editor_settings.json";

    EditorSettingsSerializer serializer;
    const EditorSettingsLoadResult result = serializer.Load(settings_path);

    EXPECT_FALSE(result.success);
    EXPECT_NE(result.error.find("Failed to load"), std::string::npos);
    EXPECT_NE(result.error.find(settings_path.generic_string()),
              std::string::npos);
    EXPECT_NE(result.error.find("Target exists: no"), std::string::npos);
    EXPECT_NE(result.error.find("default settings"), std::string::npos);
    EXPECT_NE(result.error.find("editor_settings.json"), std::string::npos);

    std::filesystem::remove_all(root);
}

TEST(EditorSettingsSerializerTest,
     InvalidPayloadLoadIncludesSettingsDiagnostic) {
    const std::filesystem::path root =
        MakeTestDirectory("settings_invalid_payload");
    const std::filesystem::path settings_path =
        root / "editor_settings.json";

    SaveSystem save_system({
        .current_schema_version = 1,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    const SaveOperationResult save_result =
        save_system.Save(settings_path, SerializationValue::MakeArray());
    ASSERT_TRUE(save_result.success) << save_result.error;

    EditorSettingsSerializer serializer;
    const EditorSettingsLoadResult result = serializer.Load(settings_path);

    EXPECT_FALSE(result.success);
    EXPECT_NE(result.error.find("Failed to load"), std::string::npos);
    EXPECT_NE(result.error.find("Editor settings payload is not an object"),
              std::string::npos);
    EXPECT_NE(result.error.find("delete or repair editor_settings.json"),
              std::string::npos);

    std::filesystem::remove_all(root);
}

TEST(ProjectFileDiagnosticTest, DescribesDirectoryLoadTargets) {
    const std::filesystem::path root =
        MakeTestDirectory("project_file_diagnostic_load");

    const std::string diagnostic = BuildEditorFileOperationDiagnostic(
        EditorFileOperation::Load, root, "Save file does not exist");

    EXPECT_NE(diagnostic.find("Failed to load"), std::string::npos);
    EXPECT_NE(diagnostic.find(root.generic_string()), std::string::npos);
    EXPECT_NE(diagnostic.find("target type: directory"), std::string::npos);
    EXPECT_NE(
        diagnostic.find("choose a file path"),
        std::string::npos);

    std::filesystem::remove_all(root);
}

TEST(ProjectFileDiagnosticTest, DescribesSaveTargetsWithInvalidParent) {
    const std::filesystem::path root =
        MakeTestDirectory("project_file_diagnostic_save");
    const std::filesystem::path parent_file = root / "not_a_directory";
    {
        std::ofstream file(parent_file, std::ios::binary);
        file << "not a directory";
    }
    const std::filesystem::path target = parent_file / "scene.lescene";

    const std::string diagnostic = BuildEditorFileOperationDiagnostic(
        EditorFileOperation::Save, target,
        "Failed to create save directory");

    EXPECT_NE(diagnostic.find("Failed to save"), std::string::npos);
    EXPECT_NE(diagnostic.find(target.generic_string()), std::string::npos);
    EXPECT_NE(diagnostic.find("directory: no"), std::string::npos);
    EXPECT_NE(
        diagnostic.find("parent path is not a directory"),
        std::string::npos);

    std::filesystem::remove_all(root);
}

TEST(SceneSerializerTest, LoadFailureIncludesFileDiagnostic) {
    const std::filesystem::path root =
        MakeTestDirectory("scene_load_diagnostic");
    const std::filesystem::path missing_scene =
        root / "missing" / "scene.lescene";

    SceneSerializer serializer;
    SceneLoadResult result = serializer.Load(missing_scene);

    EXPECT_FALSE(result.success);
    EXPECT_NE(result.error.find("Failed to load"), std::string::npos);
    EXPECT_NE(result.error.find(missing_scene.generic_string()),
              std::string::npos);
    EXPECT_NE(result.error.find("Target exists: no"), std::string::npos);
    EXPECT_NE(
        result.error.find("verify the project root and scene path"),
        std::string::npos);

    std::filesystem::remove_all(root);
}

TEST(SceneSerializerTest, LoadsLegacyV1RotationFieldThroughMigration) {
    const std::filesystem::path root =
        MakeTestDirectory("scene_v1_rotation_migration");
    const std::filesystem::path scene_path = root / "legacy_scene.lescene";

    SerializationValue transform = SerializationValue::MakeObject();
    transform.Set("position", Vec3Value(1.0f, 2.0f, 3.0f));
    transform.Set("rotation", Vec3Value(0.25f, 0.5f, 0.75f));
    transform.Set("scale", Vec3Value(1.0f, 1.5f, 2.0f));

    SerializationValue entity = SerializationValue::MakeObject();
    entity.Set("id", "legacy-entity");
    entity.Set("name", "Legacy Entity");
    entity.Set("parent", "");
    entity.Set("visible", true);
    entity.Set("layer_mask", 3);
    entity.Set("transform", std::move(transform));
    entity.Set("components", SerializationValue::MakeObject());

    SerializationValue entities = SerializationValue::MakeArray();
    entities.AsArray().push_back(std::move(entity));

    SerializationValue payload = SerializationValue::MakeObject();
    payload.Set("name", "Legacy Scene");
    payload.Set("entities", std::move(entities));

    SaveSystem legacy_save_system({
        .current_schema_version = 1,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveOperationResult save_result =
        legacy_save_system.Save(scene_path, payload);
    ASSERT_TRUE(save_result.success) << save_result.error;

    SceneSerializer serializer;
    SceneLoadResult load_result = serializer.Load(scene_path);
    ASSERT_TRUE(load_result.success) << load_result.error;
    EXPECT_FALSE(load_result.document.IsDirty());
    EXPECT_EQ(load_result.document.GetName(), "Legacy Scene");

    const EditorEntity* loaded =
        load_result.document.FindEntity("legacy-entity");
    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(loaded->layer_mask, 3u);
    ExpectVec3Near(loaded->transform.position, Vec3(1.0f, 2.0f, 3.0f));
    ExpectVec3Near(loaded->transform.rotation, Vec3(0.25f, 0.5f, 0.75f));
    ExpectVec3Near(loaded->transform.scale, Vec3(1.0f, 1.5f, 2.0f));

    std::filesystem::remove_all(root);
}

TEST(SceneSerializerTest, LegacyMigrationFailureIncludesFileDiagnostic) {
    const std::filesystem::path root =
        MakeTestDirectory("scene_v1_migration_failure");
    const std::filesystem::path scene_path = root / "invalid_scene.lescene";

    SaveSystem legacy_save_system({
        .current_schema_version = 1,
        .engine_version = "0.0.1",
        .keep_backup = true,
    });
    SaveOperationResult save_result =
        legacy_save_system.Save(scene_path, SerializationValue::MakeArray());
    ASSERT_TRUE(save_result.success) << save_result.error;

    SceneSerializer serializer;
    SceneLoadResult load_result = serializer.Load(scene_path);

    EXPECT_FALSE(load_result.success);
    EXPECT_NE(load_result.error.find("Failed to load"), std::string::npos);
    EXPECT_NE(load_result.error.find(scene_path.generic_string()),
              std::string::npos);
    EXPECT_NE(load_result.error.find("Scene payload is not an object"),
              std::string::npos);

    std::filesystem::remove_all(root);
}

TEST(SceneSerializerTest, SavesAndLoadsDocumentWithEditorComponents) {
    const std::filesystem::path root = MakeTestDirectory("scene_roundtrip");
    const std::filesystem::path scene_path = root / "scene.lescene";

    EditorDocument document = EditorDocument::CreateDefault();
    document.SetName("Roundtrip Scene");

    EditorEnvironmentData environment;
    environment.enabled = true;
    environment.path = "env/studio.exr";
    environment.intensity = 1.75f;
    environment.cube_face_size = 256;
    environment.show_skybox = false;
    document.SetEnvironment(environment);

    EditorEntity entity;
    entity.id = "roundtrip-entity";
    entity.name = "Roundtrip Entity";
    entity.parent_id = "preview-cube";
    entity.visible = false;
    entity.layer_mask = 7;
    entity.editor_metadata["editor.note"] = "Needs polish";
    entity.editor_metadata["viewport.foldout"] = "open";
    entity.transform.position = Vec3(1.0f, 2.0f, 3.0f);
    entity.transform.rotation = Vec3(0.1f, 0.2f, 0.3f);
    entity.transform.scale = Vec3(1.5f, 2.0f, 2.5f);

    entity.has_mesh = true;
    entity.mesh.kind = "gltf";
    entity.mesh.name = "DamagedHelmet";
    entity.mesh.path = "models/DamagedHelmet.glb";
    entity.mesh.albedo_texture_path = "textures/albedo.png";
    entity.mesh.material_asset_path = "materials/paint.lematerial";
    entity.mesh.submesh = 3;
    entity.mesh.override_material = true;
    entity.mesh.base_color = Vec4(0.2f, 0.4f, 0.6f, 0.8f);
    entity.mesh.roughness = 0.35f;
    entity.mesh.metallic = 0.9f;

    entity.has_light = true;
    entity.light.type = EditorLightType::Spot;
    entity.light.color = Vec3(0.8f, 0.7f, 0.6f);
    entity.light.intensity = 4.0f;
    entity.light.direction = Vec3(0.0f, -1.0f, 0.25f);
    entity.light.position = Vec3(3.0f, 4.0f, 5.0f);
    entity.light.range = 12.0f;

    entity.has_camera = true;
    entity.camera.projection = EditorCameraProjection::Orthographic;
    entity.camera.fov = 0.9f;
    entity.camera.orthographic_size = 12.5f;
    entity.camera.near_plane = 0.02f;
    entity.camera.far_plane = 250.0f;

    entity.has_physics_body = true;
    entity.physics_body.motion_type = PhysicsMotionType::Dynamic;
    entity.physics_body.shape_type = PhysicsShapeType::Capsule;
    entity.physics_body.half_extents = Vec3(0.5f, 1.0f, 0.75f);
    entity.physics_body.radius = 0.4f;
    entity.physics_body.half_height = 1.1f;
    entity.physics_body.mass = 5.0f;
    entity.physics_body.friction = 0.25f;
    entity.physics_body.restitution = 0.6f;
    entity.physics_body.gravity_factor = 0.8f;
    entity.physics_body.continuous_collision = true;
    entity.physics_body.allow_sleeping = false;

    document.GetEntities().push_back(entity);
    ASSERT_TRUE(document.SetActiveCamera("roundtrip-entity"));

    SceneSerializer serializer;
    SceneSaveResult save_result = serializer.Save(scene_path, document);
    ASSERT_TRUE(save_result.success) << save_result.error;
    ASSERT_TRUE(std::filesystem::exists(scene_path));

    SceneLoadResult load_result = serializer.Load(scene_path);
    ASSERT_TRUE(load_result.success) << load_result.error;
    EXPECT_FALSE(load_result.used_backup);
    EXPECT_FALSE(load_result.document.IsDirty());
    EXPECT_EQ(load_result.document.GetName(), "Roundtrip Scene");
    EXPECT_EQ(load_result.document.GetActiveCameraId(), "roundtrip-entity");

    const EditorEnvironmentData& loaded_environment =
        load_result.document.GetEnvironment();
    EXPECT_TRUE(loaded_environment.enabled);
    EXPECT_EQ(loaded_environment.path, environment.path);
    EXPECT_NEAR(loaded_environment.intensity, environment.intensity, 0.0001f);
    EXPECT_EQ(loaded_environment.cube_face_size, environment.cube_face_size);
    EXPECT_EQ(loaded_environment.show_skybox, environment.show_skybox);

    const EditorEntity* loaded =
        load_result.document.FindEntity("roundtrip-entity");
    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(loaded->name, entity.name);
    EXPECT_EQ(loaded->parent_id, entity.parent_id);
    EXPECT_EQ(loaded->visible, entity.visible);
    EXPECT_EQ(loaded->layer_mask, entity.layer_mask);
    EXPECT_EQ(loaded->editor_metadata, entity.editor_metadata);
    ExpectVec3Near(loaded->transform.position, entity.transform.position);
    ExpectVec3Near(loaded->transform.rotation, entity.transform.rotation);
    ExpectVec3Near(loaded->transform.scale, entity.transform.scale);

    ASSERT_TRUE(loaded->has_mesh);
    EXPECT_EQ(loaded->mesh.kind, entity.mesh.kind);
    EXPECT_EQ(loaded->mesh.name, entity.mesh.name);
    EXPECT_EQ(loaded->mesh.path, entity.mesh.path);
    EXPECT_EQ(loaded->mesh.albedo_texture_path,
              entity.mesh.albedo_texture_path);
    EXPECT_EQ(loaded->mesh.material_asset_path,
              entity.mesh.material_asset_path);
    EXPECT_EQ(loaded->mesh.submesh, entity.mesh.submesh);
    EXPECT_EQ(loaded->mesh.override_material, entity.mesh.override_material);
    ExpectVec4Near(loaded->mesh.base_color, entity.mesh.base_color);
    EXPECT_NEAR(loaded->mesh.roughness, entity.mesh.roughness, 0.0001f);
    EXPECT_NEAR(loaded->mesh.metallic, entity.mesh.metallic, 0.0001f);

    ASSERT_TRUE(loaded->has_light);
    EXPECT_EQ(loaded->light.type, entity.light.type);
    ExpectVec3Near(loaded->light.color, entity.light.color);
    EXPECT_NEAR(loaded->light.intensity, entity.light.intensity, 0.0001f);
    ExpectVec3Near(loaded->light.direction, entity.light.direction);
    ExpectVec3Near(loaded->light.position, entity.light.position);
    EXPECT_NEAR(loaded->light.range, entity.light.range, 0.0001f);

    ASSERT_TRUE(loaded->has_camera);
    EXPECT_EQ(loaded->camera.projection, entity.camera.projection);
    EXPECT_NEAR(loaded->camera.fov, entity.camera.fov, 0.0001f);
    EXPECT_NEAR(
        loaded->camera.orthographic_size,
        entity.camera.orthographic_size, 0.0001f);
    EXPECT_NEAR(loaded->camera.near_plane, entity.camera.near_plane, 0.0001f);
    EXPECT_NEAR(loaded->camera.far_plane, entity.camera.far_plane, 0.0001f);

    ASSERT_TRUE(loaded->has_physics_body);
    EXPECT_EQ(loaded->physics_body.motion_type,
              entity.physics_body.motion_type);
    EXPECT_EQ(loaded->physics_body.shape_type, entity.physics_body.shape_type);
    ExpectVec3Near(
        loaded->physics_body.half_extents, entity.physics_body.half_extents);
    EXPECT_NEAR(
        loaded->physics_body.radius, entity.physics_body.radius, 0.0001f);
    EXPECT_NEAR(loaded->physics_body.half_height,
                entity.physics_body.half_height, 0.0001f);
    EXPECT_NEAR(loaded->physics_body.mass, entity.physics_body.mass, 0.0001f);
    EXPECT_NEAR(
        loaded->physics_body.friction, entity.physics_body.friction, 0.0001f);
    EXPECT_NEAR(loaded->physics_body.restitution,
                entity.physics_body.restitution, 0.0001f);
    EXPECT_NEAR(loaded->physics_body.gravity_factor,
                entity.physics_body.gravity_factor, 0.0001f);
    EXPECT_EQ(loaded->physics_body.continuous_collision,
              entity.physics_body.continuous_collision);
    EXPECT_EQ(loaded->physics_body.allow_sleeping,
              entity.physics_body.allow_sleeping);

    std::filesystem::remove_all(root);
}

}  // namespace leisure::editor
