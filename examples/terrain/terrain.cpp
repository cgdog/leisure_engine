#include "../example_paths.h"

#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/render/cascaded_shadow_map.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <leisure/terrain/terrain.h>
#include <leisure/ui/game_ui.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include <GLFW/glfw3.h>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/spdlog.h>

using namespace leisure;

namespace {

MaterialParameters MakeTerrainMaterial() {
    MaterialParameters material;
    material.SetVector4("baseColorFactor", glm::vec4(0.72f, 0.78f, 0.58f, 1.0f));
    material.SetFloat("metallicFactor", 0.0f);
    material.SetFloat("roughnessFactor", 0.82f);
    material.SetFloat("occlusionStrength", 1.0f);
    material.SetFloat("emissiveStrength", 0.0f);
    return material;
}

MaterialParameters MakeObjectMaterial(const glm::vec4& color) {
    MaterialParameters material;
    material.SetVector4("baseColorFactor", color);
    material.SetFloat("metallicFactor", 0.0f);
    material.SetFloat("roughnessFactor", 0.55f);
    material.SetFloat("occlusionStrength", 1.0f);
    material.SetFloat("emissiveStrength", 0.0f);
    return material;
}

}  // namespace

int main(int argc, char* argv[]) {
    spdlog::set_level(spdlog::level::debug);

    EngineConfig config;
    config.window_title = "Leisure Engine - Terrain";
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
        leisure::examples::ShaderPath(argv[0], "physics_pbr.frag.slang"),
        "main");
    const PipelineHandle pipeline =
        renderer->CreateGraphicsPipeline(vertex, fragment);
    if (pipeline == INVALID_PIPELINE) return -1;

    auto environment_map = resources.LoadEnvironmentMap(
        leisure::examples::AssetPath(argv[0], "physics", "environment.hdr"),
        256);
    if (environment_map && environment_map->IsLoaded()) {
        const auto register_texture = [renderer](
            const std::shared_ptr<Texture>& texture) {
            return renderer->RegisterTexture(
                texture->GetRHITexture(), texture->GetRHISampler());
        };
        RenderEnvironment environment;
        environment.skybox =
            register_texture(environment_map->GetSkybox());
        environment.irradiance =
            register_texture(environment_map->GetIrradiance());
        environment.prefiltered =
            register_texture(environment_map->GetPrefiltered());
        environment.brdf_lut =
            register_texture(environment_map->GetBRDFLUT());
        environment.intensity = 0.65f;
        scene->SetEnvironment(environment);
    } else {
        SPDLOG_WARN("Terrain example could not load environment.hdr");
    }

    TerrainDesc terrain_desc;
    terrain_desc.size = glm::vec2(96.0f, 96.0f);
    terrain_desc.component_count_x = 4;
    terrain_desc.component_count_z = 4;
    terrain_desc.quads_per_component = 24;
    terrain_desc.height_scale = 1.0f;
    terrain_desc.uv_scale = glm::vec2(12.0f);
    terrain_desc.height_function = [](float x, float z) {
        const float rolling = std::sin(x * 0.12f) * 1.4f +
            std::cos(z * 0.16f) * 1.0f;
        const float ridge = std::sin((x + z) * 0.055f) * 1.8f;
        const float basin = -std::exp(-(x * x + (z + 10.0f) * (z + 10.0f)) / 420.0f) * 2.0f;
        return rolling + ridge + basin;
    };

    Terrain terrain;
    if (!terrain.Initialize(renderer, terrain_desc)) return -1;

    std::vector<std::shared_ptr<SceneNode>> nodes;
    auto terrain_node =
        terrain.CreateNode(scene, pipeline, MakeTerrainMaterial());
    if (!terrain_node) return -1;
    nodes.push_back(terrain_node);

    auto sphere_mesh = resources.CreateProceduralMesh("sphere");
    auto cube_mesh = resources.CreateProceduralMesh("cube");
    auto capsule_mesh = resources.CreateProceduralMesh("capsule");
    if (!sphere_mesh || !cube_mesh || !capsule_mesh) return -1;
    const MeshHandle sphere = renderer->CreateMesh(sphere_mesh->ToMeshData());
    const MeshHandle cube = renderer->CreateMesh(cube_mesh->ToMeshData());
    const MeshHandle capsule =
        renderer->CreateMesh(capsule_mesh->ToMeshData());

    auto add_marker = [&](const std::string& name, MeshHandle mesh,
                          const glm::vec3& position,
                          const glm::vec3& scale,
                          const glm::vec4& color) {
        auto node = scene->CreateNode(name);
        node->SetMesh(mesh);
        node->SetPipeline(pipeline);
        node->GetTransform().SetPosition(position);
        node->GetTransform().SetScale(scale);
        node->SetMaterial(MakeObjectMaterial(color));
        nodes.push_back(node);
        return node;
    };
    add_marker(
        "terrain_marker_a", sphere,
        {-14.0f, terrain.GetHeight(-14.0f, -12.0f) + 1.1f, -12.0f},
        {1.5f, 1.5f, 1.5f}, {0.78f, 0.24f, 0.20f, 1.0f});
    add_marker(
        "terrain_marker_b", cube,
        {8.0f, terrain.GetHeight(8.0f, -20.0f) + 1.1f, -20.0f},
        {2.2f, 2.2f, 2.2f}, {0.20f, 0.42f, 0.82f, 1.0f});
    add_marker(
        "terrain_marker_c", sphere,
        {18.0f, terrain.GetHeight(18.0f, 6.0f) + 1.2f, 6.0f},
        {1.8f, 1.8f, 1.8f}, {0.30f, 0.72f, 0.38f, 1.0f});

    constexpr float kCharacterRadius = 0.48f;
    constexpr float kCharacterHalfHeight = kCharacterRadius * 2.0f;
    glm::vec3 character_position(
        0.0f, terrain.GetHeight(0.0f, -2.0f) + kCharacterHalfHeight,
        -2.0f);
    glm::vec3 character_velocity(0.0f);
    bool character_grounded = true;
    bool previous_jump_pressed = false;
    auto character = add_marker(
        "terrain_character", capsule, character_position,
        glm::vec3(kCharacterRadius * 2.0f),
        {0.95f, 0.72f, 0.18f, 1.0f});

    AmbientLight ambient;
    ambient.color = glm::vec3(0.10f, 0.12f, 0.13f);
    ambient.intensity = 1.0f;
    scene->SetAmbientLight(ambient);

    CascadedShadowMap shadows;
    CascadedShadowConfig shadow_config;
    shadow_config.enabled = true;
    shadow_config.resolution = 2048;
    shadow_config.cascade_count = 4;
    shadow_config.max_distance = 120.0f;
    shadow_config.depth_padding = 35.0f;
    shadow_config.bias = 0.00045f;
    shadow_config.normal_bias = 0.0010f;
    if (!shadows.Initialize(
            engine.GetDevice(), renderer,
            leisure::examples::ShaderPath(argv[0], "csm_depth.vert.slang"),
            shadow_config, engine.GetFramesInFlight())) {
        return -1;
    }

    bool shadows_enabled = true;
    float camera_distance = 11.5f;
    float character_speed = 8.0f;
    glm::vec3 light_direction =
        glm::normalize(glm::vec3(0.75f, 0.48f, 0.35f));
    glm::vec3 light_color = glm::vec3(1.0f, 0.92f, 0.78f);
    float light_intensity = 4.2f;
    engine.SetUICallback([&](GameUI& ui) {
        ui.SetNextWindowSize(320.0f, 0.0f);
        if (ui.BeginWindow("Terrain")) {
            ui.Checkbox("Directional shadows", &shadows_enabled);
            ui.ColorEdit3("Light color", &light_color);
            ui.SliderFloat("Light intensity", &light_intensity, 0.0f, 8.0f);
            ui.SliderFloat("Camera distance", &camera_distance, 5.0f, 24.0f);
            ui.SliderFloat("Character speed", &character_speed, 2.0f, 14.0f);
            ui.SliderFloat(
                "Shadow bias", &shadows.GetConfig().bias,
                0.0f, 0.003f, "%.5f");
            ui.SliderFloat(
                "Normal bias", &shadows.GetConfig().normal_bias,
                0.0f, 0.006f, "%.5f");
            ui.TextFormat("Components: %u x %u",
                          terrain_desc.component_count_x,
                          terrain_desc.component_count_z);
            ui.TextFormat("Quads/component: %u",
                          terrain_desc.quads_per_component);
        }
        ui.EndWindow();
    });

    auto* glfw_window =
        static_cast<GLFWwindow*>(engine.GetWindow()->GetNativeWindow());
    float time = 0.0f;
    float camera_yaw = 0.0f;
    float camera_pitch = glm::radians(28.0f);
    bool rotating_camera = false;
    double last_mouse_x = 0.0;
    double last_mouse_y = 0.0;
    engine.SetRenderCallback([&](float delta_time) {
        time += delta_time;
        if (glfwGetKey(glfw_window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
            glfwSetWindowShouldClose(glfw_window, GLFW_TRUE);
        }

        GameUI* game_ui = engine.GetGameUI();
        const bool mouse_captured =
            game_ui && game_ui->WantsMouseCapture();
        const bool keyboard_captured =
            game_ui && game_ui->WantsKeyboardCapture();
        double mouse_x = 0.0;
        double mouse_y = 0.0;
        glfwGetCursorPos(glfw_window, &mouse_x, &mouse_y);
        const bool right_mouse_down =
            glfwGetMouseButton(glfw_window, GLFW_MOUSE_BUTTON_RIGHT) ==
            GLFW_PRESS;
        if (right_mouse_down && !mouse_captured) {
            if (!rotating_camera) {
                rotating_camera = true;
                last_mouse_x = mouse_x;
                last_mouse_y = mouse_y;
            } else {
                const float sensitivity = 0.0035f;
                const double dx = mouse_x - last_mouse_x;
                const double dy = mouse_y - last_mouse_y;
                camera_yaw -= static_cast<float>(dx) * sensitivity;
                camera_pitch -= static_cast<float>(dy) * sensitivity;
                last_mouse_x = mouse_x;
                last_mouse_y = mouse_y;
            }
        } else {
            rotating_camera = false;
        }

        const float camera_turn_speed = 1.6f;
        if (!keyboard_captured &&
            glfwGetKey(glfw_window, GLFW_KEY_LEFT) == GLFW_PRESS) {
            camera_yaw += camera_turn_speed * delta_time;
        }
        if (!keyboard_captured &&
            glfwGetKey(glfw_window, GLFW_KEY_RIGHT) == GLFW_PRESS) {
            camera_yaw -= camera_turn_speed * delta_time;
        }
        if (!keyboard_captured &&
            glfwGetKey(glfw_window, GLFW_KEY_UP) == GLFW_PRESS) {
            camera_pitch += camera_turn_speed * 0.6f * delta_time;
        }
        if (!keyboard_captured &&
            glfwGetKey(glfw_window, GLFW_KEY_DOWN) == GLFW_PRESS) {
            camera_pitch -= camera_turn_speed * 0.6f * delta_time;
        }
        camera_pitch = glm::clamp(
            camera_pitch, glm::radians(12.0f), glm::radians(72.0f));

        const glm::vec3 move_forward(
            std::sin(camera_yaw), 0.0f, -std::cos(camera_yaw));
        const glm::vec3 move_right(
            std::cos(camera_yaw), 0.0f, std::sin(camera_yaw));
        glm::vec3 move(0.0f);
        if (!keyboard_captured &&
            glfwGetKey(glfw_window, GLFW_KEY_W) == GLFW_PRESS) {
            move += move_forward;
        }
        if (!keyboard_captured &&
            glfwGetKey(glfw_window, GLFW_KEY_S) == GLFW_PRESS) {
            move -= move_forward;
        }
        if (!keyboard_captured &&
            glfwGetKey(glfw_window, GLFW_KEY_D) == GLFW_PRESS) {
            move += move_right;
        }
        if (!keyboard_captured &&
            glfwGetKey(glfw_window, GLFW_KEY_A) == GLFW_PRESS) {
            move -= move_right;
        }
        if (glm::dot(move, move) > 0.0001f) {
            move = glm::normalize(move);
        }

        const bool jump_pressed =
            !keyboard_captured &&
            glfwGetKey(glfw_window, GLFW_KEY_SPACE) == GLFW_PRESS;
        if (jump_pressed && !previous_jump_pressed && character_grounded) {
            character_velocity.y = 7.0f;
            character_grounded = false;
        }
        previous_jump_pressed = jump_pressed;

        character_position.x += move.x * character_speed * delta_time;
        character_position.z += move.z * character_speed * delta_time;
        const float half_size_x = terrain_desc.size.x * 0.5f - 1.0f;
        const float half_size_z = terrain_desc.size.y * 0.5f - 1.0f;
        character_position.x =
            glm::clamp(character_position.x, -half_size_x, half_size_x);
        character_position.z =
            glm::clamp(character_position.z, -half_size_z, half_size_z);

        character_velocity.y -= 18.0f * delta_time;
        character_position.y += character_velocity.y * delta_time;
        const float ground_height =
            terrain.GetHeight(character_position.x, character_position.z) +
            kCharacterHalfHeight;
        if (character_position.y <= ground_height) {
            character_position.y = ground_height;
            character_velocity.y = 0.0f;
            character_grounded = true;
        }
        character->GetTransform().SetPosition(character_position);
        if (glm::dot(move, move) > 0.0001f) {
            const float yaw = std::atan2(move.x, -move.z);
            character->GetTransform().SetRotation(
                glm::vec3(0.0f, yaw, 0.0f));
        }

        const float aspect =
            static_cast<float>(std::max(1u, renderer->GetRenderWidth())) /
            static_cast<float>(std::max(1u, renderer->GetRenderHeight()));
        const glm::vec3 target =
            character_position + glm::vec3(0.0f, 0.75f, 0.0f);
        const glm::vec3 camera_offset(
            std::sin(camera_yaw) * std::cos(camera_pitch) * camera_distance,
            std::sin(camera_pitch) * camera_distance,
            std::cos(camera_yaw) * std::cos(camera_pitch) * camera_distance);
        const glm::vec3 camera_position(
            target + camera_offset);
        const glm::mat4 view = glm::lookAtRH(
            camera_position, target, glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::mat4 projection = glm::perspectiveRH_ZO(
            glm::radians(58.0f), aspect, 0.1f, 180.0f);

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
        DirectionalLight sun;
        sun.direction = light_direction;
        sun.color = light_color;
        sun.intensity = light_intensity;
        scene->AddDirectionalLight(sun);

        shadows.GetConfig().enabled = shadows_enabled;
        shadows.Update(
            view, glm::radians(58.0f), aspect, 0.1f, 180.0f,
            light_direction, engine.GetCurrentFrameIndex());
        for (auto& node : nodes) {
            shadows.ApplyToMaterial(&node->GetMaterial());
        }
    });

    engine.SetRenderGraphCallback(
        [&](RenderGraph& graph, const RenderFrameData& frame_data) {
            shadows.AddRenderGraphPasses(graph, frame_data);
        });

    engine.Run();
    shadows.Cleanup();
    terrain.Cleanup();
    return 0;
}
