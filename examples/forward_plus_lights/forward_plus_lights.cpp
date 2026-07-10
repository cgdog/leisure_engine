#include "../example_paths.h"
#include "../common/gizmo_utils.h"

#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/render/local_shadow_map.h>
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

struct PointLightControls {
    bool enabled = true;
    bool casts_shadow = true;
    Vec3 color = Vec3(1.0f, 0.42f, 0.22f);
    float intensity = 36.0f;
    float range = 9.0f;
};

struct SpotLightControls {
    bool enabled = true;
    bool casts_shadow = true;
    Vec3 color = Vec3(0.35f, 0.55f, 1.0f);
    float intensity = 50.0f;
    float range = 14.0f;
    float inner_angle = Radians(16.0f);
    float outer_angle = Radians(28.0f);
};

struct AreaLightControls {
    bool enabled = true;
    bool casts_shadow = true;
    Vec3 color = Vec3(1.0f);
    float intensity = 40.0f;
    float range = 12.0f;
};

void DrawPointLightUI(ToolUI& ui, const char* label,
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

void DrawSpotLightUI(ToolUI& ui, const char* label,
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

void DrawAreaLightUI(ToolUI& ui, const char* label,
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
    SetLogLevel(LogLevel::Debug);

    EngineConfig config;
    config.window_title = "Leisure Engine - Forward+ Local Lights";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_tool_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) return -1;

    IRenderer* renderer = engine.GetRenderer();
    RenderAssetManager* assets = engine.GetRenderAssets();
    Scene* scene = engine.GetScene();

    auto pipeline = assets->LoadMaterialPipeline(
        leisure::examples::ShaderPath(argv[0], "pbr.vert.slang"),
        leisure::examples::ShaderPath(argv[0], "forward_plus_pbr.frag.slang")
    );
    if (!pipeline) return -1;

    MaterialPipelineDesc gizmo_desc;
    gizmo_desc.vertex_shader =
        leisure::examples::ShaderPath(argv[0], "gizmo.vert.slang");
    gizmo_desc.fragment_shader =
        leisure::examples::ShaderPath(argv[0], "gizmo.frag.slang");
    gizmo_desc.pipeline_state =
        example::MakeGizmoPipelineDesc(INVALID_SHADER, INVALID_SHADER);
    auto gizmo_pipeline = assets->LoadMaterialPipeline(gizmo_desc);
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

    const MeshHandle cube = assets->CreateProceduralMesh("cube");
    const MeshHandle sphere = assets->CreateProceduralMesh("sphere");
    const MeshHandle quad = assets->CreateProceduralMesh("quad");
    if (cube == INVALID_MESH || sphere == INVALID_MESH ||
        quad == INVALID_MESH) {
        return -1;
    }
    const MeshHandle sphere_gizmo =
        assets->UploadMeshData(example::MakeSphereLines());
    const MeshHandle cone_gizmo =
        assets->UploadMeshData(example::MakeConeLines());
    MeshHandle rectangle_gizmo = assets->UploadMeshData(
        example::MakeRectangleAreaInfluenceLines(4.0f, 1.3f, 12.0f));
    MeshHandle circle_gizmo = assets->UploadMeshData(
        example::MakeCircleAreaInfluenceLines(1.1f, 9.0f));

    std::vector<SceneNodeHandle> nodes;
    auto add_node = [&](const std::string& name, MeshHandle mesh,
                        const Vec3& position,
                        const Vec3& scale,
                        const Vec4& color) {
        auto node = scene->CreateNodeForSetup(name);
        node->SetMesh(mesh);
        node->GetTransform().SetPosition(position);
        node->GetTransform().SetScale(scale);
        node->SetLayer(kWorldLayer);
        Material material = CreatePBRMaterial(color, 0.55f);
        material.SetPipeline(pipeline);
        node->SetMaterial(material);
        nodes.push_back(node->GetHandle());
        return node;
    };

    auto ground = add_node(
        "ground", quad, {0.0f, -0.55f, -3.0f}, {28.0f, 28.0f, 1.0f},
        {0.36f, 0.38f, 0.34f, 1.0f});
    ground->GetTransform().SetRotation(
        Vec3(-HalfPi<float>(), 0.0f, 0.0f));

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

    auto* ambient_light =
        scene->CreateLightForSetup(
            "ambient_light", LightComponentType::Ambient);
    ambient_light->SetColor(Vec3(0.08f, 0.09f, 0.11f));
    ambient_light->SetIntensity(1.0f);

    bool forward_plus_enabled = true;
    bool shadows_enabled = true;
    bool show_light_gizmos = true;
    PointLightControls point_controls;
    SpotLightControls spot_controls;
    AreaLightControls rectangle_controls;
    rectangle_controls.color = Vec3(0.95f, 0.82f, 0.48f);
    rectangle_controls.intensity = 65.0f;
    rectangle_controls.range = 12.0f;
    AreaLightControls circle_controls;
    circle_controls.color = Vec3(0.45f, 1.0f, 0.7f);
    circle_controls.intensity = 36.0f;
    circle_controls.range = 9.0f;
    const SceneNodeHandle point_light_handle =
        scene->CreateLight("point_light", LightComponentType::Point);
    const SceneNodeHandle spot_light_handle =
        scene->CreateLight("spot_light", LightComponentType::Spot);
    const SceneNodeHandle rectangle_light_handle =
        scene->CreateLight("rectangle_area_light", LightComponentType::Area);
    const SceneNodeHandle circle_light_handle =
        scene->CreateLight("circle_area_light", LightComponentType::Area);
    if (!point_light_handle || !spot_light_handle ||
        !rectangle_light_handle || !circle_light_handle) {
        return -1;
    }
    float rectangle_gizmo_range = rectangle_controls.range;
    float circle_gizmo_range = circle_controls.range;

    engine.SetToolUICallback([&](ToolUI& ui) {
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
    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        time += delta_time;
        const float aspect =
            static_cast<float>(std::max(1u, renderer->GetRenderWidth())) /
            static_cast<float>(std::max(1u, renderer->GetRenderHeight()));
        const Vec3 camera_position(
            std::sin(time * 0.18f) * 2.5f, 4.2f, 9.0f);
        const Mat4 view = LookAtRH(
            camera_position, Vec3(0.0f, 0.8f, -3.5f),
            Vec3(0.0f, 1.0f, 0.0f));
        const Mat4 projection = PerspectiveRH_ZO(
            Radians(52.0f), aspect, 0.1f, 80.0f);

        scene->SetRenderView(projection * view, camera_position, time);

        scene->GetForwardPlusConfig().enabled = forward_plus_enabled;
        scene->GetForwardPlusConfig().tile_size = 16;
        scene->GetForwardPlusConfig().max_lights = 128;
        scene->GetForwardPlusConfig().max_lights_per_tile = 64;

        spot_controls.outer_angle =
            std::max(spot_controls.outer_angle, spot_controls.inner_angle);

        const Vec3 point_position(
            std::sin(time) * 3.2f, 2.3f,
            -3.0f + std::cos(time) * 1.0f);
        const Vec3 spot_position(-4.0f, 5.0f, 2.0f);
        const Vec3 spot_direction = Normalize(Vec3(0.6f, -1.0f, -0.7f));
        const Vec3 rectangle_position(0.0f, 4.0f, -5.5f);
        const Vec3 rectangle_direction =
            Normalize(Vec3(0.0f, -1.0f, 0.15f));
        const Vec3 rectangle_up(0.0f, 0.0f, 1.0f);
        const float rectangle_width = 4.0f;
        const float rectangle_height = 1.3f;
        const Vec3 circle_position(3.4f, 3.0f, -0.5f);
        const Vec3 circle_direction =
            Normalize(Vec3(-0.6f, -0.8f, -0.3f));
        const float circle_diameter = 2.2f;

        LightComponent* point_light =
            scene->GetLight(point_light_handle);
        LightComponent* spot_light =
            scene->GetLight(spot_light_handle);
        LightComponent* rectangle_light =
            scene->GetLight(rectangle_light_handle);
        LightComponent* circle_light =
            scene->GetLight(circle_light_handle);
        if (!point_light || !spot_light ||
            !rectangle_light || !circle_light) {
            return;
        }

        point_light->SetEnabled(point_controls.enabled);
        point_light->SetPosition(point_position);
        point_light->SetRange(point_controls.range);
        point_light->SetColor(point_controls.color);
        point_light->SetIntensity(point_controls.intensity);
        point_light->SetCastsShadow(
            shadows_enabled && point_controls.enabled &&
            point_controls.casts_shadow);

        spot_light->SetEnabled(spot_controls.enabled);
        spot_light->SetPosition(spot_position);
        spot_light->SetDirection(spot_direction);
        spot_light->SetRange(spot_controls.range);
        spot_light->SetSpotConeAngles(
            spot_controls.inner_angle, spot_controls.outer_angle);
        spot_light->SetColor(spot_controls.color);
        spot_light->SetIntensity(spot_controls.intensity);
        spot_light->SetCastsShadow(
            shadows_enabled && spot_controls.enabled &&
            spot_controls.casts_shadow);

        rectangle_light->SetEnabled(rectangle_controls.enabled);
        rectangle_light->SetAreaShape(AreaLightShape::Rectangle);
        rectangle_light->SetPosition(rectangle_position);
        rectangle_light->SetDirection(rectangle_direction);
        rectangle_light->SetAreaUp(rectangle_up);
        rectangle_light->SetAreaSize(rectangle_width, rectangle_height);
        rectangle_light->SetRange(rectangle_controls.range);
        rectangle_light->SetColor(rectangle_controls.color);
        rectangle_light->SetIntensity(rectangle_controls.intensity);
        rectangle_light->SetCastsShadow(
            shadows_enabled && rectangle_controls.enabled &&
            rectangle_controls.casts_shadow);

        circle_light->SetEnabled(circle_controls.enabled);
        circle_light->SetAreaShape(AreaLightShape::Circle);
        circle_light->SetPosition(circle_position);
        circle_light->SetDirection(circle_direction);
        circle_light->SetAreaSize(circle_diameter, circle_diameter);
        circle_light->SetRange(circle_controls.range);
        circle_light->SetColor(circle_controls.color);
        circle_light->SetIntensity(circle_controls.intensity);
        circle_light->SetCastsShadow(
            shadows_enabled && circle_controls.enabled &&
            circle_controls.casts_shadow);

        auto rebuild_gizmo_mesh =
            [&](SceneNode* node, MeshHandle* handle,
                const MeshData& mesh_data) {
                const MeshHandle new_handle = assets->UploadMeshData(mesh_data);
                if (new_handle == INVALID_MESH) {
                    return;
                }
                node->SetMesh(new_handle);
                if (*handle != INVALID_MESH) {
                    renderer->DestroyMesh(*handle);
                }
                *handle = new_handle;
            };
        if (std::abs(rectangle_controls.range - rectangle_gizmo_range) > 0.001f) {
            rebuild_gizmo_mesh(
                rectangle_light_gizmo, &rectangle_gizmo,
                example::MakeRectangleAreaInfluenceLines(
                    rectangle_width, rectangle_height,
                    rectangle_controls.range));
            rectangle_gizmo_range = rectangle_controls.range;
        }
        if (std::abs(circle_controls.range - circle_gizmo_range) > 0.001f) {
            rebuild_gizmo_mesh(
                circle_light_gizmo, &circle_gizmo,
                example::MakeCircleAreaInfluenceLines(
                    circle_diameter * 0.5f, circle_controls.range));
            circle_gizmo_range = circle_controls.range;
        }

        auto update_gizmo =
            [](SceneNode* node, bool visible,
               const Vec3& position, const Quat& rotation,
               const Vec3& scale, const Vec3& color) {
                node->SetVisible(visible);
                node->GetTransform().SetPosition(position);
                node->GetTransform().SetRotation(rotation);
                node->GetTransform().SetScale(scale);
                Material material =
                    example::MakeGizmoMaterial(Vec4(color, 0.9f));
                if (const Material* current = node->GetMaterial()) {
                    material.SetPipeline(current->GetPipelineHandle());
                }
                node->SetMaterial(material);
            };
        update_gizmo(
            point_gizmo, show_light_gizmos && point_controls.enabled,
            point_position, Quat(1.0f, 0.0f, 0.0f, 0.0f),
            Vec3(point_controls.range), point_controls.color);
        update_gizmo(
            spot_gizmo, show_light_gizmos && spot_controls.enabled,
            spot_position, example::LookAtDirection(spot_direction),
            Vec3(
                std::tan(spot_controls.outer_angle) * spot_controls.range,
                std::tan(spot_controls.outer_angle) * spot_controls.range,
                spot_controls.range),
            spot_controls.color);
        update_gizmo(
            rectangle_light_gizmo,
            show_light_gizmos && rectangle_controls.enabled,
            rectangle_position, QuatLookAtRH(
                rectangle_direction, Normalize(rectangle_up)),
            Vec3(1.0f),
            rectangle_controls.color);
        update_gizmo(
            circle_light_gizmo, show_light_gizmos && circle_controls.enabled,
            circle_position, example::LookAtDirection(circle_direction),
            Vec3(1.0f),
            circle_controls.color);

        RenderFrameData shadow_frame;
        scene->BuildRenderFrameData(&shadow_frame);
        local_shadows.GetConfig().enabled = shadows_enabled;
        local_shadows.Update(shadow_frame, engine.GetCurrentFrameIndex());
        for (SceneNodeHandle node_handle : nodes) {
            SceneNode* node = scene->GetNode(node_handle);
            if (node) {
                local_shadows.ApplyToMaterial(node->GetMaterial());
            }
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
