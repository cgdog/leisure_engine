#include "../example_paths.h"

#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/render/cascaded_shadow_map.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/tool_ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include <leisure/math/math.h>
#include <leisure/core/logger.h>

using namespace leisure;

namespace {

Vec3 DirectionFromAngles(float azimuth, float elevation) {
    const float cos_elevation = std::cos(elevation);
    return Normalize(Vec3(
        cos_elevation * std::sin(azimuth),
        std::sin(elevation),
        cos_elevation * std::cos(azimuth)));
}

}  // namespace

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);

    EngineConfig config;
    config.window_title = "Leisure Engine - Cascaded Directional Shadows";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_tool_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) return -1;

    IRenderer* renderer = engine.GetRenderer();
    RenderAssetManager* assets = engine.GetRenderAssets();
    Scene* scene = engine.GetScene();
    IWindow* window = engine.GetWindow();
    InputSystem* input = engine.GetInputSystem();

    auto scene_pipeline = assets->LoadMaterialPipeline(
        leisure::examples::ShaderPath(argv[0], "csm_scene.vert.slang"),
        leisure::examples::ShaderPath(argv[0], "csm_scene.frag.slang"));
    if (scene_pipeline == INVALID_PIPELINE) return -1;

    CascadedShadowConfig shadow_config;
    CascadedShadowMap shadows;
    if (!shadows.Initialize(
            engine.GetDevice(), renderer,
            leisure::examples::ShaderPath(argv[0], "csm_depth.vert.slang"),
            shadow_config, engine.GetFramesInFlight())) {
        return -1;
    }

    const PipelineHandle compute_pipeline = assets->LoadComputePipeline(
        leisure::examples::ShaderPath(argv[0], "compute_scale.comp.slang"));
    std::array<float, 64> compute_values{};
    compute_values.fill(1.0f);
    const BufferHandle compute_buffer = renderer->CreateBuffer(
        sizeof(compute_values), RHIBufferUsage::Storage, compute_values.data());
    MaterialParameters compute_parameters;
    compute_parameters.SetBuffer("gValues", compute_buffer);
    compute_parameters.SetFloat("multiplier", 1.0f);
    compute_parameters.SetInt(
        "valueCount", static_cast<int32_t>(compute_values.size()));

    const MeshHandle cube_handle = assets->CreateProceduralMesh("cube");
    const MeshHandle sphere_handle = assets->CreateProceduralMesh("sphere");
    const MeshHandle plane_handle = assets->CreateProceduralMesh("quad");
    if (cube_handle == INVALID_MESH || sphere_handle == INVALID_MESH ||
        plane_handle == INVALID_MESH) {
        return -1;
    }

    std::vector<SceneNodeHandle> render_nodes;
    auto create_object = [&](const std::string& name, MeshHandle mesh,
                             const Vec3& position,
                             const Vec3& scale,
                             const Vec4& color) {
        auto node = scene->CreateNodeForSetup(name);
        node->SetMesh(mesh);
        node->GetTransform().SetPosition(position);
        node->GetTransform().SetScale(scale);
        Material material;
        material.SetPipeline(scene_pipeline);
        material.SetVector4("baseColor", color);
        shadows.ApplyToMaterial(&material);
        node->SetMaterial(material);
        render_nodes.push_back(node->GetHandle());
        return node;
    };

    auto ground = create_object(
        "ground", plane_handle, Vec3(0.0f, -0.5f, -10.0f),
        Vec3(50.0f), Vec4(0.34f, 0.38f, 0.31f, 1.0f));
    ground->GetTransform().SetRotation(
        Vec3(-HalfPi<float>(), 0.0f, 0.0f));

    create_object("near_cube", cube_handle, Vec3(-2.5f, 0.5f, 1.0f),
                  Vec3(2.0f), Vec4(0.82f, 0.35f, 0.22f, 1.0f));
    create_object("near_sphere", sphere_handle, Vec3(2.2f, 0.6f, -1.0f),
                  Vec3(2.2f), Vec4(0.22f, 0.48f, 0.82f, 1.0f));
    create_object("middle_tower", cube_handle, Vec3(-4.0f, 2.0f, -10.0f),
                  Vec3(2.2f, 5.0f, 2.2f),
                  Vec4(0.72f, 0.62f, 0.28f, 1.0f));
    create_object("middle_sphere", sphere_handle, Vec3(3.5f, 1.0f, -13.0f),
                  Vec3(3.0f), Vec4(0.32f, 0.72f, 0.48f, 1.0f));
    create_object("far_tower", cube_handle, Vec3(0.0f, 3.0f, -28.0f),
                  Vec3(3.0f, 7.0f, 3.0f),
                  Vec4(0.58f, 0.38f, 0.72f, 1.0f));

    const Vec3 ambient_color(0.12f, 0.14f, 0.18f);
    auto* ambient_light =
        scene->CreateLightForSetup(
            "ambient_light", LightComponentType::Ambient);
    ambient_light->SetColor(ambient_color);

    float light_azimuth = Radians(35.0f);
    float light_elevation = Radians(55.0f);
    float light_intensity = 1.25f;
    const SceneNodeHandle key_light_handle =
        scene->CreateLight("key_light", LightComponentType::Directional);
    if (LightComponent* key_light = scene->GetLight(key_light_handle)) {
        key_light->SetColor(Vec3(1.0f, 0.94f, 0.82f));
    } else {
        return -1;
    }
    float camera_distance = 20.0f;
    float camera_azimuth = 0.35f;
    float camera_elevation = 0.32f;
    const float camera_fov = Radians(55.0f);
    const float near_plane = 0.1f;
    const float far_plane = 100.0f;
    Mat4 current_view(1.0f);
    Vec3 current_light_direction(0.0f, 1.0f, 0.0f);

    engine.SetToolUICallback([&](ToolUI& ui) {
        ui.SetNextWindowSize(330.0f, 0.0f);
        if (ui.BeginWindow("Directional Shadow")) {
            CascadedShadowConfig& settings = shadows.GetConfig();
            ui.Checkbox("Shadows", &settings.enabled);
            ui.Checkbox("Cascade colors", &settings.visualize_cascades);
            int cascade_count = static_cast<int>(settings.cascade_count);
            if (ui.SliderInt("Cascades", &cascade_count, 1, 4)) {
                settings.cascade_count =
                    static_cast<uint32_t>(cascade_count);
            }
            ui.SliderFloat("Split lambda", &settings.split_lambda, 0.0f,
                           1.0f);
            ui.SliderFloat("Shadow distance", &settings.max_distance, 10.0f,
                           90.0f);
            ui.SliderFloat("Depth padding", &settings.depth_padding, 1.0f,
                           50.0f);
            ui.SliderFloat("Bias", &settings.bias, 0.0001f, 0.01f, "%.5f");
            ui.SliderFloat("Normal bias", &settings.normal_bias, 0.0001f,
                           0.02f, "%.5f");
            ui.Separator();
            ui.SliderAngle("Light azimuth", &light_azimuth, -180.0f,
                           180.0f);
            ui.SliderAngle("Light elevation", &light_elevation, 5.0f,
                           85.0f);
            ui.SliderFloat("Intensity", &light_intensity, 0.0f, 3.0f);
            ui.SliderFloat("Camera distance", &camera_distance, 8.0f, 40.0f);
            const auto& splits = shadows.GetCascadeSplits();
            ui.TextFormat("Splits: %.1f / %.1f / %.1f / %.1f", splits[0],
                          splits[1], splits[2], splits[3]);
        }
        ui.EndWindow();
    });

    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        const IKeyboardDevice* keyboard = input->GetKeyboard();
        if (keyboard->IsKeyDown(KeyCode::Left)) {
            camera_azimuth -= delta_time;
        }
        if (keyboard->IsKeyDown(KeyCode::Right)) {
            camera_azimuth += delta_time;
        }
        if (keyboard->IsKeyDown(KeyCode::Up)) {
            camera_elevation = std::min(1.25f, camera_elevation + delta_time);
        }
        if (keyboard->IsKeyDown(KeyCode::Down)) {
            camera_elevation = std::max(0.08f, camera_elevation - delta_time);
        }

        const int width = std::max(1, window->GetFramebufferWidth());
        const int height = std::max(1, window->GetFramebufferHeight());
        const float aspect = static_cast<float>(width) /
            static_cast<float>(std::max(height, 1));
        const Vec3 target(0.0f, 1.0f, -8.0f);
        const Vec3 camera_position = target + Vec3(
            camera_distance * std::cos(camera_elevation) * std::sin(camera_azimuth),
            camera_distance * std::sin(camera_elevation),
            camera_distance * std::cos(camera_elevation) * std::cos(camera_azimuth));
        current_view = LookAtRH(
            camera_position, target, Vec3(0.0f, 1.0f, 0.0f));
        const Mat4 projection =
            PerspectiveRH_ZO(camera_fov, aspect, near_plane, far_plane);

        scene->SetRenderView(projection * current_view, camera_position);

        current_light_direction =
            DirectionFromAngles(light_azimuth, light_elevation);
        if (LightComponent* key_light = scene->GetLight(key_light_handle)) {
            key_light->SetDirection(current_light_direction);
            key_light->SetIntensity(light_intensity);
        }

        for (SceneNodeHandle node_handle : render_nodes) {
            SceneNode* node = scene->GetNode(node_handle);
            if (!node) {
                continue;
            }
            if (Material* material = node->GetMaterial()) {
                material->SetVector3("lightDir", current_light_direction);
                material->SetFloat("lightIntensity", light_intensity);
                material->SetVector3("ambientColor", ambient_color);
            }
        }

        shadows.Update(
            current_view, camera_fov, aspect, near_plane, far_plane,
            current_light_direction, engine.GetCurrentFrameIndex());
        for (SceneNodeHandle node_handle : render_nodes) {
            SceneNode* node = scene->GetNode(node_handle);
            if (node) {
                shadows.ApplyToMaterial(node->GetMaterial());
            }
        }
    });

    engine.SetRenderGraphCallback(
        [&](RenderGraph& graph, const RenderFrameData& frame_data) {
            if (compute_pipeline != INVALID_PIPELINE &&
                compute_buffer != INVALID_BUFFER) {
                graph.AddPass(
                    "Compute Validation",
                    nullptr,
                    [&](const RenderGraphContext& context) {
                        return renderer->DispatchCompute(
                            context.command_buffer, compute_pipeline,
                            1, 1, 1, compute_parameters);
                    });
            }
            shadows.AddRenderGraphPasses(graph, frame_data);
        });

    engine.Run();
    renderer->DestroyBuffer(compute_buffer);
    shadows.Cleanup();
    return 0;
}
