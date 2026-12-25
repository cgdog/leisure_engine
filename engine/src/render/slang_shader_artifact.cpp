#include "render/shader_artifact.h"

#include "core/utf8_path.h"
#include "leisure/core/logger.h"
#include "leisure/core/resource_locator.h"
#include "leisure/render/shader_asset.h"
#include "leisure/rhi/rhi_constants.h"
#include "render/shader_compiler.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <system_error>
#include <unordered_set>

#include <slang/slang-com-ptr.h>
#include <slang/slang.h>

namespace leisure::render_detail {
namespace {

uint32_t ShaderPropertyTypeSize(ShaderPropertyType type) {
  switch (type) {
  case ShaderPropertyType::Float:
  case ShaderPropertyType::Int:
    return 4;
  case ShaderPropertyType::Vector2:
    return 8;
  case ShaderPropertyType::Vector3:
    return 12;
  case ShaderPropertyType::Vector4:
    return 16;
  case ShaderPropertyType::Matrix4:
    return 64;
  default:
    return 0;
  }
}

uint32_t StageFlagsForRHIShaderStage(RHIShaderStage stage) {
  switch (stage) {
  case RHIShaderStage::Vertex:
    return ShaderStage::Vertex;
  case RHIShaderStage::Fragment:
    return ShaderStage::Fragment;
  case RHIShaderStage::Compute:
    return ShaderStage::Compute;
  default:
    return 0;
  }
}

std::string CompiledArtifactPathForSource(const std::string &source_path,
                                          RHIShaderTarget target) {
  auto artifact_path = PathFromUtf8(source_path);
  const char *extension = target == RHIShaderTarget::DXIL ? ".dxil" : ".spv";
  artifact_path.replace_extension(extension);
  return PathToUtf8(artifact_path);
}

struct SlangReflectionSourceSnapshot {
  std::string source;
  std::unordered_map<std::string, uint64_t> file_versions;
  std::string fingerprint;
};

std::string NormalizedReflectionPath(const std::filesystem::path &path) {
  std::error_code error;
  const auto canonical = std::filesystem::weakly_canonical(path, error);
  return GenericPathToUtf8(error ? path.lexically_normal() : canonical);
}

bool ReadReflectionFileVersion(const std::string &file_path,
                               uint64_t *out_version,
                               std::string *out_source = nullptr) {
  std::ifstream file(PathFromUtf8(file_path), std::ios::binary);
  if (!file) {
    return false;
  }
  std::string source((std::istreambuf_iterator<char>(file)),
                      std::istreambuf_iterator<char>());
  if (file.bad()) {
    return false;
  }
  *out_version = shader_artifact_detail::HashString(source);
  if (out_source) {
    *out_source = std::move(source);
  }
  return true;
}

bool ReadSlangReflectionSourceSnapshot(
    const std::string &file_path, SlangReflectionSourceSnapshot *out_snapshot) {
  const auto source_path = PathFromUtf8(file_path);
  const std::string source_key = NormalizedReflectionPath(source_path);
  std::vector<std::string> paths{source_key};
  for (const auto &dependency :
       ShaderCompiler::CollectSourceDependencies(source_path)) {
    paths.push_back(NormalizedReflectionPath(dependency));
  }
  std::sort(paths.begin(), paths.end());
  paths.erase(std::unique(paths.begin(), paths.end()), paths.end());

  SlangReflectionSourceSnapshot snapshot;
  std::ostringstream fingerprint;
  for (const std::string &path : paths) {
    uint64_t version = 0;
    if (!ReadReflectionFileVersion(
            path, &version, path == source_key ? &snapshot.source : nullptr)) {
      LOG_ERROR("Unable to read shader reflection source/dependency: {}", path);
      return false;
    }
    snapshot.file_versions.emplace(path, version);
    fingerprint << path.size() << ':' << path << ':' << version << '|';
  }
  snapshot.fingerprint = std::to_string(
      shader_artifact_detail::HashString(fingerprint.str()));
  *out_snapshot = std::move(snapshot);
  return true;
}

std::string BuildShaderReflectionCacheKey(
    const std::string &file_path, const std::string &entry_point,
    RHIBackend backend, const std::vector<RHIShaderDefine> &defines) {
  std::ostringstream key;
  key << static_cast<uint32_t>(backend) << '|' << file_path << '|'
      << entry_point;
  std::vector<RHIShaderDefine> sorted_defines = defines;
  std::sort(sorted_defines.begin(), sorted_defines.end(),
            [](const auto &a, const auto &b) {
              return a.name < b.name || (a.name == b.name && a.value < b.value);
            });
  for (const auto &define : sorted_defines) {
    key << "|D" << define.name.size() << ':' << define.name << '='
        << define.value.size() << ':' << define.value;
  }

  return key.str();
}

std::string BlobText(slang::IBlob *blob) {
  if (!blob || !blob->getBufferPointer()) {
    return {};
  }
  return std::string(static_cast<const char *>(blob->getBufferPointer()),
                     blob->getBufferSize());
}

slang::IGlobalSession *SharedSlangGlobalSession() {
  struct SharedSession {
    SharedSession() {
      if (SLANG_FAILED(slang::createGlobalSession(session.writeRef()))) {
        session.setNull();
      }
    }

    Slang::ComPtr<slang::IGlobalSession> session;
  };
  static SharedSession shared;
  return shared.session.get();
}

std::string BuildSlangReflectionSessionKey(
    const slang::TargetDesc &target_desc, const std::string &search_path,
    const std::vector<RHIShaderDefine> &defines) {
  std::vector<RHIShaderDefine> canonical_defines = defines;
  std::sort(canonical_defines.begin(), canonical_defines.end(),
            [](const RHIShaderDefine &lhs, const RHIShaderDefine &rhs) {
              return lhs.name == rhs.name ? lhs.value < rhs.value
                                          : lhs.name < rhs.name;
            });
  std::ostringstream key;
  key << static_cast<uint32_t>(target_desc.format) << ':'
      << static_cast<uint32_t>(target_desc.profile) << ':'
      << search_path.size() << ':' << search_path;
  for (const RHIShaderDefine &define : canonical_defines) {
    key << '|' << define.name.size() << ':' << define.name << ':'
        << define.value.size() << ':' << define.value;
  }
  return key.str();
}

Slang::ComPtr<slang::ISession> SharedSlangReflectionSession(
    slang::IGlobalSession *global_session,
    const slang::TargetDesc &target_desc, const std::string &search_path,
    const std::vector<RHIShaderDefine> &defines,
    const SlangReflectionSourceSnapshot &snapshot) {
  struct CachedSession {
    Slang::ComPtr<slang::ISession> session;
    std::unordered_map<std::string, uint64_t> file_versions;
  };
  static std::mutex cache_mutex;
  static std::unordered_map<std::string, CachedSession> cache;
  const std::string key =
      BuildSlangReflectionSessionKey(target_desc, search_path, defines);
  std::lock_guard<std::mutex> lock(cache_mutex);
  auto &cached = cache[key];
  if (cached.session) {
    for (const auto &[path, version] : cached.file_versions) {
      uint64_t current = 0;
      const auto found = snapshot.file_versions.find(path);
      const bool readable = found != snapshot.file_versions.end()
          ? (current = found->second, true)
          : ReadReflectionFileVersion(path, &current);
      if (!readable || current != version) {
        // Slang retains parsed files/includes by physical path. A new module
        // name cannot refresh those entries; replace this compatible session
        // instead of accumulating a new session key for every hot edit.
        cached.session.setNull();
        cached.file_versions.clear();
        break;
      }
    }
  }
  if (cached.session) {
    cached.file_versions.insert(snapshot.file_versions.begin(),
                                snapshot.file_versions.end());
    return cached.session;
  }

  const char *search_paths[] = {search_path.c_str()};
  std::vector<slang::PreprocessorMacroDesc> macros;
  macros.reserve(defines.size());
  for (const RHIShaderDefine &define : defines) {
    macros.push_back({define.name.c_str(), define.value.c_str()});
  }
  slang::SessionDesc session_desc{};
  session_desc.defaultMatrixLayoutMode = SLANG_MATRIX_LAYOUT_COLUMN_MAJOR;
  session_desc.targets = &target_desc;
  session_desc.targetCount = 1;
  session_desc.searchPaths = search_paths;
  session_desc.searchPathCount = 1;
  session_desc.preprocessorMacros = macros.data();
  session_desc.preprocessorMacroCount = static_cast<SlangInt>(macros.size());

  Slang::ComPtr<slang::ISession> session;
  if (!global_session ||
      SLANG_FAILED(
          global_session->createSession(session_desc, session.writeRef())) ||
      !session) {
    return {};
  }
  cached.session = session;
  cached.file_versions = snapshot.file_versions;
  return session;
}

std::string BuildSlangReflectionModuleName(
    const std::string &file_path,
    const SlangReflectionSourceSnapshot &snapshot) {
  // Entry points share one source module; only their reflected layouts differ.
  const uint64_t hash = shader_artifact_detail::HashString(
      file_path + '|' + snapshot.fingerprint);
  return "leisure_reflection_" + std::to_string(hash);
}

std::mutex &SlangReflectionUseMutex() {
  static std::mutex mutex;
  return mutex;
}

ShaderPropertyType ToShaderPropertyType(slang::TypeReflection *type) {
  if (!type) {
    return ShaderPropertyType::Unknown;
  }
  switch (type->getKind()) {
  case slang::TypeReflection::Kind::Scalar:
    return type->getScalarType() == slang::TypeReflection::Int32
               ? ShaderPropertyType::Int
               : ShaderPropertyType::Float;
  case slang::TypeReflection::Kind::Vector:
    if (type->getScalarType() == slang::TypeReflection::Int32) {
      return ShaderPropertyType::Unknown;
    }
    switch (type->getColumnCount()) {
    case 2:
      return ShaderPropertyType::Vector2;
    case 3:
      return ShaderPropertyType::Vector3;
    case 4:
      return ShaderPropertyType::Vector4;
    default:
      return ShaderPropertyType::Unknown;
    }
  case slang::TypeReflection::Kind::Matrix:
    if (type->getRowCount() == 4 && type->getColumnCount() == 4) {
      return ShaderPropertyType::Matrix4;
    }
    return ShaderPropertyType::Unknown;
  default:
    return ShaderPropertyType::Unknown;
  }
}

void ReflectSlangPushConstantFields(slang::VariableLayoutReflection *param,
                                    ShaderLayout *layout) {
  if (!param || !layout) {
    return;
  }

  auto *type_layout = param->getTypeLayout();
  if (!type_layout) {
    return;
  }
  if (type_layout->getFieldCount() == 0 &&
      type_layout->getElementTypeLayout()) {
    type_layout = type_layout->getElementTypeLayout();
  }

  const auto field_count = type_layout->getFieldCount();
  for (unsigned i = 0; i < field_count; ++i) {
    auto *field = type_layout->getFieldByIndex(i);
    if (!field || !field->getName()) {
      continue;
    }

    ShaderProperty property;
    property.name = field->getName();
    property.id = ParameterId::FromName(property.name);
    property.type = ToShaderPropertyType(field->getType());
    property.offset = static_cast<uint32_t>(
        field->getOffset(slang::ParameterCategory::Uniform));
    auto *field_type_layout = field->getTypeLayout();
    if (field_type_layout) {
      property.size = static_cast<uint32_t>(
          field_type_layout->getSize(slang::ParameterCategory::Uniform));
    }
    if (property.size == 0) {
      property.size = ShaderPropertyTypeSize(property.type);
    }
    if (property.size == 0) {
      continue;
    }

    layout->push_constant_properties.push_back(property);
    layout->push_constant_size =
        std::max(layout->push_constant_size, property.offset + property.size);
  }

  if (layout->push_constant_size > 0) {
    layout->push_constant_size = (layout->push_constant_size + 15u) & ~15u;
  }
}

bool IsTextureResource(slang::TypeReflection *type) {
  if (!type || type->getKind() != slang::TypeReflection::Kind::Resource) {
    return false;
  }

  const auto shape = static_cast<SlangResourceShape>(
      type->getResourceShape() & SLANG_RESOURCE_BASE_SHAPE_MASK);
  return shape == SLANG_TEXTURE_1D || shape == SLANG_TEXTURE_2D ||
         shape == SLANG_TEXTURE_3D || shape == SLANG_TEXTURE_CUBE;
}

ShaderTextureDimension GetTextureDimension(slang::TypeReflection *type) {
  if (!type || type->getKind() != slang::TypeReflection::Kind::Resource) {
    return ShaderTextureDimension::Unknown;
  }
  const auto shape = static_cast<SlangResourceShape>(
      type->getResourceShape() & SLANG_RESOURCE_BASE_SHAPE_MASK);
  if (shape == SLANG_TEXTURE_CUBE) {
    return ShaderTextureDimension::TextureCube;
  }
  if (shape == SLANG_TEXTURE_2D) {
    return (type->getResourceShape() & SLANG_TEXTURE_ARRAY_FLAG)
               ? ShaderTextureDimension::Texture2DArray
               : ShaderTextureDimension::Texture2D;
  }
  return ShaderTextureDimension::Unknown;
}

bool IsWritableResource(slang::TypeReflection *type) {
  if (!type || type->getKind() != slang::TypeReflection::Kind::Resource) {
    return false;
  }

  const SlangResourceAccess access = type->getResourceAccess();
  return access == SLANG_RESOURCE_ACCESS_READ_WRITE ||
         access == SLANG_RESOURCE_ACCESS_RASTER_ORDERED ||
         access == SLANG_RESOURCE_ACCESS_APPEND ||
         access == SLANG_RESOURCE_ACCESS_CONSUME ||
         access == SLANG_RESOURCE_ACCESS_WRITE;
}

bool HasParameterCategory(slang::VariableLayoutReflection *parameter,
                          slang::ParameterCategory expected) {
  if (!parameter) {
    return false;
  }
  for (unsigned index = 0; index < parameter->getCategoryCount(); ++index) {
    if (parameter->getCategoryByIndex(index) == expected) {
      return true;
    }
  }
  return false;
}

bool ToRHIShaderStage(SlangStage stage, RHIShaderStage *out_stage) {
  if (!out_stage) {
    return false;
  }
  switch (stage) {
  case SLANG_STAGE_VERTEX:
    *out_stage = RHIShaderStage::Vertex;
    return true;
  case SLANG_STAGE_FRAGMENT:
    *out_stage = RHIShaderStage::Fragment;
    return true;
  case SLANG_STAGE_COMPUTE:
    *out_stage = RHIShaderStage::Compute;
    return true;
  default:
    return false;
  }
}

std::unordered_set<std::string>
CollectSlangPushConstantNames(const std::string &file_path,
                              const std::string &entry_point,
                              const SlangReflectionSourceSnapshot &snapshot,
                              const std::vector<RHIShaderDefine> &defines) {
  std::unordered_set<std::string> names;

  slang::IGlobalSession *global_session = SharedSlangGlobalSession();
  if (!global_session) {
    return names;
  }

  slang::TargetDesc target_desc{};
  target_desc.format = SLANG_SPIRV;
  target_desc.profile = global_session->findProfile("spirv_1_5");

  const auto shader_path = PathFromUtf8(file_path);
  const std::string search_path = PathToUtf8(shader_path.parent_path());
  Slang::ComPtr<slang::ISession> session = SharedSlangReflectionSession(
      global_session, target_desc, search_path, defines, snapshot);
  if (!session) {
    return names;
  }

  Slang::ComPtr<slang::IBlob> diagnostics;
  const std::string module_name =
      BuildSlangReflectionModuleName(file_path, snapshot);
  slang::IModule *module = session->loadModuleFromSourceString(
      module_name.c_str(), file_path.c_str(), snapshot.source.c_str(),
      diagnostics.writeRef());
  if (!module) {
    return names;
  }

  Slang::ComPtr<slang::IEntryPoint> entry;
  if (SLANG_FAILED(module->findEntryPointByName(entry_point.c_str(),
                                                entry.writeRef())) ||
      !entry) {
    return names;
  }

  slang::IComponentType *components[] = {module, entry.get()};
  Slang::ComPtr<slang::IComponentType> composite;
  diagnostics.setNull();
  if (SLANG_FAILED(session->createCompositeComponentType(
          components, 2, composite.writeRef(), diagnostics.writeRef())) ||
      !composite) {
    return names;
  }

  Slang::ComPtr<slang::IComponentType> linked;
  diagnostics.setNull();
  if (SLANG_FAILED(
          composite->link(linked.writeRef(), diagnostics.writeRef())) ||
      !linked) {
    return names;
  }

  diagnostics.setNull();
  slang::ProgramLayout *program_layout =
      linked->getLayout(0, diagnostics.writeRef());
  if (!program_layout) {
    return names;
  }

  const unsigned parameter_count = program_layout->getParameterCount();
  for (unsigned i = 0; i < parameter_count; ++i) {
    auto *param = program_layout->getParameterByIndex(i);
    if (param && param->getName() &&
        param->getCategory() == slang::ParameterCategory::PushConstantBuffer) {
      names.insert(param->getName());
    }
  }

  return names;
}

// Accumulates the push-constant and descriptor layout for one shader stage.
// Each helper owns one Slang parameter category so the parameter loop below
// stays short enough to read.
struct ShaderLayoutReflector {
  RHIBackend backend;
  RHIShaderStage stage;
  uint32_t stage_flags;
  const std::unordered_set<std::string> &push_constant_names;
  ShaderLayout layout;
  std::unordered_set<uint64_t> descriptor_keys;
  std::unordered_map<uint32_t, std::vector<size_t>> unpaired_textures_by_set;

