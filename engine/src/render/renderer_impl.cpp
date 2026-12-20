#include "render/renderer_impl.h"
#include "gaussian_splat_renderer.h"
#include "core/utf8_path.h"
#include "leisure/core/lock_free_queue.h"
#include "leisure/core/performance_stats.h"
#include "leisure/core/resource_locator.h"
#include "leisure/render/deferred_rendering.h"
#include "leisure/render/post_processing.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/shader_asset.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_factory.h"
#include "render/buffer_alignment.h"
#include "render/shader_compiler.h"
#include "render/texture_sampling_transform.h"
#include "render/transient_pool_policy.h"
#include "ui/overlay_draw_data.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <leisure/core/logger.h>
#include <leisure/math/math.h>
#include <limits>
#include <mutex>
#include <sstream>
#include <system_error>
#include <thread>
#include <unordered_set>

#include <slang/slang-com-ptr.h>
#include <slang/slang.h>

namespace leisure {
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

bool IsRendererOwnedTextureBinding(const std::string &name) {
  return name == "gIrradianceMap" || name == "gPrefilteredMap" ||
         name == "gBRDFLUT";
}

bool IsRendererOwnedPushConstant(const std::string &name) {
  return name == "iblIntensity" || name == "useIBL" || name == "time" ||
         name == "projectionDepthA" || name == "projectionDepthB" ||
         name == "fogColor" || name == "fogDensity" || name == "fogStart" ||
         name == "fogEnd" || name == "useFog" || name == "fogEnabled";
}

void HashCombine(size_t *seed, size_t value) {
  *seed ^= value + 0x9e3779b97f4a7c15ull + (*seed << 6) + (*seed >> 2);
}

size_t HashBytes(const std::vector<uint8_t> &bytes) {
  size_t hash = bytes.size();
  for (uint8_t byte : bytes) {
    HashCombine(&hash, static_cast<size_t>(byte));
  }
  return hash;
}

bool MaterialValueEqual(const MaterialValue &lhs, const MaterialValue &rhs) {
  return lhs.type == rhs.type && lhs.data == rhs.data;
}

bool MaterialBufferBindingEqual(const MaterialBufferBinding &lhs,
                                const MaterialBufferBinding &rhs) {
  return lhs.buffer == rhs.buffer && lhs.offset == rhs.offset &&
         lhs.range == rhs.range;
}

bool MaterialParametersEqual(const MaterialParameters &lhs,
                             const MaterialParameters &rhs) {
  if (lhs.GetValuesById().size() != rhs.GetValuesById().size() ||
      lhs.GetTexturesById().size() != rhs.GetTexturesById().size() ||
      lhs.GetBuffersById().size() != rhs.GetBuffersById().size()) {
    return false;
  }

  for (const auto &[id, value] : lhs.GetValuesById()) {
    const auto it = rhs.GetValuesById().find(id);
    if (it == rhs.GetValuesById().end() ||
        !MaterialValueEqual(value, it->second)) {
      return false;
    }
  }
  for (const auto &[id, texture] : lhs.GetTexturesById()) {
    const auto it = rhs.GetTexturesById().find(id);
    if (it == rhs.GetTexturesById().end() || it->second != texture) {
      return false;
    }
  }
  for (const auto &[id, buffer] : lhs.GetBuffersById()) {
    const auto it = rhs.GetBuffersById().find(id);
    if (it == rhs.GetBuffersById().end() ||
        !MaterialBufferBindingEqual(buffer, it->second)) {
      return false;
    }
  }
  return true;
}

size_t HashMaterialParameters(const MaterialParameters &material) {
  size_t hash = 0;
  HashCombine(&hash, material.GetValuesById().size());
  size_t values_hash = 0;
  for (const auto &[id, value] : material.GetValuesById()) {
    size_t entry_hash = 0;
    HashCombine(&entry_hash, static_cast<size_t>(id.value));
    HashCombine(&entry_hash, static_cast<size_t>(value.type));
    HashCombine(&entry_hash, HashBytes(value.data));
    values_hash += entry_hash;
  }
  HashCombine(&hash, values_hash);

  HashCombine(&hash, material.GetTexturesById().size());
  size_t textures_hash = 0;
  for (const auto &[id, texture] : material.GetTexturesById()) {
    size_t entry_hash = 0;
    HashCombine(&entry_hash, static_cast<size_t>(id.value));
    HashCombine(&entry_hash, std::hash<TextureHandle>{}(texture));
    textures_hash += entry_hash;
  }
  HashCombine(&hash, textures_hash);

  HashCombine(&hash, material.GetBuffersById().size());
  size_t buffers_hash = 0;
  for (const auto &[id, buffer] : material.GetBuffersById()) {
    size_t entry_hash = 0;
    HashCombine(&entry_hash, static_cast<size_t>(id.value));
    HashCombine(&entry_hash, std::hash<BufferHandle>{}(buffer.buffer));
    HashCombine(&entry_hash, buffer.offset);
    HashCombine(&entry_hash, buffer.range);
    buffers_hash += entry_hash;
  }
  HashCombine(&hash, buffers_hash);
  return hash;
}

struct AutoInstanceBatchKey {
  PipelineHandle pipeline = INVALID_PIPELINE;
  MeshHandle mesh = INVALID_MESH;
  MaterialHandle material = INVALID_MATERIAL;
  uint32_t submesh_index = 0;
  size_t material_hash = 0;

  bool operator==(const AutoInstanceBatchKey &other) const {
    return pipeline == other.pipeline && mesh == other.mesh &&
           material == other.material &&
           submesh_index == other.submesh_index &&
           material_hash == other.material_hash;
  }
};

struct AutoInstanceBatchKeyHash {
  size_t operator()(const AutoInstanceBatchKey &key) const {
    size_t hash = 0;
    HashCombine(&hash, std::hash<PipelineHandle>{}(key.pipeline));
    HashCombine(&hash, std::hash<MeshHandle>{}(key.mesh));
    HashCombine(&hash, std::hash<MaterialHandle>{}(key.material));
    HashCombine(&hash, static_cast<size_t>(key.submesh_index));
    HashCombine(&hash, key.material_hash);
    return hash;
  }
};

bool ToRHITextureState(RenderGraphResourceState state,
                       RHITextureState *out_state) {
  if (!out_state) {
    return false;
  }
  switch (state) {
  case RenderGraphResourceState::SampledTextureRead:
  case RenderGraphResourceState::StorageTextureRead:
    *out_state = RHITextureState::ShaderRead;
    return true;
  case RenderGraphResourceState::StorageTextureWrite:
    *out_state = RHITextureState::ShaderWrite;
    return true;
  case RenderGraphResourceState::ColorAttachment:
    *out_state = RHITextureState::ColorAttachment;
    return true;
  case RenderGraphResourceState::DepthRead:
    *out_state = RHITextureState::DepthRead;
    return true;
  case RenderGraphResourceState::DepthWrite:
    *out_state = RHITextureState::DepthWrite;
    return true;
  case RenderGraphResourceState::TransferTextureSource:
    *out_state = RHITextureState::CopySource;
    return true;
  case RenderGraphResourceState::TransferTextureDestination:
    *out_state = RHITextureState::CopyDestination;
    return true;
  case RenderGraphResourceState::Present:
    *out_state = RHITextureState::Present;
    return true;
  case RenderGraphResourceState::Unknown:
  case RenderGraphResourceState::UniformBufferRead:
  case RenderGraphResourceState::StorageBufferRead:
  case RenderGraphResourceState::StorageBufferWrite:
  case RenderGraphResourceState::VertexBufferRead:
  case RenderGraphResourceState::IndexBufferRead:
  case RenderGraphResourceState::IndirectBufferRead:
  case RenderGraphResourceState::TransferBufferSource:
  case RenderGraphResourceState::TransferBufferDestination:
    return false;
  }
  return false;
}

bool ToRHIBufferState(RenderGraphResourceState state,
                      RHIBufferState *out_state) {
  if (!out_state) {
    return false;
  }
  switch (state) {
  case RenderGraphResourceState::UniformBufferRead:
    *out_state = RHIBufferState::ConstantRead;
    return true;
  case RenderGraphResourceState::StorageBufferRead:
    *out_state = RHIBufferState::ShaderRead;
    return true;
  case RenderGraphResourceState::VertexBufferRead:
    *out_state = RHIBufferState::VertexRead;
    return true;
  case RenderGraphResourceState::IndexBufferRead:
    *out_state = RHIBufferState::IndexRead;
    return true;
  case RenderGraphResourceState::IndirectBufferRead:
    *out_state = RHIBufferState::IndirectArgument;
    return true;
  case RenderGraphResourceState::TransferBufferSource:
    *out_state = RHIBufferState::CopySource;
    return true;
  case RenderGraphResourceState::StorageBufferWrite:
    *out_state = RHIBufferState::ShaderWrite;
    return true;
  case RenderGraphResourceState::TransferBufferDestination:
    *out_state = RHIBufferState::CopyDestination;
    return true;
  case RenderGraphResourceState::Unknown:
  case RenderGraphResourceState::SampledTextureRead:
  case RenderGraphResourceState::StorageTextureRead:
  case RenderGraphResourceState::StorageTextureWrite:
  case RenderGraphResourceState::ColorAttachment:
  case RenderGraphResourceState::DepthRead:
  case RenderGraphResourceState::DepthWrite:
  case RenderGraphResourceState::TransferTextureSource:
  case RenderGraphResourceState::TransferTextureDestination:
  case RenderGraphResourceState::Present:
    return false;
  }
  return false;
}

RHIAttachmentOps ClearColorOps(const Vec4 &color) {
  return RHIAttachmentOps::ClearColorStore(color.r, color.g, color.b, color.a);
}

RHIAttachmentLoadOp ToRHILoadOp(RenderGraphLoadOp op,
                                RHIAttachmentLoadOp fallback) {
  switch (op) {
  case RenderGraphLoadOp::Load:
    return RHIAttachmentLoadOp::Load;
  case RenderGraphLoadOp::Clear:
    return RHIAttachmentLoadOp::Clear;
  case RenderGraphLoadOp::DontCare:
    return RHIAttachmentLoadOp::DontCare;
  case RenderGraphLoadOp::Unspecified:
    return fallback;
  }
  return fallback;
}

RHIAttachmentStoreOp ToRHIStoreOp(RenderGraphStoreOp op,
                                  RHIAttachmentStoreOp fallback) {
  switch (op) {
  case RenderGraphStoreOp::Store:
    return RHIAttachmentStoreOp::Store;
  case RenderGraphStoreOp::DontCare:
    return RHIAttachmentStoreOp::DontCare;
  case RenderGraphStoreOp::Unspecified:
    return fallback;
  }
  return fallback;
}

RHIAttachmentOps ToRHIColorOps(const RenderGraphAttachmentOps &graph_ops,
                               const Vec4 &fallback_clear_color) {
  if (graph_ops.load_op == RenderGraphLoadOp::Unspecified &&
      graph_ops.store_op == RenderGraphStoreOp::Unspecified) {
    return ClearColorOps(fallback_clear_color);
  }

  RHIAttachmentOps ops;
  ops.load_op = ToRHILoadOp(graph_ops.load_op, RHIAttachmentLoadOp::Clear);
  ops.store_op = ToRHIStoreOp(graph_ops.store_op, RHIAttachmentStoreOp::Store);
  ops.clear_value.color = graph_ops.clear_value.color;
  ops.clear_value.depth = graph_ops.clear_value.depth;
  ops.clear_value.stencil = graph_ops.clear_value.stencil;
  return ops;
}

RHIAttachmentOps ToRHIDepthOps(const RenderGraphAttachmentOps &graph_ops,
                               float fallback_clear_depth = 1.0f) {
  if (graph_ops.load_op == RenderGraphLoadOp::Unspecified &&
      graph_ops.store_op == RenderGraphStoreOp::Unspecified) {
    return RHIAttachmentOps::ClearDepthStore(fallback_clear_depth);
  }

  RHIAttachmentOps ops;
  ops.load_op = ToRHILoadOp(graph_ops.load_op, RHIAttachmentLoadOp::Clear);
  ops.store_op = ToRHIStoreOp(graph_ops.store_op, RHIAttachmentStoreOp::Store);
  ops.clear_value.color = graph_ops.clear_value.color;
  ops.clear_value.depth = graph_ops.clear_value.depth;
  ops.clear_value.stencil = graph_ops.clear_value.stencil;
  return ops;
}

size_t EstimateTextureFormatBytesPerPixel(RHIFormat format) {
  switch (format) {
  case RHIFormat::R8_UNORM:
    return 1;
  case RHIFormat::R16G16_SFLOAT:
  case RHIFormat::D32_SFLOAT:
    return 4;
  case RHIFormat::R8G8B8A8_UNORM:
  case RHIFormat::R8G8B8A8_SRGB:
  case RHIFormat::B8G8R8A8_UNORM:
  case RHIFormat::B8G8R8A8_SRGB:
    return 4;
  case RHIFormat::R16G16B16A16_SFLOAT:
    return 8;
  case RHIFormat::R32G32B32A32_SFLOAT:
    return 16;
  case RHIFormat::BC1_RGB_UNORM_BLOCK:
  case RHIFormat::BC1_RGB_SRGB_BLOCK:
  case RHIFormat::BC1_RGBA_UNORM_BLOCK:
  case RHIFormat::BC1_RGBA_SRGB_BLOCK:
  case RHIFormat::BC4_UNORM_BLOCK:
    return 1;
  case RHIFormat::BC2_UNORM_BLOCK:
  case RHIFormat::BC2_SRGB_BLOCK:
  case RHIFormat::BC3_UNORM_BLOCK:
  case RHIFormat::BC3_SRGB_BLOCK:
  case RHIFormat::BC5_UNORM_BLOCK:
  case RHIFormat::BC6H_UFLOAT_BLOCK:
  case RHIFormat::BC6H_SFLOAT_BLOCK:
  case RHIFormat::BC7_UNORM_BLOCK:
  case RHIFormat::BC7_SRGB_BLOCK:
  case RHIFormat::ETC2_R8G8B8_UNORM_BLOCK:
  case RHIFormat::ETC2_R8G8B8_SRGB_BLOCK:
  case RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK:
  case RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK:
  case RHIFormat::ASTC_4x4_UNORM_BLOCK:
  case RHIFormat::ASTC_4x4_SRGB_BLOCK:
    return 2;
  }
  return 4;
}

size_t EstimateRenderTextureBytes(const RenderTextureDesc &desc) {
  const size_t width = std::max<size_t>(desc.width, 1);
  const size_t height = std::max<size_t>(desc.height, 1);
  return width * height * EstimateTextureFormatBytesPerPixel(desc.format);
}

void CopyBytes(std::vector<uint8_t> &data, uint32_t offset, uint32_t size,
               const void *source) {
  if (!source || offset >= data.size())
    return;
  const uint32_t writable = static_cast<uint32_t>(data.size() - offset);
  std::memcpy(data.data() + offset, source, std::min(size, writable));
}

template <typename T>
void CopyPropertyValue(std::vector<uint8_t> &data,
                       const ShaderProperty *property, const T &value) {
  if (!property)
    return;
  CopyBytes(
      data, property->offset,
      std::min<uint32_t>(property->size, static_cast<uint32_t>(sizeof(T))),
      &value);
}

const ShaderProperty *FindProperty(const ShaderLayout &layout,
                                   std::string_view name) {
  const ParameterId id = ParameterId::FromName(name);
  for (const auto &property : layout.push_constant_properties) {
    if (property.id == id)
      return &property;
  }
  return nullptr;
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

RHIShaderTarget ShaderTargetForBackend(RHIBackend backend) {
  switch (backend) {
  case RHIBackend::Metal:
    return RHIShaderTarget::MetalMSL;
  case RHIBackend::Vulkan:
    return RHIShaderTarget::SPIRV;
  case RHIBackend::D3D12:
    return RHIShaderTarget::DXIL;
  default:
    return RHIShaderTarget::Unknown;
  }
}

RHIDepthCompareOp ToRHIDepthCompareOp(DepthCompareOp op) {
  return static_cast<RHIDepthCompareOp>(static_cast<uint32_t>(op));
}

RHIBlendFactor ToRHIBlendFactor(BlendFactor factor) {
  return static_cast<RHIBlendFactor>(static_cast<uint32_t>(factor));
}

RHIBlendOp ToRHIBlendOp(BlendOp op) {
  return static_cast<RHIBlendOp>(static_cast<uint32_t>(op));
}

constexpr uint32_t kForwardPlusDefaultTileSize = 16;
constexpr uint32_t kForwardPlusFallbackMaxLights = 128;
constexpr uint32_t kForwardPlusFallbackMaxLightsPerTile = 64;

enum class GPULightType : uint32_t {
  Directional = 0,
  Point = 1,
  Spot = 2,
  RectangleArea = 3,
  CircleArea = 4,
};

struct alignas(16) GPUForwardPlusFrame {
  UVec4 light_counts = UVec4(0);
  UVec4 tile_info = UVec4(1, 1, kForwardPlusDefaultTileSize,
                          kForwardPlusFallbackMaxLightsPerTile);
  Vec4 ambient = Vec4(0.0f);
  Vec4 camera_pos_time = Vec4(0.0f);
  Mat4 view = Mat4(1.0f);
  Mat4 projection = Mat4(1.0f);
  Mat4 view_proj = Mat4(1.0f);
  Mat4 inverse_view_proj = Mat4(1.0f);
  Vec4 screen_size = Vec4(1.0f);
};

struct alignas(16) GPUForwardLight {
  Vec4 position_range = Vec4(0.0f);
  Vec4 direction_outer_cos = Vec4(0.0f);
  Vec4 color_intensity = Vec4(1.0f);
  Vec4 params = Vec4(0.0f);
  Vec4 extra = Vec4(0.0f);
};

struct alignas(16) GPUForwardTile {
  uint32_t offset = 0;
  uint32_t count = 0;
  uint32_t padding0 = 0;
  uint32_t padding1 = 0;
};

BoundingSphere ComputeBounds(const MeshData &mesh_data) {
  BoundingSphere bounds;
  if (mesh_data.vertices.empty()) {
    return bounds;
  }
  Vec3 minimum(std::numeric_limits<float>::max());
  Vec3 maximum(std::numeric_limits<float>::lowest());
  for (const Vertex &vertex : mesh_data.vertices) {
    minimum = Min(minimum, vertex.position);
    maximum = Max(maximum, vertex.position);
  }
  bounds.center = (minimum + maximum) * 0.5f;
  for (const Vertex &vertex : mesh_data.vertices) {
    bounds.radius =
        std::max(bounds.radius, Length(vertex.position - bounds.center));
  }
  return bounds;
}

BoundingSphere ComputeBounds(const MeshData &mesh_data,
                             const MeshSubmeshRange &range) {
  BoundingSphere bounds;
  if (mesh_data.vertices.empty()) {
    return bounds;
  }

  Vec3 minimum(std::numeric_limits<float>::max());
  Vec3 maximum(std::numeric_limits<float>::lowest());
  bool has_vertices = false;

  auto include_vertex = [&](uint32_t vertex_index) {
    if (vertex_index >= mesh_data.vertices.size()) {
      return;
    }
    const Vec3 &position = mesh_data.vertices[vertex_index].position;
    minimum = Min(minimum, position);
    maximum = Max(maximum, position);
    has_vertices = true;
  };

  if (!mesh_data.indices.empty() && range.index_count > 0) {
    const uint32_t first_index = std::min<uint32_t>(
        range.first_index, static_cast<uint32_t>(mesh_data.indices.size()));
    const uint32_t index_end =
        std::min<uint32_t>(first_index + range.index_count,
                           static_cast<uint32_t>(mesh_data.indices.size()));
    for (uint32_t index = first_index; index < index_end; ++index) {
      const int64_t vertex_index =
          static_cast<int64_t>(mesh_data.indices[index]) +
          static_cast<int64_t>(range.vertex_offset);
      if (vertex_index >= 0) {
        include_vertex(static_cast<uint32_t>(vertex_index));
      }
    }
  } else {
    const uint32_t first_vertex = std::min<uint32_t>(
        range.first_vertex, static_cast<uint32_t>(mesh_data.vertices.size()));
    const uint32_t vertex_count =
        range.vertex_count > 0
            ? range.vertex_count
            : static_cast<uint32_t>(mesh_data.vertices.size()) - first_vertex;
    const uint32_t vertex_end =
        std::min<uint32_t>(first_vertex + vertex_count,
                           static_cast<uint32_t>(mesh_data.vertices.size()));
    for (uint32_t vertex = first_vertex; vertex < vertex_end; ++vertex) {
      include_vertex(vertex);
    }
  }

  if (!has_vertices) {
    return bounds;
  }

  bounds.center = (minimum + maximum) * 0.5f;

  auto expand_radius = [&](uint32_t vertex_index) {
    if (vertex_index >= mesh_data.vertices.size()) {
      return;
    }
    bounds.radius = std::max(
        bounds.radius,
        Length(mesh_data.vertices[vertex_index].position - bounds.center));
  };

  if (!mesh_data.indices.empty() && range.index_count > 0) {
    const uint32_t first_index = std::min<uint32_t>(
        range.first_index, static_cast<uint32_t>(mesh_data.indices.size()));
    const uint32_t index_end =
        std::min<uint32_t>(first_index + range.index_count,
                           static_cast<uint32_t>(mesh_data.indices.size()));
    for (uint32_t index = first_index; index < index_end; ++index) {
      const int64_t vertex_index =
          static_cast<int64_t>(mesh_data.indices[index]) +
          static_cast<int64_t>(range.vertex_offset);
      if (vertex_index >= 0) {
        expand_radius(static_cast<uint32_t>(vertex_index));
      }
    }
  } else {
    const uint32_t first_vertex = std::min<uint32_t>(
        range.first_vertex, static_cast<uint32_t>(mesh_data.vertices.size()));
    const uint32_t vertex_count =
        range.vertex_count > 0
            ? range.vertex_count
            : static_cast<uint32_t>(mesh_data.vertices.size()) - first_vertex;
    const uint32_t vertex_end =
        std::min<uint32_t>(first_vertex + vertex_count,
                           static_cast<uint32_t>(mesh_data.vertices.size()));
    for (uint32_t vertex = first_vertex; vertex < vertex_end; ++vertex) {
      expand_radius(vertex);
    }
  }

  return bounds;
}

std::array<Vec4, 6> ExtractFrustumPlanes(const Mat4 &view_projection) {
  const Vec4 row0(view_projection[0][0], view_projection[1][0],
                  view_projection[2][0], view_projection[3][0]);
  const Vec4 row1(view_projection[0][1], view_projection[1][1],
                  view_projection[2][1], view_projection[3][1]);
  const Vec4 row2(view_projection[0][2], view_projection[1][2],
                  view_projection[2][2], view_projection[3][2]);
  const Vec4 row3(view_projection[0][3], view_projection[1][3],
                  view_projection[2][3], view_projection[3][3]);

  std::array<Vec4, 6> planes = {
      row3 + row0, row3 - row0, row3 + row1, row3 - row1, row2, row3 - row2,
  };
  for (Vec4 &plane : planes) {
    const float length = Length(Vec3(plane));
    if (length > 0.00001f) {
      plane /= length;
    }
  }
  return planes;
}

BoundingSphere TransformBounds(const BoundingSphere &local_bounds,
                               const Mat4 &transform) {
  BoundingSphere world_bounds;
  world_bounds.center = Vec3(transform * Vec4(local_bounds.center, 1.0f));
  const float scale = std::max({
      Length(Vec3(transform[0])),
      Length(Vec3(transform[1])),
      Length(Vec3(transform[2])),
  });
  world_bounds.radius = local_bounds.radius * scale;
  return world_bounds;
}

bool SphereIntersectsFrustum(const BoundingSphere &bounds,
                             const Mat4 &view_projection) {
  const auto planes = ExtractFrustumPlanes(view_projection);
  for (const Vec4 &plane : planes) {
    const float distance = Dot(Vec3(plane), bounds.center) + plane.w;
    if (distance < -bounds.radius) {
      return false;
    }
  }
  return true;
}

bool MatrixLooksUsable(const Mat4 &matrix) { return matrix != Mat4(1.0f); }

bool ProjectSphereToTiles(const Vec3 &center, float radius,
                          const FrameParams &frame, uint32_t width,
                          uint32_t height, uint32_t tile_size,
                          uint32_t tile_count_x, uint32_t tile_count_y,
                          uint32_t *min_tile_x, uint32_t *min_tile_y,
                          uint32_t *max_tile_x, uint32_t *max_tile_y) {
  if (!min_tile_x || !min_tile_y || !max_tile_x || !max_tile_y || width == 0 ||
      height == 0 || tile_count_x == 0 || tile_count_y == 0 ||
      !MatrixLooksUsable(frame.view_proj)) {
    return false;
  }

  Vec2 min_ndc(std::numeric_limits<float>::max());
  Vec2 max_ndc(std::numeric_limits<float>::lowest());
  bool projected_any = false;
  for (int z = -1; z <= 1; z += 2) {
    for (int y = -1; y <= 1; y += 2) {
      for (int x = -1; x <= 1; x += 2) {
        const Vec3 corner = center + Vec3(x, y, z) * radius;
        const Vec4 clip = frame.view_proj * Vec4(corner, 1.0f);
        if (std::abs(clip.w) < 0.00001f) {
          continue;
        }
        const Vec3 ndc = Vec3(clip) / clip.w;
        if (ndc.z < -0.25f || ndc.z > 1.25f) {
          continue;
        }
        min_ndc = Min(min_ndc, Vec2(ndc));
        max_ndc = Max(max_ndc, Vec2(ndc));
        projected_any = true;
      }
    }
  }
  if (!projected_any) {
    const Vec3 view_center = Vec3(frame.view * Vec4(center, 1.0f));
    if (view_center.z + radius >= 0.0f) {
      *min_tile_x = 0;
      *min_tile_y = 0;
      *max_tile_x = tile_count_x - 1;
      *max_tile_y = tile_count_y - 1;
      return true;
    }
    return false;
  }

  const float min_x = min_ndc.x * 0.5f + 0.5f;
  const float max_x = max_ndc.x * 0.5f + 0.5f;
  const float min_y = 0.5f - max_ndc.y * 0.5f;
  const float max_y = 0.5f - min_ndc.y * 0.5f;
  if (max_x < 0.0f || min_x > 1.0f || max_y < 0.0f || min_y > 1.0f) {
    return false;
  }

  auto to_tile = [&](float normalized, uint32_t pixel_count,
                     uint32_t tile_count) {
    const float pixels =
        std::clamp(normalized, 0.0f, 1.0f) * static_cast<float>(pixel_count);
    return static_cast<uint32_t>(std::min(
        tile_count - 1,
        static_cast<uint32_t>(pixels / static_cast<float>(tile_size))));
  };
  *min_tile_x = to_tile(min_x, width, tile_count_x);
  *max_tile_x = to_tile(max_x, width, tile_count_x);
  *min_tile_y = to_tile(min_y, height, tile_count_y);
  *max_tile_y = to_tile(max_y, height, tile_count_y);
  return true;
}

std::string BuildPipelineCacheKey(const GraphicsPipelineDesc &desc) {
  std::ostringstream key;
  key << desc.vertex_shader << '|' << desc.fragment_shader << '|'
      << desc.topology << '|' << desc.polygon_mode << '|' << desc.cull_mode
      << '|' << desc.front_face << '|' << desc.color_write_mask << '|'
      << desc.dynamic_states << '|'
      << static_cast<uint32_t>(desc.color_attachment_format) << '|'
      << desc.color_attachment_count << '|'
      << static_cast<uint32_t>(desc.depth_attachment_format) << '|'
      << desc.sample_count << '|' << desc.backend_compatibility_bits << '|'
      << static_cast<uint32_t>(desc.render_queue) << '|'
      << desc.depth_test_enable << '|' << desc.depth_write_enable << '|'
      << static_cast<uint32_t>(desc.depth_compare_op) << '|'
      << desc.blend_enable << '|'
      << static_cast<uint32_t>(desc.source_color_blend_factor) << '|'
      << static_cast<uint32_t>(desc.destination_color_blend_factor) << '|'
      << static_cast<uint32_t>(desc.color_blend_op) << '|'
      << static_cast<uint32_t>(desc.source_alpha_blend_factor) << '|'
      << static_cast<uint32_t>(desc.destination_alpha_blend_factor) << '|'
      << static_cast<uint32_t>(desc.alpha_blend_op) << '|'
      << desc.vertex_bindings.size() << '|' << desc.vertex_attributes.size();
  for (const RHIVertexBinding &binding : desc.vertex_bindings) {
    key << '|' << binding.binding << ':' << binding.stride << ':'
        << binding.input_rate;
  }
  for (const RHIVertexAttribute &attribute : desc.vertex_attributes) {
    key << '|' << attribute.location << ':'
        << static_cast<uint32_t>(attribute.semantic) << ':'
        << attribute.semantic_index << ':' << attribute.custom_semantic << ':'
        << attribute.binding << ':' << attribute.offset << ':'
        << static_cast<uint32_t>(attribute.format);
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
    return ShaderTextureDimension::Texture2D;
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
  ShaderLayout layout;
  layout.push_constant_stage_flags = stage_flags;

  const unsigned parameter_count = program_layout->getParameterCount();
  std::unordered_set<uint64_t> descriptor_keys;
  std::unordered_map<uint32_t, std::vector<size_t>> unpaired_textures_by_set;
  for (unsigned i = 0; i < parameter_count; ++i) {
    auto *param = program_layout->getParameterByIndex(i);
    if (!param || !param->getName()) {
      continue;
    }

    const auto category = param->getCategory();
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
    const bool is_push_constant =
        HasParameterCategory(param,
                             slang::ParameterCategory::PushConstantBuffer) ||
        (has_constant_buffer && push_constant_names.find(param->getName()) !=
                                    push_constant_names.end());
    if (is_push_constant) {
      const uint32_t binding = param->getBindingIndex();
      if (stage == RHIShaderStage::Vertex) {
        layout.vertex_push_constant_binding = binding;
      } else if (stage == RHIShaderStage::Fragment) {
        layout.fragment_push_constant_binding = binding;
      } else if (stage == RHIShaderStage::Compute) {
        layout.compute_push_constant_binding = binding;
      }
      ReflectSlangPushConstantFields(param, &layout);
      continue;
    }

    auto *param_type = param->getType();
    if ((has_sampler_state || has_descriptor_slot) &&
        param_type &&
        param_type->getKind() == slang::TypeReflection::Kind::SamplerState) {
      const uint32_t set = static_cast<uint32_t>(
          has_sampler_state
              ? param->getBindingSpace(
                    slang::ParameterCategory::SamplerState)
              : param->getBindingSpace(
                    slang::ParameterCategory::RegisterSpace));
      auto pending = unpaired_textures_by_set.find(set);
      if (pending != unpaired_textures_by_set.end() &&
          !pending->second.empty()) {
        const size_t texture_index = pending->second.front();
        pending->second.erase(pending->second.begin());
        layout.descriptor_bindings[texture_index].sampler_binding =
            static_cast<uint32_t>(has_sampler_state
                ? param->getOffset(slang::ParameterCategory::SamplerState)
                : param->getBindingIndex());
      }
      continue;
    }

    ShaderDescriptorBinding descriptor;
    descriptor.name = param->getName();
    descriptor.id = ParameterId::FromName(descriptor.name);
    const bool is_metal_buffer = backend == RHIBackend::Metal && param_type &&
                                 !IsTextureResource(param_type) &&
                                 (has_shader_resource || has_descriptor_slot ||
                                  has_unordered_access || has_constant_buffer);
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

    if (has_descriptor_slot &&
        param_type &&
        param_type->getKind() == slang::TypeReflection::Kind::ConstantBuffer) {
      descriptor.descriptor_type = RHIDescriptorType::UniformBuffer;
    } else if (has_unordered_access) {
      descriptor.descriptor_type = RHIDescriptorType::ReadWriteStorageBuffer;
    } else if (has_shader_resource || has_descriptor_slot) {
      if (IsWritableResource(param_type)) {
        descriptor.descriptor_type = RHIDescriptorType::ReadWriteStorageBuffer;
      } else {
        descriptor.descriptor_type = RHIDescriptorType::CombinedImageSampler;
      }
      if (!IsTextureResource(param_type) && !IsWritableResource(param_type)) {
        descriptor.descriptor_type = RHIDescriptorType::ReadOnlyStorageBuffer;
      }
      if (descriptor.descriptor_type !=
          RHIDescriptorType::CombinedImageSampler) {
        const uint64_t key =
            (static_cast<uint64_t>(descriptor.set) << 32) |
            (static_cast<uint64_t>(descriptor.descriptor_type) << 24) |
            descriptor.binding;
        if (descriptor_keys.insert(key).second) {
          layout.descriptor_bindings.push_back(std::move(descriptor));
        }
        continue;
      }

      descriptor.descriptor_type = RHIDescriptorType::CombinedImageSampler;
      descriptor.texture_dimension = GetTextureDimension(param_type);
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
      continue;
    }

    const uint64_t key =
        (static_cast<uint64_t>(descriptor.set) << 32) |
        (static_cast<uint64_t>(descriptor.descriptor_type) << 24) |
        descriptor.binding;
    if (descriptor_keys.insert(key).second) {
      layout.descriptor_bindings.push_back(std::move(descriptor));
      if (layout.descriptor_bindings.back().descriptor_type ==
              RHIDescriptorType::CombinedImageSampler &&
          layout.descriptor_bindings.back().sampler_binding == UINT32_MAX) {
        unpaired_textures_by_set[layout.descriptor_bindings.back().set]
            .push_back(layout.descriptor_bindings.size() - 1);
      }
    }
  }

  *out_layout = std::move(layout);
  *out_stage = stage;
  return true;
}

template <typename Handle>
class GenerationalHandleAllocator {
public:
  Handle Allocate() {
    uint32_t index = 0;
    if (!free_indices_.empty()) {
      index = free_indices_.back();
      free_indices_.pop_back();
      live_[index] = true;
    } else {
      index = static_cast<uint32_t>(generations_.size());
      generations_.push_back(1);
      live_.push_back(true);
    }
    return Handle::FromParts(index, generations_[index]);
  }

  bool Release(Handle handle) {
    if (!handle.IsValid() || handle.index >= generations_.size() ||
        !live_[handle.index] ||
        generations_[handle.index] != handle.generation) {
      return false;
    }
    live_[handle.index] = false;
    uint32_t &generation = generations_[handle.index];
    ++generation;
    if (generation == 0) {
      generation = 1;
    }
    free_indices_.push_back(handle.index);
    return true;
  }

  void InvalidateAll() {
    free_indices_.clear();
    for (uint32_t index = 1; index < generations_.size(); ++index) {
      if (live_[index]) {
        live_[index] = false;
        ++generations_[index];
        if (generations_[index] == 0) {
          generations_[index] = 1;
        }
      }
      free_indices_.push_back(index);
    }
  }

private:
  // Index zero is reserved so an ordinary default integer can never be a live
  // renderer resource. Texture index zero remains the backbuffer token.
  std::vector<uint32_t> generations_{0};
  std::vector<bool> live_{false};
  std::vector<uint32_t> free_indices_;
};
} // namespace

struct Renderer::ResourceHandleAllocators {
  GenerationalHandleAllocator<ShaderModuleHandle> shader_modules;
  GenerationalHandleAllocator<ShaderHandle> shaders;
  GenerationalHandleAllocator<MaterialHandle> materials;
  GenerationalHandleAllocator<MeshHandle> meshes;
  GenerationalHandleAllocator<PipelineHandle> pipelines;
  GenerationalHandleAllocator<TextureHandle> textures;
  GenerationalHandleAllocator<BufferHandle> buffers;
  GenerationalHandleAllocator<GaussianHandle> gaussians;

  void InvalidateAll() {
    gaussians.InvalidateAll();
    shader_modules.InvalidateAll();
    shaders.InvalidateAll();
    materials.InvalidateAll();
    meshes.InvalidateAll();
    pipelines.InvalidateAll();
    textures.InvalidateAll();
    buffers.InvalidateAll();
  }
};

size_t PipelineVariantKeyHash::operator()(
    const PipelineVariantKey &key) const noexcept {
  size_t hash = 0;
  HashCombine(&hash, static_cast<size_t>(key.color_attachment_format));
  HashCombine(&hash, key.color_attachment_count);
  HashCombine(&hash, static_cast<size_t>(key.depth_attachment_format));
  HashCombine(&hash, key.sample_count);
  HashCombine(&hash, static_cast<size_t>(key.backend_compatibility_bits));
  HashCombine(&hash, static_cast<size_t>(key.backend_compatibility_bits >> 32));
  for (const RHIVertexBinding &binding : key.vertex_bindings) {
    HashCombine(&hash, binding.binding);
    HashCombine(&hash, binding.stride);
    HashCombine(&hash, binding.input_rate);
  }
  HashCombine(&hash, key.vertex_bindings.size());
  for (const RHIVertexAttribute &attribute : key.vertex_attributes) {
    HashCombine(&hash, attribute.location);
    HashCombine(&hash, static_cast<size_t>(attribute.semantic));
    HashCombine(&hash, attribute.semantic_index);
    HashCombine(&hash, std::hash<std::string>{}(attribute.custom_semantic));
    HashCombine(&hash, attribute.binding);
    HashCombine(&hash, attribute.offset);
    HashCombine(&hash, static_cast<size_t>(attribute.format));
  }
  HashCombine(&hash, key.vertex_attributes.size());
  const RenderState &state = key.render_state;
  HashCombine(&hash, static_cast<size_t>(state.render_queue));
  HashCombine(&hash, state.topology);
  HashCombine(&hash, state.polygon_mode);
  HashCombine(&hash, state.cull_mode);
  HashCombine(&hash, state.front_face);
  HashCombine(&hash, state.color_write_mask);
  HashCombine(&hash, state.depth_test_enable);
  HashCombine(&hash, state.depth_write_enable);
  HashCombine(&hash, static_cast<size_t>(state.depth_compare_op));
  HashCombine(&hash, state.blend_enable);
  HashCombine(&hash, static_cast<size_t>(state.source_color_blend_factor));
  HashCombine(&hash, static_cast<size_t>(state.destination_color_blend_factor));
  HashCombine(&hash, static_cast<size_t>(state.color_blend_op));
  HashCombine(&hash, static_cast<size_t>(state.source_alpha_blend_factor));
  HashCombine(&hash, static_cast<size_t>(state.destination_alpha_blend_factor));
  HashCombine(&hash, static_cast<size_t>(state.alpha_blend_op));
  return hash;
}

struct Renderer::PreparedDrawChunk {
  struct TransparentDraw {
    const DrawCall *draw = nullptr;
    int32_t priority = 0;
    float distance_sq = 0.0f;
    size_t source_index = 0;
  };

  std::vector<const DrawCall *> opaque_draws;
  std::vector<const DrawCall *> skybox_draws;
  std::vector<TransparentDraw> transparent_draws;
  size_t visible_count = 0;
};

struct Renderer::PrepareDrawContext {
  struct JobRange {
    size_t begin = 0;
    size_t end = 0;
    uint32_t chunk_index = 0;
  };

  Renderer *renderer = nullptr;
  LayerMask view_layer_mask = kAllLayers;
  LayerMask pass_layer_mask = kAllLayers;
  const FrameParams *view_frame = nullptr;
  bool frustum_culling = true;
  std::vector<JobRange> jobs;
  std::vector<PreparedDrawChunk> chunks;
  std::vector<PreparedDrawChunk::TransparentDraw> transparent_draws;
  std::vector<const DrawCall *> skybox_draws;
  std::atomic<bool> failed{false};
};

struct Renderer::PreparedBindGroup {
  uint32_t set = 0;
  IRHIBindGroup *group = nullptr;
};

struct Renderer::PreparedDrawCommand {
  IRHIPipeline *pipeline = nullptr;
  IRHIBuffer *vertex_buffer = nullptr;
  IRHIBuffer *index_buffer = nullptr;
  std::vector<PreparedBindGroup> bind_groups;
  std::vector<uint8_t> push_data;
  uint32_t push_stage_flags = 0;
  float viewport_x = 0.0f;
  float viewport_y = 0.0f;
  float viewport_width = 1.0f;
  float viewport_height = 1.0f;
  int32_t scissor_x = 0;
  int32_t scissor_y = 0;
  uint32_t scissor_width = 1;
  uint32_t scissor_height = 1;
  uint32_t element_count = 0;
  uint32_t instance_count = 1;
  uint32_t first_element = 0;
  int32_t vertex_offset = 0;
  uint64_t triangle_count = 0;
  bool indexed = false;
};

struct Renderer::RecordDrawContext {
  struct JobRange {
    size_t begin = 0;
    size_t end = 0;
    IRHICommandBuffer *command_buffer = nullptr;
  };

  Renderer *renderer = nullptr;
  const std::vector<PreparedDrawCommand> *draws = nullptr;
  std::vector<JobRange> jobs;
  std::atomic<bool> failed{false};
};

struct Renderer::SecondaryFramePool {
  std::vector<std::unique_ptr<IRHICommandBuffer>> command_buffers;
  size_t cursor = 0;
};

struct Renderer::AutoInstanceScratch {
  struct Batch {
    DrawCall representative;
    std::vector<InstanceData> instances;
    size_t packed_instance_index = 0;
    bool active = false;
    bool emitted = false;
  };

  static constexpr size_t kInvalidBatchIndex =
      std::numeric_limits<size_t>::max();

  void Reset(size_t draw_count) {
    batch_count = 0;
    // Material hashes include frame-varying overrides such as shadow matrices
    // and skinning-buffer bindings. Keeping every historical key while merely
    // clearing its candidate vector made this map grow for the lifetime of the
    // renderer, and every subsequent reset walked all old keys. The scratch
    // table is only valid for one batching operation, so discard its keys.
    batch_candidates.clear();
    batch_by_draw.resize(draw_count);
    std::fill(batch_by_draw.begin(), batch_by_draw.end(),
              kInvalidBatchIndex);
    pipeline_by_material.clear();
    packed_instances.clear();
  }

  size_t AddBatch(const DrawCall &representative) {
    const size_t index = batch_count++;
    if (index == batches.size()) {
      batches.emplace_back();
    }
    Batch &batch = batches[index];
    batch.representative = representative;
    batch.instances.clear();
    batch.packed_instance_index = 0;
    batch.active = false;
    batch.emitted = false;
    return index;
  }

  std::vector<Batch> batches;
  size_t batch_count = 0;
  std::unordered_map<AutoInstanceBatchKey, std::vector<size_t>,
                     AutoInstanceBatchKeyHash>
      batch_candidates;
  std::vector<size_t> batch_by_draw;
  std::unordered_map<MaterialHandle, PipelineHandle> pipeline_by_material;
  std::vector<InstanceData> packed_instances;
};

class Renderer::RenderWorkerPool {
public:
  enum class WorkKind : uint8_t {
    PrepareVisibility,
    RecordCommands,
  };

  struct WorkItem {
    Renderer *renderer = nullptr;
    void *context = nullptr;
    uint32_t job_index = 0;
    WorkKind kind = WorkKind::PrepareVisibility;
  };

  struct Completion {
    void *context = nullptr;
    uint32_t job_index = 0;
    bool success = false;
    WorkKind kind = WorkKind::PrepareVisibility;
  };

  explicit RenderWorkerPool(uint32_t worker_count)
      : worker_count_(worker_count) {
    workers_.reserve(worker_count_);
    for (uint32_t i = 0; i < worker_count_; ++i) {
      workers_.emplace_back([this]() { WorkerLoop(); });
    }
  }

  ~RenderWorkerPool() { Stop(); }

  RenderWorkerPool(const RenderWorkerPool &) = delete;
  RenderWorkerPool &operator=(const RenderWorkerPool &) = delete;

  uint32_t WorkerCount() const { return worker_count_; }

  bool Enqueue(const WorkItem &item) { return work_queue_.TryPush(item); }

  bool TryPopCompletion(Completion *completion) {
    return completion_queue_.TryPop(completion);
  }

  bool TryExecuteOneOnCallingThread() {
    WorkItem item;
    if (!work_queue_.TryPop(&item)) {
      return false;
    }
    Execute(item);
    return true;
  }

  size_t QueueApproxSize() const { return work_queue_.ApproxSize(); }

  void Stop() {
    const bool was_stopped = stop_.exchange(true, std::memory_order_release);
    if (was_stopped) {
      return;
    }
    for (std::thread &worker : workers_) {
      if (worker.joinable()) {
        worker.join();
      }
    }
    workers_.clear();
  }

private:
  void WorkerLoop() {
    uint32_t idle_iterations = 0;
    while (!stop_.load(std::memory_order_acquire)) {
      WorkItem item;
      if (work_queue_.TryPop(&item)) {
        idle_iterations = 0;
        Execute(item);
        continue;
      }

      ++idle_iterations;
      if (idle_iterations < 64) {
        std::this_thread::yield();
      } else {
        idle_iterations = 64;
        std::this_thread::sleep_for(std::chrono::microseconds(50));
      }
    }
  }

  void Execute(const WorkItem &item) {
    bool success = false;
    if (item.renderer && item.context) {
      switch (item.kind) {
      case WorkKind::PrepareVisibility:
        success = item.renderer->ExecutePrepareDrawJob(
            static_cast<PrepareDrawContext *>(item.context), item.job_index);
        break;
      case WorkKind::RecordCommands:
        success = item.renderer->ExecuteRecordDrawJob(
            static_cast<RecordDrawContext *>(item.context), item.job_index);
        break;
      }
    }
    Completion completion{
        .context = item.context,
        .job_index = item.job_index,
        .success = success,
        .kind = item.kind,
    };
    while (!completion_queue_.TryPush(completion)) {
      std::this_thread::yield();
    }
  }

  static constexpr size_t kQueueCapacity = 8192;
  LockFreeQueue<WorkItem, kQueueCapacity> work_queue_;
  LockFreeQueue<Completion, kQueueCapacity> completion_queue_;
  std::vector<std::thread> workers_;
  std::atomic<bool> stop_{false};
  uint32_t worker_count_ = 0;
};

Renderer::Renderer()
    : handle_allocators_(std::make_unique<ResourceHandleAllocators>()) {
  LOG_INFO("Renderer constructed");
}

Renderer::Renderer(const ResourceLocator &resource_locator)
    : resource_locator_(&resource_locator),
      handle_allocators_(std::make_unique<ResourceHandleAllocators>()) {
  LOG_INFO("Renderer constructed with resource locator");
}

Renderer::~Renderer() { gaussian_renderer_.reset(); LOG_INFO("Renderer destroyed"); }

GaussianHandle Renderer::AllocateGaussianHandle() { return handle_allocators_->gaussians.Allocate(); }
void Renderer::ReleaseGaussianHandle(GaussianHandle handle) { handle_allocators_->gaussians.Release(handle); }

bool Renderer::Initialize(IRHIDevice *device, IRHISwapchain *swapchain,
                          const ResourceLocator &resource_locator) {
  if (!device || !swapchain) {
    LOG_ERROR("Invalid device or swapchain for renderer initialization");
    return false;
  }

  device_ = device;
  swapchain_ = swapchain;
  resource_locator_ = &resource_locator;

  // Transient per-frame bind groups are allocated per draw and freed
  // when the frame slot fence completes. Multi-pass scenes need enough
  // headroom for scene, shadow, post, and UI draws in the same slot.
  constexpr uint32_t kTransientBindGroupPoolSize = 65536;
  bind_group_pool_ = CreateRHIBindGroupPool(
      device_, kTransientBindGroupPoolSize,
      {RHIDescriptorType::CombinedImageSampler,
       RHIDescriptorType::UniformBuffer,
       RHIDescriptorType::ReadOnlyStorageBuffer,
       RHIDescriptorType::ReadWriteStorageBuffer});
  if (!bind_group_pool_) {
    LOG_ERROR("Failed to create bind-group pool");
    return false;
  }

  // Initialize default vertex layout
  CreateDefaultVertexLayout(default_vertex_binding_,
                            default_vertex_attributes_);
  default_layout_initialized_ = true;

  const Mat4 identity_joint(1.0f);
  default_skinning_buffer_ = CreateBuffer({
      .size = sizeof(identity_joint),
      .usage = RHIBufferUsage::Storage,
      .structure_stride = sizeof(Mat4),
      .memory_class = RHIMemoryClass::GpuOnly,
      .initial_data = &identity_joint,
      .debug_name = "Default skinning buffer",
  });
  if (default_skinning_buffer_ == INVALID_BUFFER) {
    LOG_ERROR("Failed to create default skinning buffer");
    return false;
  }

  const InstanceData identity_instance{};
  default_instance_buffer_ = CreateBuffer({
      .size = sizeof(identity_instance),
      .usage = RHIBufferUsage::Storage,
      .structure_stride = sizeof(InstanceData),
      .memory_class = RHIMemoryClass::GpuOnly,
      .initial_data = &identity_instance,
      .debug_name = "Default instance buffer",
  });
  if (default_instance_buffer_ == INVALID_BUFFER) {
    LOG_ERROR("Failed to create default instance buffer");
    return false;
  }

  const uint8_t white_pixel[4] = {255, 255, 255, 255};
  fallback_texture_2d_ =
      CreateRHITexture(device_, 1, 1, RHIFormat::R8G8B8A8_UNORM,
                       RHITextureUsage::Sampled, white_pixel);
  CubeMapFaceData fallback_faces[6];
  for (auto &face : fallback_faces) {
    face.data = white_pixel;
    face.width = 1;
    face.height = 1;
  }
  fallback_texture_cube_ =
      CreateRHICubeMap(device_, 1, RHIFormat::R8G8B8A8_UNORM,
                       RHITextureUsage::Sampled, 1, fallback_faces);
  RHISamplerDesc fallback_sampler_desc;
  fallback_sampler_desc.min_filter = RHISamplerFilter::Linear;
  fallback_sampler_desc.mag_filter = RHISamplerFilter::Linear;
  fallback_sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
  fallback_sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
  fallback_sampler_desc.address_mode_w = RHISamplerAddressMode::ClampToEdge;
  fallback_sampler_ = CreateRHISampler(device_, fallback_sampler_desc);
  if (!fallback_texture_2d_ || !fallback_texture_cube_ || !fallback_sampler_) {
    LOG_ERROR("Failed to create fallback texture resources");
    return false;
  }

  const ShaderAssetLoadResult error_shader_asset =
      LoadShaderAsset(resource_locator, "engine://shaders/error.leshader");
  if (!error_shader_asset) {
    LOG_ERROR("Failed to load built-in error Shader: {}",
              error_shader_asset.message);
    return false;
  }
  error_shader_ = CreateShader(error_shader_asset.desc);
  if (error_shader_ == INVALID_SHADER) {
    LOG_ERROR("Failed to create built-in error Shader");
    return false;
  }

  presentation_vertex_ = LoadShaderModule(
      "engine://shaders/post_processing/fullscreen.vert.slang", "main");
  presentation_fragment_ = LoadShaderModule(
      "engine://shaders/post_processing/present.frag.slang", "main");
  depth_snapshot_fragment_ = LoadShaderModule(
      "engine://shaders/post_processing/depth_snapshot.frag.slang", "main");
  GraphicsPipelineDesc presentation_desc;
  presentation_desc.vertex_shader = presentation_vertex_;
  presentation_desc.fragment_shader = presentation_fragment_;
  presentation_desc.cull_mode = CullMode::None;
  presentation_desc.color_attachment_format = RHIFormat::R8G8B8A8_UNORM;
  presentation_desc.depth_attachment_format = RHIFormat::Undefined;
  presentation_desc.depth_test_enable = false;
  presentation_desc.depth_write_enable = false;
  presentation_pipeline_ = CreateGraphicsTechnique(presentation_desc);
  GraphicsPipelineDesc depth_snapshot_desc = presentation_desc;
  depth_snapshot_desc.fragment_shader = depth_snapshot_fragment_;
  depth_snapshot_desc.color_attachment_format = RHIFormat::R32_SFLOAT;
  depth_snapshot_pipeline_ = CreateGraphicsTechnique(depth_snapshot_desc);
  if (presentation_vertex_ == INVALID_SHADER_MODULE ||
      presentation_fragment_ == INVALID_SHADER_MODULE ||
      depth_snapshot_fragment_ == INVALID_SHADER_MODULE ||
      presentation_pipeline_ == INVALID_TECHNIQUE ||
      depth_snapshot_pipeline_ == INVALID_TECHNIQUE) {
    spdlog::error(
        "Built-in pipeline initialization failed: presentation_vertex={}, "
        "presentation_fragment={}, depth_snapshot_fragment={}, "
        "presentation_pipeline={}, depth_snapshot_pipeline={}",
        presentation_vertex_.ToPacked(), presentation_fragment_.ToPacked(),
        depth_snapshot_fragment_.ToPacked(),
        presentation_pipeline_.pipeline.ToPacked(),
        depth_snapshot_pipeline_.pipeline.ToPacked());
    LOG_ERROR("Failed to create built-in presentation/depth snapshot pipeline");
    return false;
  }

  LOG_INFO("Renderer initialized successfully");
  return true;
}

void Renderer::SetRenderGraphTransientPoolPolicy(
    RenderGraphTransientPoolPolicy policy) {
  transient_pool_policy_ = policy;
  PruneTransientResourcePool();
}

RenderGraphTransientPoolTelemetry
Renderer::GetRenderGraphTransientPoolTelemetry() const {
  RenderGraphTransientPoolTelemetry telemetry;
  telemetry.policy = transient_pool_policy_;
  telemetry.free_texture_count = free_transient_textures_.size();
  telemetry.free_texture_bytes = free_transient_texture_bytes_;
  telemetry.free_buffer_count = free_transient_buffers_.size();
  telemetry.free_buffer_bytes = free_transient_buffer_bytes_;
  telemetry.release_serial = transient_pool_release_serial_;
  telemetry.texture_allocations = transient_texture_allocations_;
  telemetry.texture_reuses = transient_texture_reuses_;
  telemetry.texture_oversized_reuses = transient_texture_oversized_reuses_;
  telemetry.texture_sampled_oversized_reuse_rejections =
      transient_texture_sampled_oversized_reuse_rejections_;
  telemetry.texture_evictions = transient_texture_evictions_;
  telemetry.buffer_allocations = transient_buffer_allocations_;
  telemetry.buffer_reuses = transient_buffer_reuses_;
  telemetry.buffer_oversized_reuses = transient_buffer_oversized_reuses_;
  telemetry.buffer_evictions = transient_buffer_evictions_;

  for (const FrameTransientResources &resources : frame_transient_resources_) {
    telemetry.in_flight_texture_count += resources.textures.size();
    for (const PooledTransientTexture &texture : resources.textures) {
      telemetry.in_flight_texture_bytes += texture.estimated_bytes;
    }
    telemetry.in_flight_buffer_count += resources.buffers.size();
    for (const PooledTransientBuffer &buffer : resources.buffers) {
      telemetry.in_flight_buffer_bytes += buffer.estimated_bytes;
    }
  }

  return telemetry;
}

void Renderer::SetRenderThreadingConfig(RenderThreadingConfig config) {
  if (config.min_draws_per_job == 0) {
    config.min_draws_per_job = 1;
  }
  if (config.max_jobs_per_pass == 0) {
    config.max_jobs_per_pass = 1;
  }
  if (config.min_draws_per_recording_job == 0) {
    config.min_draws_per_recording_job = 1;
  }
  if (config.max_secondary_command_buffers_per_pass == 0) {
    config.max_secondary_command_buffers_per_pass = 1;
  }
  const bool worker_shape_changed =
      render_threading_config_.worker_count != config.worker_count ||
      render_threading_config_.enabled != config.enabled;
  render_threading_config_ = config;
  if (!render_threading_config_.enabled) {
    DestroyRenderWorkerPool();
  } else if (worker_shape_changed) {
    DestroyRenderWorkerPool();
  }
}

void Renderer::SetMultithreadedRenderingEnabled(bool enabled) {
  RenderThreadingConfig config = render_threading_config_;
  config.enabled = enabled;
  SetRenderThreadingConfig(config);
}

void Renderer::Cleanup() {
  gaussian_renderer_.reset();
  DestroyRenderWorkerPool();
  prepare_draw_context_.reset();
  record_draw_context_.reset();
  secondary_frame_pools_.clear();
  auto_instance_scratch_.reset();
  bind_group_pool_.reset();
  fallback_sampler_.reset();
  fallback_texture_cube_.reset();
  fallback_texture_2d_.reset();

  material_shaders_.clear();
  materials_.clear();
  material_instances_.clear();
  retired_material_shaders_.clear();
  error_shader_ = INVALID_SHADER;
  presentation_vertex_ = INVALID_SHADER_MODULE;
  presentation_fragment_ = INVALID_SHADER_MODULE;
  depth_snapshot_fragment_ = INVALID_SHADER_MODULE;
  presentation_pipeline_ = INVALID_TECHNIQUE;
  aperture_resolve_ = INVALID_TECHNIQUE;
  still_target_ = INVALID_TEXTURE;
  still_photo_.reset();
  depth_snapshot_pipeline_ = INVALID_TECHNIQUE;
  shader_diagnostics_.clear();
  for (auto &[handle, resource] : pipelines_) {
    resource.pipeline.reset();
  }
  pipelines_.clear();
  pipeline_cache_.clear();

  for (auto &[handle, resource] : meshes_) {
    resource.vertex_buffer.reset();
    resource.index_buffer.reset();
  }
  meshes_.clear();

  for (auto &[handle, resource] : shaders_) {
    resource.shader.reset();
  }
  shaders_.clear();
  shader_reflection_cache_.clear();

  DestroyTransientResourcePool();
  DestroyGpuTimestampResources();
  textures_.clear();
  retired_textures_.clear();
  buffers_.clear();
  retired_buffers_.Clear();
  default_skinning_buffer_ = INVALID_BUFFER;
  default_instance_buffer_ = INVALID_BUFFER;
  forward_plus_frame_buffer_ = INVALID_BUFFER;
  forward_plus_lights_buffer_ = INVALID_BUFFER;
  forward_plus_tiles_buffer_ = INVALID_BUFFER;
  forward_plus_indices_buffer_ = INVALID_BUFFER;
  forward_plus_frame_capacity_ = 0;
  forward_plus_lights_capacity_ = 0;
  forward_plus_tiles_capacity_ = 0;
  forward_plus_indices_capacity_ = 0;
  current_frame_data_ = nullptr;
  frame_bind_groups_.clear();

  device_ = nullptr;
  swapchain_ = nullptr;
  default_layout_initialized_ = false;
  handle_allocators_->InvalidateAll();

  LOG_DEBUG("Renderer resources cleaned up");
}

void Renderer::ResetBindGroupPool(uint32_t frame_index) {
  current_frame_slot_ = frame_index;
  if (frame_index >= secondary_frame_pools_.size()) {
    secondary_frame_pools_.resize(frame_index + 1);
  }
  secondary_frame_pools_[frame_index].cursor = 0;
  // Free all bind groups that were allocated for the given frame slot.
  // By the time this is called (after fence wait), the GPU has finished
  // executing the command buffer that used these groups.
  if (frame_index < frame_bind_groups_.size()) {
    if (bind_group_pool_) {
      for (const auto &bind_group : frame_bind_groups_[frame_index]) {
        bind_group_pool_->FreeBindGroup(bind_group.get());
      }
    }
    frame_bind_groups_[frame_index].clear();
  }
  CollectFrameGpuTimestamps(frame_index);
  ReleaseFrameTransientResources(frame_index);
  ReleaseRetiredShaderResources(frame_index);
  retired_buffers_.Complete(frame_index);
  for (auto& entry : retired_textures_) entry.retirement.Complete(frame_index);
  std::erase_if(retired_textures_, [](const RetiredTextureResource& entry) {
    return entry.retirement.IsReady();
  });
}

void Renderer::WaitIdle() {
  if (device_) {
    device_->WaitIdle();
  }
  retired_buffers_.Clear();
  retired_textures_.clear();
}

void Renderer::EnsureRenderWorkerPool() {
  if (!render_threading_config_.enabled) {
    return;
  }
  uint32_t desired_workers = render_threading_config_.worker_count;
  if (desired_workers == 0) {
    const uint32_t hardware_threads = std::thread::hardware_concurrency();
    desired_workers = hardware_threads > 2 ? hardware_threads - 2 : 1;
  }
  desired_workers = std::max(1u, desired_workers);
  if (render_worker_pool_ &&
      render_worker_pool_->WorkerCount() == desired_workers) {
    return;
  }
  DestroyRenderWorkerPool();
  render_worker_pool_ = std::make_unique<RenderWorkerPool>(desired_workers);
}

void Renderer::DestroyRenderWorkerPool() {
  if (render_worker_pool_) {
    render_worker_pool_->Stop();
    render_worker_pool_.reset();
  }
}

ShaderModuleHandle Renderer::LoadShaderModule(
    const std::string &resource_identifier, const std::string &entry_point,
    const std::vector<RHIShaderDefine> &defines, bool force_runtime_compile) {
  if (!device_ || !resource_locator_) {
    LOG_ERROR("Renderer not initialized");
    return INVALID_SHADER_MODULE;
  }

  const ResourceLocation location =
      resource_locator_->Resolve(resource_identifier);
  if (!location.IsValid()) {
    LOG_ERROR("Unable to resolve shader: {}",
              ResourceLocator::Describe(location));
    return INVALID_SHADER_MODULE;
  }
  const std::string file_path = PathToUtf8(location.physical_path);

  ShaderLayout layout;
  RHIShaderStage stage = RHIShaderStage::Vertex;
  if (!ReflectShaderModuleLayout(resource_identifier, entry_point, &layout,
                                 &stage, defines)) {
    LOG_ERROR("Failed to reflect shader with Slang: {}", resource_identifier);
    return INVALID_SHADER_MODULE;
  }

  RHIShaderArtifact artifact;
  artifact.stage = stage;
  artifact.target = ShaderTargetForBackend(device_->GetBackend());
  artifact.source_path = file_path;
  artifact.entry_point = entry_point;
  artifact.defines = defines;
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
      LOG_ERROR("Failed to compile shader '{}': {}", resource_identifier,
                compilation.message);
      return INVALID_SHADER_MODULE;
    }
    artifact.binary = std::move(compilation.value);
    artifact.artifact_path = PathToUtf8(cache_path);
    if (artifact.binary.empty()) {
      return INVALID_SHADER_MODULE;
    }
  }
  const std::string artifact_cache_key =
      BuildRHIShaderArtifactCacheKey(artifact);

