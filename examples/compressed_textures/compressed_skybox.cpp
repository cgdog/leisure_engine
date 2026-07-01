#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/logger.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/math/math.h>
#include <leisure/scene/node.h>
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

    ShaderDesc skybox_desc;
    skybox_desc.vertex_shader =
        leisure::examples::ShaderPath(argv[0], "skybox.vert.slang");
    skybox_desc.fragment_shader =
        leisure::examples::ShaderPath(argv[0], "skybox.frag.slang");
    skybox_desc.pipeline_state.cull_mode = CullMode::None;
    skybox_desc.pipeline_state.depth_test_enable = false;
    skybox_desc.pipeline_state.depth_write_enable = false;
    skybox_desc.pipeline_state.depth_compare_op = DepthCompareOp::Always;
    auto skybox_pipeline = assets->LoadMaterialShader(skybox_desc);
    if (!skybox_pipeline) {
        LOG_ERROR("Failed to create skybox pipeline");
        return -1;
    }

    MeshData skybox_mesh;
    skybox_mesh.vertices.resize(3);
    skybox_mesh.vertices[0].position = Vec3(-1.0f, -1.0f, 0.0f);
    skybox_mesh.vertices[1].position = Vec3(3.0f, -1.0f, 0.0f);
    skybox_mesh.vertices[2].position = Vec3(-1.0f, 3.0f, 0.0f);
    const MeshHandle skybox_mesh_handle =
        assets->UploadMeshData(skybox_mesh, "compressed_skybox:triangle");
    if (skybox_mesh_handle == INVALID_MESH) {
        LOG_ERROR("Failed to upload skybox mesh");
        return -1;
    }

    auto skybox_node = scene->CreateNode("ktx2_skybox");
    skybox_node->SetMesh(skybox_mesh_handle);
    Material skybox_material;
    skybox_material.SetShader(skybox_pipeline);
    skybox_material.SetTexture("gSkyboxMap", skybox);
    skybox_material.SetFloat("skyboxIntensity", 1.0f);
    skybox_node->SetMaterial(skybox_material);

    Camera::Config camera_config;
    camera_config.fov = Radians(70.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    camera_config.position = Vec3(0.0f, 0.0f, 1.0f);
    Camera camera(camera_config);
    scene->SetActiveCamera(&camera);

    CameraController::Config controller_config;
    controller_config.mode = CameraControlMode::Orbit;
    controller_config.look_sensitivity = 0.004f;
    controller_config.zoom_sensitivity = 0.5f;
    controller_config.min_distance = 1.0f;
    controller_config.max_distance = 1.0f;
    CameraController camera_controller(&camera, controller_config);
    camera_controller.SetTarget(Vec3(0.0f));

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
        const Mat4 view = camera.GetViewMatrix();
        const Mat4 projection = camera.GetProjectionMatrix();
        skybox_node->SetViewProjection(
            projection * Mat4(Mat3(view)), camera.GetPosition());
    });

    engine.Run();
    return 0;
}
