#include <leisure/editor/editor_gizmo.h>
#include <leisure/editor/editor_transform.h>

#include <array>

#include <gtest/gtest.h>

namespace leisure::editor {
namespace {

void ExpectVec3Near(const Vec3& actual, const Vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, 0.0001f);
    EXPECT_NEAR(actual.y, expected.y, 0.0001f);
    EXPECT_NEAR(actual.z, expected.z, 0.0001f);
}

}  // namespace

TEST(EditorGizmoTest, PicksTranslateAxisNearRay) {
    EditorTranslateGizmoDesc gizmo;
    gizmo.origin = Vec3(0.0f);
    gizmo.length = 3.0f;
    gizmo.pick_radius = 0.1f;

    EditorRay ray;
    ray.origin = Vec3(1.5f, 0.04f, 4.0f);
    ray.direction = Vec3(0.0f, 0.0f, -1.0f);

    EditorTranslateGizmoHit hit;
    ASSERT_TRUE(PickEditorTranslateGizmo(ray, gizmo, &hit));
    EXPECT_EQ(hit.axis, EditorGizmoAxis::X);
    EXPECT_NEAR(hit.axis_parameter, 1.5f, 0.0001f);
}

TEST(EditorGizmoTest, IgnoresTranslateAxisOutsidePickRadius) {
    EditorTranslateGizmoDesc gizmo;
    gizmo.origin = Vec3(0.0f);
    gizmo.length = 3.0f;
    gizmo.pick_radius = 0.1f;

    EditorRay ray;
    ray.origin = Vec3(1.5f, 0.4f, 4.0f);
    ray.direction = Vec3(0.0f, 0.0f, -1.0f);

    EditorTranslateGizmoHit hit;
    EXPECT_FALSE(PickEditorTranslateGizmo(ray, gizmo, &hit));
}

TEST(EditorGizmoTest, PicksTranslateAxisInScreenSpace) {
    const std::array<EditorTranslateGizmoScreenSegment, 3> segments = {
        EditorTranslateGizmoScreenSegment{
            .axis = EditorGizmoAxis::X,
            .from = Vec2(10.0f, 10.0f),
            .to = Vec2(110.0f, 10.0f),
            .visible = true,
        },
        EditorTranslateGizmoScreenSegment{
            .axis = EditorGizmoAxis::Y,
            .from = Vec2(10.0f, 10.0f),
            .to = Vec2(10.0f, 110.0f),
            .visible = true,
        },
        EditorTranslateGizmoScreenSegment{
            .axis = EditorGizmoAxis::Z,
            .from = Vec2(10.0f, 10.0f),
            .to = Vec2(60.0f, 60.0f),
            .visible = false,
        },
    };

    EditorTranslateGizmoScreenHit hit;
    ASSERT_TRUE(PickEditorTranslateGizmoScreen(
        Vec2(55.0f, 14.0f), segments, 6.0f, 8.0f, &hit));
    EXPECT_EQ(hit.axis, EditorGizmoAxis::X);
    EXPECT_FALSE(hit.handle);
    EXPECT_NEAR(hit.normalized_axis_parameter, 0.45f, 0.0001f);
    EXPECT_NEAR(hit.distance_pixels, 4.0f, 0.0001f);
}

TEST(EditorGizmoTest, PicksTranslateAxisEndpointHandleInScreenSpace) {
    const std::array<EditorTranslateGizmoScreenSegment, 1> segments = {
        EditorTranslateGizmoScreenSegment{
            .axis = EditorGizmoAxis::Y,
            .from = Vec2(10.0f, 10.0f),
            .to = Vec2(10.0f, 110.0f),
            .visible = true,
        },
    };

    EditorTranslateGizmoScreenHit hit;
    ASSERT_TRUE(PickEditorTranslateGizmoScreen(
        Vec2(14.0f, 109.0f), segments, 2.0f, 8.0f, &hit));
    EXPECT_EQ(hit.axis, EditorGizmoAxis::Y);
    EXPECT_TRUE(hit.handle);
    EXPECT_FLOAT_EQ(hit.normalized_axis_parameter, 1.0f);
}

