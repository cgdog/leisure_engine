#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/input/input_system.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

#include <leisure/math/math.h>
#include <leisure/core/logger.h>

using namespace leisure;

namespace {

std::shared_ptr<SceneNode> CreateColoredNode(
    Scene* scene, IRenderer* renderer, ResourceManager* resources,
    const char* name, const char* mesh_name, PipelineHandle pipeline,
    const Vec3& position, const Vec3& scale,
    const Vec4& color) {
    auto mesh = resources->CreateProceduralMesh(mesh_name);
    if (!mesh) {
        return nullptr;
    }

    const MeshHandle mesh_handle = renderer->CreateMesh(mesh->ToMeshData());
    if (mesh_handle == INVALID_MESH) {
        return nullptr;
    }

    auto node = scene->CreateNode(name);
    node->SetMesh(mesh_handle);
    node->SetPipeline(pipeline);
    node->GetTransform().SetPosition(position);
    node->GetTransform().SetScale(scale);
    MaterialParameters material;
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
    auto* renderer = engine.GetRenderer();
    auto* window = engine.GetWindow();
    auto* input = engine.GetInputSystem();
    ResourceManager resources(engine.GetDevice());

    const ShaderHandle vertex_shader = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "simple_color.vert.slang"),
        "main");
    const ShaderHandle fragment_shader = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "simple_color.frag.slang"),
        "main");
    if (vertex_shader == INVALID_SHADER || fragment_shader == INVALID_SHADER) {
        return -1;
    }

    GraphicsPipelineDesc opaque_desc;
    opaque_desc.vertex_shader = vertex_shader;
    opaque_desc.fragment_shader = fragment_shader;
    const PipelineHandle opaque_pipeline =
        renderer->CreateGraphicsPipeline(opaque_desc);

    GraphicsPipelineDesc transparent_desc = opaque_desc;
    transparent_desc.blend_enable = true;
    transparent_desc.depth_write_enable = false;
    transparent_desc.cull_mode = CullMode::None;
    const PipelineHandle transparent_pipeline =
        renderer->CreateGraphicsPipeline(transparent_desc);
    if (opaque_pipeline == INVALID_PIPELINE ||
        transparent_pipeline == INVALID_PIPELINE) {
        return -1;
    }

    auto floor = CreateColoredNode(
        scene, renderer, &resources, "Floor", "cube", opaque_pipeline,
        Vec3(0.0f, -1.2f, 0.0f), Vec3(5.0f, 0.15f, 5.0f),
        Vec4(0.35f, 0.38f, 0.42f, 1.0f));
    auto opaque_cube = CreateColoredNode(
        scene, renderer, &resources, "OpaqueCube", "cube", opaque_pipeline,
        Vec3(-1.4f, -0.2f, 0.0f), Vec3(0.85f),
        Vec4(0.15f, 0.8f, 0.3f, 1.0f));
    auto far_glass = CreateColoredNode(
        scene, renderer, &resources, "FarGlass", "sphere",
        transparent_pipeline, Vec3(0.9f, -0.15f, -1.0f),
        Vec3(1.15f), Vec4(0.15f, 0.55f, 1.0f, 0.38f));
    auto near_glass = CreateColoredNode(
        scene, renderer, &resources, "NearGlass", "cube",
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
    engine.SetRenderCallback([&](float delta_time) {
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
        scene->SetRenderView(camera.CreateRenderView());
    });

    engine.Run();
    return 0;
}
