#pragma once

#include <cstddef>
#include <cstdint>

#include "leisure/render/renderer.h"

namespace leisure::render_detail {

enum class TransientTextureReuseDecision {
  ReuseExact,
  ReuseOversized,
  RejectViewMismatch,
  RejectSampledOversizedRequiresView,
  RejectOversizedReuseDisabled,
  RejectTooSmall,
  RejectWasteTooLarge,
};

inline bool SameRenderTextureDesc(const RenderTextureDesc &a,
                                  const RenderTextureDesc &b) {
  return a.width == b.width && a.height == b.height &&
         a.mip_levels == b.mip_levels && a.array_layers == b.array_layers &&
         a.format == b.format && a.sampled == b.sampled &&
         a.filter == b.filter && a.address_mode == b.address_mode &&
         a.optimized_clear_value == b.optimized_clear_value;
}

inline bool SameRenderTextureViewDesc(const RenderTextureDesc &a,
                                      const RenderTextureDesc &b) {
  return a.format == b.format && a.sampled == b.sampled &&
         a.mip_levels == b.mip_levels && a.array_layers == b.array_layers &&
         a.filter == b.filter && a.address_mode == b.address_mode &&
         a.optimized_clear_value == b.optimized_clear_value;
}

inline TransientTextureReuseDecision EvaluateTransientTextureReuse(
    const RenderTextureDesc &cached, const RenderTextureDesc &requested,
    const RenderGraphTransientPoolPolicy &policy = {}) {
  if (SameRenderTextureDesc(cached, requested)) {
    return TransientTextureReuseDecision::ReuseExact;
  }
  if (!SameRenderTextureViewDesc(cached, requested)) {
    return TransientTextureReuseDecision::RejectViewMismatch;
  }
  if (cached.width < requested.width || cached.height < requested.height) {
    return TransientTextureReuseDecision::RejectTooSmall;
  }
  if (cached.sampled || requested.sampled) {
    return TransientTextureReuseDecision::RejectSampledOversizedRequiresView;
  }
  if (!policy.enable_oversized_texture_reuse) {
    return TransientTextureReuseDecision::RejectOversizedReuseDisabled;
  }

  const size_t cached_pixels =
      static_cast<size_t>(cached.width) * cached.height;
  const size_t requested_pixels =
      static_cast<size_t>(requested.width) * requested.height;
  const size_t waste_pixels = cached_pixels - requested_pixels;
  if (waste_pixels > policy.max_texture_reuse_waste_pixels) {
    return TransientTextureReuseDecision::RejectWasteTooLarge;
  }
  return TransientTextureReuseDecision::ReuseOversized;
}

inline bool
CanReuseTransientTexture(const RenderTextureDesc &cached,
                         const RenderTextureDesc &requested,
                         const RenderGraphTransientPoolPolicy &policy = {},
                         bool *oversized_reuse = nullptr) {
  if (oversized_reuse) {
    *oversized_reuse = false;
  }
  const TransientTextureReuseDecision decision =
      EvaluateTransientTextureReuse(cached, requested, policy);
  if (decision == TransientTextureReuseDecision::ReuseExact) {
    return true;
  }
  if (decision == TransientTextureReuseDecision::ReuseOversized) {
    if (oversized_reuse) {
      *oversized_reuse = true;
    }
    return true;
  }
  return false;
}

inline bool ResolveTextureLogicalExtent(bool render_texture,
                                        const RenderTextureDesc &render_desc,
                                        uint32_t physical_width,
                                        uint32_t physical_height,
                                        uint32_t *width, uint32_t *height) {
  if (!width || !height) {
    return false;
  }
  if (!render_texture) {
    *width = physical_width;
    *height = physical_height;
    return true;
  }
  if (render_desc.width == 0 || render_desc.height == 0 ||
      render_desc.width > physical_width ||
      render_desc.height > physical_height) {
    return false;
  }

  *width = render_desc.width;
  *height = render_desc.height;
  return true;
}

inline bool ResolveTextureSamplingRegion(bool render_texture,
                                         const RenderTextureDesc &render_desc,
                                         uint32_t physical_width,
                                         uint32_t physical_height,
                                         TextureSamplingRegion *region) {
  if (!region || physical_width == 0 || physical_height == 0) {
    return false;
  }

  uint32_t logical_width = 0;
  uint32_t logical_height = 0;
  if (!ResolveTextureLogicalExtent(render_texture, render_desc, physical_width,
                                   physical_height, &logical_width,
                                   &logical_height)) {
    return false;
  }

  TextureSamplingRegion resolved;
  resolved.width = logical_width;
  resolved.height = logical_height;
  resolved.physical_width = physical_width;
  resolved.physical_height = physical_height;
  resolved.u_scale =
      static_cast<float>(logical_width) / static_cast<float>(physical_width);
  resolved.v_scale =
      static_cast<float>(logical_height) / static_cast<float>(physical_height);
  resolved.subrect =
      logical_width != physical_width || logical_height != physical_height;
  *region = resolved;
  return true;
}

inline bool
CanReuseTransientBuffer(const RenderGraphBufferDesc &cached,
                        const RenderGraphBufferDesc &requested,
                        const RenderGraphTransientPoolPolicy &policy,
                        bool *oversized_reuse = nullptr) {
  if (oversized_reuse) {
    *oversized_reuse = false;
  }
  if (cached.usage != requested.usage ||
      cached.structure_stride != requested.structure_stride ||
      cached.memory_class != requested.memory_class ||
      cached.size < requested.size) {
    return false;
  }
  if (cached.size == requested.size) {
    return true;
  }

  const size_t waste_bytes = cached.size - requested.size;
  if (waste_bytes > policy.max_buffer_reuse_waste_bytes) {
    return false;
  }
  if (oversized_reuse) {
    *oversized_reuse = true;
  }
  return true;
}

} // namespace leisure::render_detail