TEST(EditorGizmoTest, RejectsScreenSpaceGizmoOutsidePickRadius) {
    const std::array<EditorTranslateGizmoScreenSegment, 1> segments = {
        EditorTranslateGizmoScreenSegment{
            .axis = EditorGizmoAxis::X,
            .from = Vec2(10.0f, 10.0f),
            .to = Vec2(110.0f, 10.0f),
            .visible = true,
        },
    };

    EditorTranslateGizmoScreenHit hit;
    EXPECT_FALSE(PickEditorTranslateGizmoScreen(
        Vec2(55.0f, 24.0f), segments, 6.0f, 8.0f, &hit));
}

TEST(EditorGizmoTest, ProjectsRayOntoTranslateAxis) {
    EditorRay ray;
    ray.origin = Vec3(0.0f, 0.0f, 5.0f);
    ray.direction = Normalize(Vec3(2.0f, 0.0f, -5.0f));

    float axis_parameter = 0.0f;
    ASSERT_TRUE(ProjectRayOnEditorGizmoAxis(
        ray, Vec3(0.0f), EditorGizmoAxis::X, &axis_parameter));
    EXPECT_NEAR(axis_parameter, 2.0f, 0.0001f);
}

TEST(EditorGizmoTest, ProjectsRayOntoEditorPlane) {
    EditorRay ray;
    ray.origin = Vec3(1.0f, 2.0f, 5.0f);
    ray.direction = Normalize(Vec3(0.0f, 0.0f, -1.0f));

    Vec3 world_position;
    ASSERT_TRUE(ProjectRayOnEditorPlane(
        ray, Vec3(0.0f, 0.0f, 2.0f), Vec3(0.0f, 0.0f, 1.0f),
        &world_position));
    ExpectVec3Near(world_position, Vec3(1.0f, 2.0f, 2.0f));
}

TEST(EditorGizmoTest, RejectsRayParallelToEditorPlane) {
    EditorRay ray;
    ray.origin = Vec3(0.0f, 0.0f, 5.0f);
    ray.direction = Normalize(Vec3(1.0f, 0.0f, 0.0f));

    Vec3 world_position;
    EXPECT_FALSE(ProjectRayOnEditorPlane(
        ray, Vec3(0.0f), Vec3(0.0f, 0.0f, 1.0f),
        &world_position));
}

TEST(EditorGizmoTest, RejectsPlaneBehindRay) {
    EditorRay ray;
    ray.origin = Vec3(0.0f, 0.0f, 5.0f);
    ray.direction = Normalize(Vec3(0.0f, 0.0f, 1.0f));

    Vec3 world_position;
    EXPECT_FALSE(ProjectRayOnEditorPlane(
        ray, Vec3(0.0f, 0.0f, 2.0f), Vec3(0.0f, 0.0f, 1.0f),
        &world_position));
}

TEST(EditorGizmoTest, ConvertsWorldGizmoMovementToParentLocalPosition) {
    EditorDocument document;
    EditorEntity& parent = document.CreateEntity("Parent");
    parent.transform.position = Vec3(10.0f, 0.0f, 0.0f);
    parent.transform.scale = Vec3(2.0f, 1.0f, 1.0f);

    EditorEntity& child = document.CreateEntity("Child", parent.id);
    child.transform.position = Vec3(1.0f, 0.0f, 0.0f);

    ExpectVec3Near(GetEditorWorldPosition(document, child),
                   Vec3(12.0f, 0.0f, 0.0f));
    ExpectVec3Near(
        ConvertEditorWorldPositionToLocal(
            document, child, Vec3(16.0f, 0.0f, 0.0f)),
        Vec3(3.0f, 0.0f, 0.0f));
}

TEST(EditorGizmoTest, ScalesTranslateGizmoFromCameraDistance) {
    EXPECT_FLOAT_EQ(ComputeEditorGizmoLength(Vec3(0.0f), Vec3(0.0f)),
                    0.65f);
    EXPECT_NEAR(ComputeEditorGizmoLength(
                    Vec3(0.0f), Vec3(0.0f, 0.0f, 10.0f)),
                1.8f, 0.0001f);
}

