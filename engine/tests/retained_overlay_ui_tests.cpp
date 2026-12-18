#include <leisure/ui/overlay_ui.h>

#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

#include <gtest/gtest.h>

namespace leisure {
namespace {

class FakeUiResourceProvider final : public IUiResourceProvider {
public:
    TextureHandle LoadTexture(std::string_view path) override {
        last_texture_path = std::string(path);
        return TextureHandle::FromParts(7, 1);
    }

    std::string LoadTextFile(std::string_view path) override {
        const auto it = text_files.find(std::string(path));
        return it == text_files.end() ? std::string{} : it->second;
    }

    bool Exists(std::string_view) const override {
        return true;
    }

    std::string last_texture_path;
    std::unordered_map<std::string, std::string> text_files;
};

class FakeViewModel final : public IViewModel {
public:
    bool GetValue(std::string_view path, VariantValue& out) const override {
        const auto it = values_.find(std::string(path));
        if (it == values_.end()) {
            return false;
        }
        out = it->second;
        return true;
    }

    bool SetValue(std::string_view path, const VariantValue& value) override {
        const std::string key(path);
        values_[key] = value;
        ++versions_[key];
        return true;
    }

    uint64_t GetVersion(std::string_view path) const override {
        const auto it = versions_.find(std::string(path));
        return it == versions_.end() ? 0 : it->second;
    }

private:
    std::unordered_map<std::string, VariantValue> values_;
    std::unordered_map<std::string, uint64_t> versions_;
};

UiInputFrame ClickFrame(Vec2 position, UiPointerEventType type) {
    UiInputFrame frame;
    frame.pointer_events.push_back(UiPointerEvent{
        .type = type,
        .position = position,
        .button = MouseButton::Left,
    });
    return frame;
}

UiInputFrame PointerFrame(
    Vec2 position, UiPointerEventType type, uint32_t pointer_id) {
    UiInputFrame frame;
    frame.pointer_events.push_back(UiPointerEvent{
        .type = type,
        .pointer_id = pointer_id,
        .position = position,
        .button = MouseButton::Left,
    });
    return frame;
}

UiInputFrame WheelFrame(Vec2 position, float wheel_delta) {
    UiInputFrame frame;
    frame.pointer_events.push_back(UiPointerEvent{
        .type = UiPointerEventType::Wheel,
        .position = position,
        .delta = Vec2(0.0f, wheel_delta),
        .wheel_delta = wheel_delta,
    });
    return frame;
}

UiInputFrame NavigationFrame(NavigationDirection direction) {
    UiInputFrame frame;
    frame.navigation_events.push_back(UiNavigationEvent{
        .direction = direction,
    });
    return frame;
}

UiInputFrame TextFrame(std::string text) {
    UiInputFrame frame;
    frame.text_events.push_back(std::move(text));
    return frame;
}

UiInputFrame CompositionFrame(
    UiTextCompositionEventType type, std::string text = {}) {
    UiInputFrame frame;
    frame.text_composition_events.push_back(UiTextCompositionEvent{
        .type = type,
        .utf8 = std::move(text),
    });
    return frame;
}

std::string Utf8Replacement() {
    std::string text;
    text.push_back(static_cast<char>(0xEFu));
    text.push_back(static_cast<char>(0xBFu));
    text.push_back(static_cast<char>(0xBDu));
    return text;
}

std::string InvalidUtf8Sample() {
    std::string text;
    text.push_back(static_cast<char>(0xC3u));
    text.push_back('(');
    return text;
}

UiInputFrame KeyFrame(
    KeyCode key, UiKeyEventType type = UiKeyEventType::Down,
    InputModifierMask modifiers = 0) {
    UiInputFrame frame;
    frame.key_events.push_back(UiKeyEvent{
        .type = type,
        .key = key,
        .modifiers = modifiers,
    });
    return frame;
}

LayoutStyle FixedLayout(float x, float y, float width, float height) {
    LayoutStyle layout;
    layout.mode = LayoutMode::Absolute;
    layout.absolute_position = Vec2(x, y);
    layout.width = UiLength::Px(width);
    layout.height = UiLength::Px(height);
    return layout;
}

TEST(RetainedOverlayUiTest, LengthFactoriesCreateExpectedUnits) {
    EXPECT_EQ(UiLength::Auto().unit, LengthUnit::Auto);
    EXPECT_EQ(UiLength::Px(12.0f).unit, LengthUnit::Px);
    EXPECT_EQ(UiLength::Percent(0.5f).unit, LengthUnit::Percent);
    EXPECT_EQ(UiLength::Stretch().unit, LengthUnit::Stretch);
}

TEST(RetainedOverlayUiTest, DirtyFlagsSupportBitOperations) {
    DirtyFlags flags = DirtyFlags::Layout | DirtyFlags::Paint;
    EXPECT_TRUE(HasFlag(flags, DirtyFlags::Layout));
    EXPECT_TRUE(HasFlag(flags, DirtyFlags::Paint));
    flags &= ~DirtyFlags::Layout;
    EXPECT_FALSE(HasFlag(flags, DirtyFlags::Layout));
    EXPECT_TRUE(HasFlag(flags, DirtyFlags::Paint));
}

TEST(RetainedOverlayUiTest, StateFlagsSupportBitOperations) {
    UiStateFlags flags = UiStateFlags::Hover | UiStateFlags::Focused;
    EXPECT_TRUE(HasFlag(flags, UiStateFlags::Hover));
    EXPECT_TRUE(HasFlag(flags, UiStateFlags::Focused));
    flags &= ~UiStateFlags::Hover;
    EXPECT_FALSE(HasFlag(flags, UiStateFlags::Hover));
}

TEST(RetainedOverlayUiTest, TreeCreatesAliveRoot) {
    UiTree tree;
    EXPECT_TRUE(tree.IsAlive(tree.GetRoot()));
    EXPECT_EQ(tree.GetChecked(tree.GetRoot()).name, "Root");
}

TEST(RetainedOverlayUiTest, TreeInvalidatesDestroyedGeneration) {
    UiTree tree;
    NodeId node = tree.CreateNode(WidgetType::Panel, "A");
    EXPECT_TRUE(tree.IsAlive(node));
    tree.DestroyNode(node);
    EXPECT_FALSE(tree.IsAlive(node));
    NodeId reused = tree.CreateNode(WidgetType::Panel, "B");
    EXPECT_TRUE(tree.IsAlive(reused));
    EXPECT_NE(node, reused);
}

TEST(RetainedOverlayUiTest, TreeDestroysChildrenRecursively) {
    UiTree tree;
    NodeId parent = tree.CreateNode(WidgetType::Panel, "Parent");
    NodeId child = tree.CreateNode(WidgetType::Panel, "Child");
    tree.AddChild(tree.GetRoot(), parent);
    tree.AddChild(parent, child);
    tree.DestroyNode(parent);
    EXPECT_FALSE(tree.IsAlive(parent));
    EXPECT_FALSE(tree.IsAlive(child));
}

TEST(RetainedOverlayUiTest, TreeCreatesAndDestroysThousandNodes) {
    UiTree tree;
    std::vector<NodeId> nodes;
    nodes.reserve(1000);
    for (uint32_t i = 0; i < 1000; ++i) {
        NodeId node = tree.CreateNode(WidgetType::Panel, "Node");
        tree.AddChild(tree.GetRoot(), node);
        nodes.push_back(node);
    }
    EXPECT_EQ(tree.AliveCount(), 1001u);
    for (NodeId node : nodes) {
        tree.DestroyNode(node);
    }
    EXPECT_EQ(tree.AliveCount(), 1u);
}

TEST(RetainedOverlayUiTest, TreeMaintainsParentChildRelationship) {
    UiTree tree;
    NodeId parent = tree.CreateNode(WidgetType::Panel, "Parent");
    NodeId child = tree.CreateNode(WidgetType::Panel, "Child");
    tree.AddChild(parent, child);
    EXPECT_EQ(tree.GetChecked(child).parent, parent);
    ASSERT_EQ(tree.GetChecked(parent).children.size(), 1u);
    EXPECT_EQ(tree.GetChecked(parent).children[0], child);
    tree.RemoveChild(child);
    EXPECT_FALSE(tree.GetChecked(child).parent.IsValid());
    EXPECT_TRUE(tree.GetChecked(parent).children.empty());
}

TEST(RetainedOverlayUiTest, TreeCanReorderSiblings) {
    UiTree tree;
    NodeId parent = tree.CreateNode(WidgetType::Panel, "Parent");
    NodeId a = tree.CreateNode(WidgetType::Panel, "A");
    NodeId b = tree.CreateNode(WidgetType::Panel, "B");
    tree.AddChild(parent, a);
    tree.AddChild(parent, b);
    tree.SetSiblingIndex(b, 0);
    ASSERT_EQ(tree.GetChecked(parent).children.size(), 2u);
    EXPECT_EQ(tree.GetChecked(parent).children[0], b);
    EXPECT_EQ(tree.GetChecked(parent).children[1], a);
}

TEST(RetainedOverlayUiTest, TreeFindsByNameAndPath) {
    UiTree tree;
    NodeId menu = tree.CreateNode(WidgetType::Panel, "Menu");
    NodeId start = tree.CreateNode(WidgetType::Button, "Start");
    tree.AddChild(tree.GetRoot(), menu);
    tree.AddChild(menu, start);
    EXPECT_EQ(tree.FindByName("Start"), start);
    EXPECT_EQ(tree.FindByPath("Root/Menu/Start"), start);
    EXPECT_FALSE(tree.FindByPath("Root/Menu/Missing").IsValid());
}

TEST(RetainedOverlayUiTest, DirtyPropagationMarksParentLayout) {
    UiTree tree;
    NodeId parent = tree.CreateNode(WidgetType::Panel, "Parent");
    NodeId child = tree.CreateNode(WidgetType::Panel, "Child");
    tree.AddChild(parent, child);
    tree.GetChecked(parent).dirty = DirtyFlags::None;
    tree.GetChecked(child).dirty = DirtyFlags::None;
    tree.MarkDirty(child, DirtyFlags::Layout);
    EXPECT_TRUE(HasFlag(tree.GetChecked(parent).dirty, DirtyFlags::Layout));
}

TEST(RetainedOverlayUiTest, StyleRuleMatchesClassAndHoverState) {
    UiContext ui;
    NodeId button = ui.CreateButton("Start");
    ui.SetLayout(button, FixedLayout(0, 0, 120, 40));
    ui.AddClass(button, "primary");
    ui.Tree().AddChild(ui.Tree().GetRoot(), button);
    ui.AddStyleRule(UiStyleRule{
        .selector = UiStyleSelector{
            .type = WidgetType::Button,
            .class_name = std::string("primary"),
            .required_states = UiStateFlags::Hover,
        },
        .patch = UiStylePatch{
            .text_color = UIColor{0.2f, 0.8f, 1.0f, 1.0f},
        },
    });

    UiInputFrame move;
    move.pointer_events.push_back(UiPointerEvent{
        .type = UiPointerEventType::Move,
        .position = Vec2(10.0f, 10.0f),
    });
    ui.ProcessInput(move);
    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);

    const UiNode& resolved = ui.Tree().GetChecked(button);
    EXPECT_FLOAT_EQ(resolved.resolved_style.text_color.r, 0.2f);
    EXPECT_FLOAT_EQ(resolved.resolved_style.text_color.g, 0.8f);
    EXPECT_FLOAT_EQ(resolved.resolved_style.text_color.b, 1.0f);
}

TEST(RetainedOverlayUiTest, InlineStyleOverridesStyleRule) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Panel");
    ui.AddClass(panel, "panel");
    UiStyle inline_style;
    inline_style.layout = FixedLayout(0, 0, 100, 40);
    inline_style.classes.push_back("panel");
    inline_style.background_color = {0.0f, 0.8f, 0.2f, 1.0f};
    ui.SetStyle(panel, inline_style);
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    ui.AddStyleRule(UiStyleRule{
        .selector = UiStyleSelector{
            .class_name = std::string("panel"),
        },
        .patch = UiStylePatch{
            .background_color = UIColor{1.0f, 0.0f, 0.0f, 1.0f},
        },
    });

    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);

    const UiNode& resolved = ui.Tree().GetChecked(panel);
    EXPECT_FLOAT_EQ(resolved.resolved_style.background_color.r, 0.0f);
    EXPECT_FLOAT_EQ(resolved.resolved_style.background_color.g, 0.8f);
    EXPECT_FLOAT_EQ(resolved.resolved_style.background_color.b, 0.2f);
}

TEST(RetainedOverlayUiTest, ThemeTokensResolveJsonStyleAndSwitch) {
    UiContext ui;
    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "tokens": {
        "color.panel": "#102030ff",
        "color.text": "#f0e0d0ff",
        "font.body": "RuntimeSans"
      },
      "root": {
        "type": "Text",
        "name": "Title",
        "text": "Tokenized",
        "style": {
          "width": 160,
          "height": 28,
          "backgroundColor": "$color.panel",
          "textColor": "$color.text",
          "fontFamily": "$font.body"
        }
      }
    })json");

    ASSERT_TRUE(result.ok);
    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);

    const UiNode& title = ui.Tree().GetChecked(result.root);
    EXPECT_FLOAT_EQ(title.resolved_style.background_color.r, 16.0f / 255.0f);
    EXPECT_FLOAT_EQ(title.resolved_style.background_color.g, 32.0f / 255.0f);
    EXPECT_FLOAT_EQ(title.resolved_style.background_color.b, 48.0f / 255.0f);
    EXPECT_FLOAT_EQ(title.resolved_style.text_color.r, 240.0f / 255.0f);
    EXPECT_EQ(title.resolved_style.font_family, "RuntimeSans");

    UiTheme theme;
    theme.tokens["color.panel"] = "#804020ff";
    theme.tokens["color.text"] = "#d0e0f0ff";
    theme.tokens["font.body"] = "RuntimeSerif";
    ui.SetTheme(std::move(theme));
    ui.BuildDrawList(draw_list);

    const UiNode& updated = ui.Tree().GetChecked(result.root);
    EXPECT_FLOAT_EQ(updated.resolved_style.background_color.r, 128.0f / 255.0f);
    EXPECT_FLOAT_EQ(updated.resolved_style.background_color.g, 64.0f / 255.0f);
    EXPECT_FLOAT_EQ(updated.resolved_style.background_color.b, 32.0f / 255.0f);
    EXPECT_FLOAT_EQ(updated.resolved_style.text_color.b, 240.0f / 255.0f);
    EXPECT_EQ(updated.resolved_style.font_family, "RuntimeSerif");
}

TEST(RetainedOverlayUiTest, DocumentLoadsStylesheetRulesAndThemeTokens) {
    FakeUiResourceProvider resources;
    resources.text_files["ui/styles/default.uistyle.json"] = R"json({
      "tokens": {
        "color.primary": "#224466ff",
        "color.hoverText": "#ffeeddff"
      },
      "rules": [
        {
          "selector": ".primary",
          "style": {
            "width": 120,
            "height": 40,
            "backgroundColor": "$color.primary"
          }
        },
        {
          "selector": ".primary:hover",
          "style": {
            "textColor": "$color.hoverText"
          }
        }
      ]
    })json";

    UiContext ui(&resources);
    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "stylesheets": ["ui/styles/default.uistyle.json"],
      "root": {
        "type": "Button",
        "name": "StartButton",
        "classes": ["primary"],
        "children": [
          { "type": "Text", "name": "Label", "text": "Start" }
        ]
      }
    })json", {}, "menu.ui.json");

    ASSERT_TRUE(result.ok);
    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);

    const UiNode& button = ui.Tree().GetChecked(result.root);
    EXPECT_FLOAT_EQ(button.resolved_style.background_color.r, 34.0f / 255.0f);
    EXPECT_FLOAT_EQ(button.resolved_style.background_color.g, 68.0f / 255.0f);
    EXPECT_FLOAT_EQ(button.resolved_style.background_color.b, 102.0f / 255.0f);
    ASSERT_NE(ui.GetLayout(result.root), nullptr);
    EXPECT_FLOAT_EQ(ui.GetLayout(result.root)->measured_size.x, 120.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(result.root)->measured_size.y, 40.0f);

    ui.ProcessInput(UiInputFrame{
        .pointer_events = {
            UiPointerEvent{
                .type = UiPointerEventType::Move,
                .position = Vec2(8.0f, 8.0f),
            },
        },
    });
    ui.BuildDrawList(draw_list);

    const UiNode& hovered = ui.Tree().GetChecked(result.root);
    EXPECT_FLOAT_EQ(hovered.resolved_style.text_color.r, 255.0f / 255.0f);
    EXPECT_FLOAT_EQ(hovered.resolved_style.text_color.g, 238.0f / 255.0f);
    EXPECT_FLOAT_EQ(hovered.resolved_style.text_color.b, 221.0f / 255.0f);
}

TEST(RetainedOverlayUiTest, TextSetterMarksTextLayoutAndPaintDirty) {
    UiContext ui;
    NodeId text = ui.CreateText("Title", "Old");
    ui.Tree().GetChecked(text).dirty = DirtyFlags::None;
    ui.SetText(text, "New");
    EXPECT_TRUE(HasFlag(ui.Tree().GetChecked(text).dirty, DirtyFlags::Text));
    EXPECT_TRUE(HasFlag(ui.Tree().GetChecked(text).dirty, DirtyFlags::Layout));
    EXPECT_TRUE(HasFlag(ui.Tree().GetChecked(text).dirty, DirtyFlags::Paint));
}

