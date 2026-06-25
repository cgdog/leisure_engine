#include "../example_paths.h"

#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/render/post_processing.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/game_ui.h>

#include <array>
#include <algorithm>
#include <span>
#include <string_view>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/spdlog.h>

using namespace leisure;

int main(int argc, char* argv[]) {
    spdlog::set_level(spdlog::level::debug);
    EngineConfig config;
    config.window_title = "Leisure Engine - Post Processing";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_game_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        return -1;
    }

    IRenderer* renderer = engine.GetRenderer();
    Scene* scene = engine.GetScene();
    ResourceManager resources(engine.GetDevice());

    const ShaderHandle vertex = renderer->LoadShader(
        leisure::examples::ShaderPath(
            argv[0], "simple_color.vert.slang"),
        "main");
    const ShaderHandle fragment = renderer->LoadShader(
        leisure::examples::ShaderPath(
            argv[0], "simple_color.frag.slang"),
        "main");
    const PipelineHandle pipeline =
        renderer->CreateGraphicsPipeline(vertex, fragment);

    auto cube_mesh = resources.CreateProceduralMesh("cube");
    auto sphere_mesh = resources.CreateProceduralMesh("sphere");
    if (!cube_mesh || !sphere_mesh) {
        return -1;
    }
    const MeshHandle cube =
        renderer->CreateMesh(cube_mesh->ToMeshData());
    const MeshHandle sphere =
        renderer->CreateMesh(sphere_mesh->ToMeshData());

    struct ObjectDesc {
        MeshHandle mesh;
        glm::vec3 position;
        glm::vec3 scale;
        glm::vec4 color;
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

    std::vector<std::shared_ptr<SceneNode>> nodes;
    for (size_t i = 0; i < objects.size(); ++i) {
        const ObjectDesc& object = objects[i];
        auto node = scene->CreateNode("post_object_" + std::to_string(i));
        node->SetMesh(object.mesh);
        node->SetPipeline(pipeline);
        node->GetTransform().SetPosition(object.position);
        node->GetTransform().SetScale(object.scale);
        MaterialParameters material;
        material.SetVector4("baseColor", object.color);
        node->SetMaterial(material);
        nodes.push_back(node);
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
    if (argc > 1) {
        const std::string preset = argv[1];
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
    engine.SetUICallback([&](GameUI& ui) {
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
    engine.SetRenderCallback([&](float delta_time) {
        time += delta_time;
        for (size_t i = 0; i < nodes.size(); ++i) {
            if (i == 4) {
                continue;
            }
            nodes[i]->GetTransform().SetRotation(glm::vec3(
                time * (0.18f + i * 0.03f),
                time * (0.35f + i * 0.04f), 0.0f));
        }

        const float aspect =
            static_cast<float>(std::max(1u, renderer->GetRenderWidth())) /
            static_cast<float>(std::max(1u, renderer->GetRenderHeight()));
        const glm::vec3 camera_position(0.0f, 2.2f, 11.5f);
        FrameParams frame;
        frame.view_proj = glm::perspectiveRH_ZO(
            glm::radians(52.0f), aspect, 0.1f, 100.0f) *
            glm::lookAtRH(
                camera_position, glm::vec3(0.0f, 0.0f, -1.0f),
                glm::vec3(0.0f, 1.0f, 0.0f));
        frame.camera_pos = camera_position;
        scene->SetFrameParams(frame);
        for (auto& node : nodes) {
            node->SetFrameParams(frame);
        }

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

    engine.Run();
    post_processing.Cleanup();
    return 0;
}
