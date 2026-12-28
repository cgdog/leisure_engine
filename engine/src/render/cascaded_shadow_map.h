#pragma once

#include "leisure/render/cascaded_shadow_config.h"
#include "leisure/render/handles.h"

#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include <leisure/math/math.h>

namespace leisure {

class IRHICommandBuffer;
class IRHIDevice;
class IRHISampler;
class IRHITexture;
class IRenderer;
class ShaderParameterBlock;
class RenderGraph;
struct RenderFrameData;

/** Internal renderer resource owned and driven by Engine. */
class CascadedShadowMap {
public:
  CascadedShadowMap() = default;
  ~CascadedShadowMap();

  bool Initialize(IRHIDevice *device, IRenderer *renderer,
                  const std::string &depth_vertex_shader,
                  const CascadedShadowConfig &config = {},
                  uint32_t frames_in_flight = 3,
                  const std::string &instanced_depth_vertex_shader = {},
                  const std::string &masked_depth_vertex_shader = {},
                  const std::string &masked_instanced_depth_vertex_shader = {},
                  const std::string &masked_depth_fragment_shader = {});
  bool InitializeDisabled(IRHIDevice *device, IRenderer *renderer);
  bool HasCasterResources() const {
    return depth_pipeline_ != INVALID_TECHNIQUE;
  }
  void Cleanup();
  void Update(const Mat4 &view_matrix, float vertical_fov_radians,
              float aspect_ratio, float near_plane, float far_plane,
              const Vec3 &light_direction, uint32_t frame_index = 0);
  /** Selects a frame-safe data buffer and disables shadow sampling. */
  void UpdateDisabled(uint32_t frame_index = 0);
  bool Render(IRHICommandBuffer *command_buffer,
              const RenderFrameData &frame_data);
  bool AddRenderGraphPasses(RenderGraph &graph,
                            const RenderFrameData &frame_data);
  void AddInactiveDepthInitialization(RenderGraph &graph);
  void SetInactiveBindings(RenderFrameData &frame) const;
  void ApplyToParameters(ShaderParameterBlock *parameters) const;

  CascadedShadowConfig &GetConfig() { return config_; }
  const CascadedShadowConfig &GetConfig() const { return config_; }

private:
  bool InitializeBindings(IRHIDevice *device, IRenderer *renderer,
                          const CascadedShadowConfig &config,
                          uint32_t buffer_count);
  struct GPUData {
    Mat4 light_view_proj[kMaxShadowCascades]{};
    Mat4 view_matrix = Mat4(1.0f);
    Vec4 cascade_splits = Vec4(0.0f);
    Vec4 shadow_params = Vec4(0.0f);
    IVec4 shadow_options = IVec4(0);
  };
  static_assert(sizeof(GPUData) % 16 == 0,
                "Cascade-shadow upload data must stay 16-byte packed");

  void ReleaseGpuResources();
  void ResetState();

  IRHIDevice *device_ = nullptr;
  IRenderer *renderer_ = nullptr;
  CascadedShadowConfig config_;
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
  std::array<Mat4, kMaxShadowCascades> light_view_proj_{};
  std::array<float, kMaxShadowCascades> cascade_splits_{};
  bool depth_layers_initialized_ = false;
  GPUData gpu_data_;
};

} // namespace leisure
