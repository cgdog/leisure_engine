#include "../common/example_runtime_options.h"
#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/input/input_system.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/tool_ui.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <numeric>
#include <vector>

using namespace leisure;

namespace {

constexpr int kMinObjectCount = 1000;
constexpr int kMaxObjectCount = 20000;
constexpr int kDefaultObjectCount = 8000;

Material MakeMaterial(PipelineHandle shader,
                      const Vec4& color) {
    Material material;
    material.SetPipeline(shader);
    material.SetVector4("baseColor", color);
    return material;
}

Vec4 MakeObjectColor(int index, int columns, int rows) {
    (void)rows;
    const int x = index % columns;
    const int z = index / columns;
    constexpr int kPaletteColumns = 4;
    constexpr int kPaletteRows = 4;
    const float u = static_cast<float>(x % kPaletteColumns) /
        static_cast<float>(kPaletteColumns - 1);
    const float v = static_cast<float>(z % kPaletteRows) /
        static_cast<float>(kPaletteRows - 1);
    return Vec4(0.20f + 0.65f * u,
                0.35f + 0.45f * v,
                0.82f - 0.35f * u + 0.18f * v,
                1.0f);
}

std::vector<int> MakeCenteredGridOrder(int columns, int rows, int count) {
    std::vector<int> order(static_cast<size_t>(count));
    std::iota(order.begin(), order.end(), 0);

    const float center_x = static_cast<float>(columns - 1) * 0.5f;
    const float center_z = static_cast<float>(rows - 1) * 0.5f;
    std::stable_sort(order.begin(), order.end(), [&](int lhs, int rhs) {
        const int lhs_x = lhs % columns;
        const int lhs_z = lhs / columns;
        const int rhs_x = rhs % columns;
        const int rhs_z = rhs / columns;
        const float lhs_dx = static_cast<float>(lhs_x) - center_x;
        const float lhs_dz = static_cast<float>(lhs_z) - center_z;
        const float rhs_dx = static_cast<float>(rhs_x) - center_x;
        const float rhs_dz = static_cast<float>(rhs_z) - center_z;
        return lhs_dx * lhs_dx + lhs_dz * lhs_dz <
            rhs_dx * rhs_dx + rhs_dz * rhs_dz;
    });

    return order;
}

void ApplyObjectVisibility(
    Scene* scene,
    const std::vector<SceneNodeHandle>& objects,
    int active_count) {
    const size_t visible_count =
        static_cast<size_t>(std::max(0, active_count));
    for (size_t i = 0; i < objects.size(); ++i) {
        SceneNode* node = scene->GetNode(objects[i]);
        if (node) {
            node->SetVisible(i < visible_count);
        }
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    const examples::ExampleRuntimeOptions runtime_options =
        examples::ParseExampleRuntimeOptions(argc, argv);
    if (!runtime_options.valid) {
        std::cerr << runtime_options.error_message << "\n";
        return -1;
    }
    examples::ExampleRuntime runtime(runtime_options);
    const bool start_multithreaded =
        std::find(runtime_options.positional_args.begin(),
                  runtime_options.positional_args.end(),
                  "--enable-multithreaded-rendering") !=
        runtime_options.positional_args.end();

    EngineConfig config;
    config.window_title = "Leisure Engine - Multithreaded Rendering";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_tool_ui = true;
    config.enable_performance_stats = true;
    config.render_threading.enabled = start_multithreaded;
    config.render_threading.worker_count = 0;
    config.render_threading.min_draws_per_job = 128;
    config.render_threading.max_jobs_per_pass = 64;

    Engine engine;
    if (!engine.Initialize(config)) {
        return -1;
    }

    IRenderer* renderer = engine.GetRenderer();
    RenderAssetManager* assets = engine.GetRenderAssets();
    Scene* scene = engine.GetScene();
    IWindow* window = engine.GetWindow();
    InputSystem* input = engine.GetInputSystem();
    scene->SetAutoRenderViewEnabled(false);

    auto shader = assets->LoadMaterialPipeline(
        examples::ShaderPath(argv[0], "instanced_color.vert.slang"),
        examples::ShaderPath(argv[0], "multithreaded_color.frag.slang"));
    if (!shader) {
        return -1;
    }

    const MeshHandle cube = assets->CreateProceduralMesh("cube");
    const MeshHandle sphere = assets->CreateProceduralMesh("sphere");
    if (cube == INVALID_MESH || sphere == INVALID_MESH) {
        return -1;
    }

    constexpr int kColumns = 160;
    constexpr int kRows = (kMaxObjectCount + kColumns - 1) / kColumns;
    const std::vector<int> grid_order =
        MakeCenteredGridOrder(kColumns, kRows, kMaxObjectCount);

    int active_object_count = kDefaultObjectCount;
    bool animate_objects = false;
    bool frustum_culling = true;
    bool applied_frustum_culling = frustum_culling;
    std::vector<SceneNodeHandle> objects;
    objects.reserve(kMaxObjectCount);
    auto ensure_object_capacity = [&](int requested_count) {
        const int target_count = std::clamp(
            requested_count, kMinObjectCount, kMaxObjectCount);
        while (static_cast<int>(objects.size()) < target_count) {
            const int index = static_cast<int>(objects.size());
            const int grid_index = grid_order[static_cast<size_t>(index)];
            const int x = grid_index % kColumns;
            const int z = grid_index / kColumns;
            const float fx = static_cast<float>(x) -
                static_cast<float>(kColumns - 1) * 0.5f;
            const float fz = static_cast<float>(z) -
                static_cast<float>(kRows - 1) * 0.5f;
            const bool use_sphere = (x + z) % 7 == 0;

            SceneNode* node =
                scene->CreateNodeForSetup("render_stress_object");
            node->SetMesh(use_sphere ? sphere : cube);
            const Vec4 color =
                MakeObjectColor(grid_index, kColumns, kRows);
            node->SetMaterial(MakeMaterial(shader, color));
            node->SetFrustumCullingEnabled(frustum_culling);
            node->GetTransform().SetPosition(
                Vec3(fx * 1.15f,
                     0.35f * std::sin(fx * 0.27f + fz * 0.19f),
                     fz * 1.15f));
            node->GetTransform().SetScale(
                Vec3(use_sphere ? 0.64f : 0.56f));
            objects.push_back(node->GetHandle());
        }
    };
    ensure_object_capacity(active_object_count);

    int applied_object_count = active_object_count;
    bool multithreaded_rendering = start_multithreaded;
    int worker_count = 0;
    int min_draws_per_job = 128;
    int max_jobs_per_pass = 64;

    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 54.0f, 86.0f);
    camera_config.fov = Radians(52.0f);
    camera_config.near_plane = 0.1f;
    camera_config.far_plane = 220.0f;
    Camera camera(camera_config);
    camera.LookAt(Vec3(0.0f, 0.0f, 0.0f));

    auto reset_camera = [&]() {
        camera.SetPosition(Vec3(0.0f, 54.0f, 86.0f));
        camera.LookAt(Vec3(0.0f, 0.0f, 0.0f));
    };

    engine.SetToolUICallback([&](ToolUI& ui) {
        ui.SetNextWindowSize(520.0f, 0.0f);
        if (ui.BeginWindow("Multithreaded Rendering")) {
            if (ui.Checkbox(
                    "Enable multithreaded rendering",
                    &multithreaded_rendering)) {
                engine.SetMultithreadedRenderingEnabled(
                    multithreaded_rendering);
            }
            if (ui.SliderInt(
                    "Object count", &active_object_count,
                    kMinObjectCount, kMaxObjectCount)) {
                active_object_count = std::clamp(
                    active_object_count, kMinObjectCount, kMaxObjectCount);
                ensure_object_capacity(active_object_count);
                ApplyObjectVisibility(
                    scene, objects, active_object_count);
                applied_object_count = active_object_count;
            }
            ui.Checkbox("Frustum culling", &frustum_culling);
            ui.Checkbox("Animate objects", &animate_objects);
            bool threading_config_changed = false;
            threading_config_changed |=
                ui.SliderInt("Worker count", &worker_count, 0, 32);
            threading_config_changed |= ui.SliderInt(
                "Min draws per job", &min_draws_per_job, 32, 1024);
            threading_config_changed |= ui.SliderInt(
                "Max jobs per pass", &max_jobs_per_pass, 2, 128);
            if (threading_config_changed) {
                RenderThreadingConfig threading =
                    engine.GetRenderThreadingConfig();
                threading.worker_count =
                    static_cast<uint32_t>(std::max(0, worker_count));
                threading.min_draws_per_job =
                    static_cast<uint32_t>(
                        std::max(1, min_draws_per_job));
                threading.max_jobs_per_pass =
                    static_cast<uint32_t>(
                        std::max(1, max_jobs_per_pass));
                engine.SetRenderThreadingConfig(threading);
                multithreaded_rendering =
                    engine.IsMultithreadedRenderingEnabled();
            }
            if (ui.Button("Reset camera")) {
                reset_camera();
            }

            ui.Separator();
            const RenderThreadingStats stats =
                engine.GetRenderThreadingStats();
            const char* path = "Single-threaded";
            if (stats.active) {
                path = "Multithreaded";
            } else if (stats.requested_enabled && stats.fallback) {
                path = "Fallback";
            }
            ui.TextFormat("Path: %s", path);
            ui.TextFormat("Workers: %u", stats.worker_count);
            ui.TextFormat("Jobs: %u", stats.job_count);
            ui.TextFormat("Source draws: %zu", stats.source_draw_count);
            ui.TextFormat("Visible draws: %zu", stats.visible_draw_count);
            ui.TextFormat("Submitted draws: %zu", stats.submitted_draw_count);
            ui.TextFormat("Instanced batches: %zu", stats.instanced_batch_count);
            ui.TextFormat(
                "Instanced objects: %zu", stats.instanced_instance_count);
            ui.TextFormat("Draw reduction: %zu", stats.draw_reduction_count);
            ui.TextFormat(
                "Prepare CPU: %.3f ms", stats.prepare_cpu_time_ms);
            ui.TextFormat(
                "Main wait: %.3f ms", stats.worker_wait_time_ms);
            ui.TextFormat(
                "Auto instancing: %.3f ms",
                stats.auto_instancing_cpu_time_ms);
            ui.TextFormat(
                "Queue high-water: %zu", stats.queue_high_watermark);
            if (stats.fallback && !stats.fallback_reason.empty()) {
                ui.TextFormat(
                    "Fallback: %s", stats.fallback_reason.c_str());
            }
            if (const PerformanceStats* perf =
                    engine.GetPerformanceStats()) {
                const PerformanceSnapshot& snapshot = perf->GetSnapshot();
                ui.TextFormat("FPS: %.1f", snapshot.fps);
                ui.TextFormat(
                    "CPU frame: %.3f ms",
                    snapshot.cpu_frame_time_ms);
            }
        }
        ui.EndWindow();
    });

    float elapsed_time = 0.0f;
    scene->CreateUpdateScript(
        "multithreaded_rendering_controller",
        [&](SceneNode&, float real_delta_time) {
            runtime.Update(engine);
            const float delta_time = runtime.DeltaTime(real_delta_time);
            elapsed_time += delta_time;

            if (applied_object_count != active_object_count) {
                ApplyObjectVisibility(scene, objects, active_object_count);
                applied_object_count = active_object_count;
            }

            if (applied_frustum_culling != frustum_culling) {
                scene->SetFrustumCullingEnabled(frustum_culling);
                for (SceneNodeHandle object_handle : objects) {
                    SceneNode* object = scene->GetNode(object_handle);
                    if (object) {
                        object->SetFrustumCullingEnabled(frustum_culling);
                    }
                }
                applied_frustum_culling = frustum_culling;
            }

            if (animate_objects) {
                const int count = std::min(
                    active_object_count,
                    static_cast<int>(objects.size()));
                for (int i = 0; i < count; ++i) {
                    SceneNode* node =
                        scene->GetNode(objects[static_cast<size_t>(i)]);
                    if (!node) {
                        continue;
                    }
                    const float spin =
                        elapsed_time * (0.35f + 0.0015f * (i % 97));
                    node->GetTransform().SetRotation(
                        Vec3(0.15f * std::sin(spin), spin, 0.0f));
                }
            }

            const IKeyboardDevice* keyboard = input->GetKeyboard();
            if (keyboard->IsKeyDown(KeyCode::Escape)) {
                window->RequestClose();
            }

            const int width = window->GetFramebufferWidth();
            const int height = window->GetFramebufferHeight();
            if (height > 0) {
                camera.SetAspectRatio(
                    static_cast<float>(std::max(1, width)) /
                    static_cast<float>(height));
            }
            scene->SetRenderView(camera);
        });

    engine.Run();

    renderer->WaitIdle();
    std::string report_error;
    if (!runtime.WritePerformanceReport(engine, &report_error)) {
        std::cerr << report_error << "\n";
        return -1;
    }
    return 0;
}
