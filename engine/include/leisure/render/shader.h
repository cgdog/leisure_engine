#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "leisure/rhi/rhi_descriptor.h"

namespace leisure {

/** Stable, backend-independent identifier for a shader parameter name. */
struct ParameterId {
  uint64_t value = 0;
  std::string_view debug_name;

  constexpr bool IsValid() const { return value != 0; }
  constexpr bool operator==(const ParameterId &other) const {
    return value == other.value;
  }

  static constexpr ParameterId FromName(std::string_view name) {
    uint64_t hash = 14695981039346656037ull;
    for (const char character : name) {
      hash ^= static_cast<uint8_t>(character);
      hash *= 1099511628211ull;
    }
    return {hash == 0 ? 1 : hash, {}};
  }

  /** Produces an ID at compile time for a source-level string literal. */
  template <size_t N>
  static consteval ParameterId Literal(const char (&name)[N]) {
    static_assert(N > 1, "Shader parameter names cannot be empty");
    ParameterId id = FromName(std::string_view(name, N - 1));
    id.debug_name = std::string_view(name, N - 1);
    return id;
  }
};

struct ParameterIdHash {
  size_t operator()(ParameterId id) const noexcept {
    return static_cast<size_t>(id.value);
  }
};

/** Reflected scalar, vector, or matrix shader-property type. */
enum class ShaderPropertyType : uint8_t {
  Float,
  Int,
  Vector2,
  Vector3,
  Vector4,
  Matrix4,
  Texture2D,
  TextureCube,
  Unknown
};

/** Reflected named property within a push-constant block. */
struct ShaderProperty {
  /** Source-level parameter name. */
  std::string name;
  /** Reflected value type. */
  ShaderPropertyType type = ShaderPropertyType::Unknown;
  /** Byte offset within the containing block. */
  uint32_t offset = 0;
  /** Byte size occupied by the property. */
  uint32_t size = 0;
  /** Precomputed runtime lookup key for name. */
  ParameterId id;
};

/** Reflected dimensionality of a sampled texture. */
enum class ShaderTextureDimension : uint8_t {
  Unknown,
  Texture2D,
  TextureCube,
  Texture2DArray,
};

/** Reflected descriptor-set binding used to build material layouts. */
struct ShaderDescriptorBinding {
  std::string name;
  uint32_t binding = 0;
  /** Native sampler register paired with a combined sampled texture. */
  uint32_t sampler_binding = UINT32_MAX;
  uint32_t set = 0;
  RHIDescriptorType descriptor_type = RHIDescriptorType::CombinedImageSampler;
  ShaderTextureDimension texture_dimension = ShaderTextureDimension::Unknown;
  uint32_t descriptor_count = 1;
  uint32_t stage_flags = 0;
  ParameterId id;
  bool unfilterable_float = false;
};

/** Complete reflection output for one shader entry point. */
struct ShaderLayout {
  /** Reflected push-constant properties. */
  std::vector<ShaderProperty> push_constant_properties;
  /** All reflected descriptor bindings. */
  std::vector<ShaderDescriptorBinding> descriptor_bindings;
  /** Push-constant block size and stage visibility. */
  uint32_t push_constant_size = 0;
  uint32_t push_constant_stage_flags = 0;
  uint32_t vertex_push_constant_binding = 0;
  uint32_t fragment_push_constant_binding = 0;
  uint32_t compute_push_constant_binding = 0;
  /** False for procedural vertices using only vertex/instance IDs. */
  bool uses_vertex_input = true;
};

} // namespace leisure
