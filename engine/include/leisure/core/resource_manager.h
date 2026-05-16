#pragma once

#include <string>
#include <unordered_map>
#include <memory>
#include <functional>
#include <vector>
#include <vulkan/vulkan.h>
#include "leisure/rhi/rhi_device.h"

namespace leisure {

/**
 * @brief Base class for all resources.
 */
class Resource {
public:
    virtual ~Resource() = default;
    
    const std::string& GetPath() const { return path_; }
    bool IsLoaded() const { return loaded_; }
    
protected:
    std::string path_;
    bool loaded_ = false;
};

/**
 * @brief Texture resource wrapper.
 */
class Texture : public Resource {
public:
    struct Info {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t mip_levels = 1;
        VkFormat format = VK_FORMAT_UNDEFINED;
    };
    
    const Info& GetInfo() const { return info_; }
    
    // Allow ResourceManager to access private members
    friend class ResourceManager;
    
private:
    Info info_;
    // TODO: Add native Vulkan handles when we implement texture loading
};

/**
 * @brief Mesh/Vertex buffer resource.
 */
class Mesh : public Resource {
public:
    struct Vertex {
        float position[3];  // x, y, z
        float normal[3];    // nx, ny, nz
        float uv[2];        // u, v
    };
    
    const std::vector<Vertex>& GetVertices() const { return vertices_; }
    const std::vector<uint32_t>& GetIndices() const { return indices_; }
    uint32_t GetVertexCount() const { return static_cast<uint32_t>(vertices_.size()); }
    uint32_t GetIndexCount() const { return static_cast<uint32_t>(indices_.size()); }
    
    // Allow ResourceManager to access private members
    friend class ResourceManager;
    
private:
    std::vector<Vertex> vertices_;
    std::vector<uint32_t> indices_;
    // TODO: Add GPU buffer handles when we implement mesh upload
};

/**
 * @brief Resource manager for loading and caching resources.
 */
class ResourceManager {
public:
    ResourceManager(IRHIDevice* device);
    ~ResourceManager();
    
    // Non-copyable
    ResourceManager(const ResourceManager&) = delete;
    ResourceManager& operator=(const ResourceManager&) = delete;
    
    /**
     * @brief Load or get cached texture.
     * @param path Path to texture file.
     * @return Shared pointer to texture resource.
     */
    std::shared_ptr<Texture> LoadTexture(const std::string& path);
    
    /**
     * @brief Load or get cached mesh from file (e.g., glTF).
     * @param path Path to mesh file.
     * @return Shared pointer to mesh resource.
     */
    std::shared_ptr<Mesh> LoadMesh(const std::string& path);
    
    /**
     * @brief Create a procedural mesh (e.g., cube, sphere).
     * @param name Name for the mesh.
     * @return Shared pointer to mesh resource.
     */
    std::shared_ptr<Mesh> CreateProceduralMesh(const std::string& name);
    
    /**
     * @brief Clear all cached resources.
     */
    void ClearCache();
    
    /**
     * @brief Get statistics about cached resources.
     */
    size_t GetTextureCount() const { return textures_.size(); }
    size_t GetMeshCount() const { return meshes_.size(); }
    
private:
    IRHIDevice* device_;
    
    // Resource caches
    std::unordered_map<std::string, std::shared_ptr<Texture>> textures_;
    std::unordered_map<std::string, std::shared_ptr<Mesh>> meshes_;
    
    // Helper methods
    std::shared_ptr<Texture> LoadTextureFromFile(const std::string& path);
    std::shared_ptr<Mesh> LoadMeshFromFile(const std::string& path);
    std::shared_ptr<Mesh> CreateCube();
    std::shared_ptr<Mesh> CreateSphere();
};

} // namespace leisure
