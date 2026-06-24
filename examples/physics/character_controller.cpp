#include "physics_example_utils.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/input/input_system.h>

#include <glm/gtc/quaternion.hpp>

#include <cmath>

using namespace leisure;

int main(int argc, char* argv[]) {
    EngineConfig config;
    config.window_title = "Leisure Engine - Physics Character Controller";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_physics = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        return -1;
    }

    auto* scene = engine.GetScene();
    auto* renderer = engine.GetRenderer();
    auto* physics_world = engine.GetPhysicsWorld();
    auto* input = engine.GetInputSystem();
    ResourceManager resource_manager(engine.GetDevice());

    examples::physics::RenderResources render_resources;
    if (!examples::physics::CreateRenderResources(
            argv[0], &engine, &resource_manager, scene,
            &render_resources)) {
        return -1;
    }

    using examples::physics::CreateBox;
    using examples::physics::CreateVisualNode;

    const glm::vec4 ground_color(0.34f, 0.42f, 0.3f, 1.0f);
    CreateBox(
        physics_world, scene, renderer, &resource_manager,
        &render_resources, "StartGround",
        glm::vec3(0.0f, -0.5f, 2.0f), glm::vec3(10.0f, 1.0f, 12.0f),
        ground_color, PhysicsMotionType::Static);

    for (int i = 0; i < 5; ++i) {
        const float height = 0.25f + i * 0.22f;
        CreateBox(
            physics_world, scene, renderer, &resource_manager,
            &render_resources, "UnevenStep",
            glm::vec3(-3.0f + i * 1.4f, height * 0.5f, -5.0f),
            glm::vec3(1.4f, height, 3.0f),
            glm::vec4(0.45f, 0.5f, 0.38f, 1.0f),
            PhysicsMotionType::Static);
    }

    const glm::quat ramp_rotation =
        glm::angleAxis(glm::radians(-13.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    CreateBox(
        physics_world, scene, renderer, &resource_manager,
        &render_resources, "Ramp", glm::vec3(4.0f, 0.65f, -4.5f),
        glm::vec3(3.0f, 0.35f, 5.5f),
        glm::vec4(0.52f, 0.43f, 0.28f, 1.0f),
        PhysicsMotionType::Static, ramp_rotation);

    CreateBox(
        physics_world, scene, renderer, &resource_manager,
        &render_resources, "FarGround",
        glm::vec3(0.0f, -0.1f, -14.0f), glm::vec3(10.0f, 0.8f, 8.0f),
        ground_color, PhysicsMotionType::Static);

    for (int i = 0; i < 9; ++i) {
        const float x = (i - 4) * 1.15f;
        CreateBox(
            physics_world, scene, renderer, &resource_manager,
            &render_resources, "BridgePlank",
            glm::vec3(x, 0.3f + 0.08f * std::cos(i * 0.8f), -9.2f),
            glm::vec3(1.05f, 0.28f, 3.0f),
            glm::vec4(0.48f, 0.28f, 0.13f, 1.0f),
            PhysicsMotionType::Static);
    }

    CreateBox(
        physics_world, scene, renderer, &resource_manager,
        &render_resources, "ObstacleA", glm::vec3(-2.2f, 0.75f, 0.0f),
        glm::vec3(1.5f), glm::vec4(0.85f, 0.25f, 0.18f, 1.0f),
        PhysicsMotionType::Static);
    CreateBox(
        physics_world, scene, renderer, &resource_manager,
        &render_resources, "ObstacleB", glm::vec3(2.1f, 1.0f, -1.4f),
        glm::vec3(1.2f, 2.0f, 1.2f),
        glm::vec4(0.2f, 0.5f, 0.95f, 1.0f),
        PhysicsMotionType::Static);

    CharacterControllerDesc character_desc;
    character_desc.position = glm::vec3(0.0f, 0.0f, 4.0f);
    character_desc.height = 0.7f;
    character_desc.radius = 0.35f;
    character_desc.step_height = 0.45f;
    character_desc.move_speed = 5.5f;
    constexpr float kCharacterVisualInset = 0.01f;
    const float character_visual_scale =
        (character_desc.radius - kCharacterVisualInset) / 0.5f;

    auto character_node = CreateVisualNode(
        scene, renderer, &resource_manager, &render_resources,
        "Character", "capsule",
        character_desc.position +
            glm::vec3(0.0f,
                      0.5f * character_desc.height + character_desc.radius,
                      0.0f),
        glm::vec3(character_visual_scale),
        glm::vec4(0.95f, 0.75f, 0.12f, 1.0f));
    auto character = physics_world->CreateCharacterController(
        character_desc, character_node);
    if (!character) {
        return -1;
    }
    physics_world->OptimizeBroadPhase();

    Camera::Config camera_config;
    camera_config.position = glm::vec3(0.0f, 4.0f, 12.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 150.0f;
    Camera camera(camera_config);
    camera.LookAt(character_desc.position);

    CameraController::Config camera_controller_config;
    camera_controller_config.mode = CameraControlMode::ThirdPerson;
    camera_controller_config.zoom_sensitivity = 0.8f;
    camera_controller_config.third_person_target_offset =
        glm::vec3(0.0f, 0.8f, 0.0f);
    CameraController camera_controller(&camera, camera_controller_config);
    camera_controller.SetTarget(character_desc.position);
    camera_controller.SetDistance(9.0f);

    engine.SetRenderCallback([&](float delta_time) {
        const IKeyboardDevice* keyboard = input->GetKeyboard();
        const IMouseDevice* mouse = input->GetMouse();

        glm::vec3 forward = camera.GetForward();
        forward.y = 0.0f;
        if (glm::dot(forward, forward) > 0.0f) {
            forward = glm::normalize(forward);
        }
        glm::vec3 right = camera.GetRight();
        right.y = 0.0f;
        if (glm::dot(right, right) > 0.0f) {
            right = glm::normalize(right);
        }

        glm::vec3 move(0.0f);
        if (keyboard->IsKeyDown(KeyCode::W)) move += forward;
        if (keyboard->IsKeyDown(KeyCode::S)) move -= forward;
        if (keyboard->IsKeyDown(KeyCode::D)) move += right;
        if (keyboard->IsKeyDown(KeyCode::A)) move -= right;
        character->SetMoveDirection(move);
        if (keyboard->WasKeyPressedThisFrame(KeyCode::Space)) {
            character->Jump();
        }
        if (character->GetPosition().y < -8.0f) {
            character->Teleport(character_desc.position);
        }

        if (mouse->IsButtonDown(MouseButton::Right)) {
            const glm::vec2 mouse_delta = mouse->GetDelta();
            camera_controller.ProcessMouseMovement(
                mouse_delta.x, -mouse_delta.y);
        }
        camera_controller.ProcessScroll(mouse->GetScrollDelta().y);
    });

    character_node->SetUpdateCallback([&](float delta_time) {
        camera_controller.SetTarget(character->GetPosition());
        camera_controller.Update(delta_time);

        const int width = engine.GetWindow()->GetWidth();
        const int height = engine.GetWindow()->GetHeight();
        if (height > 0) {
            camera.SetAspectRatio(
                static_cast<float>(width) / static_cast<float>(height));
        }
        examples::physics::UpdateRenderResources(
            &render_resources, scene, camera,
            engine.GetCurrentFrameIndex());
    });
    engine.SetPreRenderCallback(
        [&](IRHICommandBuffer* command_buffer,
            const RenderFrameData& frame_data) {
            render_resources.shadows.Render(command_buffer, frame_data);
        });

    engine.Run();
    render_resources.Cleanup();
    return 0;
}
