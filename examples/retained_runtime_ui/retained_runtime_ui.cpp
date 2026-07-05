#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/logger.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/overlay_ui.h>
#include <leisure/ui/tool_ui.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace leisure;

namespace {

class ShowcaseViewModel final : public IViewModel {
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

    int64_t GetInt(std::string_view path, int64_t fallback = 0) const {
        VariantValue value;
        if (!GetValue(path, value)) {
            return fallback;
        }
        if (const auto* number = std::get_if<int64_t>(&value)) {
            return *number;
        }
        return fallback;
    }

    double GetDouble(std::string_view path, double fallback = 0.0) const {
        VariantValue value;
        if (!GetValue(path, value)) {
            return fallback;
        }
        if (const auto* number = std::get_if<double>(&value)) {
            return *number;
        }
        if (const auto* integer = std::get_if<int64_t>(&value)) {
            return static_cast<double>(*integer);
        }
        return fallback;
    }

    bool GetBool(std::string_view path, bool fallback = false) const {
        VariantValue value;
        if (!GetValue(path, value)) {
            return fallback;
        }
        if (const auto* flag = std::get_if<bool>(&value)) {
            return *flag;
        }
        return fallback;
    }

private:
    std::unordered_map<std::string, VariantValue> values_;
    std::unordered_map<std::string, uint64_t> versions_;
};

struct ShowcaseNodes {
    NodeId dashboard;
    NodeId header_status;
    NodeId pulse_panel;
    NodeId open_modal_button;
    NodeId reset_button;
    NodeId toggle;
    NodeId slider;
    NodeId progress;
    NodeId input;
    NodeId image_preview;
    NodeId scroll;
    NodeId list;
    NodeId modal_scrim;
    NodeId modal_panel;
    NodeId modal_close_button;
    NodeId inspector_text;
    bool ready = false;
};

struct ShowcaseState {
    std::shared_ptr<ShowcaseViewModel> view_model =
        std::make_shared<ShowcaseViewModel>();
    ShowcaseNodes nodes;
    std::string screenshot_path;
    TextureHandle checkerboard_texture = INVALID_TEXTURE;
    bool show_inspector = true;
    bool show_layout_rects = true;
    bool show_debug_panel = true;
    bool auto_pulse = true;
    bool screenshot_requested = false;
    bool modal_open = false;
    float elapsed = 0.0f;
    uint32_t frame_count = 0;
    int auto_exit_frames = 0;
};

int ParseAutoExitFrames(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i] ? argv[i] : "");
        constexpr std::string_view kPrefix = "--auto-exit-frames=";
        if (arg == "--auto-exit-frames" && i + 1 < argc) {
            int value = 0;
            const std::string_view next(argv[++i] ? argv[i] : "");
            std::from_chars(next.data(), next.data() + next.size(), value);
            return std::max(0, value);
        }
        if (arg.starts_with(kPrefix)) {
            int value = 0;
            const std::string_view number = arg.substr(kPrefix.size());
            std::from_chars(number.data(), number.data() + number.size(), value);
            return std::max(0, value);
        }
    }
    return 0;
}

std::string ParseScreenshotPath(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i] ? argv[i] : "");
        constexpr std::string_view kPrefix = "--screenshot=";
        if (arg == "--screenshot" && i + 1 < argc) {
            return std::string(argv[++i] ? argv[i] : "");
        }
        if (arg.starts_with(kPrefix)) {
            return std::string(arg.substr(kPrefix.size()));
        }
    }
    return {};
}

UiEdges Edges(float all) {
    return {all, all, all, all};
}

UiEdges Edges(float horizontal, float vertical) {
    return {horizontal, vertical, horizontal, vertical};
}

UIColor Color(float r, float g, float b, float a = 1.0f) {
    return {r, g, b, a};
}

UiStyle TextStyle(float height, float font_size, UIColor color) {
    UiStyle style;
    style.layout.width = UiLength::Stretch();
    style.layout.height = UiLength::Px(height);
    style.font_size = font_size;
    style.text_color = color;
    return style;
}

UiStyle PanelStyle(float width, float height) {
    UiStyle style;
    style.layout.mode = LayoutMode::Vertical;
    style.layout.width = UiLength::Px(width);
    style.layout.height = UiLength::Px(height);
    style.layout.padding = Edges(18.0f, 14.0f);
    style.layout.gap = 8.0f;
    style.background_color = Color(0.035f, 0.045f, 0.055f, 0.92f);
    style.border_color = Color(0.38f, 0.78f, 0.95f, 0.32f);
    style.border_width = 1.0f;
    style.border_radius = 7.0f;
    return style;
}

