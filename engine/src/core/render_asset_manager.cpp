#include "leisure/core/render_asset_manager.h"

#include <cstdint>
#include <filesystem>
#include <sstream>

#include "leisure/core/logger.h"

namespace leisure {
namespace {

template <typename T>
void AppendValue(std::ostringstream& stream, const T& value) {
    stream << value << '|';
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

}  // namespace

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

std::shared_ptr<MaterialPipeline> RenderAssetManager::LoadMaterialPipeline(
    const MaterialPipelineDesc& desc, const std::string& name) {
    const std::string key = BuildPipelineKey(desc);
    auto it = material_pipelines_.find(key);
    if (it != material_pipelines_.end() && it->second) {
        return it->second;
    }

    const PipelineHandle handle = LoadPipeline(desc);
    if (handle == INVALID_PIPELINE) {
        return nullptr;
    }

    auto pipeline = std::make_shared<MaterialPipeline>(handle, name);
    material_pipelines_[key] = pipeline;
    return pipeline;
}

std::shared_ptr<MaterialPipeline> RenderAssetManager::LoadMaterialPipeline(
    const std::string& vertex_shader,
    const std::string& fragment_shader,
    const std::string& name) {
    MaterialPipelineDesc desc;
    desc.vertex_shader = vertex_shader;
    desc.fragment_shader = fragment_shader;
    return LoadMaterialPipeline(desc, name);
}

std::shared_ptr<Material> RenderAssetManager::CreateMaterial(
    const MaterialPipelineDesc& desc, const std::string& name) {
    auto pipeline = LoadMaterialPipeline(desc, name);
    if (!pipeline) {
        return nullptr;
    }

    auto material = std::make_shared<Material>();
    material->SetName(name);
    material->SetPipeline(pipeline);
    return material;
}

std::shared_ptr<Material> RenderAssetManager::CreateMaterial(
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

MeshHandle RenderAssetManager::UploadMesh(const std::shared_ptr<Mesh>& mesh,
                                          uint32_t submesh_index,
                                          const std::string& cache_key) {
    if (!mesh) {
        return INVALID_MESH;
    }
    return UploadMesh(*mesh, submesh_index, cache_key);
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

MeshHandle RenderAssetManager::UploadMeshWithSubmeshes(
    const std::shared_ptr<Mesh>& mesh, const std::string& cache_key) {
    if (!mesh) {
        return INVALID_MESH;
    }
    return UploadMeshWithSubmeshes(*mesh, cache_key);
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

    return UploadMesh(resources_->LoadMesh(path), submesh_index, key);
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

    return UploadMesh(resources_->CreateProceduralMesh(name), 0, key);
}

TextureHandle RenderAssetManager::RegisterTexture(
    const std::shared_ptr<Texture>& texture, const std::string& cache_key) {
    if (!renderer_) {
        LOG_ERROR("RenderAssetManager has no renderer");
        return INVALID_TEXTURE;
    }
    if (!texture) {
        return INVALID_TEXTURE;
    }

    const std::string key = !cache_key.empty()
                                ? cache_key
                                : "texture@" + std::to_string(
                                      reinterpret_cast<uintptr_t>(
                                          texture.get()));
    auto it = textures_.find(key);
    if (it != textures_.end()) {
        return it->second;
    }

    const TextureHandle handle = renderer_->RegisterTexture(
        texture->GetRHITexture(), texture->GetRHISampler());
    if (handle != INVALID_TEXTURE) {
        textures_[key] = handle;
    }
    return handle;
}

TextureHandle RenderAssetManager::LoadTexture(const std::string& path) {
    if (!resources_) {
        LOG_ERROR("RenderAssetManager has no resource manager");
        return INVALID_TEXTURE;
    }

    const std::string key = "file:" + resources_->ResolvePath(path);
    auto it = textures_.find(key);
    if (it != textures_.end()) {
        return it->second;
    }

    return RegisterTexture(resources_->LoadTexture(path), key);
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

    std::shared_ptr<EnvironmentMap> environment =
        resources_->LoadEnvironmentMap(path, cube_face_size);
    if (!environment) {
        return {};
    }

    EnvironmentTextureHandles handles;
    handles.skybox = RegisterTexture(environment->GetSkybox(), key + ":skybox");
    handles.irradiance =
        RegisterTexture(environment->GetIrradiance(), key + ":irradiance");
    handles.prefiltered =
        RegisterTexture(environment->GetPrefiltered(), key + ":prefiltered");
    handles.brdf_lut =
        RegisterTexture(environment->GetBRDFLUT(), key + ":brdf_lut");
    if (handles.IsValid()) {
        environments_[key] = handles;
    }
    return handles;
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