TEST(RetainedOverlayUiTest, VerticalLayoutComputesChildPositions) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Panel");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    LayoutStyle panel_layout = FixedLayout(0, 0, 200, 200);
    panel_layout.mode = LayoutMode::Vertical;
    panel_layout.padding = {10, 10, 10, 10};
    panel_layout.gap = 5;
    ui.SetLayout(panel, panel_layout);

    NodeId a = ui.CreatePanel("A");
    NodeId b = ui.CreatePanel("B");
    ui.SetLayout(a, FixedLayout(0, 0, 100, 20));
    ui.SetLayout(b, FixedLayout(0, 0, 100, 30));
    ui.Tree().AddChild(panel, a);
    ui.Tree().AddChild(panel, b);
    ui.LayoutIfNeeded();

    ASSERT_NE(ui.GetLayout(a), nullptr);
    ASSERT_NE(ui.GetLayout(b), nullptr);
    EXPECT_FLOAT_EQ(ui.GetLayout(a)->border_box.min.y, 10.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.min.y, 35.0f);
}

TEST(RetainedOverlayUiTest, HorizontalLayoutComputesChildPositions) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Panel");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    LayoutStyle panel_layout = FixedLayout(0, 0, 200, 100);
    panel_layout.mode = LayoutMode::Horizontal;
    panel_layout.padding = {8, 8, 8, 8};
    panel_layout.gap = 4;
    ui.SetLayout(panel, panel_layout);

    NodeId a = ui.CreatePanel("A");
    NodeId b = ui.CreatePanel("B");
    ui.SetLayout(a, FixedLayout(0, 0, 20, 20));
    ui.SetLayout(b, FixedLayout(0, 0, 30, 20));
    ui.Tree().AddChild(panel, a);
    ui.Tree().AddChild(panel, b);
    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetLayout(a)->border_box.min.x, 8.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.min.x, 32.0f);
}

TEST(RetainedOverlayUiTest, FlexLayoutGrowsStretchChildrenByWeight) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Flex");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    LayoutStyle panel_layout = FixedLayout(0, 0, 300, 60);
    panel_layout.mode = LayoutMode::Flex;
    panel_layout.gap = 10;
    panel_layout.align_items = AlignItems::Stretch;
    ui.SetLayout(panel, panel_layout);

    NodeId fixed = ui.CreatePanel("Fixed");
    NodeId grow_one = ui.CreatePanel("GrowOne");
    NodeId grow_two = ui.CreatePanel("GrowTwo");
    ui.SetLayout(fixed, FixedLayout(0, 0, 50, 20));
    LayoutStyle one = FixedLayout(0, 0, 0, 20);
    one.width = UiLength::Stretch(1.0f);
    LayoutStyle two = FixedLayout(0, 0, 0, 20);
    two.width = UiLength::Stretch(2.0f);
    ui.SetLayout(grow_one, one);
    ui.SetLayout(grow_two, two);
    ui.Tree().AddChild(panel, fixed);
    ui.Tree().AddChild(panel, grow_one);
    ui.Tree().AddChild(panel, grow_two);

    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetLayout(fixed)->border_box.min.x, 0.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(fixed)->border_box.max.x, 50.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(grow_one)->border_box.min.x, 60.0f);
    EXPECT_NEAR(
        ui.GetLayout(grow_one)->border_box.max.x,
        60.0f + 230.0f / 3.0f, 0.001f);
    EXPECT_NEAR(
        ui.GetLayout(grow_two)->border_box.min.x,
        60.0f + 230.0f / 3.0f + 10.0f, 0.001f);
    EXPECT_FLOAT_EQ(ui.GetLayout(grow_two)->border_box.max.x, 300.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(grow_one)->border_box.max.y, 60.0f);
}

TEST(RetainedOverlayUiTest, FlexLayoutShrinksBasisWhenContentOverflows) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Flex");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    LayoutStyle panel_layout = FixedLayout(0, 0, 220, 40);
    panel_layout.mode = LayoutMode::Flex;
    panel_layout.gap = 10;
    ui.SetLayout(panel, panel_layout);

    NodeId a = ui.CreatePanel("A");
    NodeId b = ui.CreatePanel("B");
    LayoutStyle item = FixedLayout(0, 0, 150, 20);
    item.flex_basis = UiLength::Px(150.0f);
    ui.SetLayout(a, item);
    ui.SetLayout(b, item);
    ui.Tree().AddChild(panel, a);
    ui.Tree().AddChild(panel, b);

    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetLayout(a)->border_box.min.x, 0.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(a)->border_box.max.x, 105.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.min.x, 115.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.max.x, 220.0f);
}

TEST(RetainedOverlayUiTest, FlexWrapPlacesChildrenOnMultipleRows) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("FlexWrap");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    LayoutStyle panel_layout = FixedLayout(0, 0, 130, 80);
    panel_layout.mode = LayoutMode::Flex;
    panel_layout.flex_wrap = true;
    panel_layout.gap = 10;
    ui.SetLayout(panel, panel_layout);

    NodeId a = ui.CreatePanel("A");
    NodeId b = ui.CreatePanel("B");
    NodeId c = ui.CreatePanel("C");
    ui.SetLayout(a, FixedLayout(0, 0, 60, 20));
    ui.SetLayout(b, FixedLayout(0, 0, 60, 20));
    ui.SetLayout(c, FixedLayout(0, 0, 60, 20));
    ui.Tree().AddChild(panel, a);
    ui.Tree().AddChild(panel, b);
    ui.Tree().AddChild(panel, c);

    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetLayout(a)->border_box.min.x, 0.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(a)->border_box.min.y, 0.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.min.x, 70.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.min.y, 0.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(c)->border_box.min.x, 0.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(c)->border_box.min.y, 30.0f);
}

TEST(RetainedOverlayUiTest, FlexWrapGrowsStretchChildrenPerLine) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("FlexWrap");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    LayoutStyle panel_layout = FixedLayout(0, 0, 160, 80);
    panel_layout.mode = LayoutMode::Flex;
    panel_layout.flex_wrap = true;
    panel_layout.gap = 10;
    ui.SetLayout(panel, panel_layout);

    NodeId fixed = ui.CreatePanel("Fixed");
    NodeId grow = ui.CreatePanel("Grow");
    NodeId next = ui.CreatePanel("Next");
    ui.SetLayout(fixed, FixedLayout(0, 0, 70, 20));
    LayoutStyle grow_layout = FixedLayout(0, 0, 0, 20);
    grow_layout.width = UiLength::Stretch(1.0f);
    grow_layout.flex_basis = UiLength::Px(20.0f);
    ui.SetLayout(grow, grow_layout);
    ui.SetLayout(next, FixedLayout(0, 0, 70, 20));
    ui.Tree().AddChild(panel, fixed);
    ui.Tree().AddChild(panel, grow);
    ui.Tree().AddChild(panel, next);

    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetLayout(fixed)->border_box.max.x, 70.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(grow)->border_box.min.x, 80.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(grow)->border_box.max.x, 160.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(next)->border_box.min.x, 0.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(next)->border_box.min.y, 30.0f);
}

TEST(RetainedOverlayUiTest, JsonLoaderParsesFlexLayoutAndBasis) {
    UiContext ui;
    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "root": {
        "type": "Panel",
        "name": "FlexRoot",
        "layout": {
          "mode": "Flex",
          "width": 260,
          "height": 40,
          "gap": 10,
          "flexWrap": true
        },
        "children": [
          {
            "type": "Panel",
            "name": "Fixed",
            "layout": { "width": 50, "height": 20 }
          },
          {
            "type": "Panel",
            "name": "Grow",
            "layout": {
              "width": "stretch",
              "height": 20,
              "flexBasis": 20
            }
          }
        ]
      }
    })json");

    ASSERT_TRUE(result.ok);
    NodeId fixed = ui.Find("Fixed");
    NodeId grow = ui.Find("Grow");
    ASSERT_TRUE(fixed.IsValid());
    ASSERT_TRUE(grow.IsValid());

    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetLayout(fixed)->border_box.max.x, 50.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(grow)->border_box.min.x, 60.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(grow)->border_box.max.x, 260.0f);
    EXPECT_TRUE(ui.Tree().GetChecked(result.root)
                    .resolved_style.layout.flex_wrap);
}

TEST(RetainedOverlayUiTest, GridLayoutPlacesChildrenByRowsAndColumns) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Grid");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    LayoutStyle panel_layout = FixedLayout(0, 0, 300, 140);
    panel_layout.mode = LayoutMode::Grid;
    panel_layout.grid_columns = {UiLength::Px(100.0f), UiLength::Stretch()};
    panel_layout.grid_rows = {UiLength::Px(40.0f), UiLength::Stretch()};
    panel_layout.gap = 10.0f;
    panel_layout.align_items = AlignItems::Stretch;
    ui.SetLayout(panel, panel_layout);

    NodeId a = ui.CreatePanel("A");
    NodeId b = ui.CreatePanel("B");
    NodeId c = ui.CreatePanel("C");
    NodeId d = ui.CreatePanel("D");
    ui.SetLayout(a, FixedLayout(0, 0, 10, 10));
    ui.SetLayout(b, FixedLayout(0, 0, 10, 10));
    ui.SetLayout(c, FixedLayout(0, 0, 10, 10));
    ui.SetLayout(d, FixedLayout(0, 0, 10, 10));
    ui.Tree().AddChild(panel, a);
    ui.Tree().AddChild(panel, b);
    ui.Tree().AddChild(panel, c);
    ui.Tree().AddChild(panel, d);

    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetLayout(a)->border_box.min.x, 0.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(a)->border_box.max.x, 100.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(a)->border_box.max.y, 40.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.min.x, 110.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.max.x, 300.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(c)->border_box.min.y, 50.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(c)->border_box.max.y, 140.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(d)->border_box.min.x, 110.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(d)->border_box.min.y, 50.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(d)->border_box.max.x, 300.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(d)->border_box.max.y, 140.0f);
}

TEST(RetainedOverlayUiTest, GridLayoutAutoTracksMeasureChildContent) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Grid");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    LayoutStyle panel_layout = FixedLayout(0, 0, 0, 0);
    panel_layout.mode = LayoutMode::Grid;
    panel_layout.width = UiLength::Auto();
    panel_layout.height = UiLength::Auto();
    panel_layout.grid_columns = {UiLength::Auto(), UiLength::Auto()};
    panel_layout.gap = 5.0f;
    ui.SetLayout(panel, panel_layout);

    NodeId a = ui.CreatePanel("A");
    NodeId b = ui.CreatePanel("B");
    NodeId c = ui.CreatePanel("C");
    ui.SetLayout(a, FixedLayout(0, 0, 40, 10));
    ui.SetLayout(b, FixedLayout(0, 0, 60, 20));
    ui.SetLayout(c, FixedLayout(0, 0, 80, 30));
    ui.Tree().AddChild(panel, a);
    ui.Tree().AddChild(panel, b);
    ui.Tree().AddChild(panel, c);

    ui.LayoutIfNeeded();

    ASSERT_NE(ui.GetLayout(panel), nullptr);
    EXPECT_FLOAT_EQ(ui.GetLayout(panel)->measured_size.x, 145.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(panel)->measured_size.y, 55.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.min.x, 85.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(c)->border_box.min.y, 25.0f);
}

TEST(RetainedOverlayUiTest, GridLayoutHonorsExplicitPlacementAndSpan) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Grid");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    LayoutStyle panel_layout = FixedLayout(0, 0, 160, 70);
    panel_layout.mode = LayoutMode::Grid;
    panel_layout.grid_columns = {
        UiLength::Px(50.0f),
        UiLength::Px(50.0f),
        UiLength::Px(50.0f),
    };
    panel_layout.grid_rows = {UiLength::Px(20.0f), UiLength::Px(40.0f)};
    panel_layout.gap = 5.0f;
    panel_layout.align_items = AlignItems::Stretch;
    ui.SetLayout(panel, panel_layout);

    NodeId hero = ui.CreatePanel("Hero");
    LayoutStyle hero_layout = FixedLayout(0, 0, 10, 10);
    hero_layout.grid_column = 1;
    hero_layout.grid_row = 0;
    hero_layout.grid_column_span = 2;
    hero_layout.grid_row_span = 2;
    ui.SetLayout(hero, hero_layout);
    ui.Tree().AddChild(panel, hero);

    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetLayout(hero)->border_box.min.x, 55.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(hero)->border_box.min.y, 0.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(hero)->border_box.max.x, 160.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(hero)->border_box.max.y, 65.0f);
}

TEST(RetainedOverlayUiTest, JsonLoaderParsesGridRowsAndColumns) {
    UiContext ui;
    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "root": {
        "type": "Panel",
        "name": "GridRoot",
        "layout": {
          "mode": "Grid",
          "width": 220,
          "height": 90,
          "gap": 10,
          "alignItems": "Stretch",
          "gridColumns": [80, "stretch"],
          "gridRows": [30, "stretch"]
        },
        "children": [
          { "type": "Panel", "name": "A", "layout": { "width": 10, "height": 10 } },
          {
            "type": "Panel",
            "name": "B",
            "layout": {
              "width": 10,
              "height": 10,
              "gridColumn": 1,
              "gridRow": 0,
              "gridRowSpan": 2
            }
          },
          { "type": "Panel", "name": "C", "layout": { "width": 10, "height": 10 } }
        ]
      }
    })json");

    ASSERT_TRUE(result.ok);
    NodeId b = ui.Find("B");
    NodeId c = ui.Find("C");
    ASSERT_TRUE(b.IsValid());
    ASSERT_TRUE(c.IsValid());

    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.min.x, 90.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.max.x, 220.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.min.y, 0.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(b)->border_box.max.y, 90.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(c)->border_box.min.y, 40.0f);
}

TEST(RetainedOverlayUiTest, AnchorLayoutCanFillParent) {
    UiContext ui;
    ui.SetViewportSize(Vec2(320, 180));
    NodeId panel = ui.CreatePanel("Fill");
    LayoutStyle layout;
    layout.mode = LayoutMode::Anchor;
    layout.anchor.min = Vec2(0.0f);
    layout.anchor.max = Vec2(1.0f);
    ui.SetLayout(panel, layout);
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetLayout(panel)->border_box.max.x, 320.0f);
    EXPECT_FLOAT_EQ(ui.GetLayout(panel)->border_box.max.y, 180.0f);
}

TEST(RetainedOverlayUiTest, PointAnchorHonorsMaximumSize) {
    UiContext ui;
    ui.SetViewportSize(Vec2(1600, 900));
    NodeId panel = ui.CreatePanel("ConstrainedAnchor");
    LayoutStyle layout;
    layout.mode = LayoutMode::Anchor;
    layout.width = UiLength::Percent(0.94f);
    layout.height = UiLength::Percent(0.86f);
    layout.max_width = UiLength::Px(1248.0f);
    layout.max_height = UiLength::Px(560.0f);
    layout.anchor.min = Vec2(0.5f);
    layout.anchor.max = Vec2(0.5f);
    layout.anchor.pivot = Vec2(0.5f);
    ui.SetLayout(panel, layout);
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    ui.LayoutIfNeeded();

    const UIRect box = ui.GetLayout(panel)->border_box;
    EXPECT_FLOAT_EQ(box.min.x, 176.0f);
    EXPECT_FLOAT_EQ(box.max.x, 1424.0f);
    EXPECT_FLOAT_EQ(box.min.y, 170.0f);
    EXPECT_FLOAT_EQ(box.max.y, 730.0f);
}

TEST(RetainedOverlayUiTest, AnchoredParentConstrainsStretchFlexChild) {
    UiContext ui;
    ui.SetViewportSize(Vec2(320, 180));
    NodeId anchor = ui.CreatePanel("Anchor");
    LayoutStyle anchor_layout;
    anchor_layout.mode = LayoutMode::Anchor;
    anchor_layout.width = UiLength::Px(200.0f);
    anchor_layout.height = UiLength::Px(80.0f);
    anchor_layout.anchor.min = Vec2(0.5f);
    anchor_layout.anchor.max = Vec2(0.5f);
    anchor_layout.anchor.pivot = Vec2(0.5f);
    ui.SetLayout(anchor, anchor_layout);
    ui.Tree().AddChild(ui.Tree().GetRoot(), anchor);

    NodeId flex = ui.CreatePanel("Flex");
    LayoutStyle flex_layout;
    flex_layout.mode = LayoutMode::Flex;
    flex_layout.width = UiLength::Stretch();
    flex_layout.height = UiLength::Stretch();
    ui.SetLayout(flex, flex_layout);
    ui.Tree().AddChild(anchor, flex);
    ui.LayoutIfNeeded();

    const UIRect anchor_box = ui.GetLayout(anchor)->border_box;
    const UIRect flex_box = ui.GetLayout(flex)->border_box;
    EXPECT_FLOAT_EQ(anchor_box.min.x, 60.0f);
    EXPECT_FLOAT_EQ(anchor_box.min.y, 50.0f);
    EXPECT_FLOAT_EQ(flex_box.min.x, anchor_box.min.x);
    EXPECT_FLOAT_EQ(flex_box.min.y, anchor_box.min.y);
    EXPECT_FLOAT_EQ(flex_box.max.x, anchor_box.max.x);
    EXPECT_FLOAT_EQ(flex_box.max.y, anchor_box.max.y);
}

TEST(RetainedOverlayUiTest, DrawListContainsPanelAndTextCommands) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Panel");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    UiStyle panel_style;
    panel_style.layout = FixedLayout(0, 0, 200, 80);
    panel_style.background_color = {0.1f, 0.2f, 0.3f, 1.0f};
    ui.SetStyle(panel, panel_style);
    NodeId text = ui.CreateText("Text", "Hello");
    ui.Tree().AddChild(panel, text);

    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);

    bool saw_rect = false;
    bool saw_text = false;
    for (const UiDrawCommand& command : draw_list.Commands()) {
        saw_rect |= command.type == UiDrawCommandType::Rect;
        saw_text |= command.type == UiDrawCommandType::Text;
    }
    EXPECT_TRUE(saw_rect);
    EXPECT_TRUE(saw_text);
}