UiStyle ButtonStyle(float height, UIColor background) {
    UiStyle style;
    style.layout.width = UiLength::Stretch();
    style.layout.height = UiLength::Px(height);
    style.layout.padding = Edges(12.0f, 7.0f);
    style.background_color = background;
    style.border_color = Color(0.76f, 0.92f, 1.0f, 0.32f);
    style.border_width = 1.0f;
    style.border_radius = 5.0f;
    style.font_size = 16.0f;
    style.text_color = Color(0.95f, 0.99f, 1.0f);
    style.text_align = TextAlign::Center;
    return style;
}

UiStyle FieldStyle(float height) {
    UiStyle style;
    style.layout.width = UiLength::Stretch();
    style.layout.height = UiLength::Px(height);
    style.layout.padding = Edges(12.0f, 7.0f);
    style.background_color = Color(0.07f, 0.075f, 0.08f, 0.96f);
    style.border_color = Color(0.52f, 0.70f, 0.82f, 0.34f);
    style.border_width = 1.0f;
    style.border_radius = 5.0f;
    style.font_size = 16.0f;
    style.text_color = Color(0.90f, 0.96f, 1.0f);
    return style;
}

UiStyle WithWidth(UiStyle style, float width) {
    style.layout.width = UiLength::Px(width);
    return style;
}

NodeId AddText(UiContext& ui, NodeId parent, std::string name,
               std::string text, const UiStyle& style) {
    NodeId node = ui.CreateText(std::move(name), std::move(text));
    ui.SetStyle(node, style);
    ui.Tree().AddChild(parent, node);
    return node;
}

NodeId AddButton(UiContext& ui, NodeId parent, std::string name,
                 std::string label, std::string command,
                 const UiStyle& style) {
    NodeId node = ui.CreateButton(std::move(name), std::move(label));
    ui.SetStyle(node, style);
    ui.SetCommand(node, std::move(command));
    ui.SetTransitions(node, {
        UiTransitionDesc{
            .property = UiTransitionProperty::BackgroundColor,
            .duration = 0.12f,
            .ease = EaseType::OutQuad,
        },
        UiTransitionDesc{
            .property = UiTransitionProperty::Opacity,
            .duration = 0.10f,
            .ease = EaseType::OutQuad,
        },
    });
    ui.Tree().AddChild(parent, node);
    return node;
}

void AddButtonLabelStyle(UiContext& ui, NodeId button) {
    const UiNode& node = ui.Tree().GetChecked(button);
    float label_width = 220.0f;
    if (node.style.layout.width.unit == LengthUnit::Px) {
        label_width = std::max(1.0f, node.style.layout.width.value - 20.0f);
    }
    for (NodeId child : node.children) {
        UiStyle label_style =
            TextStyle(24.0f, 16.0f, Color(0.95f, 0.99f, 1.0f));
        label_style.layout.width = UiLength::Px(label_width);
        label_style.text_align = TextAlign::Center;
        ui.SetStyle(child, label_style);
    }
}

void AddStyleRules(UiContext& ui) {
    ui.ClearStyleRules();
    ui.AddStyleRule(UiStyleRule{
        .selector = UiStyleSelector{
            .type = WidgetType::Button,
            .required_states = UiStateFlags::Focused,
        },
        .patch = UiStylePatch{
            .border_color = Color(0.98f, 0.86f, 0.38f, 0.95f),
            .border_width = 2.0f,
        },
        .priority = 10,
    });
    ui.AddStyleRule(UiStyleRule{
        .selector = UiStyleSelector{
            .type = WidgetType::Slider,
            .required_states = UiStateFlags::Focused,
        },
        .patch = UiStylePatch{
            .border_color = Color(0.98f, 0.86f, 0.38f, 0.95f),
            .border_width = 2.0f,
        },
        .priority = 10,
    });
    ui.AddStyleRule(UiStyleRule{
        .selector = UiStyleSelector{
            .type = WidgetType::Toggle,
            .required_states = UiStateFlags::Checked,
        },
        .patch = UiStylePatch{
            .background_color = Color(0.14f, 0.45f, 0.30f, 0.96f),
            .border_color = Color(0.40f, 1.0f, 0.67f, 0.58f),
        },
        .priority = 6,
    });
}

