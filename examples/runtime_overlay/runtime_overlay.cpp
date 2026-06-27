#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/logger.h>
#include <leisure/core/resource_manager.h>
#include <leisure/core/window.h>
#include <leisure/math/math.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/overlay_ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using namespace leisure;

namespace {

MaterialParameters MakeMaterial(const Vec4& color) {
    MaterialParameters material;
    material.SetVector4("baseColor", color);
    return material;
}

FrameParams MakeFrame(const Camera& camera, float time) {
    FrameParams frame;
    frame.view = camera.GetViewMatrix();
    frame.projection = camera.GetProjectionMatrix();
    frame.view_proj = frame.projection * frame.view;
    frame.camera_pos = camera.GetPosition();
    frame.time = time;
    return frame;
}

struct Actor {
    std::shared_ptr<SceneNode> node;
    std::string name;
    Vec3 base_position = Vec3(0.0f);
    Vec4 color = Vec4(1.0f);
    float phase = 0.0f;
    float health = 1.0f;
};

}  // namespace

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);
    LOG_INFO("=== Runtime Overlay UI Example ===");

    EngineConfig config;
    config.window_title = "Leisure Engine - Runtime Overlay UI";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_overlay_ui = true;
    config.shader_directory =
        (leisure::examples::ExecutableDir(argv[0]) / "shaders").string();

    Engine engine;
    if (!engine.Initialize(config)) {
        LOG_ERROR("Failed to initialize engine");
        return -1;
    }

    IRenderer* renderer = engine.GetRenderer();
    IRHIDevice* device = engine.GetDevice();
    Scene* scene = engine.GetScene();
    IWindow* window = engine.GetWindow();
    ResourceManager resources(device);

    const ShaderHandle vertex_shader = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "simple_color.vert.slang"),
        "main");
    const ShaderHandle fragment_shader = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "simple_color.frag.slang"),
        "main");
    if (vertex_shader == INVALID_SHADER ||
        fragment_shader == INVALID_SHADER) {
        LOG_ERROR("Failed to load simple color shaders");
        return -1;
    }

    GraphicsPipelineDesc pipeline_desc;
    pipeline_desc.vertex_shader = vertex_shader;
    pipeline_desc.fragment_shader = fragment_shader;
    const PipelineHandle pipeline =
        renderer->CreateGraphicsPipeline(pipeline_desc);
    if (pipeline == INVALID_PIPELINE) {
        LOG_ERROR("Failed to create simple color pipeline");
        return -1;
    }

    auto sphere_mesh = resources.CreateProceduralMesh("sphere");
    if (!sphere_mesh) {
        LOG_ERROR("Failed to create sphere mesh");
        return -1;
    }
    const MeshHandle sphere_handle =
        renderer->CreateMesh(sphere_mesh->ToMeshData());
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
    const char* names[] = {"Vanguard", "Runner", "Caster", "Guardian"};
    for (int i = 0; i < 4; ++i) {
        Actor actor;
        actor.name = names[i];
        actor.color = colors[i];
        actor.phase = static_cast<float>(i) * HalfPi<float>();
        actor.base_position =
            Vec3(static_cast<float>(i) * 1.7f - 2.55f, 0.0f, 0.0f);
        actor.node = scene->CreateNode(actor.name);
        actor.node->SetMesh(sphere_handle);
        actor.node->SetPipeline(pipeline);
        actor.node->SetMaterial(MakeMaterial(actor.color));
        actor.node->GetTransform().SetScale(Vec3(0.45f));
        actors.push_back(std::move(actor));
    }

    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 3.2f, 7.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    Camera camera(camera_config);
    camera.LookAt(Vec3(0.0f, 0.2f, 0.0f));

    float elapsed = 0.0f;
    engine.SetRenderCallback([&](float delta_time) {
        elapsed += delta_time;
        for (size_t i = 0; i < actors.size(); ++i) {
            Actor& actor = actors[i];
            const float wave = std::sin(elapsed * 1.4f + actor.phase);
            const float bob = std::sin(elapsed * 2.0f + actor.phase) * 0.2f;
            const Vec3 position =
                actor.base_position + Vec3(0.35f * wave, bob, 0.0f);
            actor.node->GetTransform().SetPosition(position);
            actor.node->GetTransform().SetRotation(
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
        scene->SetRenderView({MakeFrame(camera, elapsed)});
    });

    engine.SetOverlayUICallback(
        [&](OverlayUI& ui, const RenderFrameData& frame_data) {
            const FrameParams& frame = frame_data.views.empty() ?
                frame_data.frame : frame_data.views.front().frame;
            const Vec2 display = ui.GetDisplaySize();
            constexpr float kHudScale = 1.45f;
            auto px = [hud_scale = kHudScale](float value) {
                return value * hud_scale;
            };

            OverlayPanelStyle panel_style;
            panel_style.background = {0.02f, 0.025f, 0.03f, 0.78f};
            panel_style.border = {1.0f, 1.0f, 1.0f, 0.18f};
            panel_style.radius = px(7.0f);
            ui.Panel(
                {Vec2(px(18.0f), px(18.0f)),
                 Vec2(display.x - px(18.0f), px(86.0f))},
                panel_style);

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
            constexpr size_t kResourceLabelCount = 3;
            const std::array<std::string_view, kResourceLabelCount>
                resource_labels = {
                "POWER 84",
                "AMMO 52",
                "PARTS 18",
            };
            std::array<OverlayLayoutItem, kResourceLabelCount>
                resource_items;
            for (size_t i = 0; i < resource_labels.size(); ++i) {
                resource_items[i].size =
                    ui.MeasureLabel(resource_labels[i], label_style);
            }
            std::array<UIRect, kResourceLabelCount> resource_rects;
            OverlayLinearLayoutStyle resource_layout;
            resource_layout.direction = OverlayLayoutDirection::Horizontal;
            resource_layout.gap = px(10.0f);
            resource_layout.alignment = OverlayLayoutAlignment::Center;
            ui.LinearLayout(
                {Vec2(px(34.0f), px(28.0f)),
                 Vec2(display.x * 0.5f - px(260.0f), px(68.0f))},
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
            ui.Text(
                Vec2(display.x * 0.5f, px(31.0f)),
                "DAY 03 - NIGHT IN 02:14",
                {.size = px(14.0f),
                 .color = {0.95f, 0.98f, 1.0f, 1.0f},
                 .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                 .outline_width = px(1.0f)},
                UIAnchor::TopCenter);
            ui.ProgressBar(
                {Vec2(display.x * 0.5f - px(190.0f), px(54.0f)),
                 Vec2(display.x * 0.5f + px(190.0f), px(64.0f))},
                0.68f, day_style);

            OverlayProgressBarStyle wave_style;
            wave_style.background = {0.08f, 0.035f, 0.035f, 0.80f};
            wave_style.fill = {1.0f, 0.28f, 0.18f, 0.98f};
            wave_style.border = {0.0f, 0.0f, 0.0f, 0.72f};
            wave_style.border_thickness = px(1.0f);
            wave_style.radius = px(3.0f);
            wave_style.segment_gap = px(3.0f);
            ui.Text(
                Vec2(display.x - px(34.0f), px(32.0f)), "WAVE 3 / 5",
                {.size = px(14.0f),
                 .color = {1.0f, 0.88f, 0.78f, 1.0f},
                 .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                 .outline_width = px(1.0f)},
                UIAnchor::TopRight);
            ui.SegmentedProgressBar(
                {Vec2(display.x - px(252.0f), px(55.0f)),
                 Vec2(display.x - px(34.0f), px(66.0f))},
                0.58f, 5, wave_style);

            ui.Label(
                Vec2(px(34.0f), px(102.0f)),
                "LOW AMMO ON MORTAR LINE",
                {.text = {.size = px(12.0f),
                          .color = {1.0f, 0.78f, 0.42f, 1.0f},
                          .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                          .outline_width = px(1.0f)},
                 .background = {0.14f, 0.08f, 0.02f, 0.78f},
                 .border = {1.0f, 0.62f, 0.22f, 0.35f},
                 .padding = Vec2(px(9.0f), px(4.0f)),
                 .border_thickness = px(1.0f),
                 .radius = px(5.0f)});

            const std::array<Vec2, 4> route = {
                Vec2(display.x - px(270.0f), px(120.0f)),
                Vec2(display.x - px(205.0f), px(156.0f)),
                Vec2(display.x - px(160.0f), px(138.0f)),
                Vec2(display.x - px(78.0f), px(182.0f)),
            };
            ui.Polyline(route, {1.0f, 0.27f, 0.18f, 0.85f}, px(4.0f));
            ui.Text(
                route.front() + Vec2(-px(8.0f), -px(20.0f)),
                "INCOMING ROUTE",
                {.size = px(11.0f),
                 .color = {1.0f, 0.82f, 0.72f, 1.0f},
                 .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                 .outline_width = px(1.0f)},
                UIAnchor::TopRight);

            for (const Actor& actor : actors) {
                const Vec3 world_position =
                    actor.node->GetTransform().GetWorldPosition() +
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
                    world_position, frame, actor.name, label_style,
                    Vec2(0.0f, -px(32.0f)), UIAnchor::BottomCenter);
                ui.WorldProgressBar(
                    world_position, frame, Vec2(px(70.0f), px(7.0f)),
                    health, health_style, Vec2(0.0f, -px(11.0f)),
                    UIAnchor::Center);
            }

            for (size_t i = 1; i < actors.size(); ++i) {
                const Vec3 start =
                    actors[i - 1].node->GetTransform().GetWorldPosition() +
                    Vec3(0.0f, 0.35f, 0.0f);
                const Vec3 end =
                    actors[i].node->GetTransform().GetWorldPosition() +
                    Vec3(0.0f, 0.35f, 0.0f);
                ui.WorldLine(
                    start, end, frame, {0.20f, 0.72f, 1.0f, 0.48f},
                    px(2.0f));
            }
        });

    engine.Run();
    return 0;
}
