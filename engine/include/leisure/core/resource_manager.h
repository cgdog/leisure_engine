#pragma once

#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <leisure/math/math.h>
#include "leisure/animation/animation.h"
#include "leisure/core/material.h"
#include "leisure/core/resource.h"
#include "leisure/core/resource_path_resolver.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_texture.h"
#include "leisure/render/renderer.h"

namespace leisure {

/** Optional axis-aligned bounds loaded or generated with a resource. */
struct ResourceBounds {
    Vec3 min = Vec3(0.0f);
    Vec3 max = Vec3(0.0f);
    bool valid = false;
};

/** Invalid generational resource slot index. */
inline constexpr uint32_t kInvalidResourceIndex =
    std::numeric_limits<uint32_t>::max();

/** Generational identifier shared by typed resource handles. */
struct ResourceId {
    uint32_t index = kInvalidResourceIndex;
    uint32_t generation = 0;

    bool IsValid() const {
        return index != kInvalidResourceIndex && generation != 0;
    }
};

inline bool operator==(const ResourceId& lhs, const ResourceId& rhs) {
    return lhs.index == rhs.index && lhs.generation == rhs.generation;
}

inline bool operator!=(const ResourceId& lhs, const ResourceId& rhs) {
    return !(lhs == rhs);
}

/** Opaque handle to a ResourceManager-owned Texture. */
struct TextureResourceHandle {
    ResourceId id;

    bool IsValid() const { return id.IsValid(); }
};

inline bool operator==(const TextureResourceHandle& lhs,
                       const TextureResourceHandle& rhs) {
    return lhs.id == rhs.id;
}

inline bool operator!=(const TextureResourceHandle& lhs,
                       const TextureResourceHandle& rhs) {
    return !(lhs == rhs);
}

/** Opaque handle to a ResourceManager-owned Mesh. */
struct MeshResourceHandle {
    ResourceId id;

    bool IsValid() const { return id.IsValid(); }
};

inline bool operator==(const MeshResourceHandle& lhs,
                       const MeshResourceHandle& rhs) {
    return lhs.id == rhs.id;
}

inline bool operator!=(const MeshResourceHandle& lhs,
                       const MeshResourceHandle& rhs) {
    return !(lhs == rhs);
}

/** Opaque handle to a ResourceManager-owned GLTFModel. */
struct GLTFModelResourceHandle {
    ResourceId id;

    bool IsValid() const { return id.IsValid(); }
};

inline bool operator==(const GLTFModelResourceHandle& lhs,
                       const GLTFModelResourceHandle& rhs) {
    return lhs.id == rhs.id;
}

inline bool operator!=(const GLTFModelResourceHandle& lhs,
                       const GLTFModelResourceHandle& rhs) {
    return !(lhs == rhs);
}

/** Opaque handle to a ResourceManager-owned EnvironmentMap. */
struct EnvironmentMapResourceHandle {
    ResourceId id;

    bool IsValid() const { return id.IsValid(); }
};

inline bool operator==(const EnvironmentMapResourceHandle& lhs,
                       const EnvironmentMapResourceHandle& rhs) {
    return lhs.id == rhs.id;
}

inline bool operator!=(const EnvironmentMapResourceHandle& lhs,
                       const EnvironmentMapResourceHandle& rhs) {
    return !(lhs == rhs);
}

/**
 * @brief Texture resource with both CPU and GPU data.
 */
class Texture : public Resource {
public:
    struct Info {
        /** Decoded image width, height, and channel count. */
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t channels = 4;
    };

    const Info& GetInfo() const { return info_; }

    /**
     * @brief Gets the RHI texture handle for GPU operations.
     */
    IRHITexture* GetRHITexture() const { return rhi_texture_.get(); }

    /**
     * @brief Gets the RHI sampler handle.
     */
    IRHISampler* GetRHISampler() const { return rhi_sampler_.get(); }

