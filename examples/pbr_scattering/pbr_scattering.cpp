#include "../example_paths.h"
#include "../common/example_runtime_options.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/logger.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/math/math.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

#include <memory>
#include <utility>

using namespace leisure;

namespace {

SceneNode* CreatePBRNode(
    Scene* scene, RenderAssetManager* assets, const char* name,
    const char* mesh_name, PipelineHandle shader,
    const Vec3& position, const Vec3& scale, const Material& material) {
    const MeshHandle mesh = assets->CreateProceduralMesh(mesh_name);
    if (mesh == INVALID_MESH) {
        LOG_ERROR("Failed to create mesh '{}'", mesh_name);
        return nullptr;
    }

    auto node = scene->CreateNodeForSetup(name);
    node->SetMesh(mesh);
    node->GetTransform().SetPosition(position);
    node->GetTransform().SetScale(scale);

    Material instance_material = material;
    instance_material.SetPipeline(shader);
    node->SetMaterial(instance_material);
    return node;
}

Material MakeOpaquePBR(const Vec4& color, float roughness,
                       float metallic = 0.0f) {
    PBRMaterialDesc desc;
    desc.base_color_factor = color;
    desc.roughness_factor = roughness;
    desc.metallic_factor = metallic;
    return CreatePBRMaterial(desc);
}

Material MakeScatteringPBR(float strength) {
    PBRScatteringMaterialDesc desc;
    desc.base.base_color_factor = Vec4(1.0f, 0.44f, 0.26f, 1.0f);
    desc.base.roughness_factor = 0.74f;
    desc.scattering_color = Vec3(1.0f, 0.34f, 0.16f);
    desc.scattering_strength = strength;
    desc.scattering_power = 2.4f;
    desc.scattering_distortion = 0.45f;
    desc.scattering_wrap = 0.62f;
    desc.scattering_thickness = 0.85f;
    return CreatePBRScatteringMaterial(desc);
}

}  // namespace

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);
    LOG_INFO("=== PBR Scattering Example ===");

    auto runtime_options =
        leisure::examples::ParseExampleRuntimeOptions(argc, argv);
    if (!runtime_options.valid) {
        LOG_ERROR("{}", runtime_options.error_message);
        return -1;
    }
    leisure::examples::ExampleRuntime runtime(
        std::move(runtime_options));

    EngineConfig config;
    config.window_title = "Leisure Engine - PBR Scattering";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        return -1;
    }

    Scene* scene = engine.GetScene();
    RenderAssetManager* assets = engine.GetRenderAssets();
    IWindow* window = engine.GetWindow();
    InputSystem* input = engine.GetInputSystem();

    auto opaque_shader = assets->LoadMaterialPipeline(
        leisure::examples::ShaderPath(argv[0], "pbr.vert.slang"),
        leisure::examples::ShaderPath(argv[0], "pbr.frag.slang"));

    MaterialPipelineDesc scattering_desc;
    scattering_desc.vertex_shader =
        leisure::examples::ShaderPath(argv[0], "pbr.vert.slang");
    scattering_desc.fragment_shader =
        leisure::examples::ShaderPath(argv[0], "pbr_scattering.frag.slang");
    scattering_desc.pipeline_state.cull_mode = CullMode::None;
    auto scattering_shader = assets->LoadMaterialPipeline(scattering_desc);

    if (opaque_shader == INVALID_PIPELINE ||
        scattering_shader == INVALID_PIPELINE) {
        LOG_ERROR("Failed to create PBR scattering shaders");
        return -1;
    }

    const std::string environment_path = leisure::examples::AssetPath(
        argv[0], "pbr_scattering", "environment.hdr");
    if (!engine.LoadEnvironmentMap(environment_path, 512, 0.75f, true)) {
        LOG_WARN("Could not load environment map '{}'", environment_path);
    }

    auto* ambient = scene->CreateLightForSetup(
        "ambient", LightComponentType::Ambient);
    ambient->SetColor(Vec3(0.08f, 0.09f, 0.12f));
    ambient->SetIntensity(0.9f);

    auto* back_light =
        scene->CreateLightForSetup(
            "warm_back_light", LightComponentType::Directional);
    back_light->SetDirection(Vec3(-0.25f, 0.75f, -1.0f));
    back_light->SetColor(Vec3(1.0f, 0.62f, 0.42f));
    back_light->SetIntensity(5.2f);

    auto floor = CreatePBRNode(
        scene, assets, "floor", "cube", opaque_shader,
        Vec3(0.0f, -1.18f, 0.0f), Vec3(5.6f, 0.08f, 4.4f),
        MakeOpaquePBR(Vec4(0.20f, 0.22f, 0.25f, 1.0f), 0.82f));
    auto no_scatter = CreatePBRNode(
        scene, assets, "scattering_strength_0", "sphere", scattering_shader,
        Vec3(-1.65f, -0.25f, 0.0f), Vec3(0.82f),
        MakeScatteringPBR(0.0f));
    auto medium_scatter = CreatePBRNode(
        scene, assets, "scattering_strength_medium", "sphere",
        scattering_shader, Vec3(0.0f, -0.25f, 0.0f), Vec3(0.82f),
        MakeScatteringPBR(0.58f));
    auto strong_scatter = CreatePBRNode(
        scene, assets, "scattering_strength_high", "capsule",
        scattering_shader, Vec3(1.65f, -0.28f, 0.0f), Vec3(0.78f),
        MakeScatteringPBR(0.95f));

    if (!floor || !no_scatter || !medium_scatter || !strong_scatter) {
        return -1;
    }

    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 0.85f, 5.1f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    Camera camera(camera_config);
    camera.LookAt(Vec3(0.0f, -0.18f, 0.0f));
    scene->SetActiveCamera(&camera);

    float time = 0.0f;
    scene->CreateUpdateScript(
        "scattering_controller",
        [&](SceneNode&, float delta_time) {
            const float update_delta_time = runtime.DeltaTime(delta_time);
            time += update_delta_time;
            const IKeyboardDevice* keyboard =
                input ? input->GetKeyboard() : nullptr;
            if (keyboard && keyboard->IsKeyDown(KeyCode::Escape)) {
                window->RequestClose();
            }

            no_scatter->GetTransform().SetRotation(
                Vec3(0.0f, time * 0.35f, 0.0f));
            medium_scatter->GetTransform().SetRotation(
                Vec3(0.0f, time * 0.45f, 0.0f));
            strong_scatter->GetTransform().SetRotation(
                Vec3(time * 0.25f, -time * 0.42f, 0.0f));
        });

    engine.SetUpdateCallback([&](float) {
        runtime.Update(engine);
    });

    engine.Run();

    std::string perf_report_error;
    if (!runtime.WritePerformanceReport(engine, &perf_report_error)) {
        LOG_ERROR("{}", perf_report_error);
        return -1;
    }
    return 0;
}
