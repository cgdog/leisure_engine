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

#include <cmath>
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

}  // namespace

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);
    LOG_INFO("=== PBR Refraction Example ===");

    auto runtime_options =
        leisure::examples::ParseExampleRuntimeOptions(argc, argv);
    if (!runtime_options.valid) {
        LOG_ERROR("{}", runtime_options.error_message);
        return -1;
    }
    leisure::examples::ExampleRuntime runtime(
        std::move(runtime_options));

    EngineConfig config;
    config.window_title = "Leisure Engine - PBR Refraction";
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

    MaterialPipelineDesc refraction_desc;
    refraction_desc.vertex_shader =
        leisure::examples::ShaderPath(argv[0], "pbr.vert.slang");
    refraction_desc.fragment_shader =
        leisure::examples::ShaderPath(argv[0], "pbr_refraction.frag.slang");
    refraction_desc.pipeline_state.blend_enable = true;
    refraction_desc.pipeline_state.depth_write_enable = false;
    refraction_desc.pipeline_state.cull_mode = CullMode::None;
    auto refraction_shader = assets->LoadMaterialPipeline(refraction_desc);

    if (opaque_shader == INVALID_PIPELINE ||
        refraction_shader == INVALID_PIPELINE) {
        LOG_ERROR("Failed to create PBR refraction shaders");
        return -1;
    }

    const std::string environment_path = leisure::examples::AssetPath(
        argv[0], "pbr_refraction", "environment.hdr");
    if (!engine.LoadEnvironmentMap(environment_path, 512, 1.15f, true)) {
        LOG_WARN("Could not load environment map '{}'", environment_path);
    }

    auto* ambient = scene->CreateLightForSetup(
        "ambient", LightComponentType::Ambient);
    ambient->SetColor(Vec3(0.10f, 0.12f, 0.16f));
    ambient->SetIntensity(1.0f);

    auto* key = scene->CreateLightForSetup(
        "key_light", LightComponentType::Directional);
    key->SetDirection(Vec3(0.45f, 1.0f, 0.65f));
    key->SetColor(Vec3(1.0f, 0.96f, 0.90f));
    key->SetIntensity(3.8f);

    auto floor = CreatePBRNode(
        scene, assets, "floor", "cube", opaque_shader,
        Vec3(0.0f, -1.18f, 0.0f), Vec3(5.2f, 0.08f, 4.6f),
        MakeOpaquePBR(Vec4(0.24f, 0.27f, 0.30f, 1.0f), 0.78f));
    auto blue_block = CreatePBRNode(
        scene, assets, "blue_block", "cube", opaque_shader,
        Vec3(-1.35f, -0.35f, -1.05f), Vec3(0.55f, 1.35f, 0.55f),
        MakeOpaquePBR(Vec4(0.08f, 0.44f, 1.0f, 1.0f), 0.42f));
    auto coral_block = CreatePBRNode(
        scene, assets, "coral_block", "cube", opaque_shader,
        Vec3(1.35f, -0.32f, -1.2f), Vec3(0.55f, 1.42f, 0.55f),
        MakeOpaquePBR(Vec4(1.0f, 0.24f, 0.15f, 1.0f), 0.5f));
    auto gold_sphere = CreatePBRNode(
        scene, assets, "gold_sphere", "sphere", opaque_shader,
        Vec3(0.0f, -0.55f, -1.45f), Vec3(0.52f),
        MakeOpaquePBR(Vec4(1.0f, 0.72f, 0.18f, 1.0f), 0.28f, 0.7f));

    PBRRefractionMaterialDesc glass_desc;
    glass_desc.base.base_color_factor = Vec4(0.66f, 0.88f, 1.0f, 0.52f);
    glass_desc.base.roughness_factor = 0.08f;
    glass_desc.refraction_tint = Vec3(0.72f, 0.92f, 1.0f);
    glass_desc.refraction_strength = 0.88f;
    glass_desc.index_of_refraction = 1.46f;
    glass_desc.thickness = 0.7f;
    glass_desc.attenuation_distance = 1.8f;
    glass_desc.refraction_lod_bias = 0.0f;
    auto glass = CreatePBRNode(
        scene, assets, "refractive_glass", "sphere", refraction_shader,
        Vec3(0.0f, -0.2f, 0.42f), Vec3(1.05f),
        CreatePBRRefractionMaterial(glass_desc));

    if (!floor || !blue_block || !coral_block || !gold_sphere || !glass) {
        return -1;
    }

    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 0.85f, 5.3f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    Camera camera(camera_config);
    camera.LookAt(Vec3(0.0f, -0.25f, -0.25f));
    scene->SetActiveCamera(&camera);

    float time = 0.0f;
    scene->CreateUpdateScript(
        "refraction_controller",
        [&](SceneNode&, float delta_time) {
            const float update_delta_time = runtime.DeltaTime(delta_time);
            time += update_delta_time;
            const IKeyboardDevice* keyboard =
                input ? input->GetKeyboard() : nullptr;
            if (keyboard && keyboard->IsKeyDown(KeyCode::Escape)) {
                window->RequestClose();
            }

            blue_block->GetTransform().SetRotation(
                Vec3(0.0f, time * 0.45f, 0.0f));
            coral_block->GetTransform().SetRotation(
                Vec3(0.0f, -time * 0.38f, 0.0f));
            gold_sphere->GetTransform().SetPosition(
                Vec3(0.0f, -0.55f + 0.15f * std::sin(time * 1.4f), -1.45f));
            glass->GetTransform().SetRotation(
                Vec3(time * 0.25f, time * 0.52f, 0.0f));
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
