#include <leisure/editor/editor_camera_visualization.h>

#include <array>
#include <cmath>

#include <gtest/gtest.h>

namespace leisure::editor {
namespace {

void ExpectVec3Near(const Vec3& actual, const Vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, 0.0001f);
    EXPECT_NEAR(actual.y, expected.y, 0.0001f);
    EXPECT_NEAR(actual.z, expected.z, 0.0001f);
}

}  // namespace

TEST(EditorCameraVisualizationTest, BuildsPerspectiveFrustumLines) {
    EditorCameraFrustumDesc desc;
    desc.origin = Vec3(0.0f);
    desc.forward = Vec3(0.0f, 0.0f, -1.0f);
    desc.right = Vec3(1.0f, 0.0f, 0.0f);
    desc.up = Vec3(0.0f, 1.0f, 0.0f);
    desc.vertical_fov = Radians(90.0f);
    desc.aspect_ratio = 1.0f;
    desc.near_plane = 0.1f;
    desc.far_plane = 100.0f;
    desc.visual_far_plane = 2.0f;

    const auto lines = BuildEditorCameraFrustumLines(desc);
    ASSERT_EQ(lines.size(), kEditorCameraFrustumLineCount);

    ExpectVec3Near(lines[0].from, Vec3(0.0f));
    ExpectVec3Near(lines[0].to, Vec3(-2.0f, 2.0f, -2.0f));
    ExpectVec3Near(lines[1].to, Vec3(2.0f, 2.0f, -2.0f));
    ExpectVec3Near(lines[2].to, Vec3(2.0f, -2.0f, -2.0f));
    ExpectVec3Near(lines[3].to, Vec3(-2.0f, -2.0f, -2.0f));
    ExpectVec3Near(lines[4].from, Vec3(-2.0f, 2.0f, -2.0f));
    ExpectVec3Near(lines[4].to, Vec3(2.0f, 2.0f, -2.0f));
    ExpectVec3Near(lines[8].from, Vec3(-0.1f, 0.1f, -0.1f));
    ExpectVec3Near(lines[8].to, Vec3(0.1f, 0.1f, -0.1f));
}

TEST(EditorCameraVisualizationTest, BuildsOrthographicFrustumBox) {
    EditorCameraFrustumDesc desc;
    desc.orthographic = true;
    desc.origin = Vec3(0.0f);
    desc.forward = Vec3(0.0f, 0.0f, -1.0f);
    desc.right = Vec3(1.0f, 0.0f, 0.0f);
    desc.up = Vec3(0.0f, 1.0f, 0.0f);
    desc.orthographic_size = 4.0f;
    desc.aspect_ratio = 2.0f;
    desc.near_plane = 0.5f;
    desc.far_plane = 100.0f;
    desc.visual_far_plane = 3.0f;

    const auto lines = BuildEditorCameraFrustumLines(desc);
    ASSERT_EQ(lines.size(), kEditorCameraFrustumLineCount);

    ExpectVec3Near(lines[0].from, Vec3(-4.0f, 2.0f, -0.5f));
    ExpectVec3Near(lines[0].to, Vec3(-4.0f, 2.0f, -3.0f));
    ExpectVec3Near(lines[4].from, Vec3(-4.0f, 2.0f, -3.0f));
    ExpectVec3Near(lines[4].to, Vec3(4.0f, 2.0f, -3.0f));
    ExpectVec3Near(lines[8].from, Vec3(-4.0f, 2.0f, -0.5f));
    ExpectVec3Near(lines[8].to, Vec3(4.0f, 2.0f, -0.5f));
}

TEST(EditorCameraVisualizationTest, BuildsAimHandleAtVisualFarCenter) {
    EditorCameraFrustumDesc desc;
    desc.origin = Vec3(1.0f, 2.0f, 3.0f);
    desc.forward = Vec3(0.0f, 0.0f, -2.0f);
    desc.near_plane = 0.1f;
    desc.far_plane = 100.0f;
    desc.visual_far_plane = 4.0f;

    ExpectVec3Near(
        BuildEditorCameraFrustumAimHandle(desc),
        Vec3(1.0f, 2.0f, -1.0f));
}