  auto shader = CreateRHIShader(device_, artifact);
  if (!shader || !shader->IsValid()) {
    LOG_ERROR("Failed to load shader artifact: source={}, artifact={}",
              artifact.source_path, artifact.artifact_path);
    return INVALID_SHADER_MODULE;
  }

  const ShaderModuleHandle handle =
      handle_allocators_->shader_modules.Allocate();
  shaders_[handle] =
      ShaderModuleResource{.shader = std::move(shader),
                           .source_path = file_path,
                           .entry_point = entry_point,
                           .artifact_cache_key = artifact_cache_key,
                           .layout = std::move(layout)};

  LOG_DEBUG("Shader loaded: {} (handle={}, artifact_key={})", file_path,
            handle.ToPacked(), artifact_cache_key);
  return handle;
}

void Renderer::DestroyShaderModule(ShaderModuleHandle shader) {
  auto it = shaders_.find(shader);
  if (it != shaders_.end()) {
    it->second.shader.reset();
    shaders_.erase(it);
    handle_allocators_->shader_modules.Release(shader);
    LOG_DEBUG("Shader destroyed: handle={}", shader.ToPacked());
  }
}

ShaderHandle Renderer::CreateShader(const ShaderDesc &desc) {
  if (desc.name.empty() || desc.passes.empty()) {
    LOG_ERROR("Shader requires a name and at least one pass");
    return INVALID_SHADER;
  }

  std::unordered_set<std::string> property_names;
  std::unordered_map<ParameterId, std::string, ParameterIdHash> property_ids;
  for (const ShaderPropertyDesc &property : desc.properties) {
    if (property.name.empty() || property.type == ShaderPropertyType::Unknown ||
        !property_names.insert(property.name).second) {
      LOG_ERROR("Shader '{}' has invalid property declarations", desc.name);
      return INVALID_SHADER;
    }
    const ParameterId id = ParameterId::FromName(property.name);
    const auto [id_it, inserted] = property_ids.emplace(id, property.name);
    if (!inserted && id_it->second != property.name) {
      LOG_ERROR("Shader '{}' has a ParameterId collision between '{}' and '{}'",
                desc.name, id_it->second, property.name);
      return INVALID_SHADER;
    }
  }
  std::unordered_set<std::string> keywords;
  for (const std::string &keyword : desc.keywords) {
    if (keyword.empty() || !keywords.insert(keyword).second) {
      LOG_ERROR("Shader '{}' has invalid keyword declarations", desc.name);
      return INVALID_SHADER;
    }
  }

  MaterialShaderResource resource;
  resource.desc = desc;
  for (ShaderPropertyDesc &property : resource.desc.properties) {
    property.id = ParameterId::FromName(property.name);
  }
  resource.passes.reserve(desc.passes.size());
  std::vector<ShaderLayout> pass_layouts;
  pass_layouts.reserve(desc.passes.size());
  for (const ShaderPassDesc &pass : desc.passes) {
    if (pass.name.empty() || pass.vertex.resource_identifier.empty()) {
      LOG_ERROR("Shader '{}' contains an invalid pass", desc.name);
      return INVALID_SHADER;
    }
    for (const auto &existing : resource.passes) {
      if (existing.desc.name == pass.name ||
          (pass.type != ShaderPassType::Custom &&
           existing.desc.type == pass.type)) {
        LOG_ERROR("Shader '{}' has duplicate pass name or semantic: '{}'",
                  desc.name, pass.name);
        return INVALID_SHADER;
      }
    }

    ShaderLayout vertex_layout;
    ShaderLayout fragment_layout;
    RHIShaderStage vertex_stage = RHIShaderStage::Vertex;
    RHIShaderStage fragment_stage = RHIShaderStage::Fragment;
    if (!ReflectShaderModuleLayout(pass.vertex.resource_identifier,
                                   pass.vertex.entry_point, &vertex_layout,
                                   &vertex_stage) ||
        vertex_stage != RHIShaderStage::Vertex ||
        (!pass.fragment.resource_identifier.empty() &&
         (!ReflectShaderModuleLayout(pass.fragment.resource_identifier,
                                     pass.fragment.entry_point,
                                     &fragment_layout, &fragment_stage) ||
          fragment_stage != RHIShaderStage::Fragment))) {
      LOG_ERROR("Failed to validate pass '{}' for Shader '{}'", pass.name,
                desc.name);
      return INVALID_SHADER;
    }
    resource.passes.push_back({.desc = pass});
    pass_layouts.push_back(
        pass.fragment.resource_identifier.empty()
            ? vertex_layout
            : MergeShaderLayouts(vertex_layout, fragment_layout));
  }

  std::string property_error;
  if (!ValidateShaderPropertyLayouts(desc, pass_layouts, &property_error)) {
    LOG_ERROR("Shader '{}': {}", desc.name, property_error);
    return INVALID_SHADER;
  }

  const ShaderHandle handle = handle_allocators_->shaders.Allocate();
  material_shaders_.emplace(handle, std::move(resource));
  LOG_DEBUG("Shader created: {} (handle={})", desc.name, handle.ToPacked());
  return handle;
}

PipelineVariantKey Renderer::BuildPipelineVariantKey(
    RHIFormat color_format, uint32_t color_attachment_count,
    bool has_depth, const GraphicsPipelineDesc *pipeline_desc) const {
  PipelineVariantKey key;
  // The target's RHI format is already the backend-independent pipeline
  // identity. Preserve it exactly: narrowing through a hand-maintained
  // whitelist can create a PSO whose RTV format differs from the attachment.
  key.color_attachment_format = color_format;
  key.color_attachment_count = color_attachment_count;
  key.depth_attachment_format =
      has_depth ? (pipeline_desc && pipeline_desc->depth_attachment_format !=
                                        RHIFormat::Undefined
                       ? pipeline_desc->depth_attachment_format
                       : RHIFormat::D32_SFLOAT)
                : RHIFormat::Undefined;
  if (pipeline_desc && !pipeline_desc->vertex_bindings.empty()) {
    key.vertex_bindings = pipeline_desc->vertex_bindings;
  } else {
    key.vertex_bindings.push_back(default_vertex_binding_);
  }
  if (pipeline_desc && !pipeline_desc->vertex_attributes.empty()) {
    key.vertex_attributes = pipeline_desc->vertex_attributes;
  } else {
    key.vertex_attributes = default_vertex_attributes_;
  }
  key.sample_count =
      pipeline_desc ? std::max(1u, pipeline_desc->sample_count) : 1u;
  key.backend_compatibility_bits =
      pipeline_desc && pipeline_desc->backend_compatibility_bits != 0
          ? pipeline_desc->backend_compatibility_bits
          : (device_ ? (1ull << static_cast<uint32_t>(device_->GetBackend()))
                     : 0ull);
  if (pipeline_desc) {
    RenderState &state = key.render_state;
    state.render_queue = pipeline_desc->render_queue;
    state.topology = pipeline_desc->topology;
    state.polygon_mode = pipeline_desc->polygon_mode;
    state.cull_mode = pipeline_desc->cull_mode;
    state.front_face = pipeline_desc->front_face;
    state.color_write_mask = pipeline_desc->color_write_mask;
    state.depth_test_enable = pipeline_desc->depth_test_enable;
    state.depth_write_enable = pipeline_desc->depth_write_enable;
    state.depth_compare_op = pipeline_desc->depth_compare_op;
    state.blend_enable = pipeline_desc->blend_enable;
    state.source_color_blend_factor = pipeline_desc->source_color_blend_factor;
    state.destination_color_blend_factor =
        pipeline_desc->destination_color_blend_factor;
    state.color_blend_op = pipeline_desc->color_blend_op;
    state.source_alpha_blend_factor = pipeline_desc->source_alpha_blend_factor;
    state.destination_alpha_blend_factor =
        pipeline_desc->destination_alpha_blend_factor;
    state.alpha_blend_op = pipeline_desc->alpha_blend_op;
  }
  return key;
}

