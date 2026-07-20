#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <leisure/math/math.h>

#include "leisure/core/layer.h"
#include "leisure/render/handles.h"
#include "leisure/render/renderer.h"

namespace leisure {

class IRHICommandBuffer;
class IRHIDevice;
class IRHISampler;
class IRHITexture;
class IRenderer;
class ShaderParameterBlock;
class RenderGraph;
struct RenderFrameData;

/** Maximum depth-array layers supported by built-in local shadows. */
constexpr uint32_t kMaxLocalShadowLayers = 32;

/** Allocation, camera, bias, and layer-filter settings for local shadows. */
struct LocalShadowConfig {
  /** Enables local shadow rendering and sampling. */
  bool enabled = true;
  /** Width and height of each depth-array layer. */
  uint32_t resolution = 1024;
  /** Maximum active layers, capped by kMaxLocalShadowLayers. */
  uint32_t max_layers = kMaxLocalShadowLayers;
  /** Near plane used by generated local-light cameras. */
  float near_plane = 0.05f;
  /** Bias used when a light does not specify one. */
  float default_bias = 0.0015f;
  /** Scene layers eligible to cast local shadows. */
  LayerMask caster_layer_mask = kAllLayers;
};

/** Depth-array shadow renderer for point, spot, and area lights. */
class LocalShadowMap {
public:
  /** Creates an uninitialized local shadow map. */
  LocalShadowMap() = default;
  /** Releases owned GPU resources. */
  ~LocalShadowMap();

  /** Creates depth-array, shader, pipeline, and per-frame resources. */
  bool Initialize(IRHIDevice *device, IRenderer *renderer,
                  const std::string &depth_vertex_shader,
                  const LocalShadowConfig &config = {},
                  uint32_t frames_in_flight = 3,
                  const std::string &instanced_depth_vertex_shader = {},
                  const std::string &masked_depth_vertex_shader = {},
                  const std::string &masked_instanced_depth_vertex_shader = {},
                  const std::string &masked_depth_fragment_shader = {});
  /** Releases all renderer resources. */
  void Cleanup();

  /** Rebuilds local-light shadow views from frame data. */
  void Update(const RenderFrameData &frame_data, uint32_t frame_index = 0);
  /** Records local shadow depth rendering directly. */
  bool Render(IRHICommandBuffer *command_buffer,
              const RenderFrameData &frame_data);
  /** Adds local shadow depth passes to a RenderGraph. */
  bool AddRenderGraphPasses(RenderGraph &graph,
                            const RenderFrameData &frame_data);
  /** Binds local shadow texture and data to raw parameters. */
  void ApplyToParameters(ShaderParameterBlock *parameters) const;

  TextureHandle GetTextureHandle() const { return texture_handle_; }
  BufferHandle GetDataBufferHandle() const {
    return current_data_buffer_handle_;
  }
  /** Returns the number of layers populated by the latest Update. */
  uint32_t GetRenderedLayerCount() const { return rendered_layer_count_; }

  /** Returns mutable local-shadow settings. */
  LocalShadowConfig &GetConfig() { return config_; }
  /** Returns local-shadow settings. */
  const LocalShadowConfig &GetConfig() const { return config_; }

private:
  struct alignas(16) GPUData {
    Mat4 light_view_proj[kMaxLocalShadowLayers];
    Vec4 shadow_params[kMaxLocalShadowLayers];
    IVec4 options = IVec4(0);
  };

  bool AddShadowView(const Mat4 &light_view_proj, float far_plane, float bias);

  IRHIDevice *device_ = nullptr;
  IRenderer *renderer_ = nullptr;
  LocalShadowConfig config_;
  std::unique_ptr<IRHITexture> depth_texture_;
  std::unique_ptr<IRHISampler> depth_sampler_;
  ShaderModuleHandle depth_shader_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle instanced_depth_shader_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle masked_depth_shader_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle masked_instanced_depth_shader_ = INVALID_SHADER_MODULE;
  ShaderModuleHandle masked_depth_fragment_shader_ = INVALID_SHADER_MODULE;
  TechniqueHandle depth_pipeline_ = INVALID_TECHNIQUE;
  TechniqueHandle instanced_depth_pipeline_ = INVALID_TECHNIQUE;
  TechniqueHandle masked_depth_pipeline_ = INVALID_TECHNIQUE;
  TechniqueHandle masked_instanced_depth_pipeline_ = INVALID_TECHNIQUE;
  TextureHandle texture_handle_ = INVALID_TEXTURE;
  std::vector<BufferHandle> data_buffer_handles_;
  BufferHandle current_data_buffer_handle_ = INVALID_BUFFER;
  uint32_t rendered_layer_count_ = 0;
  std::vector<DrawCall> graph_shadow_draws_;
  std::vector<DrawCall> graph_empty_draws_;
  std::array<std::byte, 8> gpu_data_alignment_padding_{};
  // Keep the explicitly aligned GPU upload block last and make its required
  // cache-independent object-layout padding visible to warning-enabled builds.
  GPUData gpu_data_;
};

} // namespace leisure