void SetNodeBackground(UiContext& ui, NodeId node, UIColor color) {
    UiStyle style = ui.Tree().GetChecked(node).style;
    style.background_color = color;
    ui.SetStyle(node, style);
}

void OpenModal(UiContext& ui, ShowcaseState& state) {
    if (!ui.Tree().IsAlive(state.nodes.modal_scrim)) {
        return;
    }
    state.modal_open = true;
    ui.SetVisible(state.nodes.modal_scrim, true);
    if (ui.GetTopModal() != state.nodes.modal_scrim) {
        ui.PushModal(state.nodes.modal_scrim);
    }
    ui.SetFocused(state.nodes.modal_close_button);
    ui.StopAnimations(state.nodes.modal_panel);
    ui.StartTween(TweenDesc{
        .node = state.nodes.modal_panel,
        .property = AnimProperty::Opacity,
        .from = 0.0,
        .to = 1.0,
        .duration = 0.18f,
        .ease = EaseType::OutCubic,
    });
}

void CloseModal(UiContext& ui, ShowcaseState& state) {
    state.modal_open = false;
    if (ui.GetTopModal() == state.nodes.modal_scrim) {
        ui.PopModal(state.nodes.modal_scrim);
    }
    ui.SetVisible(state.nodes.modal_scrim, false);
}

