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
#include <cmath>
#include <memory>
#include <string>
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

            ui.RectFilled(
                {Vec2(18.0f, 18.0f), Vec2(238.0f, 78.0f)},
                {0.02f, 0.025f, 0.03f, 0.74f});
            ui.RectOutline(
                {Vec2(18.0f, 18.0f), Vec2(238.0f, 78.0f)},
                {1.0f, 1.0f, 1.0f, 0.22f}, 1.0f);
            ui.Text(
                Vec2(32.0f, 31.0f), "Runtime Overlay UI",
                {.size = 18.0f,
                 .color = {0.95f, 0.98f, 1.0f, 1.0f},
                 .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                 .outline_width = 1.0f});
            ui.Text(
                Vec2(32.0f, 54.0f), "world labels + health bars",
                {.size = 12.0f,
                 .color = {0.72f, 0.80f, 0.86f, 1.0f}});

            for (const Actor& actor : actors) {
                const Vec3 world_position =
                    actor.node->GetTransform().GetWorldPosition() +
                    Vec3(0.0f, 0.78f, 0.0f);
                const WorldToScreenResult screen =
                    ui.WorldToScreen(world_position, frame);
                if (!screen.visible) {
                    continue;
                }

                const float bar_width = 70.0f;
                const float bar_height = 7.0f;
                const Vec2 bar_min =
                    screen.position + Vec2(-bar_width * 0.5f, -11.0f);
                const Vec2 bar_max = bar_min + Vec2(bar_width, bar_height);
                const float health =
                    Clamp(actor.health, 0.0f, 1.0f);
                UIRect fill = {bar_min, bar_max};
                fill.max.x = fill.min.x + bar_width * health;

                ui.Text(
                    screen.position + Vec2(0.0f, -31.0f),
                    actor.name,
                    {.size = 14.0f,
                     .color = {1.0f, 1.0f, 1.0f, 1.0f},
                     .outline_color = {0.0f, 0.0f, 0.0f, 1.0f},
                     .outline_width = 1.0f},
                    UIAnchor::TopCenter);
                ui.RectFilled(
                    {bar_min, bar_max}, {0.03f, 0.03f, 0.035f, 0.86f});
                ui.RectFilled(
                    fill, {0.12f + (1.0f - health) * 0.75f,
                           0.82f * health, 0.16f, 1.0f});
                ui.RectOutline(
                    {bar_min, bar_max}, {0.0f, 0.0f, 0.0f, 0.9f}, 1.0f);
            }
        });

    engine.Run();
    return 0;
}