TEST(RetainedOverlayUiTest, TextAlignUsesVerticallyCenteredAnchors) {
    UiContext ui;

    auto add_text = [&](std::string name, TextAlign align, float y) {
        NodeId text = ui.CreateText(std::move(name), "Aligned");
        UiStyle style;
        style.layout = FixedLayout(0, y, 160, 32);
        style.font_size = 16.0f;
        style.text_align = align;
        ui.SetStyle(text, style);
        ui.Tree().AddChild(ui.Tree().GetRoot(), text);
        return text;
    };

    const NodeId left = add_text("Left", TextAlign::Left, 0.0f);
    const NodeId center = add_text("Center", TextAlign::Center, 40.0f);
    const NodeId right = add_text("Right", TextAlign::Right, 80.0f);

    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);

    std::unordered_map<uint32_t, UIAnchor> anchors;
    for (const UiDrawCommand& command : draw_list.Commands()) {
        if (command.type == UiDrawCommandType::Text) {
            anchors[command.source.index] = command.text_anchor;
        }
    }

    EXPECT_EQ(anchors[left.index], UIAnchor::CenterLeft);
    EXPECT_EQ(anchors[center.index], UIAnchor::Center);
    EXPECT_EQ(anchors[right.index], UIAnchor::CenterRight);
}

TEST(RetainedOverlayUiTest, CleanFrameReusesCachedLayoutAndTextMeasure) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Panel");
    LayoutStyle panel_layout = FixedLayout(0, 0, 200, 80);
    panel_layout.mode = LayoutMode::Vertical;
    ui.SetLayout(panel, panel_layout);
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    NodeId text = ui.CreateText("Text", "Cached");
    ui.Tree().AddChild(panel, text);

    UiDrawList draw_list;
    ui.BeginFrame(0.0f);
    ui.BuildDrawList(draw_list);
    EXPECT_GT(ui.GetStats().layout_measured_count, 0u);
    EXPECT_GT(ui.GetStats().text_layout_count, 0u);
    EXPECT_GT(ui.GetStats().node_count, 0u);
    EXPECT_GT(ui.GetStats().visible_node_count, 0u);
    EXPECT_GT(ui.GetStats().draw_command_count, 0u);
    EXPECT_GT(ui.GetStats().draw_batch_count, 0u);
    const uint32_t cached_draw_commands = ui.GetStats().draw_command_count;
    const uint32_t cached_draw_batches = ui.GetStats().draw_batch_count;
    ui.EndFrame();
    EXPECT_GE(ui.GetStats().style_ms, 0.0f);
    EXPECT_GE(ui.GetStats().layout_ms, 0.0f);
    EXPECT_GE(ui.GetStats().paint_ms, 0.0f);
    EXPECT_GE(ui.GetStats().total_ms, 0.0f);

    ui.BeginFrame(0.0f);
    ui.BuildDrawList(draw_list);
    EXPECT_EQ(ui.GetStats().layout_measured_count, 0u);
    EXPECT_EQ(ui.GetStats().text_layout_count, 0u);
    EXPECT_EQ(ui.GetStats().painted_node_count, 0u);
    EXPECT_EQ(ui.GetStats().draw_command_count, cached_draw_commands);
    EXPECT_EQ(ui.GetStats().draw_batch_count, cached_draw_batches);
    EXPECT_FALSE(draw_list.Empty());
    ui.EndFrame();
}

TEST(RetainedOverlayUiTest, LayoutSizeIsClampedByLimits) {
    UiContext ui;
    UiLimits limits = ui.GetLimits();
    limits.max_layout_size = 32.0f;
    ui.SetLimits(limits);

    NodeId panel = ui.CreatePanel("HugePanel");
    ui.SetLayout(panel, FixedLayout(0, 0, 100000.0f, 50000.0f));
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);

    ui.LayoutIfNeeded();
    const LayoutBox* layout = ui.GetLayout(panel);
    ASSERT_NE(layout, nullptr);
    EXPECT_LE(layout->measured_size.x, 32.0f);
    EXPECT_LE(layout->measured_size.y, 32.0f);
    EXPECT_LE(layout->border_box.max.x - layout->border_box.min.x, 32.0f);
    EXPECT_LE(layout->border_box.max.y - layout->border_box.min.y, 32.0f);
}

TEST(RetainedOverlayUiTest, DrawCommandLimitClampsDrawableCommands) {
    UiContext ui;
    UiLimits limits = ui.GetLimits();
    limits.max_draw_commands = 2;
    ui.SetLimits(limits);

    NodeId panel = ui.CreatePanel("Panel");
    LayoutStyle panel_layout = FixedLayout(0, 0, 200, 120);
    panel_layout.mode = LayoutMode::Vertical;
    ui.SetLayout(panel, panel_layout);
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    for (int i = 0; i < 5; ++i) {
        NodeId text = ui.CreateText("Text" + std::to_string(i), "Limited");
        ui.Tree().AddChild(panel, text);
    }

    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);
    uint32_t drawable_count = 0;
    for (const UiDrawCommand& command : draw_list.Commands()) {
        if (command.type == UiDrawCommandType::Rect ||
            command.type == UiDrawCommandType::Image ||
            command.type == UiDrawCommandType::Text ||
            command.type == UiDrawCommandType::Line) {
            ++drawable_count;
        }
    }
    EXPECT_EQ(drawable_count, 2u);
    EXPECT_EQ(ui.GetStats().draw_command_count, 2u);
}

TEST(RetainedOverlayUiTest, ProgressBarValueCreatesFillDrawCommand) {
    UiContext ui;
    NodeId progress = ui.CreateProgressBar("Health", 25.0f, 0.0f, 100.0f);
    UiStyle style;
    style.layout = FixedLayout(0, 0, 200, 20);
    style.background_color = {0.05f, 0.06f, 0.07f, 1.0f};
    style.tint_color = {0.2f, 0.7f, 0.4f, 1.0f};
    ui.SetStyle(progress, style);
    ui.Tree().AddChild(ui.Tree().GetRoot(), progress);

    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);

    bool saw_fill = false;
    for (const UiDrawCommand& command : draw_list.Commands()) {
        if (command.type != UiDrawCommandType::Rect ||
            command.source != progress ||
            command.color.r != style.tint_color.r) {
            continue;
        }
        saw_fill = true;
        EXPECT_NEAR(command.rect.max.x - command.rect.min.x, 50.0f, 0.001f);
        EXPECT_NEAR(command.rect.max.y - command.rect.min.y, 20.0f, 0.001f);
    }
    EXPECT_TRUE(saw_fill);
}

TEST(RetainedOverlayUiTest, ImageContainCentersWithinContentBox) {
    UiContext ui;
    NodeId image =
        ui.CreateImage("Preview", TextureHandle::FromParts(42, 1));
    ui.SetLayout(image, FixedLayout(0, 0, 100, 100));
    ui.SetImageSourceSize(image, Vec2(100.0f, 50.0f));
    ui.SetImageScaleMode(image, ImageScaleMode::Contain);
    ui.Tree().AddChild(ui.Tree().GetRoot(), image);

    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);

    const auto command = std::find_if(
        draw_list.Commands().begin(), draw_list.Commands().end(),
        [image](const UiDrawCommand& candidate) {
            return candidate.type == UiDrawCommandType::Image &&
                candidate.source == image;
        });
    ASSERT_NE(command, draw_list.Commands().end());
    EXPECT_FLOAT_EQ(command->rect.min.x, 0.0f);
    EXPECT_FLOAT_EQ(command->rect.max.x, 100.0f);
    EXPECT_FLOAT_EQ(command->rect.min.y, 25.0f);
    EXPECT_FLOAT_EQ(command->rect.max.y, 75.0f);
    EXPECT_FLOAT_EQ(command->uv.min.x, 0.0f);
    EXPECT_FLOAT_EQ(command->uv.max.x, 1.0f);
}

TEST(RetainedOverlayUiTest, ImageCoverCropsUvToFillContentBox) {
    UiContext ui;
    NodeId image =
        ui.CreateImage("Preview", TextureHandle::FromParts(42, 1));
    ui.SetLayout(image, FixedLayout(0, 0, 100, 100));
    ui.SetImageSourceSize(image, Vec2(100.0f, 50.0f));
    ui.SetImageScaleMode(image, ImageScaleMode::Cover);
    ui.Tree().AddChild(ui.Tree().GetRoot(), image);

    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);

    const auto command = std::find_if(
        draw_list.Commands().begin(), draw_list.Commands().end(),
        [image](const UiDrawCommand& candidate) {
            return candidate.type == UiDrawCommandType::Image &&
                candidate.source == image;
        });
    ASSERT_NE(command, draw_list.Commands().end());
    EXPECT_FLOAT_EQ(command->rect.min.x, 0.0f);
    EXPECT_FLOAT_EQ(command->rect.max.x, 100.0f);
    EXPECT_FLOAT_EQ(command->rect.min.y, 0.0f);
    EXPECT_FLOAT_EQ(command->rect.max.y, 100.0f);
    EXPECT_FLOAT_EQ(command->uv.min.x, 0.25f);
    EXPECT_FLOAT_EQ(command->uv.max.x, 0.75f);
    EXPECT_FLOAT_EQ(command->uv.min.y, 0.0f);
    EXPECT_FLOAT_EQ(command->uv.max.y, 1.0f);
}

TEST(RetainedOverlayUiTest, ButtonClickExecutesCommandOnce) {
    UiContext ui;
    NodeId button = ui.CreateButton("Start");
    ui.SetLayout(button, FixedLayout(0, 0, 120, 40));
    ui.Tree().AddChild(ui.Tree().GetRoot(), button);
    int calls = 0;
    ui.SetCommand(button, "start");
    ui.Commands().Register("start", [&](const CommandContext&) {
        ++calls;
    });

    ui.ProcessInput(ClickFrame(Vec2(10, 10), UiPointerEventType::Down));
    ui.ProcessInput(ClickFrame(Vec2(10, 10), UiPointerEventType::Up));
    EXPECT_EQ(calls, 1);
}

TEST(RetainedOverlayUiTest, DpiScaleUsesLogicalLayoutAndPhysicalInput) {
    UiContext ui;
    ui.SetViewportSize(Vec2(400.0f, 200.0f));
    ui.SetDpiScale(2.0f);
    NodeId button = ui.CreateButton("ScaledButton");
    ui.SetLayout(button, FixedLayout(100.0f, 10.0f, 40.0f, 30.0f));
    ui.Tree().AddChild(ui.Tree().GetRoot(), button);
    ui.SetCommand(button, "scaled-click");
    int calls = 0;
    ui.Commands().Register(
        "scaled-click", [&](const CommandContext&) { ++calls; });

    ui.LayoutIfNeeded();
    const LayoutBox* root_layout = ui.GetLayout(ui.Tree().GetRoot());
    ASSERT_NE(root_layout, nullptr);
    EXPECT_FLOAT_EQ(root_layout->border_box.max.x, 200.0f);
    EXPECT_FLOAT_EQ(root_layout->border_box.max.y, 100.0f);

    ui.ProcessInput(ClickFrame(Vec2(220.0f, 40.0f),
                               UiPointerEventType::Down));
    ui.ProcessInput(ClickFrame(Vec2(220.0f, 40.0f),
                               UiPointerEventType::Up));
    EXPECT_EQ(calls, 1);
}

TEST(RetainedOverlayUiTest, PointerCaptureIsTrackedPerPointerId) {
    UiContext ui;
    NodeId left = ui.CreateButton("Left");
    NodeId right = ui.CreateButton("Right");
    ui.SetLayout(left, FixedLayout(0, 0, 80, 40));
    ui.SetLayout(right, FixedLayout(100, 0, 80, 40));
    ui.Tree().AddChild(ui.Tree().GetRoot(), left);
    ui.Tree().AddChild(ui.Tree().GetRoot(), right);
    ui.SetCommand(left, "left");
    ui.SetCommand(right, "right");
    int left_calls = 0;
    int right_calls = 0;
    ui.Commands().Register("left", [&](const CommandContext&) {
        ++left_calls;
    });
    ui.Commands().Register("right", [&](const CommandContext&) {
        ++right_calls;
    });

    ui.ProcessInput(
        PointerFrame(Vec2(10, 10), UiPointerEventType::Down, 1));
    ui.ProcessInput(
        PointerFrame(Vec2(110, 10), UiPointerEventType::Down, 2));
    EXPECT_TRUE(ui.WantsPointerCapture());

    ui.ProcessInput(
        PointerFrame(Vec2(10, 10), UiPointerEventType::Up, 1));

    EXPECT_EQ(left_calls, 1);
    EXPECT_EQ(right_calls, 0);
    EXPECT_TRUE(ui.WantsPointerCapture());

    ui.ProcessInput(
        PointerFrame(Vec2(110, 10), UiPointerEventType::Up, 2));

    EXPECT_EQ(left_calls, 1);
    EXPECT_EQ(right_calls, 1);
}

TEST(RetainedOverlayUiTest, ClickHandlerCanDestroyButtonAfterCommandRuns) {
    UiContext ui;
    NodeId button = ui.CreateButton("SelfDestruct");
    ui.SetLayout(button, FixedLayout(0, 0, 120, 40));
    ui.Tree().AddChild(ui.Tree().GetRoot(), button);
    int commands = 0;
    int click_handlers = 0;
    ui.SetCommand(button, "destroy.command");
    ui.Commands().Register(
        "destroy.command",
        [&](const CommandContext&) { ++commands; });
    ui.AddEventHandler(
        button, UiEventType::Click, UiEventPhase::Target,
        [&](UiEvent&) {
            ++click_handlers;
            ui.Destroy(button);
            EXPECT_TRUE(ui.Tree().IsAlive(button));
        });

    ui.ProcessInput(ClickFrame(Vec2(10, 10), UiPointerEventType::Down));
    EXPECT_EQ(ui.GetFocused(), button);
    ui.ProcessInput(ClickFrame(Vec2(10, 10), UiPointerEventType::Up));

    EXPECT_EQ(click_handlers, 1);
    EXPECT_EQ(commands, 1);
    EXPECT_FALSE(ui.Tree().IsAlive(button));
    EXPECT_FALSE(ui.GetFocused().IsValid());
    ui.ProcessInput(UiInputFrame{});
    EXPECT_FALSE(ui.WantsPointerCapture());
}

TEST(RetainedOverlayUiTest, ButtonUpOutsideDoesNotExecuteCommand) {
    UiContext ui;
    NodeId button = ui.CreateButton("Start");
    ui.SetLayout(button, FixedLayout(0, 0, 120, 40));
    ui.Tree().AddChild(ui.Tree().GetRoot(), button);
    int calls = 0;
    ui.SetCommand(button, "start");
    ui.Commands().Register("start", [&](const CommandContext&) {
        ++calls;
    });

    ui.ProcessInput(ClickFrame(Vec2(10, 10), UiPointerEventType::Down));
    ui.ProcessInput(ClickFrame(Vec2(180, 80), UiPointerEventType::Up));
    EXPECT_EQ(calls, 0);
}

TEST(RetainedOverlayUiTest, DisabledButtonDoesNotExecuteCommand) {
    UiContext ui;
    NodeId button = ui.CreateButton("Start");
    ui.SetLayout(button, FixedLayout(0, 0, 120, 40));
    ui.Tree().AddChild(ui.Tree().GetRoot(), button);
    int calls = 0;
    ui.SetCommand(button, "start");
    ui.SetEnabled(button, false);
    ui.Commands().Register("start", [&](const CommandContext&) {
        ++calls;
    });

    ui.ProcessInput(ClickFrame(Vec2(10, 10), UiPointerEventType::Down));
    ui.ProcessInput(ClickFrame(Vec2(10, 10), UiPointerEventType::Up));
    EXPECT_EQ(calls, 0);
}

TEST(RetainedOverlayUiTest,
     KeyboardSubmitRejectsFocusedButtonUnderHiddenOrDisabledAncestor) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Panel");
    NodeId button = ui.CreateButton("Start");
    ui.SetLayout(panel, FixedLayout(0, 0, 160, 80));
    ui.SetLayout(button, FixedLayout(0, 0, 120, 40));
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    ui.Tree().AddChild(panel, button);
    ui.SetCommand(button, "start");
    int calls = 0;
    ui.Commands().Register(
        "start", [&](const CommandContext&) { ++calls; });
    ui.SetFocused(button);

    ui.SetVisible(panel, false);
    UiInputResult result = ui.ProcessInput(KeyFrame(KeyCode::Enter));
    EXPECT_FALSE(result.keyboard_consumed);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(ui.GetFocused(), button);

    result = ui.ProcessInput(
        NavigationFrame(NavigationDirection::Submit));
    EXPECT_FALSE(result.navigation_consumed);
    EXPECT_FALSE(result.keyboard_consumed);
    EXPECT_EQ(calls, 0);

    ui.SetVisible(panel, true);
    ui.SetEnabled(panel, false);
    result = ui.ProcessInput(KeyFrame(KeyCode::Space));
    EXPECT_FALSE(result.keyboard_consumed);
    EXPECT_EQ(calls, 0);

    ui.SetEnabled(panel, true);
    result = ui.ProcessInput(KeyFrame(KeyCode::Enter));
    EXPECT_TRUE(result.keyboard_consumed);
    EXPECT_EQ(calls, 1);
}

TEST(RetainedOverlayUiTest,
     KeyboardAndNavigationSubmitDoNotRetargetAfterFocusChanges) {
    UiContext ui;
    NodeId first = ui.CreateButton("First");
    NodeId second = ui.CreateButton("Second");
    ui.SetLayout(first, FixedLayout(0, 0, 120, 40));
    ui.SetLayout(second, FixedLayout(0, 50, 120, 40));
    ui.Tree().AddChild(ui.Tree().GetRoot(), first);
    ui.Tree().AddChild(ui.Tree().GetRoot(), second);
    ui.SetCommand(first, "first");
    ui.SetCommand(second, "second");
    int first_calls = 0;
    int second_calls = 0;
    ui.Commands().Register(
        "first", [&](const CommandContext&) { ++first_calls; });
    ui.Commands().Register(
        "second", [&](const CommandContext&) { ++second_calls; });
    ui.AddEventHandler(
        first, UiEventType::KeyDown, UiEventPhase::Target,
        [&](UiEvent& event) {
            EXPECT_EQ(event.target, first);
            ui.SetFocused(second);
        });
    ui.AddEventHandler(
        first, UiEventType::NavigationSubmit, UiEventPhase::Target,
        [&](UiEvent& event) {
            EXPECT_EQ(event.target, first);
            ui.SetFocused(second);
        });

    ui.SetFocused(first);
    UiInputResult result = ui.ProcessInput(KeyFrame(KeyCode::Enter));
    EXPECT_TRUE(result.keyboard_consumed);
    EXPECT_EQ(ui.GetFocused(), second);
    EXPECT_EQ(first_calls, 0);
    EXPECT_EQ(second_calls, 0);

    ui.SetFocused(first);
    result = ui.ProcessInput(
        NavigationFrame(NavigationDirection::Submit));
    EXPECT_TRUE(result.navigation_consumed);
    EXPECT_TRUE(result.keyboard_consumed);
    EXPECT_EQ(ui.GetFocused(), second);
    EXPECT_EQ(first_calls, 0);
    EXPECT_EQ(second_calls, 0);
}

