#include "leisure/core/render_asset_manager.h"
#include "utf8_path.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#include "leisure/core/logger.h"
#include "leisure/render/shader_asset.h"
#include "leisure/scene/mesh_renderer.h"
#include "leisure/scene/node.h"
#include "leisure/scene/scene.h"

namespace leisure {
namespace {

std::string BuildResourceHandleKey(const char *kind, ResourceId id) {
  return std::string("resource:") + kind + ":" + std::to_string(id.index) +
         ":" + std::to_string(id.generation);
}

void SetDefaultPBRMaterialValues(Material *material) {
  if (!material) {
    return;
  }
  material->SetVector4(leisure::ParameterId::Literal("baseColorFactor"),
                       Vec4(0.8f, 0.8f, 0.8f, 1.0f));
  material->SetFloat(leisure::ParameterId::Literal("metallicFactor"), 0.0f);
  material->SetFloat(leisure::ParameterId::Literal("roughnessFactor"), 0.8f);
  material->SetFloat(leisure::ParameterId::Literal("occlusionStrength"), 1.0f);
  material->SetFloat(leisure::ParameterId::Literal("emissiveStrength"), 0.0f);
  material->SetInt(leisure::ParameterId::Literal("useAlbedoTexture"), 0);
  material->SetInt(leisure::ParameterId::Literal("useNormalTexture"), 0);
  material->SetInt(leisure::ParameterId::Literal("useMetallicRoughnessTexture"),
                   0);
  material->SetInt(leisure::ParameterId::Literal("useOcclusionTexture"), 0);
  material->SetInt(leisure::ParameterId::Literal("useEmissiveTexture"), 0);
}

void BindMaterialTexturePaths(
    Material *material,
    const std::unordered_map<std::string, TextureHandle> &texture_handles) {
  if (!material) {
    return;
  }

  struct TextureUseFlag {
    const char *texture_name;
    const char *use_flag_name;
  };
  const TextureUseFlag texture_use_flags[] = {
      {"gAlbedoMap", "useAlbedoTexture"},
      {"gNormalMap", "useNormalTexture"},
      {"gMetallicRoughnessMap", "useMetallicRoughnessTexture"},
      {"gOcclusionMap", "useOcclusionTexture"},
      {"gEmissiveMap", "useEmissiveTexture"},
  };

  for (const auto &flag : texture_use_flags) {
    material->SetIntDynamic(flag.use_flag_name, 0);
  }

  for (const auto &[texture_name, texture_path] : material->GetTexturePaths()) {
    auto it = texture_handles.find(texture_path);
    if (it == texture_handles.end()) {
      continue;
    }
    material->SetTextureDynamic(texture_name, it->second);
  }

  for (const auto &flag : texture_use_flags) {
    const std::string &texture_path =
        material->GetTexturePath(flag.texture_name);
    if (!texture_path.empty() &&
        texture_handles.find(texture_path) != texture_handles.end()) {
      material->SetIntDynamic(flag.use_flag_name, 1);
    }
  }
}

} // namespace

void ModelInstantiationResult::SetModelMatrix(const Mat4 &matrix) const {
  if (scene_) {
    if (SceneNode *root = scene_->GetNode(root_)) {
      if (!root->GetTransform().SetLocalMatrix(matrix)) {
        LOG_WARN("Failed to decompose glTF model root matrix");
      }
      return;
    }
  }
  for (const InstantiatedModelNode &scene_node : nodes_) {
    SceneNode *node = ResolveNode(scene_node);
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

SceneNode *
ModelInstantiationResult::ResolveNode(const InstantiatedModelNode &node) const {
  return scene_ ? scene_->GetNode(node.handle) : nullptr;
}

RenderAssetManager::RenderAssetManager(ResourceManager *resources,
                                       IRenderer *renderer)
    : resources_(resources), renderer_(renderer) {}

ShaderModuleHandle
RenderAssetManager::LoadShaderModule(const std::string &path,
                                     const std::string &entry_point) {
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

ShaderHandle
RenderAssetManager::LoadShader(const std::string &resource_identifier) {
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
        location.scheme + "://" + GenericPathToUtf8(location.relative_path);
    const auto cached = material_shaders_.find(canonical_identifier);
    if (cached != material_shaders_.end()) {
      return cached->second;
    }
  }
  const ShaderAssetLoadResult loaded =
      LoadShaderAsset(resources_->GetResourceLocator(), resource_identifier);
  if (!loaded) {
    last_shader_error_ = loaded.message;
    LOG_ERROR("Failed to load Shader '{}': {}", resource_identifier,
              last_shader_error_);
    return INVALID_SHADER;
  }
  const ShaderHandle shader = renderer_->CreateShader(loaded.desc);
  if (shader == INVALID_SHADER) {
    last_shader_error_ = "Renderer failed to create Shader '" +
                         loaded.desc.name + "' from resource '" +
                         loaded.identifier + "'";
    return INVALID_SHADER;
  }
  material_shaders_.emplace(loaded.identifier, shader);
  TrackShaderAsset(loaded, shader);
  return shader;
}

bool RenderAssetManager::ReloadShader(const std::string &resource_identifier) {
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
                           GenericPathToUtf8(requested_location.relative_path);
  }
  const auto mark_failed = [this, &canonical_identifier]() {
    auto record = shader_asset_records_.find(canonical_identifier);
    if (record == shader_asset_records_.end()) {
      return;
    }
    record->second.state = ShaderReloadState::Failed;
    ++record->second.failure_count;
    record->second.last_event_time = std::chrono::system_clock::now();
    record->second.last_error = last_shader_error_;
  };
  const ShaderAssetLoadResult loaded =
      LoadShaderAsset(resources_->GetResourceLocator(), resource_identifier);
  if (!loaded) {
    last_shader_error_ = loaded.message;
    mark_failed();
    LOG_ERROR("Failed to reload Shader '{}': {}", resource_identifier,
              last_shader_error_);
    return false;
  }
  const auto cached = material_shaders_.find(loaded.identifier);
  if (cached == material_shaders_.end()) {
    last_shader_error_ = "Shader resource is not loaded: " + loaded.identifier;
    mark_failed();
    return false;
  }
  if (!renderer_->ReloadShader(cached->second, loaded.desc)) {
    last_shader_error_ = "Renderer rejected reloaded Shader '" +
                         loaded.desc.name + "' from resource '" +
                         loaded.identifier +
                         "'; the previous version remains active";
    LOG_ERROR("{}", last_shader_error_);
    mark_failed();
    return false;
  }
  TrackShaderAsset(loaded, cached->second);
  ShaderAssetRecord &record = shader_asset_records_[loaded.identifier];
  record.state = ShaderReloadState::Reloaded;
  ++record.reload_count;
  record.last_event_time = std::chrono::system_clock::now();
  record.last_error.clear();
  return true;
}

void RenderAssetManager::SetShaderHotReloadConfig(
    ShaderHotReloadConfig config) {
  config.poll_interval =
      std::max(config.poll_interval, std::chrono::milliseconds{0});
  config.debounce = std::max(config.debounce, std::chrono::milliseconds{0});
  shader_hot_reload_config_ = config;
  last_shader_hot_reload_poll_ = {};
}

bool RenderAssetManager::CaptureShaderDependencySnapshot(
    const std::string &identifier, const ShaderDesc &desc,
    ShaderDependencySnapshot *snapshot, std::string *error) const {
  if (!resources_ || !snapshot) {
    if (error) {
      *error = "Shader dependency snapshot requires resources and output";
    }
    return false;
  }
  std::unordered_set<std::string> identifiers;
  identifiers.insert(identifier);
  for (const ShaderPassDesc &pass : desc.passes) {
    const ShaderStageSource stages[] = {pass.vertex, pass.fragment};
    for (const ShaderStageSource &stage : stages) {
      if (stage.resource_identifier.empty()) {
        continue;
      }
      identifiers.insert(stage.resource_identifier);
      const ShaderDependencyValidationResult dependencies =
          ValidateShaderSourceDependencies(resources_->GetResourceLocator(),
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
  for (const std::string &dependency : identifiers) {
    const ResourceLocation location = resources_->Locate(dependency);
    if (!location.IsValid() || location.physical_path.empty()) {
      if (error) {
        *error = "Unable to resolve Shader dependency '" + dependency + "'";
      }
      return false;
    }
    snapshot->emplace(dependency,
                      FingerprintShaderFile(location.physical_path));
  }
  if (error) {
    error->clear();
  }
  return true;
}

RenderAssetManager::ShaderFileFingerprint
RenderAssetManager::FingerprintShaderFile(
    const std::filesystem::path &path) const {
  ShaderFileFingerprint fingerprint;
  std::error_code filesystem_error;
  fingerprint.exists = std::filesystem::is_regular_file(path, filesystem_error);
  if (!fingerprint.exists || filesystem_error) {
    return fingerprint;
  }
  fingerprint.size = std::filesystem::file_size(path, filesystem_error);
  if (filesystem_error) {
    fingerprint.size = 0;
    filesystem_error.clear();
  }
  const auto write_time =
      std::filesystem::last_write_time(path, filesystem_error);
  if (!filesystem_error) {
    fingerprint.write_time =
        static_cast<int64_t>(write_time.time_since_epoch().count());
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

void RenderAssetManager::TrackShaderAsset(const ShaderAssetLoadResult &loaded,
                                          ShaderHandle handle) {
  ShaderDependencySnapshot snapshot;
  std::string error;
  if (!CaptureShaderDependencySnapshot(loaded.identifier, loaded.desc,
                                       &snapshot, &error)) {
    LOG_WARN("Unable to track Shader '{}' for hot reload: {}",
             loaded.identifier, error);
    shader_asset_records_.erase(loaded.identifier);
    return;
  }
  ShaderAssetRecord &record = shader_asset_records_[loaded.identifier];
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

  for (auto &[identifier, record] : shader_asset_records_) {
    ShaderDependencySnapshot current;
    for (const auto &[dependency, previous] : record.committed_snapshot) {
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

std::optional<ShaderReloadStatus> RenderAssetManager::GetShaderReloadStatus(
    const std::string &resource_identifier) const {
  if (!resources_ || !renderer_) {
    return std::nullopt;
  }
  std::string canonical_identifier = resource_identifier;
  const ResourceLocation location = resources_->Locate(resource_identifier);
  if (location.IsValid()) {
    canonical_identifier =
        location.scheme + "://" + GenericPathToUtf8(location.relative_path);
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
  status.dependencies.reserve(found->second.committed_snapshot.size());
  for (const auto &[dependency, fingerprint] :
       found->second.committed_snapshot) {
    status.dependencies.push_back(dependency);
  }
  std::sort(status.dependencies.begin(), status.dependencies.end());
  return status;
}

MaterialHandle
RenderAssetManager::CreateMaterialHandle(ShaderHandle shader,
                                         const std::string &name) {
  Material material;
  if (shader == INVALID_SHADER) {
    return INVALID_MATERIAL;
  }

  material.SetName(name);
  material.SetShader(shader);
  material.SetShaderVersion(renderer_ ? renderer_->GetShaderVersion(shader)
                                      : 0);
  const ShaderDesc *shader_desc =
      renderer_ ? renderer_->GetShaderDesc(shader) : nullptr;
  if (!shader_desc) {
    return CreateMaterialHandle(material);
  }
  for (const ShaderPropertyDesc &property : shader_desc->properties) {
    if (const auto *float_value =
            std::get_if<float>(&property.default_value)) {
      material.SetFloatDynamic(property.name, *float_value);
    } else if (const auto *int_value =
                   std::get_if<int32_t>(&property.default_value)) {
      material.SetIntDynamic(property.name, *int_value);
    } else if (const auto *vector2_value =
                   std::get_if<Vec2>(&property.default_value)) {
      material.SetVector2Dynamic(property.name, *vector2_value);
    } else if (const auto *vector3_value =
                   std::get_if<Vec3>(&property.default_value)) {
      material.SetVector3Dynamic(property.name, *vector3_value);
    } else if (const auto *vector4_value =
                   std::get_if<Vec4>(&property.default_value)) {
      material.SetVector4Dynamic(property.name, *vector4_value);
    } else if (const auto *matrix4_value =
                   std::get_if<Mat4>(&property.default_value)) {
      material.SetMatrix4Dynamic(property.name, *matrix4_value);
    } else if (const auto *texture_path =
                   std::get_if<std::string>(&property.default_value);
               texture_path &&
               texture_path->find("://") != std::string::npos) {
      const TextureHandle texture = LoadTexture(*texture_path);
      if (texture != INVALID_TEXTURE) {
        material.SetTextureDynamic(property.name, texture);
        material.SetTexturePath(property.name, *texture_path);
      }
    }
  }
  return CreateMaterialHandle(material);
}

MaterialHandle
RenderAssetManager::CreateMaterialHandle(const Material &material) {
  return renderer_ ? renderer_->CreateMaterialResource(material)
                   : INVALID_MATERIAL;
}

MaterialHandle
RenderAssetManager::CreateMaterialInstanceHandle(MaterialHandle parent) {
  return CreateMaterialInstanceHandle(MaterialInstance(parent));
}

MaterialHandle RenderAssetManager::CreateMaterialInstanceHandle(
    const MaterialInstance &instance) {
  return renderer_ ? renderer_->CreateMaterialInstanceResource(instance)
                   : INVALID_MATERIAL;
}

TechniqueHandle
RenderAssetManager::LoadComputeTechnique(const std::string &compute_shader,
                                         const std::string &entry_point) {
  if (!renderer_) {
    LOG_ERROR("RenderAssetManager has no renderer");
    return INVALID_TECHNIQUE;
  }

  const std::string key = BuildShaderKey(compute_shader, entry_point);
  auto it = compute_pipelines_.find(key);
  if (it != compute_pipelines_.end()) {
    return it->second;
  }

  const ShaderModuleHandle shader =
      LoadShaderModule(compute_shader, entry_point);
  if (shader == INVALID_SHADER_MODULE) {
    return INVALID_TECHNIQUE;
  }

  const TechniqueHandle handle = renderer_->CreateComputeTechnique(shader);
  if (handle != INVALID_TECHNIQUE) {
    compute_pipelines_[key] = handle;
  }
  return handle;
}

MeshHandle RenderAssetManager::UploadMesh(MeshResourceHandle mesh_handle,
                                          uint32_t submesh_index,
                                          const std::string &cache_key) {
  if (!resources_) {
    LOG_ERROR("RenderAssetManager has no resource manager");
    return INVALID_MESH;
  }
  const Mesh *mesh = resources_->GetMesh(mesh_handle);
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

MeshHandle RenderAssetManager::UploadMesh(const Mesh &mesh,
                                          uint32_t submesh_index,
                                          const std::string &cache_key) {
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

MeshHandle
RenderAssetManager::UploadMeshWithSubmeshes(MeshResourceHandle mesh_handle,
                                            const std::string &cache_key) {
  if (!resources_) {
    LOG_ERROR("RenderAssetManager has no resource manager");
    return INVALID_MESH;
  }
  const Mesh *mesh = resources_->GetMesh(mesh_handle);
  if (!mesh) {
    LOG_ERROR("Cannot upload invalid mesh resource handle {}:{}",
              mesh_handle.id.index, mesh_handle.id.generation);
    return INVALID_MESH;
  }
  const std::string key =
      cache_key.empty()
          ? BuildResourceHandleKey("mesh", mesh_handle.id) + "#all"
          : cache_key;
  return UploadMeshWithSubmeshes(*mesh, key);
}

MeshHandle
RenderAssetManager::UploadMeshWithSubmeshes(const Mesh &mesh,
                                            const std::string &cache_key) {
  std::string key = cache_key;
  if (key.empty()) {
    key = "mesh@" + std::to_string(reinterpret_cast<uintptr_t>(&mesh)) + "#all";
  }

  auto it = meshes_.find(key);
  if (it != meshes_.end()) {
    return it->second;
  }

  return UploadMeshData(mesh.ToMeshDataWithSubmeshes(), key);
}

MeshHandle RenderAssetManager::UploadMeshData(const MeshData &mesh_data,
                                              const std::string &cache_key) {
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

std::string
RenderAssetManager::ValidateCustomMeshData(const MeshData &mesh_data) {
  if (mesh_data.vertices.empty())
    return "custom mesh has no vertices";
  if (mesh_data.indices.empty())
    return "custom triangle mesh has no indices";
  if (mesh_data.indices.size() % 3 != 0)
    return "custom triangle mesh index count must be divisible by 3";
  for (size_t i = 0; i < mesh_data.indices.size(); ++i) {
    if (mesh_data.indices[i] >= mesh_data.vertices.size()) {
      return "custom mesh index " + std::to_string(i) + " is out of range";
    }
  }
  for (size_t i = 0; i < mesh_data.submeshes.size(); ++i) {
    const auto &range = mesh_data.submeshes[i];
    if (range.index_count % 3 != 0 ||
        static_cast<uint64_t>(range.first_index) + range.index_count >
            mesh_data.indices.size()) {
      return "custom mesh submesh " + std::to_string(i) +
             " has an invalid triangle index range";
    }
    if (static_cast<uint64_t>(range.first_vertex) + range.vertex_count >
        mesh_data.vertices.size()) {
      return "custom mesh submesh " + std::to_string(i) +
             " has an invalid vertex range";
    }
  }
  return {};
}

CustomMeshResult
RenderAssetManager::CreateCustomMesh(const MeshData &mesh_data,
                                     const std::string &cache_key) {
  CustomMeshResult result;
  result.error = ValidateCustomMeshData(mesh_data);
  if (!result.error.empty())
    return result;
  result.handle = UploadMeshData(mesh_data, cache_key);
  if (result.handle == INVALID_MESH)
    result.error = "failed to upload custom mesh to the renderer";
  return result;
}

void RenderAssetManager::DestroyMesh(MeshHandle mesh) {
  if (!renderer_ || mesh == INVALID_MESH)
    return;
  for (auto it = meshes_.begin(); it != meshes_.end();) {
    if (it->second == mesh)
      it = meshes_.erase(it);
    else
      ++it;
  }
  renderer_->DestroyMesh(mesh);
}

MeshHandle RenderAssetManager::FindMesh(const std::string &cache_key) const {
  if (cache_key.empty()) {
    return INVALID_MESH;
  }
  auto it = meshes_.find(cache_key);
  return it != meshes_.end() ? it->second : INVALID_MESH;
}

MeshHandle RenderAssetManager::LoadMesh(const std::string &path,
                                        uint32_t submesh_index) {
  if (!resources_) {
    LOG_ERROR("RenderAssetManager has no resource manager");
    return INVALID_MESH;
  }

  const std::string key =
      "file:" + PathToUtf8(resources_->ResolvePhysicalPath(path)) + "#" +
      std::to_string(submesh_index);
  auto it = meshes_.find(key);
  if (it != meshes_.end()) {
    return it->second;
  }

  const MeshResourceHandle mesh_handle = resources_->LoadMesh(path);
  return UploadMesh(mesh_handle, submesh_index, key);
}

MeshHandle RenderAssetManager::CreateProceduralMesh(PrimitiveMeshType type) {
  if (!resources_) {
    LOG_ERROR("RenderAssetManager has no resource manager");
    return INVALID_MESH;
  }

  const std::string key = "procedural:" + std::string(ToString(type));
  auto it = meshes_.find(key);
  if (it != meshes_.end()) {
    return it->second;
  }

  const MeshResourceHandle mesh_handle = resources_->CreateProceduralMesh(type);
  return UploadMesh(mesh_handle, 0, key);
}

MeshHandle RenderAssetManager::CreateProceduralMesh(std::string_view name) {
  const auto type = ParsePrimitiveMeshType(name);
  if (!type) {
    LOG_WARN("Unknown procedural mesh type: {}", name);
    return INVALID_MESH;
  }
  return CreateProceduralMesh(*type);
}

TextureHandle
RenderAssetManager::RegisterTexture(TextureResourceHandle texture_handle,
                                    const std::string &cache_key) {
  if (!resources_) {
    LOG_ERROR("RenderAssetManager has no resource manager");
    return INVALID_TEXTURE;
  }
  Texture *texture = resources_->GetTexture(texture_handle);
  if (!texture) {
    LOG_ERROR("Cannot register invalid texture resource handle {}:{}",
              texture_handle.id.index, texture_handle.id.generation);
    return INVALID_TEXTURE;
  }
  const std::string key =
      cache_key.empty() ? BuildResourceHandleKey("texture", texture_handle.id)
                        : cache_key;
  return RegisterTexture(*texture, key);
}

TextureHandle
RenderAssetManager::RegisterTexture(Texture &texture,
                                    const std::string &cache_key) {
  if (!renderer_) {
    LOG_ERROR("RenderAssetManager has no renderer");
    return INVALID_TEXTURE;
  }

  const std::string identity_key =
      "texture@" + std::to_string(reinterpret_cast<uintptr_t>(&texture));
  const std::string key = cache_key.empty() ? identity_key : cache_key;
  auto it = textures_.find(key);
  if (it != textures_.end()) {
    return it->second;
  }
  const auto identity = textures_.find(identity_key);
  if (identity != textures_.end()) {
    textures_[key] = identity->second;
    return identity->second;
  }

  const TextureHandle handle = renderer_->AdoptTexture(
      std::move(texture.rhi_texture_), std::move(texture.rhi_sampler_));
  if (handle != INVALID_TEXTURE) {
    textures_[identity_key] = handle;
    textures_[key] = handle;
  }
  return handle;
}

TextureHandle RenderAssetManager::LoadTexture(const std::string &path) {
  return LoadTexture(path, TextureMipSemantic::Srgb);
}

TextureHandle RenderAssetManager::LoadTexture(const std::string &path,
                                              bool srgb) {
  return LoadTexture(path, srgb ? TextureMipSemantic::Srgb
                                : TextureMipSemantic::Linear);
}

TextureHandle RenderAssetManager::LoadTexture(
    const std::string &path, TextureMipSemantic semantic) {
  if (!resources_) {
    LOG_ERROR("RenderAssetManager has no resource manager");
    return INVALID_TEXTURE;
  }

  const std::string key = "file:" + ResourceManager::BuildTextureCacheKey(
      PathToUtf8(resources_->ResolvePhysicalPath(path)), semantic);
  auto it = textures_.find(key);
  if (it != textures_.end()) {
    return it->second;
  }

  const TextureResourceHandle texture_handle =
      resources_->LoadTexture(path, semantic);
  return RegisterTexture(texture_handle, key);
}

EnvironmentTextureHandles
RenderAssetManager::LoadEnvironmentMap(const std::string &path,
                                       uint32_t cube_face_size) {
  if (!resources_) {
    LOG_ERROR("RenderAssetManager has no resource manager");
    return {};
  }

  const std::string key =
      "env:" + PathToUtf8(resources_->ResolvePhysicalPath(path)) + "#" +
      std::to_string(cube_face_size);
  auto it = environments_.find(key);
  if (it != environments_.end()) {
    return it->second;
  }

  const EnvironmentMapResourceHandle environment_handle =
      resources_->LoadEnvironmentMap(path, cube_face_size);
  EnvironmentMap *environment =
      resources_->GetEnvironmentMap(environment_handle);
  if (!environment) {
    return {};
  }

  EnvironmentTextureHandles handles;
  Texture *skybox = environment->GetSkybox();
  Texture *irradiance = environment->GetIrradiance();
  Texture *prefiltered = environment->GetPrefiltered();
  Texture *brdf_lut = environment->GetBRDFLUT();

  handles.skybox =
      skybox ? RegisterTexture(*skybox, key + ":skybox") : INVALID_TEXTURE;
  handles.irradiance = irradiance
                           ? RegisterTexture(*irradiance, key + ":irradiance")
                           : INVALID_TEXTURE;
  handles.prefiltered =
      prefiltered ? RegisterTexture(*prefiltered, key + ":prefiltered")
                  : INVALID_TEXTURE;
  handles.brdf_lut = brdf_lut ? RegisterTexture(*brdf_lut, key + ":brdf_lut")
                              : INVALID_TEXTURE;
  if (handles.IsValid()) {
    environments_[key] = handles;
  }
  return handles;
}

ModelInstantiationResult
RenderAssetManager::InstantiateModel(Scene *scene,
                                     ModelResourceHandle model_handle,
                                     const ModelInstantiationOptions &desc) {
  ModelInstantiationResult instance;
  instance.scene_ = scene;
  if (!resources_) {
    LOG_ERROR("Cannot instantiate model without ResourceManager");
    return instance;
  }
  const ModelResource *model = resources_->GetModel(model_handle);
  if (!model) {
    LOG_ERROR("Cannot instantiate model from invalid resource "
              "handle {}:{}",
              model_handle.id.index, model_handle.id.generation);
    return instance;
  }
  return InstantiateModelResource(scene, *model, desc);
}

bool RenderAssetManager::AttachModelMesh(
    SceneNode *node, const ModelResource &model, uint32_t mesh_index,
    const ModelInstantiationOptions &desc,
    const std::string &mesh_cache_prefix,
    const std::unordered_map<std::string, TextureHandle> &texture_handles) {
  if (!node || mesh_index >= model.GetMeshes().size()) {
    return false;
  }
  const Mesh &mesh = model.GetMeshes()[mesh_index];
  const std::string mesh_key = "model:" + mesh_cache_prefix + ":" +
                               std::to_string(mesh_index) + ":all";
  const MeshHandle mesh_handle = UploadMeshWithSubmeshes(mesh, mesh_key);
  if (mesh_handle == INVALID_MESH) {
    return false;
  }
  auto *renderer = node->AddComponent<MeshRenderer>();
  renderer->SetMesh(mesh_handle);
  renderer->SetSubmeshCount(mesh.GetSubMeshCount());
  for (uint32_t submesh_index = 0; submesh_index < mesh.GetSubMeshCount();
       ++submesh_index) {
    const SubMesh &submesh = mesh.GetSubMeshes()[submesh_index];
    const bool has_source_material =
        submesh.material_index >= 0 &&
        submesh.material_index <
            static_cast<int>(model.GetMaterials().size());
    const std::string material_key =
        "model-material:" + model.GetPath() + ":shader=" +
        std::to_string(desc.shader.ToPacked()) + ":source=" +
        std::to_string(has_source_material ? submesh.material_index : -1) +
        ":textures=" + (desc.bind_material_textures ? "1" : "0");
    MaterialHandle material_handle = INVALID_MATERIAL;
    const auto cached_material = model_materials_.find(material_key);
    if (cached_material != model_materials_.end()) {
      material_handle = cached_material->second;
    } else {
      Material material;
      material.SetShader(desc.shader);
      if (has_source_material) {
        material = model.GetMaterials()[submesh.material_index];
        material.SetShader(desc.shader);
        if (desc.bind_material_textures) {
          BindMaterialTexturePaths(&material, texture_handles);
        }
      } else {
        SetDefaultPBRMaterialValues(&material);
      }
      material_handle = CreateMaterialHandle(material);
      if (material_handle == INVALID_MATERIAL) {
        return false;
      }
      model_materials_[material_key] = material_handle;
    }
    renderer->SetSubmeshIndex(submesh_index, submesh_index);
    renderer->SetSubmeshMaterialHandle(submesh_index, material_handle);
  }
  return true;
}

ModelInstantiationResult RenderAssetManager::InstantiateModelResource(
    Scene *scene, const ModelResource &model,
    const ModelInstantiationOptions &desc) {
  ModelInstantiationResult instance;
  instance.scene_ = scene;
  if (!scene || !model.IsLoaded() || desc.shader == INVALID_SHADER) {
    LOG_ERROR("Cannot instantiate model: missing scene, model, or Shader");
    return instance;
  }

  SceneNode *model_root = scene->CreateNodeForSetup(
      PathToUtf8(PathFromUtf8(model.GetPath()).stem()));
  if (!model_root) {
    LOG_ERROR("Cannot create model root node for '{}'", model.GetPath());
    return instance;
  }
  instance.root_ = model_root->GetHandle();
  const auto rollback = [&]() -> ModelInstantiationResult {
    scene->RemoveNode(instance.root_);
    return {};
  };

  std::unordered_map<std::string, TextureHandle> texture_handles;
  if (desc.bind_material_textures) {
    for (TextureResourceHandle texture_resource : model.GetTextures()) {
      const Texture *texture = resources_->GetTexture(texture_resource);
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
      desc.mesh_cache_prefix.empty() ? model.GetPath() : desc.mesh_cache_prefix;


  const auto &model_nodes = model.GetNodes();
  std::vector<SceneNode *> scene_nodes(model_nodes.size(), nullptr);
  bool has_renderable = false;
  for (size_t node_index = 0; node_index < model_nodes.size(); ++node_index) {
    const ModelNodeData &source = model_nodes[node_index];
    const std::string name = source.name.empty()
                                 ? "node_" + std::to_string(node_index)
                                 : source.name;
    SceneNode *node = scene->CreateNodeForSetup(name);
    // A newly created node is a scene root until it is attached. Adopt it
    // before validating the transform so rollback owns it on every failure.
    model_root->AddChild(node);
    const Mat4 local = source.transform.ToMatrix();
    if (!node || !node->GetTransform().SetLocalMatrix(local)) {
      LOG_ERROR("Failed to create model node '{}'", name);
      return rollback();
    }
    scene_nodes[node_index] = node;
    instance.nodes_.push_back({node->GetHandle(), local});
    if (source.mesh_index >= 0) {
      if (!AttachModelMesh(node, model,
                          static_cast<uint32_t>(source.mesh_index), desc,
                          mesh_cache_prefix, texture_handles)) {
        LOG_ERROR("Failed to instantiate mesh {} for model node '{}'",
                  source.mesh_index, name);
        return rollback();
      }
      has_renderable = true;
    }
  }

  for (size_t node_index = 0; node_index < model_nodes.size(); ++node_index) {
    SceneNode *node = scene_nodes[node_index];
    const int32_t parent_index = model_nodes[node_index].parent_index;
    if (parent_index >= 0 &&
        parent_index < static_cast<int32_t>(scene_nodes.size())) {
      scene_nodes[static_cast<size_t>(parent_index)]->AddChild(node);
    }
  }

  if (model_nodes.empty()) {
    for (uint32_t mesh_index = 0; mesh_index < model.GetMeshes().size();
         ++mesh_index) {
      SceneNode *node =
          scene->CreateNodeForSetup("mesh_" + std::to_string(mesh_index));
      model_root->AddChild(node);
      if (!node || !AttachModelMesh(node, model, mesh_index, desc,
                          mesh_cache_prefix, texture_handles)) {
        return rollback();
      }
      has_renderable = true;
      instance.nodes_.push_back({node->GetHandle(), Mat4(1.0f)});
    }
  }

  if (!has_renderable) {
    return rollback();
  }

  return instance;
}

ModelInstantiationResult
RenderAssetManager::InstantiateModel(Scene *scene, ModelResourceHandle model,
                                     ShaderHandle shader,
                                     const std::string &mesh_cache_prefix) {
  ModelInstantiationOptions desc;
  desc.shader = shader;
  desc.mesh_cache_prefix = mesh_cache_prefix;
  return InstantiateModel(scene, model, desc);
}

GaussianHandle RenderAssetManager::LoadGaussianAsset(const std::string &identifier,
    const GaussianImportSettings &settings, std::string *error) {
  if (error) error->clear();
  if (!resources_ || !renderer_) {
    if (error) *error = "Gaussian loading requires resources and renderer";
    return {};
  }
  const auto location = resources_->Locate(identifier);
  if (!location.IsValid()) {
    if (error) *error = ResourceLocator::Describe(location);
    return {};
  }
  const std::string key = PathToUtf8(location.physical_path) + "#" + GaussianImportKey(settings);
  if (auto it = gaussians_.find(key); it != gaussians_.end()) return it->second;
  auto prepared = resources_->PrepareGaussianAsset(identifier, settings);
  if (!prepared) { if (error) *error = prepared.error; return {}; }
  auto handle = renderer_->CreateGaussianAsset(prepared.data);
  if (!handle.IsValid()) { if (error) *error = "Gaussian GPU upload failed: " + identifier; return {}; }
  gaussians_.emplace(key, handle);
  return handle;
}

void RenderAssetManager::ReleaseGaussianAndMaterialResources() {
  for (const auto &[key, handle] : gaussians_) {
    renderer_->DestroyGaussianAsset(handle);
  }

  std::unordered_set<MaterialHandle> materials;
  for (const auto &[key, handle] : model_materials_) {
    if (handle != INVALID_MATERIAL) {
      materials.insert(handle);
    }
  }
  for (MaterialHandle handle : materials) {
    renderer_->DestroyMaterialResource(handle);
  }
}

void RenderAssetManager::ReleaseComputePipelineResources() {
  std::unordered_set<PipelineHandle> techniques;
  for (const auto &[key, handle] : compute_pipelines_) {
    if (handle.IsValid()) {
      techniques.insert(handle.pipeline);
    }
  }
  for (PipelineHandle handle : techniques) {
    renderer_->DestroyPipeline(handle);
  }
}

void RenderAssetManager::ReleaseShaderResources() {
  std::unordered_set<ShaderHandle> material_shaders;
  for (const auto &[key, handle] : material_shaders_) {
    if (handle != INVALID_SHADER) {
      material_shaders.insert(handle);
    }
  }
  for (ShaderHandle handle : material_shaders) {
    renderer_->DestroyShader(handle);
  }

  std::unordered_set<ShaderModuleHandle> shader_modules;
  for (const auto &[key, handle] : shaders_) {
    if (handle != INVALID_SHADER_MODULE) {
      shader_modules.insert(handle);
    }
  }
  for (ShaderModuleHandle handle : shader_modules) {
    renderer_->DestroyShaderModule(handle);
  }
}

void RenderAssetManager::ReleaseGeometryResources() {
  std::unordered_set<MeshHandle> meshes;
  for (const auto &[key, handle] : meshes_) {
    if (handle != INVALID_MESH) {
      meshes.insert(handle);
    }
  }
  for (MeshHandle handle : meshes) {
    renderer_->DestroyMesh(handle);
  }

  std::unordered_set<TextureHandle> textures;
  for (const auto &[key, handle] : textures_) {
    if (handle != INVALID_TEXTURE && handle != BACKBUFFER_TEXTURE) {
      textures.insert(handle);
    }
  }
  for (TextureHandle handle : textures) {
    renderer_->DestroyTexture(handle);
  }
}

void RenderAssetManager::ReleaseRendererOwnedResources() {
  if (!renderer_) {
    return;
  }
  renderer_->WaitIdle();
  ReleaseGaussianAndMaterialResources();
  ReleaseComputePipelineResources();
  ReleaseShaderResources();
  ReleaseGeometryResources();
}

void RenderAssetManager::ClearCaches() {
  ReleaseRendererOwnedResources();

  shaders_.clear();
  gaussians_.clear();
  material_shaders_.clear();
  shader_asset_records_.clear();
  compute_pipelines_.clear();
  meshes_.clear();
  model_materials_.clear();
  textures_.clear();
  environments_.clear();
  last_shader_error_.clear();
  last_shader_hot_reload_poll_ = {};
  if (resources_) {
    resources_->ClearCache();
  }
}

std::string
RenderAssetManager::BuildShaderKey(const std::string &path,
                                   const std::string &entry_point) const {
  return path + "#" + entry_point;
}

} // namespace leisure