PipelineHandle Renderer::ResolveShaderPassVariant(
    MaterialShaderResource &shader, MaterialShaderResource::Pass &pass,
    const std::vector<std::string> &keywords, const RenderState &render_state,
    const PipelineVariantKey &pipeline_key) {
  std::vector<std::string> normalized;
  std::string keyword_error;
  if (!NormalizeShaderKeywords(shader.desc.keywords, keywords, &normalized,
                               &keyword_error)) {
    LOG_ERROR("Shader '{}': {}", shader.desc.name, keyword_error);
    return INVALID_PIPELINE;
  }
  std::string key = BuildShaderKeywordVariantKey(normalized);
  auto existing = pass.variants.find(key);
  if (existing == pass.variants.end()) {
    std::vector<RHIShaderDefine> defines;
    defines.reserve(normalized.size());
    for (const std::string &keyword : normalized) {
      defines.push_back({keyword, "1"});
    }

    MaterialShaderResource::Pass::Variant variant;
    const ShaderModuleHandle vertex = LoadShaderModule(
        pass.desc.vertex.resource_identifier, pass.desc.vertex.entry_point,
        defines, shader.version > 1);
    const ShaderModuleHandle fragment =
        pass.desc.fragment.resource_identifier.empty()
            ? INVALID_SHADER_MODULE
            : LoadShaderModule(pass.desc.fragment.resource_identifier,
                               pass.desc.fragment.entry_point, defines,
                               shader.version > 1);
    if (vertex == INVALID_SHADER_MODULE ||
        (!pass.desc.fragment.resource_identifier.empty() &&
         fragment == INVALID_SHADER_MODULE)) {
      if (vertex != INVALID_SHADER_MODULE) {
        DestroyShaderModule(vertex);
      }
      if (fragment != INVALID_SHADER_MODULE) {
        DestroyShaderModule(fragment);
      }
      return INVALID_PIPELINE;
    }
    variant.modules.push_back(vertex);
    if (fragment != INVALID_SHADER_MODULE) {
      variant.modules.push_back(fragment);
    }
    existing = pass.variants.emplace(std::move(key), std::move(variant)).first;
  }

  MaterialShaderResource::Pass::Variant &variant = existing->second;
  PipelineVariantKey material_pipeline_key = pipeline_key;
  material_pipeline_key.render_state = render_state;
  const auto pipeline_existing = variant.pipelines.find(material_pipeline_key);
  if (pipeline_existing != variant.pipelines.end()) {
    return pipeline_existing->second;
  }

  GraphicsPipelineDesc pipeline_desc;
  pipeline_desc.vertex_shader = variant.modules.front();
  pipeline_desc.fragment_shader =
      variant.modules.size() > 1 ? variant.modules[1] : INVALID_SHADER_MODULE;
  pipeline_desc.color_attachment_format = pipeline_key.color_attachment_format;
  pipeline_desc.color_attachment_count = pipeline_key.color_attachment_count;
  pipeline_desc.depth_attachment_format = pipeline_key.depth_attachment_format;
  pipeline_desc.vertex_bindings = pipeline_key.vertex_bindings;
  pipeline_desc.vertex_attributes = pipeline_key.vertex_attributes;
  pipeline_desc.sample_count = pipeline_key.sample_count;
  pipeline_desc.backend_compatibility_bits =
      pipeline_key.backend_compatibility_bits;
  pipeline_desc.render_queue = render_state.render_queue;
  const RenderState &state = render_state;
  pipeline_desc.topology = state.topology;
  pipeline_desc.polygon_mode = state.polygon_mode;
  pipeline_desc.cull_mode = state.cull_mode;
  pipeline_desc.front_face = state.front_face;
  pipeline_desc.color_write_mask = state.color_write_mask;
  pipeline_desc.depth_test_enable = state.depth_test_enable;
  pipeline_desc.depth_write_enable = state.depth_write_enable;
  pipeline_desc.depth_compare_op = state.depth_compare_op;
  pipeline_desc.blend_enable = state.blend_enable;
  pipeline_desc.source_color_blend_factor = state.source_color_blend_factor;
  pipeline_desc.destination_color_blend_factor =
      state.destination_color_blend_factor;
  pipeline_desc.color_blend_op = state.color_blend_op;
  pipeline_desc.source_alpha_blend_factor = state.source_alpha_blend_factor;
  pipeline_desc.destination_alpha_blend_factor =
      state.destination_alpha_blend_factor;
  pipeline_desc.alpha_blend_op = state.alpha_blend_op;
  if (pipeline_key.depth_attachment_format == RHIFormat::Undefined) {
    pipeline_desc.depth_test_enable = false;
    pipeline_desc.depth_write_enable = false;
  }
  const PipelineHandle pipeline = CreateGraphicsPipeline(pipeline_desc);
  if (pipeline == INVALID_PIPELINE) {
    return INVALID_PIPELINE;
  }
  variant.pipelines.emplace(material_pipeline_key, pipeline);
  return pipeline;
}

PipelineHandle Renderer::GetMaterialPassPipeline(MaterialHandle material,
                                                 ShaderPassType pass_type) {
  Material resolved;
  if (!ResolveMaterialResource(material, &resolved)) {
    return INVALID_PIPELINE;
  }
  auto found = material_shaders_.find(resolved.GetShader());
  if (found == material_shaders_.end()) {
    return INVALID_PIPELINE;
  }
  for (auto &pass : found->second.passes) {
    if (pass.desc.type == pass_type) {
      return ResolveShaderPassVariant(
          found->second, pass, resolved.GetEnabledKeywords(),
          resolved.GetRenderState(),
          BuildPipelineVariantKey(RHIFormat::B8G8R8A8_SRGB, 1, true));
    }
  }
  return INVALID_PIPELINE;
}

const ShaderDesc *Renderer::GetShaderDesc(ShaderHandle shader) const {
  const auto found = material_shaders_.find(shader);
  return found == material_shaders_.end() ? nullptr : &found->second.desc;
}

uint64_t Renderer::GetShaderVersion(ShaderHandle shader) const {
  const auto found = material_shaders_.find(shader);
  return found == material_shaders_.end() ? 0 : found->second.version;
}

MaterialHandle Renderer::CreateMaterialResource(const Material &material) {
  const MaterialHandle handle = handle_allocators_->materials.Allocate();
  materials_.emplace(handle, material);
  if (!UpdateMaterialResource(handle, material)) {
    materials_.erase(handle);
    handle_allocators_->materials.Release(handle);
    return INVALID_MATERIAL;
  }
  return handle;
}

bool Renderer::UpdateMaterialResource(MaterialHandle handle,
                                      const Material &material) {
  auto found = materials_.find(handle);
  if (found == materials_.end()) {
    return false;
  }
  Material normalized = material;
  const auto shader = material_shaders_.find(material.GetShader());
  if (shader != material_shaders_.end()) {
    MaterialParameters migrated;
    MaterialSchemaMigrationReport report;
    std::string diagnostic;
    if (!MigrateShaderMaterialParameters(shader->second.desc,
                                         material.GetParameters(), &migrated,
                                         &report, &diagnostic)) {
      return false;
    }
    normalized.GetParameters() = std::move(migrated);
    normalized.SetShaderVersion(shader->second.version);
    const std::vector<std::string> enabled = normalized.GetEnabledKeywords();
    for (const std::string &keyword : enabled) {
      if (std::find(shader->second.desc.keywords.begin(),
                    shader->second.desc.keywords.end(),
                    keyword) == shader->second.desc.keywords.end()) {
        normalized.DisableKeyword(keyword);
      }
    }
    if (report.IsLossy()) {
      ReportMaterialMigrationOnce("resource-update:" +
                                      std::to_string(handle.ToPacked()) +
                                      ':' +
                                      std::to_string(shader->second.version),
                                  diagnostic);
    }
  }
  found->second = std::move(normalized);
  return true;
}

Material *Renderer::GetMaterialResource(MaterialHandle handle) {
  const auto found = materials_.find(handle);
  return found == materials_.end() ? nullptr : &found->second;
}

const Material *Renderer::GetMaterialResource(MaterialHandle handle) const {
  const auto found = materials_.find(handle);
  return found == materials_.end() ? nullptr : &found->second;
}

void Renderer::DestroyMaterialResource(MaterialHandle handle) {
  const bool erased = materials_.erase(handle) != 0 ||
                      material_instances_.erase(handle) != 0;
  if (erased) {
    handle_allocators_->materials.Release(handle);
  }
}

MaterialHandle
Renderer::CreateMaterialInstanceResource(const MaterialInstance &instance) {
  const MaterialHandle handle = handle_allocators_->materials.Allocate();
  material_instances_.emplace(handle, instance);
  Material resolved;
  if (!ResolveMaterialResource(handle, &resolved)) {
    material_instances_.erase(handle);
    handle_allocators_->materials.Release(handle);
    return INVALID_MATERIAL;
  }
  return handle;
}

bool Renderer::UpdateMaterialInstanceResource(
    MaterialHandle handle, const MaterialInstance &instance) {
  auto found = material_instances_.find(handle);
  if (found == material_instances_.end()) {
    return false;
  }
  MaterialInstance previous = found->second;
  found->second = instance;
  Material resolved;
  if (!ResolveMaterialResource(handle, &resolved)) {
    found->second = std::move(previous);
    return false;
  }
  return true;
}

const MaterialInstance *
Renderer::GetMaterialInstanceResource(MaterialHandle handle) const {
  const auto found = material_instances_.find(handle);
  return found == material_instances_.end() ? nullptr : &found->second;
}

bool Renderer::ResolveMaterialResource(MaterialHandle handle,
                                       Material *resolved) const {
  if (!resolved || handle == INVALID_MATERIAL) {
    return false;
  }
  // Concrete materials do not need recursive cycle detection. This is the
  // hot path for scene draws, so avoid allocating an unordered_set per lookup.
  const auto base = materials_.find(handle);
  if (base != materials_.end()) {
    *resolved = base->second;
    return true;
  }
  std::unordered_set<MaterialHandle> resolving;
  return ResolveMaterialResourceRecursive(handle, resolved, &resolving);
}

bool Renderer::ResolveMaterialResourceRecursive(
    MaterialHandle handle, Material *resolved,
    std::unordered_set<MaterialHandle> *resolving) const {
  if (!resolved || !resolving || handle == INVALID_MATERIAL ||
      !resolving->insert(handle).second) {
    return false;
  }
  const auto base = materials_.find(handle);
  if (base != materials_.end()) {
    *resolved = base->second;
    resolving->erase(handle);
    return true;
  }
  const auto instance = material_instances_.find(handle);
  if (instance == material_instances_.end() ||
      !ResolveMaterialResourceRecursive(instance->second.GetParent(), resolved,
                                        resolving)) {
    resolving->erase(handle);
    return false;
  }
  const auto shader = material_shaders_.find(resolved->GetShader());
  if (shader != material_shaders_.end()) {
    std::string override_error;
    if (!ValidateShaderMaterialParameters(shader->second.desc,
                                          instance->second.GetOverrides(),
                                          &override_error)) {
      resolving->erase(handle);
      return false;
    }
    const auto keyword_is_declared = [&](const std::string &keyword) {
      return std::find(shader->second.desc.keywords.begin(),
                       shader->second.desc.keywords.end(),
                       keyword) != shader->second.desc.keywords.end();
    };
    for (const std::string &keyword : instance->second.GetEnabledKeywords()) {
      if (!keyword_is_declared(keyword)) {
        resolving->erase(handle);
        return false;
      }
    }
    for (const std::string &keyword : instance->second.GetDisabledKeywords()) {
      if (!keyword_is_declared(keyword)) {
        resolving->erase(handle);
        return false;
      }
    }
  }
  resolved->GetParameters().MergeFrom(instance->second.GetOverrides());
  if (instance->second.GetRenderStateOverride()) {
    resolved->SetRenderState(*instance->second.GetRenderStateOverride());
  }
  if (instance->second.GetTransparentPriorityOverride()) {
    resolved->SetTransparentPriority(
        *instance->second.GetTransparentPriorityOverride());
  }
  for (const std::string &keyword : instance->second.GetDisabledKeywords()) {
    resolved->DisableKeyword(keyword);
  }
  for (const std::string &keyword : instance->second.GetEnabledKeywords()) {
    resolved->EnableKeyword(keyword);
  }
  if (shader != material_shaders_.end()) {
    MaterialParameters migrated;
    if (!MigrateShaderMaterialParameters(
            shader->second.desc, resolved->GetParameters(), &migrated)) {
      resolving->erase(handle);
      return false;
    }
    resolved->GetParameters() = std::move(migrated);
    resolved->SetShaderVersion(shader->second.version);
  }
  resolving->erase(handle);
  return true;
}

bool Renderer::ReloadShader(ShaderHandle shader, const ShaderDesc &desc) {
  auto current = material_shaders_.find(shader);
  if (current == material_shaders_.end() || shader == error_shader_) {
    return false;
  }
  const uint64_t next_version = current->second.version + 1;

  const ShaderHandle candidate_handle = CreateShader(desc);
  if (candidate_handle == INVALID_SHADER) {
    return false;
  }
  auto candidate = material_shaders_.find(candidate_handle);
  if (candidate == material_shaders_.end()) {
    return false;
  }

  MaterialShaderResource replacement = std::move(candidate->second);
  material_shaders_.erase(candidate);
  current = material_shaders_.find(shader);
  if (current == material_shaders_.end()) {
    DestroyMaterialShaderResource(&replacement);
    return false;
  }
  replacement.version = next_version;
  MaterialShaderResource retired = std::move(current->second);
  current->second = std::move(replacement);
  for (auto &[material_handle, material] : materials_) {
    if (material.GetShader() != shader) {
      continue;
    }
    MaterialParameters migrated;
    MaterialSchemaMigrationReport report;
    std::string diagnostic;
    if (!MigrateShaderMaterialParameters(current->second.desc,
                                         material.GetParameters(), &migrated,
                                         &report, &diagnostic)) {
      continue;
    }
    material.GetParameters() = std::move(migrated);
    material.SetShaderVersion(current->second.version);
    const std::vector<std::string> enabled = material.GetEnabledKeywords();
    for (const std::string &keyword : enabled) {
      if (std::find(current->second.desc.keywords.begin(),
                    current->second.desc.keywords.end(),
                    keyword) == current->second.desc.keywords.end()) {
        material.DisableKeyword(keyword);
      }
    }
    if (report.IsLossy()) {
      ReportMaterialMigrationOnce(
          "resource-reload:" + std::to_string(material_handle.ToPacked()) +
          ':' +
              std::to_string(current->second.version),
          diagnostic);
    }
  }
  for (auto &[instance_handle, instance] : material_instances_) {
    MaterialHandle ancestor = instance.GetParent();
    std::unordered_set<MaterialHandle> visited;
    const Material *root_material = nullptr;
    while (ancestor != INVALID_MATERIAL && visited.insert(ancestor).second) {
      const auto base = materials_.find(ancestor);
      if (base != materials_.end()) {
        root_material = &base->second;
        break;
      }
      const auto parent = material_instances_.find(ancestor);
      if (parent == material_instances_.end()) {
        break;
      }
      ancestor = parent->second.GetParent();
    }
    if (!root_material || root_material->GetShader() != shader) {
      continue;
    }
    MaterialParameters migrated_overrides;
    MaterialSchemaMigrationReport override_report;
    if (MigrateShaderMaterialOverrides(current->second.desc,
                                       instance.GetOverrides(),
                                       &migrated_overrides, &override_report)) {
      instance.GetOverrides() = std::move(migrated_overrides);
      if (override_report.IsLossy()) {
        ReportMaterialMigrationOnce(
            "instance-reload:" +
            std::to_string(instance_handle.ToPacked()) + ':' +
                std::to_string(current->second.version),
            "MaterialInstance overrides migrated for Shader '" +
                current->second.desc.name + "'");
      }
    }
    std::vector<std::string> overridden = instance.GetEnabledKeywords();
    overridden.insert(overridden.end(), instance.GetDisabledKeywords().begin(),
                      instance.GetDisabledKeywords().end());
    for (const std::string &keyword : overridden) {
      if (std::find(current->second.desc.keywords.begin(),
                    current->second.desc.keywords.end(),
                    keyword) == current->second.desc.keywords.end()) {
        instance.ClearKeywordOverride(keyword);
      }
    }
  }
  RetireMaterialShaderResource(std::move(retired));
  shader_diagnostics_.clear();
  LOG_INFO("Shader reloaded: {} (handle={}, version={})", desc.name,
           shader.ToPacked(), current->second.version);
  return true;
}

PipelineHandle Renderer::GetMaterialPassPipeline(MaterialHandle material,
                                                 const std::string &pass_name) {
  Material resolved;
  if (!ResolveMaterialResource(material, &resolved)) {
    return INVALID_PIPELINE;
  }
  auto found = material_shaders_.find(resolved.GetShader());
  if (found == material_shaders_.end()) {
    return INVALID_PIPELINE;
  }
  for (auto &pass : found->second.passes) {
    if (pass.desc.name == pass_name) {
      return ResolveShaderPassVariant(
          found->second, pass, resolved.GetEnabledKeywords(),
          resolved.GetRenderState(),
          BuildPipelineVariantKey(RHIFormat::B8G8R8A8_SRGB, 1, true));
    }
  }
  return INVALID_PIPELINE;
}

void Renderer::DestroyShader(ShaderHandle shader) {
  auto found = material_shaders_.find(shader);
  if (found == material_shaders_.end()) {
    return;
  }
  MaterialShaderResource retired = std::move(found->second);
  material_shaders_.erase(found);
  handle_allocators_->shaders.Release(shader);
  RetireMaterialShaderResource(std::move(retired));
}

void Renderer::DestroyMaterialShaderResource(MaterialShaderResource *resource) {
  if (!resource) {
    return;
  }
  for (const auto &pass : resource->passes) {
    for (const auto &[keyword_key, variant] : pass.variants) {
      for (const auto &[pipeline_key, pipeline] : variant.pipelines) {
        DestroyPipeline(pipeline);
      }
      for (ShaderModuleHandle module : variant.modules) {
        DestroyShaderModule(module);
      }
    }
  }
  resource->passes.clear();
}

void Renderer::RetireMaterialShaderResource(MaterialShaderResource resource) {
  if (frame_bind_groups_.empty()) {
    DestroyMaterialShaderResource(&resource);
    return;
  }
  RetiredMaterialShaderResource retired;
  retired.resource = std::move(resource);
  retired.retirement =
      FrameSlotRetirement(static_cast<uint32_t>(frame_bind_groups_.size()));
  retired_material_shaders_.push_back(std::move(retired));
}

void Renderer::ReleaseRetiredShaderResources(uint32_t frame_index) {
  for (auto it = retired_material_shaders_.begin();
       it != retired_material_shaders_.end();) {
    it->retirement.Complete(frame_index);
    if (!it->retirement.IsReady()) {
      ++it;
      continue;
    }
    DestroyMaterialShaderResource(&it->resource);
    it = retired_material_shaders_.erase(it);
  }
}

MeshHandle Renderer::CreateMesh(const MeshData &mesh_data) {
  if (!device_ || mesh_data.vertices.empty()) {
    return INVALID_MESH;
  }

  size_t vertex_buffer_size = sizeof(Vertex) * mesh_data.vertices.size();
  auto vertex_buffer = CreateRHIBuffer(device_, {
      .size = vertex_buffer_size,
      .usage = RHIBufferUsage::Vertex,
      .memory_class = RHIMemoryClass::GpuOnly,
      .initial_data = mesh_data.vertices.data(),
      .debug_name = "Mesh vertex buffer",
  });

  if (!vertex_buffer) {
    LOG_ERROR("Failed to create vertex buffer");
    return INVALID_MESH;
  }

  std::unique_ptr<IRHIBuffer> index_buffer;
  uint32_t index_count = 0;

  if (!mesh_data.indices.empty()) {
    size_t index_buffer_size = sizeof(uint32_t) * mesh_data.indices.size();
    index_buffer = CreateRHIBuffer(device_, {
        .size = index_buffer_size,
        .usage = RHIBufferUsage::Index,
        .memory_class = RHIMemoryClass::GpuOnly,
        .initial_data = mesh_data.indices.data(),
        .debug_name = "Mesh index buffer",
    });

    if (!index_buffer) {
      LOG_ERROR("Failed to create index buffer");
      return INVALID_MESH;
    }
    index_count = static_cast<uint32_t>(mesh_data.indices.size());
  }

  const BoundingSphere bounds = ComputeBounds(mesh_data);
  const MeshHandle handle = handle_allocators_->meshes.Allocate();
  meshes_[handle] = MeshResource{
      .vertex_buffer = std::move(vertex_buffer),
      .index_buffer = std::move(index_buffer),
      .vertex_count = static_cast<uint32_t>(mesh_data.vertices.size()),
      .index_count = index_count,
      .bounds = bounds,
      .submeshes = BuildSubmeshRanges(mesh_data, bounds),
  };

  LOG_DEBUG("Mesh created: {} vertices, {} indices, {} submeshes (handle={})",
            mesh_data.vertices.size(), index_count,
            meshes_[handle].submeshes.size(), handle.ToPacked());
  return handle;
}

void Renderer::DestroyMesh(MeshHandle mesh) {
  auto it = meshes_.find(mesh);
  if (it != meshes_.end()) {
    it->second.vertex_buffer.reset();
    it->second.index_buffer.reset();
    meshes_.erase(it);
    handle_allocators_->meshes.Release(mesh);
    LOG_DEBUG("Mesh destroyed: handle={}", mesh.ToPacked());
  }
}

PipelineHandle
Renderer::CreateGraphicsPipeline(ShaderModuleHandle vertex_shader,
                                 ShaderModuleHandle fragment_shader) {
  GraphicsPipelineDesc desc;
  desc.vertex_shader = vertex_shader;
  desc.fragment_shader = fragment_shader;
  return CreateGraphicsPipeline(desc);
}

std::unique_ptr<IRHIPipeline>
Renderer::CreateGraphicsRHIPipeline(const GraphicsPipelineDesc &pipeline_desc,
                                    const ShaderLayout &pipeline_layout) {
  const auto vs_it = shaders_.find(pipeline_desc.vertex_shader);
  const auto fs_it = shaders_.find(pipeline_desc.fragment_shader);
  if (vs_it == shaders_.end() || !vs_it->second.shader ||
      (pipeline_desc.fragment_shader != INVALID_SHADER_MODULE &&
       (fs_it == shaders_.end() || !fs_it->second.shader))) {
    return nullptr;
  }

  RHIPipelineDesc desc;
  desc.vertex_shader = vs_it->second.shader.get();
  desc.fragment_shader = pipeline_desc.fragment_shader != INVALID_SHADER_MODULE
                             ? fs_it->second.shader.get()
                             : nullptr;
  if (!pipeline_desc.vertex_bindings.empty() ||
      !pipeline_desc.vertex_attributes.empty()) {
    desc.vertex_bindings = pipeline_desc.vertex_bindings;
    desc.vertex_attributes = pipeline_desc.vertex_attributes;
  } else {
    desc.vertex_bindings.push_back(default_vertex_binding_);
    desc.vertex_attributes = default_vertex_attributes_;
  }
  desc.topology = pipeline_desc.topology;
  desc.polygon_mode = pipeline_desc.polygon_mode;
  desc.cull_mode = pipeline_desc.cull_mode;
  desc.front_face = pipeline_desc.front_face;
  desc.dynamic_states = pipeline_desc.dynamic_states;
  desc.transient_shader_data_size = pipeline_layout.push_constant_size;
  desc.transient_shader_data_stage_flags =
      pipeline_layout.push_constant_stage_flags;
  desc.vertex_transient_data_binding =
      pipeline_layout.vertex_push_constant_binding;
  desc.fragment_transient_data_binding =
      pipeline_layout.fragment_push_constant_binding;
  desc.compute_transient_data_binding =
      pipeline_layout.compute_push_constant_binding;
  RHIColorAttachmentDesc color_attachment;
  color_attachment.format = pipeline_desc.color_attachment_format;
  color_attachment.write_mask = pipeline_desc.color_write_mask;
  color_attachment.blend_enable = pipeline_desc.blend_enable;
  color_attachment.source_color_blend_factor =
      ToRHIBlendFactor(pipeline_desc.source_color_blend_factor);
  color_attachment.destination_color_blend_factor =
      ToRHIBlendFactor(pipeline_desc.destination_color_blend_factor);
  color_attachment.color_blend_op =
      ToRHIBlendOp(pipeline_desc.color_blend_op);
  color_attachment.source_alpha_blend_factor =
      ToRHIBlendFactor(pipeline_desc.source_alpha_blend_factor);
  color_attachment.destination_alpha_blend_factor =
      ToRHIBlendFactor(pipeline_desc.destination_alpha_blend_factor);
  color_attachment.alpha_blend_op =
      ToRHIBlendOp(pipeline_desc.alpha_blend_op);
  desc.color_attachments.assign(
      pipeline_desc.color_attachment_count, color_attachment);
  desc.depth_attachment_format = pipeline_desc.depth_attachment_format;
  desc.sample_count = std::max(1u, pipeline_desc.sample_count);
  desc.backend_compatibility_bits =
      pipeline_desc.backend_compatibility_bits != 0
          ? pipeline_desc.backend_compatibility_bits
          : (device_ ? (1ull << static_cast<uint32_t>(device_->GetBackend()))
                     : 0ull);
  desc.depth_test_enable = pipeline_desc.depth_test_enable;
  desc.depth_write_enable = pipeline_desc.depth_write_enable;
  desc.depth_compare_op = ToRHIDepthCompareOp(pipeline_desc.depth_compare_op);
  for (const auto &binding : pipeline_layout.descriptor_bindings) {
    desc.bind_group_bindings.push_back({
        .set = binding.set,
        .binding = binding.binding,
        .sampler_binding = binding.sampler_binding,
        .descriptor_type = binding.descriptor_type,
        .descriptor_count = binding.descriptor_count,
        .stage_flags = binding.stage_flags,
    });
  }
  return CreateRHIPipeline(device_, desc);
}

PipelineHandle
Renderer::CreateGraphicsPipeline(const GraphicsPipelineDesc &pipeline_desc) {
  if (!device_) {
    return INVALID_PIPELINE;
  }

  GraphicsPipelineDesc normalized_desc = pipeline_desc;
  if (normalized_desc.vertex_bindings.empty()) {
    normalized_desc.vertex_bindings.push_back(default_vertex_binding_);
  }
  if (normalized_desc.vertex_attributes.empty()) {
    normalized_desc.vertex_attributes = default_vertex_attributes_;
  }
  normalized_desc.sample_count = std::max(1u, normalized_desc.sample_count);
  if (normalized_desc.backend_compatibility_bits == 0) {
    normalized_desc.backend_compatibility_bits =
        1ull << static_cast<uint32_t>(device_->GetBackend());
  }

  const std::string cache_key = BuildPipelineCacheKey(normalized_desc);
  auto cache_it = pipeline_cache_.find(cache_key);
  if (cache_it != pipeline_cache_.end()) {
    auto pipeline_it = pipelines_.find(cache_it->second);
    if (pipeline_it != pipelines_.end()) {
      return cache_it->second;
    }
    pipeline_cache_.erase(cache_it);
  }

  auto vs_it = shaders_.find(normalized_desc.vertex_shader);
  auto fs_it = shaders_.find(normalized_desc.fragment_shader);

  if (vs_it == shaders_.end() ||
      (normalized_desc.fragment_shader != INVALID_SHADER_MODULE &&
       fs_it == shaders_.end())) {
    LOG_ERROR("Invalid shader handles for pipeline creation");
    return INVALID_PIPELINE;
  }

  if (!vs_it->second.shader ||
      (normalized_desc.fragment_shader != INVALID_SHADER_MODULE &&
       !fs_it->second.shader)) {
    LOG_ERROR("Invalid shaders for pipeline creation");
    return INVALID_PIPELINE;
  }

  ShaderLayout pipeline_layout =
      normalized_desc.fragment_shader != INVALID_SHADER_MODULE
          ? MergeShaderLayouts(vs_it->second.layout, fs_it->second.layout)
          : vs_it->second.layout;
  auto pipeline = CreateGraphicsRHIPipeline(normalized_desc, pipeline_layout);
  if (!pipeline || !pipeline->IsValid()) {
    LOG_ERROR("Failed to create graphics pipeline");
    return INVALID_PIPELINE;
  }

  const PipelineHandle handle = handle_allocators_->pipelines.Allocate();
  PipelineVariantKey variant_key;
  variant_key.color_attachment_format = normalized_desc.color_attachment_format;
  variant_key.color_attachment_count = normalized_desc.color_attachment_count;
  variant_key.depth_attachment_format = normalized_desc.depth_attachment_format;
  variant_key.vertex_bindings = normalized_desc.vertex_bindings;
  variant_key.vertex_attributes = normalized_desc.vertex_attributes;
  variant_key.sample_count = normalized_desc.sample_count;
  variant_key.backend_compatibility_bits =
      normalized_desc.backend_compatibility_bits;
  pipelines_[handle] =
      PipelineResource{.pipeline = std::move(pipeline),
                       .vertex_shader = normalized_desc.vertex_shader,
                       .fragment_shader = normalized_desc.fragment_shader,
                       .compute_shader = INVALID_SHADER_MODULE,
                       .layout = std::move(pipeline_layout),
                       .graphics_desc = normalized_desc,
                       .variant_key = variant_key,
                       .render_queue = normalized_desc.render_queue,
                       .blend_enable = normalized_desc.blend_enable,
                       .topology = normalized_desc.topology};
  pipeline_cache_[cache_key] = handle;

  LOG_DEBUG("Pipeline created (handle={})", handle.ToPacked());
  return handle;
}

IRHIPipeline *Renderer::ResolveGraphicsPipeline(PipelineResource *resource,
                                                RHIFormat color_format,
                                                uint32_t color_attachment_count,
                                                bool has_depth) {
  if (!resource || resource->compute_shader != INVALID_SHADER_MODULE) {
    return nullptr;
  }
  GraphicsPipelineDesc desc = resource->graphics_desc;
  const PipelineVariantKey key = BuildPipelineVariantKey(
      color_format, color_attachment_count, has_depth, &desc);
  desc.color_attachment_format = key.color_attachment_format;
  desc.color_attachment_count = key.color_attachment_count;
  desc.depth_attachment_format = key.depth_attachment_format;
  desc.vertex_bindings = key.vertex_bindings;
  desc.vertex_attributes = key.vertex_attributes;
  desc.sample_count = key.sample_count;
  desc.backend_compatibility_bits = key.backend_compatibility_bits;
  if (key.depth_attachment_format == RHIFormat::Undefined) {
    desc.depth_test_enable = false;
    desc.depth_write_enable = false;
  }
  if (key == resource->variant_key) {
    return resource->pipeline.get();
  }
  auto variant = resource->variants.find(key);
  if (variant != resource->variants.end()) {
    return variant->second.get();
  }
  auto pipeline = CreateGraphicsRHIPipeline(desc, resource->layout);
  if (!pipeline || !pipeline->IsValid()) {
    // A render-target variant is immutable for the lifetime of its shader
    // modules. Cache a failed build as well, so a bad variant cannot trigger
    // expensive PSO creation and validation output once per draw call.
    resource->variants.emplace(key, nullptr);
    return nullptr;
  }
  IRHIPipeline *result = pipeline.get();
  resource->variants.emplace(key, std::move(pipeline));
  return result;
}

PipelineHandle
Renderer::CreateComputePipeline(ShaderModuleHandle compute_shader) {
  if (!device_)
    return INVALID_PIPELINE;
  auto shader_it = shaders_.find(compute_shader);
  if (shader_it == shaders_.end() || !shader_it->second.shader ||
      shader_it->second.shader->GetStage() != RHIShaderStage::Compute) {
    LOG_ERROR("Invalid compute shader handle");
    return INVALID_PIPELINE;
  }

  RHIPipelineDesc desc;
  desc.compute_shader = shader_it->second.shader.get();
  desc.transient_shader_data_size = shader_it->second.layout.push_constant_size;
  desc.transient_shader_data_stage_flags =
      shader_it->second.layout.push_constant_stage_flags;
  desc.vertex_transient_data_binding =
      shader_it->second.layout.vertex_push_constant_binding;
  desc.fragment_transient_data_binding =
      shader_it->second.layout.fragment_push_constant_binding;
  desc.compute_transient_data_binding =
      shader_it->second.layout.compute_push_constant_binding;
  for (const auto &binding : shader_it->second.layout.descriptor_bindings) {
    desc.bind_group_bindings.push_back({
        .set = binding.set,
        .binding = binding.binding,
        .sampler_binding = binding.sampler_binding,
        .descriptor_type = binding.descriptor_type,
        .descriptor_count = binding.descriptor_count,
        .stage_flags = binding.stage_flags,
    });
  }

  auto pipeline = CreateRHIPipeline(device_, desc);
  if (!pipeline || !pipeline->IsValid()) {
    LOG_ERROR("Failed to create compute pipeline");
    return INVALID_PIPELINE;
  }

  const PipelineHandle handle = handle_allocators_->pipelines.Allocate();
  pipelines_[handle] = {
      .pipeline = std::move(pipeline),
      .vertex_shader = INVALID_SHADER_MODULE,
      .fragment_shader = INVALID_SHADER_MODULE,
      .compute_shader = compute_shader,
      .layout = shader_it->second.layout,
  };
  LOG_DEBUG("Compute pipeline created (handle={})", handle.ToPacked());
  return handle;
}

BufferHandle Renderer::CreateBuffer(const RHIBufferDesc &desc) {
  auto buffer = CreateRHIBuffer(device_, desc);
  if (!buffer || !buffer->IsValid())
    return INVALID_BUFFER;
  const BufferHandle handle = handle_allocators_->buffers.Allocate();
  buffers_[handle] = {.buffer = std::move(buffer)};
  return handle;
}

bool Renderer::UpdateBuffer(BufferHandle buffer, const void *data, size_t size,
                            size_t offset) {
  auto it = buffers_.find(buffer);
  return it != buffers_.end() && it->second.buffer &&
         it->second.buffer->UpdateData(data, size, offset);
}

bool Renderer::ReadBuffer(BufferHandle buffer, void *out_data, size_t size,
                          size_t offset) const {
  auto it = buffers_.find(buffer);
  return it != buffers_.end() && it->second.buffer &&
         it->second.buffer->ReadData(out_data, size, offset);
}

