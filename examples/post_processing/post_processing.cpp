#include "../example_paths.h"
#include "../common/example_runtime_options.h"

#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/render/post_processing.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/tool_ui.h>

#include <array>
#include <algorithm>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <leisure/math/math.h>
#include <leisure/core/logger.h>

using namespace leisure;

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);
    auto runtime_options =
        leisure::examples::ParseExampleRuntimeOptions(argc, argv);
    if (!runtime_options.valid) {
        LOG_ERROR("{}", runtime_options.error_message);
        return -1;
    }
    leisure::examples::ExampleRuntime runtime(
        std::move(runtime_options));

    EngineConfig config;
    config.window_title = "Leisure Engine - Post Processing";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_tool_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        return -1;
    }

    IRenderer* renderer = engine.GetRenderer();
    RenderAssetManager* assets = engine.GetRenderAssets();
    Scene* scene = engine.GetScene();

    auto pipeline = assets->LoadMaterialPipeline(
        leisure::examples::ShaderPath(
            argv[0], "simple_color.vert.slang"),
        leisure::examples::ShaderPath(
            argv[0], "simple_color.frag.slang"));

    const MeshHandle cube = assets->CreateProceduralMesh("cube");
    const MeshHandle sphere = assets->CreateProceduralMesh("sphere");
    if (!pipeline || cube == INVALID_MESH ||
        sphere == INVALID_MESH) {
        return -1;
    }

    struct ObjectDesc {
        MeshHandle mesh;
        Vec3 position;
        Vec3 scale;
        Vec4 color;
    };
    const std::array<ObjectDesc, 7> objects = {{
        {sphere, {-3.2f, 1.3f, -1.0f}, {1.2f, 1.2f, 1.2f},
         {5.5f, 1.1f, 0.25f, 1.0f}},
        {cube, {-1.2f, 0.0f, 0.0f}, {1.4f, 1.4f, 1.4f},
         {0.15f, 1.2f, 4.5f, 1.0f}},
        {sphere, {1.3f, 0.8f, -0.8f}, {1.5f, 1.5f, 1.5f},
         {3.8f, 0.2f, 1.1f, 1.0f}},
        {cube, {3.6f, -0.2f, -1.8f}, {1.0f, 2.2f, 1.0f},
         {0.2f, 3.5f, 0.7f, 1.0f}},
        {cube, {0.0f, -2.1f, -2.0f}, {9.0f, 0.35f, 4.0f},
         {0.18f, 0.22f, 0.3f, 1.0f}},
        {sphere, {-4.5f, -1.1f, -3.0f}, {0.55f, 0.55f, 0.55f},
         {7.0f, 2.4f, 0.3f, 1.0f}},
        {sphere, {4.7f, 1.8f, -4.0f}, {0.65f, 0.65f, 0.65f},
         {0.3f, 2.0f, 6.0f, 1.0f}},
    }};

    std::vector<SceneNodeHandle> nodes;
    for (size_t i = 0; i < objects.size(); ++i) {
        const ObjectDesc& object = objects[i];
        auto node = scene->CreateNodeForSetup("post_object_" + std::to_string(i));
        node->SetMesh(object.mesh);
        node->GetTransform().SetPosition(object.position);
        node->GetTransform().SetScale(object.scale);
        Material material;
        material.SetPipeline(pipeline);
        material.SetVector4("baseColor", object.color);
        node->SetMaterial(material);
        nodes.push_back(node->GetHandle());
    }

    PostProcessing post_processing;
    if (!post_processing.Initialize(
            renderer,
            leisure::examples::ShaderPath(argv[0], "post_processing"))) {
        return -1;
    }
    CustomPostProcessDesc custom_desc;
    custom_desc.name = "Chromatic Aberration";
    custom_desc.fragment_shader = leisure::examples::ShaderPath(
        argv[0], "post_processing/custom_chromatic.frag.slang");
    custom_desc.parameters.SetFloat("strength", 1.5f);
    const PostProcessEffectHandle custom_effect =
        post_processing.AddCustomEffect(custom_desc);

    bool post_enabled = true;
    bool bloom_enabled = true;
    bool vignette_enabled = true;
    bool tone_mapping_enabled = true;
    bool custom_enabled = true;
    float custom_strength = 1.5f;
    int tone_operator = 1;
    if (!runtime.Options().positional_args.empty()) {
        const std::string& preset = runtime.Options().positional_args[0];
        if (preset == "none") {
            bloom_enabled = false;
            vignette_enabled = false;
            tone_mapping_enabled = false;
            custom_enabled = false;
        } else if (preset == "tone") {
            bloom_enabled = false;
            vignette_enabled = false;
            tone_mapping_enabled = true;
            custom_enabled = false;
        } else if (preset == "vignette-tone") {
            bloom_enabled = false;
            vignette_enabled = true;
            tone_mapping_enabled = true;
            custom_enabled = false;
        }
    }
    engine.SetToolUICallback([&](ToolUI& ui) {
        ui.SetNextWindowSize(350.0f, 0.0f);
        if (ui.BeginWindow("Post Processing")) {
            ui.Checkbox("Enable post processing", &post_enabled);
            ui.Separator();
            ui.Checkbox("Bloom", &bloom_enabled);
            ui.SliderFloat(
                "Bloom threshold",
                &post_processing.Bloom().threshold, 0.0f, 4.0f);
            ui.SliderFloat(
                "Bloom intensity",
                &post_processing.Bloom().intensity, 0.0f, 3.0f);
            ui.SliderFloat(
                "Bloom radius",
                &post_processing.Bloom().radius, 0.25f, 4.0f);
            ui.SliderFloat(
                "Bloom resolution",
                &post_processing.Bloom().resolution_scale, 0.25f, 1.0f);
            ui.Separator();
            ui.Checkbox("Vignette", &vignette_enabled);
            ui.SliderFloat(
                "Vignette intensity",
                &post_processing.Vignette().intensity, 0.0f, 1.0f);
            ui.SliderFloat(
                "Vignette smoothness",
                &post_processing.Vignette().smoothness, 0.05f, 1.0f);
            ui.Separator();
            ui.Checkbox("Custom chromatic", &custom_enabled);
            ui.SliderFloat(
                "Chromatic strength", &custom_strength, 0.0f, 5.0f);
            ui.Separator();
            ui.Checkbox("Tone mapping", &tone_mapping_enabled);
            ui.SliderFloat(
                "Exposure",
                &post_processing.ToneMapping().exposure, 0.1f, 3.0f);
            constexpr std::array<std::string_view, 2> operators = {
                "Reinhard", "ACES",
            };
            ui.Combo(
                "Tone operator", &tone_operator,
                std::span<const std::string_view>(operators));
            ui.Text("Order: Bloom -> Custom -> Vignette -> Tone Mapping");
        }
        ui.EndWindow();
    });

    float time = 0.0f;
    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        const float update_delta_time = runtime.DeltaTime(delta_time);
        time += update_delta_time;
        for (size_t i = 0; i < nodes.size(); ++i) {
            if (i == 4) {
                continue;
            }
            SceneNode* node = scene->GetNode(nodes[i]);
            if (!node) {
                continue;
            }
            node->GetTransform().SetRotation(Vec3(
                time * (0.18f + i * 0.03f),
                time * (0.35f + i * 0.04f), 0.0f));
        }

        const float aspect =
            static_cast<float>(std::max(1u, renderer->GetRenderWidth())) /
            static_cast<float>(std::max(1u, renderer->GetRenderHeight()));
        const Vec3 camera_position(0.0f, 2.2f, 11.5f);
        scene->SetRenderView(
            PerspectiveRH_ZO(Radians(52.0f), aspect, 0.1f, 100.0f) *
                LookAtRH(
                    camera_position, Vec3(0.0f, 0.0f, -1.0f),
                    Vec3(0.0f, 1.0f, 0.0f)),
            camera_position, time);

        post_processing.SetEnabled(post_enabled);
        post_processing.Bloom().enabled = bloom_enabled;
        post_processing.Vignette().enabled = vignette_enabled;
        post_processing.ToneMapping().enabled = tone_mapping_enabled;
        post_processing.ToneMapping().operator_type =
            static_cast<ToneMappingOperator>(tone_operator);
        post_processing.SetCustomEffectEnabled(
            custom_effect, custom_enabled);
        if (MaterialParameters* parameters =
                post_processing.GetCustomEffectParameters(custom_effect)) {
            parameters->SetFloat("strength", custom_strength);
        }
    });

    engine.SetUpdateCallback([&](float) {
        runtime.Update(engine);
    });

    engine.Run();

    std::string perf_report_error;
    const bool wrote_perf_report =
        runtime.WritePerformanceReport(engine, &perf_report_error);
    post_processing.Cleanup();
    if (!wrote_perf_report) {
        LOG_ERROR("{}", perf_report_error);
        return -1;
    }
    return 0;
}