    // Allow ResourceManager to access private members
    friend class ResourceManager;

private:
    Info info_;
    std::unique_ptr<IRHITexture> rhi_texture_;
    std::unique_ptr<IRHISampler> rhi_sampler_;
    std::vector<uint8_t> pixel_data_;
};

/**
 * @brief Sub-mesh with material reference (for glTF models).
 */
struct SubMesh {
    /** Index/vertex ranges and source material reference. */
    uint32_t index_offset = 0;
    uint32_t index_count = 0;
    uint32_t vertex_offset = 0;
    int32_t material_index = -1;  // -1 = no material
    std::string name;
};

/**
 * @brief A mesh instantiation from the active glTF scene.
 */
struct GLTFMeshInstance {
    /** Source mesh/node/skin indices. */
    uint32_t mesh_index = 0;
    uint32_t node_index = 0;
    int32_t skin_index = -1;
    Mat4 transform = Mat4(1.0f);
    std::string name;
};

/** Missing or invalid external glTF subresource diagnostic. */
struct GLTFSubresourceDiagnostic {
    std::string kind;
    int32_t source_index = -1;
    std::string uri;
    std::string resolved_path;
    std::string detail;
};

/**
 * @brief Mesh/Vertex buffer resource (CPU-side data).
 *
 * Supports both simple meshes and glTF models with sub-meshes.
 */
class Mesh : public Resource {
public:
    /**
     * @brief Extended vertex structure with tangent for PBR/normal mapping.
     */
    struct Vertex {
        float position[3];
        float normal[3];
        float uv[2];
        float tangent[4];  // xyz = tangent, w = handedness
        uint32_t joints[4] = {0, 0, 0, 0};
        float weights[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    };

    /**
     * @brief Converts to MeshData for renderer usage.
     */
    MeshData ToMeshData(uint32_t submesh_index = 0) const {
        MeshData data;
        if (sub_meshes_.empty()) {
            // Simple mesh
            data.vertices.reserve(vertices_.size());
            for (const auto& v : vertices_) {
                leisure::Vertex rhi_vertex;
                rhi_vertex.position = Vec3(v.position[0], v.position[1], v.position[2]);
                rhi_vertex.normal = Vec3(v.normal[0], v.normal[1], v.normal[2]);
                rhi_vertex.texcoord = Vec2(v.uv[0], v.uv[1]);
                rhi_vertex.color = Vec3(1.0f, 1.0f, 1.0f);
                rhi_vertex.tangent = Vec4(v.tangent[0], v.tangent[1], v.tangent[2], v.tangent[3]);
                rhi_vertex.joints = UVec4(
                    v.joints[0], v.joints[1], v.joints[2], v.joints[3]);
                rhi_vertex.weights = Vec4(
                    v.weights[0], v.weights[1], v.weights[2], v.weights[3]);
                data.vertices.push_back(rhi_vertex);
            }
            data.indices = indices_;
        } else {
            // Sub-mesh
            const auto& sm = sub_meshes_[submesh_index];
            data.vertices.reserve(vertices_.size());
            for (const auto& v : vertices_) {
                leisure::Vertex rhi_vertex;
                rhi_vertex.position = Vec3(v.position[0], v.position[1], v.position[2]);
                rhi_vertex.normal = Vec3(v.normal[0], v.normal[1], v.normal[2]);
                rhi_vertex.texcoord = Vec2(v.uv[0], v.uv[1]);
                rhi_vertex.color = Vec3(1.0f, 1.0f, 1.0f);
                rhi_vertex.tangent = Vec4(v.tangent[0], v.tangent[1], v.tangent[2], v.tangent[3]);
                rhi_vertex.joints = UVec4(
                    v.joints[0], v.joints[1], v.joints[2], v.joints[3]);
                rhi_vertex.weights = Vec4(
                    v.weights[0], v.weights[1], v.weights[2], v.weights[3]);
                data.vertices.push_back(rhi_vertex);
            }
            // Copy indices for this sub-mesh
            data.indices.assign(
                indices_.begin() + sm.index_offset,
                indices_.begin() + sm.index_offset + sm.index_count);
        }
        return data;
    }

