#include "../common/gizmo_utils.h"
#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/input/input_system.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/ui/game_ui.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/spdlog.h>

using namespace leisure;

namespace {

MaterialParameters MakeMaterial(const glm::vec4& color) {
    MaterialParameters material;
    material.SetVector4("baseColor", color);
    return material;
}

}  // namespace

int main(int argc, char* argv[]) {
    spdlog::set_level(spdlog::level::debug);

    EngineConfig config;
    config.window_title = "Leisure Engine - Frustum Culling";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_game_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) return -1;

    IRenderer* renderer = engine.GetRenderer();
    Scene* scene = engine.GetScene();
    auto* window = engine.GetWindow();
    auto* input = engine.GetInputSystem();
    ResourceManager resources(engine.GetDevice());

    const ShaderHandle vertex = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "simple_color.vert.slang"),
        "main");
    const ShaderHandle fragment = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "simple_color.frag.slang"),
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

    auto cube_mesh = resources.CreateProceduralMesh("cube");
    auto sphere_mesh = resources.CreateProceduralMesh("sphere");
    if (!cube_mesh || !sphere_mesh) return -1;
    const MeshHandle cube = renderer->CreateMesh(cube_mesh->ToMeshData());
    const MeshHandle sphere = renderer->CreateMesh(sphere_mesh->ToMeshData());

    constexpr uint32_t kWorldLayer = 0;
    constexpr uint32_t kGizmoLayer = 1;
    constexpr int kColumns = 64;
    constexpr int kRows = 48;

    std::vector<std::shared_ptr<SceneNode>> objects;
    objects.reserve(kColumns * kRows);
    for (int z = 0; z < kRows; ++z) {
        for (int x = 0; x < kColumns; ++x) {
            const bool use_sphere = (x + z) % 5 == 0;
            const float fx = static_cast<float>(x) -
                             static_cast<float>(kColumns - 1) * 0.5f;
            const float fz = static_cast<float>(z);
            const float height =
                0.35f + 0.45f * (0.5f + 0.5f * std::sin(fx * 0.35f + fz));
            auto node = scene->CreateNode("cull_object");
            node->SetMesh(use_sphere ? sphere : cube);
            node->SetPipeline(pipeline);
            node->SetLayer(kWorldLayer);
            node->GetTransform().SetPosition(
                glm::vec3(fx * 2.2f, height * 0.5f - 0.7f,
                          -8.0f - fz * 2.5f));
            node->GetTransform().SetScale(
                glm::vec3(use_sphere ? height * 0.7f : height));
            const glm::vec4 color(
                0.22f + 0.55f * static_cast<float>(x) /
                            static_cast<float>(kColumns - 1),
                0.32f + 0.35f * static_cast<float>(z) /
                            static_cast<float>(kRows - 1),
                use_sphere ? 0.88f : 0.42f,
                1.0f);
            node->SetMaterial(MakeMaterial(color));
            objects.push_back(node);
        }
    }

    auto ground_mesh = resources.CreateProceduralMesh("quad");
    if (!ground_mesh) return -1;
    const MeshHandle ground_handle =
        renderer->CreateMesh(ground_mesh->ToMeshData());
    auto ground = scene->CreateNode("ground");
    ground->SetMesh(ground_handle);
    ground->SetPipeline(pipeline);
    ground->SetLayer(kWorldLayer);
    ground->SetMaterial(MakeMaterial(glm::vec4(0.22f, 0.24f, 0.26f, 1.0f)));
    ground->GetTransform().SetPosition(glm::vec3(0.0f, -1.05f, -48.0f));
    ground->GetTransform().SetRotation(
        glm::vec3(-glm::half_pi<float>(), 0.0f, 0.0f));
    ground->GetTransform().SetScale(glm::vec3(110.0f, 100.0f, 1.0f));

    float target_fov = glm::radians(34.0f);
    float target_aspect = 0.8f;
    float target_near = 0.1f;
    float target_far = 34.0f;
    float camera_speed = 10.0f;
    bool frustum_mesh_dirty = false;
    const MeshHandle camera_frustum_mesh = renderer->CreateMesh(
        example::MakeFrustumLines(
            target_fov, target_aspect, target_near, target_far,
            glm::vec3(1.0f, 0.82f, 0.15f)));
    auto camera_gizmo = example::CreateGizmoNode(
        scene, "target_camera_frustum", camera_frustum_mesh, gizmo_pipeline,
        glm::vec4(1.0f, 0.82f, 0.15f, 0.9f), LayerBit(kGizmoLayer));
    camera_gizmo->SetVisible(false);

    Camera::Config observer_config;
    observer_config.position = glm::vec3(52.0f, 30.0f, 24.0f);
    observer_config.fov = glm::radians(54.0f);
    observer_config.near_plane = 0.1f;
    observer_config.far_plane = 180.0f;
    observer_config.viewport = RenderViewport{0.0f, 0.0f, 0.5f, 1.0f};
    observer_config.layer_mask = LayerBit(kWorldLayer) | LayerBit(kGizmoLayer);
    Camera observer_camera(observer_config);
    observer_camera.LookAt(glm::vec3(0.0f, 0.0f, -48.0f));

    Camera::Config target_config;
    target_config.position = glm::vec3(0.0f, 5.6f, 10.0f);
    target_config.fov = target_fov;
    target_config.aspect_ratio = target_aspect;
    target_config.near_plane = target_near;
    target_config.far_plane = target_far;
    target_config.viewport = RenderViewport{0.5f, 0.0f, 0.5f, 1.0f};
    target_config.layer_mask = LayerBit(kWorldLayer);
    Camera target_camera(target_config);
    float target_yaw = 0.0f;
    float target_pitch = glm::radians(-5.0f);
    target_camera.SetRotation(glm::vec3(target_pitch, target_yaw, 0.0f));

    bool show_camera_gizmo = false;
    bool frustum_culling_enabled = true;
    bool show_world_in_observer = false;
    engine.SetUICallback([&](GameUI& ui) {
        ui.SetNextWindowSize(360.0f, 0.0f);
        if (ui.BeginWindow("Frustum Culling")) {
            ui.Checkbox("Show camera/frustum gizmo", &show_camera_gizmo);
            ui.Checkbox("Frustum culling", &frustum_culling_enabled);
            ui.Checkbox("Observer shows objects", &show_world_in_observer);
            frustum_mesh_dirty |= ui.SliderAngle(
                "Frustum FOV", &target_fov, 15.0f, 80.0f);
            frustum_mesh_dirty |= ui.SliderFloat(
                "Frustum far", &target_far, 8.0f, 120.0f);
            ui.SliderFloat("Camera speed", &camera_speed, 2.0f, 40.0f);
            ui.TextFormat("Objects: %zu", objects.size());
            ui.Text("RMB look, WASD move, Q/E vertical.");
        }
        ui.EndWindow();
    });

    bool rotating_camera = false;
    glm::vec2 last_mouse_position(0.0f);
    MeshHandle current_frustum_mesh = camera_frustum_mesh;
    engine.SetRenderCallback([&](float delta_time) {
        const IKeyboardDevice* keyboard = input->GetKeyboard();
        const IMouseDevice* mouse = input->GetMouse();
        if (keyboard->IsKeyDown(KeyCode::Escape)) {
            window->RequestClose();
        }

        GameUI* game_ui = engine.GetGameUI();
        const bool mouse_captured =
            game_ui && game_ui->WantsMouseCapture();
        const bool keyboard_captured =
            game_ui && game_ui->WantsKeyboardCapture();
        const glm::vec2 mouse_position = mouse->GetPosition();
        const bool right_mouse_down = mouse->IsButtonDown(MouseButton::Right);
        if (right_mouse_down && !mouse_captured) {
            if (!rotating_camera) {
                rotating_camera = true;
                last_mouse_position = mouse_position;
            } else {
                constexpr float kMouseSensitivity = 0.0035f;
                const glm::vec2 delta = mouse_position - last_mouse_position;
                target_yaw -= delta.x * kMouseSensitivity;
                target_pitch -= delta.y * kMouseSensitivity;
                last_mouse_position = mouse_position;
            }
        } else {
            rotating_camera = false;
        }
        target_pitch = glm::clamp(
            target_pitch, glm::radians(-82.0f), glm::radians(82.0f));

        target_camera.SetRotation(
            glm::vec3(target_pitch, target_yaw, 0.0f));
        const glm::vec3 forward = target_camera.GetForward();
        const glm::vec3 right = target_camera.GetRight();
        glm::vec3 movement(0.0f);
        if (!keyboard_captured && keyboard->IsKeyDown(KeyCode::W)) {
            movement += forward;
        }
        if (!keyboard_captured && keyboard->IsKeyDown(KeyCode::S)) {
            movement -= forward;
        }
        if (!keyboard_captured && keyboard->IsKeyDown(KeyCode::D)) {
            movement += right;
        }
        if (!keyboard_captured && keyboard->IsKeyDown(KeyCode::A)) {
            movement -= right;
        }
        if (!keyboard_captured && keyboard->IsKeyDown(KeyCode::E)) {
            movement += glm::vec3(0.0f, 1.0f, 0.0f);
        }
        if (!keyboard_captured && keyboard->IsKeyDown(KeyCode::Q)) {
            movement -= glm::vec3(0.0f, 1.0f, 0.0f);
        }
        if (glm::dot(movement, movement) > 0.0001f) {
            movement = glm::normalize(movement);
        }
        const bool fast =
            keyboard->IsKeyDown(KeyCode::LeftShift) ||
            keyboard->IsKeyDown(KeyCode::RightShift);
        target_camera.SetPosition(
            target_camera.GetPosition() +
            movement * camera_speed * (fast ? 3.0f : 1.0f) * delta_time);

        const int width = window->GetFramebufferWidth();
        const int height = window->GetFramebufferHeight();
        const float half_aspect = height > 0 ?
            (static_cast<float>(std::max(1, width)) * 0.5f) /
                static_cast<float>(height) :
            target_aspect;
        if (std::abs(half_aspect - target_aspect) > 0.001f) {
            target_aspect = half_aspect;
            frustum_mesh_dirty = true;
        }
        observer_camera.SetAspectRatio(half_aspect);
        target_far = std::max(target_far, target_near + 1.0f);
        target_camera.SetPerspective(
            target_fov, target_aspect, target_near, target_far);
        if (frustum_mesh_dirty) {
            const MeshHandle new_mesh = renderer->CreateMesh(
                example::MakeFrustumLines(
                    target_fov, target_aspect, target_near, target_far,
                    glm::vec3(1.0f, 0.82f, 0.15f)));
            if (new_mesh != INVALID_MESH) {
                camera_gizmo->SetMesh(new_mesh);
                if (current_frustum_mesh != INVALID_MESH) {
                    renderer->DestroyMesh(current_frustum_mesh);
                }
                current_frustum_mesh = new_mesh;
            }
            frustum_mesh_dirty = false;
        }

        camera_gizmo->SetVisible(show_camera_gizmo);
        camera_gizmo->GetTransform().SetPosition(target_camera.GetPosition());
        camera_gizmo->GetTransform().SetRotation(target_camera.GetRotation());
        camera_gizmo->GetTransform().SetScale(glm::vec3(1.0f));

        observer_camera.SetLayerMask(
            LayerBit(kGizmoLayer) |
            (show_world_in_observer ? LayerBit(kWorldLayer) : LayerMask{0}));
        scene->SetFrustumCullingEnabled(frustum_culling_enabled);
        scene->SetRenderViews({
            observer_camera.CreateRenderView(),
            target_camera.CreateRenderView(),
        });
    });

    engine.Run();
    return 0;
}