TEST(RetainedOverlayUiTest, EventDispatchUsesCaptureTargetBubbleOrder) {
    UiContext ui;
    NodeId parent = ui.CreatePanel("Parent");
    NodeId child = ui.CreateButton("Child");
    ui.SetLayout(parent, FixedLayout(0, 0, 200, 200));
    ui.SetLayout(child, FixedLayout(0, 0, 100, 40));
    ui.Tree().AddChild(ui.Tree().GetRoot(), parent);
    ui.Tree().AddChild(parent, child);
    std::vector<std::string> order;
    ui.AddEventHandler(
        parent, UiEventType::PointerDown, UiEventPhase::Capture,
        [&](UiEvent&) { order.push_back("parent-capture"); });
    ui.AddEventHandler(
        child, UiEventType::PointerDown, UiEventPhase::Target,
        [&](UiEvent&) { order.push_back("child-target"); });
    ui.AddEventHandler(
        parent, UiEventType::PointerDown, UiEventPhase::Bubble,
        [&](UiEvent&) { order.push_back("parent-bubble"); });

    ui.ProcessInput(ClickFrame(Vec2(10, 10), UiPointerEventType::Down));
    EXPECT_EQ(
        order,
        (std::vector<std::string>{
            "parent-capture", "child-target", "parent-bubble"}));
}

TEST(RetainedOverlayUiTest, HitTestUsesZIndexThenReverseSiblingOrder) {
    UiContext ui;
    NodeId back = ui.CreatePanel("Back");
    NodeId front = ui.CreatePanel("Front");
    ui.SetLayout(back, FixedLayout(0, 0, 100, 100));
    ui.SetLayout(front, FixedLayout(0, 0, 100, 100));
    ui.Tree().AddChild(ui.Tree().GetRoot(), back);
    ui.Tree().AddChild(ui.Tree().GetRoot(), front);

    ui.LayoutIfNeeded();
    EXPECT_EQ(ui.HitTest(Vec2(10, 10)), front);

    ui.SetZIndex(back, 2);
    ui.LayoutIfNeeded();
    EXPECT_EQ(ui.HitTest(Vec2(10, 10)), back);
}

TEST(RetainedOverlayUiTest, PointerEventsNonePassesThroughSelfButKeepsChildren) {
    UiContext ui;
    NodeId back = ui.CreateButton("Back");
    NodeId overlay = ui.CreatePanel("Overlay");
    NodeId child = ui.CreateButton("OverlayChild");
    ui.SetLayout(back, FixedLayout(0, 0, 120, 120));
    ui.SetLayout(overlay, FixedLayout(0, 0, 120, 120));
    ui.SetLayout(child, FixedLayout(20, 20, 40, 40));
    UiStyle overlay_style;
    overlay_style.pointer_events = UiPointerEvents::None;
    ui.SetStyle(overlay, overlay_style);
    ui.Tree().AddChild(ui.Tree().GetRoot(), back);
    ui.Tree().AddChild(ui.Tree().GetRoot(), overlay);
    ui.Tree().AddChild(overlay, child);

    ui.LayoutIfNeeded();

    EXPECT_EQ(ui.HitTest(Vec2(8, 8)), back);
    EXPECT_EQ(ui.HitTest(Vec2(30, 30)), child);
}

TEST(RetainedOverlayUiTest, StyleRulePointerEventsNoneCanExposeLowerSibling) {
    UiContext ui;
    NodeId back = ui.CreateButton("Back");
    NodeId front = ui.CreatePanel("Front");
    ui.SetLayout(back, FixedLayout(0, 0, 120, 120));
    ui.SetLayout(front, FixedLayout(0, 0, 120, 120));
    ui.AddClass(front, "passthrough");
    ui.Tree().AddChild(ui.Tree().GetRoot(), back);
    ui.Tree().AddChild(ui.Tree().GetRoot(), front);
    ui.AddStyleRule(UiStyleRule{
        .selector = UiStyleSelector{
            .class_name = std::string("passthrough"),
        },
        .patch = UiStylePatch{
            .pointer_events = UiPointerEvents::None,
        },
    });

    ui.LayoutIfNeeded();

    EXPECT_EQ(ui.HitTest(Vec2(10, 10)), back);
}

TEST(RetainedOverlayUiTest, KeyboardTabMovesFocusThroughFocusableNodes) {
    UiContext ui;
    NodeId first = ui.CreateButton("First");
    NodeId second = ui.CreateButton("Second");
    ui.SetLayout(first, FixedLayout(0, 0, 80, 28));
    ui.SetLayout(second, FixedLayout(0, 40, 80, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), first);
    ui.Tree().AddChild(ui.Tree().GetRoot(), second);

    UiInputResult result = ui.ProcessInput(KeyFrame(KeyCode::Tab));
    EXPECT_TRUE(result.navigation_consumed);
    EXPECT_EQ(ui.GetFocused(), first);

    result = ui.ProcessInput(KeyFrame(KeyCode::Tab));
    EXPECT_TRUE(result.navigation_consumed);
    EXPECT_EQ(ui.GetFocused(), second);

    result = ui.ProcessInput(
        KeyFrame(KeyCode::Tab, UiKeyEventType::Down,
                 ToMask(InputModifier::Shift)));
    EXPECT_TRUE(result.navigation_consumed);
    EXPECT_EQ(ui.GetFocused(), first);
}

TEST(RetainedOverlayUiTest, ArrowNavigationUsesNodeGeometry) {
    UiContext ui;
    NodeId left = ui.CreateButton("Left");
    NodeId right = ui.CreateButton("Right");
    NodeId down = ui.CreateButton("Down");
    ui.SetLayout(left, FixedLayout(0, 0, 60, 30));
    ui.SetLayout(right, FixedLayout(100, 0, 60, 30));
    ui.SetLayout(down, FixedLayout(0, 80, 60, 30));
    ui.Tree().AddChild(ui.Tree().GetRoot(), left);
    ui.Tree().AddChild(ui.Tree().GetRoot(), right);
    ui.Tree().AddChild(ui.Tree().GetRoot(), down);
    ui.LayoutIfNeeded();

    ui.SetFocused(left);
    EXPECT_TRUE(ui.MoveFocus(NavigationDirection::Right));
    EXPECT_EQ(ui.GetFocused(), right);
    EXPECT_TRUE(ui.MoveFocus(NavigationDirection::Down));
    EXPECT_EQ(ui.GetFocused(), down);
}

TEST(RetainedOverlayUiTest, NavigationEventsMoveFocusAndSubmitButton) {
    UiContext ui;
    NodeId first = ui.CreateButton("First");
    NodeId second = ui.CreateButton("Second");
    ui.SetLayout(first, FixedLayout(0, 0, 80, 28));
    ui.SetLayout(second, FixedLayout(0, 40, 80, 28));
    ui.SetCommand(second, "menu.accept");
    ui.Tree().AddChild(ui.Tree().GetRoot(), first);
    ui.Tree().AddChild(ui.Tree().GetRoot(), second);
    int navigation_submits = 0;
    int clicks = 0;
    int commands = 0;
    ui.AddEventHandler(
        second, UiEventType::NavigationSubmit, UiEventPhase::Target,
        [&](UiEvent& event) {
            EXPECT_EQ(event.navigation.direction, NavigationDirection::Submit);
            ++navigation_submits;
        });
    ui.AddEventHandler(
        second, UiEventType::Click, UiEventPhase::Target,
        [&](UiEvent&) { ++clicks; });
    ui.Commands().Register(
        "menu.accept", [&](const CommandContext&) { ++commands; });

    UiInputResult result = ui.ProcessInput(NavigationFrame(
        NavigationDirection::Next));
    EXPECT_TRUE(result.navigation_consumed);
    EXPECT_TRUE(result.keyboard_consumed);
    EXPECT_EQ(ui.GetFocused(), first);

    result = ui.ProcessInput(NavigationFrame(NavigationDirection::Next));
    EXPECT_TRUE(result.navigation_consumed);
    EXPECT_EQ(ui.GetFocused(), second);

    result = ui.ProcessInput(NavigationFrame(NavigationDirection::Submit));
    EXPECT_TRUE(result.navigation_consumed);
    EXPECT_EQ(ui.GetFocused(), second);
    EXPECT_EQ(navigation_submits, 1);
    EXPECT_EQ(clicks, 1);
    EXPECT_EQ(commands, 1);
}

TEST(RetainedOverlayUiTest, NavigationSubmitTogglesToggleAndUpdatesBinding) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("settings.enabled", false);
    ui.SetViewModel(&view_model);

    NodeId toggle = ui.CreateToggle("Enabled", false);
    ui.SetLayout(toggle, FixedLayout(0, 0, 32, 32));
    ui.Tree().AddChild(ui.Tree().GetRoot(), toggle);
    ui.AddBinding(BindingDesc{
        .node = toggle,
        .property = UiProperty::Checked,
        .path = "settings.enabled",
        .mode = BindingMode::TwoWay,
    });
    ui.Update(0.0f);
    ui.SetFocused(toggle);

    UiInputResult result =
        ui.ProcessInput(NavigationFrame(NavigationDirection::Submit));

    EXPECT_TRUE(result.navigation_consumed);
    EXPECT_TRUE(ui.GetToggleChecked(toggle));
    VariantValue value;
    ASSERT_TRUE(view_model.GetValue("settings.enabled", value));
    ASSERT_TRUE(std::holds_alternative<bool>(value));
    EXPECT_TRUE(std::get<bool>(value));
}

TEST(RetainedOverlayUiTest, ExplicitNavigationOverridesAutomaticChoice) {
    UiContext ui;
    NodeId current = ui.CreateButton("Current");
    NodeId automatic = ui.CreateButton("Automatic");
    NodeId explicit_target = ui.CreateButton("Explicit");
    ui.SetLayout(current, FixedLayout(0, 0, 60, 30));
    ui.SetLayout(automatic, FixedLayout(100, 0, 60, 30));
    ui.SetLayout(explicit_target, FixedLayout(0, 100, 60, 30));
    ui.Tree().AddChild(ui.Tree().GetRoot(), current);
    ui.Tree().AddChild(ui.Tree().GetRoot(), automatic);
    ui.Tree().AddChild(ui.Tree().GetRoot(), explicit_target);
    NavigationConfig navigation;
    navigation.mode = NavigationMode::Explicit;
    navigation.right = explicit_target;
    ui.SetNavigation(current, navigation);
    ui.LayoutIfNeeded();

    ui.SetFocused(current);
    EXPECT_TRUE(ui.MoveFocus(NavigationDirection::Right));
    EXPECT_EQ(ui.GetFocused(), explicit_target);
}

TEST(RetainedOverlayUiTest, InspectorSnapshotIncludesTreeAndState) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Panel");
    ui.SetLayout(panel, FixedLayout(10, 20, 160, 90));
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    NodeId button = ui.CreateButton("Start", "Start");
    ui.SetLayout(button, FixedLayout(4, 6, 80, 24));
    ui.Tree().AddChild(panel, button);
    ui.LayoutIfNeeded();
    ui.SetFocused(button);
    EXPECT_EQ(ui.HitTest(Vec2(20, 32)), button);

    UiInspectorSnapshot snapshot = ui.BuildInspectorSnapshot();
    EXPECT_EQ(snapshot.focused, button);
    EXPECT_EQ(snapshot.last_hit_test, button);
    ASSERT_GE(snapshot.nodes.size(), 3u);
    const auto it = std::find_if(
        snapshot.nodes.begin(), snapshot.nodes.end(),
        [button](const UiInspectorNode& node) { return node.id == button; });
    ASSERT_NE(it, snapshot.nodes.end());
    EXPECT_EQ(it->parent, panel);
    EXPECT_EQ(it->type, WidgetType::Button);
    EXPECT_TRUE(it->focusable);
    EXPECT_TRUE(HasFlag(it->state, UiStateFlags::Focused));
    EXPECT_FLOAT_EQ(it->border_box.min.x, 14.0f);
}

TEST(RetainedOverlayUiTest, InspectorDrawOverlayAddsPanelAndSelectedRect) {
    UiContext ui;
    NodeId button = ui.CreateButton("Start", "Start");
    ui.SetLayout(button, FixedLayout(20, 30, 80, 24));
    ui.Tree().AddChild(ui.Tree().GetRoot(), button);

    UiInspector inspector;
    inspector.Select(button);
    UiDrawList draw_list;
    inspector.DrawOverlay(ui, draw_list);

    bool saw_selected_rect = false;
    bool saw_text = false;
    bool saw_stats = false;
    bool saw_timing = false;
    for (const UiDrawCommand& command : draw_list.Commands()) {
        saw_selected_rect |= command.type == UiDrawCommandType::Rect &&
            command.source == button && command.thickness > 0.0f;
        saw_text |= command.type == UiDrawCommandType::Text &&
            command.text.find("Runtime UI Inspector") != std::string::npos;
        saw_stats |= command.type == UiDrawCommandType::Text &&
            command.text.find("Batches:") != std::string::npos;
        saw_timing |= command.type == UiDrawCommandType::Text &&
            command.text.find("ms E/S/L/P/T:") != std::string::npos;
    }
    EXPECT_TRUE(saw_selected_rect);
    EXPECT_TRUE(saw_text);
    EXPECT_TRUE(saw_stats);
    EXPECT_TRUE(saw_timing);
}

TEST(RetainedOverlayUiTest, InspectorSnapshotIncludesNavigationLinks) {
    UiContext ui;
    NodeId current = ui.CreateButton("Current");
    NodeId automatic = ui.CreateButton("Automatic");
    NodeId explicit_target = ui.CreateButton("Explicit");
    ui.SetLayout(current, FixedLayout(0, 0, 60, 30));
    ui.SetLayout(automatic, FixedLayout(100, 0, 60, 30));
    ui.SetLayout(explicit_target, FixedLayout(0, 100, 60, 30));
    ui.Tree().AddChild(ui.Tree().GetRoot(), current);
    ui.Tree().AddChild(ui.Tree().GetRoot(), automatic);
    ui.Tree().AddChild(ui.Tree().GetRoot(), explicit_target);
    NavigationConfig navigation;
    navigation.mode = NavigationMode::Explicit;
    navigation.right = explicit_target;
    ui.SetNavigation(current, navigation);
    ui.LayoutIfNeeded();

    UiInspectorSnapshot snapshot = ui.BuildInspectorSnapshot();
    const auto it = std::find_if(
        snapshot.nodes.begin(), snapshot.nodes.end(),
        [current](const UiInspectorNode& node) { return node.id == current; });
    ASSERT_NE(it, snapshot.nodes.end());
    const auto link = std::find_if(
        it->navigation_links.begin(), it->navigation_links.end(),
        [explicit_target](const UiInspectorNavigationLink& candidate) {
            return candidate.direction == NavigationDirection::Right &&
                candidate.target == explicit_target &&
                candidate.explicit_link;
        });
    EXPECT_NE(link, it->navigation_links.end());
}

TEST(RetainedOverlayUiTest, InspectorDrawOverlayShowsNavigationLinks) {
    UiContext ui;
    NodeId current = ui.CreateButton("Current");
    NodeId explicit_target = ui.CreateButton("Explicit");
    ui.SetLayout(current, FixedLayout(0, 0, 60, 30));
    ui.SetLayout(explicit_target, FixedLayout(0, 100, 60, 30));
    ui.Tree().AddChild(ui.Tree().GetRoot(), current);
    ui.Tree().AddChild(ui.Tree().GetRoot(), explicit_target);
    NavigationConfig navigation;
    navigation.mode = NavigationMode::Explicit;
    navigation.down = explicit_target;
    ui.SetNavigation(current, navigation);
    ui.LayoutIfNeeded();

    UiInspector inspector;
    inspector.Select(current);
    UiDrawList draw_list;
    inspector.DrawOverlay(ui, draw_list);

    bool saw_link_line = false;
    bool saw_direction_label = false;
    bool saw_target_rect = false;
    for (const UiDrawCommand& command : draw_list.Commands()) {
        saw_link_line |= command.type == UiDrawCommandType::Line &&
            command.source == current;
        saw_direction_label |= command.type == UiDrawCommandType::Text &&
            command.source == current && command.text == "Down";
        saw_target_rect |= command.type == UiDrawCommandType::Rect &&
            command.source == explicit_target && command.thickness > 0.0f;
    }
    EXPECT_TRUE(saw_link_line);
    EXPECT_TRUE(saw_direction_label);
    EXPECT_TRUE(saw_target_rect);
}