InstanceBufferHandle
Renderer::CreateInstanceBuffer(const std::vector<InstanceData> &instances) {
  if (instances.empty()) {
    return INVALID_INSTANCE_BUFFER;
  }
  return CreateBuffer({
      .size = sizeof(InstanceData) * instances.size(),
      .usage = RHIBufferUsage::Storage,
      .structure_stride = sizeof(InstanceData),
      .memory_class = RHIMemoryClass::CpuToGpu,
      .initial_data = instances.data(),
      .debug_name = "Instance data buffer",
  });
}

bool Renderer::UpdateInstanceBuffer(
    InstanceBufferHandle buffer, const std::vector<InstanceData> &instances) {
  if (buffer == INVALID_INSTANCE_BUFFER || instances.empty()) {
    return false;
  }
  return UpdateBuffer(buffer, instances.data(),
                      sizeof(InstanceData) * instances.size());
}

void Renderer::DestroyInstanceBuffer(InstanceBufferHandle buffer) {
  if (buffer != INVALID_INSTANCE_BUFFER) {
    DestroyBuffer(buffer);
  }
}

void Renderer::DestroyBuffer(BufferHandle buffer) {
  if (buffers_.erase(buffer) != 0) {
    handle_allocators_->buffers.Release(buffer);
  }
}

void Renderer::RetireBuffer(BufferHandle buffer) {
  const auto found = buffers_.find(buffer);
  if (found == buffers_.end()) return;
  std::unique_ptr<IRHIBuffer> native = std::move(found->second.buffer);
  buffers_.erase(found);
  handle_allocators_->buffers.Release(buffer);
  // Unknown/new slots cannot have used this removed handle. Each known slot
  // must complete again after retirement; an earlier completion is not enough.
  retired_buffers_.Retire(std::move(native),
      static_cast<uint32_t>(frame_bind_groups_.size()));
}

void Renderer::DestroyPipeline(PipelineHandle pipeline) {
  auto it = pipelines_.find(pipeline);
  if (it != pipelines_.end()) {
    it->second.pipeline.reset();
    pipelines_.erase(it);
    for (auto cache_it = pipeline_cache_.begin();
         cache_it != pipeline_cache_.end();) {
      if (cache_it->second == pipeline) {
        cache_it = pipeline_cache_.erase(cache_it);
      } else {
        ++cache_it;
      }
    }
    handle_allocators_->pipelines.Release(pipeline);
    LOG_DEBUG("Pipeline destroyed: handle={}", pipeline.ToPacked());
  }
}

TextureHandle
Renderer::AdoptTexture(std::unique_ptr<IRHITexture> texture,
                       std::unique_ptr<IRHISampler> sampler) {
  if (!texture || !sampler) {
    LOG_ERROR("Invalid owned texture or sampler for adoption");
    return INVALID_TEXTURE;
  }

  TextureResource resource;
  resource.rhi_texture = texture.get();
  resource.rhi_sampler = sampler.get();
  resource.owned_texture = std::move(texture);
  resource.owned_sampler = std::move(sampler);
  const TextureHandle handle = handle_allocators_->textures.Allocate();
  textures_[handle] = std::move(resource);

  LOG_DEBUG("Texture adopted (handle={})", handle.ToPacked());
  return handle;
}

TextureHandle Renderer::RegisterBorrowedTexture(IRHITexture *texture,
                                                IRHISampler *sampler) {
  if (!texture || !sampler) {
    LOG_ERROR("Invalid borrowed texture or sampler for registration");
    return INVALID_TEXTURE;
  }

  const TextureHandle handle = handle_allocators_->textures.Allocate();
  textures_[handle] =
      TextureResource{.rhi_texture = texture, .rhi_sampler = sampler};

  LOG_DEBUG("Borrowed texture registered (handle={})", handle.ToPacked());
  return handle;
}

TextureHandle Renderer::CreateRenderTexture(const RenderTextureDesc &desc) {
  return CreateRenderTextureWithUsage(desc, static_cast<RHITextureUsage>(0));
}
TextureHandle Renderer::CreateRenderTextureWithUsage(const RenderTextureDesc &desc,
                                                     RHITextureUsage extra) {
  if (!device_ || desc.width == 0 || desc.height == 0 || desc.mip_levels == 0 ||
      desc.array_layers == 0) {
    return INVALID_TEXTURE;
  }
  const RenderTextureFormatChoice format_choice =
      ChooseRenderTextureFormat(device_, desc);
  if (!format_choice.supported) {
    LOG_ERROR("Render texture format unsupported: requested={} sampled={}",
              static_cast<uint32_t>(desc.format), desc.sampled);
    return INVALID_TEXTURE;
  }
  if (format_choice.selected_format != desc.format) {
    LOG_WARN("Render texture format fallback: requested={} selected={} "
             "sampled={}",
             static_cast<uint32_t>(desc.format),
             static_cast<uint32_t>(format_choice.selected_format),
             desc.sampled);
  }
  const bool depth =
      format_choice.selected_format == RHIFormat::D32_SFLOAT;
  RHITextureUsage usage = depth ? RHITextureUsage::DepthAttachment
                                : RHITextureUsage::ColorAttachment;
  if (desc.sampled) {
    usage = usage | RHITextureUsage::Sampled;
  }
  RHITextureDataDesc texture_desc;
  texture_desc.width = desc.width;
  texture_desc.height = desc.height;
  texture_desc.layers = desc.array_layers;
  texture_desc.mip_levels = desc.mip_levels;
  texture_desc.format = format_choice.selected_format;
  texture_desc.usage = usage | extra;
  texture_desc.optimized_clear_value = desc.optimized_clear_value;
  auto texture = CreateRHITexture(device_, texture_desc);
  RHISamplerDesc sampler_desc;
  sampler_desc.min_filter = desc.filter;
  sampler_desc.mag_filter = desc.filter;
  sampler_desc.address_mode_u = desc.address_mode;
  sampler_desc.address_mode_v = desc.address_mode;
  sampler_desc.address_mode_w = desc.address_mode;
  auto sampler = CreateRHISampler(device_, sampler_desc);
  if (!texture || !sampler) {
    return INVALID_TEXTURE;
  }

  TextureResource resource;
  resource.rhi_texture = texture.get();
  resource.rhi_sampler = sampler.get();
  resource.owned_texture = std::move(texture);
  resource.owned_sampler = std::move(sampler);
  resource.render_desc = desc;
  resource.render_texture = true;
  const TextureHandle handle = handle_allocators_->textures.Allocate();
  textures_[handle] = std::move(resource);
  return handle;
}

bool Renderer::ResizeRenderTexture(TextureHandle texture, uint32_t width,
                                   uint32_t height) {
  auto it = textures_.find(texture);
  if (it == textures_.end() || !it->second.render_texture || width == 0 ||
      height == 0) {
    return false;
  }
  RenderTextureDesc desc = it->second.render_desc;
  if (desc.width == width && desc.height == height) {
    return true;
  }
  desc.width = width;
  desc.height = height;
  const RenderTextureFormatChoice format_choice =
      ChooseRenderTextureFormat(device_, desc);
  if (!format_choice.supported) {
    LOG_ERROR("Render texture resize format unsupported: requested={} "
              "sampled={}",
              static_cast<uint32_t>(desc.format), desc.sampled);
    return false;
  }
  if (format_choice.selected_format != desc.format) {
    LOG_WARN("Render texture resize format fallback: requested={} "
             "selected={} sampled={}",
             static_cast<uint32_t>(desc.format),
             static_cast<uint32_t>(format_choice.selected_format),
             desc.sampled);
  }
  const bool depth =
      format_choice.selected_format == RHIFormat::D32_SFLOAT;
  RHITextureUsage usage = depth ? RHITextureUsage::DepthAttachment
                                : RHITextureUsage::ColorAttachment;
  if (desc.sampled) {
    usage = usage | RHITextureUsage::Sampled;
  }
  auto replacement = CreateRHITexture(device_, width, height,
                                      format_choice.selected_format, usage);
  if (!replacement) {
    return false;
  }
  it->second.owned_texture = std::move(replacement);
  it->second.rhi_texture = it->second.owned_texture.get();
  it->second.render_desc = desc;
  return true;
}

bool Renderer::GetTextureInfo(TextureHandle texture, TextureInfo *info) const {
  if (!info) {
    return false;
  }
  const auto it = textures_.find(texture);
  if (it == textures_.end() || !it->second.rhi_texture) {
    return false;
  }
  TextureSamplingRegion sampling_region;
  if (!render_detail::ResolveTextureSamplingRegion(
          it->second.render_texture, it->second.render_desc,
          it->second.rhi_texture->GetWidth(),
          it->second.rhi_texture->GetHeight(), &sampling_region)) {
    return false;
  }
  info->width = sampling_region.width;
  info->height = sampling_region.height;
  info->sampling_region = sampling_region;
  info->format = it->second.rhi_texture->GetFormat();
  info->render_texture = it->second.render_texture;
  info->depth = info->format == RHIFormat::D32_SFLOAT;
  return true;
}

bool Renderer::GetTextureBinding(TextureHandle texture,
                                 TextureBindingInfo *binding) const {
  if (!binding) {
    return false;
  }
  const auto it = textures_.find(texture);
  if (it == textures_.end() || !it->second.rhi_texture ||
      !it->second.rhi_sampler) {
    return false;
  }

  TextureSamplingRegion sampling_region;
  if (!render_detail::ResolveTextureSamplingRegion(
          it->second.render_texture, it->second.render_desc,
          it->second.rhi_texture->GetWidth(),
          it->second.rhi_texture->GetHeight(), &sampling_region)) {
    return false;
  }

  binding->texture = it->second.rhi_texture;
  binding->sampler = it->second.rhi_sampler;
  binding->render_texture = it->second.render_texture;
  binding->depth =
      it->second.rhi_texture->GetFormat() == RHIFormat::D32_SFLOAT;
  binding->sampling_region = sampling_region;
  return true;
}

void Renderer::DestroyTexture(TextureHandle texture) {
  auto it = textures_.find(texture);
  if (it != textures_.end()) {
    textures_.erase(it);
    handle_allocators_->textures.Release(texture);
    LOG_DEBUG("Texture destroyed: handle={}", texture.ToPacked());
  }
}

void Renderer::RetireTexture(TextureHandle texture) {
  const auto found = textures_.find(texture);
  if (found == textures_.end()) return;
  TextureResource resource = std::move(found->second);
  textures_.erase(found);
  handle_allocators_->textures.Release(texture);
  if (!frame_bind_groups_.empty()) {
    retired_textures_.push_back({std::move(resource),
        FrameSlotRetirement(static_cast<uint32_t>(frame_bind_groups_.size()))});
  }
}

TextureHandle
Renderer::AllocateRenderGraphTransientTexture(const RenderTextureDesc &desc) {
  if (current_frame_slot_ >= frame_transient_resources_.size()) {
    frame_transient_resources_.resize(current_frame_slot_ + 1);
  }
  FrameTransientResources &frame_resources =
      frame_transient_resources_[current_frame_slot_];

  for (auto it = free_transient_textures_.begin();
       it != free_transient_textures_.end(); ++it) {
    const render_detail::TransientTextureReuseDecision decision =
        render_detail::EvaluateTransientTextureReuse(it->desc, desc,
                                                     transient_pool_policy_);
    if (decision == render_detail::TransientTextureReuseDecision::
                        RejectSampledOversizedRequiresView) {
      ++transient_texture_sampled_oversized_reuse_rejections_;
    }
    bool oversized_reuse = false;
    if (decision ==
        render_detail::TransientTextureReuseDecision::ReuseOversized) {
      oversized_reuse = true;
    } else if (decision !=
               render_detail::TransientTextureReuseDecision::ReuseExact) {
      continue;
    }
    const TextureHandle texture = it->texture;
    auto texture_it = textures_.find(texture);
    if (texture_it != textures_.end() && texture_it->second.render_texture) {
      texture_it->second.render_desc = desc;
    }
    free_transient_texture_bytes_ -=
        std::min(free_transient_texture_bytes_, it->estimated_bytes);
    frame_resources.textures.push_back(*it);
    free_transient_textures_.erase(it);
    ++transient_texture_reuses_;
    if (oversized_reuse) {
      ++transient_texture_oversized_reuses_;
    }
    return texture;
  }

  PooledTransientTexture pooled;
  pooled.texture = CreateRenderTexture(desc);
  pooled.desc = desc;
  pooled.estimated_bytes = EstimateRenderTextureBytes(desc);
  if (pooled.texture != INVALID_TEXTURE) {
    frame_resources.textures.push_back(pooled);
    ++transient_texture_allocations_;
  }
  return pooled.texture;
}

BufferHandle Renderer::AllocateRenderGraphTransientBuffer(
    const RenderGraphBufferDesc &desc) {
  if (current_frame_slot_ >= frame_transient_resources_.size()) {
    frame_transient_resources_.resize(current_frame_slot_ + 1);
  }
  FrameTransientResources &frame_resources =
      frame_transient_resources_[current_frame_slot_];

  for (auto it = free_transient_buffers_.begin();
       it != free_transient_buffers_.end(); ++it) {
    bool oversized_reuse = false;
    if (!render_detail::CanReuseTransientBuffer(
            it->desc, desc, transient_pool_policy_, &oversized_reuse)) {
      continue;
    }
    const BufferHandle buffer = it->buffer;
    free_transient_buffer_bytes_ -=
        std::min(free_transient_buffer_bytes_, it->estimated_bytes);
    frame_resources.buffers.push_back(*it);
    free_transient_buffers_.erase(it);
    ++transient_buffer_reuses_;
    if (oversized_reuse) {
      ++transient_buffer_oversized_reuses_;
    }
    return buffer;
  }

  PooledTransientBuffer pooled;
  pooled.buffer = CreateBuffer({
      .size = desc.size,
      .usage = desc.usage,
      .structure_stride = desc.structure_stride,
      .memory_class = desc.memory_class,
      .debug_name = desc.debug_name,
  });
  pooled.desc = desc;
  pooled.estimated_bytes = desc.size;
  if (pooled.buffer != INVALID_BUFFER) {
    frame_resources.buffers.push_back(pooled);
    ++transient_buffer_allocations_;
  }
  return pooled.buffer;
}

void Renderer::DiscardRenderGraphTransientTexture(TextureHandle texture) {
  if (texture == INVALID_TEXTURE) {
    return;
  }
  if (current_frame_slot_ < frame_transient_resources_.size()) {
    auto &textures = frame_transient_resources_[current_frame_slot_].textures;
    for (auto it = textures.begin(); it != textures.end(); ++it) {
      if (it->texture == texture) {
        textures.erase(it);
        break;
      }
    }
  }
  DestroyTexture(texture);
}

void Renderer::DiscardRenderGraphTransientBuffer(BufferHandle buffer) {
  if (buffer == INVALID_BUFFER) {
    return;
  }
  if (current_frame_slot_ < frame_transient_resources_.size()) {
    auto &buffers = frame_transient_resources_[current_frame_slot_].buffers;
    for (auto it = buffers.begin(); it != buffers.end(); ++it) {
      if (it->buffer == buffer) {
        buffers.erase(it);
        break;
      }
    }
  }
  DestroyBuffer(buffer);
}

void Renderer::ReleaseFrameTransientResources(uint32_t frame_index) {
  if (frame_index >= frame_transient_resources_.size()) {
    return;
  }
  ++transient_pool_release_serial_;
  FrameTransientResources &resources = frame_transient_resources_[frame_index];
  for (PooledTransientTexture texture : resources.textures) {
    if (texture.texture != INVALID_TEXTURE) {
      texture.last_used_serial = transient_pool_release_serial_;
      free_transient_texture_bytes_ += texture.estimated_bytes;
      free_transient_textures_.push_back(texture);
    }
  }
  for (PooledTransientBuffer buffer : resources.buffers) {
    if (buffer.buffer != INVALID_BUFFER) {
      buffer.last_used_serial = transient_pool_release_serial_;
      free_transient_buffer_bytes_ += buffer.estimated_bytes;
      free_transient_buffers_.push_back(buffer);
    }
  }
  resources.textures.clear();
  resources.buffers.clear();
}

void Renderer::PruneTransientResourcePool() {
  auto destroy_texture_it =
      [this](std::vector<PooledTransientTexture>::iterator it)
      -> std::vector<PooledTransientTexture>::iterator {
    free_transient_texture_bytes_ -=
        std::min(free_transient_texture_bytes_, it->estimated_bytes);
    DestroyTexture(it->texture);
    ++transient_texture_evictions_;
    return free_transient_textures_.erase(it);
  };
  auto destroy_buffer_it =
      [this](std::vector<PooledTransientBuffer>::iterator it)
      -> std::vector<PooledTransientBuffer>::iterator {
    free_transient_buffer_bytes_ -=
        std::min(free_transient_buffer_bytes_, it->estimated_bytes);
    DestroyBuffer(it->buffer);
    ++transient_buffer_evictions_;
    return free_transient_buffers_.erase(it);
  };

  for (auto it = free_transient_textures_.begin();
       it != free_transient_textures_.end();) {
    const uint64_t idle_releases =
        transient_pool_release_serial_ >= it->last_used_serial
            ? transient_pool_release_serial_ - it->last_used_serial
            : 0;
    if (idle_releases > transient_pool_policy_.max_idle_releases) {
      it = destroy_texture_it(it);
    } else {
      ++it;
    }
  }
  for (auto it = free_transient_buffers_.begin();
       it != free_transient_buffers_.end();) {
    const uint64_t idle_releases =
        transient_pool_release_serial_ >= it->last_used_serial
            ? transient_pool_release_serial_ - it->last_used_serial
            : 0;
    if (idle_releases > transient_pool_policy_.max_idle_releases) {
      it = destroy_buffer_it(it);
    } else {
      ++it;
    }
  }

  while (free_transient_texture_bytes_ >
             transient_pool_policy_.texture_budget_bytes &&
         !free_transient_textures_.empty()) {
    auto oldest = std::min_element(
        free_transient_textures_.begin(), free_transient_textures_.end(),
        [](const PooledTransientTexture &a, const PooledTransientTexture &b) {
          return a.last_used_serial < b.last_used_serial;
        });
    destroy_texture_it(oldest);
  }
  while (free_transient_buffer_bytes_ >
             transient_pool_policy_.buffer_budget_bytes &&
         !free_transient_buffers_.empty()) {
    auto oldest = std::min_element(
        free_transient_buffers_.begin(), free_transient_buffers_.end(),
        [](const PooledTransientBuffer &a, const PooledTransientBuffer &b) {
          return a.last_used_serial < b.last_used_serial;
        });
    destroy_buffer_it(oldest);
  }
}

void Renderer::DestroyTransientResourcePool() {
  for (FrameTransientResources &resources : frame_transient_resources_) {
    for (const PooledTransientTexture &texture : resources.textures) {
      DestroyTexture(texture.texture);
    }
    for (const PooledTransientBuffer &buffer : resources.buffers) {
      DestroyBuffer(buffer.buffer);
    }
    resources.textures.clear();
    resources.buffers.clear();
  }
  for (const PooledTransientTexture &texture : free_transient_textures_) {
    DestroyTexture(texture.texture);
  }
  for (const PooledTransientBuffer &buffer : free_transient_buffers_) {
    DestroyBuffer(buffer.buffer);
  }
  free_transient_textures_.clear();
  free_transient_buffers_.clear();
  free_transient_texture_bytes_ = 0;
  free_transient_buffer_bytes_ = 0;
  transient_pool_release_serial_ = 0;
  transient_texture_allocations_ = 0;
  transient_texture_reuses_ = 0;
  transient_texture_oversized_reuses_ = 0;
  transient_texture_sampled_oversized_reuse_rejections_ = 0;
  transient_texture_evictions_ = 0;
  transient_buffer_allocations_ = 0;
  transient_buffer_reuses_ = 0;
  transient_buffer_oversized_reuses_ = 0;
  transient_buffer_evictions_ = 0;
}

IRHITimestampQueryPool *
Renderer::PrepareFrameGpuTimestamps(RenderGraph &graph, uint32_t frame_index) {
  if (!performance_stats_ || !performance_stats_->AreGpuTimestampsEnabled() ||
      !device_) {
    return nullptr;
  }
  const RHIBackendCapabilities capabilities = device_->GetCapabilities();
  if (!capabilities.supports_timestamp_queries) {
    return nullptr;
  }
  if (frame_index >= frame_gpu_timestamps_.size()) {
    frame_gpu_timestamps_.resize(frame_index + 1);
  }

  FrameGpuTimestampResources &resources = frame_gpu_timestamps_[frame_index];
  resources.pending = false;
  resources.passes.clear();
  resources.query_count = 0;

  const RenderGraphCompileResult compiled = graph.Compile();
  if (!compiled.valid || compiled.passes.empty()) {
    return nullptr;
  }
  if (compiled.passes.size() >
      static_cast<size_t>(std::numeric_limits<uint32_t>::max() / 2u)) {
    LOG_WARN("RenderGraph has too many passes for timestamp queries");
    return nullptr;
  }

  const uint32_t query_count =
      static_cast<uint32_t>(compiled.passes.size() * 2u);
  if (!resources.query_pool ||
      resources.query_pool->GetQueryCount() < query_count) {
    resources.query_pool = device_->CreateTimestampQueryPool(query_count);
    if (!resources.query_pool) {
      LOG_WARN("Failed to create RenderGraph timestamp query pool");
      return nullptr;
    }
  }

  resources.query_count = query_count;
  resources.passes.reserve(compiled.passes.size());
  return resources.query_pool.get();
}

void Renderer::RecordFrameGpuTimestampSample(
    uint32_t frame_index, const RenderGraphGpuTimestampSample &sample) {
  if (frame_index >= frame_gpu_timestamps_.size()) {
    return;
  }
  frame_gpu_timestamps_[frame_index].passes.push_back({
      .pass_name = sample.pass_name,
      .profiling_label = sample.profiling_label,
      .pass_order = sample.pass_order,
      .pass_index = sample.pass_index,
      .begin_query_index = sample.begin_query_index,
      .end_query_index = sample.end_query_index,
  });
}

void Renderer::CollectFrameGpuTimestamps(uint32_t frame_index) {
  if (frame_index >= frame_gpu_timestamps_.size()) {
    return;
  }
  FrameGpuTimestampResources &resources = frame_gpu_timestamps_[frame_index];
  if (!resources.pending) {
    return;
  }

  auto clear_pending = [&resources]() {
    resources.pending = false;
    resources.passes.clear();
    resources.query_count = 0;
  };

  if (!performance_stats_ || !resources.query_pool ||
      resources.query_count == 0 || resources.passes.empty()) {
    clear_pending();
    return;
  }

  std::vector<uint64_t> ticks;
  if (!resources.query_pool->GetResults(&ticks, 0, resources.query_count)) {
    LOG_WARN("Failed to read RenderGraph timestamp query results for "
             "frame slot {}",
             frame_index);
    clear_pending();
    return;
  }

  const double timestamp_period =
      resources.query_pool->GetTimestampPeriodNanoseconds();
  if (timestamp_period <= 0.0) {
    clear_pending();
    return;
  }

  for (const RenderGraphGpuTimestampPass &pass : resources.passes) {
    if (pass.begin_query_index >= ticks.size() ||
        pass.end_query_index >= ticks.size()) {
      continue;
    }
    const uint64_t begin_tick = ticks[pass.begin_query_index];
    const uint64_t end_tick = ticks[pass.end_query_index];
    if (end_tick < begin_tick) {
      continue;
    }
    const double gpu_time_ms = static_cast<double>(end_tick - begin_tick) *
                               timestamp_period / 1000000.0;
    performance_stats_->RecordRenderGraphGpuPass(
        pass.pass_name, pass.profiling_label, pass.pass_order, pass.pass_index,
        gpu_time_ms);
  }

  clear_pending();
}

void Renderer::DestroyGpuTimestampResources() {
  for (FrameGpuTimestampResources &resources : frame_gpu_timestamps_) {
    resources.pending = false;
    resources.passes.clear();
    resources.query_count = 0;
    resources.query_pool.reset();
  }
  frame_gpu_timestamps_.clear();
}

uint32_t Renderer::GetRenderWidth() const {
  return swapchain_ ? swapchain_->GetWidth() : 0;
}

uint32_t Renderer::GetRenderHeight() const {
  return swapchain_ ? swapchain_->GetHeight() : 0;
}

RHIFormat Renderer::GetBackbufferFormat() const {
  return swapchain_ ? swapchain_->GetColorFormat()
                    : RHIFormat::B8G8R8A8_SRGB;
}

IRHITexture *Renderer::ResolveTexture(TextureHandle texture) const {
  const auto it = textures_.find(texture);
  return it != textures_.end() ? it->second.rhi_texture : nullptr;
}

bool Renderer::GetTextureLogicalExtent(TextureHandle texture, uint32_t *width,
                                       uint32_t *height) const {
  const auto it = textures_.find(texture);
  if (it == textures_.end() || !it->second.rhi_texture) {
    return false;
  }
  const bool resolved = render_detail::ResolveTextureLogicalExtent(
      it->second.render_texture, it->second.render_desc,
      it->second.rhi_texture->GetWidth(), it->second.rhi_texture->GetHeight(),
      width, height);
  if (!resolved && it->second.render_texture) {
    LOG_ERROR("Invalid render texture logical extent: handle={}, "
              "logical={}x{}, physical={}x{}",
              texture.ToPacked(), it->second.render_desc.width,
              it->second.render_desc.height, it->second.rhi_texture->GetWidth(),
              it->second.rhi_texture->GetHeight());
  }
  return resolved;
}

IRHIBuffer *Renderer::ResolveBuffer(BufferHandle buffer) const {
  const auto it = buffers_.find(buffer);
  return it != buffers_.end() ? it->second.buffer.get() : nullptr;
}

bool Renderer::EmitRenderGraphBarriers(IRHICommandBuffer *command_buffer,
                                       uint32_t image_index,
                                       const RenderGraphBarrierBatch &batch) {
  if (!command_buffer) {
    return false;
  }

  std::vector<RHITextureBarrier> texture_barriers;
  std::vector<RHIBufferBarrier> buffer_barriers;
  std::vector<RHIBackbufferBarrier> backbuffer_barriers;
  texture_barriers.reserve(batch.barriers.size());
  buffer_barriers.reserve(batch.barriers.size());
  backbuffer_barriers.reserve(batch.barriers.size());

  for (const RenderGraphResourceBarrier &barrier : batch.barriers) {
    switch (barrier.resource.type) {
    case RenderGraphResourceType::Texture: {
      if (barrier.resource.texture == BACKBUFFER_TEXTURE ||
          barrier.resource.texture == INVALID_TEXTURE) {
        break;
      }
      RHITextureState before_state;
      RHITextureState after_state;
      if (!ToRHITextureState(barrier.before_state, &before_state) ||
          !ToRHITextureState(barrier.after_state, &after_state)) {
        break;
      }
      IRHITexture *texture = ResolveTexture(barrier.resource.texture);
      if (!texture) {
        LOG_ERROR("RenderGraph barrier references missing texture "
                  "handle {} before pass '{}'",
                  barrier.resource.texture.ToPacked(), batch.before_pass_name);
        return false;
      }
      texture_barriers.push_back({
          .texture = texture,
          .before_state = before_state,
          .after_state = after_state,
          .base_mip = barrier.texture_range.base_mip,
          .mip_count = barrier.texture_range.mip_count == UINT32_MAX
                           ? 0
                           : barrier.texture_range.mip_count,
          .base_layer = barrier.texture_range.base_layer,
          .layer_count = barrier.texture_range.layer_count == UINT32_MAX
                             ? 0
                             : barrier.texture_range.layer_count,
          .aspect =
              [&]() {
                switch (barrier.texture_range.aspect) {
                case RenderGraphTextureAspect::Color:
                  return RHITextureAspect::Color;
                case RenderGraphTextureAspect::Depth:
                  return RHITextureAspect::Depth;
                case RenderGraphTextureAspect::Stencil:
                  return RHITextureAspect::Stencil;
                case RenderGraphTextureAspect::DepthStencil:
                  return RHITextureAspect::DepthStencil;
                }
                return RHITextureAspect::Color;
              }(),
      });
      break;
    }
    case RenderGraphResourceType::Buffer: {
      if (barrier.resource.buffer == INVALID_BUFFER) {
        break;
      }
      RHIBufferState before_state;
      RHIBufferState after_state;
      if (!ToRHIBufferState(barrier.before_state, &before_state) ||
          !ToRHIBufferState(barrier.after_state, &after_state)) {
        break;
      }
      IRHIBuffer *buffer = ResolveBuffer(barrier.resource.buffer);
      if (!buffer) {
        LOG_ERROR("RenderGraph barrier references missing buffer "
                  "handle {} before pass '{}'",
                  barrier.resource.buffer.ToPacked(), batch.before_pass_name);
        return false;
      }
      buffer_barriers.push_back({
          .buffer = buffer,
          .before_state = before_state,
          .after_state = after_state,
          .offset = barrier.buffer_range.offset,
          .size = barrier.buffer_range.size,
      });
      break;
    }
    case RenderGraphResourceType::TransientTexture:
    case RenderGraphResourceType::TransientBuffer:
      break;
    case RenderGraphResourceType::Backbuffer:
      if (!swapchain_) {
        return false;
      }
      RHITextureState before_state;
      RHITextureState after_state;
      if (!ToRHITextureState(barrier.before_state, &before_state) ||
          !ToRHITextureState(barrier.after_state, &after_state) ||
          before_state == after_state) {
        break;
      }
      backbuffer_barriers.push_back({
          .swapchain = swapchain_,
          .image_index = image_index,
          .before_state = before_state,
          .after_state = after_state,
      });
      break;
    }
  }

  if (texture_barriers.empty() && buffer_barriers.empty() &&
      backbuffer_barriers.empty()) {
    return true;
  }
  return command_buffer->ResourceBarrier(texture_barriers, buffer_barriers,
                                         backbuffer_barriers);
}

bool Renderer::EmitBackbufferBarrier(IRHICommandBuffer *command_buffer,
                                     uint32_t image_index,
                                     RHITextureState before_state,
                                     RHITextureState after_state) {
  if (!command_buffer || !swapchain_ || before_state == after_state) {
    return true;
  }
  const std::vector<RHIBackbufferBarrier> barriers = {
      RHIBackbufferBarrier{
          .swapchain = swapchain_,
          .image_index = image_index,
          .before_state = before_state,
          .after_state = after_state,
      },
  };
  return command_buffer->ResourceBarrier({}, {}, barriers);
}

RHIFormat Renderer::ResolveTargetFormat(TextureHandle texture) const {
  if (texture == BACKBUFFER_TEXTURE) {
    return GetBackbufferFormat();
  }
  IRHITexture *target = ResolveTexture(texture);
  return target ? target->GetFormat() : RHIFormat::R8G8B8A8_UNORM;
}

TextureHandle
Renderer::ResolveMaterialTextureBinding(const ShaderParameterBlock &parameters,
                                        ParameterId id, const std::string &name,
                                        bool use_environment_fallback) const {
  if (use_environment_fallback && name == "gSceneColor" &&
      active_scene_color_texture_ != INVALID_TEXTURE) {
    return active_scene_color_texture_;
  }
  if (use_environment_fallback && name == "gSceneDepth" &&
      active_scene_depth_texture_ != INVALID_TEXTURE) {
    return active_scene_depth_texture_;
  }
  if (use_environment_fallback && IsRendererOwnedTextureBinding(name)) {
    if (name == "gIrradianceMap") {
      return current_frame_data_->environment.irradiance;
    }
    if (name == "gPrefilteredMap") {
      return current_frame_data_->environment.prefiltered;
    }
    if (name == "gBRDFLUT") {
      return current_frame_data_->environment.brdf_lut;
    }
  }

  // A shader-declared white 2D default is incompatible with a shadow array.
  // Preserve an application-provided shadow pair when its uniform is bound.
  if (use_environment_fallback && current_frame_data_ && name == "gShadowMap" &&
      current_frame_data_->inactive_directional_shadow_map != INVALID_TEXTURE &&
      !parameters.GetBuffer(ParameterId::Literal("gShadowData"))) {
    return current_frame_data_->inactive_directional_shadow_map;
  }
  TextureHandle texture_handle = parameters.GetTexture(id);
  if (texture_handle != INVALID_TEXTURE) {
    return texture_handle;
  }
  if (!use_environment_fallback)
    return INVALID_TEXTURE;
  if (name == "gIrradianceMap")
    return current_frame_data_->environment.irradiance;
  if (name == "gPrefilteredMap")
    return current_frame_data_->environment.prefiltered;
  if (name == "gBRDFLUT")
    return current_frame_data_->environment.brdf_lut;
  if (name == "gSkybox" || name == "gSkyboxMap" || name == "gEnvironmentMap") {
    return current_frame_data_->environment.skybox;
  }
  return INVALID_TEXTURE;
}

ShaderParameterBlock Renderer::BuildParametersWithTextureSamplingTransforms(
    ShaderParameterBlock parameters, const PipelineResource &pipeline_resource,
    bool use_environment_fallback) const {
  for (const auto &binding : pipeline_resource.layout.descriptor_bindings) {
    if (binding.descriptor_type != RHIDescriptorType::CombinedImageSampler) {
      continue;
    }

    const std::string parameter_name =
        render_detail::TextureSamplingUvTransformParameterName(binding.name);
    const ShaderProperty *property =
        FindProperty(pipeline_resource.layout, parameter_name);
    if (!property || property->type != ShaderPropertyType::Vector4) {
      continue;
    }

    Vec4 uv_transform = render_detail::IdentityTextureSamplingUvTransform();
    const TextureHandle texture_handle = ResolveMaterialTextureBinding(
        parameters, binding.id, binding.name, use_environment_fallback);
    const auto texture_it = textures_.find(texture_handle);
    if (texture_handle != INVALID_TEXTURE && texture_it != textures_.end() &&
        texture_it->second.rhi_texture) {
      TextureSamplingRegion sampling_region;
      if (render_detail::ResolveTextureSamplingRegion(
              texture_it->second.render_texture, texture_it->second.render_desc,
              texture_it->second.rhi_texture->GetWidth(),
              texture_it->second.rhi_texture->GetHeight(), &sampling_region)) {
        uv_transform =
            render_detail::TextureSamplingRegionToUvTransform(sampling_region);
      }
    }
    parameters.SetVector4(parameter_name, uv_transform);
  }

  return parameters;
}

