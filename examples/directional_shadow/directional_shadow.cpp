#include "../example_paths.h"

#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/core/window.h>
#include <leisure/render/cascaded_shadow_map.h>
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

#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/spdlog.h>

using namespace leisure;

namespace {

glm::vec3 DirectionFromAngles(float azimuth, float elevation) {
    const float cos_elevation = std::cos(elevation);
    return glm::normalize(glm::vec3(
        cos_elevation * std::sin(azimuth),
        std::sin(elevation),
        cos_elevation * std::cos(azimuth)));
}

}  // namespace

int main(int argc, char* argv[]) {
    spdlog::set_level(spdlog::level::debug);

    EngineConfig config;
    config.window_title = "Leisure Engine - Cascaded Directional Shadows";
    config.window_width = 1440;
    config.window_height = 900;
    config.enable_game_ui = true;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) return -1;

    IRenderer* renderer = engine.GetRenderer();
    Scene* scene = engine.GetScene();
    IWindow* window = engine.GetWindow();
    ResourceManager resources(engine.GetDevice());

    const ShaderHandle scene_vertex = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "csm_scene.vert.slang"), "main");
    const ShaderHandle scene_fragment = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "csm_scene.frag.slang"), "main");
    const PipelineHandle scene_pipeline =
        renderer->CreateGraphicsPipeline(scene_vertex, scene_fragment);
    if (scene_pipeline == INVALID_PIPELINE) return -1;

    CascadedShadowConfig shadow_config;
    CascadedShadowMap shadows;
    if (!shadows.Initialize(
            engine.GetDevice(), renderer,
            leisure::examples::ShaderPath(argv[0], "csm_depth.vert.slang"),
            shadow_config, engine.GetFramesInFlight())) {
        return -1;
    }

    const ShaderHandle compute_shader = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "compute_scale.comp.slang"), "main");
    const PipelineHandle compute_pipeline =
        renderer->CreateComputePipeline(compute_shader);
    std::array<float, 64> compute_values{};
    compute_values.fill(1.0f);
    const BufferHandle compute_buffer = renderer->CreateBuffer(
        sizeof(compute_values), RHIBufferUsage::Storage, compute_values.data());
    MaterialParameters compute_parameters;
    compute_parameters.SetBuffer("gValues", compute_buffer);
    compute_parameters.SetFloat("multiplier", 1.0f);
    compute_parameters.SetInt(
        "valueCount", static_cast<int32_t>(compute_values.size()));

    auto cube_mesh = resources.CreateProceduralMesh("cube");
    auto sphere_mesh = resources.CreateProceduralMesh("sphere");
    auto plane_mesh = resources.CreateProceduralMesh("quad");
    if (!cube_mesh || !sphere_mesh || !plane_mesh) return -1;

    const MeshHandle cube_handle =
        renderer->CreateMesh(cube_mesh->ToMeshData());
    const MeshHandle sphere_handle =
        renderer->CreateMesh(sphere_mesh->ToMeshData());
    const MeshHandle plane_handle =
        renderer->CreateMesh(plane_mesh->ToMeshData());

    std::vector<std::shared_ptr<SceneNode>> render_nodes;
    auto create_object = [&](const std::string& name, MeshHandle mesh,
                             const glm::vec3& position,
                             const glm::vec3& scale,
                             const glm::vec4& color) {
        auto node = scene->CreateNode(name);
        node->SetMesh(mesh);
        node->SetPipeline(scene_pipeline);
        node->GetTransform().SetPosition(position);
        node->GetTransform().SetScale(scale);
        MaterialParameters material;
        material.SetVector4("baseColor", color);
        shadows.ApplyToMaterial(&material);
        node->SetMaterial(material);
        render_nodes.push_back(node);
        return node;
    };

    auto ground = create_object(
        "ground", plane_handle, glm::vec3(0.0f, -0.5f, -10.0f),
        glm::vec3(50.0f), glm::vec4(0.34f, 0.38f, 0.31f, 1.0f));
    ground->GetTransform().SetRotation(
        glm::vec3(-glm::half_pi<float>(), 0.0f, 0.0f));

    create_object("near_cube", cube_handle, glm::vec3(-2.5f, 0.5f, 1.0f),
                  glm::vec3(2.0f), glm::vec4(0.82f, 0.35f, 0.22f, 1.0f));
    create_object("near_sphere", sphere_handle, glm::vec3(2.2f, 0.6f, -1.0f),
                  glm::vec3(2.2f), glm::vec4(0.22f, 0.48f, 0.82f, 1.0f));
    create_object("middle_tower", cube_handle, glm::vec3(-4.0f, 2.0f, -10.0f),
                  glm::vec3(2.2f, 5.0f, 2.2f),
                  glm::vec4(0.72f, 0.62f, 0.28f, 1.0f));
    create_object("middle_sphere", sphere_handle, glm::vec3(3.5f, 1.0f, -13.0f),
                  glm::vec3(3.0f), glm::vec4(0.32f, 0.72f, 0.48f, 1.0f));
    create_object("far_tower", cube_handle, glm::vec3(0.0f, 3.0f, -28.0f),
                  glm::vec3(3.0f, 7.0f, 3.0f),
                  glm::vec4(0.58f, 0.38f, 0.72f, 1.0f));

    AmbientLight ambient;
    ambient.color = glm::vec3(0.12f, 0.14f, 0.18f);
    scene->SetAmbientLight(ambient);

    float light_azimuth = glm::radians(35.0f);
    float light_elevation = glm::radians(55.0f);
    float light_intensity = 1.25f;
    float camera_distance = 20.0f;
    float camera_azimuth = 0.35f;
    float camera_elevation = 0.32f;
    const float camera_fov = glm::radians(55.0f);
    const float near_plane = 0.1f;
    const float far_plane = 100.0f;
    glm::mat4 current_view(1.0f);
    glm::vec3 current_light_direction(0.0f, 1.0f, 0.0f);

    engine.SetUICallback([&](GameUI& ui) {
        ui.SetNextWindowSize(330.0f, 0.0f);
        if (ui.BeginWindow("Directional Shadow")) {
            CascadedShadowConfig& settings = shadows.GetConfig();
            ui.Checkbox("Shadows", &settings.enabled);
            ui.Checkbox("Cascade colors", &settings.visualize_cascades);
            int cascade_count = static_cast<int>(settings.cascade_count);
            if (ui.SliderInt("Cascades", &cascade_count, 1, 4)) {
                settings.cascade_count =
                    static_cast<uint32_t>(cascade_count);
            }
            ui.SliderFloat("Split lambda", &settings.split_lambda, 0.0f,
                           1.0f);
            ui.SliderFloat("Shadow distance", &settings.max_distance, 10.0f,
                           90.0f);
            ui.SliderFloat("Depth padding", &settings.depth_padding, 1.0f,
                           50.0f);
            ui.SliderFloat("Bias", &settings.bias, 0.0001f, 0.01f, "%.5f");
            ui.SliderFloat("Normal bias", &settings.normal_bias, 0.0001f,
                           0.02f, "%.5f");
            ui.Separator();
            ui.SliderAngle("Light azimuth", &light_azimuth, -180.0f,
                           180.0f);
            ui.SliderAngle("Light elevation", &light_elevation, 5.0f,
                           85.0f);
            ui.SliderFloat("Intensity", &light_intensity, 0.0f, 3.0f);
            ui.SliderFloat("Camera distance", &camera_distance, 8.0f, 40.0f);
            const auto& splits = shadows.GetCascadeSplits();
            ui.TextFormat("Splits: %.1f / %.1f / %.1f / %.1f", splits[0],
                          splits[1], splits[2], splits[3]);
        }
        ui.EndWindow();
    });

    GameUI* game_ui = engine.GetGameUI();
    GLFWwindow* glfw_window =
        static_cast<GLFWwindow*>(window->GetNativeWindow());
    engine.SetRenderCallback([&](float delta_time) {
        if (!game_ui || !game_ui->WantsKeyboardCapture()) {
            if (glfwGetKey(glfw_window, GLFW_KEY_LEFT) == GLFW_PRESS) {
                camera_azimuth -= delta_time;
            }
            if (glfwGetKey(glfw_window, GLFW_KEY_RIGHT) == GLFW_PRESS) {
                camera_azimuth += delta_time;
            }
            if (glfwGetKey(glfw_window, GLFW_KEY_UP) == GLFW_PRESS) {
                camera_elevation = std::min(1.25f, camera_elevation + delta_time);
            }
            if (glfwGetKey(glfw_window, GLFW_KEY_DOWN) == GLFW_PRESS) {
                camera_elevation = std::max(0.08f, camera_elevation - delta_time);
            }
        }

        int width = 1;
        int height = 1;
        glfwGetFramebufferSize(glfw_window, &width, &height);
        const float aspect = static_cast<float>(width) /
            static_cast<float>(std::max(height, 1));
        const glm::vec3 target(0.0f, 1.0f, -8.0f);
        const glm::vec3 camera_position = target + glm::vec3(
            camera_distance * std::cos(camera_elevation) * std::sin(camera_azimuth),
            camera_distance * std::sin(camera_elevation),
            camera_distance * std::cos(camera_elevation) * std::cos(camera_azimuth));
        current_view = glm::lookAtRH(
            camera_position, target, glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::mat4 projection =
            glm::perspectiveRH_ZO(camera_fov, aspect, near_plane, far_plane);

        FrameParams frame;
        frame.view_proj = projection * current_view;
        frame.camera_pos = camera_position;
        scene->SetFrameParams(frame);
        for (auto& node : render_nodes) node->SetFrameParams(frame);

        current_light_direction =
            DirectionFromAngles(light_azimuth, light_elevation);
        scene->ClearDirectionalLights();
        DirectionalLight light;
        light.direction = current_light_direction;
        light.color = glm::vec3(1.0f, 0.94f, 0.82f);
        light.intensity = light_intensity;
        scene->AddDirectionalLight(light);

        for (auto& node : render_nodes) {
            MaterialParameters& material = node->GetMaterial();
            material.SetVector3("lightDir", current_light_direction);
            material.SetFloat("lightIntensity", light_intensity);
            material.SetVector3("ambientColor", ambient.color);
        }

        shadows.Update(
            current_view, camera_fov, aspect, near_plane, far_plane,
            current_light_direction, engine.GetCurrentFrameIndex());
        for (auto& node : render_nodes) {
            shadows.ApplyToMaterial(&node->GetMaterial());
        }
    });

    engine.SetRenderGraphCallback(
        [&](RenderGraph& graph, const RenderFrameData& frame_data) {
            if (compute_pipeline != INVALID_PIPELINE &&
                compute_buffer != INVALID_BUFFER) {
                graph.AddPass(
                    "Compute Validation",
                    nullptr,
                    [&](const RenderGraphContext& context) {
                        return renderer->DispatchCompute(
                            context.command_buffer, compute_pipeline,
                            1, 1, 1, compute_parameters);
                    });
            }
            shadows.AddRenderGraphPasses(graph, frame_data);
        });

    engine.Run();
    renderer->DestroyBuffer(compute_buffer);
    renderer->DestroyPipeline(compute_pipeline);
    renderer->DestroyShader(compute_shader);
    shadows.Cleanup();
    return 0;
}
