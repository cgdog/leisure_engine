#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "leisure/core/material.h"
#include "leisure/core/resource_manager.h"
#include "leisure/render/handles.h"
#include "leisure/render/renderer.h"
#include "leisure/scene/scene_node_handle.h"

namespace leisure {

class Scene;
class SceneNode;

/**
 * @brief Resource-layer description for a graphics/material pipeline.
 *
 * Game code names shader assets and optional backend-independent pipeline
 * state. RenderAssetManager loads the shaders and asks the renderer for the
 * cached concrete pipeline handle.
 */
struct MaterialPipelineDesc {
    std::string vertex_shader;
    std::string fragment_shader;
    std::string vertex_entry_point = "main";
    std::string fragment_entry_point = "main";
    GraphicsPipelineDesc pipeline_state;
};

struct EnvironmentTextureHandles {
    TextureHandle skybox = INVALID_TEXTURE;
    TextureHandle irradiance = INVALID_TEXTURE;
    TextureHandle prefiltered = INVALID_TEXTURE;
    TextureHandle brdf_lut = INVALID_TEXTURE;

    bool IsValid() const {
        return skybox != INVALID_TEXTURE &&
               irradiance != INVALID_TEXTURE &&
               prefiltered != INVALID_TEXTURE &&
               brdf_lut != INVALID_TEXTURE;
    }
};

struct GLTFSceneNode {
    SceneNodeHandle handle;
    Mat4 local_transform = Mat4(1.0f);
};

class GLTFSceneInstance {
public:
    bool IsEmpty() const { return nodes_.empty(); }
    size_t GetNodeCount() const { return nodes_.size(); }
    const std::vector<GLTFSceneNode>& GetNodes() const { return nodes_; }
    SceneNode* ResolveNode(const GLTFSceneNode& node) const;

    /**
     * @brief Applies a root transform to all generated glTF node materials.
     */
    void SetModelMatrix(const Mat4& matrix) const;

private:
    friend class RenderAssetManager;
    Scene* scene_ = nullptr;
    std::vector<GLTFSceneNode> nodes_;
};

struct GLTFSceneInstanceDesc {
    PipelineHandle pipeline = INVALID_PIPELINE;
    std::string mesh_cache_prefix;
    bool bind_material_textures = true;
};

/**
 * @brief High-level asset facade for renderer-owned handles.
 *
 * ResourceManager owns CPU/file resources and texture objects. IRenderer owns
 * GPU handles such as meshes, shaders, and pipelines. This facade bridges the
 * two so ordinary game code can load render assets without calling renderer
 * creation functions directly.
 */
class RenderAssetManager {
public:
    RenderAssetManager(ResourceManager* resources, IRenderer* renderer);

    ShaderHandle LoadShader(const std::string& path,
                            const std::string& entry_point = "main");
    PipelineHandle LoadPipeline(const MaterialPipelineDesc& desc);
    PipelineHandle LoadPipeline(const std::string& vertex_shader,
                                const std::string& fragment_shader);
    PipelineHandle LoadMaterialPipeline(
        const MaterialPipelineDesc& desc, const std::string& name = {});
    PipelineHandle LoadMaterialPipeline(
        const std::string& vertex_shader,
        const std::string& fragment_shader,
        const std::string& name = {});
    Material CreateMaterial(
        const MaterialPipelineDesc& desc, const std::string& name = {});
    Material CreateMaterial(
        const std::string& vertex_shader,
        const std::string& fragment_shader,
        const std::string& name = {});
    PipelineHandle LoadComputePipeline(const std::string& compute_shader,
                                       const std::string& entry_point = "main");

    MeshHandle UploadMesh(MeshResourceHandle mesh,
                          uint32_t submesh_index = 0,
                          const std::string& cache_key = {});
    MeshHandle UploadMesh(const Mesh& mesh, uint32_t submesh_index = 0,
                          const std::string& cache_key = {});
    MeshHandle UploadMeshWithSubmeshes(
        MeshResourceHandle mesh, const std::string& cache_key = {});
    MeshHandle UploadMeshWithSubmeshes(const Mesh& mesh,
                                       const std::string& cache_key = {});
    MeshHandle UploadMeshData(const MeshData& mesh_data,
                              const std::string& cache_key = {});
    MeshHandle FindMesh(const std::string& cache_key) const;
    MeshHandle LoadMesh(const std::string& path, uint32_t submesh_index = 0);
    MeshHandle CreateProceduralMesh(const std::string& name);

    TextureHandle RegisterTexture(TextureResourceHandle texture,
                                  const std::string& cache_key = {});
    TextureHandle RegisterTexture(const Texture& texture,
                                  const std::string& cache_key = {});
    TextureHandle LoadTexture(const std::string& path);
    TextureHandle LoadTexture(const std::string& path, bool srgb);
    EnvironmentTextureHandles LoadEnvironmentMap(const std::string& path,
                                                 uint32_t cube_face_size);
    GLTFSceneInstance CreateGLTFSceneInstance(
        Scene* scene, GLTFModelResourceHandle model,
        const GLTFSceneInstanceDesc& desc);
    GLTFSceneInstance CreateGLTFSceneInstance(
        Scene* scene, GLTFModelResourceHandle model,
        PipelineHandle pipeline,
        const std::string& mesh_cache_prefix = {});

    void ClearHandleCache();

    ResourceManager* GetResourceManager() const { return resources_; }
    IRenderer* GetRenderer() const { return renderer_; }

private:
    std::string NormalizePath(const std::string& path) const;
    std::string BuildShaderKey(const std::string& path,
                               const std::string& entry_point) const;
    std::string BuildPipelineKey(const MaterialPipelineDesc& desc) const;
    GLTFSceneInstance CreateGLTFSceneInstanceFromModel(
        Scene* scene, const GLTFModel& model,
        const GLTFSceneInstanceDesc& desc);

    ResourceManager* resources_ = nullptr;
    IRenderer* renderer_ = nullptr;
    std::unordered_map<std::string, ShaderHandle> shaders_;
    std::unordered_map<std::string, PipelineHandle> pipelines_;
    std::unordered_map<std::string, PipelineHandle> compute_pipelines_;
    std::unordered_map<std::string, MeshHandle> meshes_;
    std::unordered_map<std::string, TextureHandle> textures_;
    std::unordered_map<std::string, EnvironmentTextureHandles> environments_;
};

}  // namespace leisure