bool Renderer::PrepareMaterialResources(
    const ShaderParameterBlock &parameters,
    const PipelineResource &pipeline_resource, IRHIPipeline *pipeline,
    bool use_environment_fallback,
    std::vector<PreparedBindGroup> *prepared_bind_groups) {
  if (!pipeline || !prepared_bind_groups) {
    return false;
  }
  prepared_bind_groups->clear();
  if (pipeline_resource.layout.descriptor_bindings.empty())
    return true;

  std::unordered_map<uint32_t, IRHIBindGroup *> bind_groups_by_set;
  std::unordered_set<uint32_t> bound_sets;

  auto allocate_bind_group = [&](uint32_t set) -> IRHIBindGroup * {
    IRHIBindGroup *&bind_group = bind_groups_by_set[set];
    if (bind_group)
      return bind_group;
    auto allocated_group = bind_group_pool_->AllocateBindGroup(pipeline, set);
    bind_group = allocated_group.get();
    if (bind_group) {
      if (current_frame_slot_ >= frame_bind_groups_.size()) {
        frame_bind_groups_.resize(current_frame_slot_ + 1);
      }
      frame_bind_groups_[current_frame_slot_].push_back(
          std::move(allocated_group));
    }
    return bind_group;
  };

  for (const auto &binding : pipeline_resource.layout.descriptor_bindings) {
    IRHIBindGroup *bind_group = nullptr;
    if (binding.descriptor_type == RHIDescriptorType::CombinedImageSampler) {
      const TextureHandle texture_handle = ResolveMaterialTextureBinding(
          parameters, binding.id, binding.name, use_environment_fallback);
      auto texture_it = textures_.find(texture_handle);
      IRHITexture *texture = nullptr;
      IRHISampler *sampler = nullptr;
      if (texture_handle != INVALID_TEXTURE && texture_it != textures_.end()) {
        texture = texture_it->second.rhi_texture;
        sampler = texture_it->second.rhi_sampler;
      }
      if (!texture || !sampler) {
        texture =
            binding.texture_dimension == ShaderTextureDimension::TextureCube
                ? fallback_texture_cube_.get()
                : fallback_texture_2d_.get();
        sampler = fallback_sampler_.get();
      }
      if (!texture || !sampler)
        return false;
      bind_group = allocate_bind_group(binding.set);
      if (!bind_group)
        return false;
      bind_group_pool_->WriteImageSampler(bind_group, binding.binding, texture,
                                          sampler);
    } else {
      MaterialBufferBinding buffer_binding;
      if (const MaterialBufferBinding *material_buffer =
              parameters.GetBuffer(binding.id)) {
        buffer_binding = *material_buffer;
      } else if (use_environment_fallback && current_frame_data_ &&
                 binding.name == "gShadowData" &&
                 current_frame_data_->inactive_directional_shadow_data !=
                     INVALID_BUFFER) {
        buffer_binding.buffer =
            current_frame_data_->inactive_directional_shadow_data;
      } else if (binding.name == "gJointMatrices") {
        buffer_binding.buffer = default_skinning_buffer_;
        buffer_binding.range = sizeof(Mat4);
      } else if (binding.name == "gInstanceData") {
        buffer_binding.buffer = default_instance_buffer_;
        buffer_binding.range = sizeof(InstanceData);
      } else if (binding.name == "gForwardPlusFrame") {
        buffer_binding.buffer = forward_plus_frame_buffer_;
        buffer_binding.range = sizeof(GPUForwardPlusFrame);
      } else if (binding.name == "gForwardPlusLights") {
        buffer_binding.buffer = forward_plus_lights_buffer_;
        buffer_binding.range = forward_plus_lights_capacity_;
      } else if (binding.name == "gForwardPlusTiles") {
        buffer_binding.buffer = forward_plus_tiles_buffer_;
        buffer_binding.range = forward_plus_tiles_capacity_;
      } else if (binding.name == "gForwardPlusLightIndices") {
        buffer_binding.buffer = forward_plus_indices_buffer_;
        buffer_binding.range = forward_plus_indices_capacity_;
      } else {
        LOG_ERROR("Missing required buffer descriptor '{}'", binding.name);
        return false;
      }
      auto buffer_it = buffers_.find(buffer_binding.buffer);
      if (buffer_it == buffers_.end() || !buffer_it->second.buffer) {
        LOG_ERROR("Invalid buffer for descriptor '{}'", binding.name);
        return false;
      }
      bind_group = allocate_bind_group(binding.set);
      if (!bind_group)
        return false;
      bind_group_pool_->WriteBuffer(
          bind_group, binding.binding, buffer_it->second.buffer.get(),
          buffer_binding.offset, buffer_binding.range, binding.descriptor_type);
    }
    if (bind_group)
      bound_sets.insert(binding.set);
  }

  std::vector<uint32_t> ordered_sets(bound_sets.begin(), bound_sets.end());
  std::sort(ordered_sets.begin(), ordered_sets.end());
  prepared_bind_groups->reserve(ordered_sets.size());
  for (uint32_t set : ordered_sets) {
    prepared_bind_groups->push_back({
        .set = set,
        .group = bind_groups_by_set[set],
    });
  }
  return true;
}

bool Renderer::BindMaterialResources(IRHICommandBuffer *command_buffer,
                                     const ShaderParameterBlock &parameters,
                                     const PipelineResource &pipeline_resource,
                                     IRHIPipeline *pipeline,
                                     bool use_environment_fallback) {
  if (!command_buffer) {
    return false;
  }
  std::vector<PreparedBindGroup> bind_groups;
  if (!PrepareMaterialResources(parameters, pipeline_resource, pipeline,
                                use_environment_fallback, &bind_groups)) {
    return false;
  }
  for (const PreparedBindGroup &binding : bind_groups) {
    if (!command_buffer->BindBindGroup(pipeline, binding.group, binding.set)) {
      return false;
    }
  }
  return true;
}

bool Renderer::DispatchCompute(IRHICommandBuffer *command_buffer,
                               TechniqueHandle technique,
                               uint32_t group_count_x, uint32_t group_count_y,
                               uint32_t group_count_z,
                               const PassParameters &parameters) {
  auto it = pipelines_.find(technique.pipeline);
  if (!command_buffer || it == pipelines_.end() || !it->second.pipeline ||
      it->second.pipeline->GetBindPoint() != RHIPipelineBindPoint::Compute) {
    return false;
  }
  const auto &resource = it->second;
  command_buffer->BindPipeline(resource.pipeline.get());
  const ShaderParameterBlock resolved_parameters =
      BuildParametersWithTextureSamplingTransforms(parameters, resource, false);
  if (!BindMaterialResources(command_buffer, resolved_parameters, resource,
                             resource.pipeline.get(), false)) {
    return false;
  }
  if (resource.layout.push_constant_size > 0) {
    std::vector<uint8_t> data(resource.layout.push_constant_size, 0);
    ApplyMaterialPushConstants(data, resource.layout, resolved_parameters);
    command_buffer->SetTransientShaderData(
        resource.pipeline.get(), resource.layout.push_constant_stage_flags, 0,
        static_cast<uint32_t>(data.size()), data.data());
  }
  if (!command_buffer->Dispatch(group_count_x, group_count_y, group_count_z)) {
    return false;
  }
  return command_buffer->ComputeMemoryBarrier();
}

bool Renderer::RenderDepthPass(IRHICommandBuffer *command_buffer,
                               TechniqueHandle technique,
                               IRHITexture *depth_texture, uint32_t layer,
                               uint32_t width, uint32_t height,
                               const std::vector<DrawCall> &draws,
                               const PassParameters &pass_parameters) {
  DepthRenderPassDesc desc;
  desc.technique = technique;
  desc.depth_texture = depth_texture;
  desc.layer = layer;
  desc.width = width;
  desc.height = height;
  desc.draws = &draws;
  desc.pass_parameters = pass_parameters;
  return RenderDepthPass(command_buffer, desc);
}

bool Renderer::RenderDepthPass(IRHICommandBuffer *command_buffer,
                               const DepthRenderPassDesc &desc) {
  if (!command_buffer || !desc.depth_texture || !desc.draws ||
      pipelines_.find(desc.technique.pipeline) == pipelines_.end() ||
      !command_buffer->BeginDepthRendering(
          desc.depth_texture, desc.layer, desc.width, desc.height,
          ToRHIDepthOps(desc.depth_attachment_ops))) {
    return false;
  }
  std::vector<const DrawCall *> opaque_shadow_sources;
  std::vector<const DrawCall *> masked_shadow_sources;
  opaque_shadow_sources.reserve(desc.draws->size());
  masked_shadow_sources.reserve(desc.draws->size());
  FrameParams culling_frame;
  culling_frame.view_proj = desc.culling_view_projection;
  for (const DrawCall &draw : *desc.draws) {
    if (!draw.casts_shadow) {
      continue;
    }
    if (desc.frustum_culling) {
      const auto mesh = meshes_.find(draw.mesh);
      if (mesh != meshes_.end() &&
          !IsDrawVisible(draw, mesh->second, culling_frame)) {
        continue;
      }
    }
    const Material *material = nullptr;
    Material resolved_material;
    if (draw.material_handle != INVALID_MATERIAL) {
      const auto concrete = materials_.find(draw.material_handle);
      if (concrete != materials_.end()) {
        material = &concrete->second;
      } else if (ResolveMaterialResource(draw.material_handle,
                                         &resolved_material)) {
        material = &resolved_material;
      }
    }
    if (material && material->GetAlphaMode() == MaterialAlphaMode::Mask &&
        desc.masked_technique.IsValid()) {
      masked_shadow_sources.push_back(&draw);
    } else {
      opaque_shadow_sources.push_back(&draw);
    }
  }

  auto render_shadow_group =
      [&](const std::vector<const DrawCall *> &sources,
          TechniqueHandle technique, TechniqueHandle instanced_technique,
          bool ignore_material_state) {
        if (sources.empty()) {
          return true;
        }
        std::vector<DrawCall> shadow_draws;
        AutoInstanceBatchResult batch_result;
        if (automatic_instancing_enabled_ && instanced_technique.IsValid()) {
          batch_result = BuildAutoInstancedDraws(
              sources, ShaderPassType::DepthOnly, RHIFormat::B8G8R8A8_SRGB,
              0, true, &shadow_draws, instanced_technique.pipeline,
              ignore_material_state);
        } else {
          shadow_draws.reserve(sources.size());
          for (const DrawCall *draw : sources) {
            shadow_draws.push_back(*draw);
          }
        }

        render_threading_stats_.source_draw_count += sources.size();
        render_threading_stats_.visible_draw_count += sources.size();
        render_threading_stats_.submitted_draw_count += shadow_draws.size();
        render_threading_stats_.instanced_batch_count +=
            batch_result.instanced_batch_count;
        render_threading_stats_.instanced_instance_count +=
            batch_result.instanced_instance_count;
        render_threading_stats_.draw_reduction_count +=
            batch_result.draw_reduction_count;

        for (const DrawCall &source : shadow_draws) {
          DrawCall draw = source;
          draw.material.MergeFrom(desc.pass_parameters);
          const PipelineHandle technique_pipeline =
              draw.instance_buffer != INVALID_INSTANCE_BUFFER &&
                      instanced_technique.IsValid()
                  ? instanced_technique.pipeline
                  : technique.pipeline;
          ExecuteDrawCall(command_buffer, draw, desc.width, desc.height,
                          RenderViewport{}, nullptr,
                          RHIFormat::B8G8R8A8_SRGB, 0, true,
                          ShaderPassType::DepthOnly, technique_pipeline);
        }
        return true;
      };

  if (!render_shadow_group(opaque_shadow_sources, desc.technique,
                           desc.instanced_technique, true) ||
      !render_shadow_group(masked_shadow_sources, desc.masked_technique,
                           desc.masked_instanced_technique, false)) {
    command_buffer->EndDepthRendering(desc.depth_texture, desc.layer);
    return false;
  }
  return command_buffer->EndDepthRendering(desc.depth_texture, desc.layer);
}

void Renderer::UpdateForwardPlusBuffers() {
  if (!device_) {
    return;
  }

  const uint32_t render_width = std::max(1u, GetRenderWidth());
  const uint32_t render_height = std::max(1u, GetRenderHeight());
  const uint32_t tile_size =
      std::max(1u, current_frame_data_->forward_plus.tile_size == 0
                       ? kForwardPlusDefaultTileSize
                       : current_frame_data_->forward_plus.tile_size);
  const uint32_t tile_count_x =
      std::max(1u, (render_width + tile_size - 1) / tile_size);
  const uint32_t tile_count_y =
      std::max(1u, (render_height + tile_size - 1) / tile_size);
  const uint32_t tile_count = tile_count_x * tile_count_y;
  const uint32_t max_lights =
      std::max(1u, current_frame_data_->forward_plus.max_lights == 0
                       ? kForwardPlusFallbackMaxLights
                       : current_frame_data_->forward_plus.max_lights);
  const uint32_t max_lights_per_tile =
      std::max(1u, current_frame_data_->forward_plus.max_lights_per_tile == 0
                       ? kForwardPlusFallbackMaxLightsPerTile
                       : current_frame_data_->forward_plus.max_lights_per_tile);

  std::vector<GPUForwardLight> lights;
  lights.reserve(max_lights);
  auto push_light = [&](const GPUForwardLight &light) {
    if (lights.size() < max_lights) {
      lights.push_back(light);
    }
  };

  for (const DirectionalLight &source :
       current_frame_data_->directional_lights) {
    GPUForwardLight light;
    light.position_range = Vec4(0.0f);
    light.direction_outer_cos = Vec4(Normalize(source.direction), 0.0f);
    light.color_intensity = Vec4(source.color, source.intensity);
    light.params =
        Vec4(static_cast<float>(GPULightType::Directional), -1.0f, 0.0f, 0.0f);
    light.extra = Vec4(0.0f);
    push_light(light);
  }

  int32_t shadow_layer = 0;
  for (const PointLight &source : current_frame_data_->point_lights) {
    GPUForwardLight light;
    light.position_range = Vec4(source.position, std::max(0.01f, source.range));
    light.direction_outer_cos = Vec4(0.0f);
    light.color_intensity = Vec4(source.color, source.intensity);
    const float first_shadow_layer =
        source.casts_shadow ? static_cast<float>(shadow_layer) : -1.0f;
    light.params = Vec4(static_cast<float>(GPULightType::Point),
                        first_shadow_layer, source.shadow_bias, 0.0f);
    light.extra = Vec4(0.0f);
    push_light(light);
    if (source.casts_shadow)
      shadow_layer += 6;
  }
  for (const SpotLight &source : current_frame_data_->spot_lights) {
    GPUForwardLight light;
    light.position_range = Vec4(source.position, std::max(0.01f, source.range));
    light.direction_outer_cos =
        Vec4(Normalize(source.direction), std::cos(source.outer_cone_angle));
    light.color_intensity = Vec4(source.color, source.intensity);
    const float first_shadow_layer =
        source.casts_shadow ? static_cast<float>(shadow_layer) : -1.0f;
    light.params = Vec4(static_cast<float>(GPULightType::Spot),
                        std::cos(source.inner_cone_angle), first_shadow_layer,
                        source.shadow_bias);
    light.extra = Vec4(0.0f);
    push_light(light);
    if (source.casts_shadow)
      ++shadow_layer;
  }
  for (const AreaLight &source : current_frame_data_->area_lights) {
    GPUForwardLight light;
    light.position_range = Vec4(source.position, std::max(0.01f, source.range));
    light.direction_outer_cos = Vec4(Normalize(source.direction), 0.0f);
    light.color_intensity = Vec4(source.color, source.intensity);
    const float first_shadow_layer =
        source.casts_shadow ? static_cast<float>(shadow_layer) : -1.0f;
    const GPULightType type = source.shape == AreaLightShape::Circle
                                  ? GPULightType::CircleArea
                                  : GPULightType::RectangleArea;
    light.params = Vec4(static_cast<float>(type), source.width, source.height,
                        first_shadow_layer);
    light.extra = Vec4(source.up, source.shadow_bias);
    push_light(light);
    if (source.casts_shadow)
      ++shadow_layer;
  }
  if (lights.empty()) {
    GPUForwardLight empty_light;
    empty_light.color_intensity = Vec4(0.0f);
    lights.push_back(empty_light);
  }

  std::vector<GPUForwardTile> tiles(tile_count);
  std::vector<uint32_t> indices(
      static_cast<size_t>(tile_count) * max_lights_per_tile, 0);
  const FrameParams &frame = current_frame_data_->frame;
  struct LightTileBounds {
    bool visible = false;
    bool full_screen = false;
    uint32_t min_x = 0;
    uint32_t min_y = 0;
    uint32_t max_x = 0;
    uint32_t max_y = 0;
  };
  std::vector<LightTileBounds> light_bounds(lights.size());
  const bool can_project = current_frame_data_->forward_plus.enabled &&
                           MatrixLooksUsable(frame.view) &&
                           MatrixLooksUsable(frame.projection) &&
                           MatrixLooksUsable(frame.view_proj);
  for (uint32_t light_index = 0;
       light_index < static_cast<uint32_t>(lights.size()); ++light_index) {
    const GPUForwardLight &light = lights[light_index];
    LightTileBounds &bounds = light_bounds[light_index];
    const uint32_t type = static_cast<uint32_t>(light.params.x);
    if (type == static_cast<uint32_t>(GPULightType::Directional) ||
        !can_project) {
      bounds.visible = true;
      bounds.full_screen = true;
      bounds.max_x = tile_count_x - 1;
      bounds.max_y = tile_count_y - 1;
      continue;
    }
    bounds.visible = ProjectSphereToTiles(
        Vec3(light.position_range), light.position_range.w, frame, render_width,
        render_height, tile_size, tile_count_x, tile_count_y, &bounds.min_x,
        &bounds.min_y, &bounds.max_x, &bounds.max_y);
  }
  for (uint32_t tile_y = 0; tile_y < tile_count_y; ++tile_y) {
    for (uint32_t tile_x = 0; tile_x < tile_count_x; ++tile_x) {
      const uint32_t tile_index = tile_y * tile_count_x + tile_x;
      GPUForwardTile &tile = tiles[tile_index];
      tile.offset = tile_index * max_lights_per_tile;
      tile.count = 0;
      for (uint32_t light_index = 0;
           light_index < static_cast<uint32_t>(lights.size()); ++light_index) {
        const LightTileBounds &bounds = light_bounds[light_index];
        const bool affects_tile =
            bounds.visible &&
            (bounds.full_screen ||
             (tile_x >= bounds.min_x && tile_x <= bounds.max_x &&
              tile_y >= bounds.min_y && tile_y <= bounds.max_y));
        if (!affects_tile || tile.count >= max_lights_per_tile) {
          continue;
        }
        indices[tile.offset + tile.count] = light_index;
        ++tile.count;
      }
    }
  }

  GPUForwardPlusFrame gpu_frame;
  gpu_frame.light_counts =
      UVec4(static_cast<uint32_t>(lights.size()),
            static_cast<uint32_t>(current_frame_data_->point_lights.size()),
            static_cast<uint32_t>(current_frame_data_->spot_lights.size()),
            static_cast<uint32_t>(current_frame_data_->area_lights.size()));
  gpu_frame.tile_info =
      UVec4(tile_count_x, tile_count_y, tile_size, max_lights_per_tile);
  gpu_frame.ambient = Vec4(current_frame_data_->ambient.color,
                           current_frame_data_->ambient.intensity);
  gpu_frame.camera_pos_time = Vec4(current_frame_data_->frame.camera_pos,
                                   current_frame_data_->frame.time);
  gpu_frame.view = current_frame_data_->frame.view;
  gpu_frame.projection = current_frame_data_->frame.projection;
  gpu_frame.view_proj = current_frame_data_->frame.view_proj;
  gpu_frame.inverse_view_proj = Inverse(current_frame_data_->frame.view_proj);
  gpu_frame.screen_size =
      Vec4(static_cast<float>(render_width), static_cast<float>(render_height),
           1.0f / static_cast<float>(render_width),
           1.0f / static_cast<float>(render_height));

  auto ensure_buffer = [&](BufferHandle *handle, size_t *capacity, size_t size,
                           RHIBufferUsage usage, uint32_t structure_stride,
                           const void *data) {
    if (*handle == INVALID_BUFFER || *capacity < size) {
      if (*handle != INVALID_BUFFER) {
        DestroyBuffer(*handle);
      }
      *handle = CreateBuffer({
          .size = size,
          .usage = usage,
          .structure_stride = structure_stride,
          .memory_class = RHIMemoryClass::CpuToGpu,
          .initial_data = data,
          .debug_name = "Forward+ frame buffer",
      });
      *capacity = *handle == INVALID_BUFFER ? 0 : size;
    } else {
      UpdateBuffer(*handle, data, size);
    }
  };

  ensure_buffer(&forward_plus_frame_buffer_, &forward_plus_frame_capacity_,
                 sizeof(gpu_frame), RHIBufferUsage::Uniform, 0, &gpu_frame);
  const size_t lights_size = sizeof(GPUForwardLight) * lights.size();
  ensure_buffer(&forward_plus_lights_buffer_, &forward_plus_lights_capacity_,
                 lights_size, RHIBufferUsage::Storage,
                 sizeof(GPUForwardLight), lights.data());
  const size_t tiles_size = sizeof(GPUForwardTile) * tiles.size();
  ensure_buffer(&forward_plus_tiles_buffer_, &forward_plus_tiles_capacity_,
                 tiles_size, RHIBufferUsage::Storage,
                 sizeof(GPUForwardTile), tiles.data());
  const size_t indices_size = sizeof(uint32_t) * indices.size();
  ensure_buffer(&forward_plus_indices_buffer_, &forward_plus_indices_capacity_,
                 indices_size, RHIBufferUsage::Storage, sizeof(uint32_t),
                 indices.data());
}

bool Renderer::BeginColorPass(
    IRHICommandBuffer *command_buffer, uint32_t image_index,
    TextureHandle color_target, TextureHandle depth_target,
    const Vec4 &clear_color,
    const RenderGraphAttachmentOps &color_attachment_ops,
    const RenderGraphAttachmentOps &depth_attachment_ops, uint32_t *width,
    uint32_t *height, RHIRenderingContents contents) {
  if (!command_buffer || !width || !height) {
    return false;
  }
  const RHIAttachmentOps rhi_color_ops =
      ToRHIColorOps(color_attachment_ops, clear_color);
  const RHIAttachmentOps rhi_depth_ops = ToRHIDepthOps(depth_attachment_ops);
  if (color_target == BACKBUFFER_TEXTURE) {
    *width = swapchain_->GetWidth();
    *height = swapchain_->GetHeight();
    if (!render_graph_backbuffer_barriers_active_ &&
        !EmitBackbufferBarrier(command_buffer, image_index,
                               RHITextureState::Present,
                               RHITextureState::ColorAttachment)) {
      return false;
    }
    return command_buffer->BeginSwapchainRendering(
        swapchain_, image_index, rhi_color_ops,
        depth_target == BACKBUFFER_TEXTURE, rhi_depth_ops, contents);
  }

  IRHITexture *color = ResolveTexture(color_target);
  IRHITexture *depth =
      depth_target == INVALID_TEXTURE ? nullptr : ResolveTexture(depth_target);
  if (!color || (depth_target != INVALID_TEXTURE && !depth)) {
    return false;
  }
  if (!GetTextureLogicalExtent(color_target, width, height)) {
    return false;
  }
  if (depth) {
    uint32_t depth_width = 0;
    uint32_t depth_height = 0;
    if (!GetTextureLogicalExtent(depth_target, &depth_width, &depth_height)) {
      return false;
    }
    if (depth_width != *width || depth_height != *height) {
      LOG_ERROR("Render texture color/depth sizes do not match");
      return false;
    }
  }
  return command_buffer->BeginTextureRendering(color, depth, *width, *height,
                                               rhi_color_ops, rhi_depth_ops,
                                               contents);
}

bool Renderer::EndColorPass(IRHICommandBuffer *command_buffer,
                            uint32_t image_index, TextureHandle color_target,
                            TextureHandle depth_target) {
  if (color_target == BACKBUFFER_TEXTURE) {
    if (!command_buffer->EndSwapchainRendering(swapchain_, image_index)) {
      return false;
    }
    return render_graph_backbuffer_barriers_active_ ||
           EmitBackbufferBarrier(command_buffer, image_index,
                                 RHITextureState::ColorAttachment,
                                 RHITextureState::Present);
  }
  return command_buffer->EndTextureRendering(
      ResolveTexture(color_target),
      depth_target == INVALID_TEXTURE ? nullptr : ResolveTexture(depth_target));
}

bool Renderer::BeginBackbufferLoadPass(
    IRHICommandBuffer *command_buffer, uint32_t image_index,
    const RenderGraphAttachmentOps &color_attachment_ops, uint32_t *width,
    uint32_t *height) {
  if (!command_buffer || !swapchain_ || !width || !height) {
    return false;
  }
  *width = swapchain_->GetWidth();
  *height = swapchain_->GetHeight();
  if (!render_graph_backbuffer_barriers_active_ &&
      !EmitBackbufferBarrier(command_buffer, image_index,
                             RHITextureState::Present,
                             RHITextureState::ColorAttachment)) {
    return false;
  }
  return command_buffer->BeginSwapchainRendering(
      swapchain_, image_index, ToRHIColorOps(color_attachment_ops, Vec4(0.0f)),
      false);
}

bool Renderer::EndBackbufferPass(IRHICommandBuffer *command_buffer,
                                 uint32_t image_index) {
  if (!command_buffer || !swapchain_ ||
      !command_buffer->EndSwapchainRendering(swapchain_, image_index)) {
    return false;
  }
  return render_graph_backbuffer_barriers_active_ ||
         EmitBackbufferBarrier(command_buffer, image_index,
                               RHITextureState::ColorAttachment,
                               RHITextureState::Present);
}

bool Renderer::BeginColorPassMRT(
    IRHICommandBuffer *command_buffer,
    const std::vector<TextureHandle> &color_targets, TextureHandle depth_target,
    const Vec4 &clear_color,
    const RenderGraphAttachmentOps &color_attachment_ops,
    const RenderGraphAttachmentOps &depth_attachment_ops, uint32_t *width,
    uint32_t *height, RHIRenderingContents contents) {
  if (!command_buffer || !width || !height || color_targets.empty()) {
    return false;
  }
  const RHIAttachmentOps rhi_color_ops =
      ToRHIColorOps(color_attachment_ops, clear_color);
  const RHIAttachmentOps rhi_depth_ops = ToRHIDepthOps(depth_attachment_ops);
  std::vector<IRHITexture *> colors;
  colors.reserve(color_targets.size());
  bool first_color = true;
  for (TextureHandle target : color_targets) {
    if (target == BACKBUFFER_TEXTURE || target == INVALID_TEXTURE) {
      return false;
    }
    IRHITexture *texture = ResolveTexture(target);
    if (!texture) {
      return false;
    }
    uint32_t target_width = 0;
    uint32_t target_height = 0;
    if (!GetTextureLogicalExtent(target, &target_width, &target_height)) {
      return false;
    }
    if (first_color) {
      *width = target_width;
      *height = target_height;
      first_color = false;
    } else if (target_width != *width || target_height != *height) {
      LOG_ERROR("MRT color target sizes do not match");
      return false;
    }
    colors.push_back(texture);
  }
  IRHITexture *depth =
      depth_target == INVALID_TEXTURE ? nullptr : ResolveTexture(depth_target);
  if (depth_target != INVALID_TEXTURE && !depth) {
    return false;
  }
  if (depth) {
    uint32_t depth_width = 0;
    uint32_t depth_height = 0;
    if (!GetTextureLogicalExtent(depth_target, &depth_width, &depth_height)) {
      return false;
    }
    if (depth_width != *width || depth_height != *height) {
      LOG_ERROR("MRT color/depth target sizes do not match");
      return false;
    }
  }
  return command_buffer->BeginTextureRendering(colors, depth, *width, *height,
                                               rhi_color_ops, rhi_depth_ops,
                                               contents);
}

bool Renderer::EndColorPassMRT(IRHICommandBuffer *command_buffer,
                               const std::vector<TextureHandle> &color_targets,
                               TextureHandle depth_target) {
  std::vector<IRHITexture *> colors;
  colors.reserve(color_targets.size());
  for (TextureHandle target : color_targets) {
    colors.push_back(ResolveTexture(target));
  }
  return command_buffer->EndTextureRendering(
      colors,
      depth_target == INVALID_TEXTURE ? nullptr : ResolveTexture(depth_target));
}

bool Renderer::IsDrawVisible(const DrawCall &draw, const MeshResource &mesh,
                             const FrameParams &frame) const {
  if (!draw.frustum_culling || !MatrixLooksUsable(frame.view_proj)) {
    return true;
  }
  const BoundingSphere &local_bounds =
      ResolveDrawRange(mesh, draw.submesh_index).bounds;
  const BoundingSphere world_bounds =
      TransformBounds(local_bounds, draw.model_matrix);
  return SphereIntersectsFrustum(world_bounds, frame.view_proj);
}

std::vector<Renderer::MeshResource::SubmeshRange>
Renderer::BuildSubmeshRanges(const MeshData &mesh_data,
                             const BoundingSphere &full_bounds) const {
  std::vector<MeshSubmeshRange> source_ranges = mesh_data.submeshes;
  if (source_ranges.empty()) {
    MeshSubmeshRange range;
    range.first_index = 0;
    range.index_count = static_cast<uint32_t>(mesh_data.indices.size());
    range.first_vertex = 0;
    range.vertex_count = static_cast<uint32_t>(mesh_data.vertices.size());
    range.vertex_offset = 0;
    source_ranges.push_back(range);
  }

  std::vector<MeshResource::SubmeshRange> ranges;
  ranges.reserve(source_ranges.size());
  for (const MeshSubmeshRange &source : source_ranges) {
    MeshResource::SubmeshRange range;
    range.first_index = source.first_index;
    range.index_count = source.index_count;
    range.first_vertex = source.first_vertex;
    range.vertex_count = source.vertex_count;
    range.vertex_offset = source.vertex_offset;
    range.bounds = ComputeBounds(mesh_data, source);
    if (range.bounds.radius <= 0.0f) {
      range.bounds = full_bounds;
    }
    ranges.push_back(range);
  }
  return ranges;
}

const Renderer::MeshResource::SubmeshRange &
Renderer::ResolveDrawRange(const MeshResource &mesh,
                           uint32_t submesh_index) const {
  if (!mesh.submeshes.empty() && submesh_index < mesh.submeshes.size()) {
    return mesh.submeshes[submesh_index];
  }
  static const MeshResource::SubmeshRange kEmptyRange;
  return mesh.submeshes.empty() ? kEmptyRange : mesh.submeshes.front();
}

PipelineHandle Renderer::ResolveDrawPipelineHandle(
    const DrawCall &draw, ShaderPassType pass_type,
    RHIFormat color_format, uint32_t color_attachment_count,
    bool has_depth) {
  static const std::vector<std::string> kNoKeywords;
  RenderState render_state;
  ShaderHandle shader_handle = INVALID_SHADER;
  const std::vector<std::string> *shader_keywords = &kNoKeywords;
  Material resolved_parameters;
  const Material *material = nullptr;
  if (draw.material_handle != INVALID_MATERIAL) {
    const auto concrete = materials_.find(draw.material_handle);
    if (concrete != materials_.end()) {
      material = &concrete->second;
    } else if (ResolveMaterialResource(draw.material_handle,
                                       &resolved_parameters)) {
      material = &resolved_parameters;
    }
  }
  if (material) {
    render_state = material->GetRenderState();
    shader_handle = material->GetShader();
    shader_keywords = &material->GetEnabledKeywords();
  }
  auto found = material_shaders_.find(shader_handle);
  if (found == material_shaders_.end()) {
    ReportShaderDiagnosticOnce("invalid-shader:" +
                                   std::to_string(shader_handle.ToPacked()),
                               "Draw references an invalid Shader handle " +
                                   std::to_string(shader_handle.ToPacked()) +
                                   "; using the built-in error Shader");
    return ResolveErrorShaderPipeline(pass_type, color_format,
                                      color_attachment_count, has_depth);
  }
  for (auto &pass : found->second.passes) {
    if (pass.desc.type == pass_type) {
      const PipelineHandle pipeline = ResolveShaderPassVariant(
          found->second, pass, *shader_keywords, render_state,
          BuildPipelineVariantKey(color_format, color_attachment_count,
                                  has_depth));
      if (pipeline != INVALID_PIPELINE || shader_handle == error_shader_) {
        return pipeline;
      }
      ReportShaderDiagnosticOnce(
          "variant-failed:" + std::to_string(shader_handle.ToPacked()) + ':' +
              std::to_string(static_cast<uint32_t>(pass_type)) + ':' +
              BuildShaderKeywordVariantKey(*shader_keywords),
          "Shader '" + found->second.desc.name +
              "' failed to create a pass variant; using the built-in "
              "error Shader");
      return ResolveErrorShaderPipeline(pass_type, color_format,
                                        color_attachment_count, has_depth);
    }
  }
  ReportShaderDiagnosticOnce(
      "missing-pass:" + std::to_string(shader_handle.ToPacked()) + ':' +
          std::to_string(static_cast<uint32_t>(pass_type)),
      "Shader '" + found->second.desc.name +
          "' does not provide requested pass " +
          std::to_string(static_cast<uint32_t>(pass_type)) +
          "; using the built-in "
          "error "
          "Shader when the pass is color-visible");
  return ResolveErrorShaderPipeline(pass_type, color_format,
                                    color_attachment_count, has_depth);
}

RenderQueue Renderer::ResolveDrawRenderQueue(const DrawCall &draw) const {
  if (draw.material_handle == INVALID_MATERIAL) {
    return RenderQueue::Opaque;
  }
  const Material *material = nullptr;
  Material resolved;
  const auto concrete = materials_.find(draw.material_handle);
  if (concrete != materials_.end()) {
    material = &concrete->second;
  } else if (ResolveMaterialResource(draw.material_handle, &resolved)) {
    material = &resolved;
  }
  if (!material) {
    return RenderQueue::Opaque;
  }
  const RenderState &state = material->GetRenderState();
  return ResolveRenderQueue(state.render_queue, state.blend_enable);
}

int32_t Renderer::ResolveDrawTransparentPriority(const DrawCall &draw) const {
  if (draw.material_handle == INVALID_MATERIAL) {
    return 0;
  }
  const auto concrete = materials_.find(draw.material_handle);
  if (concrete != materials_.end()) {
    return concrete->second.GetTransparentPriority();
  }
  Material resolved;
  return ResolveMaterialResource(draw.material_handle, &resolved)
             ? resolved.GetTransparentPriority()
             : 0;
}

PipelineHandle Renderer::ResolveErrorShaderPipeline(
    ShaderPassType requested_pass, RHIFormat color_format,
    uint32_t color_attachment_count, bool has_depth) {
  if (error_shader_ == INVALID_SHADER ||
      requested_pass == ShaderPassType::ShadowCaster ||
      requested_pass == ShaderPassType::DepthOnly ||
      requested_pass == ShaderPassType::Custom) {
    return INVALID_PIPELINE;
  }
  auto found = material_shaders_.find(error_shader_);
  if (found == material_shaders_.end()) {
    return INVALID_PIPELINE;
  }
  const ShaderPassType fallback_pass = requested_pass == ShaderPassType::GBuffer
                                           ? ShaderPassType::GBuffer
                                           : ShaderPassType::Forward;
  for (auto &pass : found->second.passes) {
    if (pass.desc.type == fallback_pass) {
      return ResolveShaderPassVariant(
          found->second, pass, {}, RenderState{},
          BuildPipelineVariantKey(color_format, color_attachment_count,
                                  has_depth));
    }
  }
  return INVALID_PIPELINE;
}