TEST(EditorCameraVisualizationTest, ClampsVisualFarPlane) {
    EXPECT_NEAR(
        ComputeEditorCameraFrustumVisualFarPlane(0.1f, 10.0f, 2.0f),
        2.0f, 0.0001f);
    EXPECT_NEAR(
        ComputeEditorCameraFrustumVisualFarPlane(0.1f, 1.0f, 5.0f),
        1.0f, 0.0001f);
    EXPECT_GT(
        ComputeEditorCameraFrustumVisualFarPlane(-1.0f, -2.0f, 0.0f),
        0.0f);
}

TEST(EditorCameraVisualizationTest, HandlesDegenerateAxes) {
    EditorCameraFrustumDesc desc;
    desc.forward = Vec3(1.0f, 0.0f, 0.0f);
    desc.right = Vec3(1.0f, 0.0f, 0.0f);
    desc.up = Vec3(1.0f, 0.0f, 0.0f);
    desc.vertical_fov = Radians(60.0f);
    desc.aspect_ratio = 1.0f;
    desc.visual_far_plane = 1.0f;

    const auto lines = BuildEditorCameraFrustumLines(desc);
    for (const EditorCameraFrustumLine& line : lines) {
        EXPECT_TRUE(std::isfinite(line.from.x));
        EXPECT_TRUE(std::isfinite(line.from.y));
        EXPECT_TRUE(std::isfinite(line.from.z));
        EXPECT_TRUE(std::isfinite(line.to.x));
        EXPECT_TRUE(std::isfinite(line.to.y));
        EXPECT_TRUE(std::isfinite(line.to.z));
    }
}

TEST(EditorCameraVisualizationTest, PicksScreenSpaceFrustumLine) {
    const std::array<EditorCameraFrustumScreenLine, 2> lines = {
        EditorCameraFrustumScreenLine{
            .from = Vec2(10.0f, 10.0f),
            .to = Vec2(110.0f, 10.0f),
            .visible = true,
        },
        EditorCameraFrustumScreenLine{
            .from = Vec2(20.0f, 40.0f),
            .to = Vec2(120.0f, 40.0f),
            .visible = false,
        },
    };

    EditorCameraFrustumScreenHit hit;
    ASSERT_TRUE(PickEditorCameraFrustumScreen(
        Vec2(60.0f, 13.0f), Vec2(0.0f), false, lines,
        5.0f, 8.0f, &hit));
    EXPECT_FALSE(hit.origin);
    EXPECT_NEAR(hit.distance_pixels, 3.0f, 0.0001f);
}

TEST(EditorCameraVisualizationTest, PicksScreenSpaceOriginHandle) {
    const std::array<EditorCameraFrustumScreenLine, 1> lines = {
        EditorCameraFrustumScreenLine{
            .from = Vec2(10.0f, 10.0f),
            .to = Vec2(110.0f, 10.0f),
            .visible = true,
        },
    };

    EditorCameraFrustumScreenHit hit;
    ASSERT_TRUE(PickEditorCameraFrustumScreen(
        Vec2(53.0f, 54.0f), Vec2(50.0f, 50.0f), true, lines,
        5.0f, 8.0f, &hit));
    EXPECT_TRUE(hit.origin);
    EXPECT_NEAR(hit.distance_pixels, 5.0f, 0.0001f);
}

TEST(EditorCameraVisualizationTest, PicksScreenSpaceAimHandleOnly) {
    EditorCameraFrustumScreenHit hit;
    ASSERT_TRUE(PickEditorCameraFrustumAimHandleScreen(
        Vec2(106.0f, 24.0f), Vec2(110.0f, 20.0f), true,
        8.0f, &hit));
    EXPECT_FALSE(hit.origin);
    EXPECT_NEAR(hit.distance_pixels, 5.6568f, 0.0001f);

    EXPECT_FALSE(PickEditorCameraFrustumAimHandleScreen(
        Vec2(50.0f, 22.0f), Vec2(110.0f, 20.0f), true,
        8.0f, &hit));
}

TEST(EditorCameraVisualizationTest, RejectsScreenSpaceMiss) {
    const std::array<EditorCameraFrustumScreenLine, 1> lines = {
        EditorCameraFrustumScreenLine{
            .from = Vec2(10.0f, 10.0f),
            .to = Vec2(110.0f, 10.0f),
            .visible = true,
        },
    };

    EditorCameraFrustumScreenHit hit;
    EXPECT_FALSE(PickEditorCameraFrustumScreen(
        Vec2(60.0f, 30.0f), Vec2(50.0f, 50.0f), true, lines,
        5.0f, 8.0f, &hit));
}

}  // namespace leisure::editor
