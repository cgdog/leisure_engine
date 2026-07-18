#pragma once

#include <cstdint>

#include "leisure/rhi/rhi_constants.h"
#include "leisure/rhi/rhi_texture.h"

namespace leisure {

class IRHIDevice;

/** Dimensions, format, and sampling behavior for a render texture. */
struct RenderTextureDesc {
  /** Physical width and height in texels. */
  uint32_t width = 1;
  uint32_t height = 1;
  /** Allocated mip levels and array layers. */
  uint32_t mip_levels = 1;
  uint32_t array_layers = 1;
  /** Storage/attachment pixel format. */
  RHIFormat format = RHIFormat::R16G16B16A16_SFLOAT;
  /** Whether shaders may sample the resulting texture. */
  bool sampled = true;
  /** Minification and magnification filter. */
  RHISamplerFilter filter = RHISamplerFilter::Linear;
  /** Address mode used on all sampler axes. */
  RHISamplerAddressMode address_mode = RHISamplerAddressMode::ClampToEdge;
  /** Backend optimization hint. This does not cause an attachment clear. */
  std::optional<RHITextureOptimizedClearValue> optimized_clear_value;
};

/** Logical sample rectangle within a physical texture allocation. */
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

/** Public dimensions, format, and sampling metadata for a texture. */
struct TextureInfo {
  uint32_t width = 0;
  uint32_t height = 0;
  RHIFormat format = RHIFormat::R8G8B8A8_UNORM;
  bool render_texture = false;
  bool depth = false;
  TextureSamplingRegion sampling_region;
};

/** Backend texture/sampler objects and sampling metadata for binding. */
struct TextureBindingInfo {
  IRHITexture *texture = nullptr;
  IRHISampler *sampler = nullptr;
  bool render_texture = false;
  bool depth = false;
  TextureSamplingRegion sampling_region;
};

/** Result of resolving a requested render-texture format. */
struct RenderTextureFormatChoice {
  RHIFormat requested_format = RHIFormat::R16G16B16A16_SFLOAT;
  RHIFormat selected_format = RHIFormat::R16G16B16A16_SFLOAT;
  bool sampled = true;
  bool supported = false;
};

/** Chooses a device-supported render texture format for desc. */
RenderTextureFormatChoice
ChooseRenderTextureFormat(const IRHIDevice *device,
                          const RenderTextureDesc &desc);

/** Maps an RHI texture format to its pipeline attachment format. */
RHIFormat ToPipelineAttachmentFormat(RHIFormat format);

} // namespace leisure