void Renderer::ReportShaderDiagnosticOnce(const std::string &key,
                                          const std::string &message) {
  if (shader_diagnostics_.insert(key).second) {
    LOG_ERROR("{}", message);
  }
  (void)message;
}

void Renderer::ReportMaterialMigrationOnce(const std::string &key,
                                           const std::string &message) {
  if (shader_diagnostics_.insert("migration:" + key).second) {
    LOG_WARN("{}", message);
  }
  (void)message;
}

void Renderer::PrepareVisibleDrawsSerial(
    LayerMask view_layer_mask, LayerMask pass_layer_mask,
    const FrameParams *view_frame, bool frustum_culling,
    std::vector<const DrawCall *> *visible_draws, size_t *visible_count) {
  if (!visible_draws) {
    return;
  }
  visible_draws->clear();
  visible_draws->reserve(current_frame_data_->draws.size());
  if (visible_count) {
    *visible_count = 0;
  }

  std::vector<PreparedDrawChunk::TransparentDraw> transparent_draws;
  std::vector<const DrawCall *> skybox_draws;
  for (size_t i = 0; i < current_frame_data_->draws.size(); ++i) {
    const DrawCall &draw = current_frame_data_->draws[i];
    if ((draw.layer_mask & view_layer_mask & pass_layer_mask) == 0) {
      continue;
    }
    auto mesh_it = meshes_.find(draw.mesh);
    if (mesh_it == meshes_.end()) {
      continue;
    }
    const FrameParams &culling_frame =
        view_frame ? *view_frame : current_frame_data_->frame;
    if (frustum_culling && current_frame_data_->frustum_culling_enabled &&
        !IsDrawVisible(draw, mesh_it->second, culling_frame)) {
      continue;
    }

    if (visible_count) {
      ++(*visible_count);
    }
    const RenderQueue render_queue = ResolveDrawRenderQueue(draw);
    if (render_queue != RenderQueue::Transparent) {
      if (render_queue == RenderQueue::Skybox) {
        skybox_draws.push_back(&draw);
        continue;
      }
      visible_draws->push_back(&draw);
      continue;
    }

    const Vec3 &camera_position = view_frame
                                      ? view_frame->camera_pos
                                      : current_frame_data_->frame.camera_pos;
    const Vec3 delta = Vec3(draw.model_matrix[3]) - camera_position;
    transparent_draws.push_back({
        .draw = &draw,
        .priority = ResolveDrawTransparentPriority(draw),
        .distance_sq = Dot(delta, delta),
        .source_index = i,
    });
  }

  std::stable_sort(transparent_draws.begin(), transparent_draws.end(),
                   [](const PreparedDrawChunk::TransparentDraw &lhs,
                      const PreparedDrawChunk::TransparentDraw &rhs) {
                     return TransparentDrawOrderBefore(
                         lhs.priority, lhs.distance_sq, lhs.source_index,
                         rhs.priority, rhs.distance_sq, rhs.source_index);
                   });
  visible_draws->reserve(visible_draws->size() + skybox_draws.size() +
                         transparent_draws.size());
  visible_draws->insert(visible_draws->end(), skybox_draws.begin(),
                        skybox_draws.end());
  for (const auto &transparent : transparent_draws) {
    visible_draws->push_back(transparent.draw);
  }
}

bool Renderer::ExecutePrepareDrawJob(PrepareDrawContext *context,
                                     uint32_t job_index) {
  if (!context || !context->renderer || job_index >= context->jobs.size() ||
      job_index >= context->chunks.size()) {
    return false;
  }

  const PrepareDrawContext::JobRange &job = context->jobs[job_index];
  PreparedDrawChunk &chunk = context->chunks[job.chunk_index];
  chunk.opaque_draws.clear();
  chunk.skybox_draws.clear();
  chunk.transparent_draws.clear();
  chunk.visible_count = 0;
  chunk.opaque_draws.reserve(job.end - job.begin);

  for (size_t i = job.begin; i < job.end; ++i) {
    const DrawCall &draw = current_frame_data_->draws[i];
    if ((draw.layer_mask & context->view_layer_mask &
         context->pass_layer_mask) == 0) {
      continue;
    }
    auto mesh_it = meshes_.find(draw.mesh);
    if (mesh_it == meshes_.end()) {
      continue;
    }
    const FrameParams &culling_frame = context->view_frame
                                           ? *context->view_frame
                                           : current_frame_data_->frame;
    if (context->frustum_culling &&
        current_frame_data_->frustum_culling_enabled &&
        !IsDrawVisible(draw, mesh_it->second, culling_frame)) {
      continue;
    }

    ++chunk.visible_count;
    const RenderQueue render_queue = ResolveDrawRenderQueue(draw);
    if (render_queue != RenderQueue::Transparent) {
      if (render_queue == RenderQueue::Skybox) {
        chunk.skybox_draws.push_back(&draw);
        continue;
      }
      chunk.opaque_draws.push_back(&draw);
      continue;
    }

    const Vec3 &camera_position = context->view_frame
                                      ? context->view_frame->camera_pos
                                      : current_frame_data_->frame.camera_pos;
    const Vec3 delta = Vec3(draw.model_matrix[3]) - camera_position;
    chunk.transparent_draws.push_back({
        .draw = &draw,
        .priority = ResolveDrawTransparentPriority(draw),
        .distance_sq = Dot(delta, delta),
        .source_index = i,
    });
  }

  return true;
}

bool Renderer::ExecuteRecordDrawJob(RecordDrawContext *context,
                                    uint32_t job_index) {
  if (!context || !context->renderer || !context->draws ||
      job_index >= context->jobs.size()) {
    return false;
  }
  const RecordDrawContext::JobRange &job = context->jobs[job_index];
  if (!job.command_buffer || job.end > context->draws->size() ||
      job.begin >= job.end) {
    return false;
  }
  bool success = true;
  for (size_t i = job.begin; i < job.end; ++i) {
    if (!RecordPreparedDrawCommand(job.command_buffer, (*context->draws)[i])) {
      success = false;
      break;
    }
  }
  return job.command_buffer->End() && success;
}

IRHICommandBuffer *
Renderer::AcquireSecondaryCommandBuffer(uint32_t frame_index) {
  if (!device_ ||
      !device_->GetCapabilities().supports_secondary_command_buffers) {
    return nullptr;
  }
  if (frame_index >= secondary_frame_pools_.size()) {
    secondary_frame_pools_.resize(frame_index + 1);
  }
  SecondaryFramePool &pool = secondary_frame_pools_[frame_index];
  if (pool.cursor == pool.command_buffers.size()) {
    RHICommandBufferDesc desc;
    desc.level = RHICommandBufferLevel::Secondary;
    desc.debug_name = "Renderer secondary frame " +
                      std::to_string(frame_index) + " list " +
                      std::to_string(pool.cursor);
    std::unique_ptr<IRHICommandBuffer> command_buffer =
        device_->CreateCommandBuffer(desc);
    if (!command_buffer ||
        command_buffer->GetLevel() != RHICommandBufferLevel::Secondary) {
      return nullptr;
    }
    pool.command_buffers.push_back(std::move(command_buffer));
  }
  return pool.command_buffers[pool.cursor++].get();
}

bool Renderer::RecordPreparedDrawsParallel(
    IRHICommandBuffer *primary,
    const std::vector<PreparedDrawCommand> &prepared_draws,
    const RHIRenderingInheritanceInfo &inheritance,
    std::vector<IRHICommandBuffer *> *executed_secondaries) {
  if (!primary || !executed_secondaries || prepared_draws.empty() ||
      primary->GetLevel() != RHICommandBufferLevel::Primary) {
    return false;
  }
  EnsureRenderWorkerPool();
  const uint32_t available_workers =
      render_worker_pool_ ? render_worker_pool_->WorkerCount() : 0;

  const uint32_t min_draws =
      std::max(1u, render_threading_config_.min_draws_per_recording_job);
  const uint32_t jobs_from_work = static_cast<uint32_t>(
      (prepared_draws.size() + min_draws - 1u) / min_draws);
  const uint32_t job_count =
      std::min({std::max(1u, jobs_from_work),
                std::max(1u, render_threading_config_
                                 .max_secondary_command_buffers_per_pass),
                std::max(1u, available_workers),
                static_cast<uint32_t>(prepared_draws.size())});

  if (!record_draw_context_) {
    record_draw_context_ = std::make_unique<RecordDrawContext>();
  }
  RecordDrawContext &context = *record_draw_context_;
  context.renderer = this;
  context.draws = &prepared_draws;
  context.jobs.resize(job_count);
  context.failed.store(false, std::memory_order_relaxed);
  executed_secondaries->clear();
  executed_secondaries->reserve(job_count);

  const size_t chunk_size =
      (prepared_draws.size() + job_count - 1u) / job_count;
  uint32_t begun_count = 0;
  for (uint32_t i = 0; i < job_count; ++i) {
    const size_t begin = static_cast<size_t>(i) * chunk_size;
    const size_t end = std::min(prepared_draws.size(), begin + chunk_size);
    IRHICommandBuffer *secondary =
        AcquireSecondaryCommandBuffer(current_frame_slot_);
    RHICommandBufferBeginInfo begin_info;
    begin_info.primary = primary;
    begin_info.rendering = inheritance;
    if (!secondary || begin >= end || !secondary->Begin(begin_info)) {
      for (uint32_t j = 0; j < begun_count; ++j) {
        context.jobs[j].command_buffer->End();
      }
      return false;
    }
    context.jobs[i] = {
        .begin = begin,
        .end = end,
        .command_buffer = secondary,
    };
    executed_secondaries->push_back(secondary);
    ++begun_count;
  }

  const auto record_start = std::chrono::high_resolution_clock::now();
  size_t queue_high_watermark = 0;
  if (job_count == 1) {
    const bool success = ExecuteRecordDrawJob(&context, 0);
    const double record_ms = std::chrono::duration<double, std::milli>(
                                 std::chrono::high_resolution_clock::now() -
                                 record_start)
                                 .count();
    if (!success) {
      return false;
    }
    render_threading_stats_.active = true;
    render_threading_stats_.command_recording_job_count += 1;
    render_threading_stats_.job_count += 1;
    render_threading_stats_.prepared_draw_count += prepared_draws.size();
    render_threading_stats_.secondary_command_buffer_count += 1;
    render_threading_stats_.command_record_cpu_time_ms += record_ms;
    if (performance_stats_) {
      performance_stats_->RecordCpuScope("render.commands.record",
                                         "render.threading", 2, record_ms);
    }
    return true;
  }
  if (!render_worker_pool_) {
    return false;
  }
  for (uint32_t i = 0; i < job_count; ++i) {
    RenderWorkerPool::WorkItem item{
        .renderer = this,
        .context = &context,
        .job_index = i,
        .kind = RenderWorkerPool::WorkKind::RecordCommands,
    };
    while (!render_worker_pool_->Enqueue(item)) {
      render_worker_pool_->TryExecuteOneOnCallingThread();
      std::this_thread::yield();
    }
    queue_high_watermark =
        std::max(queue_high_watermark, render_worker_pool_->QueueApproxSize());
  }

  const auto wait_start = std::chrono::high_resolution_clock::now();
  uint32_t completed_jobs = 0;
  while (completed_jobs < job_count) {
    RenderWorkerPool::Completion completion;
    if (render_worker_pool_->TryPopCompletion(&completion)) {
      if (completion.context == &context &&
          completion.kind == RenderWorkerPool::WorkKind::RecordCommands) {
        ++completed_jobs;
        if (!completion.success) {
          context.failed.store(true, std::memory_order_relaxed);
        }
      }
      continue;
    }
    if (!render_worker_pool_->TryExecuteOneOnCallingThread()) {
      std::this_thread::yield();
    }
  }
  const auto record_end = std::chrono::high_resolution_clock::now();
  if (context.failed.load(std::memory_order_relaxed)) {
    return false;
  }

  const double record_ms = std::chrono::duration<double, std::milli>(
                               record_end - record_start)
                               .count();
  const double wait_ms = std::chrono::duration<double, std::milli>(
                             record_end - wait_start)
                             .count();
  render_threading_stats_.active = true;
  render_threading_stats_.command_recording_job_count += job_count;
  render_threading_stats_.job_count += job_count;
  render_threading_stats_.prepared_draw_count += prepared_draws.size();
  render_threading_stats_.secondary_command_buffer_count += job_count;
  render_threading_stats_.command_record_cpu_time_ms += record_ms;
  render_threading_stats_.command_record_wait_time_ms += wait_ms;
  render_threading_stats_.queue_high_watermark = std::max(
      render_threading_stats_.queue_high_watermark, queue_high_watermark);
  if (performance_stats_) {
    performance_stats_->RecordCpuScope("render.commands.record",
                                       "render.threading", 2, record_ms);
    performance_stats_->RecordCpuScope("render.commands.wait",
                                       "render.threading", 3, wait_ms);
  }
  return true;
}

bool Renderer::PrepareVisibleDrawsParallel(
    LayerMask view_layer_mask, LayerMask pass_layer_mask,
    const FrameParams *view_frame, bool frustum_culling,
    std::vector<const DrawCall *> *visible_draws, size_t *visible_count) {
  if (!visible_draws || !render_threading_config_.enabled) {
    return false;
  }

  render_threading_stats_.requested_enabled = true;
  const size_t source_draw_count = current_frame_data_->draws.size();
  const size_t minimum_parallel_draws =
      static_cast<size_t>(
          std::max(1u, render_threading_config_.min_draws_per_job)) *
      2u;
  if (source_draw_count < minimum_parallel_draws) {
    render_threading_stats_.fallback = true;
    if (render_threading_stats_.fallback_reason.empty()) {
      render_threading_stats_.fallback_reason =
          "draw count below multithreaded threshold";
    }
    return false;
  }

  EnsureRenderWorkerPool();
  if (!render_worker_pool_ || render_worker_pool_->WorkerCount() == 0) {
    render_threading_stats_.fallback = true;
    render_threading_stats_.fallback_reason = "render worker pool unavailable";
    return false;
  }

  const auto prepare_start = std::chrono::high_resolution_clock::now();
  const uint32_t max_jobs =
      std::max(1u, render_threading_config_.max_jobs_per_pass);
  const uint32_t jobs_from_work = static_cast<uint32_t>(
      (source_draw_count + render_threading_config_.min_draws_per_job - 1u) /
      render_threading_config_.min_draws_per_job);
  const uint32_t worker_count = render_worker_pool_->WorkerCount();
  const uint32_t useful_jobs =
      worker_count > std::numeric_limits<uint32_t>::max() / 2u
          ? std::numeric_limits<uint32_t>::max()
          : worker_count * 2u;
  const uint32_t desired_jobs =
      std::min({max_jobs, std::max(2u, useful_jobs),
                std::max(2u, jobs_from_work)});
  const uint32_t job_count = std::min<uint32_t>(
      desired_jobs, static_cast<uint32_t>(source_draw_count));
  if (job_count < 2) {
    render_threading_stats_.fallback = true;
    if (render_threading_stats_.fallback_reason.empty()) {
      render_threading_stats_.fallback_reason = "not enough render jobs";
    }
    return false;
  }

  if (!prepare_draw_context_) {
    prepare_draw_context_ = std::make_unique<PrepareDrawContext>();
  }
  PrepareDrawContext &context = *prepare_draw_context_;
  context.renderer = this;
  context.view_layer_mask = view_layer_mask;
  context.pass_layer_mask = pass_layer_mask;
  context.view_frame = view_frame;
  context.frustum_culling = frustum_culling;
  context.failed.store(false, std::memory_order_relaxed);
  context.jobs.resize(job_count);
  context.chunks.resize(job_count);

  const size_t chunk_size = (source_draw_count + job_count - 1u) / job_count;
  for (uint32_t i = 0; i < job_count; ++i) {
    const size_t begin = static_cast<size_t>(i) * chunk_size;
    const size_t end = std::min(source_draw_count, begin + chunk_size);
    context.jobs[i] = PrepareDrawContext::JobRange{
        .begin = begin,
        .end = end,
        .chunk_index = i,
    };
  }

  uint32_t enqueued_jobs = 0;
  size_t queue_high_watermark = 0;
  for (uint32_t i = 0; i < job_count; ++i) {
    RenderWorkerPool::WorkItem item{
        .renderer = this,
        .context = &context,
        .job_index = i,
    };
    while (!render_worker_pool_->Enqueue(item)) {
      render_worker_pool_->TryExecuteOneOnCallingThread();
      std::this_thread::yield();
    }
    ++enqueued_jobs;
    queue_high_watermark =
        std::max(queue_high_watermark, render_worker_pool_->QueueApproxSize());
  }

  const auto wait_start = std::chrono::high_resolution_clock::now();
  uint32_t completed_jobs = 0;
  while (completed_jobs < enqueued_jobs) {
    RenderWorkerPool::Completion completion;
    if (render_worker_pool_->TryPopCompletion(&completion)) {
      if (completion.context == &context) {
        ++completed_jobs;
        if (!completion.success) {
          context.failed.store(true, std::memory_order_relaxed);
        }
      }
      continue;
    }
    if (render_worker_pool_->TryExecuteOneOnCallingThread()) {
      continue;
    }
    std::this_thread::yield();
  }
  const auto wait_end = std::chrono::high_resolution_clock::now();

  if (context.failed.load(std::memory_order_relaxed)) {
    render_threading_stats_.fallback = true;
    render_threading_stats_.fallback_reason = "render worker job failed";
    return false;
  }

  visible_draws->clear();
  size_t total_visible = 0;
  size_t transparent_count = 0;
  size_t skybox_count = 0;
  for (const PreparedDrawChunk &chunk : context.chunks) {
    total_visible += chunk.visible_count;
    transparent_count += chunk.transparent_draws.size();
    skybox_count += chunk.skybox_draws.size();
  }
  visible_draws->reserve(total_visible);

  std::vector<PreparedDrawChunk::TransparentDraw> &transparent_draws =
      context.transparent_draws;
  transparent_draws.clear();
  transparent_draws.reserve(transparent_count);
  std::vector<const DrawCall *> &skybox_draws = context.skybox_draws;
  skybox_draws.clear();
  skybox_draws.reserve(skybox_count);
  for (PreparedDrawChunk &chunk : context.chunks) {
    visible_draws->insert(visible_draws->end(), chunk.opaque_draws.begin(),
                          chunk.opaque_draws.end());
    skybox_draws.insert(skybox_draws.end(), chunk.skybox_draws.begin(),
                        chunk.skybox_draws.end());
    transparent_draws.insert(transparent_draws.end(),
                             chunk.transparent_draws.begin(),
                             chunk.transparent_draws.end());
  }
  std::stable_sort(transparent_draws.begin(), transparent_draws.end(),
                   [](const PreparedDrawChunk::TransparentDraw &lhs,
                      const PreparedDrawChunk::TransparentDraw &rhs) {
                     return TransparentDrawOrderBefore(
                         lhs.priority, lhs.distance_sq, lhs.source_index,
                         rhs.priority, rhs.distance_sq, rhs.source_index);
                   });
  visible_draws->insert(visible_draws->end(), skybox_draws.begin(),
                        skybox_draws.end());
  for (const auto &transparent : transparent_draws) {
    visible_draws->push_back(transparent.draw);
  }
  if (visible_count) {
    *visible_count = total_visible;
  }

  const auto prepare_end = std::chrono::high_resolution_clock::now();
  const double prepare_ms =
      std::chrono::duration<double, std::milli>(prepare_end - prepare_start)
          .count();
  const double wait_ms =
      std::chrono::duration<double, std::milli>(wait_end - wait_start).count();

  render_threading_stats_.requested_enabled = true;
  render_threading_stats_.active = true;
  render_threading_stats_.fallback = false;
  render_threading_stats_.fallback_reason.clear();
  render_threading_stats_.worker_count = render_worker_pool_->WorkerCount();
  render_threading_stats_.visibility_job_count += enqueued_jobs;
  render_threading_stats_.job_count += enqueued_jobs;
  render_threading_stats_.source_draw_count += source_draw_count;
  render_threading_stats_.visible_draw_count += total_visible;
  render_threading_stats_.queue_high_watermark = std::max(
      render_threading_stats_.queue_high_watermark, queue_high_watermark);
  render_threading_stats_.prepare_cpu_time_ms += prepare_ms;
  render_threading_stats_.worker_wait_time_ms += wait_ms;

  if (performance_stats_) {
    performance_stats_->RecordCpuScope("render.visibility.prepare",
                                       "render.visibility", 0, prepare_ms);
    performance_stats_->RecordCpuScope("render.threading.wait",
                                       "render.threading", 1, wait_ms);
  }

  return true;
}

bool Renderer::CanAutoInstanceDraw(const DrawCall &draw,
                                   PipelineHandle pipeline,
                                   bool ignore_material_buffers) const {
  if (draw.instance_buffer != INVALID_INSTANCE_BUFFER ||
      draw.instance_count != 1) {
    return false;
  }

  // Buffer-backed material parameters are safe to batch when the complete
  // MaterialParameters blocks compare equal.  The batch key and the exact
  // equality check below include buffer handle, offset, and range, so skin
  // palettes or other per-object buffers naturally remain separate while
  // draws sharing frame/shadow buffers can still instance.  Keeping the
  // blanket "has any buffer" rejection here prevented otherwise identical
  // PBR scenery from batching as soon as a shared renderer buffer was bound.
  (void)ignore_material_buffers;

  const auto pipeline_it = pipelines_.find(pipeline);
  if (pipeline_it == pipelines_.end() || pipeline_it->second.blend_enable) {
    return false;
  }

  for (const ShaderDescriptorBinding &binding :
       pipeline_it->second.layout.descriptor_bindings) {
    if (binding.name == "gInstanceData" &&
        binding.descriptor_type != RHIDescriptorType::CombinedImageSampler) {
      return true;
    }
  }
  return false;
}

Renderer::AutoInstanceBatchResult Renderer::BuildAutoInstancedDraws(
    const std::vector<const DrawCall *> &visible_draws,
    ShaderPassType pass_type, RHIFormat color_format,
    uint32_t color_attachment_count, bool has_depth,
    std::vector<DrawCall> *render_draws, PipelineHandle pipeline_override,
    bool ignore_material_state) {
  AutoInstanceBatchResult result;
  if (!render_draws) {
    return result;
  }

  render_draws->clear();
  render_draws->reserve(visible_draws.size());

  if (!auto_instance_scratch_) {
    auto_instance_scratch_ = std::make_unique<AutoInstanceScratch>();
  }
  AutoInstanceScratch &scratch = *auto_instance_scratch_;
  scratch.Reset(visible_draws.size());

  for (size_t draw_index = 0; draw_index < visible_draws.size(); ++draw_index) {
    const DrawCall *draw = visible_draws[draw_index];
    if (!draw) {
      continue;
    }
    PipelineHandle pipeline = pipeline_override;
    if (pipeline != INVALID_PIPELINE) {
      // Specialized passes such as shadow depth use one explicit pipeline and
      // do not need material-driven pipeline resolution.
    } else {
      const auto cached_pipeline =
          scratch.pipeline_by_material.find(draw->material_handle);
      if (cached_pipeline != scratch.pipeline_by_material.end()) {
        pipeline = cached_pipeline->second;
      } else {
        pipeline = ResolveDrawPipelineHandle(*draw, pass_type, color_format,
                                             color_attachment_count, has_depth);
        scratch.pipeline_by_material.emplace(draw->material_handle, pipeline);
      }
    }
    if (!CanAutoInstanceDraw(*draw, pipeline, ignore_material_state)) {
      continue;
    }

    const AutoInstanceBatchKey key{
        .pipeline = pipeline,
        .mesh = draw->mesh,
        .material = ignore_material_state ? INVALID_MATERIAL
                                          : draw->material_handle,
        .submesh_index = draw->submesh_index,
        .material_hash = ignore_material_state
                             ? 0
                             : HashMaterialParameters(draw->material),
    };

    size_t batch_index = scratch.batch_count;
    bool found_batch = false;
    auto candidates_it = scratch.batch_candidates.find(key);
    if (candidates_it != scratch.batch_candidates.end()) {
      for (size_t candidate : candidates_it->second) {
        if (candidate < scratch.batch_count &&
            (ignore_material_state ||
             MaterialParametersEqual(
                 scratch.batches[candidate].representative.material,
                 draw->material))) {
          batch_index = candidate;
          found_batch = true;
          break;
        }
      }
    }

    if (!found_batch) {
      batch_index = scratch.AddBatch(*draw);
      scratch.batch_candidates[key].push_back(batch_index);
    }

    AutoInstanceScratch::Batch &batch = scratch.batches[batch_index];
    InstanceData instance;
    instance.transform = draw->model_matrix;
    instance.color = Vec4(1.0f);
    batch.instances.push_back(instance);
    scratch.batch_by_draw[draw_index] = batch_index;
  }

  size_t packed_instance_count = 0;
  for (size_t batch_index = 0; batch_index < scratch.batch_count;
       ++batch_index) {
    const AutoInstanceScratch::Batch &batch = scratch.batches[batch_index];
    if (batch.instances.size() >= 2) {
      packed_instance_count += batch.instances.size();
    }
  }

  BufferHandle packed_instance_buffer = INVALID_BUFFER;
  if (packed_instance_count > 0) {
    const uint64_t reported_alignment =
        device_->GetCapabilities().min_storage_buffer_offset_alignment;
    const size_t descriptor_offset_alignment = static_cast<size_t>(
        std::min<uint64_t>(reported_alignment,
                           std::numeric_limits<size_t>::max()));
    scratch.packed_instances.reserve(packed_instance_count);
    for (size_t batch_index = 0; batch_index < scratch.batch_count;
         ++batch_index) {
      AutoInstanceScratch::Batch &batch = scratch.batches[batch_index];
      if (batch.instances.size() >= 2) {
        batch.packed_instance_index =
            render_detail::AlignStorageBufferElementIndex(
                scratch.packed_instances.size(), sizeof(InstanceData),
                descriptor_offset_alignment);
        scratch.packed_instances.resize(batch.packed_instance_index);
        scratch.packed_instances.insert(scratch.packed_instances.end(),
                                        batch.instances.begin(),
                                        batch.instances.end());
      }
    }

    const RenderGraphBufferDesc desc{
        .size = sizeof(InstanceData) * scratch.packed_instances.size(),
        .usage = RHIBufferUsage::Storage,
        .structure_stride = sizeof(InstanceData),
        .memory_class = RHIMemoryClass::CpuToGpu,
        .debug_name = "Transient automatic instance buffer",
    };
    packed_instance_buffer = AllocateRenderGraphTransientBuffer(desc);
    if (packed_instance_buffer == INVALID_BUFFER ||
        !UpdateBuffer(packed_instance_buffer,
                      scratch.packed_instances.data(), desc.size)) {
      packed_instance_buffer = INVALID_BUFFER;
    }
  }

  if (packed_instance_buffer != INVALID_BUFFER) {
    for (size_t batch_index = 0; batch_index < scratch.batch_count;
         ++batch_index) {
      AutoInstanceScratch::Batch &batch = scratch.batches[batch_index];
      if (batch.instances.size() < 2) {
        continue;
      }

      batch.active = true;
      batch.representative.model_matrix = Mat4(1.0f);
      batch.representative.instance_buffer = packed_instance_buffer;
      batch.representative.instance_buffer_offset =
          batch.packed_instance_index * sizeof(InstanceData);
      batch.representative.instance_count =
          static_cast<uint32_t>(batch.instances.size());
      ++result.instanced_batch_count;
      result.instanced_instance_count += batch.instances.size();
      result.draw_reduction_count += batch.instances.size() - 1;
    }
  }

  for (size_t draw_index = 0; draw_index < visible_draws.size(); ++draw_index) {
    const DrawCall *draw = visible_draws[draw_index];
    if (!draw) {
      continue;
    }

    const size_t batch_index = scratch.batch_by_draw[draw_index];
    if (batch_index == AutoInstanceScratch::kInvalidBatchIndex ||
        batch_index >= scratch.batch_count) {
      render_draws->push_back(*draw);
      continue;
    }

    AutoInstanceScratch::Batch &batch = scratch.batches[batch_index];
    if (!batch.active) {
      render_draws->push_back(*draw);
      continue;
    }
    if (batch.emitted) {
      continue;
    }
    render_draws->push_back(batch.representative);
    batch.emitted = true;
  }

  return result;
}

bool Renderer::RenderScenePassInternal(
    IRHICommandBuffer *command_buffer, uint32_t image_index,
    const std::vector<TextureHandle> &color_targets, TextureHandle depth_target,
    LayerMask layer_mask, const FrameParams *frame_override,
    const RenderView *render_view_override, const Vec4 &clear_color,
    const RenderGraphAttachmentOps &color_attachment_ops,
    const RenderGraphAttachmentOps &depth_attachment_ops, bool render_overlay,
    bool frustum_culling, ShaderPassType shader_pass,
    SceneRenderQueueFilter queue_filter,
    bool use_transparent_priority_filter,
    int32_t transparent_priority) {
  if (color_targets.empty()) {
    return false;
  }
  uint32_t width = 0;
  uint32_t height = 0;
  const bool backbuffer =
      color_targets.size() == 1 && color_targets.front() == BACKBUFFER_TEXTURE;
  const bool secondary_contents =
      render_threading_config_.enabled &&
      render_threading_config_.record_secondary_command_buffers && device_ &&
      device_->GetCapabilities().supports_secondary_command_buffers &&
      previous_frame_max_post_batch_draw_count_ >=
          std::max<size_t>(
              1, render_threading_config_.min_draws_per_recording_job);
  const RHIRenderingContents rendering_contents =
      secondary_contents ? RHIRenderingContents::SecondaryCommandBuffers
                         : RHIRenderingContents::Inline;
  const bool began =
      backbuffer
          ? BeginColorPass(command_buffer, image_index, color_targets.front(),
                           depth_target, clear_color, color_attachment_ops,
                           depth_attachment_ops, &width, &height,
                           rendering_contents)
          : BeginColorPassMRT(command_buffer, color_targets, depth_target,
                              clear_color, color_attachment_ops,
                              depth_attachment_ops, &width, &height,
                              rendering_contents);
  if (!began) {
    return false;
  }
  const RHIFormat color_format =
      ResolveTargetFormat(color_targets.front());
  const uint32_t color_attachment_count =
      static_cast<uint32_t>(color_targets.size());
  const bool has_depth = depth_target != INVALID_TEXTURE;
  RHIRenderingInheritanceInfo rendering_inheritance;
  rendering_inheritance.color_attachment_formats.reserve(color_targets.size());
  for (TextureHandle target : color_targets) {
    rendering_inheritance.color_attachment_formats.push_back(
        ResolveTargetFormat(target));
  }
  rendering_inheritance.depth_attachment_format =
      !has_depth
          ? RHIFormat::Undefined
          : (depth_target == BACKBUFFER_TEXTURE
                 ? RHIFormat::D32_SFLOAT
                 : ResolveTargetFormat(depth_target));

  auto render_view = [&](const RenderViewport &viewport,
                         LayerMask view_layer_mask,
                         const FrameParams *view_frame) -> bool {
    std::vector<const DrawCall *> visible_draws;
    size_t visible_count = 0;
    const bool prepared_parallel = PrepareVisibleDrawsParallel(
        view_layer_mask, layer_mask, view_frame, frustum_culling,
        &visible_draws, &visible_count);
    if (!prepared_parallel) {
      const auto prepare_start = std::chrono::high_resolution_clock::now();
      PrepareVisibleDrawsSerial(view_layer_mask, layer_mask, view_frame,
                                frustum_culling, &visible_draws,
                                &visible_count);
      const double prepare_ms =
          std::chrono::duration<double, std::milli>(
              std::chrono::high_resolution_clock::now() - prepare_start)
              .count();
      render_threading_stats_.source_draw_count +=
          current_frame_data_->draws.size();
      render_threading_stats_.visible_draw_count += visible_count;
      render_threading_stats_.prepare_cpu_time_ms += prepare_ms;
      if (performance_stats_) {
        performance_stats_->RecordCpuScope(
            "render.visibility.prepare", "render.visibility", 0, prepare_ms);
      }
    }
    if (queue_filter != SceneRenderQueueFilter::All) {
      std::erase_if(visible_draws, [&](const DrawCall *draw) {
        if (!draw) {
          return true;
        }
        const RenderQueue queue = ResolveDrawRenderQueue(*draw);
        const bool transparent = queue == RenderQueue::Transparent;
        return queue_filter == SceneRenderQueueFilter::Transparent
                   ? !transparent
                   : transparent;
      });
    }
    if (use_transparent_priority_filter) {
      std::erase_if(visible_draws, [&](const DrawCall *draw) {
        return !draw || ResolveDrawRenderQueue(*draw) !=
                            RenderQueue::Transparent ||
               ResolveDrawTransparentPriority(*draw) != transparent_priority;
      });
    }

    std::vector<DrawCall> render_draws;
    AutoInstanceBatchResult batch_result;
    double auto_instance_ms = 0.0;
    if (automatic_instancing_enabled_) {
      const auto auto_instance_start =
          std::chrono::high_resolution_clock::now();
      batch_result = BuildAutoInstancedDraws(
          visible_draws, shader_pass, color_format, color_attachment_count,
          has_depth, &render_draws);
      auto_instance_ms =
          std::chrono::duration<double, std::milli>(
              std::chrono::high_resolution_clock::now() - auto_instance_start)
              .count();
    } else {
      render_draws.reserve(visible_draws.size());
      for (const DrawCall *draw : visible_draws) {
        if (draw) {
          render_draws.push_back(*draw);
        }
      }
    }
    render_threading_stats_.submitted_draw_count += render_draws.size();
    current_frame_max_post_batch_draw_count_ =
        std::max(current_frame_max_post_batch_draw_count_, render_draws.size());
    render_threading_stats_.instanced_batch_count +=
        batch_result.instanced_batch_count;
    render_threading_stats_.instanced_instance_count +=
        batch_result.instanced_instance_count;
    render_threading_stats_.draw_reduction_count +=
        batch_result.draw_reduction_count;
    render_threading_stats_.auto_instancing_cpu_time_ms += auto_instance_ms;
    if (performance_stats_ && automatic_instancing_enabled_) {
      performance_stats_->RecordCpuScope(
          "render.auto_instancing", "render.visibility", 1,
          auto_instance_ms);
    }

    if (!secondary_contents) {
      for (const DrawCall &draw : render_draws) {
        ExecuteDrawCall(command_buffer, draw, width, height, viewport,
                        view_frame, color_format, color_attachment_count,
                        has_depth, shader_pass);
      }
      return true;
    }

    const auto command_prepare_start =
        std::chrono::high_resolution_clock::now();
    std::vector<PreparedDrawCommand> prepared_draws;
    prepared_draws.reserve(render_draws.size());
    for (const DrawCall &draw : render_draws) {
      PreparedDrawCommand prepared;
      if (PrepareDrawCommand(draw, width, height, viewport, view_frame,
                             color_format, color_attachment_count, has_depth,
                             shader_pass, INVALID_PIPELINE, &prepared)) {
        prepared_draws.push_back(std::move(prepared));
      }
    }
    const double command_prepare_ms =
        std::chrono::duration<double, std::milli>(
            std::chrono::high_resolution_clock::now() - command_prepare_start)
            .count();
    render_threading_stats_.command_prepare_cpu_time_ms += command_prepare_ms;
    if (performance_stats_) {
      performance_stats_->RecordCpuScope("render.commands.prepare",
                                         "render.threading", 1,
                                         command_prepare_ms);
    }
    if (prepared_draws.empty()) {
      return true;
    }

    std::vector<IRHICommandBuffer *> secondaries;
    if (!RecordPreparedDrawsParallel(command_buffer, prepared_draws,
                                     rendering_inheritance, &secondaries) ||
        !command_buffer->ExecuteSecondaryCommandBuffers(secondaries)) {
      render_threading_stats_.fallback = true;
      render_threading_stats_.fallback_reason =
          "secondary command recording failed";
      return false;
    }
    if (performance_stats_) {
      for (const PreparedDrawCommand &prepared : prepared_draws) {
        performance_stats_->RecordDrawCall(prepared.triangle_count);
      }
    }
    return true;
  };

  bool render_success = true;
  if (render_view_override) {
    render_success = render_view(
        render_view_override->viewport, render_view_override->layer_mask,
        &render_view_override->frame);
  } else if (frame_override) {
    render_success = render_view(RenderViewport{}, layer_mask, frame_override);
  } else if (current_frame_data_->views.empty()) {
    render_success = render_view(RenderViewport{}, layer_mask, nullptr);
  } else {
    for (const RenderView &view : current_frame_data_->views) {
      if (!render_view(view.viewport, view.layer_mask, &view.frame)) {
        render_success = false;
        break;
      }
    }
  }

  if (render_success && render_overlay && overlay_callback_) {
    if (!secondary_contents) {
      overlay_callback_(command_buffer);
    } else {
      IRHICommandBuffer *overlay =
          AcquireSecondaryCommandBuffer(current_frame_slot_);
      RHICommandBufferBeginInfo begin_info;
      begin_info.primary = command_buffer;
      begin_info.rendering = rendering_inheritance;
      if (!overlay || !overlay->Begin(begin_info)) {
        render_success = false;
      } else {
        overlay_callback_(overlay);
        render_success = overlay->End() &&
                         command_buffer->ExecuteSecondaryCommandBuffers(
                             std::vector<IRHICommandBuffer *>{overlay});
        if (render_success) {
          ++render_threading_stats_.secondary_command_buffer_count;
        }
      }
    }
  }
  const bool ended =
      backbuffer
          ? EndColorPass(command_buffer, image_index, color_targets.front(),
                         depth_target)
          : EndColorPassMRT(command_buffer, color_targets, depth_target);
  return render_success && ended;
}

