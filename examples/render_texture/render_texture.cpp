#include "../example_paths.h"
#include "../common/example_runtime_options.h"

#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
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

MeshData MakeDisplayQuad() {
    MeshData quad;
    quad.vertices = {
        {Vec3(-0.85f, -0.85f, 0.5f), Vec3(1.0f), Vec2(0.0f, 1.0f),
         Vec3(0.0f, 0.0f, 1.0f)},
        {Vec3(0.85f, -0.85f, 0.5f), Vec3(1.0f), Vec2(1.0f, 1.0f),
         Vec3(0.0f, 0.0f, 1.0f)},
        {Vec3(0.85f, 0.85f, 0.5f), Vec3(1.0f), Vec2(1.0f, 0.0f),
         Vec3(0.0f, 0.0f, 1.0f)},
        {Vec3(-0.85f, 0.85f, 0.5f), Vec3(1.0f), Vec2(0.0f, 0.0f),
         Vec3(0.0f, 0.0f, 1.0f)},
    };
    quad.indices = {0, 1, 2, 2, 3, 0};
    return quad;
}

}  // namespace

int main(int argc, char* argv[]) {
    auto runtime_options =
        leisure::examples::ParseExampleRuntimeOptions(argc, argv);
    if (!runtime_options.valid) {
        LOG_ERROR("{}", runtime_options.error_message);
        return -1;
    }
    leisure::examples::ExampleRuntime runtime(std::move(runtime_options));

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
    RenderAssetManager* assets = engine.GetRenderAssets();
    Scene* scene = engine.GetScene();

    auto scene_pipeline = assets->LoadMaterialPipeline(
        leisure::examples::ShaderPath(
            argv[0], "simple_color.vert.slang"),
        leisure::examples::ShaderPath(
            argv[0], "simple_color.frag.slang"));

    auto quad_pipeline = assets->LoadMaterialPipeline(
        leisure::examples::ShaderPath(
            argv[0], "textured_quad.vert.slang"),
        leisure::examples::ShaderPath(
            argv[0], "textured_quad.frag.slang"));

    const MeshHandle cube = assets->CreateProceduralMesh("cube");
    const MeshHandle sphere = assets->CreateProceduralMesh("sphere");
    const MeshHandle quad =
        assets->UploadMeshData(MakeDisplayQuad(), "render_texture:display_quad");
    if (scene_pipeline == INVALID_PIPELINE ||
        quad_pipeline == INVALID_PIPELINE ||
        cube == INVALID_MESH || sphere == INVALID_MESH ||
        quad == INVALID_MESH) {
        return -1;
    }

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

    auto cube_node = scene->CreateNodeForSetup("offscreen_cube");
    cube_node->SetMesh(cube);
    cube_node->SetLayer(kOffscreenLayer);
    cube_node->GetTransform().SetPosition(Vec3(-0.8f, 0.0f, 0.0f));
    Material cube_material;
    cube_material.SetPipeline(scene_pipeline);
    cube_material.SetVector4(
        "baseColor", Vec4(0.15f, 0.8f, 1.0f, 1.0f));
    cube_node->SetMaterial(cube_material);

    auto sphere_node = scene->CreateNodeForSetup("offscreen_sphere");
    sphere_node->SetMesh(sphere);
    sphere_node->SetLayer(kOffscreenLayer);
    sphere_node->GetTransform().SetPosition(Vec3(0.9f, 0.0f, 0.0f));
    Material sphere_material;
    sphere_material.SetPipeline(scene_pipeline);
    sphere_material.SetVector4(
        "baseColor", Vec4(1.0f, 0.25f, 0.12f, 1.0f));
    sphere_node->SetMaterial(sphere_material);

    auto display = scene->CreateNodeForSetup("render_texture_display");
    display->SetMesh(quad);
    display->SetFrustumCullingEnabled(false);
    Material display_material;
    display_material.SetPipeline(quad_pipeline);
    // Render textures and loaded textures use the same material API.
    display_material.SetTexture("gTexture", color_target);
    display_material.SetMatrix4("modelMatrix", Mat4(1.0f));
    display->SetMaterial(display_material);

    scene->SetRenderView(
        Mat4(1.0f), Vec3(0.0f), 0.0f, {}, kDefaultLayer);

    const Mat4 projection = PerspectiveRH_ZO(
        Radians(50.0f), 1.0f, 0.1f, 20.0f);
    const Mat4 view = LookAtRH(
        Vec3(0.0f, 1.2f, 4.5f),
        Vec3(0.0f), Vec3(0.0f, 1.0f, 0.0f));
    const Mat4 offscreen_view_projection = projection * view;
    const Vec3 offscreen_camera_position(0.0f, 1.2f, 4.5f);

    float time = 0.0f;
    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        time += runtime.DeltaTime(delta_time);
        cube_node->GetTransform().SetRotation(
            Vec3(time * 0.7f, time, 0.0f));
        sphere_node->GetTransform().SetPosition(Vec3(
            0.9f, 0.25f * std::sin(time * 1.8f), 0.0f));
        cube_node->SetViewProjection(
            offscreen_view_projection, offscreen_camera_position);
        sphere_node->SetViewProjection(
            offscreen_view_projection, offscreen_camera_position);
    });

    engine.SetRenderGraphCallback(
        [&](RenderGraph& graph, const RenderFrameData&) {
            const Vec4 offscreen_clear_color =
                Vec4(0.025f, 0.04f, 0.08f, 1.0f);
            graph.AddPass(
                "Render Texture Scene",
                [&, offscreen_clear_color](
                    RenderGraphPassBuilder& builder) {
                    builder.WriteColor(
                        color_target,
                        RenderGraphAttachmentOps::ClearColorStore(
                            offscreen_clear_color.r,
                            offscreen_clear_color.g,
                            offscreen_clear_color.b,
                            offscreen_clear_color.a));
                    builder.WriteDepth(
                        depth_target,
                        RenderGraphAttachmentOps::ClearDepthStore(1.0f));
                },
                [&, offscreen_clear_color](
                    const RenderGraphContext& context) {
                    SceneRenderPassDesc desc;
                    desc.color_target = color_target;
                    desc.depth_target = depth_target;
                    desc.layer_mask = LayerBit(kOffscreenLayer);
                    desc.SetViewProjection(
                        offscreen_view_projection,
                        offscreen_camera_position, time);
                    desc.clear_color = offscreen_clear_color;
                    desc.color_attachment_ops = context.GetAttachmentOps(
                        RenderGraphResource::Texture(color_target),
                        RenderGraphTextureAccess::ColorAttachment,
                        RenderGraphAttachmentOps::ClearColorStore(
                            offscreen_clear_color.r,
                            offscreen_clear_color.g,
                            offscreen_clear_color.b,
                            offscreen_clear_color.a));
                    desc.depth_attachment_ops = context.GetAttachmentOps(
                        RenderGraphResource::Texture(depth_target),
                        RenderGraphTextureAccess::DepthAttachment,
                        RenderGraphAttachmentOps::ClearDepthStore(1.0f));
                    return renderer->RenderScenePass(
                        context.command_buffer,
                        context.image_index, desc);
                });
        });

    engine.SetUpdateCallback([&](float) {
        runtime.Update(engine);
    });

    engine.Run();
    std::string perf_report_error;
    if (!runtime.WritePerformanceReport(engine, &perf_report_error)) {
        LOG_ERROR("{}", perf_report_error);
        renderer->DestroyTexture(depth_target);
        renderer->DestroyTexture(color_target);
        return -1;
    }
    renderer->DestroyTexture(depth_target);
    renderer->DestroyTexture(color_target);
    return 0;
}
