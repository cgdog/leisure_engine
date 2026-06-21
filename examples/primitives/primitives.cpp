#define GLM_FORCE_DEPTH_ZERO_TO_ONE 1
#include <leisure/core/engine.h>
#include <leisure/core/window.h>
#include <leisure/core/resource_manager.h>
#include <leisure/scene/scene.h>
#include <leisure/scene/node.h>
#include <leisure/render/renderer.h>
#include <spdlog/spdlog.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>

using namespace leisure;

/**
 * @brief Blinn-Phong primitives example.
 *
 * Renders Cube, Quad, Sphere, Icosphere, Cylinder, and Cone in a row
 * with a checkerboard texture and directional lighting.
 * Each primitive auto-rotates around its Y axis.
 * Press SPACE to toggle rotation on/off.
 */

int main() {
    spdlog::set_level(spdlog::level::debug);
    SPDLOG_INFO("=== Primitives Example: Blinn-Phong Lit ===");

    EngineConfig config;
    config.window_title = "Leisure Engine - Blinn-Phong Primitives";
    config.window_width = 1280;
    config.window_height = 720;

    Engine engine;
    if (!engine.Initialize(config)) {
        SPDLOG_ERROR("Failed to initialize engine");
        return -1;
    }

    auto* scene = engine.GetScene();
    auto* renderer = engine.GetRenderer();
    auto* device = engine.GetDevice();
    auto* window = engine.GetWindow();

    // Create resource manager
    ResourceManager resource_mgr(device);

    // ========== Load checkerboard texture ==========
    std::string texture_path = "/Users/bytedance/Code/cg/leisure_engine/examples/primitives/checkerboard.png";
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
        "/Users/bytedance/Code/cg/leisure_engine/shaders/blinn_phong.vert.slang", "main");
    ShaderHandle bp_frag = renderer->LoadShader(
        "/Users/bytedance/Code/cg/leisure_engine/shaders/blinn_phong.frag.slang", "main");

    if (bp_vert == INVALID_SHADER || bp_frag == INVALID_SHADER) {
        SPDLOG_ERROR("Failed to load Blinn-Phong shaders");
        return -1;
    }

    // ========== Create Blinn-Phong pipeline ==========
    PipelineHandle bp_pipeline = renderer->CreateGraphicsPipeline(bp_vert, bp_frag);
    if (bp_pipeline == INVALID_PIPELINE) {
        SPDLOG_ERROR("Failed to create Blinn-Phong pipeline");
        return -1;
    }

    // ========== Create procedural meshes ==========
    struct PrimitiveInfo {
        const char* name;
        const char* mesh_key;
        glm::vec3 position;
    };

    PrimitiveInfo primitives_info[] = {
        {"Cube",      "cube",      glm::vec3(-2.5f, 0.0f, 0.0f)},
        {"Quad",      "quad",      glm::vec3(-1.5f, 0.0f, 0.0f)},
        {"Sphere",    "sphere",    glm::vec3(-0.5f, 0.0f, 0.0f)},
        {"Icosphere", "icosphere", glm::vec3( 0.5f, 0.0f, 0.0f)},
        {"Cylinder",  "cylinder",  glm::vec3( 1.5f, 0.0f, 0.0f)},
        {"Cone",      "cone",      glm::vec3( 2.5f, 0.0f, 0.0f)},
    };

    std::vector<std::shared_ptr<SceneNode>> primitive_nodes;

    for (const auto& info : primitives_info) {
        auto mesh = resource_mgr.CreateProceduralMesh(std::string(info.mesh_key));
        if (!mesh) {
            SPDLOG_ERROR("Failed to create {} mesh", info.mesh_key);
            return -1;
        }

        MeshHandle mesh_handle = renderer->CreateMesh(mesh->ToMeshData());
        if (mesh_handle == INVALID_MESH) {
            SPDLOG_ERROR("Failed to create {} mesh in renderer", info.mesh_key);
            return -1;
        }

        auto node = scene->CreateNode(std::string(info.name));
        node->SetMesh(mesh_handle);
        node->SetPipeline(bp_pipeline);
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
    GLFWwindow* glfw_window = static_cast<GLFWwindow*>(window->GetNativeWindow());

    engine.SetRenderCallback([&](float delta_time) {
        // Handle spacebar toggle via GLFW
        static bool space_was_pressed = false;
        bool space_pressed = glfwGetKey(glfw_window, GLFW_KEY_SPACE) == GLFW_PRESS;
        if (space_pressed && !space_was_pressed) {
            rotating = !rotating;
            SPDLOG_INFO("Rotation: {}", rotating ? "ON" : "OFF");
        }
        space_was_pressed = space_pressed;

        if (rotating) {
            rotation_angle += glm::radians(60.0f) * delta_time;

            for (size_t i = 0; i < primitive_nodes.size(); ++i) {
                float speed_mult = 1.0f + static_cast<float>(i) * 0.15f;
                float angle = rotation_angle * speed_mult;
                primitive_nodes[i]->GetTransform().SetRotation(glm::vec3(0.0f, angle, 0.0f));
            }
        }

        // Compute view-projection matrix every frame
        int win_width, win_height;
        glfwGetFramebufferSize(glfw_window, &win_width, &win_height);
        float aspect = static_cast<float>(win_width) / static_cast<float>(win_height);

        glm::mat4 view = glm::lookAt(
            glm::vec3(0.0f, 0.5f, 4.0f),  // camera position (slightly above, further back)
            glm::vec3(0.0f, 0.0f, 0.0f),  // look at origin
            glm::vec3(0.0f, 1.0f, 0.0f)   // up vector
        );

        glm::mat4 proj = glm::perspective(
            glm::radians(60.0f),  // FOV
            aspect,
            0.05f,   // near plane (closer, since primitives are at z=0)
            100.0f   // far plane
        );

        FrameParams frame;
        frame.view_proj = proj * view;

        for (auto& node : primitive_nodes) {
            node->SetFrameParams(frame);
        }
    });

    // Run engine loop
    engine.Run();

    SPDLOG_INFO("Application exited successfully");
    return 0;
}