void BuildShowcaseTree(UiContext& ui, ShowcaseState& state) {
    if (state.nodes.ready && ui.Tree().IsAlive(state.nodes.dashboard)) {
        return;
    }

    AddStyleRules(ui);
    ui.SetViewModel(state.view_model);
    state.view_model->SetValue("showcase.clicks", int64_t(0));
    state.view_model->SetValue("showcase.volume", 0.58);
    state.view_model->SetValue("showcase.enabled", true);
    state.view_model->SetValue("showcase.callsign", std::string("Operator Delta"));

    NodeId root = ui.Tree().GetRoot();
    NodeId dashboard_shell = ui.CreatePanel("RuntimeDashboardShell");
    UiStyle shell_style;
    shell_style.layout.mode = LayoutMode::Anchor;
    shell_style.layout.width = UiLength::Px(1120.0f);
    shell_style.layout.height = UiLength::Px(680.0f);
    shell_style.layout.anchor.min = Vec2(0.5f, 0.5f);
    shell_style.layout.anchor.max = Vec2(0.5f, 0.5f);
    shell_style.layout.anchor.pivot = Vec2(0.5f, 0.5f);
    ui.SetStyle(dashboard_shell, shell_style);
    ui.Tree().AddChild(root, dashboard_shell);

    state.nodes.dashboard = ui.CreatePanel("RuntimeDashboard");
    UiStyle dashboard_style = PanelStyle(1120.0f, 680.0f);
    dashboard_style.layout.width = UiLength::Px(1120.0f);
    dashboard_style.layout.height = UiLength::Px(680.0f);
    dashboard_style.background_color = Color(0.025f, 0.035f, 0.043f, 0.90f);
    ui.SetStyle(state.nodes.dashboard, dashboard_style);
    ui.Tree().AddChild(dashboard_shell, state.nodes.dashboard);

    AddText(
        ui, state.nodes.dashboard, "Title",
        "Retained Runtime UI Showcase",
        WithWidth(TextStyle(34.0f, 28.0f, Color(0.94f, 0.98f, 1.0f)),
                  1084.0f));
    state.nodes.header_status =
        AddText(ui, state.nodes.dashboard, "HeaderStatus", "",
                WithWidth(TextStyle(26.0f, 16.0f, Color(0.62f, 0.78f, 0.90f)),
                          1084.0f));
    ui.AddBinding(BindingDesc{
        .node = state.nodes.header_status,
        .property = UiProperty::Text,
        .path = "showcase.clicks",
        .format = "Bound command counter: {} clicks. Tab/Shift+Tab and arrow keys move focus.",
    });

    NodeId body = ui.CreatePanel("Body");
    UiStyle body_style;
    body_style.layout.mode = LayoutMode::Horizontal;
    body_style.layout.width = UiLength::Px(1084.0f);
    body_style.layout.height = UiLength::Px(532.0f);
    body_style.layout.gap = 12.0f;
    body_style.background_color = Color(0.0f, 0.0f, 0.0f, 0.0f);
    ui.SetStyle(body, body_style);
    ui.Tree().AddChild(state.nodes.dashboard, body);

    NodeId controls = ui.CreatePanel("ControlsColumn");
    UiStyle controls_style = PanelStyle(420.0f, 532.0f);
    controls_style.layout.width = UiLength::Px(420.0f);
    controls_style.layout.height = UiLength::Px(532.0f);
    controls_style.background_color = Color(0.055f, 0.062f, 0.068f, 0.72f);
    ui.SetStyle(controls, controls_style);
    ui.Tree().AddChild(body, controls);

    AddText(
        ui, controls, "ControlsTitle", "Controls and data binding",
        WithWidth(TextStyle(28.0f, 18.0f, Color(0.90f, 0.96f, 1.0f)),
                  384.0f));

    state.nodes.pulse_panel = ui.CreatePanel("PulsePanel");
    UiStyle pulse_style;
    pulse_style.layout.mode = LayoutMode::Vertical;
    pulse_style.layout.width = UiLength::Px(384.0f);
    pulse_style.layout.height = UiLength::Px(50.0f);
    pulse_style.layout.padding = Edges(12.0f, 7.0f);
    pulse_style.background_color = Color(0.09f, 0.20f, 0.28f, 0.86f);
    pulse_style.border_color = Color(0.35f, 0.78f, 1.0f, 0.34f);
    pulse_style.border_width = 1.0f;
    pulse_style.border_radius = 5.0f;
    ui.SetStyle(state.nodes.pulse_panel, pulse_style);
    ui.Tree().AddChild(controls, state.nodes.pulse_panel);
    AddText(
        ui, state.nodes.pulse_panel, "PulseText",
        "Tweened background pulse target.",
        WithWidth(TextStyle(24.0f, 15.0f, Color(0.82f, 0.94f, 1.0f)),
                  360.0f));

    if (state.checkerboard_texture != INVALID_TEXTURE) {
        state.nodes.image_preview =
            ui.CreateImage("CheckerboardImagePreview",
                           state.checkerboard_texture);
        UiStyle image_style;
        image_style.layout.width = UiLength::Px(384.0f);
        image_style.layout.height = UiLength::Px(44.0f);
        image_style.background_color = Color(0.020f, 0.026f, 0.030f, 0.95f);
        image_style.border_color = Color(0.32f, 0.58f, 0.78f, 0.32f);
        image_style.border_width = 1.0f;
        image_style.border_radius = 5.0f;
        image_style.tint_color = Color(0.92f, 0.98f, 1.0f, 1.0f);
        ui.SetStyle(state.nodes.image_preview, image_style);
        ui.SetImageScaleMode(state.nodes.image_preview, ImageScaleMode::Cover);
        ui.SetImageSourceSize(state.nodes.image_preview, Vec2(128.0f, 128.0f));
        ui.Tree().AddChild(controls, state.nodes.image_preview);
    }

    state.nodes.open_modal_button = AddButton(
        ui, controls, "OpenModalButton", "Open retained modal",
        "showcase.open_modal",
        WithWidth(ButtonStyle(38.0f, Color(0.10f, 0.28f, 0.35f, 0.94f)),
                  384.0f));
    AddButtonLabelStyle(ui, state.nodes.open_modal_button);
    state.nodes.reset_button = AddButton(
        ui, controls, "ResetButton", "Reset counter and pulse",
        "showcase.reset",
        WithWidth(ButtonStyle(38.0f, Color(0.18f, 0.16f, 0.32f, 0.94f)),
                  384.0f));
    AddButtonLabelStyle(ui, state.nodes.reset_button);

    AddText(
        ui, controls, "SettingsTitle", "Two-way widgets",
        WithWidth(TextStyle(24.0f, 17.0f, Color(0.78f, 0.90f, 1.0f)),
                  384.0f));
    state.nodes.toggle = ui.CreateToggle("RetainedToggle", true);
    ui.SetStyle(state.nodes.toggle, WithWidth(FieldStyle(36.0f), 384.0f));
    ui.SetCommand(state.nodes.toggle, "showcase.toggle");
    ui.Tree().AddChild(controls, state.nodes.toggle);
    ui.AddBinding(BindingDesc{
        .node = state.nodes.toggle,
        .property = UiProperty::Checked,
        .path = "showcase.enabled",
        .mode = BindingMode::TwoWay,
    });

    state.nodes.slider = ui.CreateSlider("VolumeSlider", 0.58f, 0.0f, 1.0f);
    ui.SetStyle(state.nodes.slider, WithWidth(FieldStyle(36.0f), 384.0f));
    ui.Tree().AddChild(controls, state.nodes.slider);
    ui.AddBinding(BindingDesc{
        .node = state.nodes.slider,
        .property = UiProperty::Value,
        .path = "showcase.volume",
        .mode = BindingMode::TwoWay,
    });

    state.nodes.progress =
        ui.CreateProgressBar("VolumeProgress", 0.58f, 0.0f, 1.0f);
    UiStyle progress_style = FieldStyle(22.0f);
    progress_style.layout.width = UiLength::Px(384.0f);
    progress_style.layout.padding = Edges(2.0f);
    progress_style.background_color = Color(0.025f, 0.035f, 0.040f, 0.94f);
    progress_style.tint_color = Color(0.30f, 0.82f, 0.52f, 1.0f);
    ui.SetStyle(state.nodes.progress, progress_style);
    ui.Tree().AddChild(controls, state.nodes.progress);
    ui.AddBinding(BindingDesc{
        .node = state.nodes.progress,
        .property = UiProperty::Value,
        .path = "showcase.volume",
    });

    state.nodes.input = ui.CreateInputField("CallsignInput", "Operator Delta");
    ui.SetStyle(state.nodes.input, WithWidth(FieldStyle(36.0f), 384.0f));
    ui.Tree().AddChild(controls, state.nodes.input);
    ui.AddBinding(BindingDesc{
        .node = state.nodes.input,
        .property = UiProperty::Text,
        .path = "showcase.callsign",
        .mode = BindingMode::TwoWay,
    });

    AddText(
        ui, controls, "InputNote",
        "Input keeps focus, caret, selection and binding.",
        WithWidth(TextStyle(34.0f, 15.0f, Color(0.62f, 0.74f, 0.82f)),
                  384.0f));

    NodeId list_panel = ui.CreatePanel("ListColumn");
    UiStyle list_panel_style = PanelStyle(652.0f, 532.0f);
    list_panel_style.layout.width = UiLength::Px(652.0f);
    list_panel_style.layout.height = UiLength::Px(532.0f);
    list_panel_style.background_color = Color(0.045f, 0.052f, 0.058f, 0.72f);
    ui.SetStyle(list_panel, list_panel_style);
    ui.Tree().AddChild(body, list_panel);

    AddText(
        ui, list_panel, "ListTitle", "Virtualized ScrollView + ListView",
        WithWidth(TextStyle(28.0f, 18.0f, Color(0.90f, 0.96f, 1.0f)),
                  616.0f));
    AddText(
        ui, list_panel, "ListHint",
        "The inspector can visualize visible range, pooled items and navigation links.",
        WithWidth(TextStyle(40.0f, 15.0f, Color(0.62f, 0.74f, 0.82f)),
                  616.0f));

    state.nodes.scroll = ui.CreateScrollView("VirtualizedScroll");
    UiStyle scroll_style;
    scroll_style.layout.width = UiLength::Px(616.0f);
    scroll_style.layout.height = UiLength::Px(424.0f);
    scroll_style.background_color = Color(0.018f, 0.022f, 0.026f, 0.86f);
    scroll_style.border_color = Color(0.40f, 0.72f, 0.96f, 0.26f);
    scroll_style.border_width = 1.0f;
    scroll_style.border_radius = 5.0f;
    ui.SetStyle(state.nodes.scroll, scroll_style);
    ui.Tree().AddChild(list_panel, state.nodes.scroll);

    state.nodes.list = ui.CreateListView("RuntimeList", 96, 36.0f);
    UiStyle list_style;
    list_style.layout.width = UiLength::Px(614.0f);
    ui.SetStyle(state.nodes.list, list_style);
    std::vector<float> item_heights;
    item_heights.reserve(96);
    for (uint32_t i = 0; i < 96; ++i) {
        item_heights.push_back((i % 5 == 0) ? 48.0f : 34.0f);
    }
    ui.SetListViewItemHeights(state.nodes.list, std::move(item_heights));
    UiContext* runtime_ui = &ui;
    ui.SetListViewBindCallback(
        state.nodes.list,
        [runtime_ui](NodeId item, uint32_t index) {
            runtime_ui->SetText(
                item, "Retained row " + std::to_string(index) +
                          ((index % 5 == 0) ? "  - variable height" : ""));
            UiStyle style = runtime_ui->Tree().GetChecked(item).style;
            style.layout.width = UiLength::Px(614.0f);
            style.layout.height =
                UiLength::Px((index % 5 == 0) ? 48.0f : 34.0f);
            style.layout.padding = Edges(12.0f, 6.0f);
            style.background_color = (index % 2 == 0) ?
                Color(0.075f, 0.086f, 0.094f, 0.92f) :
                Color(0.052f, 0.062f, 0.070f, 0.92f);
            style.border_color = Color(0.28f, 0.50f, 0.66f, 0.18f);
            style.border_width = 1.0f;
            style.font_size = 15.0f;
            style.text_color = Color(0.84f, 0.93f, 0.98f);
            runtime_ui->SetStyle(item, style);
        });
    ui.Tree().AddChild(state.nodes.scroll, state.nodes.list);

    state.nodes.inspector_text =
        AddText(ui, state.nodes.dashboard, "StatsFooter", "",
                WithWidth(TextStyle(24.0f, 14.0f, Color(0.58f, 0.72f, 0.84f)),
                          1084.0f));

    state.nodes.modal_scrim = ui.CreatePanel("ModalScrim");
    UiStyle scrim_style;
    scrim_style.layout.width = UiLength::Stretch();
    scrim_style.layout.height = UiLength::Stretch();
    scrim_style.layout.anchor.min = Vec2(0.0f, 0.0f);
    scrim_style.layout.anchor.max = Vec2(1.0f, 1.0f);
    scrim_style.layout.anchor.offset_min = Vec2(0.0f, 0.0f);
    scrim_style.layout.anchor.offset_max = Vec2(0.0f, 0.0f);
    scrim_style.background_color = Color(0.0f, 0.0f, 0.0f, 0.52f);
    ui.SetStyle(state.nodes.modal_scrim, scrim_style);
    ui.SetVisible(state.nodes.modal_scrim, false);
    ui.Tree().AddChild(root, state.nodes.modal_scrim);

    NodeId modal_shell = ui.CreatePanel("ModalShell");
    UiStyle modal_shell_style;
    modal_shell_style.layout.mode = LayoutMode::Anchor;
    modal_shell_style.layout.width = UiLength::Px(420.0f);
    modal_shell_style.layout.height = UiLength::Px(228.0f);
    modal_shell_style.layout.anchor.min = Vec2(0.5f, 0.5f);
    modal_shell_style.layout.anchor.max = Vec2(0.5f, 0.5f);
    modal_shell_style.layout.anchor.pivot = Vec2(0.5f, 0.5f);
    modal_shell_style.opacity = 0.0f;
    ui.SetStyle(modal_shell, modal_shell_style);
    ui.Tree().AddChild(state.nodes.modal_scrim, modal_shell);

    state.nodes.modal_panel = ui.CreatePanel("ModalPanel");
    UiStyle modal_style = PanelStyle(420.0f, 228.0f);
    modal_style.layout.width = UiLength::Px(420.0f);
    modal_style.layout.height = UiLength::Px(228.0f);
    modal_style.background_color = Color(0.075f, 0.080f, 0.088f, 0.98f);
    ui.SetStyle(state.nodes.modal_panel, modal_style);
    ui.Tree().AddChild(modal_shell, state.nodes.modal_panel);
    AddText(
        ui, state.nodes.modal_panel, "ModalTitle", "Modal focus trap",
        WithWidth(TextStyle(32.0f, 22.0f, Color(0.97f, 0.96f, 0.86f)),
                  384.0f));
    AddText(
        ui, state.nodes.modal_panel, "ModalBody",
        "Tab and arrow navigation stay inside this subtree while it is open. Escape closes the modal stack.",
        WithWidth(TextStyle(72.0f, 16.0f, Color(0.78f, 0.86f, 0.90f)),
                  384.0f));
    state.nodes.modal_close_button = AddButton(
        ui, state.nodes.modal_panel, "CloseModalButton", "Close modal",
        "showcase.close_modal",
        WithWidth(ButtonStyle(40.0f, Color(0.24f, 0.18f, 0.13f, 0.95f)),
                  384.0f));
    AddButtonLabelStyle(ui, state.nodes.modal_close_button);

    NavigationConfig modal_button_nav;
    modal_button_nav.mode = NavigationMode::Explicit;
    modal_button_nav.next = state.nodes.reset_button;
    modal_button_nav.right = state.nodes.reset_button;
    ui.SetNavigation(state.nodes.open_modal_button, modal_button_nav);

    NavigationConfig reset_nav;
    reset_nav.mode = NavigationMode::Explicit;
    reset_nav.previous = state.nodes.open_modal_button;
    reset_nav.left = state.nodes.open_modal_button;
    reset_nav.down = state.nodes.toggle;
    ui.SetNavigation(state.nodes.reset_button, reset_nav);

    NavigationConfig close_nav;
    close_nav.mode = NavigationMode::Explicit;
    close_nav.next = state.nodes.modal_close_button;
    close_nav.previous = state.nodes.modal_close_button;
    close_nav.up = state.nodes.modal_close_button;
    close_nav.down = state.nodes.modal_close_button;
    ui.SetNavigation(state.nodes.modal_close_button, close_nav);

    ui.Commands().Register(
        "showcase.open_modal",
        [&state](const CommandContext& context) {
            if (context.ui) {
                OpenModal(*context.ui, state);
            }
        });
    ui.Commands().Register(
        "showcase.close_modal",
        [&state](const CommandContext& context) {
            if (context.ui) {
                CloseModal(*context.ui, state);
            }
        });
    ui.Commands().Register(
        "showcase.reset",
        [&state](const CommandContext& context) {
            const int64_t next =
                state.view_model->GetInt("showcase.clicks") + 1;
            state.view_model->SetValue("showcase.clicks", next);
            if (context.ui && context.ui->Tree().IsAlive(state.nodes.pulse_panel)) {
                context.ui->StopAnimations(state.nodes.pulse_panel);
                context.ui->StartTween(TweenDesc{
                    .node = state.nodes.pulse_panel,
                    .property = AnimProperty::BackgroundColor,
                    .from = Color(0.18f, 0.30f, 0.48f, 0.92f),
                    .to = Color(0.09f, 0.20f, 0.28f, 0.86f),
                    .duration = 0.45f,
                    .ease = EaseType::OutCubic,
                });
            }
        });
    ui.Commands().Register(
        "showcase.toggle",
        [&state](const CommandContext&) {
            const int64_t next =
                state.view_model->GetInt("showcase.clicks") + 1;
            state.view_model->SetValue("showcase.clicks", next);
        });

    ui.SetFocused(state.nodes.open_modal_button);
    state.nodes.ready = true;
}

