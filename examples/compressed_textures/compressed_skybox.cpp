#include "../example_paths.h"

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

    std::string skybox_path = leisure::examples::AssetPath(
        argv[0], "compressed_textures",
        "cubemap_yokohama_basis_rd.ktx2");
    if (argc > 1) {
        skybox_path = argv[1];
    }

    EngineConfig config;
    config.application_name = "compressed_skybox";
    config.window_title = "Leisure Engine - KTX2 Skybox";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_performance_stats = true;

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

    float yaw = 0.0f;
    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        if (input->GetKeyboard()->IsKeyDown(KeyCode::Escape)) {
            window->RequestClose();
            return;
        }

        yaw += Radians(6.0f) * delta_time;
        camera.SetPosition(Vec3(std::sin(yaw), 0.1f, std::cos(yaw)));
        camera.LookAt(Vec3(0.0f));

        const int width = std::max(1, window->GetFramebufferWidth());
        const int height = std::max(1, window->GetFramebufferHeight());
        camera.SetAspectRatio(static_cast<float>(width) /
                              static_cast<float>(height));
    });

    engine.Run();
    return 0;
}
