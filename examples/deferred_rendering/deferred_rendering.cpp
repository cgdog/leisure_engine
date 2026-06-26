#include "../common/gizmo_utils.h"
#include "../example_paths.h"

#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/render/deferred_rendering.h>
#include <leisure/render/local_shadow_map.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/game_ui.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/spdlog.h>

using namespace leisure;

namespace {

MaterialParameters MakeMaterial(const glm::vec4& color, float roughness,
                                float metallic = 0.0f) {
    MaterialParameters material;
    material.SetVector4("baseColorFactor", color);
    material.SetFloat("metallicFactor", metallic);
    material.SetFloat("roughnessFactor", roughness);
    material.SetFloat("occlusionStrength", 1.0f);
    material.SetFloat("emissiveStrength", 0.0f);
    return material;
}

struct PointLightControls {
    bool enabled = true;
    bool casts_shadow = true;
    glm::vec3 color = glm::vec3(1.0f, 0.52f, 0.28f);
    float intensity = 42.0f;
    float range = 10.0f;
};

struct SpotLightControls {
    bool enabled = true;
    bool casts_shadow = true;
    glm::vec3 color = glm::vec3(0.36f, 0.55f, 1.0f);
    float intensity = 58.0f;
    float range = 16.0f;
    float inner_angle = glm::radians(14.0f);
    float outer_angle = glm::radians(27.0f);
};

struct AreaLightControls {
    bool enabled = true;
    bool casts_shadow = true;
    glm::vec3 color = glm::vec3(0.95f, 0.82f, 0.5f);
    float intensity = 84.0f;
    float range = 13.0f;
};

void DrawPointLightUI(GameUI& ui, const char* label,
                      PointLightControls* controls) {
    ui.Text(label);
    ui.Checkbox((std::string(label) + " enabled").c_str(),
                &controls->enabled);
    ui.Checkbox((std::string(label) + " shadow").c_str(),
                &controls->casts_shadow);
    ui.ColorEdit3((std::string(label) + " color").c_str(),
                  &controls->color);
    ui.SliderFloat((std::string(label) + " intensity").c_str(),
                   &controls->intensity, 0.0f, 120.0f);
    ui.SliderFloat((std::string(label) + " range").c_str(),
                   &controls->range, 1.0f, 28.0f);
}

void DrawSpotLightUI(GameUI& ui, const char* label,
                     SpotLightControls* controls) {
    ui.Text(label);
    ui.Checkbox((std::string(label) + " enabled").c_str(),
                &controls->enabled);
    ui.Checkbox((std::string(label) + " shadow").c_str(),
                &controls->casts_shadow);
    ui.ColorEdit3((std::string(label) + " color").c_str(),
                  &controls->color);
    ui.SliderFloat((std::string(label) + " intensity").c_str(),
                   &controls->intensity, 0.0f, 160.0f);
    ui.SliderFloat((std::string(label) + " range").c_str(),
                   &controls->range, 1.0f, 32.0f);
    ui.SliderAngle((std::string(label) + " inner").c_str(),
                   &controls->inner_angle, 1.0f, 80.0f);
    ui.SliderAngle((std::string(label) + " outer").c_str(),
                   &controls->outer_angle, 1.0f, 85.0f);
}

void DrawAreaLightUI(GameUI& ui, const char* label,
                     AreaLightControls* controls) {
    ui.Text(label);
    ui.Checkbox((std::string(label) + " enabled").c_str(),
                &controls->enabled);
    ui.Checkbox((std::string(label) + " shadow").c_str(),
                &controls->casts_shadow);
    ui.ColorEdit3((std::string(label) + " color").c_str(),
                  &controls->color);
    ui.SliderFloat((std::string(label) + " intensity").c_str(),
                   &controls->intensity, 0.0f, 180.0f);
    ui.SliderFloat((std::string(label) + " range").c_str(),
                   &controls->range, 1.0f, 32.0f);
}

}  // namespace

