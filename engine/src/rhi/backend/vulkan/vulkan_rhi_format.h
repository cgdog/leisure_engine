#pragma once

#include "leisure/rhi/rhi_texture.h"

#include <vulkan/vulkan.h>

namespace leisure {

inline VkFormat ToVulkanFormat(RHITextureFormat format) {
    switch (format) {
        case RHITextureFormat::R8G8B8A8_UNORM:
            return VK_FORMAT_R8G8B8A8_UNORM;
        case RHITextureFormat::R8G8B8A8_SRGB:
            return VK_FORMAT_R8G8B8A8_SRGB;
        case RHITextureFormat::B8G8R8A8_UNORM:
            return VK_FORMAT_B8G8R8A8_UNORM;
        case RHITextureFormat::B8G8R8A8_SRGB:
            return VK_FORMAT_B8G8R8A8_SRGB;
        case RHITextureFormat::R8_UNORM:
            return VK_FORMAT_R8_UNORM;
        case RHITextureFormat::R16G16B16A16_SFLOAT:
            return VK_FORMAT_R16G16B16A16_SFLOAT;
        case RHITextureFormat::R16G16_SFLOAT:
            return VK_FORMAT_R16G16_SFLOAT;
        case RHITextureFormat::R32G32B32A32_SFLOAT:
            return VK_FORMAT_R32G32B32A32_SFLOAT;
        case RHITextureFormat::BC1_RGB_UNORM_BLOCK:
            return VK_FORMAT_BC1_RGB_UNORM_BLOCK;
        case RHITextureFormat::BC1_RGB_SRGB_BLOCK:
            return VK_FORMAT_BC1_RGB_SRGB_BLOCK;
        case RHITextureFormat::BC1_RGBA_UNORM_BLOCK:
            return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
        case RHITextureFormat::BC1_RGBA_SRGB_BLOCK:
            return VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
        case RHITextureFormat::BC2_UNORM_BLOCK:
            return VK_FORMAT_BC2_UNORM_BLOCK;
        case RHITextureFormat::BC2_SRGB_BLOCK:
            return VK_FORMAT_BC2_SRGB_BLOCK;
        case RHITextureFormat::BC3_UNORM_BLOCK:
            return VK_FORMAT_BC3_UNORM_BLOCK;
        case RHITextureFormat::BC3_SRGB_BLOCK:
            return VK_FORMAT_BC3_SRGB_BLOCK;
        case RHITextureFormat::BC4_UNORM_BLOCK:
            return VK_FORMAT_BC4_UNORM_BLOCK;
        case RHITextureFormat::BC5_UNORM_BLOCK:
            return VK_FORMAT_BC5_UNORM_BLOCK;
        case RHITextureFormat::BC6H_UFLOAT_BLOCK:
            return VK_FORMAT_BC6H_UFLOAT_BLOCK;
        case RHITextureFormat::BC6H_SFLOAT_BLOCK:
            return VK_FORMAT_BC6H_SFLOAT_BLOCK;
        case RHITextureFormat::BC7_UNORM_BLOCK:
            return VK_FORMAT_BC7_UNORM_BLOCK;
        case RHITextureFormat::BC7_SRGB_BLOCK:
            return VK_FORMAT_BC7_SRGB_BLOCK;
        case RHITextureFormat::ETC2_R8G8B8_UNORM_BLOCK:
            return VK_FORMAT_ETC2_R8G8B8_UNORM_BLOCK;
        case RHITextureFormat::ETC2_R8G8B8_SRGB_BLOCK:
            return VK_FORMAT_ETC2_R8G8B8_SRGB_BLOCK;
        case RHITextureFormat::ETC2_R8G8B8A8_UNORM_BLOCK:
            return VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK;
        case RHITextureFormat::ETC2_R8G8B8A8_SRGB_BLOCK:
            return VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK;
        case RHITextureFormat::ASTC_4x4_UNORM_BLOCK:
            return VK_FORMAT_ASTC_4x4_UNORM_BLOCK;
        case RHITextureFormat::ASTC_4x4_SRGB_BLOCK:
            return VK_FORMAT_ASTC_4x4_SRGB_BLOCK;
        case RHITextureFormat::D32_SFLOAT:
            return VK_FORMAT_D32_SFLOAT;
        default:
            return VK_FORMAT_UNDEFINED;
    }
}

inline bool FromVulkanFormat(VkFormat format, RHITextureFormat* out) {
    if (!out) {
        return false;
    }

    switch (format) {
        case VK_FORMAT_R8G8B8A8_UNORM:
            *out = RHITextureFormat::R8G8B8A8_UNORM;
            return true;
        case VK_FORMAT_R8G8B8A8_SRGB:
            *out = RHITextureFormat::R8G8B8A8_SRGB;
            return true;
        case VK_FORMAT_B8G8R8A8_UNORM:
            *out = RHITextureFormat::B8G8R8A8_UNORM;
            return true;
        case VK_FORMAT_B8G8R8A8_SRGB:
            *out = RHITextureFormat::B8G8R8A8_SRGB;
            return true;
        case VK_FORMAT_R8_UNORM:
            *out = RHITextureFormat::R8_UNORM;
            return true;
        case VK_FORMAT_R16G16B16A16_SFLOAT:
            *out = RHITextureFormat::R16G16B16A16_SFLOAT;
            return true;
        case VK_FORMAT_R16G16_SFLOAT:
            *out = RHITextureFormat::R16G16_SFLOAT;
            return true;
        case VK_FORMAT_R32G32B32A32_SFLOAT:
            *out = RHITextureFormat::R32G32B32A32_SFLOAT;
            return true;
        case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
            *out = RHITextureFormat::BC1_RGB_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
            *out = RHITextureFormat::BC1_RGB_SRGB_BLOCK;
            return true;
        case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
            *out = RHITextureFormat::BC1_RGBA_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
            *out = RHITextureFormat::BC1_RGBA_SRGB_BLOCK;
            return true;
        case VK_FORMAT_BC2_UNORM_BLOCK:
            *out = RHITextureFormat::BC2_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC2_SRGB_BLOCK:
            *out = RHITextureFormat::BC2_SRGB_BLOCK;
            return true;
        case VK_FORMAT_BC3_UNORM_BLOCK:
            *out = RHITextureFormat::BC3_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC3_SRGB_BLOCK:
            *out = RHITextureFormat::BC3_SRGB_BLOCK;
            return true;
        case VK_FORMAT_BC4_UNORM_BLOCK:
            *out = RHITextureFormat::BC4_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC5_UNORM_BLOCK:
            *out = RHITextureFormat::BC5_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC6H_UFLOAT_BLOCK:
            *out = RHITextureFormat::BC6H_UFLOAT_BLOCK;
            return true;
        case VK_FORMAT_BC6H_SFLOAT_BLOCK:
            *out = RHITextureFormat::BC6H_SFLOAT_BLOCK;
            return true;
        case VK_FORMAT_BC7_UNORM_BLOCK:
            *out = RHITextureFormat::BC7_UNORM_BLOCK;
            return true;
        case VK_FORMAT_BC7_SRGB_BLOCK:
            *out = RHITextureFormat::BC7_SRGB_BLOCK;
            return true;
        case VK_FORMAT_ETC2_R8G8B8_UNORM_BLOCK:
            *out = RHITextureFormat::ETC2_R8G8B8_UNORM_BLOCK;
            return true;
        case VK_FORMAT_ETC2_R8G8B8_SRGB_BLOCK:
            *out = RHITextureFormat::ETC2_R8G8B8_SRGB_BLOCK;
            return true;
        case VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK:
            *out = RHITextureFormat::ETC2_R8G8B8A8_UNORM_BLOCK;
            return true;
        case VK_FORMAT_ETC2_R8G8B8A8_SRGB_BLOCK:
            *out = RHITextureFormat::ETC2_R8G8B8A8_SRGB_BLOCK;
            return true;
        case VK_FORMAT_ASTC_4x4_UNORM_BLOCK:
            *out = RHITextureFormat::ASTC_4x4_UNORM_BLOCK;
            return true;
        case VK_FORMAT_ASTC_4x4_SRGB_BLOCK:
            *out = RHITextureFormat::ASTC_4x4_SRGB_BLOCK;
            return true;
        case VK_FORMAT_D32_SFLOAT:
            *out = RHITextureFormat::D32_SFLOAT;
            return true;
        default:
            return false;
    }
}

}  // namespace leisure