TEST(RetainedOverlayUiTest, InspectorSnapshotIncludesListViewVirtualization) {
    UiContext ui;
    NodeId scroll = ui.CreateScrollView("Scroll");
    ui.SetLayout(scroll, FixedLayout(0, 0, 120, 55));
    ui.Tree().AddChild(ui.Tree().GetRoot(), scroll);
    NodeId list = ui.CreateListView("Rows", 6, 20.0f);
    ui.SetListViewItemHeights(list, {10.0f, 20.0f, 30.0f, 40.0f, 50.0f, 60.0f});
    ui.Tree().AddChild(scroll, list);
    ui.LayoutIfNeeded();

    ui.SetScrollOffset(scroll, Vec2(0, 35));
    ui.LayoutIfNeeded();

    UiInspectorSnapshot snapshot = ui.BuildInspectorSnapshot();
    const auto it = std::find_if(
        snapshot.nodes.begin(), snapshot.nodes.end(),
        [list](const UiInspectorNode& node) { return node.id == list; });
    ASSERT_NE(it, snapshot.nodes.end());
    EXPECT_EQ(it->list_item_count, 6u);
    EXPECT_EQ(it->list_first_visible_index, 2u);
    EXPECT_EQ(it->list_visible_count, 4u);
    EXPECT_TRUE(it->list_variable_item_heights);
    ASSERT_GE(it->list_items.size(), 4u);
    EXPECT_EQ(it->list_items[0].item_index, 2u);
    EXPECT_TRUE(it->list_items[0].visible);
    EXPECT_NEAR(it->list_items[0].rect.min.y, -5.0f, 0.0001f);
}

TEST(RetainedOverlayUiTest, InspectorDrawOverlayShowsListViewRows) {
    UiContext ui;
    NodeId scroll = ui.CreateScrollView("Scroll");
    ui.SetLayout(scroll, FixedLayout(0, 0, 120, 55));
    ui.Tree().AddChild(ui.Tree().GetRoot(), scroll);
    NodeId list = ui.CreateListView("Rows", 6, 20.0f);
    ui.SetListViewItemHeights(list, {10.0f, 20.0f, 30.0f, 40.0f, 50.0f, 60.0f});
    ui.Tree().AddChild(scroll, list);
    ui.LayoutIfNeeded();
    ui.SetScrollOffset(scroll, Vec2(0, 35));
    ui.LayoutIfNeeded();

    const auto* data =
        std::get_if<ListViewData>(&ui.Tree().GetChecked(list).data);
    ASSERT_NE(data, nullptr);
    ASSERT_FALSE(data->pooled_items.empty());
    const NodeId first_item = data->pooled_items.front();

    UiInspector inspector;
    inspector.Select(list);
    UiDrawList draw_list;
    inspector.DrawOverlay(ui, draw_list);

    bool saw_row_rect = false;
    bool saw_row_label = false;
    bool saw_list_text = false;
    for (const UiDrawCommand& command : draw_list.Commands()) {
        saw_row_rect |= command.type == UiDrawCommandType::Rect &&
            command.source == first_item && command.thickness > 0.0f;
        saw_row_label |= command.type == UiDrawCommandType::Text &&
            command.source == first_item && command.text == "#2";
        saw_list_text |= command.type == UiDrawCommandType::Text &&
            command.text.find("ListView first 2 visible 4 pooled") !=
                std::string::npos;
    }
    EXPECT_TRUE(saw_row_rect);
    EXPECT_TRUE(saw_row_label);
    EXPECT_TRUE(saw_list_text);
}

TEST(RetainedOverlayUiTest, ModalRestrictsHitTestAndFocusNavigation) {
    UiContext ui;
    NodeId background = ui.CreateButton("Background");
    ui.SetLayout(background, FixedLayout(0, 0, 80, 30));
    ui.Tree().AddChild(ui.Tree().GetRoot(), background);

    NodeId modal = ui.CreatePanel("Modal");
    ui.SetLayout(modal, FixedLayout(100, 100, 180, 120));
    ui.Tree().AddChild(ui.Tree().GetRoot(), modal);
    NodeId modal_button = ui.CreateButton("ModalButton");
    ui.SetLayout(modal_button, FixedLayout(10, 10, 80, 30));
    ui.Tree().AddChild(modal, modal_button);
    ui.LayoutIfNeeded();

    ui.SetFocused(background);
    ui.PushModal(modal);

    EXPECT_EQ(ui.GetTopModal(), modal);
    EXPECT_FALSE(ui.GetFocused().IsValid());
    EXPECT_FALSE(ui.HitTest(Vec2(10, 10)).IsValid());
    EXPECT_EQ(ui.HitTest(Vec2(120, 120)), modal_button);
    EXPECT_TRUE(ui.MoveFocus(NavigationDirection::Next));
    EXPECT_EQ(ui.GetFocused(), modal_button);
}

TEST(RetainedOverlayUiTest, WorldArrowsPreserveTabDeviceAndModalEntry) {
    UiContext ui;
    const NodeId a = ui.CreateButton("A"), b = ui.CreateButton("B");
    ui.SetLayout(a, FixedLayout(0, 0, 40, 30));
    ui.SetLayout(b, FixedLayout(80, 0, 40, 30));
    ui.Tree().AddChild(ui.Tree().GetRoot(), a);
    ui.Tree().AddChild(ui.Tree().GetRoot(), b);
    ui.LayoutIfNeeded();
    EXPECT_TRUE(ui.ProcessInput(KeyFrame(KeyCode::Right)).keyboard_consumed);
    EXPECT_EQ(ui.GetFocused(), a);
    ui.ClearFocus();
    ui.SetKeyboardArrowsRequireFocus(true);
    for (const auto key : {KeyCode::Right, KeyCode::Up, KeyCode::Left, KeyCode::Down}) {
        EXPECT_FALSE(ui.ProcessInput(KeyFrame(key)).keyboard_consumed);
        EXPECT_FALSE(ui.GetFocused().IsValid());
    }
    EXPECT_TRUE(ui.ProcessInput(KeyFrame(KeyCode::Tab)).keyboard_consumed);
    EXPECT_EQ(ui.GetFocused(), a);
    EXPECT_TRUE(ui.ProcessInput(KeyFrame(KeyCode::Right)).keyboard_consumed);
    EXPECT_EQ(ui.GetFocused(), b);
    EXPECT_TRUE(ui.ProcessInput(KeyFrame(KeyCode::Tab, UiKeyEventType::Down,
                                        ToMask(InputModifier::Shift))).keyboard_consumed);
    EXPECT_EQ(ui.GetFocused(), a);
    ui.ClearFocus();
    EXPECT_TRUE(ui.ProcessInput(NavigationFrame(NavigationDirection::Down)).navigation_consumed);
    EXPECT_EQ(ui.GetFocused(), a);
    ui.PushModal(b);
    ui.ClearFocus();
    EXPECT_TRUE(ui.ProcessInput(KeyFrame(KeyCode::Up)).keyboard_consumed);
    EXPECT_EQ(ui.GetFocused(), b);
}

TEST(RetainedOverlayUiTest, ModalEscapePopsAndRestoresFocus) {
    UiContext ui;
    NodeId background = ui.CreateButton("Background");
    ui.SetLayout(background, FixedLayout(0, 0, 80, 30));
    ui.Tree().AddChild(ui.Tree().GetRoot(), background);

    NodeId modal = ui.CreatePanel("Modal");
    ui.SetLayout(modal, FixedLayout(100, 100, 180, 120));
    ui.Tree().AddChild(ui.Tree().GetRoot(), modal);
    NodeId modal_button = ui.CreateButton("ModalButton");
    ui.SetLayout(modal_button, FixedLayout(10, 10, 80, 30));
    ui.Tree().AddChild(modal, modal_button);
    ui.LayoutIfNeeded();

    ui.SetFocused(background);
    ui.PushModal(modal);
    ui.SetFocused(modal_button);
    EXPECT_EQ(ui.GetFocused(), modal_button);

    UiInputResult result = ui.ProcessInput(KeyFrame(KeyCode::Escape));

    EXPECT_TRUE(result.navigation_consumed);
    EXPECT_FALSE(ui.IsModalActive());
    EXPECT_EQ(ui.GetFocused(), background);
    EXPECT_EQ(ui.HitTest(Vec2(10, 10)), background);
}

TEST(RetainedOverlayUiTest, NavigationCancelPopsModalAndRestoresFocus) {
    UiContext ui;
    NodeId background = ui.CreateButton("Background");
    ui.SetLayout(background, FixedLayout(0, 0, 80, 30));
    ui.Tree().AddChild(ui.Tree().GetRoot(), background);

    NodeId modal = ui.CreatePanel("Modal");
    ui.SetLayout(modal, FixedLayout(100, 100, 180, 120));
    ui.Tree().AddChild(ui.Tree().GetRoot(), modal);
    NodeId modal_button = ui.CreateButton("ModalButton");
    ui.SetLayout(modal_button, FixedLayout(10, 10, 80, 30));
    ui.Tree().AddChild(modal, modal_button);
    ui.LayoutIfNeeded();

    int cancel_events = 0;
    ui.AddEventHandler(
        modal_button, UiEventType::NavigationCancel, UiEventPhase::Target,
        [&](UiEvent& event) {
            EXPECT_EQ(event.navigation.direction, NavigationDirection::Cancel);
            ++cancel_events;
        });
    ui.SetFocused(background);
    ui.PushModal(modal);
    ui.SetFocused(modal_button);

    UiInputResult result =
        ui.ProcessInput(NavigationFrame(NavigationDirection::Cancel));

    EXPECT_TRUE(result.navigation_consumed);
    EXPECT_EQ(cancel_events, 1);
    EXPECT_FALSE(ui.IsModalActive());
    EXPECT_EQ(ui.GetFocused(), background);
}

TEST(RetainedOverlayUiTest, FocusingScrollViewChildScrollsItIntoView) {
    UiContext ui;
    NodeId scroll = ui.CreateScrollView("Scroll");
    ui.SetLayout(scroll, FixedLayout(0, 0, 100, 80));
    ui.Tree().AddChild(ui.Tree().GetRoot(), scroll);
    NodeId button = ui.CreateButton("DeepButton");
    ui.SetLayout(button, FixedLayout(0, 160, 80, 30));
    ui.Tree().AddChild(scroll, button);
    ui.LayoutIfNeeded();

    ui.SetFocused(button);
    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetScrollOffset(scroll).y, 110.0f);
    ASSERT_NE(ui.GetLayout(button), nullptr);
    EXPECT_LE(ui.GetLayout(button)->border_box.max.y, 80.0f);
}

TEST(RetainedOverlayUiTest, StateTransitionAnimatesHoverBackgroundColor) {
    UiContext ui;
    NodeId button = ui.CreateButton("Animated");
    UiStyle style;
    style.layout = FixedLayout(0, 0, 100, 30);
    style.background_color = {0.10f, 0.10f, 0.10f, 1.0f};
    ui.SetStyle(button, style);
    ui.SetTransitions(button, {
        UiTransitionDesc{
            .property = UiTransitionProperty::BackgroundColor,
            .duration = 1.0f,
            .ease = EaseType::Linear,
        },
    });
    ui.Tree().AddChild(ui.Tree().GetRoot(), button);
    ui.Update(0.0f);
    EXPECT_FLOAT_EQ(
        ui.Tree().GetChecked(button).resolved_style.background_color.r, 0.10f);

    UiInputFrame move;
    move.pointer_events.push_back(UiPointerEvent{
        .type = UiPointerEventType::Move,
        .position = Vec2(8.0f, 8.0f),
    });
    ui.ProcessInput(move);
    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);
    EXPECT_FLOAT_EQ(
        ui.Tree().GetChecked(button).resolved_style.background_color.r, 0.10f);

    ui.Update(0.5f);
    EXPECT_NEAR(
        ui.Tree().GetChecked(button).resolved_style.background_color.r,
        0.12f, 0.0001f);

    ui.Update(0.5f);
    EXPECT_NEAR(
        ui.Tree().GetChecked(button).resolved_style.background_color.r,
        0.14f, 0.0001f);
}

TEST(RetainedOverlayUiTest, StateTransitionReversesFromCurrentValue) {
    UiContext ui;
    NodeId button = ui.CreateButton("Animated");
    UiStyle style;
    style.layout = FixedLayout(0, 0, 100, 30);
    style.background_color = {0.10f, 0.10f, 0.10f, 1.0f};
    ui.SetStyle(button, style);
    ui.SetTransitions(button, {
        UiTransitionDesc{
            .property = UiTransitionProperty::BackgroundColor,
            .duration = 1.0f,
            .ease = EaseType::Linear,
        },
    });
    ui.Tree().AddChild(ui.Tree().GetRoot(), button);
    ui.Update(0.0f);

    UiInputFrame hover;
    hover.pointer_events.push_back(UiPointerEvent{
        .type = UiPointerEventType::Move,
        .position = Vec2(8.0f, 8.0f),
    });
    ui.ProcessInput(hover);
    ui.Update(0.5f);
    EXPECT_NEAR(
        ui.Tree().GetChecked(button).resolved_style.background_color.r,
        0.12f, 0.0001f);

    UiInputFrame leave;
    leave.pointer_events.push_back(UiPointerEvent{
        .type = UiPointerEventType::Move,
        .position = Vec2(200.0f, 200.0f),
    });
    ui.ProcessInput(leave);
    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);
    EXPECT_NEAR(
        ui.Tree().GetChecked(button).resolved_style.background_color.r,
        0.12f, 0.0001f);

    ui.Update(0.5f);
    EXPECT_NEAR(
        ui.Tree().GetChecked(button).resolved_style.background_color.r,
        0.11f, 0.0001f);
}

TEST(RetainedOverlayUiTest, JsonLoaderParsesStyleTransitions) {
    UiContext ui;
    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "type": "Button",
      "name": "Animated",
      "style": {
        "backgroundColor": [0.1, 0.1, 0.1, 1.0],
        "transitions": {
          "backgroundColor": {
            "duration": 0.25,
            "ease": "OutQuad"
          }
        }
      }
    })json");

    ASSERT_TRUE(result.ok);
    const UiNode& node = ui.Tree().GetChecked(result.root);
    ASSERT_EQ(node.transitions.size(), 1u);
    EXPECT_EQ(
        node.transitions[0].property,
        UiTransitionProperty::BackgroundColor);
    EXPECT_FLOAT_EQ(node.transitions[0].duration, 0.25f);
    EXPECT_EQ(node.transitions[0].ease, EaseType::OutQuad);
}

TEST(RetainedOverlayUiTest, JsonLoaderParsesListViewItemHeights) {
    UiContext ui;
    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "type": "ListView",
      "name": "Rows",
      "itemCount": 4,
      "itemHeight": 16,
      "itemHeights": [12, 24, 36, 48]
    })json");

    ASSERT_TRUE(result.ok);
    const auto* list =
        std::get_if<ListViewData>(&ui.Tree().GetChecked(result.root).data);
    ASSERT_NE(list, nullptr);
    EXPECT_EQ(list->item_count, 4u);
    EXPECT_FLOAT_EQ(list->item_height, 16.0f);
    ASSERT_EQ(list->item_heights.size(), 4u);
    EXPECT_FLOAT_EQ(list->item_heights[0], 12.0f);
    EXPECT_FLOAT_EQ(list->item_heights[3], 48.0f);
}

TEST(RetainedOverlayUiTest, JsonLoaderParsesProgressBarRangeAndValue) {
    UiContext ui;
    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "type": "ProgressBar",
      "name": "Health",
      "min": 100,
      "max": 0,
      "value": 135
    })json");

    ASSERT_TRUE(result.ok);
    const auto* progress =
        std::get_if<ProgressBarData>(&ui.Tree().GetChecked(result.root).data);
    ASSERT_NE(progress, nullptr);
    EXPECT_FLOAT_EQ(progress->min, 0.0f);
    EXPECT_FLOAT_EQ(progress->max, 100.0f);
    EXPECT_FLOAT_EQ(ui.GetProgressBarValue(result.root), 100.0f);
}

TEST(RetainedOverlayUiTest, JsonLoaderCreatesMainMenuTree) {
    UiContext ui;
    const char* json = R"json({
      "name": "MainMenu",
      "root": {
        "type": "Panel",
        "name": "MainMenu",
        "layout": {
          "mode": "Vertical",
          "width": 420,
          "height": "auto",
          "gap": 16,
          "padding": [32, 32, 32, 32],
          "position": [20, 20]
        },
        "style": {
          "backgroundColor": "#1f1f24dd",
          "borderRadius": 8
        },
        "children": [
          {"type": "Text", "name": "Title", "text": "My Game"},
          {"type": "Button", "name": "StartButton", "command": "main.start",
           "children": [{"type": "Text", "name": "Label", "text": "Start"}]},
          {"type": "Button", "name": "QuitButton", "command": "main.quit",
           "children": [{"type": "Text", "name": "Label", "text": "Quit"}]}
        ]
      }
    })json";

    UiDocumentLoadResult result = ui.LoadDocumentFromJson(json);
    EXPECT_TRUE(result.ok);
    EXPECT_TRUE(result.root.IsValid());
    EXPECT_TRUE(ui.Find("StartButton").IsValid());
    EXPECT_TRUE(ui.Find("QuitButton").IsValid());
    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);
    EXPECT_FALSE(draw_list.Empty());
}

TEST(RetainedOverlayUiTest, JsonLoaderReportsInvalidWidgetType) {
    UiContext ui;
    UiDocumentLoadResult result =
        ui.LoadDocumentFromJson(R"json({"type":"DefinitelyNotAWidget"})json");
    EXPECT_FALSE(result.ok);
    ASSERT_FALSE(result.errors.empty());
    EXPECT_EQ(result.errors.front().severity, UiLoadSeverity::Error);
}

TEST(RetainedOverlayUiTest, JsonLoaderStopsAtNodeLimit) {
    UiContext ui;
    UiLimits limits = ui.GetLimits();
    limits.max_nodes_per_document = 2;
    ui.SetLimits(limits);

    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "type": "Panel",
      "name": "RootPanel",
      "children": [
        {"type": "Text", "name": "First", "text": "A"},
        {"type": "Text", "name": "Second", "text": "B"}
      ]
    })json", {}, "limited.ui.json");

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.root.IsValid());
    EXPECT_TRUE(ui.Find("First").IsValid());
    EXPECT_FALSE(ui.Find("Second").IsValid());
    EXPECT_TRUE(std::any_of(
        result.errors.begin(), result.errors.end(),
        [](const UiLoadError& error) {
            return error.severity == UiLoadSeverity::Error &&
                error.message.find("max node count") != std::string::npos;
        }));
}