int main(int argc, char* argv[]) {
    spdlog::set_level(spdlog::level::debug);

    EngineConfig config;
    config.window_title = "Leisure Engine - Deferred Rendering";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_game_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) return -1;

    IRenderer* renderer = engine.GetRenderer();
    Scene* scene = engine.GetScene();
    ResourceManager resources(engine.GetDevice());

    DeferredRendering deferred;
    if (!deferred.Initialize(
            renderer, leisure::examples::ShaderPath(argv[0], ""))) {
        return -1;
    }
    renderer->SetDeferredRendering(&deferred);

    constexpr uint32_t kWorldLayer = 0;
    constexpr uint32_t kGizmoLayer = 1;
    LocalShadowMap local_shadows;
    LocalShadowConfig shadow_config;
    shadow_config.caster_layer_mask = LayerBit(kWorldLayer);
    if (!local_shadows.Initialize(
            engine.GetDevice(), renderer,
            leisure::examples::ShaderPath(argv[0], "csm_depth.vert.slang"),
            shadow_config, engine.GetFramesInFlight())) {
        return -1;
    }

    const ShaderHandle gizmo_vertex = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "gizmo.vert.slang"), "main");
    const ShaderHandle gizmo_fragment = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "deferred_gizmo.frag.slang"),
        "main");
    GraphicsPipelineDesc gizmo_desc =
        example::MakeGizmoPipelineDesc(gizmo_vertex, gizmo_fragment);
    gizmo_desc.color_attachment_format = Format::R16G16B16A16_SFLOAT;
    gizmo_desc.color_attachment_count = 3;
    gizmo_desc.depth_attachment_format = Format::D32_SFLOAT;
    gizmo_desc.depth_write_enable = true;
    gizmo_desc.blend_enable = false;
    const PipelineHandle gizmo_pipeline =
        renderer->CreateGraphicsPipeline(gizmo_desc);
    if (gizmo_pipeline == INVALID_PIPELINE) return -1;

    auto cube_mesh = resources.CreateProceduralMesh("cube");
    auto sphere_mesh = resources.CreateProceduralMesh("sphere");
    auto quad_mesh = resources.CreateProceduralMesh("quad");
    if (!cube_mesh || !sphere_mesh || !quad_mesh) return -1;
    const MeshHandle cube = renderer->CreateMesh(cube_mesh->ToMeshData());
    const MeshHandle sphere = renderer->CreateMesh(sphere_mesh->ToMeshData());
    const MeshHandle quad = renderer->CreateMesh(quad_mesh->ToMeshData());
    const MeshHandle sphere_gizmo =
        renderer->CreateMesh(example::MakeSphereLines());
    const MeshHandle cone_gizmo =
        renderer->CreateMesh(example::MakeConeLines());
    MeshHandle rectangle_gizmo = renderer->CreateMesh(
        example::MakeRectangleAreaInfluenceLines(5.5f, 1.6f, 13.0f));

    std::vector<std::shared_ptr<SceneNode>> nodes;
    auto add_node = [&](const std::string& name, MeshHandle mesh,
                        const glm::vec3& position, const glm::vec3& scale,
                        const glm::vec4& color, float roughness = 0.5f,
                        float metallic = 0.0f) {
        auto node = scene->CreateNode(name);
        node->SetMesh(mesh);
        node->SetPipeline(deferred.GetGeometryPipeline());
        node->SetLayer(kWorldLayer);
        node->GetTransform().SetPosition(position);
        node->GetTransform().SetScale(scale);
        node->SetMaterial(MakeMaterial(color, roughness, metallic));
        nodes.push_back(node);
        return node;
    };

    auto floor = add_node(
        "floor", quad, {0.0f, -0.6f, -3.5f}, {32.0f, 32.0f, 1.0f},
        {0.34f, 0.36f, 0.32f, 1.0f}, 0.8f);
    floor->GetTransform().SetRotation(
        glm::vec3(-glm::half_pi<float>(), 0.0f, 0.0f));

    for (int z = 0; z < 4; ++z) {
        for (int x = 0; x < 5; ++x) {
            const bool use_sphere = (x + z) % 2 == 0;
            const glm::vec3 position(
                (static_cast<float>(x) - 2.0f) * 2.0f,
                use_sphere ? 0.35f : 0.15f,
                -1.5f - static_cast<float>(z) * 2.0f);
            const glm::vec4 color(
                0.25f + 0.15f * x,
                0.25f + 0.12f * z,
                use_sphere ? 0.85f : 0.38f,
                1.0f);
            add_node(
                "deferred_object", use_sphere ? sphere : cube,
                position, glm::vec3(use_sphere ? 0.85f : 1.0f),
                color, 0.35f + 0.08f * z, x == 4 ? 0.45f : 0.0f);
        }
    }

    auto warm_gizmo = example::CreateGizmoNode(
        scene, "warm_point_gizmo", sphere_gizmo, gizmo_pipeline,
        {1.0f, 0.52f, 0.28f, 1.0f}, LayerBit(kGizmoLayer));
    auto spot_gizmo = example::CreateGizmoNode(
        scene, "blue_spot_gizmo", cone_gizmo, gizmo_pipeline,
        {0.36f, 0.55f, 1.0f, 1.0f}, LayerBit(kGizmoLayer));
    auto panel_gizmo = example::CreateGizmoNode(
        scene, "panel_area_gizmo", rectangle_gizmo, gizmo_pipeline,
        {0.95f, 0.82f, 0.5f, 1.0f}, LayerBit(kGizmoLayer));

    AmbientLight ambient;
    ambient.color = glm::vec3(0.08f, 0.09f, 0.11f);
    ambient.intensity = 0.9f;
    scene->SetAmbientLight(ambient);

    bool shadows_enabled = true;
    bool show_light_gizmos = true;
    PointLightControls warm_controls;
    SpotLightControls spot_controls;
    AreaLightControls panel_controls;
    float panel_gizmo_range = panel_controls.range;
    engine.SetUICallback([&](GameUI& ui) {
        ui.SetNextWindowSize(410.0f, 0.0f);
        if (ui.BeginWindow("Deferred Rendering")) {
            ui.Checkbox("Local shadows", &shadows_enabled);
            ui.Checkbox("Show light gizmos", &show_light_gizmos);
            ui.TextFormat("G-buffer: albedo / normal / material");
            ui.TextFormat("Shadow layers: %u",
                          local_shadows.GetRenderedLayerCount());
            ui.Separator();
            DrawPointLightUI(ui, "Warm point", &warm_controls);
            ui.Separator();
            DrawSpotLightUI(ui, "Blue spot", &spot_controls);
            ui.Separator();
            DrawAreaLightUI(ui, "Panel area", &panel_controls);
        }
        ui.EndWindow();
    });

    float time = 0.0f;
    engine.SetRenderCallback([&](float delta_time) {
        time += delta_time;
        const float aspect =
            static_cast<float>(std::max(1u, renderer->GetRenderWidth())) /
            static_cast<float>(std::max(1u, renderer->GetRenderHeight()));
        const glm::vec3 camera_position(0.0f, 5.0f, 10.5f);
        const glm::mat4 view = glm::lookAtRH(
            camera_position, glm::vec3(0.0f, 0.2f, -5.2f),
            glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::mat4 projection = glm::perspectiveRH_ZO(
            glm::radians(50.0f), aspect, 0.1f, 100.0f);

        FrameParams frame;
        frame.view = view;
        frame.projection = projection;
        frame.view_proj = projection * view;
        frame.camera_pos = camera_position;
        frame.time = time;
        scene->SetFrameParams(frame);
        for (auto& node : nodes) node->SetFrameParams(frame);

        scene->ClearDirectionalLights();
        scene->ClearLocalLights();
        scene->GetForwardPlusConfig().enabled = true;
        scene->GetForwardPlusConfig().tile_size = 16;
        scene->GetForwardPlusConfig().max_lights = 128;
        scene->GetForwardPlusConfig().max_lights_per_tile = 64;

        spot_controls.outer_angle =
            std::max(spot_controls.outer_angle, spot_controls.inner_angle);

        PointLight warm;
        warm.position = glm::vec3(
            std::sin(time * 0.9f) * 4.5f, 3.2f,
            -4.0f + std::cos(time * 0.7f) * 2.0f);
        warm.range = warm_controls.range;
        warm.color = warm_controls.color;
        warm.intensity = warm_controls.intensity;
        warm.casts_shadow =
            shadows_enabled && warm_controls.enabled &&
            warm_controls.casts_shadow;
        if (warm_controls.enabled) {
            scene->AddPointLight(warm);
        }

        SpotLight spot;
        spot.position = glm::vec3(-5.0f, 6.0f, 2.0f);
        spot.direction = glm::normalize(glm::vec3(0.7f, -1.0f, -0.8f));
        spot.range = spot_controls.range;
        spot.color = spot_controls.color;
        spot.intensity = spot_controls.intensity;
        spot.inner_cone_angle = spot_controls.inner_angle;
        spot.outer_cone_angle = spot_controls.outer_angle;
        spot.casts_shadow =
            shadows_enabled && spot_controls.enabled &&
            spot_controls.casts_shadow;
        if (spot_controls.enabled) {
            scene->AddSpotLight(spot);
        }

        AreaLight panel;
        panel.shape = AreaLightShape::Rectangle;
        panel.position = glm::vec3(1.0f, 5.0f, -7.5f);
        panel.direction = glm::normalize(glm::vec3(0.0f, -1.0f, 0.2f));
        panel.up = glm::vec3(0.0f, 0.0f, 1.0f);
        panel.width = 5.5f;
        panel.height = 1.6f;
        panel.range = panel_controls.range;
        panel.color = panel_controls.color;
        panel.intensity = panel_controls.intensity;
        panel.casts_shadow =
            shadows_enabled && panel_controls.enabled &&
            panel_controls.casts_shadow;
        if (panel_controls.enabled) {
            scene->AddAreaLight(panel);
        }

        if (std::abs(panel.range - panel_gizmo_range) > 0.001f) {
            const MeshHandle new_gizmo = renderer->CreateMesh(
                example::MakeRectangleAreaInfluenceLines(
                    panel.width, panel.height, panel.range));
            if (new_gizmo != INVALID_MESH) {
                panel_gizmo->SetMesh(new_gizmo);
                if (rectangle_gizmo != INVALID_MESH) {
                    renderer->DestroyMesh(rectangle_gizmo);
                }
                rectangle_gizmo = new_gizmo;
            }
            panel_gizmo_range = panel.range;
        }

        auto update_gizmo =
            [](const std::shared_ptr<SceneNode>& node, bool visible,
               const glm::vec3& position, const glm::quat& rotation,
               const glm::vec3& scale, const glm::vec3& color) {
                node->SetVisible(visible);
                node->GetTransform().SetPosition(position);
                node->GetTransform().SetRotation(rotation);
                node->GetTransform().SetScale(scale);
                node->SetMaterial(
                    example::MakeGizmoMaterial(glm::vec4(color, 1.0f)));
            };
        update_gizmo(
            warm_gizmo, show_light_gizmos && warm_controls.enabled,
            warm.position, glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
            glm::vec3(warm.range), warm.color);
        update_gizmo(
            spot_gizmo, show_light_gizmos && spot_controls.enabled,
            spot.position, example::LookAtDirection(spot.direction),
            glm::vec3(
                std::tan(spot.outer_cone_angle) * spot.range,
                std::tan(spot.outer_cone_angle) * spot.range,
                spot.range),
            spot.color);
        update_gizmo(
            panel_gizmo, show_light_gizmos && panel_controls.enabled,
            panel.position,
            glm::quatLookAtRH(panel.direction, glm::normalize(panel.up)),
            glm::vec3(1.0f),
            panel.color);

        RenderFrameData shadow_frame;
        scene->BuildRenderFrameData(&shadow_frame);
        local_shadows.GetConfig().enabled = shadows_enabled;
        local_shadows.Update(shadow_frame, engine.GetCurrentFrameIndex());
    });

    engine.SetRenderGraphCallback(
        [&](RenderGraph& graph, const RenderFrameData& frame_data) {
            local_shadows.ApplyToMaterial(&deferred.LightingParameters());
            local_shadows.AddRenderGraphPasses(graph, frame_data);
        });

    engine.Run();
    renderer->SetDeferredRendering(nullptr);
    local_shadows.Cleanup();
    deferred.Cleanup();
    return 0;
}
