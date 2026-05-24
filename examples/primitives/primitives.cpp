#include <leisure/core/engine.h>
#include <leisure/scene/scene.h>
#include <leisure/scene/node.h>
#include <spdlog/spdlog.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

using namespace leisure;

/**
 * @brief Scene-based triangle rendering example with rotation animation.
 * 
 * Demonstrates:
 * - Using Scene and SceneNode for hierarchy management
 * - Setting up node transforms, meshes, and materials
 * - Per-node update callbacks for animation
 * - Automatic draw call submission via Scene
 */

int main() {
    spdlog::set_level(spdlog::level::debug);
    SPDLOG_INFO("=== Scene Example: Rotating Triangle ===");
    
    EngineConfig config;
    config.window_title = "Scene - Rotating Triangle";
    config.window_width = 1280;
    config.window_height = 720;
    
    Engine engine;
    if (!engine.Initialize(config)) {
        SPDLOG_ERROR("Failed to initialize engine");
        return -1;
    }
    
    // Get scene and renderer
    auto* scene = engine.GetScene();
    auto* renderer = engine.GetRenderer();
    
    // Load shaders
    ShaderHandle vertex_shader = renderer->LoadShader(
        "/Users/bytedance/Code/cg/leisure_engine/shaders/triangle.vert.slang", "main");
    if (vertex_shader == INVALID_SHADER) {
        SPDLOG_ERROR("Failed to load vertex shader");
        return -1;
    }
    
    ShaderHandle fragment_shader = renderer->LoadShader(
        "/Users/bytedance/Code/cg/leisure_engine/shaders/triangle.frag.slang", "main");
    if (fragment_shader == INVALID_SHADER) {
        SPDLOG_ERROR("Failed to load fragment shader");
        renderer->DestroyShader(vertex_shader);
        return -1;
    }
    
    // Create mesh
    MeshData mesh_data;
    mesh_data.vertices = {
        {{0.0f, -0.5f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},  // Bottom - Red
        {{0.5f, 0.5f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},   // Top right - Green
        {{-0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.5f, 1.0f}, {0.0f, 0.0f, 1.0f}}   // Top left - Blue
    };
    
    MeshHandle triangle_mesh = renderer->CreateMesh(mesh_data);
    if (triangle_mesh == INVALID_MESH) {
        SPDLOG_ERROR("Failed to create mesh");
        renderer->DestroyShader(vertex_shader);
        renderer->DestroyShader(fragment_shader);
        return -1;
    }
    
    // Create pipeline
    PipelineHandle triangle_pipeline = renderer->CreateGraphicsPipeline(vertex_shader, fragment_shader);
    if (triangle_pipeline == INVALID_PIPELINE) {
        SPDLOG_ERROR("Failed to create pipeline");
        renderer->DestroyMesh(triangle_mesh);
        renderer->DestroyShader(vertex_shader);
        renderer->DestroyShader(fragment_shader);
        return -1;
    }
    
    // Create scene node for the triangle
    auto triangle_node = scene->CreateNode("Triangle");
    triangle_node->SetMesh(triangle_mesh);
    triangle_node->SetPipeline(triangle_pipeline);
    
    // Set initial material
    MaterialParams material;
    material.base_color = glm::vec4(1.0f);
    triangle_node->SetMaterial(material);
    
    // Add rotation animation via update callback
    float rotation_angle = 0.0f;
    triangle_node->SetUpdateCallback([&rotation_angle](float delta_time) {
        // Rotate 90 degrees per second around Z axis
        rotation_angle += glm::radians(90.0f) * delta_time;
    });
    
    // Register render callback to update node transform
    engine.SetRenderCallback([triangle_node = triangle_node.get(), &rotation_angle](float delta_time) {
        // Update transform based on current rotation angle
        // Note: No need to call transform.Update() manually - SceneNode::Update() does it automatically
        Transform& transform = triangle_node->GetTransform();
        transform.SetRotation(glm::vec3(0.0f, 0.0f, rotation_angle));
    });
    
    // Run engine loop (Engine automatically calls Scene::Update and SubmitDrawCalls)
    engine.Run();
    
    // Cleanup resources (before Engine destructor destroys them)
    renderer->DestroyPipeline(triangle_pipeline);
    renderer->DestroyMesh(triangle_mesh);
    renderer->DestroyShader(vertex_shader);
    renderer->DestroyShader(fragment_shader);
    
    // Engine will be destroyed automatically when leaving scope
    // No need to call Shutdown() explicitly
    
    SPDLOG_INFO("Application exited successfully");
    return 0;
}
