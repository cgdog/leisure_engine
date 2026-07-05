#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/layer.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/input/input_system.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

#include <leisure/math/math.h>
#include <leisure/core/logger.h>

using namespace leisure;

namespace {

SceneNode* CreateLayeredNode(
    Scene* scene, RenderAssetManager* assets,
    const char* name, const char* mesh_name,
    PipelineHandle pipeline,
    uint32_t layer, const Vec3& position, const Vec3& scale,
    const Vec4& color) {
    const MeshHandle mesh_handle = assets->CreateProceduralMesh(mesh_name);
    if (mesh_handle == INVALID_MESH) {
        return nullptr;
    }

    auto node = scene->CreateNodeForSetup(name);
    node->SetMesh(mesh_handle);
    node->SetLayer(layer);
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
    config.window_title = "Leisure Engine - Split Screen and Layers";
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

    auto pipeline = assets->LoadMaterialPipeline(
        leisure::examples::ShaderPath(argv[0], "simple_color.vert.slang"),
        leisure::examples::ShaderPath(argv[0], "simple_color.frag.slang"));
    if (!pipeline) {
        return -1;
    }

    constexpr uint32_t kSharedLayer = 0;
    constexpr uint32_t kLeftLayer = 1;
    constexpr uint32_t kRightLayer = 2;

    auto floor = CreateLayeredNode(
        scene, assets, "SharedFloor", "cube", pipeline,
        kSharedLayer, Vec3(0.0f, -1.2f, 0.0f),
        Vec3(5.0f, 0.15f, 5.0f),
        Vec4(0.35f, 0.38f, 0.42f, 1.0f));
    auto shared = CreateLayeredNode(
        scene, assets, "SharedCylinder", "cylinder", pipeline,
        kSharedLayer, Vec3(0.0f, -0.15f, 0.0f), Vec3(0.8f),
        Vec4(0.9f, 0.75f, 0.18f, 1.0f));
    auto left_only = CreateLayeredNode(
        scene, assets, "LeftOnlyCube", "cube", pipeline,
        kLeftLayer, Vec3(-1.8f, -0.25f, 0.0f), Vec3(0.8f),
        Vec4(0.9f, 0.18f, 0.15f, 1.0f));
    auto right_only = CreateLayeredNode(
        scene, assets, "RightOnlySphere", "sphere", pipeline,
        kRightLayer, Vec3(1.8f, -0.25f, 0.0f), Vec3(0.9f),
        Vec4(0.15f, 0.45f, 1.0f, 1.0f));
    if (!floor || !shared || !left_only || !right_only) {
        return -1;
    }

    Camera::Config left_config;
    left_config.position = Vec3(0.0f, 2.5f, 7.0f);
    left_config.fov = Radians(52.0f);
    left_config.viewport = RenderViewport{0.0f, 0.0f, 0.5f, 1.0f};
    left_config.layer_mask =
        LayerBit(kSharedLayer) | LayerBit(kLeftLayer);
    Camera left_camera(left_config);
    left_camera.LookAt(Vec3(0.0f, -0.2f, 0.0f));

    Camera::Config right_config;
    right_config.position = Vec3(6.0f, 3.8f, 4.5f);
    right_config.fov = Radians(72.0f);
    right_config.viewport = RenderViewport{0.5f, 0.0f, 0.5f, 1.0f};
    right_config.layer_mask =
        LayerBit(kSharedLayer) | LayerBit(kRightLayer);
    Camera right_camera(right_config);
    right_camera.LookAt(Vec3(0.0f, -0.1f, 0.0f));

    float elapsed = 0.0f;
    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        elapsed += delta_time;
        if (input->GetKeyboard()->IsKeyDown(KeyCode::Escape)) {
            window->RequestClose();
        }

        shared->GetTransform().SetRotation(
            Vec3(0.0f, elapsed * 0.7f, 0.0f));
        left_only->GetTransform().SetRotation(
            Vec3(elapsed * 0.25f, elapsed, 0.0f));
        right_only->GetTransform().SetRotation(
            Vec3(0.0f, -elapsed * 0.8f, 0.0f));

        const int width = window->GetFramebufferWidth();
        const int height = window->GetFramebufferHeight();
        if (height > 0) {
            const float half_aspect =
                (static_cast<float>(width) * 0.5f) /
                static_cast<float>(height);
            left_camera.SetAspectRatio(half_aspect);
            right_camera.SetAspectRatio(half_aspect);
        }
        scene->ClearRenderViews();
        scene->AddRenderView(left_camera);
        scene->AddRenderView(right_camera);
    });

    engine.Run();
    return 0;
}