TEST(EditorGizmoTest, ProjectsWorldPointToViewportPixels) {
    Vec2 screen;
    ASSERT_TRUE(ProjectEditorWorldPointToViewport(
        Mat4(1.0f), Vec3(0.0f, 0.0f, 0.5f),
        Vec2(10.0f, 20.0f), Vec2(210.0f, 120.0f), &screen));
    EXPECT_NEAR(screen.x, 110.0f, 0.0001f);
    EXPECT_NEAR(screen.y, 70.0f, 0.0001f);

    ASSERT_TRUE(ProjectEditorWorldPointToViewport(
        Mat4(1.0f), Vec3(1.0f, 1.0f, 0.5f),
        Vec2(10.0f, 20.0f), Vec2(210.0f, 120.0f), &screen));
    EXPECT_NEAR(screen.x, 210.0f, 0.0001f);
    EXPECT_NEAR(screen.y, 20.0f, 0.0001f);
}

TEST(EditorGizmoTest, RejectsWorldPointOutsideViewportClip) {
    Vec2 screen;
    EXPECT_FALSE(ProjectEditorWorldPointToViewport(
        Mat4(1.0f), Vec3(1.1f, 0.0f, 0.5f),
        Vec2(0.0f), Vec2(100.0f), &screen));
    ASSERT_TRUE(ProjectEditorWorldPointToViewportUnclipped(
        Mat4(1.0f), Vec3(1.1f, 0.0f, 0.5f),
        Vec2(0.0f), Vec2(100.0f), &screen));
    EXPECT_NEAR(screen.x, 105.0f, 0.0001f);
    EXPECT_NEAR(screen.y, 50.0f, 0.0001f);

    EXPECT_FALSE(ProjectEditorWorldPointToViewport(
        Mat4(1.0f), Vec3(0.0f, 0.0f, 1.1f),
        Vec2(0.0f), Vec2(100.0f), &screen));
    EXPECT_FALSE(ProjectEditorWorldPointToViewport(
        Mat4(1.0f), Vec3(0.0f, 0.0f, 0.5f),
        Vec2(100.0f), Vec2(0.0f), &screen));
}

TEST(EditorGizmoTest, ClipsScreenSegmentToViewportRect) {
    Vec2 from(50.0f, 50.0f);
    Vec2 to(140.0f, 50.0f);
    ASSERT_TRUE(ClipEditorScreenSegmentToViewport(
        Vec2(0.0f), Vec2(100.0f), &from, &to));
    EXPECT_NEAR(from.x, 50.0f, 0.0001f);
    EXPECT_NEAR(from.y, 50.0f, 0.0001f);
    EXPECT_NEAR(to.x, 100.0f, 0.0001f);
    EXPECT_NEAR(to.y, 50.0f, 0.0001f);
}

TEST(EditorGizmoTest, RejectsScreenSegmentOutsideViewportRect) {
    Vec2 from(120.0f, 10.0f);
    Vec2 to(140.0f, 90.0f);
    EXPECT_FALSE(ClipEditorScreenSegmentToViewport(
        Vec2(0.0f), Vec2(100.0f), &from, &to));
}

TEST(EditorGizmoTest, AppliesScreenSpaceDragThreshold) {
    EXPECT_FALSE(HasEditorGizmoDragExceededThreshold(
        Vec2(10.0f, 10.0f), Vec2(12.0f, 12.0f), 4.0f));
    EXPECT_TRUE(HasEditorGizmoDragExceededThreshold(
        Vec2(10.0f, 10.0f), Vec2(14.0f, 10.0f), 4.0f));
    EXPECT_TRUE(HasEditorGizmoDragExceededThreshold(
        Vec2(10.0f, 10.0f), Vec2(10.0f, 10.0f), 0.0f));
}

}  // namespace leisure::editor
