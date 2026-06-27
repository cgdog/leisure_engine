#include "../example_paths.h"

#include <leisure/core/engine.h>
#include <leisure/core/resource_manager.h>
#include <leisure/core/window.h>
#include <leisure/input/input_system.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

using namespace leisure;

int main(int argc, char* argv[]) {
    spdlog::set_level(spdlog::level::debug);
    SPDLOG_INFO("=== Custom Shader Example ===");

    EngineConfig config;
    config.window_title = "Leisure Engine - Custom Shader Material";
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

    ResourceManager resource_mgr(device);

    auto mesh = resource_mgr.CreateProceduralMesh("sphere");
    if (!mesh) {
        SPDLOG_ERROR("Failed to create sphere mesh");
        return -1;
    }

    MeshHandle mesh_handle = renderer->CreateMesh(mesh->ToMeshData());
    if (mesh_handle == INVALID_MESH) {
        SPDLOG_ERROR("Failed to create renderer mesh");
        return -1;
    }

    ShaderHandle vert = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "custom_wave.vert.slang"), "main");
    ShaderHandle frag = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "custom_wave.frag.slang"), "main");
    if (vert == INVALID_SHADER || frag == INVALID_SHADER) {
        SPDLOG_ERROR("Failed to load custom shaders");
        return -1;
    }

    PipelineHandle pipeline = renderer->CreateGraphicsPipeline(vert, frag);
    if (pipeline == INVALID_PIPELINE) {
        SPDLOG_ERROR("Failed to create custom shader pipeline");
        return -1;
    }

    auto node = scene->CreateNode("custom_wave_sphere");
    node->SetMesh(mesh_handle);
    node->SetPipeline(pipeline);
    node->GetTransform().SetScale(glm::vec3(1.1f));

    MaterialParameters material;
    material.SetVector4("tint", glm::vec4(0.15f, 0.85f, 1.0f, 1.0f));
    material.SetFloat("time", 0.0f);
    material.SetFloat("waveStrength", 0.05f);
    node->SetMaterial(material);

    float elapsed = 0.0f;

    engine.SetRenderCallback([&](float delta_time) {
        elapsed += delta_time;
        if (input->GetKeyboard()->IsKeyDown(KeyCode::Escape)) {
            window->RequestClose();
            return;
        }

        node->GetTransform().SetRotation(glm::vec3(0.0f, elapsed * 0.7f, 0.0f));

        const int win_width = std::max(1, window->GetFramebufferWidth());
        const int win_height = std::max(1, window->GetFramebufferHeight());
        float aspect =
            static_cast<float>(win_width) / static_cast<float>(win_height);

        glm::mat4 view = glm::lookAt(
            glm::vec3(0.0f, 0.25f, 3.0f),
            glm::vec3(0.0f, 0.0f, 0.0f),
            glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), aspect, 0.05f, 100.0f);

        FrameParams frame;
        frame.view_proj = proj * view;
        node->SetFrameParams(frame);

        auto current_material = node->GetMaterial();
        current_material.SetFloat("time", elapsed);
        current_material.SetFloat("waveStrength", 0.04f + 0.02f * (0.5f + 0.5f * std::sin(elapsed * 1.7f)));
        current_material.SetVector4("tint", glm::vec4(
            0.2f + 0.2f * std::sin(elapsed * 0.8f),
            0.75f,
            1.0f,
            1.0f));
        node->SetMaterial(current_material);
    });

    engine.Run();

    SPDLOG_INFO("Application exited successfully");
    return 0;
}
