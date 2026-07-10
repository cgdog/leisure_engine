#include "../common/gizmo_utils.h"
#include "../example_paths.h"

#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/render/deferred_rendering.h>
#include <leisure/render/local_shadow_map.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/light_component.h>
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
    const PipelineHandle geometry_pipeline = deferred.GetGeometryPipeline();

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
    if (gizmo_pipeline == INVALID_PIPELINE) return -1;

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

    auto add_node = [&](const std::string& name, MeshHandle mesh,
                        const Vec3& position, const Vec3& scale,
                        const Vec4& color, float roughness = 0.5f,
                        float metallic = 0.0f) {
        auto node = scene->CreateNodeForSetup(name);
        node->SetMesh(mesh);
        node->SetLayer(kWorldLayer);
        node->GetTransform().SetPosition(position);
        node->GetTransform().SetScale(scale);
        Material material = CreatePBRMaterial(color, roughness, metallic);
        material.SetPipeline(geometry_pipeline);
        node->SetMaterial(material);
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

    auto* ambient_light =
        scene->CreateLightForSetup(
            "ambient_light", LightComponentType::Ambient);
    ambient_light->SetColor(Vec3(0.08f, 0.09f, 0.11f));
    ambient_light->SetIntensity(0.9f);

    bool shadows_enabled = true;
    bool show_light_gizmos = true;
    PointLightControls warm_controls;
    SpotLightControls spot_controls;
    AreaLightControls panel_controls;
    const SceneNodeHandle warm_light_handle =
        scene->CreateLight("warm_point_light", LightComponentType::Point);
    const SceneNodeHandle spot_light_handle =
        scene->CreateLight("blue_spot_light", LightComponentType::Spot);
    const SceneNodeHandle panel_light_handle =
        scene->CreateLight("panel_area_light", LightComponentType::Area);
    if (!warm_light_handle || !spot_light_handle || !panel_light_handle) {
        return -1;
    }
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
    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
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

        scene->GetForwardPlusConfig().enabled = true;
        scene->GetForwardPlusConfig().tile_size = 16;
        scene->GetForwardPlusConfig().max_lights = 128;
        scene->GetForwardPlusConfig().max_lights_per_tile = 64;

        spot_controls.outer_angle =
            std::max(spot_controls.outer_angle, spot_controls.inner_angle);

        const Vec3 warm_position(
            std::sin(time * 0.9f) * 4.5f, 3.2f,
            -4.0f + std::cos(time * 0.7f) * 2.0f);
        const Vec3 spot_position(-5.0f, 6.0f, 2.0f);
        const Vec3 spot_direction = Normalize(Vec3(0.7f, -1.0f, -0.8f));
        const Vec3 panel_position(1.0f, 5.0f, -7.5f);
        const Vec3 panel_direction = Normalize(Vec3(0.0f, -1.0f, 0.2f));
        const Vec3 panel_up(0.0f, 0.0f, 1.0f);
        const float panel_width = 5.5f;
        const float panel_height = 1.6f;

        LightComponent* warm_light = scene->GetLight(warm_light_handle);
        LightComponent* spot_light = scene->GetLight(spot_light_handle);
        LightComponent* panel_light = scene->GetLight(panel_light_handle);
        if (!warm_light || !spot_light || !panel_light) {
            return;
        }

        warm_light->SetEnabled(warm_controls.enabled);
        warm_light->SetPosition(warm_position);
        warm_light->SetRange(warm_controls.range);
        warm_light->SetColor(warm_controls.color);
        warm_light->SetIntensity(warm_controls.intensity);
        warm_light->SetCastsShadow(
            shadows_enabled && warm_controls.enabled &&
            warm_controls.casts_shadow);

        spot_light->SetEnabled(spot_controls.enabled);
        spot_light->SetPosition(spot_position);
        spot_light->SetDirection(spot_direction);
        spot_light->SetRange(spot_controls.range);
        spot_light->SetColor(spot_controls.color);
        spot_light->SetIntensity(spot_controls.intensity);
        spot_light->SetSpotConeAngles(
            spot_controls.inner_angle, spot_controls.outer_angle);
        spot_light->SetCastsShadow(
            shadows_enabled && spot_controls.enabled &&
            spot_controls.casts_shadow);

        panel_light->SetEnabled(panel_controls.enabled);
        panel_light->SetAreaShape(AreaLightShape::Rectangle);
        panel_light->SetPosition(panel_position);
        panel_light->SetDirection(panel_direction);
        panel_light->SetAreaUp(panel_up);
        panel_light->SetAreaSize(panel_width, panel_height);
        panel_light->SetRange(panel_controls.range);
        panel_light->SetColor(panel_controls.color);
        panel_light->SetIntensity(panel_controls.intensity);
        panel_light->SetCastsShadow(
            shadows_enabled && panel_controls.enabled &&
            panel_controls.casts_shadow);

        if (std::abs(panel_controls.range - panel_gizmo_range) > 0.001f) {
            const MeshHandle new_gizmo = assets->UploadMeshData(
                example::MakeRectangleAreaInfluenceLines(
                    5.5f, 1.6f, panel_controls.range));
            if (new_gizmo != INVALID_MESH) {
                panel_gizmo->SetMesh(new_gizmo);
                if (rectangle_gizmo != INVALID_MESH) {
                    renderer->DestroyMesh(rectangle_gizmo);
                }
                rectangle_gizmo = new_gizmo;
            }
            panel_gizmo_range = panel_controls.range;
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
                    example::MakeGizmoMaterial(Vec4(color, 1.0f));
                if (const Material* current = node->GetMaterial()) {
                    material.SetPipeline(current->GetPipelineHandle());
                }
                node->SetMaterial(material);
            };
        update_gizmo(
            warm_gizmo, show_light_gizmos && warm_controls.enabled,
            warm_position, Quat(1.0f, 0.0f, 0.0f, 0.0f),
            Vec3(warm_controls.range), warm_controls.color);
        update_gizmo(
            spot_gizmo, show_light_gizmos && spot_controls.enabled,
            spot_position, example::LookAtDirection(spot_direction),
            Vec3(
                std::tan(spot_controls.outer_angle) * spot_controls.range,
                std::tan(spot_controls.outer_angle) * spot_controls.range,
                spot_controls.range),
            spot_controls.color);
        update_gizmo(
            panel_gizmo, show_light_gizmos && panel_controls.enabled,
            panel_position,
            QuatLookAtRH(panel_direction, Normalize(panel_up)),
            Vec3(1.0f),
            panel_controls.color);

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
