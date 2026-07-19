
#include "../common/example_runtime_options.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/logger.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/math/math.h>
#include <leisure/scene/scene.h>

#include <algorithm>
#include <cmath>

using namespace leisure;

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);

    auto runtime_options =
        leisure::examples::ParseExampleRuntimeOptions(argc, argv);
    if (!runtime_options.valid) {
        LOG_ERROR("{}", runtime_options.error_message);
        return -1;
    }
    leisure::examples::ExampleRuntime runtime(runtime_options);

    std::string skybox_path = "game://compressed_textures/cubemap_yokohama_basis_rd.ktx2";
    if (!runtime_options.positional_args.empty()) {
        skybox_path = runtime_options.positional_args.front();
    }

    EngineConfig config;
    config.application_name = "compressed_skybox";
    config.window_title = "Leisure Engine - KTX2 Skybox";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_performance_stats = true;

    leisure::examples::ApplyExampleRuntimeOptions(runtime.Options(), &config);
    Engine engine;
    if (!engine.Initialize(config)) {
        LOG_ERROR("Failed to initialize engine");
        return -1;
    }

    auto* scene = engine.GetScene();
    auto* assets = engine.GetRenderAssets();
    auto* input = engine.GetInputSystem();
    auto* window = engine.GetWindow();

    const TextureHandle skybox = assets->LoadTexture(skybox_path);
    if (skybox == INVALID_TEXTURE) {
        LOG_ERROR("Failed to load KTX2 skybox: {}", skybox_path);
        return -1;
    }

    auto skybox_node = engine.CreateSkybox(skybox, 1.0f, "ktx2_skybox");
    if (!skybox_node) {
        LOG_ERROR("Failed to create skybox node");
        return -1;
    }

    Camera::Config camera_config;
    camera_config.fov = Radians(70.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    camera_config.position = Vec3(0.0f, 0.0f, 1.0f);
    Camera camera(camera_config);
    scene->SetActiveCamera(&camera);

    CameraController::Config controller_config;
    controller_config.mode = CameraControlMode::Orbit;
    controller_config.enable_movement = false;
    controller_config.look_sensitivity = 0.004f;
    controller_config.zoom_sensitivity = 0.2f;
    controller_config.min_distance = 0.5f;
    controller_config.max_distance = 5.0f;
    auto *camera_controller_node =
        scene->CreateNodeForSetup("camera_controller");
    CameraController *camera_controller =
        camera_controller_node->AddScript<CameraController>(
            &camera, input, controller_config);
    camera_controller->SetTarget(Vec3(0.0f));
    camera_controller->SetDistance(1.0f);

    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        (void)delta_time;
        runtime.Update(engine);
        if (input->GetKeyboard()->IsKeyDown(KeyCode::Escape)) {
            window->RequestClose();
            return;
        }

        const int width = std::max(1, window->GetFramebufferWidth());
        const int height = std::max(1, window->GetFramebufferHeight());
        camera.SetAspectRatio(static_cast<float>(width) /
                              static_cast<float>(height));
    });

    engine.Run();
    std::string perf_report_error;
    if (!runtime.WritePerformanceReport(engine, &perf_report_error)) {
        LOG_ERROR("{}", perf_report_error);
        return -1;
    }
    return 0;
}
