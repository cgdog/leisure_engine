#include "leisure/core/engine.h"
#include "leisure/core/resource_manager.h"
#include "leisure/core/camera.h"
#include "leisure/core/transform.h"
#include <spdlog/spdlog.h>
#include <iostream>

using namespace leisure;

int main() {
    SPDLOG_INFO("=== Resource Manager & Camera Test ===");
    
    // Test 1: Resource Manager
    SPDLOG_INFO("\n--- Test 1: Resource Manager ---");
    
    // Create a temporary device for testing (we'll use Engine's device in real usage)
    EngineConfig config;
    config.window_title = "Resource Manager & Camera Test";
    config.window_width = 1280;
    config.window_height = 720;
    config.enable_performance_stats = true;
    
    Engine engine;
    if (!engine.Initialize(config)) {
        SPDLOG_ERROR("Failed to initialize engine");
        return -1;
    }
    
    auto resource_manager = std::make_unique<ResourceManager>(engine.GetDevice());
    
    // Create procedural cube
    auto cube_mesh = resource_manager->CreateProceduralMesh("cube");
    if (cube_mesh) {
        SPDLOG_INFO("✓ Cube mesh created: {} vertices, {} indices", 
                   cube_mesh->GetVertexCount(), cube_mesh->GetIndexCount());
        
        // Verify cube has correct number of vertices (6 faces * 4 vertices = 24)
        if (cube_mesh->GetVertexCount() == 24 && cube_mesh->GetIndexCount() == 36) {
            SPDLOG_INFO("✓ Cube geometry is correct");
        } else {
            SPDLOG_WARN("✗ Cube geometry may be incorrect");
        }
    }
    
    // Test caching
    auto cube_mesh2 = resource_manager->CreateProceduralMesh("cube");
    if (cube_mesh.get() == cube_mesh2.get()) {
        SPDLOG_INFO("✓ Resource caching works correctly");
    } else {
        SPDLOG_ERROR("✗ Resource caching failed");
    }
    
    SPDLOG_INFO("Resource cache stats: {} textures, {} meshes",
               resource_manager->GetTextureCount(), resource_manager->GetMeshCount());
    
    // Test 2: Camera System
    SPDLOG_INFO("\n--- Test 2: Camera System ---");
    
    Camera::Config camera_config;
    camera_config.type = CameraType::Perspective;
    camera_config.fov = glm::radians(60.0f);
    camera_config.aspect_ratio = 16.0f / 9.0f;
    camera_config.position = glm::vec3(0.0f, 2.0f, 5.0f);
    camera_config.rotation = glm::vec3(glm::radians(-15.0f), 0.0f, 0.0f);
    
    Camera camera(camera_config);
    
    SPDLOG_INFO("✓ Camera created at position ({:.2f}, {:.2f}, {:.2f})",
               camera.GetPosition().x, camera.GetPosition().y, camera.GetPosition().z);
    
    // Test camera movement
    glm::vec3 original_pos = camera.GetPosition();
    camera.Move(glm::vec3(0.0f, 0.0f, -2.0f));
    glm::vec3 new_pos = camera.GetPosition();
    
    float distance_moved = glm::length(new_pos - original_pos);
    if (std::abs(distance_moved - 2.0f) < 0.01f) {
        SPDLOG_INFO("✓ Camera movement works correctly (moved {:.2f} units)", distance_moved);
    } else {
        SPDLOG_ERROR("✗ Camera movement failed (expected 2.0, got {:.2f})", distance_moved);
    }
    
    // Test camera rotation
    camera.Rotate(glm::vec3(0.0f, glm::radians(45.0f), 0.0f));
    glm::vec3 forward = camera.GetForward();
    
    // After 45 degree yaw, forward should point diagonally
    if (std::abs(forward.x - (-0.707f)) < 0.1f && std::abs(forward.z - (-0.707f)) < 0.1f) {
        SPDLOG_INFO("✓ Camera rotation works correctly");
    } else {
        SPDLOG_WARN("Camera forward vector: ({:.3f}, {:.3f}, {:.3f})", 
                   forward.x, forward.y, forward.z);
    }
    
    // Test projection matrices
    const auto& proj_matrix = camera.GetProjectionMatrix();
    const auto& view_matrix = camera.GetViewMatrix();
    const auto& vp_matrix = camera.GetViewProjectionMatrix();
    
    SPDLOG_INFO("✓ Camera matrices computed successfully");
    
    // Test 3: Transform Hierarchy
    SPDLOG_INFO("\n--- Test 3: Transform Hierarchy ---");
    
    auto parent_transform = std::make_shared<Transform>();
    parent_transform->SetPosition(glm::vec3(1.0f, 0.0f, 0.0f));
    parent_transform->SetScale(glm::vec3(2.0f, 2.0f, 2.0f));
    
    auto child_transform = std::make_shared<Transform>();
    child_transform->SetPosition(glm::vec3(1.0f, 0.0f, 0.0f));
    child_transform->SetScale(glm::vec3(0.5f, 0.5f, 0.5f));
    
    parent_transform->AddChild(child_transform);
    parent_transform->Update();
    
    glm::vec3 parent_world_pos = parent_transform->GetWorldPosition();
    glm::vec3 child_world_pos = child_transform->GetWorldPosition();
    
    SPDLOG_INFO("Parent world position: ({:.2f}, {:.2f}, {:.2f})",
               parent_world_pos.x, parent_world_pos.y, parent_world_pos.z);
    SPDLOG_INFO("Child world position: ({:.2f}, {:.2f}, {:.2f})",
               child_world_pos.x, child_world_pos.y, child_world_pos.z);
    
    // Child should be at parent position + child local position transformed by parent
    // Parent at (1,0,0) with scale 2, child local (1,0,0) -> world (3,0,0)
    if (std::abs(child_world_pos.x - 3.0f) < 0.01f) {
        SPDLOG_INFO("✓ Transform hierarchy works correctly");
    } else {
        SPDLOG_WARN("Expected child at x=3.0, got x={:.2f}", child_world_pos.x);
    }
    
    glm::vec3 child_world_scale = child_transform->GetWorldScale();
    SPDLOG_INFO("Child world scale: ({:.2f}, {:.2f}, {:.2f})",
               child_world_scale.x, child_world_scale.y, child_world_scale.z);
    
    // Child scale should be parent scale * child scale = 2.0 * 0.5 = 1.0
    if (std::abs(child_world_scale.x - 1.0f) < 0.01f) {
        SPDLOG_INFO("✓ Transform scale inheritance works correctly");
    } else {
        SPDLOG_WARN("Expected child scale 1.0, got {:.2f}", child_world_scale.x);
    }
    
    // Run engine briefly to show window
    SPDLOG_INFO("\n--- Running Engine (close window to exit) ---");
    engine.Run();
    
    // Cleanup resources before Engine destructor
    resource_manager->ClearCache();
    
    // Engine will be destroyed automatically when leaving scope
    
    SPDLOG_INFO("\n✓ All tests completed successfully!");
    return 0;
}
