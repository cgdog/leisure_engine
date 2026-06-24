#include "../example_paths.h"

#include <leisure/core/camera.h>
#include <leisure/core/engine.h>
#include <leisure/core/layer.h>
#include <leisure/core/resource_manager.h>
#include <leisure/render/renderer.h>
#include <leisure/scene/node.h>
#include <leisure/scene/scene.h>

#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <spdlog/spdlog.h>

using namespace leisure;

namespace {

std::shared_ptr<SceneNode> CreateNode(
    Scene* scene, IRenderer* renderer, ResourceManager* resources,
    const char* name, const char* mesh_name, PipelineHandle pipeline,
    uint32_t layer, const glm::vec3& position, const glm::vec3& scale,
    const glm::vec4& color) {
    auto mesh = resources->CreateProceduralMesh(mesh_name);
    if (!mesh) {
        return nullptr;
    }
    const MeshHandle mesh_handle = renderer->CreateMesh(mesh->ToMeshData());
    if (mesh_handle == INVALID_MESH) {
        return nullptr;
    }

    auto node = scene->CreateNode(name);
    node->SetMesh(mesh_handle);
    node->SetPipeline(pipeline);
    node->SetLayer(layer);
    node->GetTransform().SetPosition(position);
    node->GetTransform().SetScale(scale);
    MaterialParameters material;
    material.SetVector4("baseColor", color);
    node->SetMaterial(material);
    return node;
}

}  // namespace

int main(int argc, char* argv[]) {
    spdlog::set_level(spdlog::level::debug);

    EngineConfig config;
    config.window_title = "Leisure Engine - Split Screen and Layers";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_performance_stats = true;

    Engine engine;
    if (!engine.Initialize(config)) {
        return -1;
    }

    auto* scene = engine.GetScene();
    auto* renderer = engine.GetRenderer();
    auto* window = engine.GetWindow();
    ResourceManager resources(engine.GetDevice());

    const ShaderHandle vertex_shader = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "simple_color.vert.slang"),
        "main");
    const ShaderHandle fragment_shader = renderer->LoadShader(
        leisure::examples::ShaderPath(argv[0], "simple_color.frag.slang"),
        "main");
    const PipelineHandle pipeline =
        renderer->CreateGraphicsPipeline(vertex_shader, fragment_shader);
    if (pipeline == INVALID_PIPELINE) {
        return -1;
    }

    constexpr uint32_t kSharedLayer = 0;
    constexpr uint32_t kLeftLayer = 1;
    constexpr uint32_t kRightLayer = 2;

    auto floor = CreateNode(
        scene, renderer, &resources, "SharedFloor", "cube", pipeline,
        kSharedLayer, glm::vec3(0.0f, -1.2f, 0.0f),
        glm::vec3(5.0f, 0.15f, 5.0f),
        glm::vec4(0.35f, 0.38f, 0.42f, 1.0f));
    auto shared = CreateNode(
        scene, renderer, &resources, "SharedCylinder", "cylinder", pipeline,
        kSharedLayer, glm::vec3(0.0f, -0.15f, 0.0f), glm::vec3(0.8f),
        glm::vec4(0.9f, 0.75f, 0.18f, 1.0f));
    auto left_only = CreateNode(
        scene, renderer, &resources, "LeftOnlyCube", "cube", pipeline,
        kLeftLayer, glm::vec3(-1.8f, -0.25f, 0.0f), glm::vec3(0.8f),
        glm::vec4(0.9f, 0.18f, 0.15f, 1.0f));
    auto right_only = CreateNode(
        scene, renderer, &resources, "RightOnlySphere", "sphere", pipeline,
        kRightLayer, glm::vec3(1.8f, -0.25f, 0.0f), glm::vec3(0.9f),
        glm::vec4(0.15f, 0.45f, 1.0f, 1.0f));
    if (!floor || !shared || !left_only || !right_only) {
        return -1;
    }

    Camera::Config left_config;
    left_config.position = glm::vec3(0.0f, 2.5f, 7.0f);
    left_config.fov = glm::radians(52.0f);
    left_config.viewport = RenderViewport{0.0f, 0.0f, 0.5f, 1.0f};
    left_config.layer_mask =
        LayerBit(kSharedLayer) | LayerBit(kLeftLayer);
    Camera left_camera(left_config);
    left_camera.LookAt(glm::vec3(0.0f, -0.2f, 0.0f));

    Camera::Config right_config;
    right_config.position = glm::vec3(6.0f, 3.8f, 4.5f);
    right_config.fov = glm::radians(72.0f);
    right_config.viewport = RenderViewport{0.5f, 0.0f, 0.5f, 1.0f};
    right_config.layer_mask =
        LayerBit(kSharedLayer) | LayerBit(kRightLayer);
    Camera right_camera(right_config);
    right_camera.LookAt(glm::vec3(0.0f, -0.1f, 0.0f));

    auto* glfw_window = static_cast<GLFWwindow*>(window->GetNativeWindow());
    float elapsed = 0.0f;
    engine.SetRenderCallback([&](float delta_time) {
        elapsed += delta_time;
        if (glfwGetKey(glfw_window, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
            glfwSetWindowShouldClose(glfw_window, GLFW_TRUE);
        }

        shared->GetTransform().SetRotation(
            glm::vec3(0.0f, elapsed * 0.7f, 0.0f));
        left_only->GetTransform().SetRotation(
            glm::vec3(elapsed * 0.25f, elapsed, 0.0f));
        right_only->GetTransform().SetRotation(
            glm::vec3(0.0f, -elapsed * 0.8f, 0.0f));

        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(glfw_window, &width, &height);
        if (height > 0) {
            const float half_aspect =
                (static_cast<float>(width) * 0.5f) /
                static_cast<float>(height);
            left_camera.SetAspectRatio(half_aspect);
            right_camera.SetAspectRatio(half_aspect);
        }
        scene->SetRenderViews({
            left_camera.CreateRenderView(),
            right_camera.CreateRenderView(),
        });
    });

    engine.Run();
    return 0;
}
