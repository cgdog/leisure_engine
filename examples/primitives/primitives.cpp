#include "../common/example_runtime_options.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/render_asset_manager.h>
#include <leisure/input/input_system.h>
#include <leisure/scene/scene.h>
#include <leisure/scene/node.h>
#include <leisure/ui/tool_ui.h>
#include <leisure/core/logger.h>
#include <leisure/math/math.h>
#include <string>
#include <utility>
#include <vector>

using namespace leisure;

/**
 * @brief Blinn-Phong primitives example.
 *
 * Renders Cube, Quad, Sphere, Icosphere, Capsule, Cylinder, and Cone in a row
 * with a checkerboard texture and directional lighting.
 * Each primitive auto-rotates around its Y axis.
 * Press SPACE to toggle rotation. Drag with the left mouse button to orbit,
 * use WASD/QE to pan, and use the mouse wheel, two-finger trackpad scroll,
 * or +/- to zoom.
 */

int main(int argc, char* argv[]) {
    SetLogLevel(LogLevel::Debug);
    LOG_INFO("=== Primitives Example: Blinn-Phong Lit ===");

    auto runtime_options =
        leisure::examples::ParseExampleRuntimeOptions(argc, argv);
    if (!runtime_options.valid) {
        LOG_ERROR("{}", runtime_options.error_message);
        return -1;
    }
    leisure::examples::ExampleRuntime runtime(
        std::move(runtime_options));

    EngineConfig config;
    config.window_title = "Leisure Engine - Blinn-Phong Primitives";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_performance_stats = true;
    config.input.default_actions.secondary = {
        InputBinding::CreateMouseButton(MouseButton::Left)};

    Engine engine;
    if (!engine.Initialize(config)) {
        LOG_ERROR("Failed to initialize engine");
        return -1;
    }

    auto* scene = engine.GetScene();
    auto* resources = engine.GetResourceManager();
    auto* assets = engine.GetRenderAssets();
    auto* input = engine.GetInputSystem();

    // ========== Load checkerboard texture ==========
    std::string texture_path = "game://primitives/checkerboard.png";
    TextureHandle tex_handle = assets->LoadTexture(texture_path);
    if (tex_handle == INVALID_TEXTURE) {
        LOG_ERROR("Failed to load texture: {}", texture_path);
        return -1;
    }

    // ========== Create Blinn-Phong pipelines ==========
    auto fill_pipeline = assets->LoadShader(
        "engine://shaders/blinn_phong.leshader");
    if (fill_pipeline == INVALID_SHADER) {
        LOG_ERROR("Failed to create Blinn-Phong fill pipeline");
        return -1;
    }

    // ========== Create procedural meshes ==========
    struct PrimitiveInfo {
        const char* name;
        const char* mesh_key;
        Vec3 position;
    };
    struct PrimitiveStats {
        const char* name;
        uint32_t vertex_count;
        uint32_t triangle_count;
    };

    PrimitiveInfo primitives_info[] = {
        {"Cube",      "cube",      Vec3(-3.0f, 0.0f, 0.0f)},
        {"Quad",      "quad",      Vec3(-2.0f, 0.0f, 0.0f)},
        {"Sphere",    "sphere",    Vec3(-1.0f, 0.0f, 0.0f)},
        {"Icosphere", "icosphere", Vec3( 0.0f, 0.0f, 0.0f)},
        {"Capsule",   "capsule",   Vec3( 1.0f, 0.0f, 0.0f)},
        {"Cylinder",  "cylinder",  Vec3( 2.0f, 0.0f, 0.0f)},
        {"Cone",      "cone",      Vec3( 3.0f, 0.0f, 0.0f)},
    };

    std::vector<SceneNodeHandle> primitive_nodes;
    std::vector<PrimitiveStats> primitive_stats;

    Material fill_material;
    fill_material.SetShader(fill_pipeline);
    fill_material.SetTexture("gTexture", tex_handle);
    const MaterialHandle fill_material_handle =
        assets->CreateMaterialHandle(fill_material);
    Material wireframe_material = fill_material;
    wireframe_material.GetRenderState().polygon_mode = PolygonMode::Line;
    wireframe_material.GetRenderState().cull_mode = CullMode::None;
    const MaterialHandle wireframe_material_handle =
        assets->CreateMaterialHandle(wireframe_material);

    for (const auto& info : primitives_info) {
        const MeshResourceHandle mesh_resource =
            resources->CreateProceduralMesh(std::string(info.mesh_key));
        const Mesh* mesh = resources->GetMesh(mesh_resource);
        if (!mesh) {
            LOG_ERROR("Failed to create {} mesh", info.mesh_key);
            return -1;
        }
        primitive_stats.push_back({
            info.name,
            mesh->GetVertexCount(),
            mesh->GetIndexCount() / 3,
        });

        MeshHandle mesh_handle = assets->UploadMesh(
            mesh_resource, 0,
            std::string("primitives:") + info.mesh_key);
        if (mesh_handle == INVALID_MESH) {
            LOG_ERROR("Failed to upload {} mesh", info.mesh_key);
            return -1;
        }

        auto node = scene->CreateNodeForSetup(std::string(info.name));
        node->SetMesh(mesh_handle);
        node->SetMaterialHandle(fill_material_handle);
        node->GetTransform().SetPosition(info.position);
        node->GetTransform().SetScale(Vec3(0.7f));

        primitive_nodes.push_back(node->GetHandle());
    }

    // ========== Directional light setup ==========
    LightingParams lighting;
    // Sun-like directional light coming from upper-right-front
    lighting.light_dir = Normalize(Vec3(1.0f, 2.0f, 1.5f));
    lighting.light_color = Vec3(1.0f, 0.98f, 0.95f);  // warm white
    lighting.ambient_color = Vec3(0.12f, 0.12f, 0.18f); // cool dark ambient
    lighting.camera_pos = Vec3(0.0f, 0.0f, 3.0f);
    lighting.shininess = 64.0f;
    lighting.use_texture = 1;

    for (SceneNodeHandle node_handle : primitive_nodes) {
        SceneNode* node = scene->GetNode(node_handle);
        if (node) {
            node->SetLighting(lighting);
        }
    }

    // ========== Animation state ==========
    float rotation_angle = 0.0f;
    bool rotating = true;
    Camera::Config camera_config;
    camera_config.position = Vec3(0.0f, 0.5f, 4.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    Camera camera(camera_config);
    camera.LookAt(Vec3(0.0f));
    scene->SetActiveCamera(&camera);

    CameraController::Config controller_config;
    controller_config.mode = CameraControlMode::Orbit;
    controller_config.move_speed = 2.5f;
    controller_config.zoom_sensitivity = 0.8f;
    auto camera_controller_node =
        scene->CreateNodeForSetup("camera_controller");
    CameraController* camera_controller =
        camera_controller_node->AddScript<CameraController>(
            &camera, input, controller_config);
    camera_controller->SetTarget(Vec3(0.0f));

    bool wireframe_enabled = false;
    auto apply_render_mode = [&]() {
        const MaterialHandle active_material = wireframe_enabled ?
            wireframe_material_handle : fill_material_handle;
        for (SceneNodeHandle node_handle : primitive_nodes) {
            SceneNode* node = scene->GetNode(node_handle);
            if (!node) {
                continue;
            }
            node->SetMaterialHandle(active_material);
        }
    };

    engine.SetToolUICallback([&](ToolUI& ui) {
        ui.SetNextWindowSize(300.0f, 0.0f);
        if (ui.BeginWindow("Primitives")) {
            if (ui.Checkbox("Wireframe", &wireframe_enabled)) {
                apply_render_mode();
            }
            ui.Checkbox("Rotate", &rotating);
            ui.Separator();
            for (const PrimitiveStats& stats : primitive_stats) {
                ui.TextFormat("%s: %u verts / %u tris", stats.name,
                              stats.vertex_count, stats.triangle_count);
            }
        }
        ui.EndWindow();
    });

    scene->CreateUpdateScript("update_controller", [&](SceneNode&, float delta_time) {
        const float update_delta_time = runtime.DeltaTime(delta_time);
        InputActionMap* gameplay =
            input->FindActionMap(DefaultInputActions::kMap);
        InputAction* jump = gameplay ?
            gameplay->FindAction(DefaultInputActions::kJump) : nullptr;
        if (jump && jump->WasPressedThisFrame()) {
            rotating = !rotating;
            LOG_INFO("Rotation: {}", rotating ? "ON" : "OFF");
        }

        if (rotating) {
            rotation_angle += Radians(60.0f) * update_delta_time;

            for (size_t i = 0; i < primitive_nodes.size(); ++i) {
                float speed_mult = 1.0f + static_cast<float>(i) * 0.15f;
                float angle = rotation_angle * speed_mult;
                SceneNode* node = scene->GetNode(primitive_nodes[i]);
                if (!node) {
                    continue;
                }
                node->GetTransform().SetRotation(
                    Vec3(0.0f, angle, 0.0f));
            }
        }

        lighting.camera_pos = camera.GetPosition();
        for (SceneNodeHandle node_handle : primitive_nodes) {
            SceneNode* node = scene->GetNode(node_handle);
            if (node) {
                node->SetLighting(lighting);
            }
        }
    });

    engine.SetUpdateCallback([&](float) {
        runtime.Update(engine);
    });

    // Run engine loop
    engine.Run();

    std::string perf_report_error;
    if (!runtime.WritePerformanceReport(engine, &perf_report_error)) {
        LOG_ERROR("{}", perf_report_error);
        return -1;
    }

    LOG_INFO("Application exited successfully");
    return 0;
}