    /** Converts the complete mesh while preserving submesh ranges. */
    MeshData ToMeshDataWithSubmeshes() const {
        MeshData data;
        data.vertices.reserve(vertices_.size());
        for (const auto& v : vertices_) {
            leisure::Vertex rhi_vertex;
            rhi_vertex.position = Vec3(v.position[0], v.position[1], v.position[2]);
            rhi_vertex.normal = Vec3(v.normal[0], v.normal[1], v.normal[2]);
            rhi_vertex.texcoord = Vec2(v.uv[0], v.uv[1]);
            rhi_vertex.color = Vec3(1.0f, 1.0f, 1.0f);
            rhi_vertex.tangent = Vec4(v.tangent[0], v.tangent[1], v.tangent[2], v.tangent[3]);
            rhi_vertex.joints = UVec4(
                v.joints[0], v.joints[1], v.joints[2], v.joints[3]);
            rhi_vertex.weights = Vec4(
                v.weights[0], v.weights[1], v.weights[2], v.weights[3]);
            data.vertices.push_back(rhi_vertex);
        }
        data.indices = indices_;

        if (sub_meshes_.empty()) {
            MeshSubmeshRange range;
            range.first_index = 0;
            range.index_count = static_cast<uint32_t>(data.indices.size());
            range.first_vertex = 0;
            range.vertex_count = static_cast<uint32_t>(data.vertices.size());
            data.submeshes.push_back(range);
        } else {
            data.submeshes.reserve(sub_meshes_.size());
            for (const SubMesh& submesh : sub_meshes_) {
                MeshSubmeshRange range;
                range.first_index = submesh.index_offset;
                range.index_count = submesh.index_count;
                range.first_vertex = submesh.vertex_offset;
                range.vertex_count = 0;
                // ResourceManager stores absolute indices, so no indexed draw
                // vertex offset is needed for glTF submeshes.
                range.vertex_offset = 0;
                data.submeshes.push_back(range);
            }
        }

        return data;
    }

    /** Returns geometry counts, submesh metadata, and optional bounds. */
    uint32_t GetVertexCount() const { return static_cast<uint32_t>(vertices_.size()); }
    uint32_t GetIndexCount() const { return static_cast<uint32_t>(indices_.size()); }
    uint32_t GetSubMeshCount() const { return static_cast<uint32_t>(sub_meshes_.size()); }
    const std::vector<SubMesh>& GetSubMeshes() const { return sub_meshes_; }
    bool HasBounds() const { return bounds_.valid; }
    const ResourceBounds& GetBounds() const { return bounds_; }

    // Allow ResourceManager to access private members
    friend class ResourceManager;

private:
    std::vector<Vertex> vertices_;
    std::vector<uint32_t> indices_;
    std::vector<SubMesh> sub_meshes_;
    ResourceBounds bounds_;
};

/**
 * @brief glTF model resource containing meshes, materials, and textures.
 */
class GLTFModel : public Resource {
public:
    /**
     * @brief Gets the meshes loaded from the glTF file.
     */
    const std::vector<Mesh>& GetMeshes() const { return meshes_; }

    /**
     * @brief Gets the materials loaded from the glTF file.
     */
    const std::vector<Material>& GetMaterials() const { return materials_; }

    /**
     * @brief Gets the textures loaded from the glTF file.
     */
    const std::vector<TextureResourceHandle>& GetTextures() const {
        return textures_;
    }

    /**
     * @brief Gets mesh instances and their world transforms from the active scene.
     */
    const std::vector<GLTFMeshInstance>& GetMeshInstances() const { return mesh_instances_; }
    /** Returns hierarchy, roots, skins, animations, and diagnostics. */
    const std::vector<GLTFNodeData>& GetNodes() const { return nodes_; }
    const std::vector<uint32_t>& GetSceneRootNodes() const {
        return scene_root_nodes_;
    }
    const std::vector<GLTFSkin>& GetSkins() const { return skins_; }
    const std::vector<GLTFAnimationClip>& GetAnimations() const {
        return animations_;
    }
    const std::vector<GLTFSubresourceDiagnostic>&
    GetSubresourceDiagnostics() const {
        return subresource_diagnostics_;
    }
    bool HasSubresourceDiagnostics() const {
        return !subresource_diagnostics_.empty();
    }
    bool HasBounds() const { return bounds_.valid; }
    const ResourceBounds& GetBounds() const { return bounds_; }

