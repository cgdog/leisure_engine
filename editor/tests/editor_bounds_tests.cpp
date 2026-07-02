#include <leisure/editor/editor_bounds.h>

#include <string>
#include <utility>

#include <gtest/gtest.h>

namespace leisure::editor {
namespace {

EditorMeshComponentData ProceduralMesh(std::string name) {
    EditorMeshComponentData mesh;
    mesh.kind = "procedural";
    mesh.name = std::move(name);
    return mesh;
}

void ExpectVec3Near(const Vec3& actual, const Vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, 0.0001f);
    EXPECT_NEAR(actual.y, expected.y, 0.0001f);
    EXPECT_NEAR(actual.z, expected.z, 0.0001f);
}

}  // namespace

TEST(EditorBoundsTest, ProvidesLocalBoundsForSupportedMeshes) {
    EditorLocalBounds bounds;

    ASSERT_TRUE(GetEditorMeshLocalBounds(ProceduralMesh("cube"), &bounds));
    ExpectVec3Near(bounds.min, Vec3(-0.5f));
    ExpectVec3Near(bounds.max, Vec3(0.5f));

    ASSERT_TRUE(GetEditorMeshLocalBounds(ProceduralMesh("quad"), &bounds));
    ExpectVec3Near(bounds.min, Vec3(-0.5f, -0.5f, -0.001f));
    ExpectVec3Near(bounds.max, Vec3(0.5f, 0.5f, 0.001f));

    ASSERT_TRUE(GetEditorMeshLocalBounds(ProceduralMesh("capsule"), &bounds));
    ExpectVec3Near(bounds.min, Vec3(-0.5f, -1.0f, -0.5f));
    ExpectVec3Near(bounds.max, Vec3(0.5f, 1.0f, 0.5f));

    EditorMeshComponentData gltf;
    gltf.kind = "gltf";
    ASSERT_TRUE(GetEditorMeshLocalBounds(gltf, &bounds));
    ExpectVec3Near(bounds.min, Vec3(-1.5f));
    ExpectVec3Near(bounds.max, Vec3(1.5f));
}

TEST(EditorBoundsTest, RejectsUnknownMeshBounds) {
    EditorLocalBounds bounds;
    EXPECT_FALSE(GetEditorMeshLocalBounds(ProceduralMesh("unknown"), &bounds));

    EditorMeshComponentData custom;
    custom.kind = "custom";
    custom.name = "cube";
    EXPECT_FALSE(GetEditorMeshLocalBounds(custom, &bounds));
}

TEST(EditorBoundsTest, IntersectsBoundsInWorldSpace) {
    EditorLocalBounds bounds;
    ASSERT_TRUE(GetEditorMeshLocalBounds(ProceduralMesh("cube"), &bounds));

    EditorRay ray;
    ray.origin = Vec3(0.0f, 0.0f, 5.0f);
    ray.direction = Vec3(0.0f, 0.0f, -1.0f);
    float distance = 0.0f;
    ASSERT_TRUE(IntersectEditorRayBounds(ray, Mat4(1.0f), bounds, &distance));
    EXPECT_NEAR(distance, 4.5f, 0.0001f);

    const Mat4 scaled =
        Translate(Mat4(1.0f), Vec3(4.0f, 0.0f, 0.0f)) *
        Scale(Mat4(1.0f), Vec3(2.0f, 1.0f, 1.0f));
    ray.origin = Vec3(1.0f, 0.0f, 0.0f);
    ray.direction = Vec3(1.0f, 0.0f, 0.0f);
    ASSERT_TRUE(IntersectEditorRayBounds(ray, scaled, bounds, &distance));
    EXPECT_NEAR(distance, 2.0f, 0.0001f);
}

TEST(EditorBoundsTest, ComputesWorldBoundsAndFrameDistance) {
    EditorLocalBounds bounds;
    ASSERT_TRUE(GetEditorMeshLocalBounds(ProceduralMesh("cube"), &bounds));

    const Mat4 world =
        Translate(Mat4(1.0f), Vec3(4.0f, 2.0f, -1.0f)) *
        Scale(Mat4(1.0f), Vec3(2.0f, 1.0f, 1.0f));
    EditorWorldBounds world_bounds;
    ASSERT_TRUE(ComputeEditorWorldBounds(world, bounds, &world_bounds));

    ExpectVec3Near(world_bounds.center, Vec3(4.0f, 2.0f, -1.0f));
    EXPECT_NEAR(world_bounds.radius, 1.2247449f, 0.0001f);

    const float distance = ComputeEditorFrameDistance(
        1.0f, Radians(60.0f), 16.0f / 9.0f, 1.0f);
    EXPECT_NEAR(distance, 2.0f, 0.0001f);
    EXPECT_GE(ComputeEditorFrameDistance(
                  0.0f, Radians(60.0f), 16.0f / 9.0f),
              0.25f);
}

TEST(EditorBoundsTest, MissesWhenRayDoesNotEnterBounds) {
    EditorLocalBounds bounds;
    ASSERT_TRUE(GetEditorMeshLocalBounds(ProceduralMesh("cube"), &bounds));

    EditorRay ray;
    ray.origin = Vec3(2.0f, 0.0f, 5.0f);
    ray.direction = Vec3(0.0f, 0.0f, -1.0f);
    float distance = 0.0f;
    EXPECT_FALSE(IntersectEditorRayBounds(ray, Mat4(1.0f), bounds, &distance));
}

TEST(EditorBoundsTest, RejectsDegenerateWorldTransforms) {
    EditorLocalBounds bounds;
    ASSERT_TRUE(GetEditorMeshLocalBounds(ProceduralMesh("cube"), &bounds));

    EditorRay ray;
    ray.origin = Vec3(0.0f, 0.0f, 5.0f);
    ray.direction = Vec3(0.0f, 0.0f, -1.0f);
    float distance = 0.0f;
    const Mat4 degenerate =
        Scale(Mat4(1.0f), Vec3(1.0f, 0.0f, 1.0f));
    EXPECT_FALSE(
        IntersectEditorRayBounds(ray, degenerate, bounds, &distance));
}

}  // namespace leisure::editor
