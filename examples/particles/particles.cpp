#include "../common/example_runtime_options.h"
#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/logger.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/render/particle_system.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/tool_ui.h>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

using namespace leisure;

namespace {

Material MakeColorMaterial(std::shared_ptr<Shader> shader,
                           const Vec4& color) {
    Material material;
    material.SetShader(std::move(shader));
    material.SetVector4("baseColor", color);
    material.SetFloat("roughnessFactor", 0.9f);
    material.SetFloat("metallicFactor", 0.0f);
    material.SetInt("useAlbedoTexture", 0);
    return material;
}

}  // namespace

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);

    auto runtime_options =
        leisure::examples::ParseExampleRuntimeOptions(argc, argv);
    if (!runtime_options.valid) {
        LOG_ERROR("{}", runtime_options.error_message);
        return -1;
    }
    leisure::examples::ExampleRuntime runtime(std::move(runtime_options));

    EngineConfig config;
    config.window_title = "Leisure Engine - Particles";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_tool_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        LOG_ERROR("Failed to initialize engine");
        return -1;
    }

    IRenderer* renderer = engine.GetRenderer();
    RenderAssetManager* assets = engine.GetRenderAssets();
    Scene* scene = engine.GetScene();
    IWindow* window = engine.GetWindow();
    InputSystem* input = engine.GetInputSystem();

    ShaderDesc scene_desc;
    scene_desc.vertex_shader =
        leisure::examples::ShaderPath(argv[0], "simple_color.vert.slang");
    scene_desc.fragment_shader =
        leisure::examples::ShaderPath(argv[0], "simple_color.frag.slang");
    auto scene_shader = assets->LoadMaterialShader(scene_desc);
    if (!scene_shader) {
        LOG_ERROR("Failed to create scene shader");
        return -1;
    }

    ShaderDesc particle_desc;
    particle_desc.vertex_shader =
        leisure::examples::ShaderPath(argv[0],
                                      "particle_billboard.vert.slang");
    particle_desc.fragment_shader =
        leisure::examples::ShaderPath(argv[0],
                                      "particle_billboard.frag.slang");
    particle_desc.pipeline_state.blend_enable = true;
    particle_desc.pipeline_state.depth_write_enable = false;
    particle_desc.pipeline_state.cull_mode = CullMode::None;
    auto particle_shader =
        assets->LoadMaterialShader(particle_desc, "particle_billboard");
    if (!particle_shader) {
        LOG_ERROR("Failed to create particle shader");
        return -1;
    }

    const MeshHandle floor_mesh = assets->CreateProceduralMesh("cube");
    const MeshHandle pillar_mesh = assets->CreateProceduralMesh("cylinder");
    const MeshHandle particle_mesh = assets->UploadMeshData(
        CreateParticleBillboardMeshData(), "particles:billboard_quad");
    if (floor_mesh == INVALID_MESH || pillar_mesh == INVALID_MESH ||
        particle_mesh == INVALID_MESH) {
        LOG_ERROR("Failed to create example meshes");
        return -1;
    }

    auto floor = scene->CreateNode("Floor");
    floor->SetMesh(floor_mesh);
    floor->SetMaterial(MakeColorMaterial(
        scene_shader, Vec4(0.16f, 0.18f, 0.20f, 1.0f)));
    floor->GetTransform().SetPosition(Vec3(0.0f, -0.08f, 0.0f));
    floor->GetTransform().SetScale(Vec3(8.0f, 0.08f, 8.0f));

    auto emitter_base = scene->CreateNode("EmitterBase");
    emitter_base->SetMesh(pillar_mesh);
    emitter_base->SetMaterial(MakeColorMaterial(
        scene_shader, Vec4(0.34f, 0.30f, 0.26f, 1.0f)));
    emitter_base->GetTransform().SetPosition(Vec3(0.0f, 0.22f, 0.0f));
    emitter_base->GetTransform().SetScale(Vec3(0.55f, 0.28f, 0.55f));

    GPUParticleSystemDesc system_desc;
    system_desc.max_particles = 2400;
    system_desc.emission_rate = 420.0f;
    system_desc.emitter_shape = ParticleEmitterShape::Sphere;
    system_desc.emitter_position = Vec3(0.0f, 0.55f, 0.0f);
    system_desc.emitter_radius = 0.18f;
    system_desc.velocity = Vec3(0.0f, 3.6f, 0.0f);
    system_desc.velocity_variance = Vec3(1.4f, 0.9f, 1.4f);
    system_desc.acceleration = Vec3(0.0f, -2.2f, 0.0f);
    system_desc.drag = 0.18f;
    system_desc.lifetime = {1.2f, 2.8f};
    system_desc.start_size = {0.08f, 0.18f};
    system_desc.end_size = {0.18f, 0.46f};
    system_desc.angular_velocity = {-3.5f, 3.5f};
    system_desc.start_color = Vec4(1.0f, 0.74f, 0.22f, 0.88f);
    system_desc.end_color = Vec4(0.20f, 0.42f, 1.0f, 0.0f);

    GPUParticleSystem particles(system_desc);
    particles.SetSeed(1337);
    if (!particles.Initialize(
            renderer,
            leisure::examples::ShaderPath(
                argv[0], "gpu_particles_update.comp.slang"),
            engine.GetFramesInFlight())) {
        LOG_ERROR("Failed to initialize particle system");
        return -1;
    }
    particles.Emit(700);

    auto particle_node = scene->CreateNode("ParticleSystem");
    particle_node->SetMesh(particle_mesh);
    particle_node->SetFrustumCullingEnabled(false);
    Material particle_material;
    particle_material.SetShader(particle_shader);
    particle_material.SetVector4("baseColor", Vec4(1.0f));
    particle_material.SetInt("useParticleTexture", 0);
    particle_material.SetFloat("softEdge", 0.42f);
    particle_node->SetMaterial(particle_material);

    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 3.1f, 8.4f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 120.0f;
    camera_config.fov = Radians(54.0f);
    Camera camera(camera_config);
    camera.LookAt(Vec3(0.0f, 1.2f, 0.0f));

    CameraController::Config controller_config;
    controller_config.mode = CameraControlMode::Orbit;
    controller_config.move_speed = 4.0f;
    controller_config.zoom_sensitivity = 0.9f;
    controller_config.min_distance = 2.5f;
    controller_config.max_distance = 18.0f;
    CameraController camera_controller(&camera, controller_config);
    camera_controller.SetTarget(Vec3(0.0f, 1.1f, 0.0f));

    bool paused = false;
    bool emitting = true;
    float emission_rate = system_desc.emission_rate;
    float gravity = -system_desc.acceleration.y;
    float drag = system_desc.drag;
    float soft_edge = 0.42f;

    engine.SetToolUICallback([&](ToolUI& ui) {
        ui.SetNextWindowSize(320.0f, 0.0f);
        if (ui.BeginWindow("Particles")) {
            ui.Checkbox("Paused", &paused);
            if (ui.Checkbox("Emitting", &emitting)) {
                particles.SetEmitting(emitting);
            }
            if (ui.Button("Burst")) {
                particles.Emit(160);
            }
            ui.SameLine();
            if (ui.Button("Reset")) {
                particles.Clear();
                particles.Emit(700);
            }
            if (ui.SliderFloat(
                    "Emission", &emission_rate, 0.0f, 900.0f, "%.0f/s")) {
                particles.SetEmissionRate(emission_rate);
            }
            if (ui.SliderFloat("Gravity", &gravity, -4.0f, 8.0f, "%.2f")) {
                particles.SetAcceleration(Vec3(0.0f, -gravity, 0.0f));
            }
            if (ui.SliderFloat("Drag", &drag, 0.0f, 2.5f, "%.2f")) {
                particles.SetDrag(drag);
            }
            if (ui.SliderFloat("Soft edge", &soft_edge, 0.02f, 0.8f,
                               "%.2f")) {
                if (Material* material = particle_node->GetMaterial()) {
                    material->SetFloat("softEdge", soft_edge);
                }
            }
            ui.Separator();
            ui.TextFormat("Capacity: %u", particles.GetMaxParticles());
            ui.TextFormat("Spawn scheduled: %u",
                          particles.GetLastSpawnCount());
        }
        ui.EndWindow();
    });

    engine.SetRenderGraphCallback(
        [&](RenderGraph& graph, const RenderFrameData&) {
            particles.AddRenderGraphPass(graph);
        });

    ToolUI* tool_ui = engine.GetToolUI();
    scene->CreateUpdateScript(
        "update_particles",
        [&](SceneNode&, float delta_time) {
            const float update_delta_time = runtime.DeltaTime(delta_time);
            const IKeyboardDevice* keyboard = input->GetKeyboard();
            const IMouseDevice* mouse = input->GetMouse();
            const bool wants_keyboard =
                tool_ui && tool_ui->WantsKeyboardCapture();
            const bool wants_mouse =
                tool_ui && tool_ui->WantsMouseCapture();

            if (!wants_keyboard &&
                keyboard->WasKeyPressedThisFrame(KeyCode::Escape)) {
                window->RequestClose();
            }
            if (!wants_keyboard &&
                keyboard->WasKeyPressedThisFrame(KeyCode::Space)) {
                paused = !paused;
            }
            if (!wants_keyboard &&
                keyboard->WasKeyPressedThisFrame(KeyCode::B)) {
                particles.Emit(160);
            }

            if (!wants_mouse && mouse->IsButtonDown(MouseButton::Right)) {
                const Vec2 mouse_delta = mouse->GetDelta();
                camera_controller.ProcessMouseMovement(
                    mouse_delta.x, -mouse_delta.y);
            }
            const float zoom_input =
                wants_mouse ? 0.0f : mouse->GetScrollDelta().y;
            camera_controller.ProcessScroll(zoom_input);
            camera_controller.Update(update_delta_time);

            const int width = window->GetFramebufferWidth();
            const int height = window->GetFramebufferHeight();
            if (height > 0) {
                camera.SetAspectRatio(
                    static_cast<float>(std::max(1, width)) /
                    static_cast<float>(height));
            }
            scene->SetRenderView(camera);

            const uint32_t frame_index = engine.GetCurrentFrameIndex();
            particles.Update(
                paused ? 0.0f : update_delta_time,
                frame_index, camera.GetPosition(), camera.GetUp());
            particle_node->SetInstanceBuffer(
                particles.GetInstanceBuffer(frame_index),
                particles.GetInstanceCount());
        });

    engine.SetUpdateCallback([&](float) {
        runtime.Update(engine);
    });

    engine.Run();

    renderer->WaitIdle();
    particles.Shutdown();

    std::string perf_report_error;
    if (!runtime.WritePerformanceReport(engine, &perf_report_error)) {
        LOG_ERROR("{}", perf_report_error);
        return -1;
    }

    LOG_INFO("Particles example exited successfully");
    return 0;
}
