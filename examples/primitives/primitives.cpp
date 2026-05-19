#include <leisure/core/engine.h>
#include <leisure/render/renderer.h>
#include <spdlog/spdlog.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <chrono>

using namespace leisure;

/**
 * @brief Triangle rendering example with rotation animation.
 * 
 * Demonstrates:
 * - Using Engine's resource management API (LoadShader, CreateMesh, CreatePipeline)
 * - Submitting draw calls via IRenderer::SubmitDraw()
 * - Dynamic transform updates per frame
 */

class PrimitivesExample {
public:
    PrimitivesExample(IRenderer* renderer)
        : renderer_(renderer)
        , triangle_mesh_(INVALID_MESH)
        , triangle_pipeline_(INVALID_PIPELINE)
        , rotation_angle_(0.0f) {
    }
    
    ~PrimitivesExample() {
        Cleanup();
    }
    
    bool Initialize() {
        SPDLOG_INFO("Initializing PrimitivesExample");
        
        // 1. Load shaders (Engine handles compilation and Vulkan module creation)
        ShaderHandle vertex_shader = renderer_->LoadShader(
            "/Users/bytedance/Code/cg/leisure_engine/shaders/triangle.vert.slang", "main");
        if (vertex_shader == INVALID_SHADER) {
            SPDLOG_ERROR("Failed to load vertex shader");
            return false;
        }
        
        ShaderHandle fragment_shader = renderer_->LoadShader(
            "/Users/bytedance/Code/cg/leisure_engine/shaders/triangle.frag.slang", "main");
        if (fragment_shader == INVALID_SHADER) {
            SPDLOG_ERROR("Failed to load fragment shader");
            renderer_->DestroyShader(vertex_shader);
            return false;
        }
        
        // 2. Create mesh (Engine handles buffer creation and data upload)
        MeshData mesh_data;
        mesh_data.vertices = {
            {{0.0f, -0.5f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},  // Bottom - Red
            {{0.5f, 0.5f, 0.0f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},   // Top right - Green
            {{-0.5f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.5f, 1.0f}, {0.0f, 0.0f, 1.0f}}   // Top left - Blue
        };
        
        triangle_mesh_ = renderer_->CreateMesh(mesh_data);
        if (triangle_mesh_ == INVALID_MESH) {
            SPDLOG_ERROR("Failed to create mesh");
            renderer_->DestroyShader(vertex_shader);
            renderer_->DestroyShader(fragment_shader);
            return false;
        }
        
        // 3. Create graphics pipeline (Engine handles pipeline creation)
        triangle_pipeline_ = renderer_->CreateGraphicsPipeline(vertex_shader, fragment_shader);
        if (triangle_pipeline_ == INVALID_PIPELINE) {
            SPDLOG_ERROR("Failed to create pipeline");
            renderer_->DestroyMesh(triangle_mesh_);
            renderer_->DestroyShader(vertex_shader);
            renderer_->DestroyShader(fragment_shader);
            return false;
        }
        
        SPDLOG_INFO("PrimitivesExample initialized successfully");
        return true;
    }
    
    void Update(float delta_time) {
        // Update rotation angle (90 degrees per second)
        rotation_angle_ += glm::radians(90.0f) * delta_time;
    }
    
    void Render() {
        // Calculate rotation transform
        Transform transform;
        transform.SetRotation(glm::vec3(0.0f, 0.0f, rotation_angle_));
        transform.Update();  // Update the local matrix
        
        // Setup material (default white)
        MaterialParams material;
        material.base_color = glm::vec4(1.0f);
        
        // Submit draw call (Engine will process this in RenderFrame)
        DrawCall draw_call;
        draw_call.pipeline = triangle_pipeline_;
        draw_call.mesh = triangle_mesh_;
        draw_call.transform = transform;
        draw_call.material = material;
        
        renderer_->SubmitDraw(draw_call);
    }
    
    void Cleanup() {
        if (triangle_pipeline_ != INVALID_PIPELINE) {
            renderer_->DestroyPipeline(triangle_pipeline_);
            triangle_pipeline_ = INVALID_PIPELINE;
        }
        
        if (triangle_mesh_ != INVALID_MESH) {
            renderer_->DestroyMesh(triangle_mesh_);
            triangle_mesh_ = INVALID_MESH;
        }
    }
    
private:
    IRenderer* renderer_;
    MeshHandle triangle_mesh_;
    PipelineHandle triangle_pipeline_;
    float rotation_angle_;
};

int main() {
    spdlog::set_level(spdlog::level::debug);
    SPDLOG_INFO("=== Primitives Example: Rotating Triangle ===");
    
    EngineConfig config;
    config.window_title = "Primitives - Rotating Triangle";
    config.window_width = 1280;
    config.window_height = 720;
    
    Engine engine;
    if (!engine.Initialize(config)) {
        SPDLOG_ERROR("Failed to initialize engine");
        return -1;
    }
    
    // Create primitives example
    auto primitives = std::make_unique<PrimitivesExample>(engine.GetRenderer());
    
    if (!primitives->Initialize()) {
        SPDLOG_ERROR("Failed to initialize primitives example");
        return -1;
    }
    
    // Register render callback
    auto last_time = std::chrono::high_resolution_clock::now();
    engine.SetRenderCallback([primitives = primitives.get(), &last_time](IRHICommandBuffer*, uint32_t) {
        auto current_time = std::chrono::high_resolution_clock::now();
        float delta_time = std::chrono::duration<float>(current_time - last_time).count();
        last_time = current_time;
        
        // Update animation
        primitives->Update(delta_time);
        
        // Submit draw calls
        primitives->Render();
    });
    
    // Run engine loop
    engine.Run();
    
    // Cleanup
    primitives.reset();
    engine.Shutdown();
    
    SPDLOG_INFO("Application exited successfully");
    return 0;
}
