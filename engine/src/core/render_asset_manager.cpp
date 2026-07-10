#include "leisure/core/render_asset_manager.h"

#include <cstdint>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_set>
#include <unordered_map>

#include "leisure/core/logger.h"
#include "leisure/render/shader_asset.h"
#include "leisure/scene/mesh_renderer.h"
#include "leisure/scene/node.h"
#include "leisure/scene/scene.h"

namespace leisure {
namespace {

std::string BuildResourceHandleKey(const char* kind, ResourceId id) {
    return std::string("resource:") + kind + ":" +
        std::to_string(id.index) + ":" + std::to_string(id.generation);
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
        const Mat4 model_matrix = matrix * scene_node.local_transform;
        if (!node->GetTransform().SetLocalMatrix(model_matrix)) {
            LOG_WARN("Failed to decompose glTF node '{}' model matrix",
                     node->GetName());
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

ShaderModuleHandle RenderAssetManager::LoadShaderModule(const std::string& path,
                                            const std::string& entry_point) {
    if (!renderer_) {
        LOG_ERROR("RenderAssetManager has no renderer");
        return INVALID_SHADER_MODULE;
    }

    const std::string key = BuildShaderKey(path, entry_point);
    auto it = shaders_.find(key);
    if (it != shaders_.end()) {
        return it->second;
    }

    const ShaderModuleHandle shader =
        renderer_->LoadShaderModule(path, entry_point);
    if (shader != INVALID_SHADER_MODULE) {
        shaders_[key] = shader;
    }
    return shader;
}

ShaderHandle RenderAssetManager::LoadShader(
    const std::string& resource_identifier) {
    last_shader_error_.clear();
    if (!resources_ || !renderer_) {
        last_shader_error_ =
            "RenderAssetManager requires ResourceManager and Renderer";
        LOG_ERROR("{}", last_shader_error_);
        return INVALID_SHADER;
    }
    const ResourceLocation location = resources_->Locate(resource_identifier);
    if (location.IsValid()) {
        const std::string canonical_identifier =
            location.scheme + "://" +
            location.relative_path.generic_string();
        const auto cached = material_shaders_.find(canonical_identifier);
        if (cached != material_shaders_.end()) {
            return cached->second;
        }
    }
    const ShaderAssetLoadResult loaded = LoadShaderAsset(
        resources_->GetResourceLocator(), resource_identifier);
    if (!loaded) {
        last_shader_error_ = loaded.message;
        LOG_ERROR("Failed to load Shader '{}': {}",
                  resource_identifier, last_shader_error_);
        return INVALID_SHADER;
    }
    const ShaderHandle shader = renderer_->CreateShader(loaded.desc);
    if (shader == INVALID_SHADER) {
        last_shader_error_ =
            "Renderer failed to create Shader '" + loaded.desc.name +
            "' from resource '" + loaded.identifier + "'";
        return INVALID_SHADER;
    }
    material_shaders_.emplace(loaded.identifier, shader);
    TrackShaderAsset(loaded, shader);
    return shader;
}

bool RenderAssetManager::ReloadShader(
    const std::string& resource_identifier) {
    last_shader_error_.clear();
    if (!resources_ || !renderer_) {
        last_shader_error_ =
            "RenderAssetManager requires ResourceManager and Renderer";
        return false;
    }
    std::string canonical_identifier = resource_identifier;
    const ResourceLocation requested_location =
        resources_->Locate(resource_identifier);
    if (requested_location.IsValid()) {
        canonical_identifier = requested_location.scheme + "://" +
            requested_location.relative_path.generic_string();
    }
    const auto mark_failed = [this, &canonical_identifier]() {
        auto record = shader_asset_records_.find(canonical_identifier);
        if (record == shader_asset_records_.end()) {
            return;
        }
        record->second.state = ShaderReloadState::Failed;
        ++record->second.failure_count;
        record->second.last_event_time =
            std::chrono::system_clock::now();
        record->second.last_error = last_shader_error_;
    };
    const ShaderAssetLoadResult loaded = LoadShaderAsset(
        resources_->GetResourceLocator(), resource_identifier);
    if (!loaded) {
        last_shader_error_ = loaded.message;
        mark_failed();
        LOG_ERROR("Failed to reload Shader '{}': {}",
                  resource_identifier, last_shader_error_);
        return false;
    }
    const auto cached = material_shaders_.find(loaded.identifier);
    if (cached == material_shaders_.end()) {
        last_shader_error_ =
            "Shader resource is not loaded: " + loaded.identifier;
        mark_failed();
        return false;
    }
    if (!renderer_->ReloadShader(cached->second, loaded.desc)) {
        last_shader_error_ =
            "Renderer rejected reloaded Shader '" + loaded.desc.name +
            "' from resource '" + loaded.identifier +
            "'; the previous version remains active";
        LOG_ERROR("{}", last_shader_error_);
        mark_failed();
        return false;
    }
    TrackShaderAsset(loaded, cached->second);
    ShaderAssetRecord& record = shader_asset_records_[loaded.identifier];
    record.state = ShaderReloadState::Reloaded;
    ++record.reload_count;
    record.last_event_time = std::chrono::system_clock::now();
    record.last_error.clear();
    return true;
}

void RenderAssetManager::SetShaderHotReloadConfig(
    ShaderHotReloadConfig config) {
    config.poll_interval = std::max(
        config.poll_interval, std::chrono::milliseconds{0});
    config.debounce = std::max(
        config.debounce, std::chrono::milliseconds{0});
    shader_hot_reload_config_ = config;
    last_shader_hot_reload_poll_ = {};
}

bool RenderAssetManager::CaptureShaderDependencySnapshot(
    const std::string& identifier, const ShaderDesc& desc,
    ShaderDependencySnapshot* snapshot, std::string* error) const {
    if (!resources_ || !snapshot) {
        if (error) {
            *error = "Shader dependency snapshot requires resources and output";
        }
        return false;
    }
    std::unordered_set<std::string> identifiers;
    identifiers.insert(identifier);
    for (const ShaderPassDesc& pass : desc.passes) {
        const ShaderStageSource stages[] = {pass.vertex, pass.fragment};
        for (const ShaderStageSource& stage : stages) {
            if (stage.resource_identifier.empty()) {
                continue;
            }
            identifiers.insert(stage.resource_identifier);
            const ShaderDependencyValidationResult dependencies =
                ValidateShaderSourceDependencies(
                    resources_->GetResourceLocator(),
                    stage.resource_identifier);
            if (!dependencies) {
                if (error) {
                    *error = dependencies.message;
                }
                return false;
            }
            identifiers.insert(dependencies.dependencies.begin(),
                               dependencies.dependencies.end());
        }
    }

    snapshot->clear();
    for (const std::string& dependency : identifiers) {
        const ResourceLocation location = resources_->Locate(dependency);
        if (!location.IsValid() || location.physical_path.empty()) {
            if (error) {
                *error = "Unable to resolve Shader dependency '" +
                    dependency + "'";
            }
            return false;
        }
        snapshot->emplace(
            dependency, FingerprintShaderFile(location.physical_path));
    }
    if (error) {
        error->clear();
    }
    return true;
}

RenderAssetManager::ShaderFileFingerprint
RenderAssetManager::FingerprintShaderFile(
    const std::filesystem::path& path) const {
    ShaderFileFingerprint fingerprint;
    std::error_code filesystem_error;
    fingerprint.exists = std::filesystem::is_regular_file(
        path, filesystem_error);
    if (!fingerprint.exists || filesystem_error) {
        return fingerprint;
    }
    fingerprint.size = std::filesystem::file_size(path, filesystem_error);
    if (filesystem_error) {
        fingerprint.size = 0;
        filesystem_error.clear();
    }
    const auto write_time = std::filesystem::last_write_time(
        path, filesystem_error);
    if (!filesystem_error) {
        fingerprint.write_time = static_cast<int64_t>(
            write_time.time_since_epoch().count());
    }

    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        fingerprint.exists = false;
        fingerprint.size = 0;
        fingerprint.write_time = 0;
        return fingerprint;
    }
    constexpr uint64_t kFnvOffset = 14695981039346656037ull;
    constexpr uint64_t kFnvPrime = 1099511628211ull;
    uint64_t hash = kFnvOffset;
    std::array<char, 4096> buffer{};
    while (stream) {
        stream.read(buffer.data(), buffer.size());
        const std::streamsize count = stream.gcount();
        for (std::streamsize index = 0; index < count; ++index) {
            hash ^= static_cast<uint8_t>(buffer[index]);
            hash *= kFnvPrime;
        }
    }
    fingerprint.content_hash = hash;
    return fingerprint;
}

void RenderAssetManager::TrackShaderAsset(
    const ShaderAssetLoadResult& loaded, ShaderHandle handle) {
    ShaderDependencySnapshot snapshot;
    std::string error;
    if (!CaptureShaderDependencySnapshot(
            loaded.identifier, loaded.desc, &snapshot, &error)) {
        LOG_WARN("Unable to track Shader '{}' for hot reload: {}",
                 loaded.identifier, error);
        shader_asset_records_.erase(loaded.identifier);
        return;
    }
    ShaderAssetRecord& record = shader_asset_records_[loaded.identifier];
    record.handle = handle;
    record.committed_snapshot = snapshot;
    record.observed_snapshot = std::move(snapshot);
    record.pending_since.reset();
}

ShaderHotReloadResult RenderAssetManager::PollShaderHotReload() {
    ShaderHotReloadResult result;
    if (!shader_hot_reload_config_.enabled || !resources_ || !renderer_) {
        return result;
    }
    const auto now = std::chrono::steady_clock::now();
    if (last_shader_hot_reload_poll_.time_since_epoch().count() != 0 &&
        now - last_shader_hot_reload_poll_ <
            shader_hot_reload_config_.poll_interval) {
        return result;
    }
    last_shader_hot_reload_poll_ = now;

    for (auto& [identifier, record] : shader_asset_records_) {
        ShaderDependencySnapshot current;
        for (const auto& [dependency, previous] :
             record.committed_snapshot) {
            const ResourceLocation location = resources_->Locate(dependency);
            ShaderFileFingerprint fingerprint;
            if (location.IsValid() && !location.physical_path.empty()) {
                fingerprint = FingerprintShaderFile(location.physical_path);
            }
            current.emplace(dependency, fingerprint);
        }
        if (current == record.committed_snapshot) {
            record.observed_snapshot = current;
            record.pending_since.reset();
            if (record.state == ShaderReloadState::Pending) {
                record.state = ShaderReloadState::Idle;
            }
            continue;
        }
        ++result.changed;
        if (current != record.observed_snapshot) {
            record.observed_snapshot = std::move(current);
            record.pending_since = now;
            record.state = ShaderReloadState::Pending;
            record.last_event_time = std::chrono::system_clock::now();
            continue;
        }
        if (!record.pending_since ||
            now - *record.pending_since < shader_hot_reload_config_.debounce) {
            continue;
        }

        if (ReloadShader(identifier)) {
            ++result.reloaded;
        } else {
            ++result.failed;
            record.committed_snapshot = record.observed_snapshot;
            record.pending_since.reset();
        }
    }
    return result;
}

std::optional<ShaderReloadStatus>
RenderAssetManager::GetShaderReloadStatus(
    const std::string& resource_identifier) const {
    if (!resources_ || !renderer_) {
        return std::nullopt;
    }
    std::string canonical_identifier = resource_identifier;
    const ResourceLocation location = resources_->Locate(resource_identifier);
    if (location.IsValid()) {
        canonical_identifier = location.scheme + "://" +
            location.relative_path.generic_string();
    }
    const auto found = shader_asset_records_.find(canonical_identifier);
    if (found == shader_asset_records_.end()) {
        return std::nullopt;
    }
    ShaderReloadStatus status;
    status.identifier = canonical_identifier;
    status.handle = found->second.handle;
    status.version = renderer_->GetShaderVersion(found->second.handle);
    status.state = found->second.state;
    status.reload_count = found->second.reload_count;
    status.failure_count = found->second.failure_count;
    status.last_event_time = found->second.last_event_time;
    status.last_error = found->second.last_error;
    status.dependencies.reserve(
        found->second.committed_snapshot.size());
    for (const auto& [dependency, fingerprint] :
         found->second.committed_snapshot) {
        status.dependencies.push_back(dependency);
    }
    std::sort(status.dependencies.begin(), status.dependencies.end());
    return status;
}

MaterialHandle RenderAssetManager::CreateMaterialHandle(
    ShaderHandle shader, const std::string& name) {
    Material material;
    if (shader == INVALID_SHADER) {
        return INVALID_MATERIAL;
    }

    material.SetName(name);
    material.SetShader(shader);
    material.SetShaderVersion(
        renderer_ ? renderer_->GetShaderVersion(shader) : 0);
    const ShaderDesc* shader_desc = renderer_ ?
        renderer_->GetShaderDesc(shader) : nullptr;
    if (!shader_desc) {
        return CreateMaterialHandle(material);
    }
    for (const ShaderPropertyDesc& property : shader_desc->properties) {
        if (const auto* value =
                std::get_if<float>(&property.default_value)) {
            material.SetFloat(property.name, *value);
        } else if (const auto* value =
                       std::get_if<int32_t>(&property.default_value)) {
            material.SetInt(property.name, *value);
        } else if (const auto* value =
                       std::get_if<Vec2>(&property.default_value)) {
            material.SetVector2(property.name, *value);
        } else if (const auto* value =
                       std::get_if<Vec3>(&property.default_value)) {
            material.SetVector3(property.name, *value);
        } else if (const auto* value =
                       std::get_if<Vec4>(&property.default_value)) {
            material.SetVector4(property.name, *value);
        } else if (const auto* value =
                       std::get_if<Mat4>(&property.default_value)) {
            material.SetMatrix4(property.name, *value);
        } else if (const auto* value =
                       std::get_if<std::string>(&property.default_value);
                   value && value->find("://") != std::string::npos) {
            const TextureHandle texture = LoadTexture(*value);
            if (texture != INVALID_TEXTURE) {
                material.SetTexture(property.name, texture);
                material.SetTexturePath(property.name, *value);
            }
        }
    }
    return CreateMaterialHandle(material);
}

MaterialHandle RenderAssetManager::CreateMaterialHandle(
    const Material& material) {
    return renderer_ ? renderer_->CreateMaterialResource(material) :
                       INVALID_MATERIAL;
}

MaterialHandle RenderAssetManager::CreateMaterialInstanceHandle(
    MaterialHandle parent) {
    return CreateMaterialInstanceHandle(MaterialInstance(parent));
}

MaterialHandle RenderAssetManager::CreateMaterialInstanceHandle(
    const MaterialInstance& instance) {
    return renderer_ ? renderer_->CreateMaterialInstanceResource(instance) :
                       INVALID_MATERIAL;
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

    const ShaderModuleHandle shader = LoadShaderModule(compute_shader, entry_point);
    if (shader == INVALID_SHADER_MODULE) {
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
        "file:" + resources_->ResolvePhysicalPath(path).string() + "#" +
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
        "file:" + resources_->ResolvePhysicalPath(path).string() +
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
        "env:" + resources_->ResolvePhysicalPath(path).string() + "#" +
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
    if (!scene || !model.IsLoaded() || desc.shader == INVALID_SHADER) {
        LOG_ERROR(
            "Cannot create glTF scene instance: missing scene, model, or Shader");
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
        if (!node->GetTransform().SetLocalMatrix(mesh_instance.transform)) {
            LOG_WARN("Failed to decompose transform for glTF instance '{}'",
                     mesh_instance.name);
        }
        auto* renderer = node->AddComponent<MeshRenderer>();
        renderer->SetMesh(mesh_handle);
        renderer->SetSubmeshCount(mesh.GetSubMeshCount());

        for (uint32_t submesh_index = 0;
             submesh_index < mesh.GetSubMeshCount(); ++submesh_index) {
            const SubMesh& submesh = mesh.GetSubMeshes()[submesh_index];
            Material material;
            material.SetShader(desc.shader);

            bool copied_source_material = false;
            if (submesh.material_index >= 0 &&
                submesh.material_index <
                    static_cast<int>(model.GetMaterials().size())) {
                const Material* source_material =
                    &model.GetMaterials()[submesh.material_index];
                if (source_material) {
                    material = *source_material;
                    material.SetShader(desc.shader);
                    if (desc.bind_material_textures) {
                        BindMaterialTexturePaths(&material, texture_handles);
                    }
                    copied_source_material = true;
                }
            }
            if (!copied_source_material) {
                SetDefaultPBRMaterialValues(&material);
            }

            const MaterialHandle material_handle =
                CreateMaterialHandle(material);
            if (material_handle == INVALID_MATERIAL) {
                LOG_ERROR("Failed to create material resource for glTF mesh {} "
                          "submesh {}", mesh_instance.mesh_index,
                          submesh_index);
                continue;
            }
            renderer->SetSubmeshIndex(submesh_index, submesh_index);
            renderer->SetSubmeshMaterialHandle(
                submesh_index, material_handle);
        }

        instance.nodes_.push_back({node->GetHandle(), mesh_instance.transform});
    }

    return instance;
}

GLTFSceneInstance RenderAssetManager::CreateGLTFSceneInstance(
    Scene* scene, GLTFModelResourceHandle model,
    ShaderHandle shader,
    const std::string& mesh_cache_prefix) {
    GLTFSceneInstanceDesc desc;
    desc.shader = shader;
    desc.mesh_cache_prefix = mesh_cache_prefix;
    return CreateGLTFSceneInstance(scene, model, desc);
}

void RenderAssetManager::ClearHandleCache() {
    shaders_.clear();
    material_shaders_.clear();
    shader_asset_records_.clear();
    compute_pipelines_.clear();
    meshes_.clear();
    textures_.clear();
    environments_.clear();
}

std::string RenderAssetManager::BuildShaderKey(
    const std::string& path, const std::string& entry_point) const {
    return path + "#" + entry_point;
}

}  // namespace leisure