    friend class ResourceManager;

private:
    std::vector<Mesh> meshes_;
    std::vector<Material> materials_;
    std::vector<TextureResourceHandle> textures_;
    std::vector<GLTFMeshInstance> mesh_instances_;
    std::vector<GLTFNodeData> nodes_;
    std::vector<uint32_t> scene_root_nodes_;
    std::vector<GLTFSkin> skins_;
    std::vector<GLTFAnimationClip> animations_;
    std::vector<GLTFSubresourceDiagnostic> subresource_diagnostics_;
    ResourceBounds bounds_;
};

/**
 * @brief Environment map resource containing radiance and baked IBL textures.
 */
class EnvironmentMap : public Resource {
public:
    /** Returns baked environment and split-sum IBL textures. */
    const Texture* GetSkybox() const { return skybox_.get(); }
    const Texture* GetIrradiance() const { return irradiance_.get(); }
    const Texture* GetPrefiltered() const { return prefiltered_.get(); }
    const Texture* GetBRDFLUT() const { return brdf_lut_.get(); }

    friend class ResourceManager;

private:
    uint32_t cube_face_size_ = 0;
    std::unique_ptr<Texture> skybox_;
    std::unique_ptr<Texture> irradiance_;
    std::unique_ptr<Texture> prefiltered_;
    std::unique_ptr<Texture> brdf_lut_;
};

/**
 * @brief Resource manager for loading and caching resources.
 *
 * Handles loading textures from image files, meshes from model files,
 * creating procedural meshes (Cube, Sphere, Quad, Cylinder), and
 * loading glTF models.
 */
class ResourceManager {
public:
    struct Config {
        /**
         * @brief Directories used to resolve relative asset paths.
         *
         * Paths are searched in insertion order before falling back to the
         * current working directory. Absolute asset paths ignore this list.
         */
        std::vector<std::string> search_paths;
    };

    explicit ResourceManager(IRHIDevice* device,
                             Config config = Config());
    /** Clears caches and releases every owned resource. */
    ~ResourceManager();

    // Non-copyable
    ResourceManager(const ResourceManager&) = delete;
    ResourceManager& operator=(const ResourceManager&) = delete;

    /**
     * @brief Load or get cached texture from an image file.
     * @param path Path to texture file (PNG, JPEG, etc.). Relative paths are
     * resolved against configured search paths.
     * @return Handle to the ResourceManager-owned texture resource.
     */
    TextureResourceHandle LoadTexture(const std::string& path);
    /**
     * @brief Load or get cached texture from an image file with color-space
     * selection for ordinary 8-bit images.
     */
    TextureResourceHandle LoadTexture(const std::string& path, bool srgb);
    /** Resolves a live typed texture handle, or returns nullptr. */
    Texture* GetTexture(TextureResourceHandle handle);
    const Texture* GetTexture(TextureResourceHandle handle) const;

    struct TextureUploadFormatChoice {
        RHITextureFormat requested_format = RHITextureFormat::R8G8B8A8_UNORM;
        RHITextureFormat selected_format = RHITextureFormat::R8G8B8A8_UNORM;
        bool supported = false;
        bool used_fallback = false;
    };

    enum class KTX2TranscodeTarget {
        RGBA32,
        ASTC_4x4_RGBA,
        ETC2_RGBA,
        BC7_RGBA,
        BC3_RGBA,
    };

    struct KTX2TranscodeTargetChoice {
        KTX2TranscodeTarget target = KTX2TranscodeTarget::RGBA32;
        const char* name = "RGBA32";
        bool compressed = false;
        bool supported = false;
    };

