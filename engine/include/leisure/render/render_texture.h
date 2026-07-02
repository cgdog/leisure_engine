#pragma once

#include <cstdint>

#include "leisure/rhi/rhi_texture.h"

namespace leisure {

struct RenderTextureDesc {
    uint32_t width = 1;
    uint32_t height = 1;
    RHITextureFormat format = RHITextureFormat::R16G16B16A16_SFLOAT;
    bool sampled = true;
    RHISamplerFilter filter = RHISamplerFilter::Linear;
    RHISamplerAddressMode address_mode = RHISamplerAddressMode::ClampToEdge;
};

struct TextureInfo {
    uint32_t width = 0;
    uint32_t height = 0;
    RHITextureFormat format = RHITextureFormat::R8G8B8A8_UNORM;
    bool render_texture = false;
    bool depth = false;
};

struct TextureBindingInfo {
    IRHITexture* texture = nullptr;
    IRHISampler* sampler = nullptr;
    bool render_texture = false;
    bool depth = false;
};

}  // namespace leisure
