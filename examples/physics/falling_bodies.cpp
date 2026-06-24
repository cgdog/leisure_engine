#include "physics_example_utils.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>

#include <array>
#include <string>

#include <spdlog/spdlog.h>

using namespace leisure;

int main(int argc, char* argv[]) {
    EngineConfig config;
    config.window_title = "Leisure Engine - Physics Falling Bodies";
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
    ResourceManager resource_manager(engine.GetDevice());

    examples::physics::RenderResources render_resources;
    if (!examples::physics::CreateRenderResources(
            argv[0], &engine, &resource_manager, scene,
            &render_resources)) {
        return -1;
    }

    using examples::physics::CreateBox;
    using examples::physics::CreateCone;
    using examples::physics::CreateCylinder;
    using examples::physics::CreateSphere;

    CreateBox(
        physics_world, scene, renderer, &resource_manager,
        &render_resources, "Ground", glm::vec3(0.0f, -0.5f, 0.0f),
        glm::vec3(18.0f, 1.0f, 14.0f),
        glm::vec4(0.32f, 0.36f, 0.42f, 1.0f),
        PhysicsMotionType::Static);

    CreateSphere(
        physics_world, scene, renderer, &resource_manager,
        &render_resources, "GroundSphere", glm::vec3(-2.5f, 0.7f, 0.5f),
        0.7f, glm::vec4(0.2f, 0.55f, 1.0f, 1.0f),
        PhysicsMotionType::Dynamic);
    CreateBox(
        physics_world, scene, renderer, &resource_manager,
        &render_resources, "GroundCube", glm::vec3(0.0f, 0.65f, 0.0f),
        glm::vec3(1.3f), glm::vec4(0.9f, 0.25f, 0.18f, 1.0f),
        PhysicsMotionType::Dynamic);
    CreateCone(
        physics_world, scene, renderer, &resource_manager,
        &render_resources, "GroundCone", glm::vec3(2.4f, 0.8f, 0.4f),
        0.8f, 1.6f, glm::vec4(0.95f, 0.7f, 0.16f, 1.0f),
        PhysicsMotionType::Dynamic);
    CreateCylinder(
        physics_world, scene, renderer, &resource_manager,
        &render_resources, "GroundCylinder",
        glm::vec3(0.8f, 0.9f, -2.1f), 0.7f, 1.8f,
        glm::vec4(0.25f, 0.85f, 0.42f, 1.0f),
        PhysicsMotionType::Dynamic);

    const std::array<glm::vec4, 5> colors = {
        glm::vec4(0.95f, 0.25f, 0.2f, 1.0f),
        glm::vec4(0.2f, 0.65f, 1.0f, 1.0f),
        glm::vec4(0.95f, 0.75f, 0.16f, 1.0f),
        glm::vec4(0.35f, 0.9f, 0.45f, 1.0f),
        glm::vec4(0.75f, 0.35f, 1.0f, 1.0f),
    };
    for (int row = 0; row < 5; ++row) {
        for (int column = 0; column < 5; ++column) {
            const float x = (column - 2) * 1.05f;
            const float y = 5.0f + row * 1.15f;
            const float z = ((row + column) % 3 - 1) * 0.85f;
            const std::string name =
                "FallingSphere_" + std::to_string(row) + "_" +
                std::to_string(column);
            CreateSphere(
                physics_world, scene, renderer, &resource_manager,
                &render_resources, name.c_str(),
                glm::vec3(x, y, z), 0.42f, colors[(row + column) % colors.size()],
                PhysicsMotionType::Dynamic, 0.45f);
        }
    }
    physics_world->OptimizeBroadPhase();

    Camera::Config camera_config;
    camera_config.position = glm::vec3(11.0f, 8.0f, 14.0f);
    camera_config.near_plane = 0.05f;
    camera_config.far_plane = 100.0f;
    Camera camera(camera_config);
    camera.LookAt(glm::vec3(0.0f, 3.0f, 0.0f));

    engine.SetRenderCallback([&](float) {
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
