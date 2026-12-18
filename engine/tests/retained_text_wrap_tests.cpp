#include <leisure/ui/overlay_ui.h>

#include <algorithm>
#include <string>
#include <vector>

#include <gtest/gtest.h>

namespace leisure {
namespace {

// Independent deterministic font: one Unicode codepoint advances font size,
// with line height 2*size. This exercises the actual retained layout/draw API.
Vec2 TestTextMetrics(std::string_view text, const OverlayTextStyle& style) {
    float width = 0.0f, maximum = 0.0f, lines = 1.0f;
    for (unsigned char c : text) {
        if (c == '\n') { maximum = std::max(maximum, width); width = 0; ++lines; }
        else if ((c & 0xc0u) != 0x80u) width += style.size;
    }
    return {std::max(maximum, width), lines * style.size * 2.0f};
}

std::optional<OverlayShapedLine> ThaiWrapMetrics(
    std::string_view text, const OverlayTextStyle& style) {
    if (text == "ก   A") {
        const float w = style.size;
        return OverlayShapedLine{3 * w, {
            {0, 4, 0, w, false},
            {4, 6, w, 2 * w, true},
            {6, 7, 2 * w, 3 * w, true},
        }};
    }
    if (text == "กิ่งไม้") {
        const float w = style.size;
        return OverlayShapedLine{4 * w, {
            {0, 9, 0, w, false},
            {9, 12, w, 2 * w, true},
            {12, 15, 2 * w, 3 * w, false},
            {15, 21, 3 * w, 4 * w, true},
        }};
    }
    if (text == "กิ่ง" || text == "ไม้") {
        const float w = style.size;
        const size_t boundary = text == "กิ่ง" ? 9 : 3;
        return OverlayShapedLine{2 * w, {
            {0, boundary, 0, w, false},
            {boundary, text.size(), w, 2 * w, true},
        }};
    }
    return std::nullopt;
}

Vec2 ThaiTestTextMetrics(std::string_view text, const OverlayTextStyle& style) {
    if (const auto shaped = ThaiWrapMetrics(text, style)) {
        return {shaped->advance, style.size * 2.0f};
    }
    return TestTextMetrics(text, style);
}

class MeasuredImmediateOverlay final : public OverlayUI {
public:
    Vec2 GetDisplaySize() const override { return {400.0f, 300.0f}; }
    float GetDPIScale() const override { return 1.0f; }
    WorldToScreenResult WorldToScreen(
        const Vec3&, const FrameParams&, const RenderViewport&) const override {
        return {};
    }
    void RectFilled(const UIRect&, const UIColor&, float) override {}
    void RectOutline(const UIRect&, const UIColor&, float, float) override {}
    void Line(Vec2, Vec2, const UIColor&, float) override {}
    void Image(TextureHandle, const UIRect&, const UIColor&) override {}
    void Text(Vec2, std::string_view text, const OverlayTextStyle&, UIAnchor) override {
        drawn.emplace_back(text);
    }
    Vec2 MeasureText(std::string_view text, const OverlayTextStyle& style) const override {
        return ThaiTestTextMetrics(text, style);
    }
    float MeasureLineHeight(const OverlayTextStyle& style) const override {
        return style.size * 2.0f;
    }
    std::optional<OverlayShapedLine> MeasureShapedLine(
        std::string_view text, const OverlayTextStyle& style) const override {
        return ThaiWrapMetrics(text, style);
    }
    std::vector<std::string> drawn;
};

class RetainedTextWrapTest : public testing::Test {
protected:
    void SetUp() override {
        ui.SetViewportSize({400.0f, 300.0f});
        InstallMetrics();
    }
    void InstallMetrics(float multiplier = 1.0f) {
        ui.SetTextMeasureCallbacks(
            [this, multiplier](std::string_view text, const OverlayTextStyle& style) {
                ++measure_calls;
                Vec2 size = TestTextMetrics(text, style);
                size.x *= multiplier;
                return size;
            }, [](const OverlayTextStyle& style) { return style.size * 2.0f; });
    }
    NodeId AddText(std::string text, float width = 70.0f, bool wrap = true) {
        NodeId node = ui.CreateText("Wrapped", std::move(text));
        UiStyle style;
        style.layout.mode = LayoutMode::Absolute;
        style.layout.width = UiLength::Px(width);
        style.layout.height = UiLength::Auto();
        style.font_size = 10.0f;
        style.wrap = wrap;
        ui.SetStyle(node, style);
        ui.Tree().AddChild(ui.Tree().GetRoot(), node);
        return node;
    }
    std::vector<UiDrawCommand> Draw(NodeId node) {
        UiDrawList list;
        ui.BuildDrawList(list);
        std::vector<UiDrawCommand> texts;
        for (const auto& command : list.Commands()) {
            if (command.source == node && command.type == UiDrawCommandType::Text)
                texts.push_back(command);
        }
        return texts;
    }
    UiContext ui;
    size_t measure_calls = 0;
};

TEST_F(RetainedTextWrapTest, EnglishWordsMeasureAndDrawTheSameRealLines) {
    const NodeId node = AddText("one two three");
    const auto draw = Draw(node);
    ASSERT_EQ(draw.size(), 1u);
    EXPECT_EQ(draw[0].text, "one two\nthree");
    EXPECT_FLOAT_EQ(ui.GetLayout(node)->measured_size.y, 40.0f);
    EXPECT_EQ(TestTextMetrics(draw[0].text, draw[0].text_style), Vec2(70.0f, 40.0f));
    EXPECT_FLOAT_EQ(draw[0].rect.max.x - draw[0].rect.min.x, 70.0f);
    EXPECT_EQ(draw[0].text_anchor, UIAnchor::CenterLeft);
    EXPECT_EQ(std::get<TextData>(ui.Tree().GetChecked(node).data).text, "one two three");
}

TEST_F(RetainedTextWrapTest, ThaiUsesWordBreaksBeforeAnOtherwiseFittingCluster) {
    ui.SetTextMeasureCallbacks(
        ThaiTestTextMetrics, [](const OverlayTextStyle& style) { return style.size * 2.0f; },
        ThaiWrapMetrics);
    const NodeId node = AddText("กิ่งไม้", 35.0f);
    const auto draw = Draw(node);
    ASSERT_EQ(draw.size(), 1u);
    EXPECT_EQ(draw[0].text, "กิ่ง\nไม้");
    EXPECT_FLOAT_EQ(ui.GetLayout(node)->measured_size.y, 40.0f);

    MeasuredImmediateOverlay immediate;
    OverlayTextStyle style;
    style.size = 10.0f;
    EXPECT_EQ(immediate.MeasureTextWrapped("กิ่งไม้", 35.0f, style), Vec2(20.0f, 40.0f));
    immediate.TextWrapped({}, "กิ่งไม้", 35.0f, style);
    EXPECT_EQ(immediate.drawn, (std::vector<std::string>{"กิ่ง", "ไม้"}));
}

TEST_F(RetainedTextWrapTest, ThaiTightWidthKeepsClustersAndExplicitParagraphsWhole) {
    ui.SetTextMeasureCallbacks(
        ThaiTestTextMetrics, [](const OverlayTextStyle& style) { return style.size * 2.0f; },
        ThaiWrapMetrics);
    const NodeId node = AddText("AB\nกิ่งไม้\n\nC\n", 5.0f);
    const auto draw = Draw(node);
    ASSERT_EQ(draw.size(), 1u);
    EXPECT_EQ(draw[0].text, "A\nB\nกิ่\nง\nไ\nม้\n\nC\n");
}

TEST_F(RetainedTextWrapTest, ShapedWrapTrimsOnlyEntireWhitespaceClusters) {
    MeasuredImmediateOverlay immediate;
    OverlayTextStyle style;
    style.size = 10.0f;
    immediate.TextWrapped({}, "ก   A", 20.0f, style);
    EXPECT_EQ(immediate.drawn, (std::vector<std::string>{"ก ", "A"}));
}

TEST_F(RetainedTextWrapTest, NestedFixedPanelPassesItsPaddedWidthToMeasurement) {
    const NodeId panel = ui.CreatePanel("Panel");
    LayoutStyle layout;
    layout.mode = LayoutMode::Vertical;
    layout.width = UiLength::Px(100.0f);
    layout.height = UiLength::Auto();
    layout.padding = {15.0f, 0.0f, 15.0f, 0.0f};
    ui.SetLayout(panel, layout);
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    const NodeId node = AddText("one two three");
    layout = ui.Tree().GetChecked(node).style.layout;
    layout.width = UiLength::Stretch();
    ui.SetLayout(node, layout);
    ui.Tree().AddChild(panel, node);
    const auto draw = Draw(node);
    ASSERT_EQ(draw.size(), 1u);
    EXPECT_EQ(draw[0].text, "one two\nthree");
    EXPECT_FLOAT_EQ(ui.GetLayout(node)->measured_size.y, 40.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(panel)->measured_size.y, 40.0f);
    EXPECT_FLOAT_EQ(draw[0].rect.max.x - draw[0].rect.min.x, 70.0f);
}

TEST_F(RetainedTextWrapTest, CjkAndSupplementaryCharactersBreakOnlyBetweenCodepoints) {
    const NodeId node = AddText("珍珠马甲后代🐟", 20.0f);
    const auto draw = Draw(node);
    ASSERT_EQ(draw.size(), 1u);
    EXPECT_EQ(draw[0].text, "珍珠\n马甲\n后代\n🐟");
    EXPECT_FLOAT_EQ(ui.GetLayout(node)->measured_size.y, 80.0f);
}

TEST_F(RetainedTextWrapTest, ExplicitBlankAndTrailingLinesSurviveSoftWrapping) {
    const NodeId node = AddText("one two three\n\nlast\n");
    const auto draw = Draw(node);
    ASSERT_EQ(draw.size(), 1u);
    EXPECT_EQ(draw[0].text, "one two\nthree\n\nlast\n");
    EXPECT_FLOAT_EQ(ui.GetLayout(node)->measured_size.y, 100.0f);
}

TEST_F(RetainedTextWrapTest, LongWordAndSingleTooWideGlyphTerminateWithoutLoss) {
    const NodeId node = AddText("ABCDE", 25.0f);
    auto draw = Draw(node);
    ASSERT_EQ(draw.size(), 1u);
    EXPECT_EQ(draw[0].text, "AB\nCD\nE");
    auto layout = ui.Tree().GetChecked(node).style.layout;
    layout.width = UiLength::Px(1.0f);
    ui.SetLayout(node, layout);
    ui.SetText(node, "鱼A");
    draw = Draw(node);
    ASSERT_EQ(draw.size(), 1u);
    EXPECT_EQ(draw[0].text, "鱼\nA");
    EXPECT_FLOAT_EQ(ui.GetLayout(node)->measured_size.y, 40.0f);
    ui.SetText(node, "鱼\nA\n");
    draw = Draw(node);
    ASSERT_EQ(draw.size(), 1u);
    EXPECT_EQ(draw[0].text, "鱼\nA\n");
    EXPECT_FLOAT_EQ(ui.GetLayout(node)->measured_size.y, 60.0f);
}

TEST_F(RetainedTextWrapTest, EmptyAndZeroWidthBoxesProduceNoText) {
    const NodeId zero = AddText("cannot fit", 0.0f);
    EXPECT_TRUE(Draw(zero).empty());
    EXPECT_FLOAT_EQ(ui.GetLayout(zero)->measured_size.y, 0.0f);
    const NodeId empty = AddText("");
    EXPECT_TRUE(Draw(empty).empty());
    EXPECT_FLOAT_EQ(ui.GetLayout(empty)->measured_size.y, 0.0f);
}

TEST_F(RetainedTextWrapTest, DpiScalingKeepsLogicalBreaksAndFontSize) {
    const NodeId node = AddText("one two three");
    for (float dpi : {1.0f, 1.5f, 2.0f}) {
        ui.SetViewportSize(Vec2(400.0f, 300.0f) * dpi);
        ui.SetDpiScale(dpi);
        const auto draw = Draw(node);
        ASSERT_EQ(draw.size(), 1u);
        EXPECT_EQ(draw[0].text, "one two\nthree");
        EXPECT_FLOAT_EQ(draw[0].text_style.size, 10.0f);
        EXPECT_FLOAT_EQ(draw[0].rect.max.x - draw[0].rect.min.x, 70.0f);
        EXPECT_FLOAT_EQ(ui.GetLayout(node)->measured_size.y, 40.0f);
    }
}

TEST_F(RetainedTextWrapTest, CleanAndColorOnlyFramesDoNotRepeatFontMeasurements) {
    const NodeId node = AddText("one two three");
    ASSERT_EQ(Draw(node).size(), 1u);
    const auto calls = measure_calls;
    ASSERT_GT(calls, 0u);
    Draw(node);
    EXPECT_EQ(measure_calls, calls);
    ui.SetTextColor(node, {0.3f, 0.4f, 0.5f, 1.0f});
    const auto draw = Draw(node);
    ASSERT_EQ(draw.size(), 1u);
    EXPECT_FLOAT_EQ(draw[0].text_style.color.r, 0.3f);
    EXPECT_EQ(measure_calls, calls);
}

TEST_F(RetainedTextWrapTest, WidthTextSizeAndFontCallbackChangesInvalidateTheCache) {
    const NodeId node = AddText("one two three");
    Draw(node);
    auto style = ui.Tree().GetChecked(node).style;
    style.layout.width = UiLength::Px(50.0f);
    ui.SetStyle(node, style);
    EXPECT_EQ(Draw(node).at(0).text, "one\ntwo\nthree");
    ui.SetText(node, "abcd");
    EXPECT_EQ(Draw(node).at(0).text, "abcd");
    style.font_size = 20.0f;
    ui.SetStyle(node, style);
    EXPECT_EQ(Draw(node).at(0).text, "ab\ncd");
    InstallMetrics(2.0f);
    EXPECT_EQ(Draw(node).at(0).text, "a\nb\nc\nd");
}

TEST_F(RetainedTextWrapTest, UnwrappedTextAndAlignmentRemainUnchanged) {
    const NodeId node = AddText("one two three", 70.0f, false);
    auto style = ui.Tree().GetChecked(node).style;
    style.text_align = TextAlign::Right;
    ui.SetStyle(node, style);
    const auto draw = Draw(node);
    ASSERT_EQ(draw.size(), 1u);
    EXPECT_EQ(draw[0].text, "one two three");
    EXPECT_EQ(draw[0].text_anchor, UIAnchor::CenterRight);
    EXPECT_FLOAT_EQ(ui.GetLayout(node)->measured_size.y, 20.0f);
}

TEST_F(RetainedTextWrapTest, DestroyedNodeLayoutDoesNotLeakIntoReusedSlot) {
    NodeId node = AddText("one two three");
    Draw(node);
    const NodeId previous = node;
    ui.Destroy(node);
    node = AddText("short");
    EXPECT_NE(node, previous);
    EXPECT_EQ(Draw(node).at(0).text, "short");
    EXPECT_FLOAT_EQ(ui.GetLayout(node)->measured_size.y, 20.0f);
}

}  // namespace
}  // namespace leisure