bool Renderer::RenderScenePass(IRHICommandBuffer *command_buffer,
                               uint32_t image_index,
                               const SceneRenderPassDesc &desc) {
  return RenderScenePassInternal(
      command_buffer, image_index, {desc.color_target}, desc.depth_target,
      desc.layer_mask, desc.frame_override,
      desc.use_render_view_override ? &desc.render_view_override : nullptr,
      desc.clear_color, desc.color_attachment_ops, desc.depth_attachment_ops,
      desc.render_overlay, desc.frustum_culling, desc.shader_pass,
      desc.queue_filter, desc.use_transparent_priority_filter,
      desc.transparent_priority);
}

bool Renderer::RenderScenePassMRT(IRHICommandBuffer *command_buffer,
                                  uint32_t image_index,
                                  const MRTSceneRenderPassDesc &desc) {
  return RenderScenePassInternal(
      command_buffer, image_index, desc.color_targets, desc.depth_target,
      desc.layer_mask, desc.frame_override,
      desc.use_render_view_override ? &desc.render_view_override : nullptr,
      desc.clear_color, desc.color_attachment_ops, desc.depth_attachment_ops,
      false, desc.frustum_culling, desc.shader_pass,
      SceneRenderQueueFilter::All, false, 0);
}

bool Renderer::RenderFullscreenPass(IRHICommandBuffer *command_buffer,
                                    uint32_t image_index,
                                    const FullscreenPassDesc &desc) {
  auto pipeline_it = pipelines_.find(desc.technique.pipeline);
  if (pipeline_it == pipelines_.end()) {
    return false;
  }
  PipelineResource &resource = pipeline_it->second;
  IRHIPipeline *pipeline = ResolveGraphicsPipeline(
      &resource, ResolveTargetFormat(desc.color_target), 1, false);
  if (!pipeline) {
    return false;
  }
  uint32_t width = 0;
  uint32_t height = 0;
  if (!BeginColorPass(command_buffer, image_index, desc.color_target,
                      INVALID_TEXTURE, desc.clear_color,
                      desc.color_attachment_ops, {}, &width, &height)) {
    return false;
  }
  command_buffer->SetViewport(0.0f, 0.0f, static_cast<float>(width),
                              static_cast<float>(height));
  command_buffer->SetScissor(0, 0, width, height);
  command_buffer->BindPipeline(pipeline);
  const ShaderParameterBlock resolved_parameters =
      BuildParametersWithTextureSamplingTransforms(desc.parameters, resource,
                                                   false);
  if (!BindMaterialResources(command_buffer, resolved_parameters, resource,
                             pipeline, false)) {
    EndColorPass(command_buffer, image_index, desc.color_target,
                 INVALID_TEXTURE);
    return false;
  }
  if (resource.layout.push_constant_size > 0) {
    std::vector<uint8_t> push_data(resource.layout.push_constant_size, 0);
    ApplyMaterialPushConstants(push_data, resource.layout, resolved_parameters);
    command_buffer->SetTransientShaderData(
        pipeline, resource.layout.push_constant_stage_flags, 0,
        static_cast<uint32_t>(push_data.size()), push_data.data());
  }
  command_buffer->Draw(3, 1, 0, 0);
  if (performance_stats_) {
    performance_stats_->RecordDrawCall(1, PerformanceDrawCategory::Other);
  }
  if (desc.render_overlay && overlay_callback_) {
    overlay_callback_(command_buffer);
  }
  return EndColorPass(command_buffer, image_index, desc.color_target,
                      INVALID_TEXTURE);
}

bool Renderer::RenderBackbufferOverlayPass(
    IRHICommandBuffer *command_buffer, uint32_t image_index,
    BackbufferOverlayCallback callback,
    RenderGraphAttachmentOps color_attachment_ops) {
  if (!command_buffer || !callback) {
    return false;
  }
  uint32_t width = 0;
  uint32_t height = 0;
  if (!BeginBackbufferLoadPass(command_buffer, image_index,
                               color_attachment_ops, &width, &height)) {
    return false;
  }
  command_buffer->SetViewport(0.0f, 0.0f, static_cast<float>(width),
                              static_cast<float>(height));
  command_buffer->SetScissor(0, 0, width, height);
  callback(command_buffer);
  return EndBackbufferPass(command_buffer, image_index);
}

bool Renderer::RenderRuntimeOverlay(
    IRHICommandBuffer *command_buffer, uint32_t image_index,
    const RuntimeOverlayDrawData &draw_data,
    RenderGraphAttachmentOps color_attachment_ops) {
  if (!command_buffer || draw_data.pipeline == INVALID_PIPELINE ||
      draw_data.vertex_buffer == INVALID_BUFFER ||
      draw_data.index_buffer == INVALID_BUFFER || draw_data.index_count == 0 ||
      draw_data.batches.empty()) {
    return true;
  }
  auto pipeline_it = pipelines_.find(draw_data.pipeline);
  if (pipeline_it == pipelines_.end()) {
    return false;
  }
  IRHIBuffer *vertex_buffer = ResolveBuffer(draw_data.vertex_buffer);
  IRHIBuffer *index_buffer = ResolveBuffer(draw_data.index_buffer);
  if (!vertex_buffer || !index_buffer) {
    return false;
  }
  PipelineResource &resource = pipeline_it->second;
  IRHIPipeline *pipeline =
      ResolveGraphicsPipeline(&resource, GetBackbufferFormat(), 1, false);
  if (!pipeline) {
    return false;
  }

  uint32_t width = 0;
  uint32_t height = 0;
  if (!BeginBackbufferLoadPass(command_buffer, image_index,
                               color_attachment_ops, &width, &height)) {
    return false;
  }
  command_buffer->SetViewport(0.0f, 0.0f, static_cast<float>(width),
                              static_cast<float>(height));
  command_buffer->SetScissor(0, 0, width, height);
  command_buffer->BindPipeline(pipeline);
  command_buffer->BindVertexBuffer(0, vertex_buffer, 0);
  command_buffer->BindIndexBuffer(index_buffer, 0);

  for (const OverlayGpuBatch &batch : draw_data.batches) {
    if (batch.index_count == 0) {
      continue;
    }
    TextureHandle texture = batch.texture;
    if (texture == INVALID_TEXTURE) {
      texture = draw_data.fallback_texture;
    }
    MaterialParameters material;
    material.SetTexture(leisure::ParameterId::Literal("gTexture"), texture);
    if (!BindMaterialResources(command_buffer, material, resource, pipeline,
                               false)) {
      continue;
    }
    command_buffer->DrawIndexed(batch.index_count, 1, batch.first_index, 0, 0);
    if (performance_stats_) {
      performance_stats_->RecordDrawCall(batch.index_count / 3,
                                         PerformanceDrawCategory::UI);
    }
  }

  return EndBackbufferPass(command_buffer, image_index);
}

SceneRenderGraphOutputs Renderer::AddForwardScenePasses(RenderGraph *graph, uint32_t image_index,
                                                        std::optional<FrameParams> lens) {
  if (!graph || !current_frame_data_) {
    return {};
  }

  std::optional<RenderFrameData> aperture_frame;
  if (lens) {
    aperture_frame.emplace();
    aperture_frame->frame = *lens;
    aperture_frame->environment = current_frame_data_->environment;
  }
  RenderTextureDesc color_desc;
  color_desc.width = std::max(1u, GetRenderWidth());
  color_desc.height = std::max(1u, GetRenderHeight());
  color_desc.format = RHIFormat::R16G16B16A16_SFLOAT;
  const RenderGraphTextureHandle color_hdr = graph->CreateTexture(color_desc);

  RenderTextureDesc depth_desc;
  depth_desc.width = color_desc.width;
  depth_desc.height = color_desc.height;
  depth_desc.format = RHIFormat::D32_SFLOAT;
  depth_desc.filter = RHISamplerFilter::Nearest;
  const RenderGraphTextureHandle depth = graph->CreateTexture(depth_desc);

  const bool uses_scene_color = FrameUsesSceneColor();
  const bool uses_scene_depth = FrameUsesSceneDepth();
  const bool uses_composited_scene_color = FrameUsesCompositedSceneColor();
  const std::vector<int32_t> post_process_boundary_priorities =
      post_processing_ ? post_processing_->ActiveTransparentBoundaryPriorities()
                       : std::vector<int32_t>{};
  const bool uses_layered_transparency =
      uses_composited_scene_color || !post_process_boundary_priorities.empty();
  std::vector<int32_t> transparent_draw_priorities;
  std::vector<int32_t> transparent_priorities;
  if (uses_layered_transparency) {
    transparent_draw_priorities = FrameTransparentPriorities();
    for (const int32_t priority : transparent_draw_priorities) {
      const bool priority_uses_scene_color =
          TransparentPriorityUsesInput(priority, ShaderFrameInput::SceneColor);
      const bool priority_uses_composited_scene_color =
          TransparentPriorityUsesInput(priority,
                                       ShaderFrameInput::CompositedSceneColor);
      if (!TransparentPriorityFrameInputsAdmit(
              priority_uses_scene_color,
              priority_uses_composited_scene_color)) {
        spdlog::error("Transparent priority {} mixes scene_color and "
                      "composited_scene_color; assign distinct priorities",
                      priority);
        return {};
      }
    }
    std::set_union(transparent_draw_priorities.begin(),
                   transparent_draw_priorities.end(),
                   post_process_boundary_priorities.begin(),
                   post_process_boundary_priorities.end(),
                   std::back_inserter(transparent_priorities));
  }
  if (uses_scene_color || uses_scene_depth || uses_layered_transparency ||
      !current_frame_data_->gaussians.empty()) {
    const RenderGraphTextureHandle scene_snapshot =
        graph->CreateTexture(color_desc);
    const RenderGraphTextureHandle composited_color =
        graph->CreateTexture(color_desc);

    struct OpaquePassData {
      RenderGraphTextureView color;
      RenderGraphTextureView depth;
    };
    const OpaquePassData opaque = graph->AddPass<OpaquePassData>(
        "Forward Opaque Scene",
        [this, scene_snapshot, depth](RenderGraphPassBuilder &builder, OpaquePassData &data) {
          DeclareFrameSampledTextures(builder);
          const Vec4 &clear = current_frame_data_->clear_color;
          data.color = builder.WriteColor(
              scene_snapshot, RenderGraphAttachmentOps::ClearColorStore(
                                  clear.r, clear.g, clear.b, clear.a));
          data.depth = builder.WriteDepth(
              depth, RenderGraphAttachmentOps::ClearDepthStore(1.0f));
        },
        [this, image_index, lens](const OpaquePassData &data, const RenderGraphContext &context) {
          SceneRenderPassDesc desc;
          if (lens) {
            desc.frame_override = &*lens;
            if (!current_frame_data_->views.empty())
              desc.layer_mask = current_frame_data_->views.front().layer_mask;
          }
          desc.color_target = context.ResolveTexture(data.color);
          desc.depth_target = context.ResolveTexture(data.depth);
          desc.clear_color = current_frame_data_->clear_color;
          desc.color_attachment_ops = RenderGraphAttachmentOps::ClearColorStore(
              desc.clear_color.r, desc.clear_color.g, desc.clear_color.b,
              desc.clear_color.a);
          desc.depth_attachment_ops =
              RenderGraphAttachmentOps::ClearDepthStore(1.0f);
          desc.queue_filter = SceneRenderQueueFilter::Opaque;
          return RenderScenePass(context.command_buffer, image_index, desc);
        });

    struct CopyPassData {
      RenderGraphTextureView source;
      RenderGraphTextureView output;
    };
    const CopyPassData copied = graph->AddPass<CopyPassData>(
        "Scene Color Snapshot",
        [opaque, composited_color](RenderGraphPassBuilder &builder,
                                   CopyPassData &data) {
          data.source = builder.ReadSampledTexture(opaque.color);
          data.output = builder.WriteColor(
              composited_color, RenderGraphAttachmentOps::DontCareStore());
        },
        [this, image_index](const CopyPassData &data,
                            const RenderGraphContext &context) {
          PassParameters parameters;
          parameters.SetTexture(leisure::ParameterId::Literal("gSource"),
                                context.ResolveTexture(data.source));
          FullscreenPassDesc desc;
          desc.technique = presentation_pipeline_;
          desc.color_target = context.ResolveTexture(data.output);
          desc.parameters = std::move(parameters);
          desc.color_attachment_ops = RenderGraphAttachmentOps::DontCareStore();
          return RenderFullscreenPass(context.command_buffer, image_index,
                                      desc);
        });

    RenderGraphTextureView copied_scene_depth;
    if (uses_scene_depth) {
      RenderTextureDesc depth_snapshot_desc;
      depth_snapshot_desc.width = color_desc.width;
      depth_snapshot_desc.height = color_desc.height;
      depth_snapshot_desc.format = RHIFormat::R32_SFLOAT;
      depth_snapshot_desc.filter = RHISamplerFilter::Nearest;
      const RenderGraphTextureHandle depth_snapshot =
          graph->CreateTexture(depth_snapshot_desc);

      struct DepthSnapshotPassData {
        RenderGraphTextureView source;
        RenderGraphTextureView output;
      };
      const DepthSnapshotPassData depth_copied =
          graph->AddPass<DepthSnapshotPassData>(
              "Scene Depth Snapshot",
              [opaque, depth_snapshot](RenderGraphPassBuilder &builder,
                                       DepthSnapshotPassData &data) {
                data.source = builder.ReadSampledTexture(opaque.depth);
                data.output = builder.WriteColor(
                    depth_snapshot, RenderGraphAttachmentOps::DontCareStore());
              },
              [this, image_index](const DepthSnapshotPassData &data,
                                  const RenderGraphContext &context) {
                PassParameters parameters;
                parameters.SetTexture(leisure::ParameterId::Literal("gSource"),
                                      context.ResolveTexture(data.source));
                FullscreenPassDesc desc;
                desc.technique = depth_snapshot_pipeline_;
                desc.color_target = context.ResolveTexture(data.output);
                desc.parameters = std::move(parameters);
                desc.color_attachment_ops =
                    RenderGraphAttachmentOps::DontCareStore();
                return RenderFullscreenPass(context.command_buffer, image_index,
                                            desc);
              });
      copied_scene_depth = depth_copied.output;
    }

    RenderGraphTextureView gaussian_color = copied.output;
    if (gaussian_renderer_ && !current_frame_data_->gaussians.empty()) {
      auto composed = AddGaussianSplatPasses(*graph, image_index,
          *current_frame_data_, {.color_hdr = copied.output, .depth = opaque.depth}, color_desc.width, color_desc.height);
      if (!composed.IsValid()) return {};
      gaussian_color = composed.color_hdr;
    }
    if (!uses_layered_transparency) {
      struct TransparentPassData {
        RenderGraphTextureView scene_color;
        RenderGraphTextureView scene_depth;
        RenderGraphTextureView output;
        RenderGraphTextureView depth;
      };
      const TransparentPassData transparent =
          graph->AddPass<TransparentPassData>(
              "Forward Transparent Scene",
              [opaque, gaussian_color, copied_scene_depth](RenderGraphPassBuilder &builder,
                                                           TransparentPassData &data) {
                data.scene_color = builder.ReadSampledTexture(opaque.color);
                if (copied_scene_depth.IsValid()) {
                  data.scene_depth =
                      builder.ReadSampledTexture(copied_scene_depth);
                }
                data.output = builder.WriteColor(
                    gaussian_color, RenderGraphAttachmentOps::LoadStore());
                data.depth = builder.WriteDepth(
                    opaque.depth, RenderGraphAttachmentOps::LoadStore());
              },
              [this, image_index, lens](const TransparentPassData &data,
                                        const RenderGraphContext &context) {
                active_scene_color_texture_ =
                    context.ResolveTexture(data.scene_color);
                active_scene_depth_texture_ =
                    data.scene_depth.IsValid()
                        ? context.ResolveTexture(data.scene_depth)
                        : INVALID_TEXTURE;
                SceneRenderPassDesc desc;
                if (lens) {
                  desc.frame_override = &*lens;
                  if (!current_frame_data_->views.empty())
                    desc.layer_mask = current_frame_data_->views.front().layer_mask;
                }
                desc.color_target = context.ResolveTexture(data.output);
                desc.depth_target = context.ResolveTexture(data.depth);
                desc.color_attachment_ops =
                    RenderGraphAttachmentOps::LoadStore();
                desc.depth_attachment_ops =
                    RenderGraphAttachmentOps::LoadStore();
                desc.queue_filter = SceneRenderQueueFilter::Transparent;
                const bool rendered =
                    RenderScenePass(context.command_buffer, image_index, desc);
                active_scene_color_texture_ = INVALID_TEXTURE;
                active_scene_depth_texture_ = INVALID_TEXTURE;
                return rendered;
              });
      return {.color_hdr = transparent.output, .depth = transparent.depth};
    }

    struct TransparentPriorityPassData {
      RenderGraphTextureView scene_color;
      RenderGraphTextureView scene_depth;
      RenderGraphTextureView output;
      RenderGraphTextureView depth;
    };
    RenderGraphTextureView current_color = gaussian_color;
    RenderGraphTextureView current_depth = opaque.depth;
    for (size_t priority_index = 0;
         priority_index < transparent_priorities.size(); ++priority_index) {
      const int32_t priority = transparent_priorities[priority_index];
      if (std::binary_search(post_process_boundary_priorities.begin(),
                             post_process_boundary_priorities.end(),
                             priority)) {
        const SceneRenderGraphOutputs boundary_inputs{
            .color_hdr = current_color,
            .depth = current_depth,
        };
        current_color = post_processing_->AddTransparentBoundaryRenderGraphPasses(
            *graph, image_index, aperture_frame ? *aperture_frame : *current_frame_data_,
            boundary_inputs, priority, lens.has_value());
        if (!current_color.IsValid()) {
          return {};
        }
      }
      if (!std::binary_search(transparent_draw_priorities.begin(),
                              transparent_draw_priorities.end(), priority)) {
        continue;
      }
      const bool priority_uses_composited_scene_color =
          TransparentPriorityUsesInput(priority,
                                       ShaderFrameInput::CompositedSceneColor);
      RenderGraphTextureView layer_scene_color = opaque.color;
      if (priority_uses_composited_scene_color) {
        RenderTextureDesc snapshot_desc = color_desc;
        snapshot_desc.width = std::max(1u, snapshot_desc.width / 2u);
        snapshot_desc.height = std::max(1u, snapshot_desc.height / 2u);
        const RenderGraphTextureHandle layer_snapshot =
            graph->CreateTexture(snapshot_desc);
        const CopyPassData layer_copy = graph->AddPass<CopyPassData>(
            "Composited Scene Snapshot " + std::to_string(priority),
            [current_color, layer_snapshot](RenderGraphPassBuilder &builder,
                                            CopyPassData &data) {
              data.source = builder.ReadSampledTexture(current_color);
              data.output = builder.WriteColor(
                  layer_snapshot, RenderGraphAttachmentOps::DontCareStore());
            },
            [this, image_index](const CopyPassData &data,
                                const RenderGraphContext &context) {
              PassParameters parameters;
              parameters.SetTexture(leisure::ParameterId::Literal("gSource"),
                                    context.ResolveTexture(data.source));
              FullscreenPassDesc desc;
              desc.technique = presentation_pipeline_;
              desc.color_target = context.ResolveTexture(data.output);
              desc.parameters = std::move(parameters);
              desc.color_attachment_ops =
                  RenderGraphAttachmentOps::DontCareStore();
              return RenderFullscreenPass(context.command_buffer, image_index,
                                          desc);
            });
        layer_scene_color = layer_copy.output;
      }
      const TransparentPriorityPassData transparent =
          graph->AddPass<TransparentPriorityPassData>(
              "Forward Transparent Priority " + std::to_string(priority),
              [layer_scene_color, current_color, current_depth, copied_scene_depth](
                  RenderGraphPassBuilder &builder, TransparentPriorityPassData &data) {
                data.scene_color =
                    builder.ReadSampledTexture(layer_scene_color);
                if (copied_scene_depth.IsValid()) {
                  data.scene_depth =
                      builder.ReadSampledTexture(copied_scene_depth);
                }
                data.output = builder.WriteColor(
                    current_color, RenderGraphAttachmentOps::LoadStore());
                data.depth = builder.WriteDepth(
                    current_depth, RenderGraphAttachmentOps::LoadStore());
              },
              [this, image_index, priority, lens](const TransparentPriorityPassData &data,
                                                  const RenderGraphContext &context) {
                active_scene_color_texture_ =
                    context.ResolveTexture(data.scene_color);
                active_scene_depth_texture_ =
                    data.scene_depth.IsValid()
                        ? context.ResolveTexture(data.scene_depth)
                        : INVALID_TEXTURE;
                SceneRenderPassDesc desc;
                if (lens) {
                  desc.frame_override = &*lens;
                  if (!current_frame_data_->views.empty())
                    desc.layer_mask = current_frame_data_->views.front().layer_mask;
                }
                desc.color_target = context.ResolveTexture(data.output);
                desc.depth_target = context.ResolveTexture(data.depth);
                desc.color_attachment_ops =
                    RenderGraphAttachmentOps::LoadStore();
                desc.depth_attachment_ops =
                    RenderGraphAttachmentOps::LoadStore();
                desc.queue_filter = SceneRenderQueueFilter::Transparent;
                desc.use_transparent_priority_filter = true;
                desc.transparent_priority = priority;
                const bool rendered = RenderScenePass(
                    context.command_buffer, image_index, desc);
                active_scene_color_texture_ = INVALID_TEXTURE;
                active_scene_depth_texture_ = INVALID_TEXTURE;
                return rendered;
              });
      current_color = transparent.output;
      current_depth = transparent.depth;
    }
    return {.color_hdr = current_color, .depth = current_depth};
  }

  struct ForwardScenePassData {
    RenderGraphTextureView color;
    RenderGraphTextureView depth;
  };
  const ForwardScenePassData pass_data = graph->AddPass<ForwardScenePassData>(
      "Forward HDR Scene",
      [this, color_hdr, depth](RenderGraphPassBuilder &builder, ForwardScenePassData &data) {
        DeclareFrameSampledTextures(builder);
        const Vec4 &clear = current_frame_data_->clear_color;
        data.color = builder.WriteColor(
            color_hdr, RenderGraphAttachmentOps::ClearColorStore(
                           clear.r, clear.g, clear.b, clear.a));
        data.depth = builder.WriteDepth(
            depth, RenderGraphAttachmentOps::ClearDepthStore(1.0f));
      },
      [this, image_index, lens](const ForwardScenePassData &data, const RenderGraphContext &context) {
        const Vec4 &clear = current_frame_data_->clear_color;
        SceneRenderPassDesc desc;
        if (lens) {
          desc.frame_override = &*lens;
          if (!current_frame_data_->views.empty())
            desc.layer_mask = current_frame_data_->views.front().layer_mask;
        }
        desc.color_target = context.ResolveTexture(data.color);
        desc.depth_target = context.ResolveTexture(data.depth);
        desc.clear_color = clear;
        desc.color_attachment_ops = context.GetAttachmentOps(
            RenderGraphResource::TransientTexture(data.color.texture),
            RenderGraphTextureAccess::ColorAttachment,
            RenderGraphAttachmentOps::ClearColorStore(clear.r, clear.g, clear.b,
                                                      clear.a));
        desc.depth_attachment_ops = context.GetAttachmentOps(
            RenderGraphResource::TransientTexture(data.depth.texture),
            RenderGraphTextureAccess::DepthWrite,
            RenderGraphAttachmentOps::ClearDepthStore(1.0f));
        return RenderScenePass(context.command_buffer, image_index, desc);
      });

  return {.color_hdr = pass_data.color, .depth = pass_data.depth};
}

bool Renderer::FrameUsesInput(ShaderFrameInput input) const {
  if (!current_frame_data_) {
    return false;
  }
  for (const DrawCall &draw : current_frame_data_->draws) {
    Material material;
    if (!ResolveMaterialResource(draw.material_handle, &material)) {
      continue;
    }
    const auto shader = material_shaders_.find(material.GetShader());
    if (shader == material_shaders_.end()) {
      continue;
    }
    if ((shader->second.desc.required_frame_inputs & ShaderFrameInputBit(input)) !=
        0) {
      return true;
    }
  }
  return false;
}

bool Renderer::FrameUsesSceneColor() const {
  return FrameUsesInput(ShaderFrameInput::SceneColor);
}

bool Renderer::FrameUsesSceneDepth() const {
  return FrameUsesInput(ShaderFrameInput::SceneDepth);
}

bool Renderer::FrameUsesCompositedSceneColor() const {
  return FrameUsesInput(ShaderFrameInput::CompositedSceneColor);
}

std::vector<int32_t> Renderer::FrameTransparentPriorities() const {
  std::vector<int32_t> priorities;
  if (!current_frame_data_) {
    return priorities;
  }
  priorities.reserve(current_frame_data_->draws.size());
  for (const DrawCall &draw : current_frame_data_->draws) {
    if (ResolveDrawRenderQueue(draw) == RenderQueue::Transparent) {
      priorities.push_back(ResolveDrawTransparentPriority(draw));
    }
  }
  std::sort(priorities.begin(), priorities.end());
  priorities.erase(std::unique(priorities.begin(), priorities.end()),
                   priorities.end());
  return priorities;
}

bool Renderer::TransparentPriorityUsesInput(
    int32_t priority, ShaderFrameInput input) const {
  if (!current_frame_data_) {
    return false;
  }
  for (const DrawCall &draw : current_frame_data_->draws) {
    if (ResolveDrawRenderQueue(draw) != RenderQueue::Transparent ||
        ResolveDrawTransparentPriority(draw) != priority) {
      continue;
    }
    Material material;
    if (!ResolveMaterialResource(draw.material_handle, &material)) {
      continue;
    }
    const auto shader = material_shaders_.find(material.GetShader());
    if (shader != material_shaders_.end() &&
        (shader->second.desc.required_frame_inputs &
         ShaderFrameInputBit(input)) != 0) {
      return true;
    }
  }
  return false;
}

void Renderer::DeclareFrameSampledTextures(
    RenderGraphPassBuilder &builder) const {
  if (!current_frame_data_) {
    return;
  }
  std::unordered_set<TextureHandle> textures;
  const auto collect = [&textures](const MaterialParameters &parameters) {
    for (const auto &[id, texture] : parameters.GetTexturesById()) {
      (void)id;
      if (texture != INVALID_TEXTURE && texture != BACKBUFFER_TEXTURE) {
        textures.insert(texture);
      }
    }
  };
  for (const DrawCall &draw : current_frame_data_->draws) {
    const auto concrete = materials_.find(draw.material_handle);
    if (concrete != materials_.end()) {
      collect(concrete->second.GetParameters());
    } else {
      Material material;
      if (ResolveMaterialResource(draw.material_handle, &material)) {
        collect(material.GetParameters());
      }
    }
    collect(draw.material);
  }
  const RenderEnvironment &environment = current_frame_data_->environment;
  for (TextureHandle texture : {environment.skybox, environment.irradiance,
                                environment.prefiltered,
                                environment.brdf_lut}) {
    if (texture != INVALID_TEXTURE && texture != BACKBUFFER_TEXTURE) {
      textures.insert(texture);
    }
  }
  for (TextureHandle texture : textures) {
    builder.ReadSampledTexture(texture);
  }
}

bool Renderer::AddPresentationPass(RenderGraph *graph, uint32_t image_index,
                                   DisplayRenderGraphOutput display_output) {
  if (!graph || !display_output.IsValid() ||
      presentation_pipeline_ == INVALID_TECHNIQUE) {
    return false;
  }

  struct PresentPassData {
    RenderGraphTextureView source;
  };
  graph->AddPass<PresentPassData>(
      "Present",
      [source = display_output.color](RenderGraphPassBuilder &builder,
                                      PresentPassData &data) {
        data.source = builder.ReadSampledTexture(source);
        builder.WriteBackbuffer(RenderGraphAttachmentOps::DontCareStore());
      },
      [this, image_index](const PresentPassData &data,
                          const RenderGraphContext &context) {
        PassParameters parameters;
        parameters.SetTexture(leisure::ParameterId::Literal("gSource"),
                              context.ResolveTexture(data.source));
        FullscreenPassDesc desc;
        desc.technique = presentation_pipeline_;
        desc.color_target = BACKBUFFER_TEXTURE;
        desc.parameters = std::move(parameters);
        desc.color_attachment_ops =
            context.GetAttachmentOps(RenderGraphResource::Backbuffer(),
                                     RenderGraphTextureAccess::ColorAttachment,
                                     RenderGraphAttachmentOps::DontCareStore());
        desc.render_overlay = true;
        return RenderFullscreenPass(context.command_buffer, image_index, desc);
      });
  return true;
}

void Renderer::PrepareStillPhoto(const StillPhotoSettings &settings) {
  if (still_target_ != INVALID_TEXTURE) {
    RetireTexture(still_target_);
    still_target_ = INVALID_TEXTURE;
  }
  still_output_recorded_ = false;
  still_photo_ = settings;
}

std::unique_ptr<IRHIImageReadback>
Renderer::RecordStillPhotoReadback(IRHICommandBuffer &command) {
  if (!still_output_recorded_ || still_target_ == INVALID_TEXTURE)
    return {};
  auto *texture = ResolveTexture(still_target_);
  if (!texture)
    return {};
  auto staged = command.RecordImageReadback({.texture = texture});
  if (staged) {
    // The graph has already executed. Keep the native image alive for
    // the recorded copy, even if another exposure is requested next frame.
    RetireTexture(still_target_);
    still_target_ = INVALID_TEXTURE;
    still_output_recorded_ = false;
  }
  return staged;
}

bool Renderer::ReadStillPhoto(RHISwapchainCapture &out) {
  still_photo_.reset();
  if (still_target_ == INVALID_TEXTURE)
    return false;
  bool success = false;
  if (auto *texture = ResolveTexture(still_target_); still_output_recorded_ && texture) {
    out.width = texture->GetWidth();
    out.height = texture->GetHeight();
    out.rgba8.resize(size_t(out.width) * out.height * 4);
    success = texture->ReadData(out.rgba8.data(), out.rgba8.size());
  }
  DestroyTexture(still_target_);
  still_target_ = INVALID_TEXTURE;
  return success;
}

bool Renderer::SupportsStillPhoto(const RenderFrameData &frame) {
  if (!device_ || !device_->GetCapabilities().supports_texture_readback)
    return false;
  using F = RHITextureFormatFeature;
  const auto color = TextureFormatFeature(F::Sampled) | TextureFormatFeature(F::ColorAttachment) |
                     TextureFormatFeature(F::LinearFiltering);
  if (!HasTextureFormatFeatures(device_->GetTextureFormatFeatures(RHIFormat::R16G16B16A16_SFLOAT),
                                color) ||
      !HasTextureFormatFeatures(device_->GetTextureFormatFeatures(RHIFormat::R8G8B8A8_SRGB),
                                color | TextureFormatFeature(F::TransferSrc)))
    return false;
  if (!post_processing_ || !post_processing_->IsEnabled() ||
      (deferred_rendering_ && deferred_rendering_->IsEnabled()) || frame.views.size() > 1 ||
      !frame.gaussians.empty() || !GetRenderWidth() || !GetRenderHeight())
    return false;
  const auto &projection = frame.frame.projection;
  if (std::abs(projection[2][3] + 1.f) > .001f || std::abs(projection[3][3]) > .001f ||
      std::abs(projection[0][0]) < 1e-6f || std::abs(projection[1][1]) < 1e-6f)
    return false;
  if (!frame.views.empty()) {
    const auto &view = frame.views.front();
    const auto &v = view.viewport;
    if (v.x != 0 || v.y != 0 || v.width != 1 || v.height != 1)
      return false;
  }
  if (aperture_resolve_ == INVALID_TECHNIQUE) {
    GraphicsPipelineDesc film;
    film.vertex_shader = presentation_vertex_;
    film.fragment_shader =
        LoadShaderModule("engine://shaders/post_processing/film.frag.slang", "main");
    if (film.fragment_shader == INVALID_SHADER_MODULE)
      return false;
    film.color_attachment_format = RHIFormat::R16G16B16A16_SFLOAT;
    film.cull_mode = CullMode::None;
    film.depth_attachment_format = RHIFormat::Undefined;
    film.depth_test_enable = false;
    film.depth_write_enable = false;
    aperture_resolve_ = CreateGraphicsTechnique(film);
    if (aperture_resolve_ == INVALID_TECHNIQUE)
      return false;
  }
  return true;
}

