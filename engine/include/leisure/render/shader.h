#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "leisure/rhi/rhi_descriptor.h"

namespace leisure {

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
};

/** Legacy reflected sampled-texture binding. */
struct ShaderTextureBinding {
    std::string name;
    uint32_t binding = 0;
    uint32_t set = 0;
};

/** Reflected dimensionality of a sampled texture. */
enum class ShaderTextureDimension : uint8_t {
    Unknown,
    Texture2D,
    TextureCube,
};

/** Reflected descriptor-set binding used to build material layouts. */
struct ShaderDescriptorBinding {
    std::string name;
    uint32_t binding = 0;
    uint32_t set = 0;
    RHIDescriptorType descriptor_type = RHIDescriptorType::CombinedImageSampler;
    ShaderTextureDimension texture_dimension =
        ShaderTextureDimension::Unknown;
    uint32_t descriptor_count = 1;
    uint32_t stage_flags = 0;
};

/** Complete reflection output for one shader entry point. */
struct ShaderLayout {
    /** Reflected push-constant properties. */
    std::vector<ShaderProperty> push_constant_properties;
    /** Legacy sampled-texture binding list. */
    std::vector<ShaderTextureBinding> texture_bindings;
    /** All reflected descriptor bindings. */
    std::vector<ShaderDescriptorBinding> descriptor_bindings;
    /** Push-constant block size and stage visibility. */
    uint32_t push_constant_size = 0;
    uint32_t push_constant_stage_flags = 0;
    uint32_t vertex_push_constant_binding = 0;
    uint32_t fragment_push_constant_binding = 0;
    uint32_t compute_push_constant_binding = 0;
};

} // namespace leisure
