#include <leisure/editor/editor_light_visualization.h>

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

TEST(EditorLightVisualizationTest, BuildsDirectionalLightLine) {
    EditorLightOverlayDesc desc;
    desc.type = EditorLightType::Directional;
    desc.origin = Vec3(0.0f);
    desc.direction = Vec3(0.0f, -2.0f, 0.0f);
    desc.range = 10.0f;
    desc.visual_length = 4.0f;

    const EditorLightOverlay overlay = BuildEditorLightOverlay(desc);
    ASSERT_TRUE(overlay.lines[0].visible);
    ExpectVec3Near(overlay.lines[0].from, Vec3(0.0f, 2.0f, 0.0f));
    ExpectVec3Near(overlay.lines[0].to, Vec3(0.0f, -2.0f, 0.0f));
}

TEST(EditorLightVisualizationTest, BuildsPointLightRangeHint) {
    EditorLightOverlayDesc desc;
    desc.type = EditorLightType::Point;
    desc.origin = Vec3(1.0f, 2.0f, 3.0f);
    desc.range = 2.0f;
    desc.visual_length = 5.0f;

    const EditorLightOverlay overlay = BuildEditorLightOverlay(desc);
    ASSERT_TRUE(overlay.lines[0].visible);
    ExpectVec3Near(overlay.origin, Vec3(1.0f, 2.0f, 3.0f));
    ExpectVec3Near(overlay.lines[0].from, Vec3(1.0f, 2.0f, 3.0f));
    ExpectVec3Near(overlay.lines[0].to, Vec3(3.0f, 2.0f, 3.0f));
}

TEST(EditorLightVisualizationTest, PicksScreenSpaceLightLine) {
    const std::array<EditorLightOverlayScreenLine, 1> lines = {
        EditorLightOverlayScreenLine{
            .from = Vec2(10.0f, 20.0f),
            .to = Vec2(110.0f, 20.0f),
            .visible = true,
        },
    };

    EditorLightOverlayScreenHit hit;
    ASSERT_TRUE(PickEditorLightOverlayScreen(
        Vec2(50.0f, 23.0f), Vec2(0.0f), false, lines,
        5.0f, 8.0f, &hit));
    EXPECT_FALSE(hit.origin);
    EXPECT_NEAR(hit.distance_pixels, 3.0f, 0.0001f);
}

TEST(EditorLightVisualizationTest, PicksScreenSpaceLightOrigin) {
    const std::array<EditorLightOverlayScreenLine, 1> lines = {
        EditorLightOverlayScreenLine{
            .from = Vec2(10.0f, 20.0f),
            .to = Vec2(110.0f, 20.0f),
            .visible = true,
        },
    };

    EditorLightOverlayScreenHit hit;
    ASSERT_TRUE(PickEditorLightOverlayScreen(
        Vec2(53.0f, 54.0f), Vec2(50.0f, 50.0f), true, lines,
        5.0f, 8.0f, &hit));
    EXPECT_TRUE(hit.origin);
    EXPECT_NEAR(hit.distance_pixels, 5.0f, 0.0001f);
}

TEST(EditorLightVisualizationTest, PicksOnlyScreenSpaceLightOrigin) {
    const std::array<EditorLightOverlayScreenLine, 1> lines = {
        EditorLightOverlayScreenLine{
            .from = Vec2(10.0f, 20.0f),
            .to = Vec2(110.0f, 20.0f),
            .visible = true,
        },
    };

    EditorLightOverlayScreenHit hit;
    ASSERT_TRUE(PickEditorLightOverlayOriginScreen(
        Vec2(53.0f, 54.0f), Vec2(50.0f, 50.0f), true, lines,
        5.0f, 8.0f, &hit));
    EXPECT_TRUE(hit.origin);

    ASSERT_TRUE(PickEditorLightOverlayOriginScreen(
        Vec2(55.0f, 20.0f), Vec2(50.0f, 20.0f), true, lines,
        5.0f, 8.0f, &hit));
    EXPECT_TRUE(hit.origin);
    EXPECT_NEAR(hit.distance_pixels, 5.0f, 0.0001f);

    EXPECT_FALSE(PickEditorLightOverlayOriginScreen(
        Vec2(50.0f, 23.0f), Vec2(50.0f, 50.0f), true, lines,
        5.0f, 8.0f, &hit));
}

TEST(EditorLightVisualizationTest, PicksScreenSpaceLightDirectionHandle) {
    const std::array<EditorLightOverlayScreenLine, 1> lines = {
        EditorLightOverlayScreenLine{
            .from = Vec2(10.0f, 20.0f),
            .to = Vec2(110.0f, 20.0f),
            .visible = true,
        },
    };

    EditorLightOverlayScreenHit hit;
    ASSERT_TRUE(PickEditorLightOverlayDirectionHandleScreen(
        Vec2(106.0f, 24.0f), lines, 8.0f, &hit));
    EXPECT_FALSE(hit.origin);
    EXPECT_NEAR(hit.distance_pixels, 5.6568f, 0.0001f);

    EXPECT_FALSE(PickEditorLightOverlayDirectionHandleScreen(
        Vec2(50.0f, 22.0f), lines, 8.0f, &hit));
}

TEST(EditorLightVisualizationTest, RejectsScreenSpaceMiss) {
    const std::array<EditorLightOverlayScreenLine, 1> lines = {
        EditorLightOverlayScreenLine{
            .from = Vec2(10.0f, 20.0f),
            .to = Vec2(110.0f, 20.0f),
            .visible = true,
        },
    };

    EditorLightOverlayScreenHit hit;
    EXPECT_FALSE(PickEditorLightOverlayScreen(
        Vec2(50.0f, 40.0f), Vec2(80.0f, 80.0f), true, lines,
        5.0f, 8.0f, &hit));
}

}  // namespace leisure::editor
