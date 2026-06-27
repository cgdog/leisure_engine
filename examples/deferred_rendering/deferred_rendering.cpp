#include "../common/gizmo_utils.h"
#include "../example_paths.h"

#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/render/deferred_rendering.h>
#include <leisure/render/local_shadow_map.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/tool_ui.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include <leisure/math/math.h>
#include <leisure/core/logger.h>

using namespace leisure;

namespace {

Material MakeMaterial(const Vec4& color, float roughness,
                      float metallic = 0.0f) {
    Material material;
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
    Vec3 color = Vec3(1.0f, 0.52f, 0.28f);
    float intensity = 42.0f;
    float range = 10.0f;
};

struct SpotLightControls {
    bool enabled = true;
    bool casts_shadow = true;
    Vec3 color = Vec3(0.36f, 0.55f, 1.0f);
    float intensity = 58.0f;
    float range = 16.0f;
    float inner_angle = Radians(14.0f);
    float outer_angle = Radians(27.0f);
};

struct AreaLightControls {
    bool enabled = true;
    bool casts_shadow = true;
    Vec3 color = Vec3(0.95f, 0.82f, 0.5f);
    float intensity = 84.0f;
    float range = 13.0f;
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
                   &controls->range, 1.0f, 28.0f);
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
    config.window_title = "Leisure Engine - Deferred Rendering";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_tool_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) return -1;

    IRenderer* renderer = engine.GetRenderer();
    RenderAssetManager* assets = engine.GetRenderAssets();
    Scene* scene = engine.GetScene();

    DeferredRendering deferred;
    if (!deferred.Initialize(
            renderer, leisure::examples::ShaderPath(argv[0], ""))) {
        return -1;
    }
    renderer->SetDeferredRendering(&deferred);
    auto geometry_pipeline = std::make_shared<MaterialPipeline>(
        deferred.GetGeometryPipeline(), "deferred_geometry");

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

    MaterialPipelineDesc gizmo_desc;
    gizmo_desc.vertex_shader =
        leisure::examples::ShaderPath(argv[0], "gizmo.vert.slang");
    gizmo_desc.fragment_shader =
        leisure::examples::ShaderPath(argv[0], "deferred_gizmo.frag.slang");
    gizmo_desc.pipeline_state =
        example::MakeGizmoPipelineDesc(INVALID_SHADER, INVALID_SHADER);
    gizmo_desc.pipeline_state.color_attachment_format =
        Format::R16G16B16A16_SFLOAT;
    gizmo_desc.pipeline_state.color_attachment_count = 3;
    gizmo_desc.pipeline_state.depth_attachment_format = Format::D32_SFLOAT;
    gizmo_desc.pipeline_state.depth_write_enable = true;
    gizmo_desc.pipeline_state.blend_enable = false;
    auto gizmo_pipeline = assets->LoadMaterialPipeline(gizmo_desc);
    if (!gizmo_pipeline) return -1;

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
        example::MakeRectangleAreaInfluenceLines(5.5f, 1.6f, 13.0f));

    std::vector<std::shared_ptr<SceneNode>> nodes;
    auto add_node = [&](const std::string& name, MeshHandle mesh,
                        const Vec3& position, const Vec3& scale,
                        const Vec4& color, float roughness = 0.5f,
                        float metallic = 0.0f) {
        auto node = scene->CreateNode(name);
        node->SetMesh(mesh);
        node->SetLayer(kWorldLayer);
        node->GetTransform().SetPosition(position);
        node->GetTransform().SetScale(scale);
        Material material = MakeMaterial(color, roughness, metallic);
        material.SetPipeline(geometry_pipeline);
        node->SetMaterial(material);
        nodes.push_back(node);
        return node;
    };

    auto floor = add_node(
        "floor", quad, {0.0f, -0.6f, -3.5f}, {32.0f, 32.0f, 1.0f},
        {0.34f, 0.36f, 0.32f, 1.0f}, 0.8f);
    floor->GetTransform().SetRotation(
        Vec3(-HalfPi<float>(), 0.0f, 0.0f));

    for (int z = 0; z < 4; ++z) {
        for (int x = 0; x < 5; ++x) {
            const bool use_sphere = (x + z) % 2 == 0;
            const Vec3 position(
                (static_cast<float>(x) - 2.0f) * 2.0f,
                use_sphere ? 0.35f : 0.15f,
                -1.5f - static_cast<float>(z) * 2.0f);
            const Vec4 color(
                0.25f + 0.15f * x,
                0.25f + 0.12f * z,
                use_sphere ? 0.85f : 0.38f,
                1.0f);
            add_node(
                "deferred_object", use_sphere ? sphere : cube,
                position, Vec3(use_sphere ? 0.85f : 1.0f),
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
    ambient.color = Vec3(0.08f, 0.09f, 0.11f);
    ambient.intensity = 0.9f;
    scene->SetAmbientLight(ambient);

    bool shadows_enabled = true;
    bool show_light_gizmos = true;
    PointLightControls warm_controls;
    SpotLightControls spot_controls;
    AreaLightControls panel_controls;
    float panel_gizmo_range = panel_controls.range;
    engine.SetToolUICallback([&](ToolUI& ui) {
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
    engine.SetUpdateCallback([&](float delta_time) {
        time += delta_time;
        const float aspect =
            static_cast<float>(std::max(1u, renderer->GetRenderWidth())) /
            static_cast<float>(std::max(1u, renderer->GetRenderHeight()));
        const Vec3 camera_position(0.0f, 5.0f, 10.5f);
        const Mat4 view = LookAtRH(
            camera_position, Vec3(0.0f, 0.2f, -5.2f),
            Vec3(0.0f, 1.0f, 0.0f));
        const Mat4 projection = PerspectiveRH_ZO(
            Radians(50.0f), aspect, 0.1f, 100.0f);

        scene->SetRenderView(projection * view, camera_position, time);

        scene->ClearDirectionalLights();
        scene->ClearLocalLights();
        scene->GetForwardPlusConfig().enabled = true;
        scene->GetForwardPlusConfig().tile_size = 16;
        scene->GetForwardPlusConfig().max_lights = 128;
        scene->GetForwardPlusConfig().max_lights_per_tile = 64;

        spot_controls.outer_angle =
            std::max(spot_controls.outer_angle, spot_controls.inner_angle);

        PointLight warm;
        warm.position = Vec3(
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
        spot.position = Vec3(-5.0f, 6.0f, 2.0f);
        spot.direction = Normalize(Vec3(0.7f, -1.0f, -0.8f));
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
        panel.position = Vec3(1.0f, 5.0f, -7.5f);
        panel.direction = Normalize(Vec3(0.0f, -1.0f, 0.2f));
        panel.up = Vec3(0.0f, 0.0f, 1.0f);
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
            const MeshHandle new_gizmo = assets->UploadMeshData(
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
               const Vec3& position, const Quat& rotation,
               const Vec3& scale, const Vec3& color) {
                node->SetVisible(visible);
                node->GetTransform().SetPosition(position);
                node->GetTransform().SetRotation(rotation);
                node->GetTransform().SetScale(scale);
                Material material =
                    example::MakeGizmoMaterial(Vec4(color, 1.0f));
                if (const Material* current = node->GetMaterial()) {
                    material.SetPipeline(current->GetPipeline());
                }
                node->SetMaterial(material);
            };
        update_gizmo(
            warm_gizmo, show_light_gizmos && warm_controls.enabled,
            warm.position, Quat(1.0f, 0.0f, 0.0f, 0.0f),
            Vec3(warm.range), warm.color);
        update_gizmo(
            spot_gizmo, show_light_gizmos && spot_controls.enabled,
            spot.position, example::LookAtDirection(spot.direction),
            Vec3(
                std::tan(spot.outer_cone_angle) * spot.range,
                std::tan(spot.outer_cone_angle) * spot.range,
                spot.range),
            spot.color);
        update_gizmo(
            panel_gizmo, show_light_gizmos && panel_controls.enabled,
            panel.position,
            QuatLookAtRH(panel.direction, Normalize(panel.up)),
            Vec3(1.0f),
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
