#include <leisure/editor/editor_document.h>
#include <leisure/editor/editor_project.h>
#include <leisure/editor/scene_serializer.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>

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
    entity.transform.position = Vec3(1.0f, 2.0f, 3.0f);
    entity.transform.rotation = Vec3(0.1f, 0.2f, 0.3f);
    entity.transform.scale = Vec3(1.5f, 2.0f, 2.5f);

    entity.has_mesh = true;
    entity.mesh.kind = "gltf";
    entity.mesh.name = "DamagedHelmet";
    entity.mesh.path = "models/DamagedHelmet.glb";
    entity.mesh.albedo_texture_path = "textures/albedo.png";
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
    entity.camera.fov = 0.9f;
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
    ExpectVec3Near(loaded->transform.position, entity.transform.position);
    ExpectVec3Near(loaded->transform.rotation, entity.transform.rotation);
    ExpectVec3Near(loaded->transform.scale, entity.transform.scale);

    ASSERT_TRUE(loaded->has_mesh);
    EXPECT_EQ(loaded->mesh.kind, entity.mesh.kind);
    EXPECT_EQ(loaded->mesh.name, entity.mesh.name);
    EXPECT_EQ(loaded->mesh.path, entity.mesh.path);
    EXPECT_EQ(loaded->mesh.albedo_texture_path,
              entity.mesh.albedo_texture_path);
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
    EXPECT_NEAR(loaded->camera.fov, entity.camera.fov, 0.0001f);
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
