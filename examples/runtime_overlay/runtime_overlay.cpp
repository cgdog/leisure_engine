#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/localization.h>
#include <leisure/core/logger.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/math/math.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/overlay_ui.h>
#include <leisure/ui/tool_ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace leisure;

namespace {

Material MakeMaterial(const Vec4& color) {
    Material material;
    material.SetVector4("baseColor", color);
    return material;
}

struct Actor {
    SceneNodeHandle node;
    std::string name;
    Vec3 base_position = Vec3(0.0f);
    Vec4 color = Vec4(1.0f);
    float phase = 0.0f;
    float health = 1.0f;
};

void RegisterRuntimeOverlayTranslations(Localization* localization) {
    if (!localization) return;
    using LT = LocalizedText;
    constexpr LT kEnglish[] = {
        {"runtime_overlay.language_window", "Runtime Overlay"},
        {"runtime_overlay.language", "Language"},
        {"runtime_overlay.description", "Overlay text uses engine localization."},
        {"runtime_overlay.layout_note", "Automatic layout: safe areas reserve HUD bands, flow rows wrap chips, and long labels wrap without fixed coordinates."},
        {"runtime_overlay.power", "POWER 84"},
        {"runtime_overlay.ammo", "AMMO 52"},
        {"runtime_overlay.parts", "PARTS 18"},
        {"runtime_overlay.clock", "DAY 03 - NIGHT IN 02:14"},
        {"runtime_overlay.wave", "WAVE 3 / 5"},
        {"runtime_overlay.warning", "LOW AMMO ON MORTAR LINE"},
        {"runtime_overlay.route", "INCOMING ROUTE"},
        {"actor.vanguard", "Vanguard"},
        {"actor.runner", "Runner"},
        {"actor.caster", "Caster"},
        {"actor.guardian", "Guardian"},
    };
    constexpr LT kChinese[] = {
        {"runtime_overlay.language_window", "运行时叠加层"},
        {"runtime_overlay.language", "语言"},
        {"runtime_overlay.description", "叠加层文字使用引擎本地化。"},
        {"runtime_overlay.layout_note", "自动布局：安全区域预留 HUD 条带，流式行会自动换行，长标签不再依赖固定坐标。"},
        {"runtime_overlay.power", "电力 84"},
        {"runtime_overlay.ammo", "弹药 52"},
        {"runtime_overlay.parts", "零件 18"},
        {"runtime_overlay.clock", "第 03 天 - 入夜 02:14"},
        {"runtime_overlay.wave", "第 3 / 5 波"},
        {"runtime_overlay.warning", "迫击炮线弹药不足"},
        {"runtime_overlay.route", "来袭路线"},
        {"actor.vanguard", "先锋"},
        {"actor.runner", "奔袭者"},
        {"actor.caster", "施术者"},
        {"actor.guardian", "守卫"},
    };
    localization->SetFallbackLanguage("en");
    localization->AddTranslations("en", kEnglish);
    localization->AddTranslations("zh-Hans", kChinese);
}

}  // namespace

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);
    LOG_INFO("=== Runtime Overlay UI Example ===");

    EngineConfig config;
    config.window_title = "Leisure Engine - Runtime Overlay UI";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_tool_ui = true;
    config.enable_overlay_ui = true;
    config.shader_directory =
        (leisure::examples::ExecutableDir(argv[0]) / "shaders").string();

    Engine engine;
    if (!engine.Initialize(config)) {
        LOG_ERROR("Failed to initialize engine");
        return -1;
    }
    RegisterRuntimeOverlayTranslations(engine.GetLocalization());

    RenderAssetManager* assets = engine.GetRenderAssets();
    Scene* scene = engine.GetScene();
    IWindow* window = engine.GetWindow();

    auto pipeline = assets->LoadMaterialPipeline(
        leisure::examples::ShaderPath(argv[0], "simple_color.vert.slang"),
        leisure::examples::ShaderPath(argv[0], "simple_color.frag.slang"));
    if (!pipeline) {
        LOG_ERROR("Failed to create simple color pipeline");
        return -1;
    }

    const MeshHandle sphere_handle = assets->CreateProceduralMesh("sphere");
    if (sphere_handle == INVALID_MESH) {
        LOG_ERROR("Failed to upload sphere mesh");
        return -1;
    }

    std::vector<Actor> actors;
    const Vec4 colors[] = {
        Vec4(0.90f, 0.20f, 0.15f, 1.0f),
        Vec4(0.20f, 0.55f, 0.95f, 1.0f),
        Vec4(0.20f, 0.80f, 0.35f, 1.0f),
        Vec4(0.95f, 0.70f, 0.20f, 1.0f),
    };
    const char* name_keys[] = {
        "actor.vanguard",
        "actor.runner",
        "actor.caster",
        "actor.guardian",
    };
    for (int i = 0; i < 4; ++i) {
        Actor actor;
        actor.name = name_keys[i];
        actor.color = colors[i];
        actor.phase = static_cast<float>(i) * HalfPi<float>();
        actor.base_position =
            Vec3(static_cast<float>(i) * 1.7f - 2.55f, 0.0f, 0.0f);
        SceneNode* node = scene->CreateNodeForSetup(actor.name);
        actor.node = node->GetHandle();
        node->SetMesh(sphere_handle);
        Material material = MakeMaterial(actor.color);
        material.SetPipeline(pipeline);
        node->SetMaterial(material);
        node->GetTransform().SetScale(Vec3(0.45f));
        actors.push_back(std::move(actor));
    }

    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 3.2f, 7.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    Camera camera(camera_config);
    camera.LookAt(Vec3(0.0f, 0.2f, 0.0f));

    float elapsed = 0.0f;
    int language_index = 0;
    constexpr std::array<std::string_view, 2> kLanguageNames = {
        "English",
        "中文",
    };
    constexpr std::array<std::string_view, 2> kLanguageCodes = {
        "en",
        "zh-Hans",
    };
    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        elapsed += delta_time;
        for (size_t i = 0; i < actors.size(); ++i) {
            Actor& actor = actors[i];
            const float wave = std::sin(elapsed * 1.4f + actor.phase);
            const float bob = std::sin(elapsed * 2.0f + actor.phase) * 0.2f;
            const Vec3 position =
                actor.base_position + Vec3(0.35f * wave, bob, 0.0f);
            SceneNode* node = scene->GetNode(actor.node);
            if (!node) {
                continue;
            }
            node->GetTransform().SetPosition(position);
            node->GetTransform().SetRotation(
                Vec3(0.0f, elapsed + actor.phase, 0.0f));
            actor.health =
                0.2f + 0.8f *
                    (0.5f + 0.5f *
                        std::sin(elapsed * 0.8f + actor.phase));
        }

        const int width = std::max(1, window->GetWidth());
        const int height = std::max(1, window->GetHeight());
        camera.SetAspectRatio(
            static_cast<float>(width) / static_cast<float>(height));
        scene->SetRenderView(camera, elapsed);
    });

    engine.SetToolUICallback([&](ToolUI& ui) {
        Localization* localization = engine.GetLocalization();
        auto tr = [localization](std::string_view key) {
            return localization ? localization->Translate(key) : key;
        };
        ui.SetNextWindowPosition(24.0f, 92.0f, ToolUICondition::FirstUse);
        ui.SetNextWindowSize(300.0f, 120.0f, ToolUICondition::FirstUse);
        if (ui.BeginWindow(tr("runtime_overlay.language_window"))) {
            if (ui.Combo(
                    tr("runtime_overlay.language"), &language_index,
                    std::span<const std::string_view>(kLanguageNames))) {
                if (localization) {
                    localization->SetLanguage(kLanguageCodes[language_index]);
                }
            }
            ui.Text(tr("runtime_overlay.description"));
        }
        ui.EndWindow();
    });

    NodeId retained_panel;
    NodeId retained_counter;
    NodeId retained_list_scroll;
    NodeId retained_list;
    bool retained_ui_ready = false;
    int retained_clicks = 0;

    engine.SetOverlayUICallback(
        [&](OverlayUI& ui, const RenderFrameData& frame_data) {
            Localization* localization = engine.GetLocalization();
            auto tr = [localization](std::string_view key) {
                return localization ? localization->Translate(key) : key;
            };
            constexpr float kHudScale = 1.45f;
            auto px = [hud_scale = kHudScale](float value) {
                return value * hud_scale;
            };

            UiContext& runtime_ui = ui.Retained();
            if (!retained_ui_ready ||
                !runtime_ui.Tree().IsAlive(retained_panel)) {
                retained_panel =
                    runtime_ui.CreatePanel("RetainedRuntimePanel");
                UiStyle retained_panel_style;
                retained_panel_style.layout.mode = LayoutMode::Vertical;
                retained_panel_style.layout.width = UiLength::Px(px(300.0f));
                retained_panel_style.layout.height = UiLength::Px(px(232.0f));
                retained_panel_style.layout.padding =
                    {px(12.0f), px(10.0f), px(12.0f), px(10.0f)};
                retained_panel_style.layout.gap = px(8.0f);
                retained_panel_style.layout.anchor.min = Vec2(1.0f, 0.0f);
                retained_panel_style.layout.anchor.max = Vec2(1.0f, 0.0f);
                retained_panel_style.layout.anchor.pivot = Vec2(1.0f, 0.0f);
                retained_panel_style.layout.absolute_position =
                    Vec2(-px(20.0f), px(104.0f));
                retained_panel_style.background_color =
                    {0.015f, 0.03f, 0.04f, 0.82f};
                retained_panel_style.border_color =
                    {0.35f, 0.78f, 1.0f, 0.28f};
                retained_panel_style.border_width = px(1.0f);
                retained_panel_style.border_radius = px(6.0f);
                runtime_ui.SetStyle(retained_panel, retained_panel_style);
                runtime_ui.Tree().AddChild(
                    runtime_ui.Tree().GetRoot(), retained_panel);

                NodeId title = runtime_ui.CreateText(
                    "RetainedTitle", "Retained Runtime UI");
                UiStyle title_style;
                title_style.layout.height = UiLength::Px(px(20.0f));
                title_style.font_size = px(13.0f);
                title_style.text_color = {0.88f, 0.96f, 1.0f, 1.0f};
                runtime_ui.SetStyle(title, title_style);
                runtime_ui.Tree().AddChild(retained_panel, title);

                retained_counter = runtime_ui.CreateText(
                    "RetainedCounter", "Clicks: 0");
                UiStyle counter_style;
                counter_style.layout.height = UiLength::Px(px(18.0f));
                counter_style.font_size = px(12.0f);
                counter_style.text_color = {0.74f, 0.88f, 0.95f, 1.0f};
                runtime_ui.SetStyle(retained_counter, counter_style);
                runtime_ui.Tree().AddChild(retained_panel, retained_counter);

                NodeId button = runtime_ui.CreateButton(
                    "RetainedButton", "Click retained button");
                UiStyle button_style =
                    runtime_ui.Tree().GetChecked(button).style;
                button_style.layout.width = UiLength::Stretch();
                button_style.layout.height = UiLength::Px(px(34.0f));
                button_style.background_color =
                    {0.10f, 0.29f, 0.34f, 0.95f};
                button_style.border_color = {0.55f, 0.90f, 1.0f, 0.36f};
                button_style.border_width = px(1.0f);
                button_style.border_radius = px(5.0f);
                button_style.font_size = px(11.0f);
                button_style.text_color = {0.95f, 1.0f, 1.0f, 1.0f};
                runtime_ui.SetStyle(button, button_style);
                runtime_ui.SetCommand(
                    button, "runtime_overlay.retained_click");
                runtime_ui.Tree().AddChild(retained_panel, button);

                retained_list_scroll =
                    runtime_ui.CreateScrollView("RetainedVirtualScroll");
                UiStyle scroll_style;
                scroll_style.layout.width = UiLength::Stretch();
                scroll_style.layout.height = UiLength::Px(px(104.0f));
                scroll_style.background_color =
                    {0.03f, 0.06f, 0.07f, 0.74f};
                scroll_style.border_color = {0.55f, 0.90f, 1.0f, 0.18f};
                scroll_style.border_width = px(1.0f);
                scroll_style.border_radius = px(4.0f);
                runtime_ui.SetStyle(retained_list_scroll, scroll_style);
                runtime_ui.Tree().AddChild(
                    retained_panel, retained_list_scroll);

                const float row_height = px(22.0f);
                retained_list = runtime_ui.CreateListView(
                    "RetainedVirtualList", 64, row_height);
                UiStyle list_style;
                list_style.layout.width = UiLength::Stretch();
                runtime_ui.SetStyle(retained_list, list_style);
                runtime_ui.Tree().AddChild(retained_list_scroll, retained_list);
                UiContext* runtime_context = &runtime_ui;
                runtime_ui.SetListViewBindCallback(
                    retained_list,
                    [runtime_context, row_height](NodeId item, uint32_t index) {
                        runtime_context->SetText(
                            item, "Virtual row " + std::to_string(index));
                        UiStyle item_style =
                            runtime_context->Tree().GetChecked(item).style;
                        item_style.layout.width = UiLength::Stretch();
                        item_style.layout.height = UiLength::Px(row_height);
                        item_style.font_size = row_height * 0.52f;
                        item_style.text_color =
                            {0.78f, 0.92f, 0.98f, 1.0f};
                        runtime_context->SetStyle(item, item_style);
                    });

                runtime_ui.Commands().Register(
                    "runtime_overlay.retained_click",
                    [&](const CommandContext&) {
                        ++retained_clicks;
                    });
                retained_ui_ready = true;
            }
            runtime_ui.SetText(
                retained_counter,
                "Clicks: " + std::to_string(retained_clicks));

            UIRect available = ui.GetSafeArea(Vec2(px(18.0f)));

            OverlayPanelStyle panel_style;
            panel_style.background = {0.02f, 0.025f, 0.03f, 0.78f};
            panel_style.border = {1.0f, 1.0f, 1.0f, 0.18f};
            panel_style.radius = px(7.0f);
            const UIRect top_bar =
                ui.ReserveArea(&available, OverlayEdge::Top, px(76.0f),
                               px(12.0f));
            const UIRect bottom_bar =
                ui.ReserveArea(&available, OverlayEdge::Bottom, px(66.0f),
                               px(12.0f));
            ui.Panel(top_bar, panel_style);

            OverlayLabelStyle label_style;
            label_style.text = {
                .size = px(13.0f),
                .color = {0.94f, 0.97f, 1.0f, 1.0f},
                .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                .outline_width = px(1.0f),
            };
            label_style.background = {0.05f, 0.06f, 0.07f, 0.82f};
            label_style.border = {1.0f, 1.0f, 1.0f, 0.14f};
            label_style.padding = Vec2(px(9.0f), px(5.0f));
            label_style.radius = px(5.0f);

            UIRect top_content =
                ui.InsetRect(top_bar, Vec2(px(10.0f), px(10.0f)));
            const float top_width = top_content.max.x - top_content.min.x;
            UIRect resource_area =
                ui.ReserveArea(
                    &top_content, OverlayEdge::Left,
                    std::min(px(430.0f), top_width * 0.38f), px(12.0f));
            UIRect wave_area =
                ui.ReserveArea(
                    &top_content, OverlayEdge::Right,
                    std::min(px(310.0f), top_width * 0.28f), px(12.0f));
            const UIRect clock_area = top_content;

            constexpr size_t kResourceLabelCount = 3;
            const std::array<std::string_view, kResourceLabelCount>
                resource_labels = {
                tr("runtime_overlay.power"),
                tr("runtime_overlay.ammo"),
                tr("runtime_overlay.parts"),
            };
            std::array<OverlayLayoutItem, kResourceLabelCount>
                resource_items;
            for (size_t i = 0; i < resource_labels.size(); ++i) {
                resource_items[i].size =
                    ui.MeasureLabel(resource_labels[i], label_style);
            }
            std::array<UIRect, kResourceLabelCount> resource_rects;
            OverlayFlowLayoutStyle resource_layout;
            resource_layout.direction = OverlayLayoutDirection::Horizontal;
            resource_layout.gap = Vec2(px(8.0f), px(6.0f));
            resource_layout.cross_alignment = OverlayLayoutAlignment::Center;
            ui.FlowLayout(
                resource_area,
                resource_items, resource_rects, resource_layout);
            for (size_t i = 0; i < resource_labels.size(); ++i) {
                ui.Label(resource_rects[i], resource_labels[i], label_style);
            }

            OverlayProgressBarStyle day_style;
            day_style.background = {0.04f, 0.05f, 0.06f, 0.82f};
            day_style.fill = {0.95f, 0.68f, 0.20f, 1.0f};
            day_style.border = {0.0f, 0.0f, 0.0f, 0.68f};
            day_style.border_thickness = px(1.0f);
            day_style.radius = px(4.0f);
            const float clock_width =
                std::max(1.0f, clock_area.max.x - clock_area.min.x);
            ui.TextFitted(
                Vec2((clock_area.min.x + clock_area.max.x) * 0.5f,
                     clock_area.min.y + px(1.0f)),
                tr("runtime_overlay.clock"),
                clock_width,
                {.size = px(14.0f),
                 .color = {0.95f, 0.98f, 1.0f, 1.0f},
                 .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                 .outline_width = px(1.0f)},
                UIAnchor::TopCenter, px(10.0f));
            ui.ProgressBar(
                {Vec2(clock_area.min.x, clock_area.max.y - px(16.0f)),
                 Vec2(clock_area.max.x, clock_area.max.y - px(6.0f))},
                0.68f, day_style);

            OverlayProgressBarStyle wave_style;
            wave_style.background = {0.08f, 0.035f, 0.035f, 0.80f};
            wave_style.fill = {1.0f, 0.28f, 0.18f, 0.98f};
            wave_style.border = {0.0f, 0.0f, 0.0f, 0.72f};
            wave_style.border_thickness = px(1.0f);
            wave_style.radius = px(3.0f);
            wave_style.segment_gap = px(3.0f);
            const float wave_width =
                std::max(1.0f, wave_area.max.x - wave_area.min.x);
            ui.TextFitted(
                Vec2(wave_area.max.x, wave_area.min.y + px(1.0f)),
                tr("runtime_overlay.wave"),
                wave_width,
                {.size = px(14.0f),
                 .color = {1.0f, 0.88f, 0.78f, 1.0f},
                 .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                 .outline_width = px(1.0f)},
                UIAnchor::TopRight, px(10.0f));
            ui.SegmentedProgressBar(
                {Vec2(wave_area.min.x, wave_area.max.y - px(16.0f)),
                 Vec2(wave_area.max.x, wave_area.max.y - px(5.0f))},
                0.58f, 5, wave_style);

            UIRect warning_band =
                ui.ReserveArea(&available, OverlayEdge::Top, px(54.0f),
                               px(8.0f));
            warning_band.max.x =
                std::min(warning_band.max.x,
                         warning_band.min.x + px(500.0f));
            ui.LabelWrapped(
                warning_band,
                tr("runtime_overlay.warning"),
                {.text = {.size = px(12.0f),
                          .color = {1.0f, 0.78f, 0.42f, 1.0f},
                          .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                          .outline_width = px(1.0f)},
                 .background = {0.14f, 0.08f, 0.02f, 0.78f},
                 .border = {1.0f, 0.62f, 0.22f, 0.35f},
                 .padding = Vec2(px(9.0f), px(4.0f)),
                 .border_thickness = px(1.0f),
                 .radius = px(5.0f)},
                UIAnchor::Center, px(2.0f));

            ui.LabelWrapped(
                bottom_bar, tr("runtime_overlay.layout_note"),
                {.text = {.size = px(11.0f),
                          .color = {0.88f, 0.96f, 1.0f, 1.0f},
                          .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                          .outline_width = px(1.0f)},
                 .background = {0.02f, 0.025f, 0.03f, 0.70f},
                 .border = {0.45f, 0.72f, 0.95f, 0.24f},
                 .padding = Vec2(px(12.0f), px(7.0f)),
                 .border_thickness = px(1.0f),
                 .radius = px(6.0f)},
                UIAnchor::Center, px(2.0f));

            const UIRect route_bounds =
                ui.ClampRectToBounds(
                    ui.AnchorRect(
                        available, Vec2(px(330.0f), px(140.0f)),
                        UIAnchor::TopRight),
                    available);
            const std::array<Vec2, 4> route = {
                route_bounds.min + Vec2(px(40.0f), px(22.0f)),
                route_bounds.min + Vec2(px(105.0f), px(58.0f)),
                route_bounds.min + Vec2(px(150.0f), px(40.0f)),
                route_bounds.min + Vec2(px(232.0f), px(84.0f)),
            };
            ui.Polyline(route, {1.0f, 0.27f, 0.18f, 0.85f}, px(4.0f));
            ui.TextFitted(
                route.front() + Vec2(-px(8.0f), -px(20.0f)),
                tr("runtime_overlay.route"),
                px(180.0f),
                {.size = px(11.0f),
                 .color = {1.0f, 0.82f, 0.72f, 1.0f},
                 .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                 .outline_width = px(1.0f)},
                UIAnchor::TopRight, px(8.0f));

            for (const Actor& actor : actors) {
                const SceneNode* node = scene->GetNode(actor.node);
                if (!node) {
                    continue;
                }
                const Vec3 world_position =
                    node->GetTransform().GetWorldPosition() +
                    Vec3(0.0f, 0.78f, 0.0f);
                const float health =
                    Clamp(actor.health, 0.0f, 1.0f);
                OverlayProgressBarStyle health_style;
                health_style.background = {0.03f, 0.03f, 0.035f, 0.86f};
                health_style.fill = {
                    0.12f + (1.0f - health) * 0.75f,
                    0.82f * health, 0.16f, 1.0f};
                health_style.border = {0.0f, 0.0f, 0.0f, 0.9f};
                health_style.border_thickness = px(1.0f);
                health_style.radius = px(3.0f);

                ui.WorldLabel(
                    world_position, frame_data, tr(actor.name), label_style,
                    Vec2(0.0f, -px(32.0f)), UIAnchor::BottomCenter);
                ui.WorldProgressBar(
                    world_position, frame_data, Vec2(px(70.0f), px(7.0f)),
                    health, health_style, Vec2(0.0f, -px(11.0f)),
                    UIAnchor::Center);
            }

            for (size_t i = 1; i < actors.size(); ++i) {
                const SceneNode* previous_node =
                    scene->GetNode(actors[i - 1].node);
                const SceneNode* current_node =
                    scene->GetNode(actors[i].node);
                if (!previous_node || !current_node) {
                    continue;
                }
                const Vec3 start =
                    previous_node->GetTransform().GetWorldPosition() +
                    Vec3(0.0f, 0.35f, 0.0f);
                const Vec3 end =
                    current_node->GetTransform().GetWorldPosition() +
                    Vec3(0.0f, 0.35f, 0.0f);
                ui.WorldLine(
                    start, end, frame_data, {0.20f, 0.72f, 1.0f, 0.48f},
                    px(2.0f));
            }
        });

    engine.Run();
    return 0;
}