  static uint64_t DescriptorKey(const ShaderDescriptorBinding &descriptor) {
    return (static_cast<uint64_t>(descriptor.set) << 32) |
           (static_cast<uint64_t>(descriptor.descriptor_type) << 24) |
           descriptor.binding;
  }

  bool ReflectPushConstant(slang::VariableLayoutReflection *param) {
    const bool has_constant_buffer = HasParameterCategory(
        param, slang::ParameterCategory::ConstantBuffer);
    const bool is_push_constant =
        HasParameterCategory(param,
                             slang::ParameterCategory::PushConstantBuffer) ||
        (has_constant_buffer &&
         push_constant_names.find(param->getName()) !=
             push_constant_names.end());
    if (!is_push_constant) return false;

    const uint32_t binding = param->getBindingIndex();
    if (stage == RHIShaderStage::Vertex) {
      layout.vertex_push_constant_binding = binding;
    } else if (stage == RHIShaderStage::Fragment) {
      layout.fragment_push_constant_binding = binding;
    } else if (stage == RHIShaderStage::Compute) {
      layout.compute_push_constant_binding = binding;
    }
    ReflectSlangPushConstantFields(param, &layout);
    return true;
  }

  bool PairSamplerWithTexture(slang::VariableLayoutReflection *param,
                              bool has_sampler_state,
                              bool has_descriptor_slot) {
    auto *param_type = param->getType();
    if ((!has_sampler_state && !has_descriptor_slot) || !param_type ||
        param_type->getKind() != slang::TypeReflection::Kind::SamplerState) {
      return false;
    }
    const uint32_t set = static_cast<uint32_t>(
        has_sampler_state
            ? param->getBindingSpace(slang::ParameterCategory::SamplerState)
            : param->getBindingSpace(slang::ParameterCategory::RegisterSpace));
    const auto pending = unpaired_textures_by_set.find(set);
    if (pending != unpaired_textures_by_set.end() &&
        !pending->second.empty()) {
      const size_t texture_index = pending->second.front();
      pending->second.erase(pending->second.begin());
      layout.descriptor_bindings[texture_index].sampler_binding =
          static_cast<uint32_t>(
              has_sampler_state
                  ? param->getOffset(slang::ParameterCategory::SamplerState)
                  : param->getBindingIndex());
    }
    return true;
  }

