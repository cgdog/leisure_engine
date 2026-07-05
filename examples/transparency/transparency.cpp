#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/input/input_system.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

#include <leisure/math/math.h>
#include <leisure/core/logger.h>

using namespace leisure;

namespace {

SceneNode* CreateColoredNode(
    Scene* scene, RenderAssetManager* assets,
    const char* name, const char* mesh_name,
    PipelineHandle pipeline,
    const Vec3& position, const Vec3& scale,
    const Vec4& color) {
    const MeshHandle mesh_handle = assets->CreateProceduralMesh(mesh_name);
    if (mesh_handle == INVALID_MESH) {
        return nullptr;
    }

    auto node = scene->CreateNodeForSetup(name);
    node->SetMesh(mesh_handle);
    node->GetTransform().SetPosition(position);
    node->GetTransform().SetScale(scale);
    Material material;
    material.SetPipeline(pipeline);
    material.SetVector4("baseColor", color);
    node->SetMaterial(material);
    return node;
}

}  // namespace

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);

    EngineConfig config;
    config.window_title = "Leisure Engine - Transparency";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        return -1;
    }

    auto* scene = engine.GetScene();
    auto* assets = engine.GetRenderAssets();
    auto* window = engine.GetWindow();
    auto* input = engine.GetInputSystem();

    MaterialPipelineDesc opaque_desc;
    opaque_desc.vertex_shader =
        leisure::examples::ShaderPath(argv[0], "simple_color.vert.slang");
    opaque_desc.fragment_shader =
        leisure::examples::ShaderPath(argv[0], "simple_color.frag.slang");
    auto opaque_pipeline =
        assets->LoadMaterialPipeline(opaque_desc);

    MaterialPipelineDesc transparent_desc = opaque_desc;
    transparent_desc.pipeline_state.blend_enable = true;
    transparent_desc.pipeline_state.depth_write_enable = false;
    transparent_desc.pipeline_state.cull_mode = CullMode::None;
    auto transparent_pipeline =
        assets->LoadMaterialPipeline(transparent_desc);
    if (opaque_pipeline == INVALID_PIPELINE ||
        transparent_pipeline == INVALID_PIPELINE) {
        return -1;
    }

    auto floor = CreateColoredNode(
        scene, assets, "Floor", "cube", opaque_pipeline,
        Vec3(0.0f, -1.2f, 0.0f), Vec3(5.0f, 0.15f, 5.0f),
        Vec4(0.35f, 0.38f, 0.42f, 1.0f));
    auto opaque_cube = CreateColoredNode(
        scene, assets, "OpaqueCube", "cube", opaque_pipeline,
        Vec3(-1.4f, -0.2f, 0.0f), Vec3(0.85f),
        Vec4(0.15f, 0.8f, 0.3f, 1.0f));
    auto far_glass = CreateColoredNode(
        scene, assets, "FarGlass", "sphere",
        transparent_pipeline, Vec3(0.9f, -0.15f, -1.0f),
        Vec3(1.15f), Vec4(0.15f, 0.55f, 1.0f, 0.38f));
    auto near_glass = CreateColoredNode(
        scene, assets, "NearGlass", "cube",
        transparent_pipeline, Vec3(0.5f, -0.15f, 1.0f),
        Vec3(0.95f), Vec4(1.0f, 0.25f, 0.2f, 0.42f));
    if (!floor || !opaque_cube || !far_glass || !near_glass) {
        return -1;
    }

    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 2.2f, 7.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    Camera camera(camera_config);
    camera.LookAt(Vec3(0.0f, -0.2f, 0.0f));

    float elapsed = 0.0f;
    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        elapsed += delta_time;
        if (input->GetKeyboard()->IsKeyDown(KeyCode::Escape)) {
            window->RequestClose();
        }

        opaque_cube->GetTransform().SetRotation(
            Vec3(0.0f, elapsed * 0.6f, 0.0f));
        far_glass->GetTransform().SetRotation(
            Vec3(0.0f, -elapsed * 0.45f, 0.0f));
        near_glass->GetTransform().SetRotation(
            Vec3(elapsed * 0.25f, elapsed * 0.7f, 0.0f));

        const int width = window->GetFramebufferWidth();
        const int height = window->GetFramebufferHeight();
        if (height > 0) {
            camera.SetAspectRatio(
                static_cast<float>(width) / static_cast<float>(height));
        }
        scene->SetRenderView(camera);
    });

    engine.Run();
    return 0;
}
