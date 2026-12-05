#include "ui/overlay_clip_geometry.h"

#include <array>

#include <gtest/gtest.h>

namespace leisure {
namespace {

void ExpectRect(const UIRect& actual, const UIRect& expected) {
    EXPECT_FLOAT_EQ(actual.min.x, expected.min.x);
    EXPECT_FLOAT_EQ(actual.min.y, expected.min.y);
    EXPECT_FLOAT_EQ(actual.max.x, expected.max.x);
    EXPECT_FLOAT_EQ(actual.max.y, expected.max.y);
}

TEST(OverlayClipGeometryTest, UnclippedGlyphPreservesGeometryAndAtlasUv) {
    const UIRect glyph{{10.0f, 10.0f}, {30.0f, 50.0f}};
    const UIRect uv{{0.25f, 0.125f}, {0.75f, 0.625f}};
    UIRect output, output_uv;
    ASSERT_TRUE(detail::ClipOverlayQuad(glyph, uv, nullptr, &output, &output_uv));
    ExpectRect(output, glyph);
    ExpectRect(output_uv, uv);
    const UIRect clip{{0.0f, 0.0f}, {100.0f, 100.0f}};
    ASSERT_TRUE(detail::ClipOverlayQuad(glyph, uv, &clip, &output, &output_uv));
    ExpectRect(output, glyph);
    ExpectRect(output_uv, uv);
}

TEST(OverlayClipGeometryTest, TopPartialGlyphKeepsOnlyLowerAtlasRows) {
    const UIRect glyph{{10.0f, 10.0f}, {30.0f, 50.0f}};
    const UIRect uv{{0.25f, 0.125f}, {0.75f, 0.625f}};
    const UIRect clip{{0.0f, 20.0f}, {100.0f, 100.0f}};
    UIRect output, output_uv;
    ASSERT_TRUE(detail::ClipOverlayQuad(glyph, uv, &clip, &output, &output_uv));
    ExpectRect(output, {{10.0f, 20.0f}, {30.0f, 50.0f}});
    ExpectRect(output_uv, {{0.25f, 0.25f}, {0.75f, 0.625f}});
}

TEST(OverlayClipGeometryTest, BottomPartialGlyphKeepsOnlyUpperAtlasRows) {
    const UIRect glyph{{10.0f, 10.0f}, {30.0f, 50.0f}};
    const UIRect uv{{0.25f, 0.125f}, {0.75f, 0.625f}};
    const UIRect clip{{0.0f, 0.0f}, {100.0f, 30.0f}};
    UIRect output, output_uv;
    ASSERT_TRUE(detail::ClipOverlayQuad(glyph, uv, &clip, &output, &output_uv));
    ExpectRect(output, {{10.0f, 10.0f}, {30.0f, 30.0f}});
    ExpectRect(output_uv, {{0.25f, 0.125f}, {0.75f, 0.375f}});
}

TEST(OverlayClipGeometryTest, SideAndOutlineOffsetsUseTheirOwnGlyphRectangle) {
    // A two-pixel outline copy crosses both the left and top of the viewport.
    const UIRect outline{{8.0f, 8.0f}, {28.0f, 48.0f}};
    const UIRect uv{{0.25f, 0.125f}, {0.75f, 0.625f}};
    const UIRect clip{{10.0f, 10.0f}, {25.0f, 100.0f}};
    UIRect output, output_uv;
    ASSERT_TRUE(detail::ClipOverlayQuad(outline, uv, &clip, &output, &output_uv));
    ExpectRect(output, {{10.0f, 10.0f}, {25.0f, 48.0f}});
    ExpectRect(output_uv, {{0.30f, 0.15f}, {0.675f, 0.625f}});
}

TEST(OverlayClipGeometryTest, ScrolledOutAndZeroAreaGlyphsEmitNoQuad) {
    const UIRect clip{{0.0f, 20.0f}, {100.0f, 80.0f}};
    const UIRect uv{{0.0f, 0.0f}, {1.0f, 1.0f}};
    const std::array<UIRect, 4> glyphs = {{
        {{10.0f, -30.0f}, {30.0f, 10.0f}},
        {{10.0f, -20.0f}, {30.0f, 20.0f}},
        {{10.0f, 80.0f}, {30.0f, 120.0f}},
        {{10.0f, 40.0f}, {10.0f, 60.0f}},
    }};
    for (const auto& glyph : glyphs) {
        UIRect output, output_uv;
        EXPECT_FALSE(detail::ClipOverlayQuad(glyph, uv, &clip, &output, &output_uv));
    }
}

TEST(OverlayClipGeometryTest, ScrollingDoesNotReanchorPartiallyVisibleText) {
    const UIRect text{{20.0f, -40.0f}, {220.0f, 160.0f}};
    const UIRect clip{{0.0f, 0.0f}, {240.0f, 80.0f}};
    UIRect visible;
    ASSERT_TRUE(detail::ResolveRetainedOverlayRect(text, 1.0f, &clip, &visible));
    ExpectRect(visible, {{20.0f, 0.0f}, {220.0f, 80.0f}});
    const Vec2 top = detail::ResolveRetainedOverlayTextPoint(text, UIAnchor::TopLeft, 1.0f);
    const Vec2 center = detail::ResolveRetainedOverlayTextPoint(text, UIAnchor::CenterLeft, 1.0f);
    EXPECT_FLOAT_EQ(top.x, 20.0f);
    EXPECT_FLOAT_EQ(top.y, -40.0f);
    EXPECT_FLOAT_EQ(center.y, 60.0f);  // Original text center, not viewport 40.
}

TEST(OverlayClipGeometryTest, DpiScalesCommandAndClipInTheSameCoordinateSpace) {
    const UIRect command{{100.0f, 80.0f}, {140.0f, 120.0f}};
    const UIRect logical_clip{{110.0f, 90.0f}, {130.0f, 110.0f}};
    for (float dpi : {1.5f, 2.0f}) {
        const UIRect clip = detail::ScaleOverlayRect(logical_clip, dpi);
        UIRect visible;
        ASSERT_TRUE(detail::ResolveRetainedOverlayRect(command, dpi, &clip, &visible));
        ExpectRect(visible, {{110.0f * dpi, 90.0f * dpi}, {130.0f * dpi, 110.0f * dpi}});
        const Vec2 origin = detail::ResolveRetainedOverlayTextPoint(command, UIAnchor::TopLeft, dpi);
        EXPECT_FLOAT_EQ(origin.x, 100.0f * dpi);
        EXPECT_FLOAT_EQ(origin.y, 80.0f * dpi);
        const UIRect physical_glyph = detail::ScaleOverlayRect(command, dpi);
        UIRect glyph, uv;
        ASSERT_TRUE(detail::ClipOverlayQuad(physical_glyph, {{0.0f, 0.0f}, {1.0f, 1.0f}}, &clip, &glyph, &uv));
        ExpectRect(glyph, visible);
        ExpectRect(uv, {{0.25f, 0.25f}, {0.75f, 0.75f}});
    }
}

TEST(OverlayClipGeometryTest, NestedClipsUseTheirIntersectionAndRejectEmptyStackTop) {
    const UIRect outer{{10.0f, 10.0f}, {90.0f, 90.0f}};
    UIRect nested{{0.0f, 20.0f}, {100.0f, 80.0f}};
    ASSERT_TRUE(detail::IntersectOverlayRect(outer, nested, &nested));
    ExpectRect(nested, {{10.0f, 20.0f}, {90.0f, 80.0f}});
    const UIRect empty{{0.0f, 0.0f}, {0.0f, 0.0f}};
    UIRect glyph, uv;
    EXPECT_FALSE(detail::ClipOverlayQuad(outer, {{0.0f, 0.0f}, {1.0f, 1.0f}}, &empty, &glyph, &uv));
}

}  // namespace
}  // namespace leisure
