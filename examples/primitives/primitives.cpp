#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/window.h>
#include <leisure/core/resource_manager.h>
#include <leisure/input/input_system.h>
#include <leisure/scene/scene.h>
#include <leisure/scene/node.h>
#include <leisure/render/renderer.h>
#include <leisure/ui/game_ui.h>
#include <spdlog/spdlog.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <string>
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
    spdlog::set_level(spdlog::level::debug);
    SPDLOG_INFO("=== Primitives Example: Blinn-Phong Lit ===");

    EngineConfig config;
    config.window_title = "Leisure Engine - Blinn-Phong Primitives";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        SPDLOG_ERROR("Failed to initialize engine");
        return -1;
    }

    auto* scene = engine.GetScene();
    auto* renderer = engine.GetRenderer();
    auto* device = engine.GetDevice();
    auto* window = engine.GetWindow();
    auto* input = engine.GetInputSystem();

    // Create resource manager
    ResourceManager resource_mgr(device);

    // ========== Load checkerboard texture ==========
    std::string texture_path = leisure::examples::AssetPath(argv[0], "primitives", "checkerboard.png");
    auto texture = resource_mgr.LoadTexture(texture_path);
    if (!texture || !texture->IsLoaded()) {
        SPDLOG_ERROR("Failed to load texture: {}", texture_path);
        return -1;
    }

    TextureHandle tex_handle = renderer->RegisterTexture(
        texture->GetRHITexture(), texture->GetRHISampler());
    if (tex_handle == INVALID_TEXTURE) {
        SPDLOG_ERROR("Failed to register texture with renderer");
        return -1;
    }

    // ========== Load Blinn-Phong shaders ==========
    ShaderHandle bp_vert = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "blinn_phong.vert.slang"), "main");
    ShaderHandle bp_frag = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "blinn_phong.frag.slang"), "main");

    if (bp_vert == INVALID_SHADER || bp_frag == INVALID_SHADER) {
        SPDLOG_ERROR("Failed to load Blinn-Phong shaders");
        return -1;
    }

    // ========== Create Blinn-Phong pipelines ==========
    GraphicsPipelineDesc bp_desc;
    bp_desc.vertex_shader = bp_vert;
    bp_desc.fragment_shader = bp_frag;

    PipelineHandle fill_pipeline = renderer->CreateGraphicsPipeline(bp_desc);
    if (fill_pipeline == INVALID_PIPELINE) {
        SPDLOG_ERROR("Failed to create Blinn-Phong fill pipeline");
        return -1;
    }

    GraphicsPipelineDesc wireframe_desc = bp_desc;
    wireframe_desc.polygon_mode = PolygonMode::Line;
    wireframe_desc.cull_mode = CullMode::None;
    PipelineHandle wireframe_pipeline =
        renderer->CreateGraphicsPipeline(wireframe_desc);
    if (wireframe_pipeline == INVALID_PIPELINE) {
        SPDLOG_ERROR("Failed to create Blinn-Phong wireframe pipeline");
        return -1;
    }

    // ========== Create procedural meshes ==========
    struct PrimitiveInfo {
        const char* name;
        const char* mesh_key;
        glm::vec3 position;
    };
    struct PrimitiveStats {
        const char* name;
        uint32_t vertex_count;
        uint32_t triangle_count;
    };

    PrimitiveInfo primitives_info[] = {
        {"Cube",      "cube",      glm::vec3(-3.0f, 0.0f, 0.0f)},
        {"Quad",      "quad",      glm::vec3(-2.0f, 0.0f, 0.0f)},
        {"Sphere",    "sphere",    glm::vec3(-1.0f, 0.0f, 0.0f)},
        {"Icosphere", "icosphere", glm::vec3( 0.0f, 0.0f, 0.0f)},
        {"Capsule",   "capsule",   glm::vec3( 1.0f, 0.0f, 0.0f)},
        {"Cylinder",  "cylinder",  glm::vec3( 2.0f, 0.0f, 0.0f)},
        {"Cone",      "cone",      glm::vec3( 3.0f, 0.0f, 0.0f)},
    };

    std::vector<std::shared_ptr<SceneNode>> primitive_nodes;
    std::vector<PrimitiveStats> primitive_stats;

    for (const auto& info : primitives_info) {
        auto mesh = resource_mgr.CreateProceduralMesh(std::string(info.mesh_key));
        if (!mesh) {
            SPDLOG_ERROR("Failed to create {} mesh", info.mesh_key);
            return -1;
        }
        primitive_stats.push_back({
            info.name,
            mesh->GetVertexCount(),
            mesh->GetIndexCount() / 3,
        });

        MeshHandle mesh_handle = renderer->CreateMesh(mesh->ToMeshData());
        if (mesh_handle == INVALID_MESH) {
            SPDLOG_ERROR("Failed to create {} mesh in renderer", info.mesh_key);
            return -1;
        }

        auto node = scene->CreateNode(std::string(info.name));
        node->SetMesh(mesh_handle);
        node->SetPipeline(fill_pipeline);
        node->SetTexture(tex_handle);
        node->GetTransform().SetPosition(info.position);
        node->GetTransform().SetScale(glm::vec3(0.7f));

        primitive_nodes.push_back(node);
    }

    // ========== Directional light setup ==========
    LightingParams lighting;
    // Sun-like directional light coming from upper-right-front
    lighting.light_dir = glm::normalize(glm::vec3(1.0f, 2.0f, 1.5f));
    lighting.light_color = glm::vec3(1.0f, 0.98f, 0.95f);  // warm white
    lighting.ambient_color = glm::vec3(0.12f, 0.12f, 0.18f); // cool dark ambient
    lighting.camera_pos = glm::vec3(0.0f, 0.0f, 3.0f);
    lighting.shininess = 64.0f;
    lighting.use_texture = 1;

    for (auto& node : primitive_nodes) {
        node->SetLighting(lighting);
    }

    // ========== Animation state ==========
    float rotation_angle = 0.0f;
    bool rotating = true;
    Camera::Config camera_config;
    camera_config.position = glm::vec3(0.0f, 0.5f, 4.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    Camera camera(camera_config);
    camera.LookAt(glm::vec3(0.0f));

    CameraController::Config controller_config;
    controller_config.mode = CameraControlMode::Orbit;
    controller_config.move_speed = 2.5f;
    controller_config.zoom_sensitivity = 0.8f;
    CameraController camera_controller(&camera, controller_config);
    camera_controller.SetTarget(glm::vec3(0.0f));

    bool wireframe_enabled = false;
    auto apply_render_mode = [&]() {
        const PipelineHandle active_pipeline =
            wireframe_enabled ? wireframe_pipeline : fill_pipeline;
        for (auto& node : primitive_nodes) {
            node->SetPipeline(active_pipeline);
        }
    };

    engine.SetUICallback([&](GameUI& ui) {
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

    GameUI* game_ui = engine.GetGameUI();
    engine.SetRenderCallback([&](float delta_time) {
        const IKeyboardDevice* keyboard = input->GetKeyboard();
        const IMouseDevice* mouse = input->GetMouse();
        const bool wants_keyboard =
            game_ui && game_ui->WantsKeyboardCapture();
        const bool wants_mouse = game_ui && game_ui->WantsMouseCapture();

        if (!wants_keyboard &&
            keyboard->WasKeyPressedThisFrame(KeyCode::Space)) {
            rotating = !rotating;
            SPDLOG_INFO("Rotation: {}", rotating ? "ON" : "OFF");
        }

        if (!wants_keyboard) {
            camera_controller.ProcessKeyboard(
                keyboard->IsKeyDown(KeyCode::W),
                keyboard->IsKeyDown(KeyCode::S),
                keyboard->IsKeyDown(KeyCode::A),
                keyboard->IsKeyDown(KeyCode::D),
                keyboard->IsKeyDown(KeyCode::Q),
                keyboard->IsKeyDown(KeyCode::E));
        }

        if (!wants_mouse && mouse->IsButtonDown(MouseButton::Left)) {
            const glm::vec2 mouse_delta = mouse->GetDelta();
            camera_controller.ProcessMouseMovement(
                mouse_delta.x, -mouse_delta.y);
        }

        float zoom_input = wants_mouse ? 0.0f : mouse->GetScrollDelta().y;
        if (!wants_keyboard && keyboard->IsKeyDown(KeyCode::Equal)) {
            zoom_input += delta_time * 4.0f;
        }
        if (!wants_keyboard && keyboard->IsKeyDown(KeyCode::Minus)) {
            zoom_input -= delta_time * 4.0f;
        }
        camera_controller.ProcessScroll(zoom_input);
        camera_controller.Update(delta_time);

        if (rotating) {
            rotation_angle += glm::radians(60.0f) * delta_time;

            for (size_t i = 0; i < primitive_nodes.size(); ++i) {
                float speed_mult = 1.0f + static_cast<float>(i) * 0.15f;
                float angle = rotation_angle * speed_mult;
                primitive_nodes[i]->GetTransform().SetRotation(glm::vec3(0.0f, angle, 0.0f));
            }
        }

        const int win_width = window->GetWidth();
        const int win_height = window->GetHeight();
        if (win_height > 0) {
            camera.SetAspectRatio(
                static_cast<float>(win_width) /
                static_cast<float>(win_height));
        }
        scene->SetRenderView(camera.CreateRenderView());

        lighting.camera_pos = camera.GetPosition();
        for (auto& node : primitive_nodes) {
            node->SetLighting(lighting);
        }
    });

    // Run engine loop
    engine.Run();

    SPDLOG_INFO("Application exited successfully");
    return 0;
}