    /**
     * @brief Builds the cache key used for ordinary texture loads.
     *
     * The path should already be resolved through ResolvePath. The color-space
     * suffix intentionally keeps sRGB and linear views of the same file
     * distinct because they require different GPU formats.
     */
    static std::string BuildTextureCacheKey(
        const std::string& resolved_path, bool srgb);

    /**
     * @brief Selects the GPU format for ordinary 8-bit RGBA texture uploads.
     */
    static TextureUploadFormatChoice ChooseTextureUploadFormat(
        const IRHIDevice* device, bool srgb);

    /**
     * @brief Selects the GPU format for floating-point RGBA texture uploads.
     */
    static TextureUploadFormatChoice ChooseFloatTextureUploadFormat(
        const IRHIDevice* device);

    /**
     * @brief Selects the GPU upload format for a decoded KTX2 file format.
     */
    static TextureUploadFormatChoice ChooseKTX2UploadFormat(
        const IRHIDevice* device, RHITextureFormat file_format);

    /**
     * @brief Selects a BasisU KTX2 transcode target from typed RHI features.
     */
    static KTX2TranscodeTargetChoice ChooseKTX2TranscodeTarget(
        const IRHIDevice* device);

    /**
     * @brief Load or get cached mesh from file (e.g., OBJ, glTF).
     * @param path Path to mesh file. Relative paths are resolved against
     * configured search paths.
     * @return Handle to the ResourceManager-owned mesh resource.
     */
    MeshResourceHandle LoadMesh(const std::string& path);

    /**
     * @brief Load a glTF model from file.
     * @param path Path to glTF file (.gltf or .glb). Relative paths are
     * resolved against configured search paths.
     * @return Handle to the ResourceManager-owned GLTFModel resource.
     */
    GLTFModelResourceHandle LoadGLTF(const std::string& path);
    /** Resolves a live glTF model handle, or returns nullptr. */
    GLTFModel* GetGLTFModel(GLTFModelResourceHandle handle);
    const GLTFModel* GetGLTFModel(GLTFModelResourceHandle handle) const;

    /**
     * @brief Create a procedural mesh.
     *
     * Supported names: cube, sphere, icosphere, capsule, quad, cylinder,
     * and cone.
     * @param name Name of the procedural mesh type.
     * @return Handle to the ResourceManager-owned mesh resource.
     */
    MeshResourceHandle CreateProceduralMesh(const std::string& name);
    /** Resolves a live mesh handle, or returns nullptr. */
    Mesh* GetMesh(MeshResourceHandle handle);
    const Mesh* GetMesh(MeshResourceHandle handle) const;

    /**
     * @brief Load an HDR environment map and generate IBL cube maps.
     *
     * Returns 3 textures: irradiance map, prefiltered environment map, BRDF LUT.
     *
     * @param path Path to the HDR file.
     * @param cube_face_size Size of each cube face (e.g. 256).
     * @param out_irradiance Output non-owning irradiance cube map texture.
     * @param out_prefiltered Output non-owning prefiltered environment cube map texture.
     * @param out_brdf_lut Output non-owning BRDF LUT texture.
     * @return true if successful.
     */
    bool LoadEnvironmentMap(const std::string& path, uint32_t cube_face_size,
                           const Texture*& out_irradiance,
                           const Texture*& out_prefiltered,
                           const Texture*& out_brdf_lut);

    /** Loads/caches and returns an owned environment-map resource. */
    EnvironmentMapResourceHandle LoadEnvironmentMap(
        const std::string& path, uint32_t cube_face_size);
    EnvironmentMap* GetEnvironmentMap(EnvironmentMapResourceHandle handle);
    const EnvironmentMap* GetEnvironmentMap(
        EnvironmentMapResourceHandle handle) const;

    /**
     * @brief Adds an asset search path used by future relative loads.
     */
    void AddSearchPath(const std::string& path);

    /**
     * @brief Replaces the asset search path list.
     */
    void SetSearchPaths(std::vector<std::string> paths);

    /**
     * @brief Removes all configured asset search paths.
     */
    void ClearSearchPaths();