TEST(RetainedOverlayUiTest, JsonLoaderStopsAtTreeDepthLimit) {
    UiContext ui;
    UiLimits limits = ui.GetLimits();
    limits.max_tree_depth = 2;
    ui.SetLimits(limits);

    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "type": "Panel",
      "name": "RootPanel",
      "children": [
        {
          "type": "Panel",
          "name": "Child",
          "children": [
            {"type": "Text", "name": "TooDeep", "text": "Hidden"}
          ]
        }
      ]
    })json", {}, "depth.ui.json");

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.root.IsValid());
    EXPECT_TRUE(ui.Find("Child").IsValid());
    EXPECT_FALSE(ui.Find("TooDeep").IsValid());
    EXPECT_TRUE(std::any_of(
        result.errors.begin(), result.errors.end(),
        [](const UiLoadError& error) {
            return error.severity == UiLoadSeverity::Error &&
                error.message.find("max tree depth") != std::string::npos;
        }));
}

TEST(RetainedOverlayUiTest, JsonLoaderTruncatesOversizedText) {
    UiContext ui;
    UiLimits limits = ui.GetLimits();
    limits.max_text_bytes = 3;
    ui.SetLimits(limits);

    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "type": "Text",
      "name": "LimitedText",
      "text": "abcdef"
    })json", {}, "text-limit.ui.json");

    EXPECT_FALSE(result.ok);
    ASSERT_TRUE(result.root.IsValid());
    EXPECT_EQ(ui.GetText(result.root), "abc");
    EXPECT_TRUE(std::any_of(
        result.errors.begin(), result.errors.end(),
        [](const UiLoadError& error) {
            return error.severity == UiLoadSeverity::Error &&
                error.message.find("max text bytes") != std::string::npos;
        }));
}

TEST(RetainedOverlayUiTest, JsonLoaderRejectsInvalidUtf8Document) {
    UiContext ui;
    std::string json = R"json({"type":"Text","name":"Bad","text":"A)json";
    json += InvalidUtf8Sample();
    json += R"json(B"})json";

    UiDocumentLoadResult result =
        ui.LoadDocumentFromJson(json, {}, "invalid-utf8.ui.json");

    EXPECT_FALSE(result.ok);
    EXPECT_FALSE(result.root.IsValid());
    EXPECT_TRUE(std::any_of(
        result.errors.begin(), result.errors.end(),
        [](const UiLoadError& error) {
            return error.severity == UiLoadSeverity::Error;
        }));
}

TEST(RetainedOverlayUiTest, JsonLoaderWarnsForUnknownProperties) {
    UiContext ui;
    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "type": "Text",
      "name": "Diagnostics",
      "unexpectedNodeKey": true,
      "layout": {
        "width": 100,
        "unexpectedLayoutKey": 1
      },
      "style": {
        "textColor": "#ffffffff",
        "unexpectedStyleKey": 2
      },
      "bindings": {
        "text": {
          "path": "player.name",
          "unexpectedBindingKey": false
        }
      }
    })json", {}, "diagnostics.ui.json");

    EXPECT_TRUE(result.ok);
    const auto warning_count = std::count_if(
        result.errors.begin(), result.errors.end(),
        [](const UiLoadError& error) {
            return error.severity == UiLoadSeverity::Warning &&
                error.message.find("unknown") != std::string::npos;
        });
    EXPECT_EQ(warning_count, 4);
}

TEST(RetainedOverlayUiTest, JsonLoaderParsesPointerEvents) {
    UiContext ui;
    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "root": {
        "type": "Panel",
        "name": "RootPanel",
        "layout": {
          "width": 160,
          "height": 120
        },
        "children": [
          {
            "type": "Button",
            "name": "Back",
            "layout": {
              "width": 120,
              "height": 90
            }
          },
          {
            "type": "Panel",
            "name": "Overlay",
            "layout": {
              "width": 120,
              "height": 90
            },
            "style": {
              "pointerEvents": "none"
            }
          }
        ]
      }
    })json", {}, "pointer-events.ui.json");

    ASSERT_TRUE(result.ok);
    NodeId back = ui.Find("Back");
    ASSERT_TRUE(back.IsValid());
    ui.LayoutIfNeeded();

    EXPECT_EQ(ui.HitTest(Vec2(8, 8)), back);
    const UiNode* overlay = ui.Tree().Get(ui.Find("Overlay"));
    ASSERT_NE(overlay, nullptr);
    EXPECT_EQ(
        overlay->resolved_style.pointer_events, UiPointerEvents::None);
}

TEST(RetainedOverlayUiTest, JsonLoaderWarnsForInvalidStyleValues) {
    UiContext ui;
    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "type": "Panel",
      "name": "BadStyle",
      "layout": {
        "gap": 1e39
      },
      "style": {
        "backgroundColor": "#zzzzzz",
        "opacity": 1e39,
        "pointerEvents": "sometimes"
      }
    })json", {}, "bad-style.ui.json");

    EXPECT_TRUE(result.ok);
    const auto warning_count = std::count_if(
        result.errors.begin(), result.errors.end(),
        [](const UiLoadError& error) {
            return error.severity == UiLoadSeverity::Warning &&
                (error.message.find("invalid style") != std::string::npos ||
                 error.message.find("invalid layout") != std::string::npos);
        });
    EXPECT_EQ(warning_count, 4);
    const UiNode& node = ui.Tree().GetChecked(result.root);
    EXPECT_FLOAT_EQ(node.style.background_color.a, 0.0f);
    EXPECT_FLOAT_EQ(node.style.opacity, 1.0f);
    EXPECT_FLOAT_EQ(node.style.layout.gap, 0.0f);
}

TEST(RetainedOverlayUiTest, JsonLoaderResolvesImageTexture) {
    FakeUiResourceProvider resources;
    UiContext ui(&resources);
    const char* json = R"json({
      "type": "Image",
      "name": "Logo",
      "texture": "ui/logo.png",
      "layout": {"width": 64, "height": 32}
    })json";

    UiDocumentLoadResult result = ui.LoadDocumentFromJson(json);
    EXPECT_TRUE(result.ok);
    EXPECT_EQ(resources.last_texture_path, "ui/logo.png");

    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);
    bool saw_image = false;
    for (const UiDrawCommand& command : draw_list.Commands()) {
        if (command.type == UiDrawCommandType::Image) {
            saw_image = true;
            EXPECT_EQ(command.texture, TextureHandle::FromParts(7, 1));
        }
    }
    EXPECT_TRUE(saw_image);
}

TEST(RetainedOverlayUiTest, JsonLoaderParsesImageScaleModeAndSourceSize) {
    FakeUiResourceProvider resources;
    UiContext ui(&resources);
    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "type": "Image",
      "name": "Portrait",
      "texture": "ui/portrait.png",
      "scaleMode": "Cover",
      "sourceSize": [128, 64],
      "layout": {"width": 100, "height": 100}
    })json");

    ASSERT_TRUE(result.ok);
    const auto* image =
        std::get_if<ImageData>(&ui.Tree().GetChecked(result.root).data);
    ASSERT_NE(image, nullptr);
    EXPECT_EQ(image->scale_mode, ImageScaleMode::Cover);
    EXPECT_FLOAT_EQ(image->source_size.x, 128.0f);
    EXPECT_FLOAT_EQ(image->source_size.y, 64.0f);

    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);
    const auto command = std::find_if(
        draw_list.Commands().begin(), draw_list.Commands().end(),
        [root = result.root](const UiDrawCommand& candidate) {
            return candidate.type == UiDrawCommandType::Image &&
                candidate.source == root;
        });
    ASSERT_NE(command, draw_list.Commands().end());
    EXPECT_FLOAT_EQ(command->uv.min.x, 0.25f);
    EXPECT_FLOAT_EQ(command->uv.max.x, 0.75f);
}

TEST(RetainedOverlayUiTest, OneWayBindingUpdatesTextFromViewModel) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("player.gold", int64_t(10));
    ui.SetViewModel(&view_model);
    NodeId text = ui.CreateText("GoldText", "");
    BindingId binding = ui.AddBinding(BindingDesc{
        .node = text,
        .property = UiProperty::Text,
        .path = "player.gold",
        .format = "Gold: {}",
    });

    EXPECT_NE(binding, INVALID_BINDING);
    ui.Update(0.0f);
    EXPECT_EQ(ui.GetText(text), "Gold: 10");

    view_model.SetValue("player.gold", int64_t(42));
    ui.Update(0.0f);
    EXPECT_EQ(ui.GetText(text), "Gold: 42");
}

TEST(RetainedOverlayUiTest, OneWayBindingUpdatesProgressBarValue) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("player.hp", 0.35);
    ui.SetViewModel(&view_model);

    NodeId progress = ui.CreateProgressBar("Health", 0.0f, 0.0f, 1.0f);
    BindingId binding = ui.AddBinding(BindingDesc{
        .node = progress,
        .property = UiProperty::Value,
        .path = "player.hp",
    });

    EXPECT_NE(binding, INVALID_BINDING);
    ui.Update(0.0f);
    EXPECT_NEAR(ui.GetProgressBarValue(progress), 0.35f, 0.0001f);

    view_model.SetValue("player.hp", 1.25);
    ui.Update(0.0f);
    EXPECT_NEAR(ui.GetProgressBarValue(progress), 1.0f, 0.0001f);
}

TEST(RetainedOverlayUiTest, ButtonCommandCanUpdateBoundViewModelValue) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("menu.clicks", int64_t(0));
    ui.SetViewModel(&view_model);

    NodeId label = ui.CreateText("Clicks", "");
    ui.AddBinding(BindingDesc{
        .node = label,
        .property = UiProperty::Text,
        .path = "menu.clicks",
        .format = "Clicks: {}",
    });
    NodeId button = ui.CreateButton("Increment");
    ui.SetLayout(button, FixedLayout(0, 0, 120, 40));
    ui.SetCommand(button, "menu.increment");
    ui.Tree().AddChild(ui.Tree().GetRoot(), button);
    ui.Commands().Register(
        "menu.increment",
        [&view_model](const CommandContext&) {
            view_model.SetValue("menu.clicks", int64_t(1));
        });

    ui.Update(0.0f);
    EXPECT_EQ(ui.GetText(label), "Clicks: 0");
    ui.ProcessInput(ClickFrame(Vec2(8, 8), UiPointerEventType::Down));
    ui.ProcessInput(ClickFrame(Vec2(8, 8), UiPointerEventType::Up));
    ui.Update(0.0f);
    EXPECT_EQ(ui.GetText(label), "Clicks: 1");
}

TEST(RetainedOverlayUiTest, OpacityTweenInterpolatesAndCompletes) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Panel");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    UiStyle style;
    style.layout = FixedLayout(0, 0, 100, 40);
    style.opacity = 0.0f;
    ui.SetStyle(panel, style);

    AnimationId animation = ui.StartTween(TweenDesc{
        .node = panel,
        .property = AnimProperty::Opacity,
        .from = 0.0,
        .to = 1.0,
        .duration = 1.0f,
        .ease = EaseType::Linear,
    });
    EXPECT_TRUE(ui.HasAnimation(animation));

    ui.Update(0.5f);
    EXPECT_NEAR(ui.Tree().GetChecked(panel).style.opacity, 0.5f, 0.0001f);
    EXPECT_TRUE(ui.HasAnimation(animation));

    ui.Update(0.5f);
    EXPECT_NEAR(ui.Tree().GetChecked(panel).style.opacity, 1.0f, 0.0001f);
    EXPECT_FALSE(ui.HasAnimation(animation));
}

TEST(RetainedOverlayUiTest, PositionTweenUpdatesLayout) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Panel");
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    ui.SetLayout(panel, FixedLayout(0, 0, 100, 40));

    ui.StartTween(TweenDesc{
        .node = panel,
        .property = AnimProperty::PositionX,
        .from = 0.0,
        .to = 100.0,
        .duration = 1.0f,
        .ease = EaseType::Linear,
    });
    ui.Update(0.25f);

    EXPECT_NEAR(
        ui.Tree().GetChecked(panel).style.layout.absolute_position.x,
        25.0f, 0.0001f);
    ASSERT_NE(ui.GetLayout(panel), nullptr);
    EXPECT_NEAR(ui.GetLayout(panel)->border_box.min.x, 25.0f, 0.0001f);
}

TEST(RetainedOverlayUiTest, DestroyedNodeStopsAnimations) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Panel");
    AnimationId animation = ui.StartTween(TweenDesc{
        .node = panel,
        .property = AnimProperty::Opacity,
        .to = 1.0,
        .duration = 1.0f,
    });
    EXPECT_TRUE(ui.HasAnimation(animation));
    ui.Destroy(panel);
    EXPECT_FALSE(ui.HasAnimation(animation));
}

TEST(RetainedOverlayUiTest, DestroyingParentClearsDescendantRuntimeState) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("menu.label", std::string("Before"));
    ui.SetViewModel(&view_model);

    NodeId parent = ui.CreatePanel("Parent");
    ui.SetLayout(parent, FixedLayout(0, 0, 160, 80));
    ui.Tree().AddChild(ui.Tree().GetRoot(), parent);
    NodeId child = ui.CreateButton("Child", "Child");
    ui.SetLayout(child, FixedLayout(0, 0, 120, 40));
    ui.Tree().AddChild(parent, child);
    ui.AddBinding(BindingDesc{
        .node = child,
        .property = UiProperty::Text,
        .path = "menu.label",
        .mode = BindingMode::OneWay,
    });
    AnimationId animation = ui.StartTween(TweenDesc{
        .node = child,
        .property = AnimProperty::Opacity,
        .to = 0.25,
        .duration = 1.0f,
    });

    ui.ProcessInput(ClickFrame(Vec2(10, 10), UiPointerEventType::Down));
    EXPECT_EQ(ui.GetFocused(), child);
    EXPECT_TRUE(ui.WantsPointerCapture());

    ui.Destroy(parent);
    EXPECT_FALSE(ui.Tree().IsAlive(parent));
    EXPECT_FALSE(ui.Tree().IsAlive(child));
    EXPECT_FALSE(ui.GetFocused().IsValid());
    ui.ProcessInput(UiInputFrame{});
    EXPECT_FALSE(ui.WantsPointerCapture());
    EXPECT_FALSE(ui.HasAnimation(animation));

    view_model.SetValue("menu.label", std::string("After"));
    ui.Update(0.0f);
}

TEST(RetainedOverlayUiTest, JsonLoaderRegistersBindings) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("player.gold", int64_t(77));
    ui.SetViewModel(&view_model);

    UiDocumentLoadResult result = ui.LoadDocumentFromJson(R"json({
      "type": "Text",
      "name": "GoldText",
      "bindings": {
        "text": {
          "path": "player.gold",
          "format": "Gold: {}",
          "mode": "OneWay"
        }
      }
    })json");

    EXPECT_TRUE(result.ok);
    ui.Update(0.0f);
    EXPECT_EQ(ui.GetText(result.root), "Gold: 77");
}

TEST(RetainedOverlayUiTest, ScrollViewGeneratesClipCommands) {
    UiContext ui;
    NodeId scroll = ui.CreateScrollView("Scroll");
    ui.SetLayout(scroll, FixedLayout(0, 0, 100, 80));
    ui.Tree().AddChild(ui.Tree().GetRoot(), scroll);
    NodeId content = ui.CreatePanel("Content");
    ui.SetLayout(content, FixedLayout(0, 0, 100, 200));
    ui.Tree().AddChild(scroll, content);

    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);

    bool saw_push = false;
    bool saw_pop = false;
    for (const UiDrawCommand& command : draw_list.Commands()) {
        saw_push |= command.type == UiDrawCommandType::PushClip &&
            command.source == scroll;
        saw_pop |= command.type == UiDrawCommandType::PopClip &&
            command.source == scroll;
    }
    EXPECT_TRUE(saw_push);
    EXPECT_TRUE(saw_pop);
    EXPECT_FLOAT_EQ(ui.GetScrollContentSize(scroll).y, 200.0f);
}

TEST(RetainedOverlayUiTest, ScrollViewWheelMovesContent) {
    UiContext ui;
    NodeId scroll = ui.CreateScrollView("Scroll");
    ui.SetLayout(scroll, FixedLayout(0, 0, 100, 80));
    ui.Tree().AddChild(ui.Tree().GetRoot(), scroll);
    NodeId content = ui.CreatePanel("Content");
    ui.SetLayout(content, FixedLayout(0, 0, 100, 200));
    ui.Tree().AddChild(scroll, content);
    ui.LayoutIfNeeded();

    ui.ProcessInput(WheelFrame(Vec2(10, 10), -1.0f));
    ui.LayoutIfNeeded();

    EXPECT_FLOAT_EQ(ui.GetScrollOffset(scroll).y, 40.0f);
    ASSERT_NE(ui.GetLayout(content), nullptr);
    EXPECT_FLOAT_EQ(ui.GetLayout(content)->border_box.min.y, -40.0f);
}

TEST(RetainedOverlayUiTest, ScrollViewScrollbarThumbDragMovesContent) {
    UiContext ui;
    NodeId scroll = ui.CreateScrollView("Scroll");
    ui.SetLayout(scroll, FixedLayout(0, 0, 100, 100));
    ui.Tree().AddChild(ui.Tree().GetRoot(), scroll);
    NodeId content = ui.CreatePanel("Content");
    ui.SetLayout(content, FixedLayout(0, 0, 100, 300));
    ui.Tree().AddChild(scroll, content);
    ui.LayoutIfNeeded();

    EXPECT_EQ(ui.HitTest(Vec2(96, 18)), scroll);
    UiInputResult down =
        ui.ProcessInput(ClickFrame(Vec2(96, 18), UiPointerEventType::Down));
    EXPECT_TRUE(down.pointer_consumed);

    UiInputResult move = ui.ProcessInput(UiInputFrame{
        .pointer_events = {
            UiPointerEvent{
                .type = UiPointerEventType::Move,
                .position = Vec2(96, 50),
            },
        },
    });
    EXPECT_TRUE(move.pointer_consumed);
    EXPECT_NEAR(ui.GetScrollOffset(scroll).y, 100.0f, 0.0001f);

    ui.ProcessInput(ClickFrame(Vec2(96, 50), UiPointerEventType::Up));
    ui.LayoutIfNeeded();

    ASSERT_NE(ui.GetLayout(content), nullptr);
    EXPECT_NEAR(ui.GetLayout(content)->border_box.min.y, -100.0f, 0.0001f);
}

