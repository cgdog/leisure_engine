#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "leisure/rhi/rhi_descriptor.h"

namespace leisure {

enum class ShaderPropertyType : uint8_t {
    Float,
    Int,
    Vector2,
    Vector3,
    Vector4,
    Matrix4,
    Unknown
};

struct ShaderProperty {
    std::string name;
    ShaderPropertyType type = ShaderPropertyType::Unknown;
    uint32_t offset = 0;
    uint32_t size = 0;
};

struct ShaderTextureBinding {
    std::string name;
    uint32_t binding = 0;
    uint32_t set = 0;
};

enum class ShaderTextureDimension : uint8_t {
    Unknown,
    Texture2D,
    TextureCube,
};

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

struct ShaderLayout {
    std::vector<ShaderProperty> push_constant_properties;
    std::vector<ShaderTextureBinding> texture_bindings;
    std::vector<ShaderDescriptorBinding> descriptor_bindings;
    uint32_t push_constant_size = 0;
    uint32_t push_constant_stage_flags = 0;
    uint32_t vertex_push_constant_binding = 0;
    uint32_t fragment_push_constant_binding = 0;
    uint32_t compute_push_constant_binding = 0;
};

} // namespace leisure
