#include "leisure/core/resource_manager.h"
#include <spdlog/spdlog.h>
#include <fstream>

namespace leisure {

ResourceManager::ResourceManager(IRHIDevice* device)
    : device_(device) {
    SPDLOG_INFO("ResourceManager initialized");
}

ResourceManager::~ResourceManager() {
    ClearCache();
    SPDLOG_INFO("ResourceManager destroyed");
}

std::shared_ptr<Texture> ResourceManager::LoadTexture(const std::string& path) {
    // Check cache first
    auto it = textures_.find(path);
    if (it != textures_.end()) {
        SPDLOG_DEBUG("Texture cache hit: {}", path);
        return it->second;
    }
    
    // Load from file
    auto texture = LoadTextureFromFile(path);
    if (texture) {
        textures_[path] = texture;
        SPDLOG_INFO("Texture loaded and cached: {} ({}x{})", 
                   path, texture->GetInfo().width, texture->GetInfo().height);
    } else {
        SPDLOG_ERROR("Failed to load texture: {}", path);
    }
    
    return texture;
}

std::shared_ptr<Mesh> ResourceManager::LoadMesh(const std::string& path) {
    // Check cache first
    auto it = meshes_.find(path);
    if (it != meshes_.end()) {
        SPDLOG_DEBUG("Mesh cache hit: {}", path);
        return it->second;
    }
    
    // Load from file
    auto mesh = LoadMeshFromFile(path);
    if (mesh) {
        meshes_[path] = mesh;
        SPDLOG_INFO("Mesh loaded and cached: {} ({} vertices, {} indices)", 
                   path, mesh->GetVertexCount(), mesh->GetIndexCount());
    } else {
        SPDLOG_ERROR("Failed to load mesh: {}", path);
    }
    
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::CreateProceduralMesh(const std::string& name) {
    // Check cache first
    auto it = meshes_.find(name);
    if (it != meshes_.end()) {
        SPDLOG_DEBUG("Procedural mesh cache hit: {}", name);
        return it->second;
    }
    
    std::shared_ptr<Mesh> mesh;
    
    if (name == "cube") {
        mesh = CreateCube();
    } else if (name == "sphere") {
        mesh = CreateSphere();
    } else {
        SPDLOG_WARN("Unknown procedural mesh type: {}", name);
        return nullptr;
    }
    
    if (mesh) {
        meshes_[name] = mesh;
        SPDLOG_INFO("Procedural mesh created: {} ({} vertices, {} indices)", 
                   name, mesh->GetVertexCount(), mesh->GetIndexCount());
    }
    
    return mesh;
}

void ResourceManager::ClearCache() {
    textures_.clear();
    meshes_.clear();
    SPDLOG_INFO("Resource cache cleared");
}

// Private implementation methods

std::shared_ptr<Texture> ResourceManager::LoadTextureFromFile(const std::string& path) {
    // TODO: Implement actual texture loading (PNG, JPEG, etc.)
    // For now, create a placeholder texture
    
    auto texture = std::make_shared<Texture>();
    texture->path_ = path;
    texture->info_.width = 1;
    texture->info_.height = 1;
    texture->info_.format = VK_FORMAT_R8G8B8A8_SRGB;
    texture->loaded_ = true;
    
    return texture;
}

std::shared_ptr<Mesh> ResourceManager::LoadMeshFromFile(const std::string& path) {
    // TODO: Implement glTF loading using tinygltf
    // For now, return a simple triangle as placeholder
    
    auto mesh = std::make_shared<Mesh>();
    mesh->path_ = path;
    
    // Simple triangle
    mesh->vertices_ = {
        {{0.0f, 0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.5f, 1.0f}},   // Top
        {{-0.5f, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}}, // Bottom left
        {{0.5f, -0.5f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}}   // Bottom right
    };
    mesh->indices_ = {0, 1, 2};
    mesh->loaded_ = true;
    
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::CreateCube() {
    auto mesh = std::make_shared<Mesh>();
    mesh->path_ = "procedural:cube";
    
    // Cube vertices (position, normal, uv)
    mesh->vertices_ = {
        // Front face
        {{-0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}},
        {{0.5f, -0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f}},
        {{0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f}},
        {{-0.5f, 0.5f, 0.5f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f}},
        
        // Back face
        {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f}},
        {{0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 0.0f}},
        {{0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 1.0f}},
        {{-0.5f, 0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f}},
        
        // Left face
        {{-0.5f, -0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}},
        {{-0.5f, -0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},
        {{-0.5f, 0.5f, 0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}},
        {{-0.5f, 0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
        
        // Right face
        {{0.5f, -0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}},
        {{0.5f, -0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}},
        {{0.5f, 0.5f, 0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}},
        {{0.5f, 0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}},
        
        // Top face
        {{-0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}},
        {{0.5f, 0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 0.0f}},
        {{0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f}},
        {{-0.5f, 0.5f, 0.5f}, {0.0f, 1.0f, 0.0f}, {0.0f, 1.0f}},
        
        // Bottom face
        {{-0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f}},
        {{0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f}},
        {{0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 1.0f}},
        {{-0.5f, -0.5f, 0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 1.0f}},
    };
    
    // Cube indices (6 faces * 2 triangles * 3 vertices)
    mesh->indices_ = {
        // Front
        0, 1, 2, 2, 3, 0,
        // Back
        4, 6, 5, 6, 4, 7,
        // Left
        8, 9, 10, 10, 11, 8,
        // Right
        12, 14, 13, 14, 12, 15,
        // Top
        16, 18, 17, 18, 16, 19,
        // Bottom
        20, 21, 22, 22, 23, 20
    };
    
    mesh->loaded_ = true;
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::CreateSphere() {
    auto mesh = std::make_shared<Mesh>();
    mesh->path_ = "procedural:sphere";
    
    // TODO: Implement sphere generation
    // For now, return empty mesh
    mesh->loaded_ = true;
    
    return mesh;
}

} // namespace leisure
