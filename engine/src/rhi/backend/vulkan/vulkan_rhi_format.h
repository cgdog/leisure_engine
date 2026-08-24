#pragma once

#include "leisure/rhi/rhi_texture.h"

#include <vulkan/vulkan.h>

namespace leisure {

inline VkFormat ToVulkanFormat(RHIFormat format) {
    switch (format) {
        case RHIFormat::R8G8B8A8_UNORM:
            return VK_FORMAT_R8G8B8A8_UNORM;
        case RHIFormat::R8G8B8A8_SRGB:
            return VK_FORMAT_R8G8B8A8_SRGB;
        case RHIFormat::B8G8R8A8_UNORM:
            return VK_FORMAT_B8G8R8A8_UNORM;
        case RHIFormat::B8G8R8A8_SRGB:
            return VK_FORMAT_B8G8R8A8_SRGB;
        case RHIFormat::R8_UNORM:
            return VK_FORMAT_R8_UNORM;
        case RHIFormat::R16G16B16A16_SFLOAT:
            return VK_FORMAT_R16G16B16A16_SFLOAT;
        case RHIFormat::R16G16_SFLOAT:
            return VK_FORMAT_R16G16_SFLOAT;
        case RHIFormat::R32_SFLOAT:
            return VK_FORMAT_R32_SFLOAT;
        case RHIFormat::R32G32_SFLOAT:
            return VK_FORMAT_R32G32_SFLOAT;
        case RHIFormat::R32G32B32A32_SFLOAT:
            return VK_FORMAT_R32G32B32A32_SFLOAT;
        case RHIFormat::BC1_RGB_UNORM_BLOCK:
            return VK_FORMAT_BC1_RGB_UNORM_BLOCK;
        case RHIFormat::BC1_RGB_SRGB_BLOCK:
            return VK_FORMAT_BC1_RGB_SRGB_BLOCK;
        case RHIFormat::BC1_RGBA_UNORM_BLOCK:
            return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
        case RHIFormat::BC1_RGBA_SRGB_BLOCK:
            return VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
        case RHIFormat::BC2_UNORM_BLOCK:
            return VK_FORMAT_BC2_UNORM_BLOCK;
        case RHIFormat::BC2_SRGB_BLOCK:
            return VK_FORMAT_BC2_SRGB_BLOCK;
        case RHIFormat::BC3_UNORM_BLOCK:
            return VK_FORMAT_BC3_UNORM_BLOCK;
        case RHIFormat::BC3_SRGB_BLOCK:
            return VK_FORMAT_BC3_SRGB_BLOCK;
        case RHIFormat::BC4_UNORM_BLOCK:
            return VK_FORMAT_BC4_UNORM_BLOCK;
        case RHIFormat::BC5_UNORM_BLOCK:
            return VK_FORMAT_BC5_UNORM_BLOCK;
        case RHIFormat::BC6H_UFLOAT_BLOCK:
            return VK_FORMAT_BC6H_UFLOAT_BLOCK;
        case RHIFormat::BC6H_SFLOAT_BLOCK:
            return VK_FORMAT_BC6H_SFLOAT_BLOCK;
        case RHIFormat::BC7_UNORM_BLOCK:
            return VK_FORMAT_BC7_UNORM_BLOCK;
        case RHIFormat::BC7_SRGB_BLOCK:
            return VK_FORMAT_BC7_SRGB_BLOCK;
        case RHIFormat::ETC2_R8G8B8_UNORM_BLOCK:
            return VK_FORMAT_ETC2_R8G8B8_UNORM_BLOCK;
        case RHIFormat::ETC2_R8G8B8_SRGB_BLOCK:
            return VK_FORMAT_ETC2_R8G8B8_SRGB_BLOCK;
        case RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK:
            return VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK;
        case RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK:
            return VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK;
        case RHIFormat::ASTC_4x4_UNORM_BLOCK:
            return VK_FORMAT_ASTC_4x4_UNORM_BLOCK;
        case RHIFormat::ASTC_4x4_SRGB_BLOCK:
            return VK_FORMAT_ASTC_4x4_SRGB_BLOCK;
        case RHIFormat::D32_SFLOAT:
            return VK_FORMAT_D32_SFLOAT;
        default:
            return VK_FORMAT_UNDEFINED;
    }
}

inline bool FromVulkanFormat(VkFormat format, RHIFormat* out) {
    if (!out) {
        return false;
    }

    switch (format) {
        case VK_FORMAT_R8G8B8A8_UNORM:
            *out = RHIFormat::R8G8B8A8_UNORM;
            return true;
        case VK_FORMAT_R8G8B8A8_SRGB:
            *out = RHIFormat::R8G8B8A8_SRGB;
            return true;
        case VK_FORMAT_B8G8R8A8_UNORM:
            *out = RHIFormat::B8G8R8A8_UNORM;
            return true;
        case VK_FORMAT_B8G8R8A8_SRGB:
            *out = RHIFormat::B8G8R8A8_SRGB;
            return true;
        case VK_FORMAT_R8_UNORM:
            *out = RHIFormat::R8_UNORM;
            return true;
        case VK_FORMAT_R16G16B16A16_SFLOAT:
            *out = RHIFormat::R16G16B16A16_SFLOAT;
            return true;
        case VK_FORMAT_R16G16_SFLOAT:
            *out = RHIFormat::R16G16_SFLOAT;
            return true;
        case VK_FORMAT_R32_SFLOAT:
            *out = RHIFormat::R32_SFLOAT;
            return true;
        case VK_FORMAT_R32G32_SFLOAT:
            *out = RHIFormat::R32G32_SFLOAT;
            return true;
        case VK_FORMAT_R32G32B32A32_SFLOAT:
            *out = RHIFormat::R32G32B32A32_SFLOAT;
            return true;
        case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
            *out = RHIFormat::BC1_RGB_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
            *out = RHIFormat::BC1_RGB_SRGB_BLOCK;
            return true;
        case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
            *out = RHIFormat::BC1_RGBA_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
            *out = RHIFormat::BC1_RGBA_SRGB_BLOCK;
            return true;
        case VK_FORMAT_BC2_UNORM_BLOCK:
            *out = RHIFormat::BC2_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC2_SRGB_BLOCK:
            *out = RHIFormat::BC2_SRGB_BLOCK;
            return true;
        case VK_FORMAT_BC3_UNORM_BLOCK:
            *out = RHIFormat::BC3_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC3_SRGB_BLOCK:
            *out = RHIFormat::BC3_SRGB_BLOCK;
            return true;
        case VK_FORMAT_BC4_UNORM_BLOCK:
            *out = RHIFormat::BC4_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC5_UNORM_BLOCK:
            *out = RHIFormat::BC5_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC6H_UFLOAT_BLOCK:
            *out = RHIFormat::BC6H_UFLOAT_BLOCK;
            return true;
        case VK_FORMAT_BC6H_SFLOAT_BLOCK:
            *out = RHIFormat::BC6H_SFLOAT_BLOCK;
            return true;
        case VK_FORMAT_BC7_UNORM_BLOCK:
            *out = RHIFormat::BC7_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC7_SRGB_BLOCK:
            *out = RHIFormat::BC7_SRGB_BLOCK;
            return true;
        case VK_FORMAT_ETC2_R8G8B8_UNORM_BLOCK:
            *out = RHIFormat::ETC2_R8G8B8_UNORM_BLOCK;
            return true;
        case VK_FORMAT_ETC2_R8G8B8_SRGB_BLOCK:
            *out = RHIFormat::ETC2_R8G8B8_SRGB_BLOCK;
            return true;
        case VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK:
            *out = RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK;
            return true;
        case VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK:
            *out = RHIFormat::ETC2_R8G8B8A8_SRGB_BLOCK;
            return true;
        case VK_FORMAT_ASTC_4x4_UNORM_BLOCK:
            *out = RHIFormat::ASTC_4x4_UNORM_BLOCK;
            return true;
        case VK_FORMAT_ASTC_4x4_SRGB_BLOCK:
            *out = RHIFormat::ASTC_4x4_SRGB_BLOCK;
            return true;
        case VK_FORMAT_D32_SFLOAT:
            *out = RHIFormat::D32_SFLOAT;
            return true;
        default:
            return false;
    }
}

}  // namespace leisure
