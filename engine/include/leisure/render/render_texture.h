#pragma once

#include <cstdint>

#include "leisure/rhi/rhi_constants.h"
#include "leisure/rhi/rhi_texture.h"

namespace leisure {

class IRHIDevice;

struct RenderTextureDesc {
    uint32_t width = 1;
    uint32_t height = 1;
    RHITextureFormat format = RHITextureFormat::R16G16B16A16_SFLOAT;
    bool sampled = true;
    RHISamplerFilter filter = RHISamplerFilter::Linear;
    RHISamplerAddressMode address_mode = RHISamplerAddressMode::ClampToEdge;
};

struct TextureSamplingRegion {
    uint32_t x = 0;
    uint32_t y = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t physical_width = 0;
    uint32_t physical_height = 0;
    float u_offset = 0.0f;
    float v_offset = 0.0f;
    float u_scale = 1.0f;
    float v_scale = 1.0f;
    bool subrect = false;
};

struct TextureInfo {
    uint32_t width = 0;
    uint32_t height = 0;
    RHITextureFormat format = RHITextureFormat::R8G8B8A8_UNORM;
    bool render_texture = false;
    bool depth = false;
    TextureSamplingRegion sampling_region;
};

struct TextureBindingInfo {
    IRHITexture* texture = nullptr;
    IRHISampler* sampler = nullptr;
    bool render_texture = false;
    bool depth = false;
    TextureSamplingRegion sampling_region;
};

struct RenderTextureFormatChoice {
    RHITextureFormat requested_format = RHITextureFormat::R16G16B16A16_SFLOAT;
    RHITextureFormat selected_format = RHITextureFormat::R16G16B16A16_SFLOAT;
    bool sampled = true;
    bool supported = false;
};

RenderTextureFormatChoice
ChooseRenderTextureFormat(const IRHIDevice* device,
                          const RenderTextureDesc& desc);

RHIFormat ToPipelineAttachmentFormat(RHITextureFormat format);

} // namespace leisure
