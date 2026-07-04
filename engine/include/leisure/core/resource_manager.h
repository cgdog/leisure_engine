#pragma once

#include <cstdint>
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

struct ResourceBounds {
    Vec3 min = Vec3(0.0f);
    Vec3 max = Vec3(0.0f);
    bool valid = false;
};

/**
 * @brief Texture resource with both CPU and GPU data.
 */
class Texture : public Resource {
public:
    struct Info {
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
    uint32_t mesh_index = 0;
    uint32_t node_index = 0;
    int32_t skin_index = -1;
    Mat4 transform = Mat4(1.0f);
    std::string name;
};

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
    const std::vector<std::shared_ptr<Mesh>>& GetMeshes() const { return meshes_; }

    /**
     * @brief Gets the materials loaded from the glTF file.
     */
    const std::vector<std::shared_ptr<Material>>& GetMaterials() const { return materials_; }

    /**
     * @brief Gets the textures loaded from the glTF file.
     */
    const std::vector<std::shared_ptr<Texture>>& GetTextures() const { return textures_; }

    /**
     * @brief Gets mesh instances and their world transforms from the active scene.
     */
    const std::vector<GLTFMeshInstance>& GetMeshInstances() const { return mesh_instances_; }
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
    std::vector<std::shared_ptr<Mesh>> meshes_;
    std::vector<std::shared_ptr<Material>> materials_;
    std::vector<std::shared_ptr<Texture>> textures_;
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
    std::shared_ptr<Texture> GetSkybox() const { return skybox_; }
    std::shared_ptr<Texture> GetIrradiance() const { return irradiance_; }
    std::shared_ptr<Texture> GetPrefiltered() const { return prefiltered_; }
    std::shared_ptr<Texture> GetBRDFLUT() const { return brdf_lut_; }

    friend class ResourceManager;

private:
    uint32_t cube_face_size_ = 0;
    std::shared_ptr<Texture> skybox_;
    std::shared_ptr<Texture> irradiance_;
    std::shared_ptr<Texture> prefiltered_;
    std::shared_ptr<Texture> brdf_lut_;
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
    ~ResourceManager();

    // Non-copyable
    ResourceManager(const ResourceManager&) = delete;
    ResourceManager& operator=(const ResourceManager&) = delete;

    /**
     * @brief Load or get cached texture from an image file.
     * @param path Path to texture file (PNG, JPEG, etc.). Relative paths are
     * resolved against configured search paths.
     * @return Shared pointer to texture resource.
     */
    std::shared_ptr<Texture> LoadTexture(const std::string& path);
    /**
     * @brief Load or get cached texture from an image file with color-space
     * selection for ordinary 8-bit images.
     */
    std::shared_ptr<Texture> LoadTexture(const std::string& path, bool srgb);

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
     * @return Shared pointer to mesh resource.
     */
    std::shared_ptr<Mesh> LoadMesh(const std::string& path);

    /**
     * @brief Load a glTF model from file.
     * @param path Path to glTF file (.gltf or .glb). Relative paths are
     * resolved against configured search paths.
     * @return Shared pointer to GLTFModel resource.
     */
    std::shared_ptr<GLTFModel> LoadGLTF(const std::string& path);

    /**
     * @brief Create a procedural mesh.
     *
     * Supported names: cube, sphere, icosphere, capsule, quad, cylinder,
     * and cone.
     * @param name Name of the procedural mesh type.
     * @return Shared pointer to mesh resource.
     */
    std::shared_ptr<Mesh> CreateProceduralMesh(const std::string& name);

    /**
     * @brief Load an HDR environment map and generate IBL cube maps.
     *
     * Returns 3 textures: irradiance map, prefiltered environment map, BRDF LUT.
     *
     * @param path Path to the HDR file.
     * @param cube_face_size Size of each cube face (e.g. 256).
     * @param out_irradiance Output irradiance cube map texture.
     * @param out_prefiltered Output prefiltered environment cube map texture.
     * @param out_brdf_lut Output BRDF LUT texture.
     * @return true if successful.
     */
    bool LoadEnvironmentMap(const std::string& path, uint32_t cube_face_size,
                           std::shared_ptr<Texture>& out_irradiance,
                           std::shared_ptr<Texture>& out_prefiltered,
                           std::shared_ptr<Texture>& out_brdf_lut);

    std::shared_ptr<EnvironmentMap> LoadEnvironmentMap(const std::string& path,
                                                       uint32_t cube_face_size);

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
    IRHIDevice* device_;
    ResourcePathResolver path_resolver_;
    std::string last_error_;

    // Resource caches
    std::unordered_map<std::string, std::shared_ptr<Texture>> textures_;
    std::unordered_map<std::string, std::shared_ptr<Mesh>> meshes_;
    std::unordered_map<std::string, std::shared_ptr<GLTFModel>> gltf_models_;
    std::unordered_map<std::string, std::shared_ptr<EnvironmentMap>> environment_maps_;

    // Default sampler
    std::unique_ptr<IRHISampler> default_sampler_;

    // Helper methods
    std::shared_ptr<Texture> LoadTextureFromFile(const std::string& path, bool srgb = true);
    std::shared_ptr<Texture> LoadEXRTextureFromFile(const std::string& path);
    std::shared_ptr<Texture> LoadKTX2TextureFromFile(const std::string& path);
    std::shared_ptr<Mesh> LoadMeshFromFile(const std::string& path);
    void ClearLastError() { last_error_.clear(); }
    void SetLastError(std::string message) { last_error_ = std::move(message); }
    std::shared_ptr<Mesh> CreateCube();
    std::shared_ptr<Mesh> CreateSphere();
    std::shared_ptr<Mesh> CreateIcosphere();
    std::shared_ptr<Mesh> CreateCapsule();
    std::shared_ptr<Mesh> CreateQuad();
    std::shared_ptr<Mesh> CreateCylinder();
    std::shared_ptr<Mesh> CreateCone();
};

} // namespace leisure
