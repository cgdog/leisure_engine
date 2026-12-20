#include "render/shader_artifact.h"

#include "core/utf8_path.h"
#include "leisure/core/logger.h"
#include "leisure/rhi/rhi_constants.h"

#include <fstream>
#include <iterator>
#include <unordered_set>

#include <json.hpp>

namespace leisure::render_detail {
namespace {
using Json = nlohmann::json;

std::filesystem::path WgslPath(const std::string &source) {
  auto path = PathFromUtf8(source);
  path.replace_extension(".wgsl");
  return path;
}

// JSON_NOEXCEPTION builds must validate both missing and ill-typed members
// before conversion. Malformed packages fail the shader load, not the page.
const Json &Field(const Json &object, const char *name) {
  static const Json missing;
  const auto it = object.find(name);
  return it == object.end() ? missing : *it;
}

bool ReadUInt(const Json &object, const char *name, uint32_t &result) {
  const Json &value = Field(object, name);
  if (!value.is_number_unsigned() || value.get<uint64_t>() > UINT32_MAX)
    return false;
  result = value.get<uint32_t>();
  return true;
}

bool ReadName(const Json &object, std::string &result) {
  const Json &name = Field(object, "name");
  if (!name.is_string())
    return false;
  result = name.get<std::string>();
  return !result.empty();
}

ShaderPropertyType PropertyType(const Json &type) {
  if (type == "float") return ShaderPropertyType::Float;
  if (type == "int") return ShaderPropertyType::Int;
  if (type == "float2") return ShaderPropertyType::Vector2;
  if (type == "float3") return ShaderPropertyType::Vector3;
  if (type == "float4") return ShaderPropertyType::Vector4;
  if (type == "float4x4") return ShaderPropertyType::Matrix4;
  return ShaderPropertyType::Unknown;
}

bool ReadTransient(const Json &block, uint32_t visibility, ShaderLayout &layout) {
  const auto &properties = Field(block, "properties");
  auto &size = layout.push_constant_size;
  if (!ReadUInt(block, "size", size) || size % 16 || size > 65536 ||
      !properties.is_array() || properties.empty() != (size == 0))
    return false;
  layout.push_constant_stage_flags = size ? visibility : 0;
  for (const auto &field : properties) {
    ShaderProperty property;
    property.type = PropertyType(Field(field, "type"));
    if (property.type == ShaderPropertyType::Unknown ||
        !ReadName(field, property.name) ||
        !ReadUInt(field, "offset", property.offset) ||
        !ReadUInt(field, "size", property.size) || !property.size ||
        property.offset > size || property.size > size - property.offset)
      return false;
    property.id = ParameterId::FromName(property.name);
    layout.push_constant_properties.push_back(std::move(property));
  }
  return true;
}

bool ReadBinding(const Json &object, ShaderDescriptorBinding &binding) {
  if (!ReadName(object, binding.name) ||
      !ReadUInt(object, "binding", binding.binding) || binding.binding % 2)
    return false;
  binding.id = ParameterId::FromName(binding.name);
  const auto &kind = Field(object, "kind");
  if (kind == "uniform") {
    binding.descriptor_type = RHIDescriptorType::UniformBuffer;
  } else if (kind == "storage") {
    binding.descriptor_type = RHIDescriptorType::ReadOnlyStorageBuffer;
  } else if (kind == "storage_rw") {
    binding.descriptor_type = RHIDescriptorType::ReadWriteStorageBuffer;
  } else if (kind == "sampled") {
    binding.descriptor_type = RHIDescriptorType::CombinedImageSampler;
    const auto &dimension = Field(object, "dimension");
    if (dimension == "2d")
      binding.texture_dimension = ShaderTextureDimension::Texture2D;
    else if (dimension == "2d-array")
      binding.texture_dimension = ShaderTextureDimension::Texture2DArray;
    else if (dimension == "cube")
      binding.texture_dimension = ShaderTextureDimension::TextureCube;
    else
      return false;
    const auto &unfilterable = Field(object, "unfilterable_float");
    if (!unfilterable.is_boolean() ||
        !ReadUInt(object, "sampler_binding", binding.sampler_binding) ||
        binding.sampler_binding != binding.binding + 1)
      return false;
    binding.unfilterable_float = unfilterable.get<bool>();
  } else {
    return false;
  }
  return true;
}

bool ReadReflection(const Json &metadata, ShaderReflection &result) {
  if (Field(metadata, "version") != 1 || Field(metadata, "target") != "wgsl" ||
      Field(metadata, "entry") != "main")
    return false;
  const auto &stage = Field(metadata, "stage");
  uint32_t visibility;
  if (stage == "vertex") {
    result.stage = RHIShaderStage::Vertex;
    visibility = ShaderStage::Vertex;
    const auto &uses_input = Field(metadata, "uses_vertex_input");
    if (!uses_input.is_boolean())
      return false;
    result.layout.uses_vertex_input = uses_input.get<bool>();
  } else if (stage == "fragment") {
    result.stage = RHIShaderStage::Fragment;
    visibility = ShaderStage::Fragment;
  } else if (stage == "compute") {
    result.stage = RHIShaderStage::Compute;
    visibility = ShaderStage::Compute;
  } else {
    return false;
  }
  const auto &bindings = Field(metadata, "bindings");
  if (!bindings.is_array() ||
      !ReadTransient(Field(metadata, "transient"), visibility, result.layout))
    return false;
  std::unordered_set<uint32_t> occupied;
  for (const auto &object : bindings) {
    ShaderDescriptorBinding binding;
    binding.stage_flags = visibility;
    if (!ReadBinding(object, binding) || !occupied.insert(binding.binding).second)
      return false;
    result.layout.descriptor_bindings.push_back(std::move(binding));
  }
  return true;
}
} // namespace

const ShaderReflection *ReflectShaderArtifact(
    const ShaderReflectionRequest &request, ShaderReflectionCache &cache) {
  // Web packages are immutable and currently ship one permutation per source.
  if (request.backend != RHIBackend::WebGPU ||
      request.entry_point != "main" || !request.defines.empty()) {
    LOG_ERROR("No packaged WebGPU variant for {} ({}, {} defines)",
              request.resource_identifier, request.entry_point,
              request.defines.size());
    return nullptr;
  }
  const auto &key = request.file_path;
  if (const auto found = cache.find(key); found != cache.end())
    return &found->second;

  auto path = WgslPath(key);
  path += ".json";
  std::ifstream file(path, std::ios::binary);
  ShaderReflection entry;
  if (!file || !ReadReflection(Json::parse(file, nullptr, false), entry)) {
    LOG_ERROR("Missing or invalid WebGPU reflection: {}", PathToUtf8(path));
    return nullptr;
  }
  return &cache.emplace(key, std::move(entry)).first->second;
}

bool LoadShaderArtifactPayload(RHIShaderArtifact &artifact,
                               bool /*force_runtime_compile*/) {
  if (artifact.target != RHIShaderTarget::WGSL)
    return false;
  const auto path = WgslPath(artifact.source_path);
  artifact.artifact_path = PathToUtf8(path);
  std::ifstream file(path, std::ios::binary);
  artifact.source_code.assign(std::istreambuf_iterator<char>(file), {});
  if (file.bad() || artifact.source_code.empty()) {
    LOG_ERROR("Missing or empty WGSL shader: {}", artifact.artifact_path);
    return false;
  }
  return true;
}
} // namespace leisure::render_detail