  void AddDescriptor(ShaderDescriptorBinding descriptor) {
    if (!descriptor_keys.insert(DescriptorKey(descriptor)).second) return;
    layout.descriptor_bindings.push_back(std::move(descriptor));
    // A sampler parameter later in the reflection order binds to the first
    // combined image/sampler in its register space that has no sampler yet.
    if (layout.descriptor_bindings.back().descriptor_type ==
            RHIDescriptorType::CombinedImageSampler &&
        layout.descriptor_bindings.back().sampler_binding == UINT32_MAX) {
      unpaired_textures_by_set[layout.descriptor_bindings.back().set].push_back(
          layout.descriptor_bindings.size() - 1);
    }
  }

  void ReflectDescriptor(slang::VariableLayoutReflection *param,
                         bool has_shader_resource, bool has_sampler_state,
                         bool has_descriptor_slot, bool has_unordered_access,
                         bool has_constant_buffer) {
    const auto category = param->getCategory();
    auto *param_type = param->getType();
    ShaderDescriptorBinding descriptor;
    descriptor.name = param->getName();
    descriptor.id = ParameterId::FromName(descriptor.name);
    const bool is_metal_buffer =
        backend == RHIBackend::Metal && param_type &&
        !IsTextureResource(param_type) &&
        (has_shader_resource || has_descriptor_slot || has_unordered_access ||
         has_constant_buffer);
    if (is_metal_buffer) {
      // Metal MSL uses one native buffer namespace for all buffer resources.
      descriptor.binding = static_cast<uint32_t>(
          param->getOffset(slang::ParameterCategory::ConstantBuffer));
      descriptor.set = static_cast<uint32_t>(
          param->getBindingSpace(slang::ParameterCategory::ConstantBuffer));
    } else if (has_shader_resource) {
      descriptor.binding = static_cast<uint32_t>(
          param->getOffset(slang::ParameterCategory::ShaderResource));
      descriptor.set = static_cast<uint32_t>(
          param->getBindingSpace(slang::ParameterCategory::ShaderResource));
    } else {
      descriptor.binding = static_cast<uint32_t>(param->getBindingIndex());
      descriptor.set = static_cast<uint32_t>(
          param->getBindingSpace(slang::ParameterCategory::RegisterSpace));
    }
    descriptor.descriptor_count = 1;
    descriptor.stage_flags = stage_flags;

    if (has_descriptor_slot && param_type &&
        param_type->getKind() == slang::TypeReflection::Kind::ConstantBuffer) {
      descriptor.descriptor_type = RHIDescriptorType::UniformBuffer;
    } else if (has_unordered_access) {
      descriptor.descriptor_type = RHIDescriptorType::ReadWriteStorageBuffer;
    } else if (has_shader_resource || has_descriptor_slot) {
      if (IsWritableResource(param_type)) {
        descriptor.descriptor_type = RHIDescriptorType::ReadWriteStorageBuffer;
      } else if (IsTextureResource(param_type)) {
        descriptor.descriptor_type = RHIDescriptorType::CombinedImageSampler;
      } else {
        descriptor.descriptor_type = RHIDescriptorType::ReadOnlyStorageBuffer;
      }
      if (descriptor.descriptor_type !=
          RHIDescriptorType::CombinedImageSampler) {
        AddDescriptor(std::move(descriptor));
        return;
      }

      descriptor.texture_dimension = GetTextureDimension(param_type);
      auto *sample = param_type->getResourceResultType();
      descriptor.unfilterable_float =
          sample && sample->getKind() == slang::TypeReflection::Kind::Scalar &&
          sample->getScalarType() == slang::TypeReflection::Float32;
      if (has_sampler_state) {
        descriptor.sampler_binding = static_cast<uint32_t>(
            param->getOffset(slang::ParameterCategory::SamplerState));
      }
    } else if (category == slang::ParameterCategory::ConstantBuffer) {
      descriptor.descriptor_type = RHIDescriptorType::UniformBuffer;
    } else if (category == slang::ParameterCategory::UnorderedAccess) {
      // Slang reports RWStructuredBuffer and other UAV declarations through
      // UnorderedAccess on DXIL. Treating this category as an SRV produces a
      // D3D12 root signature without the shader's required u# range.
      descriptor.descriptor_type = RHIDescriptorType::ReadWriteStorageBuffer;
    } else {
      return;
    }
    AddDescriptor(std::move(descriptor));
  }
};

bool ReflectShaderModuleLayoutWithSlang(
    const std::string &file_path, const std::string &entry_point,
    RHIBackend backend, ShaderLayout *out_layout, RHIShaderStage *out_stage,
    const std::vector<RHIShaderDefine> &defines,
    const SlangReflectionSourceSnapshot &snapshot) {
  if (!out_layout || !out_stage) {
    return false;
  }

  // Session lookup, invalidation and all Slang use share this lock. No caller
  // may concurrently load another module into the same cached session.
  std::lock_guard<std::mutex> reflection_lock(SlangReflectionUseMutex());

  slang::IGlobalSession *global_session = SharedSlangGlobalSession();
  if (!global_session) {
    LOG_ERROR("Failed to create Slang global session");
    return false;
  }

  slang::TargetDesc target_desc{};
  std::unordered_set<std::string> push_constant_names;
  if (backend == RHIBackend::Metal) {
    target_desc.format = SLANG_METAL;
    push_constant_names =
        CollectSlangPushConstantNames(file_path, entry_point, snapshot, defines);
  } else if (backend == RHIBackend::D3D12) {
    target_desc.format = SLANG_DXIL;
    target_desc.profile = global_session->findProfile("sm_6_0");
    push_constant_names =
        CollectSlangPushConstantNames(file_path, entry_point, snapshot, defines);
  } else {
    target_desc.format = SLANG_SPIRV;
    target_desc.profile = global_session->findProfile("spirv_1_5");
  }

  const auto shader_path = PathFromUtf8(file_path);
  const std::string search_path = PathToUtf8(shader_path.parent_path());
  Slang::ComPtr<slang::ISession> session = SharedSlangReflectionSession(
      global_session, target_desc, search_path, defines, snapshot);
  if (!session) {
    LOG_ERROR("Failed to create Slang reflection session for {}", file_path);
    return false;
  }

  Slang::ComPtr<slang::IBlob> diagnostics;
  const std::string module_name =
      BuildSlangReflectionModuleName(file_path, snapshot);
  slang::IModule *module = session->loadModuleFromSourceString(
      module_name.c_str(), file_path.c_str(), snapshot.source.c_str(),
      diagnostics.writeRef());
  if (!module) {
    if (diagnostics) {
      LOG_ERROR("Slang reflection load failed for {}: {}", file_path,
                BlobText(diagnostics.get()));
    } else {
      LOG_ERROR("Slang reflection load failed for {}", file_path);
    }
    return false;
  }

  Slang::ComPtr<slang::IEntryPoint> entry;
  if (SLANG_FAILED(module->findEntryPointByName(entry_point.c_str(),
                                                entry.writeRef())) ||
      !entry) {
    LOG_ERROR("Entry point '{}' not found in shader {}", entry_point,
              file_path);
    return false;
  }

  slang::IComponentType *components[] = {module, entry.get()};
  Slang::ComPtr<slang::IComponentType> composite;
  diagnostics.setNull();
  if (SLANG_FAILED(session->createCompositeComponentType(
          components, 2, composite.writeRef(), diagnostics.writeRef())) ||
      !composite) {
    if (diagnostics) {
      LOG_ERROR("Failed to compose Slang shader {}: {}", file_path,
                BlobText(diagnostics.get()));
    }
    return false;
  }

  Slang::ComPtr<slang::IComponentType> linked;
  diagnostics.setNull();
  if (SLANG_FAILED(
          composite->link(linked.writeRef(), diagnostics.writeRef())) ||
      !linked) {
    if (diagnostics) {
      LOG_ERROR("Failed to link Slang shader {}: {}", file_path,
                BlobText(diagnostics.get()));
    }
    return false;
  }

  diagnostics.setNull();
  slang::ProgramLayout *program_layout =
      linked->getLayout(0, diagnostics.writeRef());
  if (!program_layout) {
    if (diagnostics) {
      LOG_ERROR("Failed to get Slang reflection layout for {}: {}", file_path,
                BlobText(diagnostics.get()));
    } else {
      LOG_ERROR("Failed to get Slang reflection layout for {}", file_path);
    }
    return false;
  }

  auto *entry_layout =
      program_layout->findEntryPointByName(entry_point.c_str());
  if (!entry_layout) {
    LOG_ERROR("Slang reflection layout missing entry point '{}' in {}",
              entry_point, file_path);
    return false;
  }

  RHIShaderStage stage = RHIShaderStage::Vertex;
  if (!ToRHIShaderStage(entry_layout->getStage(), &stage)) {
    LOG_ERROR("Unsupported shader stage {} in {}",
              static_cast<uint32_t>(entry_layout->getStage()), file_path);
    return false;
  }

  const uint32_t stage_flags = StageFlagsForRHIShaderStage(stage);
  ShaderLayoutReflector reflector{backend, stage, stage_flags,
                                  push_constant_names};
  reflector.layout.push_constant_stage_flags = stage_flags;

  const unsigned parameter_count = program_layout->getParameterCount();
  for (unsigned i = 0; i < parameter_count; ++i) {
    auto *param = program_layout->getParameterByIndex(i);
    if (!param || !param->getName()) {
      continue;
    }
    if (reflector.ReflectPushConstant(param)) {
      continue;
    }

    const bool has_shader_resource =
        HasParameterCategory(param, slang::ParameterCategory::ShaderResource);
    const bool has_sampler_state =
        HasParameterCategory(param, slang::ParameterCategory::SamplerState);
    const bool has_descriptor_slot = HasParameterCategory(
        param, slang::ParameterCategory::DescriptorTableSlot);
    const bool has_unordered_access =
        HasParameterCategory(param, slang::ParameterCategory::UnorderedAccess);
    const bool has_constant_buffer =
        HasParameterCategory(param, slang::ParameterCategory::ConstantBuffer);
    if (reflector.PairSamplerWithTexture(param, has_sampler_state,
                                         has_descriptor_slot)) {
      continue;
    }
    reflector.ReflectDescriptor(param, has_shader_resource, has_sampler_state,
                                has_descriptor_slot, has_unordered_access,
                                has_constant_buffer);
  }

  *out_layout = std::move(reflector.layout);
  *out_stage = stage;
  return true;
}

} // namespace

bool LoadShaderArtifactPayload(RHIShaderArtifact &artifact,
                               bool force_runtime_compile) {
  const auto &file_path = artifact.source_path;
  const auto &entry_point = artifact.entry_point;
  const auto &defines = artifact.defines;
  if (artifact.target == RHIShaderTarget::SPIRV) {
    artifact.artifact_path =
        CompiledArtifactPathForSource(file_path, artifact.target);
  }
  if (artifact.target == RHIShaderTarget::DXIL && !force_runtime_compile &&
      defines.empty()) {
    const auto packaged_path = PathFromUtf8(
        CompiledArtifactPathForSource(file_path, artifact.target));
    if (ShaderCompiler::IsCachedArtifactCurrent(PathFromUtf8(file_path), packaged_path)) {
      auto packaged_artifact =
          ShaderCompiler::ReadBinaryFile(PathToUtf8(packaged_path));
      if (packaged_artifact) {
        artifact.binary = std::move(packaged_artifact.value);
        artifact.artifact_path = PathToUtf8(packaged_path);
        LOG_DEBUG("Using packaged DXIL shader artifact: {}",
                  PathToUtf8(packaged_path));
      } else {
        LOG_WARN("Ignoring unreadable packaged DXIL shader '{}': {}",
                 PathToUtf8(packaged_path), packaged_artifact.message);
      }
    }
  }
  if ((artifact.target == RHIShaderTarget::DXIL && artifact.binary.empty()) ||
      ((force_runtime_compile || !defines.empty()) &&
       artifact.target == RHIShaderTarget::SPIRV)) {
    const char *extension =
        artifact.target == RHIShaderTarget::DXIL ? ".dxil" : ".spv";
    const std::filesystem::path cache_path =
        ShaderCompiler::BuildArtifactCachePath(artifact, extension);
    auto compilation = ShaderCompiler::CompileSlangToBinary(
        file_path, artifact.target, entry_point, PathToUtf8(cache_path),
        ShaderCompileOptions{.defines = defines,
                             .force_recompile = force_runtime_compile});
    if (!compilation) {
      LOG_ERROR("Failed to compile shader '{}': {}", file_path,
                compilation.message);
      return false;
    }
    artifact.binary = std::move(compilation.value);
    artifact.artifact_path = PathToUtf8(cache_path);
    if (artifact.binary.empty()) {
      return false;
    }
  }
  return true;
}

const ShaderReflection *ReflectShaderArtifact(
    const ShaderReflectionRequest &request, ShaderReflectionCache &cache) {
  const auto &[locator, resource_identifier, file_path, entry_point, backend,
               defines] = request;
  if (backend == RHIBackend::WebGPU) {
    LOG_ERROR("WebGPU requires packaged shader artifacts: {}", file_path);
    return nullptr;
  }
  const ShaderDependencyValidationResult dependencies =
      ValidateShaderSourceDependencies(locator, resource_identifier);
  if (!dependencies) {
    LOG_ERROR("Unable to validate shader dependencies for '{}': {}",
              resource_identifier, dependencies.message);
    return nullptr;
  }
  SlangReflectionSourceSnapshot snapshot;
  if (!ReadSlangReflectionSourceSnapshot(file_path, &snapshot)) {
    return nullptr;
  }
  const std::string cache_prefix =
      BuildShaderReflectionCacheKey(file_path, entry_point, backend, defines) +
      "|content=";
  const std::string cache_key =
      cache_prefix + snapshot.fingerprint;
  if (const auto cached = cache.find(cache_key); cached != cache.end())
    return &cached->second;

  ShaderReflection entry;
  if (!ReflectShaderModuleLayoutWithSlang(file_path, entry_point, backend,
                                          &entry.layout, &entry.stage,
                                          defines, snapshot)) {
    return nullptr;
  }

  LOG_DEBUG("Shader reflected with Slang: {} (push={} bytes, descriptors={})",
            file_path, entry.layout.push_constant_size,
            entry.layout.descriptor_bindings.size());
  // Keep one content generation per source/entry/backend/define layout key.
  std::erase_if(cache, [&](const auto &cached_entry) {
    return cached_entry.first.starts_with(cache_prefix);
  });
  return &cache.emplace(cache_key, std::move(entry)).first->second;
}

} // namespace leisure::render_detail