TEST(RetainedOverlayUiTest, ScrollViewHitTestUsesScrolledLayout) {
    UiContext ui;
    NodeId scroll = ui.CreateScrollView("Scroll");
    ui.SetLayout(scroll, FixedLayout(0, 0, 100, 80));
    ui.Tree().AddChild(ui.Tree().GetRoot(), scroll);
    NodeId button = ui.CreateButton("RowButton");
    ui.SetLayout(button, FixedLayout(0, 120, 80, 30));
    ui.Tree().AddChild(scroll, button);
    ui.LayoutIfNeeded();

    ui.SetScrollOffset(scroll, Vec2(0, 70));
    ui.LayoutIfNeeded();

    EXPECT_EQ(ui.HitTest(Vec2(10, 55)), button);
}

TEST(RetainedOverlayUiTest, ListViewVirtualizesAndReusesVisibleItems) {
    UiContext ui;
    NodeId scroll = ui.CreateScrollView("Scroll");
    ui.SetLayout(scroll, FixedLayout(0, 0, 120, 90));
    ui.Tree().AddChild(ui.Tree().GetRoot(), scroll);
    NodeId list = ui.CreateListView("Rows", 10000, 20.0f);
    ui.Tree().AddChild(scroll, list);

    uint32_t bind_calls = 0;
    ui.SetListViewBindCallback(
        list,
        [&](NodeId item, uint32_t index) {
            ++bind_calls;
            ui.SetText(item, "Row " + std::to_string(index));
        });

    ui.LayoutIfNeeded();
    const auto* data =
        std::get_if<ListViewData>(&ui.Tree().GetChecked(list).data);
    ASSERT_NE(data, nullptr);
    EXPECT_EQ(data->first_visible_index, 0u);
    EXPECT_EQ(data->visible_count, 7u);
    EXPECT_EQ(data->pooled_items.size(), 7u);
    EXPECT_LT(ui.Tree().AliveCount(), 20u);

    std::vector<NodeId> pool = data->pooled_items;
    EXPECT_EQ(bind_calls, 7u);

    ui.SetScrollOffset(scroll, Vec2(0, 200));
    ui.LayoutIfNeeded();
    data = std::get_if<ListViewData>(&ui.Tree().GetChecked(list).data);
    ASSERT_NE(data, nullptr);
    EXPECT_EQ(data->first_visible_index, 10u);
    EXPECT_EQ(data->visible_count, 7u);
    EXPECT_EQ(data->pooled_items, pool);
    EXPECT_EQ(data->pooled_items.size(), 7u);
    EXPECT_LT(ui.Tree().AliveCount(), 20u);
    EXPECT_GE(bind_calls, 14u);
}

TEST(RetainedOverlayUiTest, ListViewSupportsVariableItemHeights) {
    UiContext ui;
    NodeId scroll = ui.CreateScrollView("Scroll");
    ui.SetLayout(scroll, FixedLayout(0, 0, 120, 55));
    ui.Tree().AddChild(ui.Tree().GetRoot(), scroll);
    NodeId list = ui.CreateListView("Rows", 6, 20.0f);
    ui.SetListViewItemHeights(list, {10.0f, 20.0f, 30.0f, 40.0f, 50.0f, 60.0f});
    ui.Tree().AddChild(scroll, list);

    std::vector<uint32_t> bound_indices;
    ui.SetListViewBindCallback(
        list,
        [&](NodeId item, uint32_t index) {
            bound_indices.push_back(index);
            ui.SetText(item, "Row " + std::to_string(index));
        });

    ui.LayoutIfNeeded();
    const auto* data =
        std::get_if<ListViewData>(&ui.Tree().GetChecked(list).data);
    ASSERT_NE(data, nullptr);
    EXPECT_EQ(data->first_visible_index, 0u);
    EXPECT_EQ(data->visible_count, 5u);
    ASSERT_GE(data->pooled_items.size(), 5u);
    std::vector<NodeId> pool = data->pooled_items;
    EXPECT_EQ(data->pooled_indices[0], 0u);
    EXPECT_EQ(data->pooled_indices[4], 4u);

    const NodeId row2 = data->pooled_items[2];
    ASSERT_NE(ui.GetLayout(row2), nullptr);
    EXPECT_NEAR(ui.GetLayout(row2)->border_box.min.y, 30.0f, 0.0001f);
    EXPECT_NEAR(
        ui.GetLayout(row2)->border_box.max.y -
            ui.GetLayout(row2)->border_box.min.y,
        30.0f, 0.0001f);

    ui.SetScrollOffset(scroll, Vec2(0, 35));
    ui.LayoutIfNeeded();
    data = std::get_if<ListViewData>(&ui.Tree().GetChecked(list).data);
    ASSERT_NE(data, nullptr);
    EXPECT_EQ(data->first_visible_index, 2u);
    EXPECT_EQ(data->visible_count, 4u);
    EXPECT_EQ(data->pooled_items, pool);
    EXPECT_EQ(data->pooled_indices[0], 2u);
    EXPECT_EQ(data->pooled_indices[3], 5u);

    const NodeId first_visible = data->pooled_items[0];
    const NodeId buffered = data->pooled_items[2];
    ASSERT_NE(ui.GetLayout(first_visible), nullptr);
    ASSERT_NE(ui.GetLayout(buffered), nullptr);
    EXPECT_NEAR(
        ui.GetLayout(first_visible)->border_box.min.y, -5.0f, 0.0001f);
    EXPECT_NEAR(
        ui.GetLayout(first_visible)->border_box.max.y -
            ui.GetLayout(first_visible)->border_box.min.y,
        30.0f, 0.0001f);
    EXPECT_NEAR(ui.GetLayout(buffered)->border_box.min.y, 65.0f, 0.0001f);
    EXPECT_EQ(bound_indices.front(), 0u);
    EXPECT_EQ(bound_indices.back(), 5u);
}

TEST(RetainedOverlayUiTest, ToggleClickUpdatesTwoWayBindingAndCommand) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("settings.enabled", false);
    ui.SetViewModel(&view_model);

    NodeId toggle = ui.CreateToggle("Enabled", false);
    ui.SetLayout(toggle, FixedLayout(0, 0, 32, 32));
    ui.SetCommand(toggle, "settings.toggle");
    ui.Tree().AddChild(ui.Tree().GetRoot(), toggle);
    ui.AddBinding(BindingDesc{
        .node = toggle,
        .property = UiProperty::Checked,
        .path = "settings.enabled",
        .mode = BindingMode::TwoWay,
    });
    int commands = 0;
    ui.Commands().Register(
        "settings.toggle",
        [&](const CommandContext&) { ++commands; });

    ui.Update(0.0f);
    EXPECT_FALSE(ui.GetToggleChecked(toggle));
    ui.ProcessInput(ClickFrame(Vec2(8, 8), UiPointerEventType::Down));
    ui.ProcessInput(ClickFrame(Vec2(8, 8), UiPointerEventType::Up));

    VariantValue value;
    ASSERT_TRUE(view_model.GetValue("settings.enabled", value));
    ASSERT_TRUE(std::holds_alternative<bool>(value));
    EXPECT_TRUE(std::get<bool>(value));
    EXPECT_TRUE(ui.GetToggleChecked(toggle));
    EXPECT_EQ(commands, 1);
}

TEST(RetainedOverlayUiTest, SliderDragUpdatesTwoWayBinding) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("settings.volume", 0.25);
    ui.SetViewModel(&view_model);

    NodeId slider = ui.CreateSlider("Volume", 0.0f, 0.0f, 1.0f);
    ui.SetLayout(slider, FixedLayout(0, 0, 100, 24));
    ui.Tree().AddChild(ui.Tree().GetRoot(), slider);
    ui.AddBinding(BindingDesc{
        .node = slider,
        .property = UiProperty::Value,
        .path = "settings.volume",
        .mode = BindingMode::TwoWay,
    });
    ui.Update(0.0f);
    EXPECT_NEAR(ui.GetSliderValue(slider), 0.25f, 0.0001f);

    ui.ProcessInput(ClickFrame(Vec2(50, 12), UiPointerEventType::Down));
    ui.ProcessInput(UiInputFrame{
        .pointer_events = {
            UiPointerEvent{
                .type = UiPointerEventType::Move,
                .position = Vec2(75, 12),
            },
        },
    });
    ui.ProcessInput(ClickFrame(Vec2(75, 12), UiPointerEventType::Up));

    VariantValue value;
    ASSERT_TRUE(view_model.GetValue("settings.volume", value));
    ASSERT_TRUE(std::holds_alternative<double>(value));
    EXPECT_NEAR(std::get<double>(value), 0.75, 0.0001);
    EXPECT_NEAR(ui.GetSliderValue(slider), 0.75f, 0.0001f);
}

