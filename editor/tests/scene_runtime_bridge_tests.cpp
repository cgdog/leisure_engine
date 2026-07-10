#include <leisure/editor/scene_runtime_bridge.h>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include <leisure/core/resource_manager.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/physics/physics_world.h>
#include <leisure/render/shader.h>
#include <leisure/scene/camera_component.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/scene.h>

namespace leisure::editor {
namespace {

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

size_t RootNodeCount(const Scene& scene) {
    size_t count = 0;
    scene.ForEachRootNode([&count](const SceneNode&) { ++count; });
    return count;
}

size_t ChildCount(const SceneNode& node) {
    size_t count = 0;
    node.ForEachChild([&count](const SceneNode&) { ++count; });
    return count;
}

bool HasChild(const SceneNode& parent, const SceneNode* expected) {
    bool found = false;
    parent.ForEachChild([&](const SceneNode& child) {
        found = found || &child == expected;
    });
    return found;
}

template <typename T>
T ReadMaterialValue(const MaterialParameters& material, const std::string& name,
                    ShaderPropertyType expected_type) {
    T result{};
    const MaterialValue* value = material.GetValue(name);
    EXPECT_NE(value, nullptr);
    if (!value) {
        return result;
    }
    EXPECT_EQ(value->type, expected_type);
    EXPECT_EQ(value->data.size(), sizeof(T));
    if (value->type != expected_type || value->data.size() != sizeof(T)) {
        return result;
    }
    std::memcpy(&result, value->data.data(), sizeof(T));
    return result;
}

std::filesystem::path MakeTestDirectory(std::string name) {
    const auto stamp =
        std::chrono::steady_clock::now().time_since_epoch().count();
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("leisure_editor_bridge_" + name + "_" + std::to_string(stamp));
    std::filesystem::create_directories(path);
    return path;
}

bool RebuildBridge(EditorDocument* document, Scene* scene,
                   RenderAssetManager* assets,
                   SceneRuntimeBridge* bridge) {
    SceneRuntimeBridgeContext context;
    context.scene = scene;
    context.assets = assets;
    std::string error;
    return bridge->Rebuild(*document, context, &error);
}

}  // namespace

TEST(SceneRuntimeBridgeTest, SyncEntityBasicsUpdatesExistingRuntimeNode) {
    EditorDocument document;
    EditorEntity entity;
    entity.id = "entity";
    entity.name = "Entity";
    entity.layer_mask = 1;
    entity.transform.position = Vec3(1.0f, 2.0f, 3.0f);
    document.GetEntities().push_back(entity);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    SceneRuntimeBridge bridge;
    ASSERT_TRUE(RebuildBridge(&document, &scene, &assets, &bridge));

    SceneNode* node = bridge.ResolveNode("entity");
    ASSERT_NE(node, nullptr);
    ASSERT_EQ(scene.GetNodeCount(), 1u);

    EditorEntity* edited = document.FindEntity("entity");
    ASSERT_NE(edited, nullptr);
    edited->name = "Renamed";
    edited->visible = false;
    edited->layer_mask = 4;
    edited->transform.position = Vec3(-2.0f, 0.5f, 7.0f);
    edited->transform.scale = Vec3(2.0f, 3.0f, 4.0f);

    ASSERT_TRUE(bridge.SyncEntityBasics(*edited));

    EXPECT_EQ(bridge.ResolveNode("entity"), node);
    EXPECT_EQ(scene.GetNodeCount(), 1u);
    EXPECT_EQ(node->GetName(), "Renamed");
    EXPECT_FALSE(node->IsVisible());
    EXPECT_EQ(node->GetLayerMask(), 4u);
    ExpectVec3Near(node->GetTransform().GetLocalPosition(),
                   Vec3(-2.0f, 0.5f, 7.0f));
    ExpectVec3Near(node->GetTransform().GetLocalScale(),
                   Vec3(2.0f, 3.0f, 4.0f));
}

TEST(SceneRuntimeBridgeTest, SyncEntityBasicsRefreshesChildWorldTransforms) {
    EditorDocument document;

    EditorEntity parent;
    parent.id = "parent";
    parent.name = "Parent";
    parent.transform.position = Vec3(1.0f, 0.0f, 0.0f);
    document.GetEntities().push_back(parent);

    EditorEntity child;
    child.id = "child";
    child.name = "Child";
    child.parent_id = "parent";
    child.transform.position = Vec3(0.0f, 2.0f, 0.0f);
    document.GetEntities().push_back(child);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    SceneRuntimeBridge bridge;
    ASSERT_TRUE(RebuildBridge(&document, &scene, &assets, &bridge));

    SceneNode* child_node = bridge.ResolveNode("child");
    ASSERT_NE(child_node, nullptr);
    ExpectVec3Near(child_node->GetTransform().GetWorldPosition(),
                   Vec3(1.0f, 2.0f, 0.0f));

    EditorEntity* edited_parent = document.FindEntity("parent");
    ASSERT_NE(edited_parent, nullptr);
    edited_parent->transform.position = Vec3(5.0f, 0.0f, 0.0f);

    ASSERT_TRUE(bridge.SyncEntityBasics(*edited_parent));
    ExpectVec3Near(child_node->GetTransform().GetWorldPosition(),
                   Vec3(5.0f, 2.0f, 0.0f));
}

TEST(SceneRuntimeBridgeTest, SyncEntityBasicsRefreshesChildPositionLights) {
    EditorDocument document;

    EditorEntity parent;
    parent.id = "parent";
    parent.name = "Parent";
    document.GetEntities().push_back(parent);

    EditorEntity light_entity;
    light_entity.id = "light";
    light_entity.name = "Light";
    light_entity.parent_id = "parent";
    light_entity.transform.position = Vec3(0.0f, 2.0f, 0.0f);
    light_entity.has_light = true;
    light_entity.light.type = EditorLightType::Point;
    document.GetEntities().push_back(light_entity);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    SceneRuntimeBridge bridge;
    ASSERT_TRUE(RebuildBridge(&document, &scene, &assets, &bridge));

    SceneNode* light_node = bridge.ResolveNode("light");
    ASSERT_NE(light_node, nullptr);
    LightComponent* light = light_node->GetComponent<LightComponent>();
    ASSERT_NE(light, nullptr);
    ExpectVec3Near(light->Point().position, Vec3(0.0f, 2.0f, 0.0f));

    EditorEntity* edited_parent = document.FindEntity("parent");
    ASSERT_NE(edited_parent, nullptr);
    edited_parent->transform.position = Vec3(3.0f, 0.0f, 0.0f);

    ASSERT_TRUE(bridge.SyncEntityBasics(*edited_parent));
    ExpectVec3Near(light_node->GetTransform().GetWorldPosition(),
                   Vec3(3.0f, 2.0f, 0.0f));
    ExpectVec3Near(light->Point().position, Vec3(3.0f, 2.0f, 0.0f));
}

TEST(SceneRuntimeBridgeTest, SyncEntityParentMovesExistingRuntimeNode) {
    EditorDocument document;

    EditorEntity old_parent;
    old_parent.id = "old-parent";
    old_parent.name = "Old Parent";
    old_parent.transform.position = Vec3(10.0f, 0.0f, 0.0f);
    document.GetEntities().push_back(old_parent);

    EditorEntity new_parent;
    new_parent.id = "new-parent";
    new_parent.name = "New Parent";
    new_parent.transform.position = Vec3(-4.0f, 0.0f, 0.0f);
    document.GetEntities().push_back(new_parent);

    EditorEntity child;
    child.id = "child";
    child.name = "Child";
    child.parent_id = "old-parent";
    child.transform.position = Vec3(1.0f, 2.0f, 3.0f);
    document.GetEntities().push_back(child);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    SceneRuntimeBridge bridge;
    ASSERT_TRUE(RebuildBridge(&document, &scene, &assets, &bridge));

    SceneNode* old_parent_node = bridge.ResolveNode("old-parent");
    SceneNode* new_parent_node = bridge.ResolveNode("new-parent");
    SceneNode* child_node = bridge.ResolveNode("child");
    ASSERT_NE(old_parent_node, nullptr);
    ASSERT_NE(new_parent_node, nullptr);
    ASSERT_NE(child_node, nullptr);
    ASSERT_EQ(child_node->GetParent(), old_parent_node);
    ASSERT_EQ(RootNodeCount(scene), 2u);

    ASSERT_TRUE(document.SetEntityParent("child", "new-parent"));
    const EditorEntity* edited_child = document.FindEntity("child");
    ASSERT_NE(edited_child, nullptr);

    ASSERT_TRUE(bridge.SyncEntityParent(*edited_child));

    EXPECT_EQ(bridge.ResolveNode("child"), child_node);
    EXPECT_EQ(scene.GetNodeCount(), 3u);
    EXPECT_EQ(RootNodeCount(scene), 2u);
    EXPECT_EQ(ChildCount(*old_parent_node), 0u);
    ASSERT_EQ(ChildCount(*new_parent_node), 1u);
    EXPECT_TRUE(HasChild(*new_parent_node, child_node));
    EXPECT_EQ(child_node->GetParent(), new_parent_node);
    EXPECT_EQ(child_node->GetTransform().GetParent(),
              &new_parent_node->GetTransform());
    ExpectVec3Near(child_node->GetTransform().GetWorldPosition(),
                   Vec3(-3.0f, 2.0f, 3.0f));
}

TEST(SceneRuntimeBridgeTest, SyncEntityParentMovesNodeToSceneRoot) {
    EditorDocument document;

    EditorEntity parent;
    parent.id = "parent";
    parent.name = "Parent";
    parent.transform.position = Vec3(10.0f, 0.0f, 0.0f);
    document.GetEntities().push_back(parent);

    EditorEntity child;
    child.id = "child";
    child.name = "Child";
    child.parent_id = "parent";
    child.transform.position = Vec3(1.0f, 2.0f, 3.0f);
    document.GetEntities().push_back(child);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    SceneRuntimeBridge bridge;
    ASSERT_TRUE(RebuildBridge(&document, &scene, &assets, &bridge));

    SceneNode* parent_node = bridge.ResolveNode("parent");
    SceneNode* child_node = bridge.ResolveNode("child");
    ASSERT_NE(parent_node, nullptr);
    ASSERT_NE(child_node, nullptr);
    ASSERT_EQ(RootNodeCount(scene), 1u);

    ASSERT_TRUE(document.SetEntityParent("child", ""));
    const EditorEntity* edited_child = document.FindEntity("child");
    ASSERT_NE(edited_child, nullptr);

    ASSERT_TRUE(bridge.SyncEntityParent(*edited_child));

    EXPECT_EQ(bridge.ResolveNode("child"), child_node);
    EXPECT_EQ(ChildCount(*parent_node), 0u);
    EXPECT_EQ(child_node->GetParent(), nullptr);
    EXPECT_EQ(child_node->GetTransform().GetParent(), nullptr);
    EXPECT_EQ(RootNodeCount(scene), 2u);
    ExpectVec3Near(child_node->GetTransform().GetWorldPosition(),
                   Vec3(1.0f, 2.0f, 3.0f));
}

TEST(SceneRuntimeBridgeTest,
     SyncEntityParentUpdatesChildPhysicsBodyTransform) {
    EditorDocument document;

    EditorEntity old_parent;
    old_parent.id = "old-parent";
    old_parent.name = "Old Parent";
    old_parent.transform.position = Vec3(1.0f, 0.0f, 0.0f);
    document.GetEntities().push_back(old_parent);

    EditorEntity new_parent;
    new_parent.id = "new-parent";
    new_parent.name = "New Parent";
    new_parent.transform.position = Vec3(5.0f, 0.0f, 0.0f);
    document.GetEntities().push_back(new_parent);

    EditorEntity child;
    child.id = "child";
    child.name = "Child";
    child.parent_id = "old-parent";
    child.transform.position = Vec3(0.0f, 2.0f, 0.0f);
    child.has_physics_body = true;
    child.physics_body.shape_type = PhysicsShapeType::Box;
    child.physics_body.motion_type = PhysicsMotionType::Dynamic;
    child.physics_body.mass = 1.0f;
    document.GetEntities().push_back(child);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    PhysicsWorld physics_world;
    ASSERT_TRUE(physics_world.Initialize());

    SceneRuntimeBridgeContext context;
    context.scene = &scene;
    context.assets = &assets;
    context.physics_world = &physics_world;

    SceneRuntimeBridge bridge;
    std::string error;
    ASSERT_TRUE(bridge.Rebuild(document, context, &error));

    const PhysicsBodyHandle child_body =
        bridge.ResolvePhysicsBody("child");
    ASSERT_NE(child_body, kInvalidPhysicsBody);
    ExpectVec3Near(
        physics_world.GetBodyTransform(child_body).position,
        Vec3(1.0f, 2.0f, 0.0f));

    ASSERT_TRUE(document.SetEntityParent("child", "new-parent"));
    const EditorEntity* edited_child = document.FindEntity("child");
    ASSERT_NE(edited_child, nullptr);

    ASSERT_TRUE(bridge.SyncEntityParent(*edited_child));
    ExpectVec3Near(
        physics_world.GetBodyTransform(child_body).position,
        Vec3(5.0f, 2.0f, 0.0f));
}

TEST(SceneRuntimeBridgeTest, SyncEntityCameraUpdatesRuntimeComponent) {
    EditorDocument document;
    EditorEntity entity;
    entity.id = "camera";
    entity.name = "Camera";
    entity.has_camera = true;
    entity.camera.fov = Radians(60.0f);
    entity.camera.near_plane = 0.05f;
    entity.camera.far_plane = 500.0f;
    document.GetEntities().push_back(entity);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    SceneRuntimeBridge bridge;
    ASSERT_TRUE(RebuildBridge(&document, &scene, &assets, &bridge));

    SceneNode* node = bridge.ResolveNode("camera");
    ASSERT_NE(node, nullptr);
    CameraComponent* camera = node->GetComponent<CameraComponent>();
    ASSERT_NE(camera, nullptr);

    EditorEntity* edited = document.FindEntity("camera");
    ASSERT_NE(edited, nullptr);
    edited->camera.projection = EditorCameraProjection::Orthographic;
    edited->camera.fov = Radians(75.0f);
    edited->camera.orthographic_size = 7.5f;
    edited->camera.near_plane = 0.1f;
    edited->camera.far_plane = 250.0f;

    ASSERT_TRUE(bridge.SyncEntityCamera(*edited));
    EXPECT_EQ(bridge.ResolveNode("camera"), node);
    EXPECT_EQ(camera->GetConfig().type, CameraType::Orthographic);
    EXPECT_NEAR(camera->GetConfig().fov, Radians(75.0f), 0.0001f);
    EXPECT_NEAR(camera->GetConfig().ortho_size, 7.5f, 0.0001f);
    EXPECT_NEAR(camera->GetConfig().near_plane, 0.1f, 0.0001f);
    EXPECT_NEAR(camera->GetConfig().far_plane, 250.0f, 0.0001f);
}

TEST(SceneRuntimeBridgeTest, SyncEntityLightUpdatesRuntimeComponent) {
    EditorDocument document;
    EditorEntity entity;
    entity.id = "light";
    entity.name = "Light";
    entity.transform.position = Vec3(2.0f, 3.0f, 4.0f);
    entity.has_light = true;
    entity.light.type = EditorLightType::Point;
    entity.light.color = Vec3(1.0f, 1.0f, 1.0f);
    entity.light.intensity = 1.0f;
    entity.light.range = 10.0f;
    document.GetEntities().push_back(entity);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    SceneRuntimeBridge bridge;
    ASSERT_TRUE(RebuildBridge(&document, &scene, &assets, &bridge));

    SceneNode* node = bridge.ResolveNode("light");
    ASSERT_NE(node, nullptr);
    LightComponent* light = node->GetComponent<LightComponent>();
    ASSERT_NE(light, nullptr);

    EditorEntity* edited = document.FindEntity("light");
    ASSERT_NE(edited, nullptr);
    edited->light.type = EditorLightType::Spot;
    edited->light.color = Vec3(0.25f, 0.5f, 0.75f);
    edited->light.intensity = 3.5f;
    edited->light.direction = Vec3(0.0f, -2.0f, 0.0f);
    edited->light.range = 6.0f;

    ASSERT_TRUE(bridge.SyncEntityLight(*edited));
    EXPECT_EQ(bridge.ResolveNode("light"), node);
    EXPECT_EQ(light->GetType(), LightComponentType::Spot);
    ExpectVec3Near(light->Spot().color, Vec3(0.25f, 0.5f, 0.75f));
    EXPECT_NEAR(light->Spot().intensity, 3.5f, 0.0001f);
    ExpectVec3Near(light->Spot().direction, Vec3(0.0f, -1.0f, 0.0f));
    ExpectVec3Near(light->Spot().position, Vec3(2.0f, 3.0f, 4.0f));
    EXPECT_NEAR(light->Spot().range, 6.0f, 0.0001f);
}

TEST(SceneRuntimeBridgeTest,
     SyncEntityMeshMaterialUpdatesProceduralMaterialParameters) {
    EditorDocument document;
    EditorEntity entity;
    entity.id = "mesh";
    entity.name = "Mesh";
    document.GetEntities().push_back(entity);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    SceneRuntimeBridge bridge;
    ASSERT_TRUE(RebuildBridge(&document, &scene, &assets, &bridge));

    SceneNode* node = bridge.ResolveNode("mesh");
    ASSERT_NE(node, nullptr);
    node->SetMaterialHandle(1);
    MaterialParameters* runtime_material = node->GetMaterialOverrides();
    ASSERT_NE(runtime_material, nullptr);
    runtime_material->SetVector4("baseColor", Vec4(1.0f));
    runtime_material->SetFloat("roughnessFactor", 0.2f);
    runtime_material->SetFloat("metallicFactor", 0.9f);

    EditorEntity* edited = document.FindEntity("mesh");
    ASSERT_NE(edited, nullptr);
    edited->has_mesh = true;
    edited->mesh.kind = "procedural";
    edited->mesh.base_color = Vec4(0.2f, 0.3f, 0.4f, 0.5f);
    edited->mesh.roughness = 0.65f;
    edited->mesh.metallic = 0.35f;

    ASSERT_TRUE(bridge.SyncEntityMeshMaterial(*edited));
    EXPECT_EQ(node->GetMaterialOverrides(), runtime_material);
    ExpectVec4Near(
        ReadMaterialValue<Vec4>(
            *runtime_material, "baseColor",
            ShaderPropertyType::Vector4),
        Vec4(0.2f, 0.3f, 0.4f, 0.5f));
    EXPECT_NEAR(
        ReadMaterialValue<float>(
            *runtime_material, "roughnessFactor",
            ShaderPropertyType::Float),
        0.65f, 0.0001f);
    EXPECT_NEAR(
        ReadMaterialValue<float>(
            *runtime_material, "metallicFactor",
            ShaderPropertyType::Float),
        0.35f, 0.0001f);
}

TEST(SceneRuntimeBridgeTest,
     SyncEntityMeshMaterialUpdatesGLTFOverrideSubmeshMaterials) {
    EditorDocument document;
    EditorEntity entity;
    entity.id = "gltf";
    entity.name = "GLTF";
    document.GetEntities().push_back(entity);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    SceneRuntimeBridge bridge;
    ASSERT_TRUE(RebuildBridge(&document, &scene, &assets, &bridge));

    SceneNode* wrapper = bridge.ResolveNode("gltf");
    ASSERT_NE(wrapper, nullptr);
    SceneNode* group = scene.CreateNodeForSetup("Group");
    SceneNode* mesh_node = scene.CreateNodeForSetup("Mesh");
    MeshRenderer* renderer = mesh_node->AddComponent<MeshRenderer>();
    ASSERT_NE(renderer, nullptr);
    renderer->SetSubmeshCount(2);
    for (size_t slot = 0; slot < renderer->GetSubmeshCount(); ++slot) {
        renderer->SetSubmeshMaterialHandle(slot, slot + 1);
        MaterialParameters* material =
            renderer->GetSubmeshMaterialOverrides(slot);
        material->SetVector4("baseColorFactor", Vec4(1.0f));
        material->SetFloat("roughnessFactor", 0.1f);
        material->SetFloat("metallicFactor", 0.9f);
        material->SetInt("useAlbedoTexture", 1);
        material->SetInt("useMetallicRoughnessTexture", 1);
    }
    group->AddChild(mesh_node);
    wrapper->AddChild(group);

    EditorEntity* edited = document.FindEntity("gltf");
    ASSERT_NE(edited, nullptr);
    edited->has_mesh = true;
    edited->mesh.kind = "gltf";
    edited->mesh.override_material = true;
    edited->mesh.base_color = Vec4(0.9f, 0.1f, 0.2f, 0.8f);
    edited->mesh.roughness = 0.72f;
    edited->mesh.metallic = 0.44f;

    ASSERT_TRUE(bridge.SyncEntityMeshMaterial(*edited));
    for (size_t slot = 0; slot < renderer->GetSubmeshCount(); ++slot) {
        MaterialParameters* material =
            renderer->GetSubmeshMaterialOverrides(slot);
        ASSERT_NE(material, nullptr);
        ExpectVec4Near(
            ReadMaterialValue<Vec4>(
                *material, "baseColorFactor",
                ShaderPropertyType::Vector4),
            Vec4(0.9f, 0.1f, 0.2f, 0.8f));
        EXPECT_NEAR(
            ReadMaterialValue<float>(
                *material, "roughnessFactor",
                ShaderPropertyType::Float),
            0.72f, 0.0001f);
        EXPECT_NEAR(
            ReadMaterialValue<float>(
                *material, "metallicFactor",
                ShaderPropertyType::Float),
            0.44f, 0.0001f);
        EXPECT_EQ(
            ReadMaterialValue<int32_t>(
                *material, "useAlbedoTexture",
                ShaderPropertyType::Int),
            0);
        EXPECT_EQ(
            ReadMaterialValue<int32_t>(
                *material, "useMetallicRoughnessTexture",
                ShaderPropertyType::Int),
            0);
    }
}

TEST(SceneRuntimeBridgeTest, RebuildMapsPhysicsBodiesByEntity) {
    EditorDocument document;
    EditorEntity entity;
    entity.id = "body";
    entity.name = "Body";
    entity.has_physics_body = true;
    entity.physics_body.shape_type = PhysicsShapeType::Box;
    entity.physics_body.motion_type = PhysicsMotionType::Dynamic;
    entity.physics_body.mass = 1.0f;
    document.GetEntities().push_back(entity);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    PhysicsWorld physics_world;
    ASSERT_TRUE(physics_world.Initialize());

    SceneRuntimeBridgeContext context;
    context.scene = &scene;
    context.assets = &assets;
    context.physics_world = &physics_world;

    SceneRuntimeBridge bridge;
    std::string error;
    ASSERT_TRUE(bridge.Rebuild(document, context, &error));

    const PhysicsBodyHandle body = bridge.ResolvePhysicsBody("body");
    EXPECT_NE(body, kInvalidPhysicsBody);
    EXPECT_TRUE(physics_world.IsBodyValid(body));
    EXPECT_EQ(bridge.GetPhysicsBodyCount(), 1u);

    SceneRuntimeBridgeContext no_physics_context;
    no_physics_context.scene = &scene;
    no_physics_context.assets = &assets;
    ASSERT_TRUE(bridge.Rebuild(document, no_physics_context, &error));

    EXPECT_EQ(bridge.ResolvePhysicsBody("body"), kInvalidPhysicsBody);
    EXPECT_FALSE(physics_world.IsBodyValid(body));
    EXPECT_EQ(bridge.GetPhysicsBodyCount(), 0u);
}

TEST(SceneRuntimeBridgeTest,
     SyncEntityBasicsUpdatesChildPhysicsBodyTransforms) {
    EditorDocument document;

    EditorEntity parent;
    parent.id = "parent";
    parent.name = "Parent";
    parent.transform.position = Vec3(1.0f, 0.0f, 0.0f);
    document.GetEntities().push_back(parent);

    EditorEntity child;
    child.id = "child";
    child.name = "Child";
    child.parent_id = "parent";
    child.transform.position = Vec3(0.0f, 2.0f, 0.0f);
    child.has_physics_body = true;
    child.physics_body.shape_type = PhysicsShapeType::Box;
    child.physics_body.motion_type = PhysicsMotionType::Dynamic;
    child.physics_body.mass = 1.0f;
    document.GetEntities().push_back(child);

    Scene scene;
    RenderAssetManager assets(nullptr, nullptr);
    PhysicsWorld physics_world;
    ASSERT_TRUE(physics_world.Initialize());

    SceneRuntimeBridgeContext context;
    context.scene = &scene;
    context.assets = &assets;
    context.physics_world = &physics_world;

    SceneRuntimeBridge bridge;
    std::string error;
    ASSERT_TRUE(bridge.Rebuild(document, context, &error));

    const PhysicsBodyHandle child_body =
        bridge.ResolvePhysicsBody("child");
    ASSERT_NE(child_body, kInvalidPhysicsBody);
    ExpectVec3Near(
        physics_world.GetBodyTransform(child_body).position,
        Vec3(1.0f, 2.0f, 0.0f));

    EditorEntity* edited_parent = document.FindEntity("parent");
    ASSERT_NE(edited_parent, nullptr);
    edited_parent->transform.position = Vec3(5.0f, 0.0f, 0.0f);

    ASSERT_TRUE(bridge.SyncEntityBasics(*edited_parent));
    ExpectVec3Near(
        physics_world.GetBodyTransform(child_body).position,
        Vec3(5.0f, 2.0f, 0.0f));
}

TEST(SceneRuntimeBridgeTest, SyncEntityBasicsRejectsMissingRuntimeNode) {
    SceneRuntimeBridge bridge;
    EditorEntity missing;
    missing.id = "missing";

    EXPECT_FALSE(bridge.SyncEntityBasics(missing));
    EXPECT_FALSE(bridge.SyncEntityParent(missing));
    EXPECT_FALSE(bridge.SyncEntityCamera(missing));
    EXPECT_FALSE(bridge.SyncEntityLight(missing));
    EXPECT_FALSE(bridge.SyncEntityMeshMaterial(missing));
}

TEST(SceneRuntimeBridgeTest, RebuildReportsGLTFLoaderDetails) {
    const std::filesystem::path root =
        MakeTestDirectory("invalid_gltf");
    const std::filesystem::path gltf_path = root / "broken.gltf";
    {
        std::ofstream file(gltf_path, std::ios::binary);
        file << "this is not valid gltf json";
    }

    EditorDocument document;
    EditorEntity entity;
    entity.id = "broken-model";
    entity.name = "Broken Model";
    entity.has_mesh = true;
    entity.mesh.kind = "gltf";
    entity.mesh.path = "game://broken.gltf";
    document.GetEntities().push_back(entity);

    ResourceLocator locator;
    ASSERT_TRUE(locator.Mount(
        {"game", root, ResourceMountAccess::ReadOnly}));
    ResourceManager resources(nullptr, locator);
    RenderAssetManager assets(&resources, nullptr);
    Scene scene;

    SceneRuntimeBridgeContext context;
    context.scene = &scene;
    context.assets = &assets;

    SceneRuntimeBridge bridge;
    std::string error;
    EXPECT_FALSE(bridge.Rebuild(document, context, &error));
    EXPECT_NE(error.find("Failed to load glTF asset"), std::string::npos);
    EXPECT_NE(error.find("Loader detail:"), std::string::npos);
    EXPECT_NE(error.find("glTF parse failed"), std::string::npos);
    EXPECT_NE(resources.GetLastError().find("glTF parse failed"),
              std::string::npos);

    std::filesystem::remove_all(root);
}

TEST(SceneRuntimeBridgeTest, RebuildReportsStructuredPathDiagnostics) {
    const std::filesystem::path root =
        MakeTestDirectory("missing_gltf_diagnostics");

    EditorDocument document;
    EditorEntity entity;
    entity.id = "missing-model";
    entity.name = "Missing Model";
    entity.has_mesh = true;
    entity.mesh.kind = "gltf";
    entity.mesh.path = "game://models/missing.gltf";
    document.GetEntities().push_back(entity);

    ResourceLocator locator;
    ASSERT_TRUE(locator.Mount(
        {"game", root, ResourceMountAccess::ReadOnly}));
    ResourceManager resources(nullptr, locator);
    RenderAssetManager assets(&resources, nullptr);
    Scene scene;

    SceneRuntimeBridgeContext context;
    context.scene = &scene;
    context.assets = &assets;

    SceneRuntimeBridge bridge;
    std::string error;
    EXPECT_FALSE(bridge.Rebuild(document, context, &error));
    EXPECT_NE(error.find("Missing glTF asset"), std::string::npos);
    EXPECT_NE(error.find("resource 'game://models/missing.gltf'"),
              std::string::npos);
    EXPECT_NE(error.find("scheme 'game'"), std::string::npos);
    EXPECT_NE(error.find("(missing)"), std::string::npos);
    EXPECT_NE(error.find("mount '"), std::string::npos);

    std::filesystem::remove_all(root);
}

}  // namespace leisure::editor