void UpdateShowcase(UiContext& ui, ShowcaseState& state, float dt) {
    state.elapsed += dt;
    if (state.modal_open && ui.Tree().IsAlive(state.nodes.modal_scrim) &&
        ui.GetTopModal() != state.nodes.modal_scrim) {
        state.modal_open = false;
        ui.SetVisible(state.nodes.modal_scrim, false);
    }

    if (state.auto_pulse && ui.Tree().IsAlive(state.nodes.pulse_panel)) {
        const float t = 0.5f + 0.5f * std::sin(state.elapsed * 2.2f);
        SetNodeBackground(
            ui, state.nodes.pulse_panel,
            Color(0.08f + 0.08f * t, 0.18f + 0.08f * t,
                  0.28f + 0.12f * t, 0.88f));
    }

    if (ui.Tree().IsAlive(state.nodes.inspector_text)) {
        const UiStats& stats = ui.GetStats();
        const double volume = state.view_model->GetDouble("showcase.volume", 0.0);
        const bool enabled = state.view_model->GetBool("showcase.enabled", false);
        ui.SetText(
            state.nodes.inspector_text,
            "Stats: nodes " + std::to_string(stats.node_count) +
                ", visible " + std::to_string(stats.visible_node_count) +
                ", slider " + std::to_string(static_cast<int>(volume * 100.0)) +
                "%, toggle " + (enabled ? "on" : "off"));
    }
}

