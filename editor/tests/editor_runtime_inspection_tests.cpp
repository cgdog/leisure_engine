#include <leisure/editor/editor_runtime_inspection.h>

#include <memory>

#include <gtest/gtest.h>

#include <leisure/core/camera.h>
#include <leisure/core/material.h>
#include <leisure/physics/physics_world.h>
#include <leisure/scene/camera_component.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/node.h>

namespace leisure::editor {
namespace {

void ExpectVec3Near(const Vec3& actual, const Vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, 0.0001f);
    EXPECT_NEAR(actual.y, expected.y, 0.0001f);
    EXPECT_NEAR(actual.z, expected.z, 0.0001f);
}

}  // namespace

TEST(EditorRuntimeInspectionTest, RejectsMissingInputs) {
    SceneNode node("Runtime");
    EditorRuntimeTransformSnapshot snapshot;

    EXPECT_FALSE(CaptureEditorRuntimeTransform(nullptr, &snapshot));
    EXPECT_FALSE(CaptureEditorRuntimeTransform(&node, nullptr));

    EditorRuntimeComponentSnapshot components;
    EXPECT_FALSE(CaptureEditorRuntimeComponents(nullptr, &components));
    EXPECT_FALSE(CaptureEditorRuntimeComponents(&node, nullptr));

    EditorRuntimePhysicsBodySnapshot physics_body;
    EXPECT_FALSE(CaptureEditorRuntimePhysicsBody(
        nullptr, 1, &physics_body));
    EXPECT_FALSE(CaptureEditorRuntimePhysicsBody(
        nullptr, kInvalidPhysicsBody, &physics_body));
    PhysicsWorld world;
    ASSERT_TRUE(world.Initialize());
    EXPECT_FALSE(CaptureEditorRuntimePhysicsBody(
        &world, kInvalidPhysicsBody, &physics_body));
    EXPECT_FALSE(CaptureEditorRuntimePhysicsBody(&world, 1, nullptr));
}

TEST(EditorRuntimeInspectionTest, CapturesRuntimeTransformSnapshot) {
    SceneNode node("Runtime");
    node.GetTransform().SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    node.GetTransform().SetRotation(Vec3(0.1f, 0.2f, 0.3f));
    node.GetTransform().SetScale(Vec3(2.0f, 3.0f, 4.0f));

    EditorRuntimeTransformSnapshot snapshot;
    ASSERT_TRUE(CaptureEditorRuntimeTransform(&node, &snapshot));

    ExpectVec3Near(snapshot.local_position, Vec3(1.0f, 2.0f, 3.0f));
    ExpectVec3Near(snapshot.local_rotation, Vec3(0.1f, 0.2f, 0.3f));
    ExpectVec3Near(snapshot.local_scale, Vec3(2.0f, 3.0f, 4.0f));
    ExpectVec3Near(snapshot.world_position, Vec3(1.0f, 2.0f, 3.0f));
    ExpectVec3Near(snapshot.world_rotation, Vec3(0.1f, 0.2f, 0.3f));
    ExpectVec3Near(snapshot.world_scale, Vec3(2.0f, 3.0f, 4.0f));
}

TEST(EditorRuntimeInspectionTest, CapturesMissingRuntimeComponents) {
    SceneNode node("Runtime");

    EditorRuntimeComponentSnapshot snapshot;
    ASSERT_TRUE(CaptureEditorRuntimeComponents(&node, &snapshot));

    EXPECT_FALSE(snapshot.mesh.present);
    EXPECT_FALSE(snapshot.camera.present);
    EXPECT_FALSE(snapshot.light.present);
}

TEST(EditorRuntimeInspectionTest, CapturesRuntimePhysicsBodySnapshot) {
    PhysicsWorld world;
    ASSERT_TRUE(world.Initialize());

    EditorRuntimePhysicsBodySnapshot invalid_snapshot;
    ASSERT_TRUE(CaptureEditorRuntimePhysicsBody(
        &world, 1234, &invalid_snapshot));
    EXPECT_TRUE(invalid_snapshot.present);
    EXPECT_FALSE(invalid_snapshot.valid);
    EXPECT_EQ(invalid_snapshot.handle, 1234u);

    PhysicsBodyDesc desc;
    desc.shape = PhysicsShape::Box(Vec3(0.5f));
    desc.motion_type = PhysicsMotionType::Dynamic;
    desc.transform.position = Vec3(2.0f, 3.0f, 4.0f);
    desc.linear_velocity = Vec3(1.0f, 2.0f, 3.0f);
    const PhysicsBodyHandle body = world.CreateBody(desc);
    ASSERT_NE(body, kInvalidPhysicsBody);

    EditorRuntimePhysicsBodySnapshot snapshot;
    ASSERT_TRUE(CaptureEditorRuntimePhysicsBody(&world, body, &snapshot));
    EXPECT_TRUE(snapshot.present);
    EXPECT_TRUE(snapshot.valid);
    EXPECT_EQ(snapshot.handle, body);
    ExpectVec3Near(snapshot.position, Vec3(2.0f, 3.0f, 4.0f));
    ExpectVec3Near(snapshot.rotation, Vec3(0.0f));
    ExpectVec3Near(snapshot.linear_velocity, Vec3(1.0f, 2.0f, 3.0f));
}

