#include "../example_paths.h"
#include "../common/gizmo_utils.h"

#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/render/local_shadow_map.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/game_ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/spdlog.h>

using namespace leisure;

namespace {

MaterialParameters MakeMaterial(const glm::vec4& color, float roughness) {
    MaterialParameters material;
    material.SetVector4("baseColorFactor", color);
    material.SetFloat("metallicFactor", 0.0f);
    material.SetFloat("roughnessFactor", roughness);
    material.SetFloat("occlusionStrength", 1.0f);
    material.SetFloat("emissiveStrength", 0.0f);
    return material;
}

struct PointLightControls {
    bool enabled = true;
    bool casts_shadow = true;
    glm::vec3 color = glm::vec3(1.0f, 0.42f, 0.22f);
    float intensity = 36.0f;
    float range = 9.0f;
};

struct SpotLightControls {
    bool enabled = true;
    bool casts_shadow = true;
    glm::vec3 color = glm::vec3(0.35f, 0.55f, 1.0f);
    float intensity = 50.0f;
    float range = 14.0f;
    float inner_angle = glm::radians(16.0f);
    float outer_angle = glm::radians(28.0f);
};

struct AreaLightControls {
    bool enabled = true;
    bool casts_shadow = true;
    glm::vec3 color = glm::vec3(1.0f);
    float intensity = 40.0f;
    float range = 12.0f;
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
                   &controls->range, 1.0f, 24.0f);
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
    config.window_title = "Leisure Engine - Forward+ Local Lights";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_game_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) return -1;

    IRenderer* renderer = engine.GetRenderer();
    Scene* scene = engine.GetScene();
    ResourceManager resources(engine.GetDevice());

    const ShaderHandle vertex = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "pbr.vert.slang"), "main");
    const ShaderHandle fragment = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "forward_plus_pbr.frag.slang"),
        "main");
    const PipelineHandle pipeline =
        renderer->CreateGraphicsPipeline(vertex, fragment);
    if (pipeline == INVALID_PIPELINE) return -1;

    const ShaderHandle gizmo_vertex = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "gizmo.vert.slang"), "main");
    const ShaderHandle gizmo_fragment = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "gizmo.frag.slang"), "main");
    const PipelineHandle gizmo_pipeline = renderer->CreateGraphicsPipeline(
        example::MakeGizmoPipelineDesc(gizmo_vertex, gizmo_fragment));
    if (gizmo_pipeline == INVALID_PIPELINE) return -1;

    LocalShadowMap local_shadows;
    LocalShadowConfig shadow_config;
    shadow_config.resolution = 1024;
    constexpr uint32_t kWorldLayer = 0;
    constexpr uint32_t kGizmoLayer = 1;
    shadow_config.caster_layer_mask = LayerBit(kWorldLayer);
    if (!local_shadows.Initialize(
            engine.GetDevice(), renderer,
            leisure::examples::ShaderPath(argv[0], "csm_depth.vert.slang"),
            shadow_config, engine.GetFramesInFlight())) {
        return -1;
    }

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
        example::MakeRectangleAreaInfluenceLines(4.0f, 1.3f, 12.0f));
    MeshHandle circle_gizmo = renderer->CreateMesh(
        example::MakeCircleAreaInfluenceLines(1.1f, 9.0f));

    std::vector<std::shared_ptr<SceneNode>> nodes;
    auto add_node = [&](const std::string& name, MeshHandle mesh,
                        const glm::vec3& position,
                        const glm::vec3& scale,
                        const glm::vec4& color) {
        auto node = scene->CreateNode(name);
        node->SetMesh(mesh);
        node->SetPipeline(pipeline);
        node->GetTransform().SetPosition(position);
        node->GetTransform().SetScale(scale);
        node->SetLayer(kWorldLayer);
        node->SetMaterial(MakeMaterial(color, 0.55f));
        nodes.push_back(node);
        return node;
    };

    auto ground = add_node(
        "ground", quad, {0.0f, -0.55f, -3.0f}, {28.0f, 28.0f, 1.0f},
        {0.36f, 0.38f, 0.34f, 1.0f});
    ground->GetTransform().SetRotation(
        glm::vec3(-glm::half_pi<float>(), 0.0f, 0.0f));

    add_node("red_cube", cube, {-3.0f, 0.3f, -2.5f}, {1.4f, 1.4f, 1.4f},
             {0.82f, 0.24f, 0.18f, 1.0f});
    add_node("blue_sphere", sphere, {0.0f, 0.5f, -3.5f},
             {1.6f, 1.6f, 1.6f}, {0.18f, 0.38f, 0.86f, 1.0f});
    add_node("green_cube", cube, {3.0f, 0.1f, -2.0f}, {1.2f, 2.0f, 1.2f},
             {0.26f, 0.72f, 0.34f, 1.0f});
    add_node("back_wall", cube, {0.0f, 2.0f, -8.5f}, {10.0f, 5.0f, 0.4f},
             {0.46f, 0.42f, 0.50f, 1.0f});

    auto point_gizmo = example::CreateGizmoNode(
        scene, "point_light_gizmo", sphere_gizmo, gizmo_pipeline,
        {1.0f, 0.42f, 0.22f, 0.9f}, LayerBit(kGizmoLayer));
    auto spot_gizmo = example::CreateGizmoNode(
        scene, "spot_light_gizmo", cone_gizmo, gizmo_pipeline,
        {0.35f, 0.55f, 1.0f, 0.9f}, LayerBit(kGizmoLayer));
    auto rectangle_light_gizmo = example::CreateGizmoNode(
        scene, "rectangle_area_light_gizmo", rectangle_gizmo, gizmo_pipeline,
        {0.95f, 0.82f, 0.48f, 0.9f}, LayerBit(kGizmoLayer));
    auto circle_light_gizmo = example::CreateGizmoNode(
        scene, "circle_area_light_gizmo", circle_gizmo, gizmo_pipeline,
        {0.45f, 1.0f, 0.7f, 0.9f}, LayerBit(kGizmoLayer));

    AmbientLight ambient;
    ambient.color = glm::vec3(0.08f, 0.09f, 0.11f);
    ambient.intensity = 1.0f;
    scene->SetAmbientLight(ambient);

    bool forward_plus_enabled = true;
    bool shadows_enabled = true;
    bool show_light_gizmos = true;
    PointLightControls point_controls;
    SpotLightControls spot_controls;
    AreaLightControls rectangle_controls;
    rectangle_controls.color = glm::vec3(0.95f, 0.82f, 0.48f);
    rectangle_controls.intensity = 65.0f;
    rectangle_controls.range = 12.0f;
    AreaLightControls circle_controls;
    circle_controls.color = glm::vec3(0.45f, 1.0f, 0.7f);
    circle_controls.intensity = 36.0f;
    circle_controls.range = 9.0f;
    float rectangle_gizmo_range = rectangle_controls.range;
    float circle_gizmo_range = circle_controls.range;

    engine.SetUICallback([&](GameUI& ui) {
        ui.SetNextWindowSize(410.0f, 0.0f);
        if (ui.BeginWindow("Forward+ Lights")) {
            ui.Checkbox("Forward+ tile culling", &forward_plus_enabled);
            ui.Checkbox("Local shadows", &shadows_enabled);
            ui.Checkbox("Show light gizmos", &show_light_gizmos);
            ui.TextFormat("Shadow layers: %u",
                          local_shadows.GetRenderedLayerCount());
            ui.Separator();
            DrawPointLightUI(ui, "Point", &point_controls);
            ui.Separator();
            DrawSpotLightUI(ui, "Spot", &spot_controls);
            ui.Separator();
            DrawAreaLightUI(ui, "Rectangle area", &rectangle_controls);
            ui.Separator();
            DrawAreaLightUI(ui, "Circle area", &circle_controls);
        }
        ui.EndWindow();
    });

    float time = 0.0f;
    engine.SetRenderCallback([&](float delta_time) {
        time += delta_time;
        const float aspect =
            static_cast<float>(std::max(1u, renderer->GetRenderWidth())) /
            static_cast<float>(std::max(1u, renderer->GetRenderHeight()));
        const glm::vec3 camera_position(
            std::sin(time * 0.18f) * 2.5f, 4.2f, 9.0f);
        const glm::mat4 view = glm::lookAtRH(
            camera_position, glm::vec3(0.0f, 0.8f, -3.5f),
            glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::mat4 projection = glm::perspectiveRH_ZO(
            glm::radians(52.0f), aspect, 0.1f, 80.0f);

        FrameParams frame;
        frame.view = view;
        frame.projection = projection;
        frame.view_proj = projection * view;
        frame.camera_pos = camera_position;
        frame.time = time;
        scene->SetFrameParams(frame);
        for (auto& node : nodes) {
            node->SetFrameParams(frame);
        }

        scene->ClearDirectionalLights();
        scene->ClearLocalLights();
        scene->GetForwardPlusConfig().enabled = forward_plus_enabled;
        scene->GetForwardPlusConfig().tile_size = 16;
        scene->GetForwardPlusConfig().max_lights = 128;
        scene->GetForwardPlusConfig().max_lights_per_tile = 64;

        spot_controls.outer_angle =
            std::max(spot_controls.outer_angle, spot_controls.inner_angle);

        PointLight point;
        point.position = glm::vec3(
            std::sin(time) * 3.2f, 2.3f, -3.0f + std::cos(time) * 1.0f);
        point.range = point_controls.range;
        point.color = point_controls.color;
        point.intensity = point_controls.intensity;
        point.casts_shadow =
            shadows_enabled && point_controls.enabled &&
            point_controls.casts_shadow;
        if (point_controls.enabled) {
            scene->AddPointLight(point);
        }

        SpotLight spot;
        spot.position = glm::vec3(-4.0f, 5.0f, 2.0f);
        spot.direction = glm::normalize(glm::vec3(0.6f, -1.0f, -0.7f));
        spot.range = spot_controls.range;
        spot.inner_cone_angle = spot_controls.inner_angle;
        spot.outer_cone_angle = spot_controls.outer_angle;
        spot.color = spot_controls.color;
        spot.intensity = spot_controls.intensity;
        spot.casts_shadow =
            shadows_enabled && spot_controls.enabled &&
            spot_controls.casts_shadow;
        if (spot_controls.enabled) {
            scene->AddSpotLight(spot);
        }

        AreaLight rectangle;
        rectangle.shape = AreaLightShape::Rectangle;
        rectangle.position = glm::vec3(0.0f, 4.0f, -5.5f);
        rectangle.direction = glm::normalize(glm::vec3(0.0f, -1.0f, 0.15f));
        rectangle.up = glm::vec3(0.0f, 0.0f, 1.0f);
        rectangle.width = 4.0f;
        rectangle.height = 1.3f;
        rectangle.range = rectangle_controls.range;
        rectangle.color = rectangle_controls.color;
        rectangle.intensity = rectangle_controls.intensity;
        rectangle.casts_shadow =
            shadows_enabled && rectangle_controls.enabled &&
            rectangle_controls.casts_shadow;
        if (rectangle_controls.enabled) {
            scene->AddAreaLight(rectangle);
        }

        AreaLight circle;
        circle.shape = AreaLightShape::Circle;
        circle.position = glm::vec3(3.4f, 3.0f, -0.5f);
        circle.direction = glm::normalize(glm::vec3(-0.6f, -0.8f, -0.3f));
        circle.width = 2.2f;
        circle.height = 2.2f;
        circle.range = circle_controls.range;
        circle.color = circle_controls.color;
        circle.intensity = circle_controls.intensity;
        circle.casts_shadow =
            shadows_enabled && circle_controls.enabled &&
            circle_controls.casts_shadow;
        if (circle_controls.enabled) {
            scene->AddAreaLight(circle);
        }

        auto rebuild_gizmo_mesh =
            [&](const std::shared_ptr<SceneNode>& node, MeshHandle* handle,
                const MeshData& mesh_data) {
                const MeshHandle new_handle = renderer->CreateMesh(mesh_data);
                if (new_handle == INVALID_MESH) {
                    return;
                }
                node->SetMesh(new_handle);
                if (*handle != INVALID_MESH) {
                    renderer->DestroyMesh(*handle);
                }
                *handle = new_handle;
            };
        if (std::abs(rectangle.range - rectangle_gizmo_range) > 0.001f) {
            rebuild_gizmo_mesh(
                rectangle_light_gizmo, &rectangle_gizmo,
                example::MakeRectangleAreaInfluenceLines(
                    rectangle.width, rectangle.height, rectangle.range));
            rectangle_gizmo_range = rectangle.range;
        }
        if (std::abs(circle.range - circle_gizmo_range) > 0.001f) {
            rebuild_gizmo_mesh(
                circle_light_gizmo, &circle_gizmo,
                example::MakeCircleAreaInfluenceLines(
                    circle.width * 0.5f, circle.range));
            circle_gizmo_range = circle.range;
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
                    example::MakeGizmoMaterial(glm::vec4(color, 0.9f)));
            };
        update_gizmo(
            point_gizmo, show_light_gizmos && point_controls.enabled,
            point.position, glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
            glm::vec3(point.range), point.color);
        update_gizmo(
            spot_gizmo, show_light_gizmos && spot_controls.enabled,
            spot.position, example::LookAtDirection(spot.direction),
            glm::vec3(
                std::tan(spot.outer_cone_angle) * spot.range,
                std::tan(spot.outer_cone_angle) * spot.range,
                spot.range),
            spot.color);
        update_gizmo(
            rectangle_light_gizmo,
            show_light_gizmos && rectangle_controls.enabled,
            rectangle.position, glm::quatLookAtRH(
                rectangle.direction, glm::normalize(rectangle.up)),
            glm::vec3(1.0f),
            rectangle.color);
        update_gizmo(
            circle_light_gizmo, show_light_gizmos && circle_controls.enabled,
            circle.position, example::LookAtDirection(circle.direction),
            glm::vec3(1.0f),
            circle.color);

        RenderFrameData shadow_frame;
        scene->BuildRenderFrameData(&shadow_frame);
        local_shadows.GetConfig().enabled = shadows_enabled;
        local_shadows.Update(shadow_frame, engine.GetCurrentFrameIndex());
        for (auto& node : nodes) {
            local_shadows.ApplyToMaterial(&node->GetMaterial());
        }
    });

    engine.SetRenderGraphCallback(
        [&](RenderGraph& graph, const RenderFrameData& frame_data) {
            local_shadows.AddRenderGraphPasses(graph, frame_data);
        });

    engine.Run();
    local_shadows.Cleanup();
    return 0;
}