    /**
     * @brief Gets the normalized asset search path list.
     */
    const std::vector<std::string>& GetSearchPaths() const {
        return path_resolver_.GetSearchPaths();
    }

    /** Returns the configured path resolver. */
    const ResourcePathResolver& GetPathResolver() const {
        return path_resolver_;
    }

    /**
     * @brief Resolves an asset path using the configured search paths.
     *
     * Existing files are returned as normalized absolute paths. Missing
     * relative files return the first search-path candidate when one exists,
     * or the original normalized relative path otherwise.
     */
    std::string ResolvePath(const std::string& path) const;

    /**
     * @brief Resolves an asset path and returns structured diagnostics.
     */
    ResourcePathResolution ResolvePathWithDiagnostics(
        const std::string& path) const;

    /**
     * @brief Returns details from the most recent failed load operation.
     */
    const std::string& GetLastError() const { return last_error_; }

    /**
     * @brief Clear all cached resources.
     */
    void ClearCache();

    /**
     * @brief Get statistics about cached resources.
     */
    size_t GetTextureCount() const { return textures_.size(); }
    size_t GetMeshCount() const { return meshes_.size(); }
    size_t GetGLTFCount() const { return gltf_models_.size(); }
    size_t GetEnvironmentMapCount() const { return environment_maps_.size(); }

    /**
     * @brief Gets the RHI device.
     */
    IRHIDevice* GetDevice() const { return device_; }

private:
    template <typename T>
    struct ResourceSlot {
        std::unique_ptr<T> resource;
        uint32_t generation = 0;
    };

    IRHIDevice* device_;
    ResourcePathResolver path_resolver_;
    std::string last_error_;

    // Resource caches
    std::unordered_map<std::string, TextureResourceHandle> textures_;
    std::unordered_map<std::string, MeshResourceHandle> meshes_;
    std::vector<ResourceSlot<Texture>> texture_slots_;
    std::vector<ResourceSlot<Mesh>> mesh_slots_;
    std::unordered_map<std::string, GLTFModelResourceHandle> gltf_models_;
    std::unordered_map<std::string, EnvironmentMapResourceHandle> environment_maps_;
    uint32_t next_resource_generation_ = 1;
    std::vector<ResourceSlot<GLTFModel>> gltf_model_slots_;
    std::vector<ResourceSlot<EnvironmentMap>> environment_map_slots_;

    // Default sampler
    std::unique_ptr<IRHISampler> default_sampler_;

    // Helper methods
    uint32_t AllocateResourceGeneration();
    TextureResourceHandle StoreTextureResource(
        const std::string& cache_key, std::unique_ptr<Texture> texture);
    MeshResourceHandle StoreMeshResource(
        const std::string& cache_key, std::unique_ptr<Mesh> mesh);
    GLTFModelResourceHandle StoreGLTFModelResource(
        const std::string& cache_key, std::unique_ptr<GLTFModel> model);
    EnvironmentMapResourceHandle StoreEnvironmentMapResource(
        const std::string& cache_key,
        std::unique_ptr<EnvironmentMap> environment);
    std::unique_ptr<Texture> LoadTextureFromFile(const std::string& path, bool srgb = true);
    std::unique_ptr<Texture> LoadEXRTextureFromFile(const std::string& path);
    std::unique_ptr<Texture> LoadKTX2TextureFromFile(const std::string& path);
    std::unique_ptr<Mesh> LoadMeshFromFile(const std::string& path);
    void ClearLastError() { last_error_.clear(); }
    void SetLastError(std::string message) { last_error_ = std::move(message); }
    std::unique_ptr<Mesh> CreateCube();
    std::unique_ptr<Mesh> CreateSphere();
    std::unique_ptr<Mesh> CreateIcosphere();
    std::unique_ptr<Mesh> CreateCapsule();
    std::unique_ptr<Mesh> CreateQuad();
    std::unique_ptr<Mesh> CreateCylinder();
    std::unique_ptr<Mesh> CreateCone();
};

} // namespace leisure
