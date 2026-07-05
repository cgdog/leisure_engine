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

using namespace leisure;

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);

    std::string texture_path = leisure::examples::AssetPath(
        argv[0], "compressed_textures",
        "FlightHelmet_baseColor_basis.ktx2");
    if (argc > 1) {
        texture_path = argv[1];
    }

    EngineConfig config;
    config.application_name = "compressed_texture_quad";
    config.window_title = "Leisure Engine - KTX2 Texture";
    config.window_width = 960;
    config.window_height = 540;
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

    const TextureHandle texture = assets->LoadTexture(texture_path);
    if (texture == INVALID_TEXTURE) {
        LOG_ERROR("Failed to load KTX2 texture: {}", texture_path);
        return -1;
    }

    MaterialPipelineDesc pipeline_desc;
    pipeline_desc.vertex_shader =
        leisure::examples::ShaderPath(argv[0], "textured_quad.vert.slang");
    pipeline_desc.fragment_shader =
        leisure::examples::ShaderPath(argv[0], "textured_quad.frag.slang");
    pipeline_desc.pipeline_state.cull_mode = CullMode::None;
    pipeline_desc.pipeline_state.depth_test_enable = false;
    pipeline_desc.pipeline_state.depth_write_enable = false;
    auto pipeline = assets->LoadMaterialPipeline(pipeline_desc);
    if (!pipeline) {
        LOG_ERROR("Failed to create textured quad pipeline");
        return -1;
    }

    MeshData quad;
    quad.vertices = {
        {Vec3(-0.85f, -0.85f, 0.0f), Vec3(1.0f), Vec2(0.0f, 1.0f),
         Vec3(0.0f, 0.0f, 1.0f)},
        {Vec3(0.85f, -0.85f, 0.0f), Vec3(1.0f), Vec2(1.0f, 1.0f),
         Vec3(0.0f, 0.0f, 1.0f)},
        {Vec3(0.85f, 0.85f, 0.0f), Vec3(1.0f), Vec2(1.0f, 0.0f),
         Vec3(0.0f, 0.0f, 1.0f)},
        {Vec3(-0.85f, 0.85f, 0.0f), Vec3(1.0f), Vec2(0.0f, 0.0f),
         Vec3(0.0f, 0.0f, 1.0f)},
    };
    quad.indices = {0, 1, 2, 2, 3, 0};
    const MeshHandle quad_mesh =
        assets->UploadMeshData(quad, "compressed_texture_quad:quad");
    if (quad_mesh == INVALID_MESH) {
        LOG_ERROR("Failed to upload textured quad mesh");
        return -1;
    }

    auto node = scene->CreateNodeForSetup("ktx2_quad");
    node->SetMesh(quad_mesh);
    Material material;
    material.SetPipeline(pipeline);
    material.SetTexture("gTexture", texture);
    material.SetMatrix4("modelMatrix", Mat4(1.0f));
    node->SetMaterial(material);

    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 0.0f, 2.0f);
    Camera camera(camera_config);
    scene->SetActiveCamera(&camera);

    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float) {
        if (input->GetKeyboard()->IsKeyDown(KeyCode::Escape)) {
            window->RequestClose();
        }
    });

    engine.Run();
    return 0;
}
