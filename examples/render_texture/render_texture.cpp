#include "../example_paths.h"

#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/render/render_graph.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

#include <leisure/math/math.h>
#include <leisure/core/logger.h>

#include <cmath>

using namespace leisure;

namespace {

constexpr uint32_t kOffscreenLayer = 1;
constexpr uint32_t kDisplayLayer = 2;

}  // namespace

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);
    EngineConfig config;
    config.window_title = "Leisure Engine - Render Texture";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        return -1;
    }

    IRenderer* renderer = engine.GetRenderer();
    Scene* scene = engine.GetScene();
    ResourceManager resources(engine.GetDevice());

    const ShaderHandle scene_vertex = renderer->LoadShader(
        leisure::examples::ShaderPath(
            argv[0], "simple_color.vert.slang"),
        "main");
    const ShaderHandle scene_fragment = renderer->LoadShader(
        leisure::examples::ShaderPath(
            argv[0], "simple_color.frag.slang"),
        "main");
    const PipelineHandle scene_pipeline =
        renderer->CreateGraphicsPipeline(scene_vertex, scene_fragment);

    const ShaderHandle quad_vertex = renderer->LoadShader(
        leisure::examples::ShaderPath(
            argv[0], "textured_quad.vert.slang"),
        "main");
    const ShaderHandle quad_fragment = renderer->LoadShader(
        leisure::examples::ShaderPath(
            argv[0], "textured_quad.frag.slang"),
        "main");
    const PipelineHandle quad_pipeline =
        renderer->CreateGraphicsPipeline(quad_vertex, quad_fragment);

    auto cube_mesh = resources.CreateProceduralMesh("cube");
    auto sphere_mesh = resources.CreateProceduralMesh("sphere");
    auto quad_mesh = resources.CreateProceduralMesh("quad");
    if (!cube_mesh || !sphere_mesh || !quad_mesh) {
        return -1;
    }
    const MeshHandle cube =
        renderer->CreateMesh(cube_mesh->ToMeshData());
    const MeshHandle sphere =
        renderer->CreateMesh(sphere_mesh->ToMeshData());
    const MeshHandle quad =
        renderer->CreateMesh(quad_mesh->ToMeshData());

    RenderTextureDesc color_desc;
    color_desc.width = 512;
    color_desc.height = 512;
    color_desc.format = RHITextureFormat::R8G8B8A8_UNORM;
    const TextureHandle color_target =
        renderer->CreateRenderTexture(color_desc);
    RenderTextureDesc depth_desc = color_desc;
    depth_desc.format = RHITextureFormat::D32_SFLOAT;
    depth_desc.filter = RHISamplerFilter::Nearest;
    const TextureHandle depth_target =
        renderer->CreateRenderTexture(depth_desc);
    if (color_target == INVALID_TEXTURE ||
        depth_target == INVALID_TEXTURE) {
        return -1;
    }

    auto cube_node = scene->CreateNode("offscreen_cube");
    cube_node->SetMesh(cube);
    cube_node->SetPipeline(scene_pipeline);
    cube_node->SetLayer(kOffscreenLayer);
    cube_node->GetTransform().SetPosition(Vec3(-0.8f, 0.0f, 0.0f));
    MaterialParameters cube_material;
    cube_material.SetVector4(
        "baseColor", Vec4(0.15f, 0.8f, 1.0f, 1.0f));
    cube_node->SetMaterial(cube_material);

    auto sphere_node = scene->CreateNode("offscreen_sphere");
    sphere_node->SetMesh(sphere);
    sphere_node->SetPipeline(scene_pipeline);
    sphere_node->SetLayer(kOffscreenLayer);
    sphere_node->GetTransform().SetPosition(Vec3(0.9f, 0.0f, 0.0f));
    MaterialParameters sphere_material;
    sphere_material.SetVector4(
        "baseColor", Vec4(1.0f, 0.25f, 0.12f, 1.0f));
    sphere_node->SetMaterial(sphere_material);

    auto display = scene->CreateNode("render_texture_display");
    display->SetMesh(quad);
    display->SetPipeline(quad_pipeline);
    display->SetLayer(kDisplayLayer);
    display->GetTransform().SetScale(Vec3(1.75f, 1.75f, 1.0f));
    MaterialParameters display_material;
    // Render textures and loaded textures use the same material API.
    display_material.SetTexture("gTexture", color_target);
    display->SetMaterial(display_material);

    RenderView display_view;
    display_view.layer_mask = LayerBit(kDisplayLayer);
    scene->SetRenderView(display_view);

    FrameParams offscreen_frame;
    const Mat4 projection = PerspectiveRH_ZO(
        Radians(50.0f), 1.0f, 0.1f, 20.0f);
    const Mat4 view = LookAtRH(
        Vec3(0.0f, 1.2f, 4.5f),
        Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
    offscreen_frame.view_proj = projection * view;
    offscreen_frame.camera_pos = Vec3(0.0f, 1.2f, 4.5f);

    float time = 0.0f;
    engine.SetRenderCallback([&](float delta_time) {
        time += delta_time;
        cube_node->GetTransform().SetRotation(
            Vec3(time * 0.7f, time, 0.0f));
        sphere_node->GetTransform().SetPosition(Vec3(
            0.9f, 0.25f * std::sin(time * 1.8f), 0.0f));
        cube_node->SetFrameParams(offscreen_frame);
        sphere_node->SetFrameParams(offscreen_frame);
    });

    engine.SetRenderGraphCallback(
        [&](RenderGraph& graph, const RenderFrameData&) {
            graph.AddPass(
                "Render Texture Scene",
                [&](RenderGraphPassBuilder& builder) {
                    builder.WriteColor(color_target);
                    builder.WriteDepth(depth_target);
                },
                [&](const RenderGraphContext& context) {
                    SceneRenderPassDesc desc;
                    desc.color_target = color_target;
                    desc.depth_target = depth_target;
                    desc.layer_mask = LayerBit(kOffscreenLayer);
                    desc.frame_override = &offscreen_frame;
                    desc.clear_color =
                        Vec4(0.025f, 0.04f, 0.08f, 1.0f);
                    return renderer->RenderScenePass(
                        context.command_buffer,
                        context.image_index, desc);
                });
        });

    engine.Run();
    renderer->DestroyTexture(depth_target);
    renderer->DestroyTexture(color_target);
    return 0;
}