TEST(EditorRuntimeInspectionTest, CapturesRuntimeComponentSnapshot) {
    SceneNode node("Runtime");
    MeshRenderer* renderer = node.AddComponent<MeshRenderer>();
    ASSERT_NE(renderer, nullptr);
    renderer->SetSubmeshCount(2);

    Material first_material;
    first_material.SetFloat("roughnessFactor", 0.5f);
    first_material.SetTexture("gAlbedoMap", 9);
    renderer->SetSubmeshMesh(0, 1);
    renderer->SetSubmeshPipeline(0, 2);
    renderer->SetSubmeshMaterial(0, first_material);

    Material second_material;
    second_material.SetVector4("baseColor", Vec4(0.2f, 0.3f, 0.4f, 1.0f));
    renderer->SetSubmeshMesh(1, 3);
    renderer->SetSubmeshPipeline(1, 4);
    renderer->SetSubmeshMaterial(1, second_material);
    renderer->SetSubmeshInstanceBuffer(1, 5, 6);

    auto child = std::make_unique<SceneNode>("Child");
    MeshRenderer* child_renderer = child->AddComponent<MeshRenderer>();
    ASSERT_NE(child_renderer, nullptr);
    Material child_material;
    child_material.SetFloat("metallicFactor", 0.25f);
    child_renderer->SetSubmeshMesh(0, 7);
    child_renderer->SetSubmeshPipeline(0, 8);
    child_renderer->SetSubmeshMaterial(0, child_material);
    node.AddChild(child.get());

    Camera::Config camera_config;
    camera_config.type = CameraType::Orthographic;
    camera_config.ortho_size = 12.0f;
    camera_config.aspect_ratio = 2.0f;
    camera_config.near_plane = 0.25f;
    camera_config.far_plane = 321.0f;
    camera_config.layer_mask = 7;
    CameraComponent* camera =
        node.AddComponent<CameraComponent>(camera_config);
    ASSERT_NE(camera, nullptr);
    camera->SetAutoAspectRatio(false);

    LightComponent* light =
        node.AddComponent<LightComponent>(LightComponentType::Spot);
    ASSERT_NE(light, nullptr);
    light->SetColor(Vec3(0.4f, 0.5f, 0.6f));
    light->SetIntensity(3.5f);
    light->SetPosition(Vec3(1.0f, 2.0f, 3.0f));
    light->SetDirection(Vec3(0.0f, -4.0f, 0.0f));
    light->SetRange(14.0f);
    light->SetCastsShadow(true);

    EditorRuntimeComponentSnapshot snapshot;
    ASSERT_TRUE(CaptureEditorRuntimeComponents(&node, &snapshot));

    ASSERT_TRUE(snapshot.mesh.present);
    EXPECT_EQ(snapshot.mesh.renderer_count, 2u);
    EXPECT_EQ(snapshot.mesh.submesh_slot_count, 3u);
    EXPECT_EQ(snapshot.mesh.visible_submesh_count, 3u);
    EXPECT_EQ(snapshot.mesh.renderable_submesh_count, 3u);
    EXPECT_EQ(snapshot.mesh.material_count, 3u);
    EXPECT_EQ(snapshot.mesh.material_value_count, 3u);
    EXPECT_EQ(snapshot.mesh.material_texture_count, 1u);
    EXPECT_EQ(snapshot.mesh.instance_count, 8u);

    ASSERT_TRUE(snapshot.camera.present);
    EXPECT_EQ(snapshot.camera.projection,
              EditorRuntimeCameraProjection::Orthographic);
    EXPECT_NEAR(snapshot.camera.ortho_size, 12.0f, 0.0001f);
    EXPECT_NEAR(snapshot.camera.aspect_ratio, 2.0f, 0.0001f);
    EXPECT_NEAR(snapshot.camera.near_plane, 0.25f, 0.0001f);
    EXPECT_NEAR(snapshot.camera.far_plane, 321.0f, 0.0001f);
    EXPECT_EQ(snapshot.camera.layer_mask, 7u);
    EXPECT_FALSE(snapshot.camera.auto_aspect_ratio);

    ASSERT_TRUE(snapshot.light.present);
    EXPECT_EQ(snapshot.light.type, EditorRuntimeLightType::Spot);
    ExpectVec3Near(snapshot.light.color, Vec3(0.4f, 0.5f, 0.6f));
    EXPECT_NEAR(snapshot.light.intensity, 3.5f, 0.0001f);
    ExpectVec3Near(snapshot.light.position, Vec3(1.0f, 2.0f, 3.0f));
    ExpectVec3Near(snapshot.light.direction, Vec3(0.0f, -1.0f, 0.0f));
    EXPECT_NEAR(snapshot.light.range, 14.0f, 0.0001f);
    EXPECT_TRUE(snapshot.light.casts_shadow);
    EXPECT_FALSE(snapshot.light.uses_node_transform);
}

}  // namespace leisure::editor