TEST(RetainedOverlayUiTest, InputFieldTextEventsUpdateTwoWayBinding) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("profile.name", std::string("A"));
    ui.SetViewModel(&view_model);

    NodeId input = ui.CreateInputField("Name");
    ui.SetLayout(input, FixedLayout(0, 0, 140, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    ui.AddBinding(BindingDesc{
        .node = input,
        .property = UiProperty::Text,
        .path = "profile.name",
        .mode = BindingMode::TwoWay,
    });
    ui.Update(0.0f);
    EXPECT_EQ(ui.GetText(input), "A");

    ui.ProcessInput(ClickFrame(Vec2(8, 8), UiPointerEventType::Down));
    ui.ProcessInput(TextFrame("中"));
    VariantValue value;
    ASSERT_TRUE(view_model.GetValue("profile.name", value));
    ASSERT_TRUE(std::holds_alternative<std::string>(value));
    EXPECT_EQ(std::get<std::string>(value), "A中");
    EXPECT_EQ(ui.GetText(input), "A中");

    ui.ProcessInput(KeyFrame(KeyCode::Backspace));
    ASSERT_TRUE(view_model.GetValue("profile.name", value));
    ASSERT_TRUE(std::holds_alternative<std::string>(value));
    EXPECT_EQ(std::get<std::string>(value), "A");
    EXPECT_EQ(ui.GetText(input), "A");
}

TEST(RetainedOverlayUiTest, SetTextSanitizesInvalidUtf8) {
    UiContext ui;
    NodeId text = ui.CreateText("Title", "");

    ui.SetText(text, "A" + InvalidUtf8Sample() + "B");

    EXPECT_EQ(ui.GetText(text), "A" + Utf8Replacement() + "(B");
}

TEST(RetainedOverlayUiTest, InputFieldTextEventsSanitizeInvalidUtf8) {
    UiContext ui;
    NodeId input = ui.CreateInputField("Name");
    ui.SetLayout(input, FixedLayout(0, 0, 140, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);

    ui.ProcessInput(ClickFrame(Vec2(8, 8), UiPointerEventType::Down));
    ui.ProcessInput(TextFrame("A" + InvalidUtf8Sample() + "B"));

    EXPECT_EQ(ui.GetText(input), "A" + Utf8Replacement() + "(B");
}

TEST(RetainedOverlayUiTest, InputFieldCompositionPreviewsWithoutCommit) {
    UiContext ui;
    NodeId input = ui.CreateInputField("Name", "A");
    ui.SetLayout(input, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);

    ui.ProcessInput(ClickFrame(Vec2(8, 8), UiPointerEventType::Down));
    UiInputResult result = ui.ProcessInput(CompositionFrame(
        UiTextCompositionEventType::Update, "中"));

    EXPECT_TRUE(result.keyboard_consumed);
    EXPECT_EQ(ui.GetText(input), "A");
    const auto* data =
        std::get_if<InputFieldData>(&ui.Tree().GetChecked(input).data);
    ASSERT_NE(data, nullptr);
    EXPECT_TRUE(data->composing);
    EXPECT_EQ(data->composition_text, "中");

    UiDrawList draw_list;
    ui.BuildDrawList(draw_list);
    bool found_display_text = false;
    bool found_composition_underline = false;
    for (const UiDrawCommand& command : draw_list.Commands()) {
        found_display_text =
            found_display_text ||
            (command.type == UiDrawCommandType::Text &&
             command.text == "A中");
        found_composition_underline =
            found_composition_underline ||
            (command.type == UiDrawCommandType::Line &&
             command.source == input);
    }
    EXPECT_TRUE(found_display_text);
    EXPECT_TRUE(found_composition_underline);
}

TEST(RetainedOverlayUiTest, TextInputAreaTracksCaretAndComposition) {
    UiContext ui;
    ui.SetTextMeasureCallbacks(
        [](std::string_view text, const OverlayTextStyle&) {
            return Vec2(static_cast<float>(text.size()) * 10.0f, 20.0f);
        },
        [](const OverlayTextStyle&) { return 20.0f; });
    NodeId input = ui.CreateInputField("Name", "AB");
    ui.SetLayout(input, FixedLayout(10, 20, 140, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    ui.SetFocused(input);

    std::optional<UiTextInputArea> area = ui.GetTextInputArea();
    ASSERT_TRUE(area.has_value());
    const LayoutBox* layout = ui.GetLayout(input);
    ASSERT_NE(layout, nullptr);
    EXPECT_EQ(area->rect.min, layout->content_box.min);
    EXPECT_EQ(area->rect.max, layout->content_box.max);
    EXPECT_NEAR(area->cursor_offset, 20.0f, 0.001f);

    ui.ProcessInput(KeyFrame(KeyCode::Left));
    area = ui.GetTextInputArea();
    ASSERT_TRUE(area.has_value());
    EXPECT_NEAR(area->cursor_offset, 10.0f, 0.001f);

    ui.ProcessInput(CompositionFrame(
        UiTextCompositionEventType::Update, "XY"));
    area = ui.GetTextInputArea();
    ASSERT_TRUE(area.has_value());
    EXPECT_NEAR(area->cursor_offset, 30.0f, 0.001f);
}

TEST(RetainedOverlayUiTest, TextInputAreaClearsOutsideVisibleInputField) {
    UiContext ui;
    NodeId panel = ui.CreatePanel("Panel");
    NodeId input = ui.CreateInputField("Name", "A");
    ui.SetLayout(panel, FixedLayout(0, 0, 180, 40));
    ui.SetLayout(input, FixedLayout(0, 0, 140, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), panel);
    ui.Tree().AddChild(panel, input);
    ui.SetFocused(input);

    EXPECT_TRUE(ui.GetTextInputArea().has_value());
    ui.SetVisible(panel, false);
    EXPECT_FALSE(ui.GetTextInputArea().has_value());

    ui.SetVisible(panel, true);
    ASSERT_EQ(ui.HitTest(Vec2(170, 35)), panel);
    ui.ProcessInput(ClickFrame(
        Vec2(170, 35), UiPointerEventType::Down));
    EXPECT_FALSE(ui.GetTextInputArea().has_value());
}

TEST(RetainedOverlayUiTest, NestedAutoLayoutRemeasuresAfterVisibilityChange) {
    UiContext ui;
    NodeId outer = ui.CreatePanel("Outer");
    NodeId middle = ui.CreatePanel("Middle");
    NodeId content = ui.CreatePanel("Content");

    LayoutStyle stack;
    stack.mode = LayoutMode::Vertical;
    stack.width = UiLength::Px(160.0f);
    stack.height = UiLength::Auto();
    ui.SetLayout(outer, stack);
    ui.SetLayout(middle, stack);
    ui.SetLayout(content, FixedLayout(0, 0, 160, 40));
    ui.Tree().AddChild(ui.Tree().GetRoot(), outer);
    ui.Tree().AddChild(outer, middle);
    ui.Tree().AddChild(middle, content);

    ui.SetVisible(content, false);
    ui.LayoutIfNeeded();
    ASSERT_NE(ui.GetLayout(outer), nullptr);
    EXPECT_FLOAT_EQ(
        ui.GetLayout(outer)->border_box.max.y -
            ui.GetLayout(outer)->border_box.min.y,
        0.0f);

    ui.SetVisible(content, true);
    ui.LayoutIfNeeded();
    ASSERT_NE(ui.GetLayout(outer), nullptr);
    EXPECT_FLOAT_EQ(
        ui.GetLayout(outer)->border_box.max.y -
            ui.GetLayout(outer)->border_box.min.y,
        40.0f);
}

TEST(RetainedOverlayUiTest, InputFieldCompositionCommitUpdatesBinding) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("profile.name", std::string("A"));
    ui.SetViewModel(&view_model);

    NodeId input = ui.CreateInputField("Name");
    ui.SetLayout(input, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    ui.AddBinding(BindingDesc{
        .node = input,
        .property = UiProperty::Text,
        .path = "profile.name",
        .mode = BindingMode::TwoWay,
    });
    ui.Update(0.0f);

    ui.ProcessInput(ClickFrame(Vec2(8, 8), UiPointerEventType::Down));
    ui.ProcessInput(CompositionFrame(
        UiTextCompositionEventType::Update, "中"));
    VariantValue value;
    ASSERT_TRUE(view_model.GetValue("profile.name", value));
    ASSERT_TRUE(std::holds_alternative<std::string>(value));
    EXPECT_EQ(std::get<std::string>(value), "A");

    ui.ProcessInput(CompositionFrame(UiTextCompositionEventType::Commit));

    EXPECT_EQ(ui.GetText(input), "A中");
    ASSERT_TRUE(view_model.GetValue("profile.name", value));
    ASSERT_TRUE(std::holds_alternative<std::string>(value));
    EXPECT_EQ(std::get<std::string>(value), "A中");
    const auto* data =
        std::get_if<InputFieldData>(&ui.Tree().GetChecked(input).data);
    ASSERT_NE(data, nullptr);
    EXPECT_FALSE(data->composing);
    EXPECT_TRUE(data->composition_text.empty());
}

TEST(RetainedOverlayUiTest, InputFieldCompositionCancelAndEscapeClearPreview) {
    UiContext ui;
    NodeId input = ui.CreateInputField("Name", "A");
    ui.SetLayout(input, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);

    ui.ProcessInput(ClickFrame(Vec2(8, 8), UiPointerEventType::Down));
    ui.ProcessInput(CompositionFrame(
        UiTextCompositionEventType::Update,
        "B" + InvalidUtf8Sample()));

    auto* data = std::get_if<InputFieldData>(
        &ui.Tree().GetChecked(input).data);
    ASSERT_NE(data, nullptr);
    EXPECT_TRUE(data->composing);
    EXPECT_EQ(data->composition_text, "B" + Utf8Replacement() + "(");

    ui.ProcessInput(CompositionFrame(UiTextCompositionEventType::Cancel));
    EXPECT_FALSE(data->composing);
    EXPECT_TRUE(data->composition_text.empty());
    EXPECT_EQ(ui.GetText(input), "A");

    ui.ProcessInput(CompositionFrame(
        UiTextCompositionEventType::Update, "中"));
    EXPECT_TRUE(data->composing);
    ui.ProcessInput(KeyFrame(KeyCode::Escape));
    EXPECT_FALSE(data->composing);
    EXPECT_EQ(ui.GetFocused(), input);
    EXPECT_EQ(ui.GetText(input), "A");
}

TEST(RetainedOverlayUiTest, InputFieldCaretEditsAtUtf8Boundaries) {
    UiContext ui;
    ui.SetKeyboardArrowsRequireFocus(true);
    NodeId input = ui.CreateInputField("Name", "A中B");
    ui.SetLayout(input, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    ui.LayoutIfNeeded();

    ui.ProcessInput(ClickFrame(Vec2(120, 8), UiPointerEventType::Down));
    ui.ProcessInput(KeyFrame(KeyCode::Left));
    ui.ProcessInput(TextFrame("X"));
    EXPECT_EQ(ui.GetText(input), "A中XB");

    ui.ProcessInput(KeyFrame(KeyCode::Backspace));
    EXPECT_EQ(ui.GetText(input), "A中B");

    ui.ProcessInput(KeyFrame(KeyCode::Backspace));
    EXPECT_EQ(ui.GetText(input), "AB");

    ui.ProcessInput(KeyFrame(KeyCode::Delete));
    EXPECT_EQ(ui.GetText(input), "A");
}

std::optional<OverlayShapedLine> ThaiInputMetrics(
    std::string_view text, const OverlayTextStyle&) {
    if (text.find("ก") == std::string_view::npos) return std::nullopt;
    OverlayShapedLine result;
    for (size_t start = 0; start < text.size();) {
        const auto rest = text.substr(start);
        const bool stacked = rest.starts_with("ก้");
        const bool base = rest.starts_with("ก");
        const size_t length = stacked ? std::string_view("ก้").size()
            : base ? std::string_view("ก").size() : 1;
        const float width = stacked ? 30.0f : base ? 18.0f : 10.0f;
        result.clusters.push_back(
            {start, start + length, result.advance, result.advance + width, false});
        result.advance += width;
        start += length;
    }
    return result;
}

void InstallThaiInputMetrics(UiContext& ui) {
    ui.SetTextMeasureCallbacks(
        [](std::string_view text, const OverlayTextStyle& style) {
            if (const auto shaped = ThaiInputMetrics(text, style)) {
                return Vec2(shaped->advance, 20.0f);
            }
            return Vec2(static_cast<float>(text.size()) * 10.0f, 20.0f);
        },
        [](const OverlayTextStyle&) { return 20.0f; },
        ThaiInputMetrics);
}

TEST(RetainedOverlayUiTest, ThaiInputHitSelectionClipboardAndErasureUseClusters) {
    UiContext ui;
    InstallThaiInputMetrics(ui);
    const NodeId node = ui.CreateInputField("Thai", "Aก้B");
    ui.SetLayout(node, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), node);
    ui.LayoutIfNeeded();
    const float left = ui.GetLayout(node)->content_box.min.x;
    const float y = ui.GetLayout(node)->content_box.min.y + 8;
    const auto click = [&](float x) {
        ui.ProcessInput(ClickFrame({left + x, y}, UiPointerEventType::Down));
        ui.ProcessInput(ClickFrame({left + x, y}, UiPointerEventType::Up));
    };
    const auto& input = std::get<InputFieldData>(ui.Tree().GetChecked(node).data);
    click(17.0f); // First half of visual cluster [10, 40].
    EXPECT_EQ(input.caret_byte_index, 1u);
    ui.ProcessInput(KeyFrame(KeyCode::Right));
    EXPECT_EQ(input.caret_byte_index, std::string_view("Aก้").size());
    const auto area = ui.GetTextInputArea();
    ASSERT_TRUE(area);
    EXPECT_FLOAT_EQ(area->cursor_offset, 40.0f);

    ui.ProcessInput(KeyFrame(KeyCode::Left, UiKeyEventType::Down, ToMask(InputModifier::Shift)));
    UiDrawList draw;
    ui.BuildDrawList(draw);
    EXPECT_TRUE(std::ranges::any_of(draw.Commands(), [&](const auto& command) {
        return command.type == UiDrawCommandType::Rect && command.source == node &&
               command.rect.min.x == left + 10.0f && command.rect.max.x == left + 40.0f;
    }));
    ui.ProcessInput(KeyFrame(KeyCode::C, UiKeyEventType::Down, ToMask(InputModifier::Control)));
    ui.ProcessInput(KeyFrame(KeyCode::Delete));
    EXPECT_EQ(ui.GetText(node), "AB");
    ui.ProcessInput(KeyFrame(KeyCode::V, UiKeyEventType::Down, ToMask(InputModifier::Control)));
    EXPECT_EQ(ui.GetText(node), "Aก้B");
    ui.ProcessInput(KeyFrame(KeyCode::Backspace));
    EXPECT_EQ(ui.GetText(node), "AB");

    ui.SetText(node, "Aก้B");
    click(32.0f);
    EXPECT_EQ(input.caret_byte_index, std::string_view("Aก้").size());
    ui.ProcessInput(KeyFrame(KeyCode::Left));
    ui.ProcessInput(KeyFrame(KeyCode::Delete));
    EXPECT_EQ(ui.GetText(node), "AB");
}

TEST(RetainedOverlayUiTest, ThaiImeCombiningMarkUsesComposedClusterGeometry) {
    UiContext ui;
    InstallThaiInputMetrics(ui);
    const NodeId node = ui.CreateInputField("Thai", "AกB");
    ui.SetLayout(node, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), node);
    ui.SetFocused(node);
    ui.ProcessInput(KeyFrame(KeyCode::Left));
    ui.ProcessInput(CompositionFrame(UiTextCompositionEventType::Update, "้"));
    EXPECT_EQ(ui.GetText(node), "AกB");
    const auto area = ui.GetTextInputArea();
    ASSERT_TRUE(area);
    EXPECT_FLOAT_EQ(area->cursor_offset, 40.0f);

    ui.ProcessInput(CompositionFrame(UiTextCompositionEventType::Commit, "้"));
    EXPECT_EQ(ui.GetText(node), "Aก้B");
    ui.ProcessInput(KeyFrame(KeyCode::Backspace));
    EXPECT_EQ(ui.GetText(node), "AB");
}

TEST(RetainedOverlayUiTest, InputFieldHomeEndAndArrowsStayInsideField) {
    UiContext ui;
    NodeId input = ui.CreateInputField("Name", "AB");
    ui.SetLayout(input, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    NodeId other = ui.CreateButton("Other");
    ui.SetLayout(other, FixedLayout(0, 40, 80, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), other);
    ui.LayoutIfNeeded();

    ui.ProcessInput(ClickFrame(Vec2(120, 8), UiPointerEventType::Down));
    EXPECT_EQ(ui.GetFocused(), input);

    ui.ProcessInput(KeyFrame(KeyCode::Home));
    ui.ProcessInput(TextFrame(">"));
    EXPECT_EQ(ui.GetText(input), ">AB");

    ui.ProcessInput(KeyFrame(KeyCode::End));
    ui.ProcessInput(TextFrame("<"));
    EXPECT_EQ(ui.GetText(input), ">AB<");

    ui.ProcessInput(KeyFrame(KeyCode::Left));
    EXPECT_EQ(ui.GetFocused(), input);
    ui.ProcessInput(KeyFrame(KeyCode::Right));
    EXPECT_EQ(ui.GetFocused(), input);
}

TEST(RetainedOverlayUiTest, InputFieldSelectionReplacesAndDeletesUtf8Text) {
    UiContext ui;
    NodeId input = ui.CreateInputField("Name", "A中B");
    ui.SetLayout(input, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    ui.LayoutIfNeeded();

    ui.ProcessInput(ClickFrame(Vec2(120, 8), UiPointerEventType::Down));
    ui.ProcessInput(KeyFrame(KeyCode::End));
    ui.ProcessInput(KeyFrame(
        KeyCode::Left, UiKeyEventType::Down, ToMask(InputModifier::Shift)));
    ui.ProcessInput(TextFrame("X"));
    EXPECT_EQ(ui.GetText(input), "A中X");

    ui.ProcessInput(KeyFrame(
        KeyCode::Left, UiKeyEventType::Down, ToMask(InputModifier::Shift)));
    ui.ProcessInput(KeyFrame(
        KeyCode::Left, UiKeyEventType::Down, ToMask(InputModifier::Shift)));
    ui.ProcessInput(KeyFrame(KeyCode::Backspace));
    EXPECT_EQ(ui.GetText(input), "A");
}

TEST(RetainedOverlayUiTest, InputFieldClipboardShortcutsUseFallbackClipboard) {
    UiContext ui;
    NodeId input = ui.CreateInputField("Name", "A中B");
    ui.SetLayout(input, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    ui.LayoutIfNeeded();

    const InputModifierMask control = ToMask(InputModifier::Control);
    ui.ProcessInput(ClickFrame(Vec2(120, 8), UiPointerEventType::Down));
    ui.ProcessInput(KeyFrame(KeyCode::End));
    ui.ProcessInput(KeyFrame(
        KeyCode::Left, UiKeyEventType::Down,
        ToMask(InputModifier::Shift)));
    ui.ProcessInput(KeyFrame(KeyCode::C, UiKeyEventType::Down, control));
    ui.ProcessInput(KeyFrame(KeyCode::Right));
    ui.ProcessInput(KeyFrame(KeyCode::V, UiKeyEventType::Down, control));
    EXPECT_EQ(ui.GetText(input), "A中BB");

    ui.ProcessInput(KeyFrame(KeyCode::A, UiKeyEventType::Down, control));
    ui.ProcessInput(KeyFrame(KeyCode::X, UiKeyEventType::Down, control));
    EXPECT_EQ(ui.GetText(input), "");

    ui.ProcessInput(KeyFrame(KeyCode::V, UiKeyEventType::Down, control));
    EXPECT_EQ(ui.GetText(input), "A中BB");
}

TEST(RetainedOverlayUiTest, InputFieldEmptyFallbackPastePreservesSelection) {
    UiContext ui;
    const NodeId input = ui.CreateInputField("Name", "A中B");
    ui.SetLayout(input, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    ui.SetFocused(input);
    const auto control = ToMask(InputModifier::Control);
    ui.ProcessInput(KeyFrame(KeyCode::A, UiKeyEventType::Down, control));
    ui.ProcessInput(KeyFrame(KeyCode::V, UiKeyEventType::Down, control));
    EXPECT_EQ(ui.GetText(input), "A中B");
    // A later insertion must still replace the original selected text.
    ui.ProcessInput(TextFrame("Cloud"));
    EXPECT_EQ(ui.GetText(input), "Cloud");
}

TEST(RetainedOverlayUiTest, EmptyPlatformPastePreservesBindingThenPastesUtf8) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("name", std::string("Original"));
    ui.SetViewModel(&view_model);
    std::string clipboard;
    ui.SetClipboardCallbacks(
        [&]() { return clipboard; },
        [&](std::string_view text) { clipboard = text; });
    const NodeId input = ui.CreateInputField("Name");
    ui.SetLayout(input, FixedLayout(0, 0, 360, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    ui.AddBinding(BindingDesc{
        .node = input, .property = UiProperty::Text, .path = "name",
        .mode = BindingMode::TwoWay});
    ui.Update(0.0f);
    ui.SetFocused(input);
    const auto version = view_model.GetVersion("name");
    const auto control = ToMask(InputModifier::Control);
    ui.ProcessInput(KeyFrame(KeyCode::A, UiKeyEventType::Down, control));
    ui.ProcessInput(KeyFrame(KeyCode::V, UiKeyEventType::Down, control));
    EXPECT_EQ(ui.GetText(input), "Original");
    EXPECT_EQ(view_model.GetVersion("name"), version);

    // Include Chinese, spaces and a supplementary Unicode character as used
    // by imported scene paths and user-defined cloud names.
    clipboard = "D:/云作品/Cloud ";
    clipboard += "\xF0\x9F\x8C\xB8";
    clipboard += ".cloudscene";
    const std::string expected = clipboard;
    ui.ProcessInput(KeyFrame(KeyCode::V, UiKeyEventType::Down, control));
    EXPECT_EQ(ui.GetText(input), expected);
    VariantValue value;
    ASSERT_TRUE(view_model.GetValue("name", value));
    EXPECT_EQ(std::get<std::string>(value), expected);
    ui.ProcessInput(KeyFrame(KeyCode::A, UiKeyEventType::Down, control));
    ui.ProcessInput(KeyFrame(KeyCode::C, UiKeyEventType::Down, control));
    EXPECT_EQ(clipboard, expected);
}

TEST(RetainedOverlayUiTest, InputFieldClipboardCallbacksUpdateBinding) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("profile.name", std::string("A"));
    ui.SetViewModel(&view_model);

    std::string clipboard = "中X";
    ui.SetClipboardCallbacks(
        [&clipboard]() { return clipboard; },
        [&clipboard](std::string_view text) {
            clipboard = std::string(text);
        });

    NodeId input = ui.CreateInputField("Name");
    ui.SetLayout(input, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    ui.AddBinding(BindingDesc{
        .node = input,
        .property = UiProperty::Text,
        .path = "profile.name",
        .mode = BindingMode::TwoWay,
    });
    ui.Update(0.0f);

    const InputModifierMask super = ToMask(InputModifier::Super);
    ui.ProcessInput(ClickFrame(Vec2(8, 8), UiPointerEventType::Down));
    ui.ProcessInput(KeyFrame(KeyCode::V, UiKeyEventType::Down, super));
    EXPECT_EQ(ui.GetText(input), "A中X");

    VariantValue value;
    ASSERT_TRUE(view_model.GetValue("profile.name", value));
    ASSERT_TRUE(std::holds_alternative<std::string>(value));
    EXPECT_EQ(std::get<std::string>(value), "A中X");

    ui.ProcessInput(KeyFrame(KeyCode::A, UiKeyEventType::Down, super));
    ui.ProcessInput(KeyFrame(KeyCode::C, UiKeyEventType::Down, super));
    EXPECT_EQ(clipboard, "A中X");

    ui.ProcessInput(KeyFrame(KeyCode::X, UiKeyEventType::Down, super));
    EXPECT_EQ(ui.GetText(input), "");
    ASSERT_TRUE(view_model.GetValue("profile.name", value));
    ASSERT_TRUE(std::holds_alternative<std::string>(value));
    EXPECT_EQ(std::get<std::string>(value), "");
}

TEST(RetainedOverlayUiTest, InputFieldArrowWithoutShiftCollapsesSelection) {
    UiContext ui;
    NodeId input = ui.CreateInputField("Name", "ABC");
    ui.SetLayout(input, FixedLayout(0, 0, 180, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    ui.LayoutIfNeeded();

    ui.ProcessInput(ClickFrame(Vec2(120, 8), UiPointerEventType::Down));
    ui.ProcessInput(KeyFrame(KeyCode::End));
    ui.ProcessInput(KeyFrame(
        KeyCode::Left, UiKeyEventType::Down, ToMask(InputModifier::Shift)));
    ui.ProcessInput(KeyFrame(KeyCode::Left));
    ui.ProcessInput(TextFrame("X"));

    EXPECT_EQ(ui.GetText(input), "ABXC");
}

TEST(RetainedOverlayUiTest, InputFieldOnCommitBindingWaitsForEnter) {
    UiContext ui;
    FakeViewModel view_model;
    view_model.SetValue("profile.name", std::string("A"));
    ui.SetViewModel(&view_model);

    NodeId input = ui.CreateInputField("Name");
    ui.SetLayout(input, FixedLayout(0, 0, 140, 28));
    ui.Tree().AddChild(ui.Tree().GetRoot(), input);
    ui.AddBinding(BindingDesc{
        .node = input,
        .property = UiProperty::Text,
        .path = "profile.name",
        .mode = BindingMode::TwoWay,
        .update_source_trigger = BindingUpdateSourceTrigger::OnCommit,
    });
    ui.Update(0.0f);

    ui.ProcessInput(ClickFrame(Vec2(8, 8), UiPointerEventType::Down));
    ui.ProcessInput(TextFrame("B"));

    VariantValue value;
    ASSERT_TRUE(view_model.GetValue("profile.name", value));
    ASSERT_TRUE(std::holds_alternative<std::string>(value));
    EXPECT_EQ(std::get<std::string>(value), "A");
    EXPECT_EQ(ui.GetText(input), "AB");

    ui.ProcessInput(KeyFrame(KeyCode::Enter));
    ASSERT_TRUE(view_model.GetValue("profile.name", value));
    ASSERT_TRUE(std::holds_alternative<std::string>(value));
    EXPECT_EQ(std::get<std::string>(value), "AB");
}

}  // namespace
}  // namespace leisure