void Renderer::AddStillPhotoPasses(RenderGraph *graph, uint32_t image_index,
                                   const SceneRenderGraphOutputs &center) {
  const auto optics = *still_photo_;
  const unsigned count = optics.sample_count;
  const auto &principal = current_frame_data_->frame;
  const Vec2 dims{float(GetRenderWidth()), float(GetRenderHeight())};
  std::array<RenderGraphTextureView, 5> inputs{};
  bool valid = true;
  for (unsigned i = 0; i < count; i++) {
    if (count == 5 && !i) {
      inputs[0] = center.color_hdr;
      continue;
    }
    const auto eye = StillPhotoView(principal, dims, i, optics);
    const auto sample = AddForwardScenePasses(graph, image_index, eye);
    inputs[i] = sample.color_hdr;
    valid &= sample.IsValid();
  }
  if (valid) {
    RenderTextureDesc film;
    film.width = uint32_t(dims.x);
    film.height = uint32_t(dims.y);
    film.format = RHIFormat::R16G16B16A16_SFLOAT;
    const auto result_handle = graph->CreateTexture(film);
    struct Film {
      std::array<RenderGraphTextureView, 5> source;
      RenderGraphTextureView result;
    };
    const auto accumulated = graph->AddPass<Film>(
        "Still Photo Linear HDR Aperture Resolve",
        [=](RenderGraphPassBuilder &builder, Film &data) {
          for (unsigned i = 0; i < 5; ++i)
            data.source[i] = builder.ReadSampledTexture(inputs[i < count ? i : 0]);
          data.result = builder.WriteColor(result_handle, RenderGraphAttachmentOps::DontCareStore());
        },
        [this, image_index, count](const Film &data, const RenderGraphContext &ctx) {
          PassParameters params;
          constexpr std::array<const char *, 5> names = {
              "gSource", "gPupilView1", "gPupilView2", "gPupilView3", "gPupilView4"};
          for (size_t i = 0; i < names.size(); ++i)
            params.SetTexture(ParameterId::FromName(names[i]), ctx.ResolveTexture(data.source[i]));
          params.SetInt(ParameterId::Literal("sampleCount"), int32_t(count));
          FullscreenPassDesc desc;
          desc.technique = aperture_resolve_;
          desc.color_target = ctx.ResolveTexture(data.result);
          desc.parameters = std::move(params);
          desc.color_attachment_ops = RenderGraphAttachmentOps::DontCareStore();
          return RenderFullscreenPass(ctx.command_buffer, image_index, desc);
        });
    const auto display = post_processing_->AddRenderGraphPasses(
        *graph, image_index, *current_frame_data_,
        {.color_hdr = accumulated.result, .depth = center.depth}, true);
    if (!display.IsValid())
      return;
    film.format = RHIFormat::R8G8B8A8_SRGB;
    still_target_ = CreateRenderTextureWithUsage(film, RHITextureUsage::TransferSrc);
    if (still_target_ != INVALID_TEXTURE) {
      TextureInfo info;
      if (!GetTextureInfo(still_target_, &info) || info.format != film.format) {
        DestroyTexture(still_target_);
        still_target_ = INVALID_TEXTURE;
        return;
      }
      const auto external = graph->ImportTexture(
          still_target_, {.texture = film,
                          .initial_state = RenderGraphResourceState::ColorAttachment,
                          .final_state = RenderGraphResourceState::TransferTextureSource});
      struct Copy {
        RenderGraphTextureView src, dst;
      };
      graph->AddPass<Copy>(
          "Still Photo Offscreen Color",
          [=](RenderGraphPassBuilder &b, Copy &d) {
            b.SetOptionalSideEffect();
            d.src = b.ReadSampledTexture(display.color);
            d.dst = b.WriteColor(external, RenderGraphAttachmentOps::DontCareStore());
          },
          [this, image_index](const Copy &d, const RenderGraphContext &c) {
            PassParameters params;
            params.SetTexture(ParameterId::Literal("gSource"), c.ResolveTexture(d.src));
            FullscreenPassDesc pass;
            pass.technique = presentation_pipeline_;
            pass.color_target = c.ResolveTexture(d.dst);
            pass.parameters = std::move(params);
            pass.color_attachment_ops = RenderGraphAttachmentOps::DontCareStore();
            still_output_recorded_ = RenderFullscreenPass(c.command_buffer, image_index, pass);
            return still_output_recorded_;
          });
      LOG_INFO("Still photo exposure: samples={}, focus_m={:.4f}, pupil_px={:.2f}, viewport={}x{}",
               count, optics.focus_distance, optics.pupil_radius_pixels, film.width, film.height);
    }
  }
}

void Renderer::AddDefaultFramePasses(RenderGraph *graph, uint32_t image_index) {
  SceneRenderGraphOutputs scene_outputs;
  if (deferred_rendering_ && deferred_rendering_->IsEnabled()) {
    scene_outputs = deferred_rendering_->AddRenderGraphPasses(
        *graph, image_index, *current_frame_data_);
  }
  if (!scene_outputs.IsValid() && post_processing_ &&
      post_processing_->IsEnabled()) {
    scene_outputs = AddForwardScenePasses(graph, image_index);
  }
  if (!scene_outputs.IsValid() &&
      (FrameUsesSceneColor() || FrameUsesSceneDepth() ||
       FrameUsesCompositedSceneColor() || !current_frame_data_->gaussians.empty())) {
    scene_outputs = AddForwardScenePasses(graph, image_index);
  }
  if (scene_outputs.IsValid()) {
    if (still_photo_)
      AddStillPhotoPasses(graph, image_index, scene_outputs);
    DisplayRenderGraphOutput display_output{.color = scene_outputs.color_hdr};
    if (post_processing_ && post_processing_->IsEnabled()) {
      display_output = post_processing_->AddRenderGraphPasses(
          *graph, image_index, *current_frame_data_, scene_outputs);
    }
    if (AddPresentationPass(graph, image_index, display_output)) {
      return;
    }
  }
  graph->AddPass(
      "Main Scene",
      [&](RenderGraphPassBuilder &builder) {
        DeclareFrameSampledTextures(builder);
        const Vec4 &clear_color = current_frame_data_->clear_color;
        builder.WriteBackbuffer(RenderGraphAttachmentOps::ClearColorStore(
            clear_color.r, clear_color.g, clear_color.b, clear_color.a));
      },
      [this, image_index](const RenderGraphContext &context) {
        SceneRenderPassDesc desc;
        desc.clear_color = current_frame_data_->clear_color;
        const Vec4 &clear_color = desc.clear_color;
        desc.color_attachment_ops = context.GetAttachmentOps(
            RenderGraphResource::Backbuffer(),
            RenderGraphTextureAccess::ColorAttachment,
            RenderGraphAttachmentOps::ClearColorStore(
                clear_color.r, clear_color.g, clear_color.b, clear_color.a));
        desc.render_overlay = true;
        return RenderScenePass(context.command_buffer, image_index, desc);
      });
}

bool Renderer::RenderFrame(IRHICommandBuffer *command_buffer,
                           uint32_t image_index, uint32_t frame_index,
                           const RenderFrameData &frame_data,
                           RenderGraph *graph) {
  if (!command_buffer || !swapchain_) {
    LOG_ERROR("Invalid command buffer or swapchain");
    return false;
  }

  // Store the frame slot so transient bind groups/resources can be freed
  // safely.
  current_frame_slot_ = frame_index;
  previous_frame_max_post_batch_draw_count_ =
      current_frame_max_post_batch_draw_count_;
  current_frame_max_post_batch_draw_count_ = 0;
  render_threading_stats_ = RenderThreadingStats{};
  render_threading_stats_.requested_enabled = render_threading_config_.enabled;
  if (render_worker_pool_) {
    render_threading_stats_.worker_count = render_worker_pool_->WorkerCount();
  }

  // Ensure per-frame bind-group tracking is sized correctly.
  if (frame_index >= frame_bind_groups_.size()) {
    frame_bind_groups_.resize(frame_index + 1);
  }
  if (frame_index >= frame_transient_resources_.size()) {
    frame_transient_resources_.resize(frame_index + 1);
  }

  if (image_index >= swapchain_->GetImageCount()) {
    LOG_ERROR("Invalid swapchain image index {} (image count {})", image_index,
              swapchain_->GetImageCount());
    return false;
  }
  current_frame_data_ = &frame_data;
  UpdateForwardPlusBuffers();
  RenderGraph local_graph;
  RenderGraph *active_graph = graph ? graph : &local_graph;
  AddDefaultFramePasses(active_graph, image_index);
  still_photo_.reset();
  if (late_render_graph_callback_) {
    late_render_graph_callback_(*active_graph, frame_data, image_index);
  }
  IRHITimestampQueryPool *timestamp_query_pool =
      PrepareFrameGpuTimestamps(*active_graph, frame_index);
  const bool previous_graph_backbuffer_barriers_active =
      render_graph_backbuffer_barriers_active_;
  render_graph_backbuffer_barriers_active_ = true;
  const bool success = active_graph->Execute({
      .command_buffer = command_buffer,
      .renderer = this,
      .frame_data = &frame_data,
      .image_index = image_index,
      .frame_index = frame_index,
      .timestamp_query_pool = timestamp_query_pool,
      .emit_barriers =
          [this, command_buffer,
           image_index](const RenderGraphBarrierBatch &batch) {
            return EmitRenderGraphBarriers(command_buffer, image_index, batch);
          },
      .record_profile_sample =
          [this](const RenderGraphProfileSample &sample) {
            if (performance_stats_) {
              performance_stats_->RecordRenderGraphPass(
                  sample.pass_name, sample.profiling_label, sample.pass_order,
                  sample.pass_index, sample.cpu_time_ms);
            }
          },
      .record_gpu_timestamp_sample =
          [this, frame_index](const RenderGraphGpuTimestampSample &sample) {
            RecordFrameGpuTimestampSample(frame_index, sample);
          },
      .allocate_transient_texture =
          [this](const RenderTextureDesc &desc, uint32_t) {
            return AllocateRenderGraphTransientTexture(desc);
          },
      .allocate_transient_buffer =
          [this](const RenderGraphBufferDesc &desc, uint32_t) {
            return AllocateRenderGraphTransientBuffer(desc);
          },
      .release_transient_texture =
          [this](TextureHandle texture) {
            DiscardRenderGraphTransientTexture(texture);
          },
      .release_transient_buffer =
          [this](BufferHandle buffer) {
            DiscardRenderGraphTransientBuffer(buffer);
          },
  });
  // The completed frame slot returns its transient resources immediately
  // before this graph is built. Pruning at release time evicted matching
  // full-resolution attachments before this allocator could reuse them when
  // one frame's working set exceeded the free-pool budget. Now that this graph
  // has reacquired its working set, only genuinely idle entries remain free.
  PruneTransientResourcePool();
  render_graph_backbuffer_barriers_active_ =
      previous_graph_backbuffer_barriers_active;
  if (frame_index < frame_gpu_timestamps_.size()) {
    FrameGpuTimestampResources &timestamp_resources =
        frame_gpu_timestamps_[frame_index];
    timestamp_resources.pending =
        success && timestamp_query_pool && !timestamp_resources.passes.empty();
    if (!timestamp_resources.pending) {
      timestamp_resources.passes.clear();
      timestamp_resources.query_count = 0;
    }
  }
  current_frame_data_ = nullptr;
  return success;
}

void Renderer::ExecuteDrawCall(IRHICommandBuffer *command_buffer,
                               const DrawCall &draw_call, uint32_t render_width,
                               uint32_t render_height,
                               const RenderViewport &viewport,
                               const FrameParams *frame_override,
                               RHIFormat color_format,
                               uint32_t color_attachment_count, bool has_depth,
                               ShaderPassType shader_pass,
                               PipelineHandle technique_pipeline) {
  PreparedDrawCommand prepared;
  if (!command_buffer ||
      !PrepareDrawCommand(draw_call, render_width, render_height, viewport,
                          frame_override, color_format, color_attachment_count,
                          has_depth, shader_pass, technique_pipeline,
                          &prepared) ||
      !RecordPreparedDrawCommand(command_buffer, prepared)) {
    return;
  }
  if (performance_stats_) {
    performance_stats_->RecordDrawCall(prepared.triangle_count);
  }
}

bool Renderer::PrepareDrawCommand(
    const DrawCall &draw_call, uint32_t render_width, uint32_t render_height,
    const RenderViewport &viewport, const FrameParams *frame_override,
    RHIFormat color_format, uint32_t color_attachment_count, bool has_depth,
    ShaderPassType shader_pass, PipelineHandle technique_pipeline,
    PreparedDrawCommand *prepared) {
  if (!prepared) {
    return false;
  }
  *prepared = PreparedDrawCommand{};
  DrawCall material_draw;
  Material resolved_parameters;
  const DrawCall *effective_draw = &draw_call;
  if (draw_call.material_handle != INVALID_MATERIAL) {
    if (ResolveMaterialResource(draw_call.material_handle,
                                &resolved_parameters)) {
      material_draw = draw_call;
      material_draw.material = resolved_parameters.GetParameters();
      // Per-draw parameters are deliberately an open set. They include
      // transient animation buffers, pass parameters, and scene-owned values
      // that are reflected by the active pipeline but are not persistent
      // entries in the material asset schema. Persistent materials and
      // instances are normalized when they are created, updated, or reloaded;
      // applying schema migration after this merge would incorrectly delete
      // valid transient overrides such as `time` and `gJointMatrices`.
      material_draw.material.MergeFrom(draw_call.material);
      effective_draw = &material_draw;
    } else {
      ReportShaderDiagnosticOnce("invalid-material:" +
                                     std::to_string(
                                         draw_call.material_handle.ToPacked()),
                                 "Draw references an invalid Material handle " +
                                     std::to_string(
                                         draw_call.material_handle.ToPacked()));
    }
  }
  const DrawCall &draw = *effective_draw;
  const PipelineHandle pipeline_handle =
      technique_pipeline != INVALID_PIPELINE
          ? technique_pipeline
          : ResolveDrawPipelineHandle(draw, shader_pass, color_format,
                                      color_attachment_count, has_depth);
  auto pipeline_it = pipelines_.find(pipeline_handle);
  auto mesh_it = meshes_.find(draw.mesh);

  if (pipeline_it == pipelines_.end() || mesh_it == meshes_.end()) {
    LOG_WARN("Invalid pipeline or mesh in draw call");
    return false;
  }

  auto &pipeline_resource = pipeline_it->second;
  const auto &mesh_resource = mesh_it->second;
  if (draw.instance_count == 0) {
    return false;
  }

  IRHIPipeline *pipeline = ResolveGraphicsPipeline(
      &pipeline_resource, color_format, color_attachment_count, has_depth);
  if (!pipeline || !pipeline->IsValid()) {
    LOG_ERROR("Pipeline has invalid native handle");
    return false;
  }

  const float normalized_x = Clamp(viewport.x, 0.0f, 1.0f);
  const float normalized_y = Clamp(viewport.y, 0.0f, 1.0f);
  const float normalized_right =
      Clamp(viewport.x + viewport.width, normalized_x, 1.0f);
  const float normalized_bottom =
      Clamp(viewport.y + viewport.height, normalized_y, 1.0f);
  const uint32_t viewport_x =
      static_cast<uint32_t>(normalized_x * render_width);
  const uint32_t viewport_y =
      static_cast<uint32_t>(normalized_y * render_height);
  const uint32_t viewport_right =
      static_cast<uint32_t>(normalized_right * render_width);
  const uint32_t viewport_bottom =
      static_cast<uint32_t>(normalized_bottom * render_height);
  const uint32_t viewport_width = std::max(1u, viewport_right - viewport_x);
  const uint32_t viewport_height = std::max(1u, viewport_bottom - viewport_y);

  prepared->viewport_x = static_cast<float>(viewport_x);
  prepared->viewport_y = static_cast<float>(viewport_y);
  prepared->viewport_width = static_cast<float>(viewport_width);
  prepared->viewport_height = static_cast<float>(viewport_height);
  prepared->scissor_x = static_cast<int32_t>(viewport_x);
  prepared->scissor_y = static_cast<int32_t>(viewport_y);
  prepared->scissor_width = viewport_width;
  prepared->scissor_height = viewport_height;
  prepared->pipeline = pipeline;
  prepared->vertex_buffer = mesh_resource.vertex_buffer.get();

  MaterialParameters draw_material = draw.material;
  uint32_t instance_count = 1;
  if (draw.instance_buffer != INVALID_INSTANCE_BUFFER) {
    const auto instance_buffer = buffers_.find(draw.instance_buffer);
    if (instance_buffer == buffers_.end()) {
      LOG_WARN("Invalid instance buffer in draw call");
      return false;
    }
    const size_t required_size = sizeof(InstanceData) * draw.instance_count;
    const size_t buffer_size = instance_buffer->second.buffer
                                   ? instance_buffer->second.buffer->GetSize()
                                   : 0;
    if (!instance_buffer->second.buffer ||
        draw.instance_buffer_offset > buffer_size ||
        required_size > buffer_size - draw.instance_buffer_offset) {
      LOG_WARN(
          "Instance draw range [{}..{}) exceeds the {} byte buffer",
          draw.instance_buffer_offset,
          draw.instance_buffer_offset + required_size, buffer_size);
      return false;
    }
    instance_count = draw.instance_count;
    draw_material.SetBuffer(leisure::ParameterId::Literal("gInstanceData"),
                            draw.instance_buffer,
                            draw.instance_buffer_offset, required_size);
  } else if (draw.instance_count > 1) {
    LOG_WARN("Draw call requests {} instances without an instance buffer",
             draw.instance_count);
  }

  ShaderParameterBlock resolved_draw_material =
      BuildParametersWithTextureSamplingTransforms(std::move(draw_material),
                                                   pipeline_resource, true);
  if (!PrepareMaterialResources(resolved_draw_material, pipeline_resource,
                                pipeline, true, &prepared->bind_groups)) {
    return false;
  }

  if (pipeline_resource.layout.push_constant_size > 0) {
    prepared->push_data.assign(pipeline_resource.layout.push_constant_size, 0);
    FillBuiltinPushConstants(prepared->push_data, pipeline_resource.layout, draw,
                             frame_override);
    ApplyMaterialPushConstants(prepared->push_data, pipeline_resource.layout,
                               resolved_draw_material);
    prepared->push_stage_flags =
        pipeline_resource.layout.push_constant_stage_flags != 0
            ? pipeline_resource.layout.push_constant_stage_flags
            : (0x1 | 0x2);
  }

  const MeshResource::SubmeshRange &draw_range =
      ResolveDrawRange(mesh_resource, draw.submesh_index);

  if (mesh_resource.index_count > 0 && mesh_resource.index_buffer) {
    const uint32_t index_count = draw_range.index_count > 0
                                     ? draw_range.index_count
                                     : mesh_resource.index_count;
    if (index_count == 0) {
      return false;
    }
    prepared->indexed = true;
    prepared->index_buffer = mesh_resource.index_buffer.get();
    prepared->element_count = index_count;
    prepared->instance_count = instance_count;
    prepared->first_element = draw_range.first_index;
    prepared->vertex_offset = draw_range.vertex_offset;
    prepared->triangle_count =
        pipeline_resource.topology == Topology::TriangleList
            ? static_cast<uint64_t>(index_count / 3) * instance_count
            : 0;
  } else {
    const uint32_t vertex_count = draw_range.vertex_count > 0
                                      ? draw_range.vertex_count
                                      : mesh_resource.vertex_count;
    if (vertex_count == 0) {
      return false;
    }
    prepared->element_count = vertex_count;
    prepared->instance_count = instance_count;
    prepared->first_element = draw_range.first_vertex;
    prepared->triangle_count =
        pipeline_resource.topology == Topology::TriangleList
            ? static_cast<uint64_t>(vertex_count / 3) * instance_count
            : 0;
  }
  return true;
}

bool Renderer::RecordPreparedDrawCommand(
    IRHICommandBuffer *command_buffer,
    const PreparedDrawCommand &prepared) const {
  if (!command_buffer || !prepared.pipeline || !prepared.vertex_buffer ||
      prepared.element_count == 0 || prepared.instance_count == 0 ||
      !command_buffer->SetViewport(
          prepared.viewport_x, prepared.viewport_y, prepared.viewport_width,
          prepared.viewport_height, 0.0f, 1.0f) ||
      !command_buffer->SetScissor(
          prepared.scissor_x, prepared.scissor_y, prepared.scissor_width,
          prepared.scissor_height) ||
      !command_buffer->BindPipeline(prepared.pipeline)) {
    return false;
  }
  for (const PreparedBindGroup &binding : prepared.bind_groups) {
    if (!command_buffer->BindBindGroup(prepared.pipeline, binding.group,
                                       binding.set)) {
      return false;
    }
  }
  if (!command_buffer->BindVertexBuffer(0, prepared.vertex_buffer, 0)) {
    return false;
  }
  if (!prepared.push_data.empty() &&
      !command_buffer->SetTransientShaderData(
          prepared.pipeline, prepared.push_stage_flags, 0,
          static_cast<uint32_t>(prepared.push_data.size()),
          prepared.push_data.data())) {
    return false;
  }
  if (prepared.indexed) {
    return prepared.index_buffer &&
           command_buffer->BindIndexBuffer(prepared.index_buffer, 0) &&
           command_buffer->DrawIndexed(
               prepared.element_count, prepared.instance_count,
               prepared.first_element, prepared.vertex_offset, 0);
  }
  return command_buffer->Draw(prepared.element_count, prepared.instance_count,
                              prepared.first_element, 0);
}

void Renderer::CreateDefaultVertexLayout(
    RHIVertexBinding &binding, std::vector<RHIVertexAttribute> &attributes) {
  binding.binding = 0;
  binding.stride = sizeof(Vertex);
  binding.input_rate = InputRate::Vertex;

  attributes.push_back({.location = 0,
                        .semantic = RHIVertexSemantic::Position,
                        .binding = 0,
                        .offset = offsetof(Vertex, position),
                        .format = RHIFormat::R32G32B32_SFLOAT});

  attributes.push_back({.location = 1,
                        .semantic = RHIVertexSemantic::Color,
                        .binding = 0,
                        .offset = offsetof(Vertex, color),
                        .format = RHIFormat::R32G32B32_SFLOAT});

  attributes.push_back({.location = 2,
                        .semantic = RHIVertexSemantic::TexCoord,
                        .binding = 0,
                        .offset = offsetof(Vertex, texcoord),
                        .format = RHIFormat::R32G32_SFLOAT});

  attributes.push_back({.location = 3,
                        .semantic = RHIVertexSemantic::Normal,
                        .binding = 0,
                        .offset = offsetof(Vertex, normal),
                        .format = RHIFormat::R32G32B32_SFLOAT});

  attributes.push_back({.location = 4,
                        .semantic = RHIVertexSemantic::Tangent,
                        .binding = 0,
                        .offset = offsetof(Vertex, tangent),
                        .format = RHIFormat::R32G32B32A32_SFLOAT});

  attributes.push_back({.location = 5,
                        .semantic = RHIVertexSemantic::Joints,
                        .binding = 0,
                        .offset = offsetof(Vertex, joints),
                        .format = RHIFormat::R32G32B32A32_UINT});

  attributes.push_back({.location = 6,
                        .semantic = RHIVertexSemantic::Weights,
                        .binding = 0,
                        .offset = offsetof(Vertex, weights),
                        .format = RHIFormat::R32G32B32A32_SFLOAT});
}

bool Renderer::ReflectShaderModuleLayout(
    const std::string &resource_identifier, const std::string &entry_point,
    ShaderLayout *out_layout, RHIShaderStage *out_stage,
    const std::vector<RHIShaderDefine> &defines) {
  const RHIBackend backend =
      device_ ? device_->GetBackend() : RHIBackend::Vulkan;
  return ReflectShaderModuleLayoutForBackend(
      resource_identifier, entry_point, backend, out_layout, out_stage,
      defines);
}

bool Renderer::ReflectShaderModuleLayoutForBackend(
    const std::string &resource_identifier, const std::string &entry_point,
    RHIBackend backend, ShaderLayout *out_layout, RHIShaderStage *out_stage,
    const std::vector<RHIShaderDefine> &defines) {
  if (!out_layout || !out_stage || !resource_locator_) {
    return false;
  }
  const ResourceLocation location =
      resource_locator_->Resolve(resource_identifier);
  if (!location.IsValid()) {
    LOG_ERROR("Unable to resolve shader reflection resource: {}",
              ResourceLocator::Describe(location));
    return false;
  }
  const ShaderDependencyValidationResult dependencies =
      ValidateShaderSourceDependencies(*resource_locator_, resource_identifier);
  if (!dependencies) {
    LOG_ERROR("Unable to validate shader dependencies for '{}': {}",
              resource_identifier, dependencies.message);
    return false;
  }
  const std::string file_path = PathToUtf8(location.physical_path);
  SlangReflectionSourceSnapshot snapshot;
  if (!ReadSlangReflectionSourceSnapshot(file_path, &snapshot)) {
    return false;
  }
  const std::string cache_prefix =
      BuildShaderReflectionCacheKey(file_path, entry_point, backend, defines) +
      "|content=";
  const std::string cache_key =
      cache_prefix + snapshot.fingerprint;
  auto cached = shader_reflection_cache_.find(cache_key);
  if (cached != shader_reflection_cache_.end()) {
    *out_layout = cached->second.layout;
    *out_stage = cached->second.stage;
    LOG_DEBUG("Shader reflection cache hit: {} (push={} bytes, "
              "descriptors={})",
              file_path, out_layout->push_constant_size,
              out_layout->descriptor_bindings.size());
    return true;
  }

  ShaderLayout reflected_layout;
  RHIShaderStage reflected_stage = RHIShaderStage::Vertex;
  if (!ReflectShaderModuleLayoutWithSlang(file_path, entry_point, backend,
                                          &reflected_layout, &reflected_stage,
                                          defines, snapshot)) {
    return false;
  }

  ShaderReflectionCacheEntry entry;
  entry.layout = std::move(reflected_layout);
  entry.stage = reflected_stage;
  // Keep one content generation per source/entry/backend/define layout key.
  std::erase_if(shader_reflection_cache_, [&](const auto &cached_entry) {
    return cached_entry.first.starts_with(cache_prefix);
  });
  auto cache_result =
      shader_reflection_cache_.emplace(cache_key, std::move(entry));
  *out_layout = cache_result.first->second.layout;
  *out_stage = cache_result.first->second.stage;

  LOG_DEBUG("Shader reflected with Slang: {} (push={} bytes, descriptors={})",
            file_path, out_layout->push_constant_size,
            out_layout->descriptor_bindings.size());
  return true;
}

ShaderLayout Renderer::MergeShaderLayouts(const ShaderLayout &vertex_layout,
                                          const ShaderLayout &fragment_layout) {
  ShaderLayout merged;
  merged.push_constant_properties = vertex_layout.push_constant_properties;
  merged.push_constant_size = vertex_layout.push_constant_size;
  merged.push_constant_stage_flags = vertex_layout.push_constant_stage_flags;
  merged.vertex_push_constant_binding =
      vertex_layout.vertex_push_constant_binding;
  merged.fragment_push_constant_binding =
      fragment_layout.fragment_push_constant_binding;
  merged.compute_push_constant_binding =
      vertex_layout.compute_push_constant_binding;

  std::unordered_set<std::string> property_names;
  for (const auto &property : merged.push_constant_properties) {
    property_names.insert(property.name);
  }
  for (const auto &property : fragment_layout.push_constant_properties) {
    if (property_names.insert(property.name).second) {
      merged.push_constant_properties.push_back(property);
    }
    merged.push_constant_size =
        std::max(merged.push_constant_size, property.offset + property.size);
  }
  merged.push_constant_size =
      std::max(merged.push_constant_size, fragment_layout.push_constant_size);
  merged.push_constant_stage_flags |= fragment_layout.push_constant_stage_flags;

  merged.descriptor_bindings = vertex_layout.descriptor_bindings;
  std::unordered_map<uint64_t, size_t> descriptor_indices;
  for (size_t i = 0; i < merged.descriptor_bindings.size(); ++i) {
    const auto &binding = merged.descriptor_bindings[i];
    descriptor_indices.emplace(
        (static_cast<uint64_t>(binding.set) << 32) |
            (static_cast<uint64_t>(binding.descriptor_type) << 24) |
            binding.binding,
        i);
  }
  for (const auto &binding : fragment_layout.descriptor_bindings) {
    const uint64_t key =
        (static_cast<uint64_t>(binding.set) << 32) |
        (static_cast<uint64_t>(binding.descriptor_type) << 24) |
        binding.binding;
    const auto existing = descriptor_indices.find(key);
    if (existing == descriptor_indices.end()) {
      descriptor_indices.emplace(key, merged.descriptor_bindings.size());
      merged.descriptor_bindings.push_back(binding);
      continue;
    }
    auto &merged_binding = merged.descriptor_bindings[existing->second];
    merged_binding.stage_flags |= binding.stage_flags;
    if (merged_binding.sampler_binding == UINT32_MAX) {
      merged_binding.sampler_binding = binding.sampler_binding;
    } else if (binding.sampler_binding != UINT32_MAX &&
               merged_binding.sampler_binding != binding.sampler_binding) {
      LOG_ERROR("Shader stages disagree on sampler register for set {} "
                "binding {} (s{} versus s{})",
                binding.set, binding.binding, merged_binding.sampler_binding,
                binding.sampler_binding);
    }
  }

  return merged;
}

void Renderer::FillBuiltinPushConstants(
    std::vector<uint8_t> &push_data, const ShaderLayout &layout,
    const DrawCall &draw_call, const FrameParams *frame_override) const {
  const FrameParams &frame =
      frame_override ? *frame_override : current_frame_data_->frame;
  const Mat4 &world_matrix = draw_call.model_matrix;
  if (const auto *property = FindProperty(layout, "modelMatrix")) {
    CopyPropertyValue(push_data, property, world_matrix);
  }
  if (const auto *property = FindProperty(layout, "viewProjMatrix")) {
    CopyPropertyValue(push_data, property, frame.view_proj);
  }
  if (const auto *property = FindProperty(layout, "viewMatrix")) {
    CopyPropertyValue(push_data, property, frame.view);
  }
  if (const auto *property = FindProperty(layout, "projectionMatrix")) {
    CopyPropertyValue(push_data, property, frame.projection);
  }
  if (const auto *property = FindProperty(layout, "inverseViewProjMatrix")) {
    const Mat4 inverse_view_proj = Inverse(frame.view_proj);
    CopyPropertyValue(push_data, property, inverse_view_proj);
  }
  if (const auto *property = FindProperty(layout, "cameraPos")) {
    const Vec3 &camera_pos = frame.camera_pos;
    CopyPropertyValue(push_data, property, camera_pos);
  }
  if (const auto *property = FindProperty(layout, "time")) {
    CopyPropertyValue(push_data, property, frame.time);
  }
  // Refractive materials expose the two existing projection depth terms in
  // otherwise unused slots of their portable 256-byte push layout. Keeping
  // the values renderer-owned prevents application materials from drifting
  // away from the projection that produced the sampled scene depth.
  if (const auto *property = FindProperty(layout, "projectionDepthA")) {
    CopyPropertyValue(push_data, property, frame.projection[2][2]);
  }
  if (const auto *property = FindProperty(layout, "projectionDepthB")) {
    CopyPropertyValue(push_data, property, frame.projection[3][2]);
  }
  if (!current_frame_data_->directional_lights.empty()) {
    const DirectionalLight &light =
        current_frame_data_->directional_lights.front();
    if (const auto *property = FindProperty(layout, "lightDir")) {
      CopyPropertyValue(push_data, property, light.direction);
    }
    if (const auto *property = FindProperty(layout, "lightColor")) {
      CopyPropertyValue(push_data, property, light.color);
    }
    if (const auto *property = FindProperty(layout, "lightIntensity")) {
      CopyPropertyValue(push_data, property, light.intensity);
    }
  }
  if (const auto *property = FindProperty(layout, "ambientColor")) {
    CopyPropertyValue(push_data, property, current_frame_data_->ambient.color);
  }
  if (const auto *property = FindProperty(layout, "iblIntensity")) {
    CopyPropertyValue(push_data, property,
                      current_frame_data_->environment.intensity);
  }
  if (const auto *property = FindProperty(layout, "useIBL")) {
    const int32_t use_ibl =
        current_frame_data_->environment.irradiance != INVALID_TEXTURE &&
                current_frame_data_->environment.prefiltered !=
                    INVALID_TEXTURE &&
                current_frame_data_->environment.brdf_lut != INVALID_TEXTURE
            ? 1
            : 0;
    CopyPropertyValue(push_data, property, use_ibl);
  }
  if (const auto *property = FindProperty(layout, "fogColor")) {
    CopyPropertyValue(push_data, property, current_frame_data_->fog.color);
  }
  if (const auto *property = FindProperty(layout, "fogDensity")) {
    CopyPropertyValue(push_data, property, current_frame_data_->fog.density);
  }
  if (const auto *property = FindProperty(layout, "fogStart")) {
    CopyPropertyValue(push_data, property, current_frame_data_->fog.start);
  }
  if (const auto *property = FindProperty(layout, "fogEnd")) {
    CopyPropertyValue(push_data, property, current_frame_data_->fog.end);
  }
  const int32_t use_fog = current_frame_data_->fog.enabled ? 1 : 0;
  if (const auto *property = FindProperty(layout, "useFog")) {
    CopyPropertyValue(push_data, property, use_fog);
  }
  if (const auto *property = FindProperty(layout, "fogEnabled")) {
    CopyPropertyValue(push_data, property, use_fog);
  }
}

void Renderer::ApplyMaterialPushConstants(
    std::vector<uint8_t> &push_data, const ShaderLayout &layout,
    const ShaderParameterBlock &parameters) const {
  for (const auto &property : layout.push_constant_properties) {
    if (IsRendererOwnedPushConstant(property.name)) {
      continue;
    }
    const MaterialValue *value = parameters.GetValue(property.id);
    if (!value)
      continue;

    uint32_t copy_size = std::min<uint32_t>(
        property.size, static_cast<uint32_t>(value->data.size()));
    if (copy_size == 0)
      continue;
    CopyBytes(push_data, property.offset, copy_size, value->data.data());
  }
}
} // namespace leisure