void DrawInspectorOverlay(UiContext& ui, UiDrawList& out,
                          const ShowcaseState& state) {
    if (!state.show_inspector) {
        return;
    }
    UiInspector inspector;
    UiInspectorOverlayOptions options;
    options.position = Vec2(18.0f, 18.0f);
    options.size = Vec2(470.0f, 390.0f);
    options.show_layout_rects = state.show_layout_rects;
    options.show_dirty = true;
    options.show_tree = true;
    inspector.DrawOverlay(ui, out, options);
}

}  // namespace

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);
    LOG_INFO("=== Retained Runtime UI Showcase ===");

    ShowcaseState state;
    state.auto_exit_frames = ParseAutoExitFrames(argc, argv);
    state.screenshot_path = ParseScreenshotPath(argc, argv);
    if (!state.screenshot_path.empty() && state.auto_exit_frames == 0) {
        state.auto_exit_frames = 6;
    }
    if (!state.screenshot_path.empty()) {
        state.show_inspector = false;
        state.show_debug_panel = false;
    }

    EngineConfig config;
    config.window_title = "Leisure Engine - Retained Runtime UI";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_tool_ui = state.screenshot_path.empty();
    config.enable_overlay_ui = true;
    config.shader_directory =
        (leisure::examples::ExecutableDir(argv[0]) / "shaders").string();

    Engine engine;
    if (!engine.Initialize(config)) {
        LOG_ERROR("Failed to initialize engine");
        return -1;
    }
    if (auto* assets = engine.GetRenderAssets()) {
        const std::string checkerboard_path =
            leisure::examples::AssetPath(
                argv[0], "primitives", "checkerboard.png");
        state.checkerboard_texture = assets->LoadTexture(checkerboard_path);
        if (state.checkerboard_texture == INVALID_TEXTURE) {
            LOG_WARN("Retained UI image preview texture failed to load: {}",
                     checkerboard_path);
        }
    }
    if (OverlayUI* overlay = engine.GetOverlayUI()) {
        overlay->SetRetainedDrawCallback(
            [&state](UiContext& ui, UiDrawList& out) {
                DrawInspectorOverlay(ui, out, state);
            });
    }

    Scene* scene = engine.GetScene();
    IWindow* window = engine.GetWindow();
    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 0.0f, 5.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    Camera camera(camera_config);
    camera.LookAt(Vec3(0.0f));

    engine.SetUpdateCallback([&](float delta_time) {
        const int width = window ? std::max(1, window->GetWidth()) : 1280;
        const int height = window ? std::max(1, window->GetHeight()) : 720;
        camera.SetAspectRatio(static_cast<float>(width) / static_cast<float>(height));
        if (scene) {
            scene->SetRenderView(camera, state.elapsed);
        }
        state.elapsed += delta_time;
        ++state.frame_count;
        if (!state.screenshot_path.empty() && !state.screenshot_requested &&
            state.frame_count >= 2) {
            engine.RequestScreenshot(state.screenshot_path);
            state.screenshot_requested = true;
        }
        if (state.auto_exit_frames > 0 &&
            state.frame_count >= static_cast<uint32_t>(state.auto_exit_frames)) {
            engine.RequestShutdown();
        }
    });

    engine.SetToolUICallback([&](ToolUI& ui) {
        ui.SetNextWindowPosition(24.0f, 360.0f, ToolUICondition::FirstUse);
        ui.SetNextWindowSize(330.0f, 230.0f, ToolUICondition::FirstUse);
        if (ui.BeginWindow("Retained Runtime UI")) {
            ui.Checkbox("Inspector overlay", &state.show_inspector);
            ui.Checkbox("Layout rectangles", &state.show_layout_rects);
            ui.Checkbox("Debug panel", &state.show_debug_panel);
            ui.Checkbox("Auto pulse", &state.auto_pulse);
            if (ui.Button("Open modal")) {
                UiContext& runtime_ui = engine.GetOverlayUI()->Retained();
                OpenModal(runtime_ui, state);
            }
            ui.TextFormat(
                "Frames: %u  Auto exit: %d",
                state.frame_count, state.auto_exit_frames);
            if (!state.screenshot_path.empty()) {
                ui.TextFormat("Screenshot: %s", state.screenshot_path.c_str());
            }
        }
        ui.EndWindow();
    });

    engine.SetOverlayUICallback(
        [&](OverlayUI& overlay, const RenderFrameData&) {
            UiContext& ui = overlay.Retained();
            BuildShowcaseTree(ui, state);
            UpdateShowcase(ui, state, 0.0f);

            if (state.show_debug_panel) {
                OverlayPanelStyle panel;
                panel.background = Color(0.02f, 0.025f, 0.03f, 0.72f);
                panel.border = Color(0.65f, 0.86f, 1.0f, 0.20f);
                panel.radius = 6.0f;
                UIRect rect{Vec2(24.0f, 584.0f), Vec2(560.0f, 690.0f)};
                overlay.Panel(rect, panel);
                OverlayLabelStyle label;
                label.text.size = 15.0f;
                label.text.color = Color(0.84f, 0.93f, 0.98f);
                label.padding = Vec2(16.0f, 9.0f);
                label.background = Color(0.0f, 0.0f, 0.0f, 0.0f);
                overlay.LabelWrapped(
                    rect,
                    "Retained tree is submitted through OverlayUI after the scene pass. "
                    "Use Tab/Shift+Tab, arrow keys, mouse wheel, slider drag and the modal button.",
                    label, UIAnchor::Center, 2.0f);
            }
        });

    engine.Run();
    return 0;
}
