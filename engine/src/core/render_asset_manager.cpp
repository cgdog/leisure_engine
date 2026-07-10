#include "leisure/core/render_asset_manager.h"

#include <cstdint>
#include <filesystem>
#include <sstream>
#include <unordered_map>

#include "leisure/core/logger.h"
#include "leisure/scene/mesh_renderer.h"
#include "leisure/scene/node.h"
#include "leisure/scene/scene.h"

namespace leisure {
namespace {

template <typename T>
void AppendValue(std::ostringstream& stream, const T& value) {
    stream << value << '|';
}

void AppendValue(std::ostringstream& stream, RHIFormat value) {
    stream << static_cast<uint32_t>(value) << '|';
}

std::string BuildResourceHandleKey(const char* kind, ResourceId id) {
    return std::string("resource:") + kind + ":" +
        std::to_string(id.index) + ":" + std::to_string(id.generation);
}

void AppendPipelineState(std::ostringstream& stream,
                         const GraphicsPipelineDesc& state) {
    AppendValue(stream, state.topology);
    AppendValue(stream, state.polygon_mode);
    AppendValue(stream, state.cull_mode);
    AppendValue(stream, state.front_face);
    AppendValue(stream, state.color_write_mask);
    AppendValue(stream, state.dynamic_states);
    AppendValue(stream, state.color_attachment_format);
    AppendValue(stream, state.color_attachment_count);
    AppendValue(stream, state.depth_attachment_format);
    AppendValue(stream, state.depth_test_enable);
    AppendValue(stream, state.depth_write_enable);
    AppendValue(stream, static_cast<uint32_t>(state.depth_compare_op));
    AppendValue(stream, state.blend_enable);
    AppendValue(stream, static_cast<uint32_t>(state.source_color_blend_factor));
    AppendValue(stream,
                static_cast<uint32_t>(state.destination_color_blend_factor));
    AppendValue(stream, static_cast<uint32_t>(state.color_blend_op));
    AppendValue(stream, static_cast<uint32_t>(state.source_alpha_blend_factor));
    AppendValue(stream,
                static_cast<uint32_t>(state.destination_alpha_blend_factor));
    AppendValue(stream, static_cast<uint32_t>(state.alpha_blend_op));

    AppendValue(stream, state.vertex_bindings.size());
    for (const RHIVertexBinding& binding : state.vertex_bindings) {
        AppendValue(stream, binding.binding);
        AppendValue(stream, binding.stride);
        AppendValue(stream, binding.input_rate);
    }

    AppendValue(stream, state.vertex_attributes.size());
    for (const RHIVertexAttribute& attribute : state.vertex_attributes) {
        AppendValue(stream, attribute.location);
        AppendValue(stream, attribute.binding);
        AppendValue(stream, attribute.offset);
        AppendValue(stream, attribute.format);
    }
}

void SetDefaultPBRMaterialValues(Material* material) {
    if (!material) {
        return;
    }
    material->SetVector4("baseColorFactor",
                         Vec4(0.8f, 0.8f, 0.8f, 1.0f));
    material->SetFloat("metallicFactor", 0.0f);
    material->SetFloat("roughnessFactor", 0.8f);
    material->SetFloat("occlusionStrength", 1.0f);
    material->SetFloat("emissiveStrength", 0.0f);
    material->SetInt("useAlbedoTexture", 0);
    material->SetInt("useNormalTexture", 0);
    material->SetInt("useMetallicRoughnessTexture", 0);
    material->SetInt("useOcclusionTexture", 0);
    material->SetInt("useEmissiveTexture", 0);
}

void BindMaterialTexturePaths(
    Material* material,
    const std::unordered_map<std::string, TextureHandle>& texture_handles) {
    if (!material) {
        return;
    }

    struct TextureUseFlag {
        const char* texture_name;
        const char* use_flag_name;
    };
    const TextureUseFlag texture_use_flags[] = {
        {"gAlbedoMap", "useAlbedoTexture"},
        {"gNormalMap", "useNormalTexture"},
        {"gMetallicRoughnessMap", "useMetallicRoughnessTexture"},
        {"gOcclusionMap", "useOcclusionTexture"},
        {"gEmissiveMap", "useEmissiveTexture"},
    };

    for (const auto& flag : texture_use_flags) {
        material->SetInt(flag.use_flag_name, 0);
    }

    for (const auto& [texture_name, texture_path] :
         material->GetTexturePaths()) {
        auto it = texture_handles.find(texture_path);
        if (it == texture_handles.end()) {
            continue;
        }
        material->SetTexture(texture_name, it->second);
    }

    for (const auto& flag : texture_use_flags) {
        const std::string& texture_path =
            material->GetTexturePath(flag.texture_name);
        if (!texture_path.empty() &&
            texture_handles.find(texture_path) != texture_handles.end()) {
            material->SetInt(flag.use_flag_name, 1);
        }
    }
}

}  // namespace

void GLTFSceneInstance::SetModelMatrix(const Mat4& matrix) const {
    for (const GLTFSceneNode& scene_node : nodes_) {
        SceneNode* node = ResolveNode(scene_node);
        if (!node) {
            continue;
        }
        MeshRenderer* renderer = node->GetMeshRenderer();
        if (!renderer) {
            continue;
        }
        const Mat4 model_matrix = matrix * scene_node.local_transform;
        for (size_t slot = 0; slot < renderer->GetSubmeshCount(); ++slot) {
            Material* material = renderer->GetSubmeshMaterial(slot);
            if (material) {
                material->SetMatrix4("modelMatrix", model_matrix);
            }
        }
    }
}

SceneNode* GLTFSceneInstance::ResolveNode(
    const GLTFSceneNode& node) const {
    return scene_ ? scene_->GetNode(node.handle) : nullptr;
}

RenderAssetManager::RenderAssetManager(ResourceManager* resources,
                                       IRenderer* renderer)
    : resources_(resources), renderer_(renderer) {}

ShaderHandle RenderAssetManager::LoadShader(const std::string& path,
                                            const std::string& entry_point) {
    if (!renderer_) {
        LOG_ERROR("RenderAssetManager has no renderer");
        return INVALID_SHADER;
    }

    const std::string key = BuildShaderKey(path, entry_point);
    auto it = shaders_.find(key);
    if (it != shaders_.end()) {
        return it->second;
    }

    const std::string normalized_path = NormalizePath(path);
    const ShaderHandle shader =
        renderer_->LoadShader(normalized_path, entry_point);
    if (shader != INVALID_SHADER) {
        shaders_[key] = shader;
    }
    return shader;
}

PipelineHandle RenderAssetManager::LoadPipeline(
    const MaterialPipelineDesc& desc) {
    if (!renderer_) {
        LOG_ERROR("RenderAssetManager has no renderer");
        return INVALID_PIPELINE;
    }

    const std::string key = BuildPipelineKey(desc);
    auto it = pipelines_.find(key);
    if (it != pipelines_.end()) {
        return it->second;
    }

    const ShaderHandle vertex =
        LoadShader(desc.vertex_shader, desc.vertex_entry_point);
    const ShaderHandle fragment =
        desc.fragment_shader.empty()
            ? INVALID_SHADER
            : LoadShader(desc.fragment_shader, desc.fragment_entry_point);
    if (vertex == INVALID_SHADER ||
        (!desc.fragment_shader.empty() && fragment == INVALID_SHADER)) {
        return INVALID_PIPELINE;
    }

    GraphicsPipelineDesc pipeline = desc.pipeline_state;
    pipeline.vertex_shader = vertex;
    pipeline.fragment_shader = fragment;
    const PipelineHandle handle = renderer_->CreateGraphicsPipeline(pipeline);
    if (handle != INVALID_PIPELINE) {
        pipelines_[key] = handle;
    }
    return handle;
}

PipelineHandle RenderAssetManager::LoadPipeline(
    const std::string& vertex_shader, const std::string& fragment_shader) {
    MaterialPipelineDesc desc;
    desc.vertex_shader = vertex_shader;
    desc.fragment_shader = fragment_shader;
    return LoadPipeline(desc);
}

PipelineHandle RenderAssetManager::LoadMaterialPipeline(
    const MaterialPipelineDesc& desc, const std::string& name) {
    (void)name;
    return LoadPipeline(desc);
}

PipelineHandle RenderAssetManager::LoadMaterialPipeline(
    const std::string& vertex_shader,
    const std::string& fragment_shader,
    const std::string& name) {
    MaterialPipelineDesc desc;
    desc.vertex_shader = vertex_shader;
    desc.fragment_shader = fragment_shader;
    return LoadMaterialPipeline(desc, name);
}

Material RenderAssetManager::CreateMaterial(
    const MaterialPipelineDesc& desc, const std::string& name) {
    const PipelineHandle pipeline = LoadMaterialPipeline(desc, name);
    Material material;
    if (pipeline == INVALID_PIPELINE) {
        return material;
    }

    material.SetName(name);
    material.SetPipeline(pipeline);
    return material;
}

Material RenderAssetManager::CreateMaterial(
    const std::string& vertex_shader,
    const std::string& fragment_shader,
    const std::string& name) {
    MaterialPipelineDesc desc;
    desc.vertex_shader = vertex_shader;
    desc.fragment_shader = fragment_shader;
    return CreateMaterial(desc, name);
}

PipelineHandle RenderAssetManager::LoadComputePipeline(
    const std::string& compute_shader, const std::string& entry_point) {
    if (!renderer_) {
        LOG_ERROR("RenderAssetManager has no renderer");
        return INVALID_PIPELINE;
    }

    const std::string key = BuildShaderKey(compute_shader, entry_point);
    auto it = compute_pipelines_.find(key);
    if (it != compute_pipelines_.end()) {
        return it->second;
    }

    const ShaderHandle shader = LoadShader(compute_shader, entry_point);
    if (shader == INVALID_SHADER) {
        return INVALID_PIPELINE;
    }

    const PipelineHandle handle = renderer_->CreateComputePipeline(shader);
    if (handle != INVALID_PIPELINE) {
        compute_pipelines_[key] = handle;
    }
    return handle;
}

MeshHandle RenderAssetManager::UploadMesh(
    MeshResourceHandle mesh_handle, uint32_t submesh_index,
    const std::string& cache_key) {
    if (!resources_) {
        LOG_ERROR("RenderAssetManager has no resource manager");
        return INVALID_MESH;
    }
    const Mesh* mesh = resources_->GetMesh(mesh_handle);
    if (!mesh) {
        LOG_ERROR("Cannot upload invalid mesh resource handle {}:{}",
                  mesh_handle.id.index, mesh_handle.id.generation);
        return INVALID_MESH;
    }
    const std::string key = cache_key.empty()
        ? BuildResourceHandleKey("mesh", mesh_handle.id)
        : cache_key;
    return UploadMesh(*mesh, submesh_index, key);
}

MeshHandle RenderAssetManager::UploadMesh(const Mesh& mesh,
                                          uint32_t submesh_index,
                                          const std::string& cache_key) {
    std::ostringstream key_stream;
    if (!cache_key.empty()) {
        key_stream << cache_key;
    } else {
        key_stream << "mesh@" << reinterpret_cast<uintptr_t>(&mesh);
    }
    key_stream << '#' << submesh_index;
    const std::string key = key_stream.str();

    auto it = meshes_.find(key);
    if (it != meshes_.end()) {
        return it->second;
    }

    return UploadMeshData(mesh.ToMeshData(submesh_index), key);
}

MeshHandle RenderAssetManager::UploadMeshWithSubmeshes(
    MeshResourceHandle mesh_handle, const std::string& cache_key) {
    if (!resources_) {
        LOG_ERROR("RenderAssetManager has no resource manager");
        return INVALID_MESH;
    }
    const Mesh* mesh = resources_->GetMesh(mesh_handle);
    if (!mesh) {
        LOG_ERROR("Cannot upload invalid mesh resource handle {}:{}",
                  mesh_handle.id.index, mesh_handle.id.generation);
        return INVALID_MESH;
    }
    const std::string key = cache_key.empty()
        ? BuildResourceHandleKey("mesh", mesh_handle.id) + "#all"
        : cache_key;
    return UploadMeshWithSubmeshes(*mesh, key);
}

MeshHandle RenderAssetManager::UploadMeshWithSubmeshes(
    const Mesh& mesh, const std::string& cache_key) {
    std::string key = cache_key;
    if (key.empty()) {
        key = "mesh@" + std::to_string(
            reinterpret_cast<uintptr_t>(&mesh)) + "#all";
    }

    auto it = meshes_.find(key);
    if (it != meshes_.end()) {
        return it->second;
    }

    return UploadMeshData(mesh.ToMeshDataWithSubmeshes(), key);
}

MeshHandle RenderAssetManager::UploadMeshData(const MeshData& mesh_data,
                                              const std::string& cache_key) {
    if (!renderer_) {
        LOG_ERROR("RenderAssetManager has no renderer");
        return INVALID_MESH;
    }

    if (!cache_key.empty()) {
        auto it = meshes_.find(cache_key);
        if (it != meshes_.end()) {
            return it->second;
        }
    }

    const MeshHandle handle = renderer_->CreateMesh(mesh_data);
    if (handle != INVALID_MESH && !cache_key.empty()) {
        meshes_[cache_key] = handle;
    }
    return handle;
}

MeshHandle RenderAssetManager::FindMesh(const std::string& cache_key) const {
    if (cache_key.empty()) {
        return INVALID_MESH;
    }
    auto it = meshes_.find(cache_key);
    return it != meshes_.end() ? it->second : INVALID_MESH;
}

MeshHandle RenderAssetManager::LoadMesh(const std::string& path,
                                        uint32_t submesh_index) {
    if (!resources_) {
        LOG_ERROR("RenderAssetManager has no resource manager");
        return INVALID_MESH;
    }

    const std::string key =
        "file:" + resources_->ResolvePath(path) + "#" +
        std::to_string(submesh_index);
    auto it = meshes_.find(key);
    if (it != meshes_.end()) {
        return it->second;
    }

    const MeshResourceHandle mesh_handle = resources_->LoadMesh(path);
    return UploadMesh(mesh_handle, submesh_index, key);
}

MeshHandle RenderAssetManager::CreateProceduralMesh(const std::string& name) {
    if (!resources_) {
        LOG_ERROR("RenderAssetManager has no resource manager");
        return INVALID_MESH;
    }

    const std::string key = "procedural:" + name;
    auto it = meshes_.find(key);
    if (it != meshes_.end()) {
        return it->second;
    }

    const MeshResourceHandle mesh_handle =
        resources_->CreateProceduralMesh(name);
    return UploadMesh(mesh_handle, 0, key);
}

TextureHandle RenderAssetManager::RegisterTexture(
    TextureResourceHandle texture_handle, const std::string& cache_key) {
    if (!resources_) {
        LOG_ERROR("RenderAssetManager has no resource manager");
        return INVALID_TEXTURE;
    }
    const Texture* texture = resources_->GetTexture(texture_handle);
    if (!texture) {
        LOG_ERROR("Cannot register invalid texture resource handle {}:{}",
                  texture_handle.id.index, texture_handle.id.generation);
        return INVALID_TEXTURE;
    }
    const std::string key = cache_key.empty()
        ? BuildResourceHandleKey("texture", texture_handle.id)
        : cache_key;
    return RegisterTexture(*texture, key);
}

TextureHandle RenderAssetManager::RegisterTexture(
    const Texture& texture, const std::string& cache_key) {
    if (!renderer_) {
        LOG_ERROR("RenderAssetManager has no renderer");
        return INVALID_TEXTURE;
    }

    const std::string key = !cache_key.empty()
                                ? cache_key
                                : "texture@" + std::to_string(
                                      reinterpret_cast<uintptr_t>(
                                          &texture));
    auto it = textures_.find(key);
    if (it != textures_.end()) {
        return it->second;
    }

    const TextureHandle handle = renderer_->RegisterTexture(
        texture.GetRHITexture(), texture.GetRHISampler());
    if (handle != INVALID_TEXTURE) {
        textures_[key] = handle;
    }
    return handle;
}

TextureHandle RenderAssetManager::LoadTexture(const std::string& path) {
    return LoadTexture(path, true);
}

TextureHandle RenderAssetManager::LoadTexture(
    const std::string& path, bool srgb) {
    if (!resources_) {
        LOG_ERROR("RenderAssetManager has no resource manager");
        return INVALID_TEXTURE;
    }

    const std::string key =
        "file:" + resources_->ResolvePath(path) +
        (srgb ? "#srgb" : "#linear");
    auto it = textures_.find(key);
    if (it != textures_.end()) {
        return it->second;
    }

    const TextureResourceHandle texture_handle =
        resources_->LoadTexture(path, srgb);
    return RegisterTexture(texture_handle, key);
}

EnvironmentTextureHandles RenderAssetManager::LoadEnvironmentMap(
    const std::string& path, uint32_t cube_face_size) {
    if (!resources_) {
        LOG_ERROR("RenderAssetManager has no resource manager");
        return {};
    }

    const std::string key =
        "env:" + resources_->ResolvePath(path) + "#" +
        std::to_string(cube_face_size);
    auto it = environments_.find(key);
    if (it != environments_.end()) {
        return it->second;
    }

    const EnvironmentMapResourceHandle environment_handle =
        resources_->LoadEnvironmentMap(path, cube_face_size);
    const EnvironmentMap* environment =
        resources_->GetEnvironmentMap(environment_handle);
    if (!environment) {
        return {};
    }

    EnvironmentTextureHandles handles;
    const Texture* skybox = environment->GetSkybox();
    const Texture* irradiance = environment->GetIrradiance();
    const Texture* prefiltered = environment->GetPrefiltered();
    const Texture* brdf_lut = environment->GetBRDFLUT();

    handles.skybox =
        skybox ? RegisterTexture(*skybox, key + ":skybox") : INVALID_TEXTURE;
    handles.irradiance = irradiance
                             ? RegisterTexture(*irradiance, key + ":irradiance")
                             : INVALID_TEXTURE;
    handles.prefiltered =
        prefiltered ? RegisterTexture(*prefiltered, key + ":prefiltered")
                    : INVALID_TEXTURE;
    handles.brdf_lut =
        brdf_lut ? RegisterTexture(*brdf_lut, key + ":brdf_lut")
                 : INVALID_TEXTURE;
    if (handles.IsValid()) {
        environments_[key] = handles;
    }
    return handles;
}

GLTFSceneInstance RenderAssetManager::CreateGLTFSceneInstance(
    Scene* scene, GLTFModelResourceHandle model_handle,
    const GLTFSceneInstanceDesc& desc) {
    GLTFSceneInstance instance;
    instance.scene_ = scene;
    if (!resources_) {
        LOG_ERROR("Cannot create glTF scene instance without ResourceManager");
        return instance;
    }
    const GLTFModel* model = resources_->GetGLTFModel(model_handle);
    if (!model) {
        LOG_ERROR("Cannot create glTF scene instance from invalid resource "
                  "handle {}:{}",
                  model_handle.id.index, model_handle.id.generation);
        return instance;
    }
    return CreateGLTFSceneInstanceFromModel(scene, *model, desc);
}

GLTFSceneInstance RenderAssetManager::CreateGLTFSceneInstanceFromModel(
    Scene* scene, const GLTFModel& model,
    const GLTFSceneInstanceDesc& desc) {
    GLTFSceneInstance instance;
    instance.scene_ = scene;
    if (!scene || !model.IsLoaded() ||
        desc.pipeline == INVALID_PIPELINE) {
        LOG_ERROR("Cannot create glTF scene instance: missing scene, model, or pipeline");
        return instance;
    }

    std::unordered_map<std::string, TextureHandle> texture_handles;
    if (desc.bind_material_textures) {
        for (TextureResourceHandle texture_resource : model.GetTextures()) {
            const Texture* texture = resources_->GetTexture(texture_resource);
            if (!texture || !texture->IsLoaded()) {
                continue;
            }
            const TextureHandle handle =
                RegisterTexture(texture_resource, texture->GetPath());
            if (handle != INVALID_TEXTURE) {
                texture_handles[texture->GetPath()] = handle;
            }
        }
    }

    const std::string mesh_cache_prefix =
        desc.mesh_cache_prefix.empty() ? model.GetPath()
                                       : desc.mesh_cache_prefix;

    for (const GLTFMeshInstance& mesh_instance :
         model.GetMeshInstances()) {
        if (mesh_instance.mesh_index >= model.GetMeshes().size()) {
            LOG_WARN("Skipping glTF instance '{}' with invalid mesh index {}",
                     mesh_instance.name, mesh_instance.mesh_index);
            continue;
        }

        const Mesh& mesh =
            model.GetMeshes()[mesh_instance.mesh_index];
        const std::string mesh_key =
            "gltf:" + mesh_cache_prefix + ":" +
            std::to_string(mesh_instance.mesh_index) + ":all";
        const MeshHandle mesh_handle =
            UploadMeshWithSubmeshes(mesh, mesh_key);
        if (mesh_handle == INVALID_MESH) {
            LOG_ERROR("Failed to upload glTF mesh {}",
                      mesh_instance.mesh_index);
            continue;
        }

        auto node = scene->CreateNodeForSetup(mesh_instance.name);
        auto* renderer = node->AddComponent<MeshRenderer>();
        renderer->SetMesh(mesh_handle);
        renderer->SetSubmeshCount(mesh.GetSubMeshCount());

        for (uint32_t submesh_index = 0;
             submesh_index < mesh.GetSubMeshCount(); ++submesh_index) {
            const SubMesh& submesh = mesh.GetSubMeshes()[submesh_index];
            Material material;
            material.SetPipeline(desc.pipeline);

            bool copied_source_material = false;
            if (submesh.material_index >= 0 &&
                submesh.material_index <
                    static_cast<int>(model.GetMaterials().size())) {
                const Material* source_material =
                    &model.GetMaterials()[submesh.material_index];
                if (source_material) {
                    material = *source_material;
                    material.SetPipeline(desc.pipeline);
                    if (desc.bind_material_textures) {
                        BindMaterialTexturePaths(&material, texture_handles);
                    }
                    copied_source_material = true;
                }
            }
            if (!copied_source_material) {
                SetDefaultPBRMaterialValues(&material);
            }

            material.SetMatrix4("modelMatrix", mesh_instance.transform);
            renderer->SetSubmeshIndex(submesh_index, submesh_index);
            renderer->SetSubmeshMaterial(submesh_index, material);
        }

        instance.nodes_.push_back({node->GetHandle(), mesh_instance.transform});
    }

    return instance;
}

GLTFSceneInstance RenderAssetManager::CreateGLTFSceneInstance(
    Scene* scene, GLTFModelResourceHandle model,
    PipelineHandle pipeline,
    const std::string& mesh_cache_prefix) {
    GLTFSceneInstanceDesc desc;
    desc.pipeline = pipeline;
    desc.mesh_cache_prefix = mesh_cache_prefix;
    return CreateGLTFSceneInstance(scene, model, desc);
}

void RenderAssetManager::ClearHandleCache() {
    shaders_.clear();
    pipelines_.clear();
    compute_pipelines_.clear();
    meshes_.clear();
    textures_.clear();
    environments_.clear();
}

std::string RenderAssetManager::NormalizePath(const std::string& path) const {
    if (path.empty()) {
        return path;
    }

    std::filesystem::path normalized(path);
    if (!normalized.is_absolute()) {
        normalized = std::filesystem::current_path() / normalized;
    }

    std::error_code error;
    std::filesystem::path canonical =
        std::filesystem::weakly_canonical(normalized, error);
    if (!error) {
        normalized = canonical;
    } else {
        normalized = normalized.lexically_normal();
    }
    return normalized.string();
}

std::string RenderAssetManager::BuildShaderKey(
    const std::string& path, const std::string& entry_point) const {
    return NormalizePath(path) + "#" + entry_point;
}

std::string RenderAssetManager::BuildPipelineKey(
    const MaterialPipelineDesc& desc) const {
    std::ostringstream stream;
    stream << BuildShaderKey(desc.vertex_shader, desc.vertex_entry_point)
           << "->"
           << BuildShaderKey(desc.fragment_shader, desc.fragment_entry_point)
           << '|';
    AppendPipelineState(stream, desc.pipeline_state);
    return stream.str();
}

}  // namespace leisure
