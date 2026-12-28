#include "cascaded_shadow_map.h"

#include "leisure/core/material.h"
#include "leisure/render/frame_data.h"
#include "leisure/render/material.h"
#include "leisure/render/render_graph.h"
#include "leisure/render/renderer.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_texture.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include <leisure/core/logger.h>
#include <leisure/math/math.h>

namespace leisure {
namespace {

std::array<Vec3, 8> FrustumCorners(const Mat4 &view, float fov, float aspect,
                                   float near_plane, float far_plane) {
  const Mat4 projection = PerspectiveRH_ZO(fov, aspect, near_plane, far_plane);
  const Mat4 inverse_view_projection = Inverse(projection * view);

  std::array<Vec3, 8> corners{};
  size_t index = 0;
  for (uint32_t z = 0; z < 2; ++z) {
    for (uint32_t y = 0; y < 2; ++y) {
      for (uint32_t x = 0; x < 2; ++x) {
        Vec4 corner = inverse_view_projection *
                      Vec4(x == 0 ? -1.0f : 1.0f, y == 0 ? -1.0f : 1.0f,
                           static_cast<float>(z), 1.0f);
        corners[index++] = Vec3(corner) / corner.w;
      }
    }
  }
  return corners;
}

Mat4 FitDirectionalLight(const std::array<Vec3, 8> &corners,
                         const Vec3 &light_direction, uint32_t resolution,
                         float depth_padding) {
  Vec3 center(0.0f);
  for (const Vec3 &corner : corners)
    center += corner;
  center /= static_cast<float>(corners.size());

  float radius = 0.0f;
  for (const Vec3 &corner : corners) {
    radius = std::max(radius, Length(corner - center));
  }
  radius = std::ceil(radius * 16.0f) / 16.0f;

  const Vec3 light_dir = Normalize(light_direction);
  const Vec3 up = std::abs(Dot(light_dir, Vec3(0, 1, 0))) > 0.95f
                      ? Vec3(0, 0, 1)
                      : Vec3(0, 1, 0);
  const Vec3 eye = center + light_dir * (radius + depth_padding);
  const Mat4 light_view = LookAtRH(eye, center, up);

  Vec3 center_light = Vec3(light_view * Vec4(center, 1.0f));
  const float texel_size =
      (2.0f * radius) / static_cast<float>(std::max(1u, resolution));
  center_light.x = std::floor(center_light.x / texel_size) * texel_size;
  center_light.y = std::floor(center_light.y / texel_size) * texel_size;

  float min_z = std::numeric_limits<float>::max();
  float max_z = std::numeric_limits<float>::lowest();
  for (const Vec3 &corner : corners) {
    const float z = (light_view * Vec4(corner, 1.0f)).z;
    min_z = std::min(min_z, z);
    max_z = std::max(max_z, z);
  }

  const float near_distance = std::max(0.01f, -max_z - depth_padding);
  const float far_distance =
      std::max(near_distance + 0.1f, -min_z + depth_padding);
  const Mat4 light_projection = OrthoRH_ZO(
      center_light.x - radius, center_light.x + radius, center_light.y - radius,
      center_light.y + radius, near_distance, far_distance);
  return light_projection * light_view;
}

} // namespace

CascadedShadowMap::~CascadedShadowMap() { Cleanup(); }

bool CascadedShadowMap::InitializeDisabled(IRHIDevice *device,
                                           IRenderer *renderer) {
  CascadedShadowConfig neutral;
  neutral.resolution = 1;
  return InitializeBindings(device, renderer, neutral, 1);
}

bool CascadedShadowMap::InitializeBindings(IRHIDevice *device,
                                           IRenderer *renderer,
                                           const CascadedShadowConfig &config,
                                           uint32_t buffer_count) {
  Cleanup();
  if (!device || !renderer)
    return false;
  device_ = device;
  renderer_ = renderer;
  config_ = config;
  gpu_data_.shadow_params.z = static_cast<float>(config_.resolution);
  config_.cascade_count =
      std::clamp(config_.cascade_count, 1u, kMaxShadowCascades);

  depth_texture_ = CreateRHITextureArray(
      device_, config_.resolution, config_.resolution, kMaxShadowCascades,
      RHIFormat::D32_SFLOAT,
      RHITextureUsage::DepthAttachment | RHITextureUsage::Sampled);
  RHISamplerDesc sampler_desc;
  sampler_desc.min_filter = RHISamplerFilter::Nearest;
  sampler_desc.mag_filter = RHISamplerFilter::Nearest;
  sampler_desc.address_mode_u = RHISamplerAddressMode::ClampToEdge;
  sampler_desc.address_mode_v = RHISamplerAddressMode::ClampToEdge;
  sampler_desc.address_mode_w = RHISamplerAddressMode::ClampToEdge;
  depth_sampler_ = CreateRHISampler(device_, sampler_desc);
  if (!depth_texture_ || !depth_sampler_) {
    LOG_ERROR("Failed to create cascaded shadow depth resources");
    Cleanup();
    return false;
  }

  texture_handle_ =
      renderer_->RegisterBorrowedTexture(depth_texture_.get(),
                                         depth_sampler_.get());
  data_buffer_handles_.resize(std::max(1u, buffer_count), INVALID_BUFFER);
  for (BufferHandle &handle : data_buffer_handles_) {
    handle = renderer_->CreateBuffer({
        .size = sizeof(GPUData),
        .usage = RHIBufferUsage::Uniform,
        .memory_class = RHIMemoryClass::CpuToGpu,
        .initial_data = &gpu_data_,
        .debug_name = "Cascaded shadow parameters",
    });
  }
  current_data_buffer_handle_ = data_buffer_handles_.front();
  const bool all_data_buffers_valid =
      std::all_of(data_buffer_handles_.begin(), data_buffer_handles_.end(),
                  [](BufferHandle handle) { return handle != INVALID_BUFFER; });
  if (texture_handle_ == INVALID_TEXTURE || !all_data_buffers_valid) {
    Cleanup();
    return false;
  }
  return true;
}

bool CascadedShadowMap::Initialize(
    IRHIDevice *device, IRenderer *renderer,
    const std::string &depth_vertex_shader, const CascadedShadowConfig &config,
    uint32_t frames_in_flight, const std::string &instanced_depth_vertex_shader,
    const std::string &masked_depth_vertex_shader,
    const std::string &masked_instanced_depth_vertex_shader,
    const std::string &masked_depth_fragment_shader) {
  if (!InitializeBindings(device, renderer, config, frames_in_flight))
    return false;

  depth_shader_ = renderer_->LoadShaderModule(depth_vertex_shader, "main");

  GraphicsPipelineDesc pipeline_desc;
  pipeline_desc.vertex_shader = depth_shader_;
  pipeline_desc.fragment_shader = INVALID_SHADER_MODULE;
  pipeline_desc.color_attachment_count = 0;
  pipeline_desc.color_write_mask = 0;
  pipeline_desc.depth_attachment_format = RHIFormat::D32_SFLOAT;
  pipeline_desc.cull_mode = CullMode::Front;
  pipeline_desc.depth_test_enable = true;
  pipeline_desc.depth_write_enable = true;
  pipeline_desc.depth_compare_op = DepthCompareOp::LessOrEqual;
  depth_pipeline_ = renderer_->CreateGraphicsTechnique(pipeline_desc);
  if (!instanced_depth_vertex_shader.empty()) {
    instanced_depth_shader_ =
        renderer_->LoadShaderModule(instanced_depth_vertex_shader, "main");
    GraphicsPipelineDesc instanced_pipeline_desc = pipeline_desc;
    instanced_pipeline_desc.vertex_shader = instanced_depth_shader_;
    instanced_depth_pipeline_ =
        renderer_->CreateGraphicsTechnique(instanced_pipeline_desc);
  }
  const bool wants_masked_depth = !masked_depth_vertex_shader.empty() &&
                                  !masked_depth_fragment_shader.empty();
  if (wants_masked_depth) {
    masked_depth_shader_ =
        renderer_->LoadShaderModule(masked_depth_vertex_shader, "main");
    masked_depth_fragment_shader_ =
        renderer_->LoadShaderModule(masked_depth_fragment_shader, "main");
    GraphicsPipelineDesc masked_pipeline_desc = pipeline_desc;
    masked_pipeline_desc.vertex_shader = masked_depth_shader_;
    masked_pipeline_desc.fragment_shader = masked_depth_fragment_shader_;
    // Foliage cards are conventionally double-sided. The alpha mask, rather
    // than back-face culling, defines their shadow silhouette.
    masked_pipeline_desc.cull_mode = CullMode::None;
    masked_depth_pipeline_ =
        renderer_->CreateGraphicsTechnique(masked_pipeline_desc);

    if (!masked_instanced_depth_vertex_shader.empty()) {
      masked_instanced_depth_shader_ = renderer_->LoadShaderModule(
          masked_instanced_depth_vertex_shader, "main");
      GraphicsPipelineDesc masked_instanced_pipeline_desc =
          masked_pipeline_desc;
      masked_instanced_pipeline_desc.vertex_shader =
          masked_instanced_depth_shader_;
      masked_instanced_depth_pipeline_ = renderer_->CreateGraphicsTechnique(
          masked_instanced_pipeline_desc);
    }
  }

  if (depth_shader_ == INVALID_SHADER_MODULE ||
      depth_pipeline_ == INVALID_TECHNIQUE ||
      (!instanced_depth_vertex_shader.empty() &&
       (instanced_depth_shader_ == INVALID_SHADER_MODULE ||
        instanced_depth_pipeline_ == INVALID_TECHNIQUE)) ||
      (wants_masked_depth &&
       (masked_depth_shader_ == INVALID_SHADER_MODULE ||
        masked_depth_fragment_shader_ == INVALID_SHADER_MODULE ||
        masked_depth_pipeline_ == INVALID_TECHNIQUE)) ||
      (!masked_instanced_depth_vertex_shader.empty() &&
       (masked_instanced_depth_shader_ == INVALID_SHADER_MODULE ||
        masked_instanced_depth_pipeline_ == INVALID_TECHNIQUE))) {
    LOG_ERROR("Failed to initialize cascaded shadow map");
    Cleanup();
    return false;
  }
  return true;
}

void CascadedShadowMap::ReleaseGpuResources() {
  if (!renderer_) {
    return;
  }
  if (masked_instanced_depth_pipeline_ != INVALID_TECHNIQUE) {
    renderer_->DestroyTechnique(masked_instanced_depth_pipeline_);
  }
  if (masked_depth_pipeline_ != INVALID_TECHNIQUE) {
    renderer_->DestroyTechnique(masked_depth_pipeline_);
  }
  if (masked_depth_fragment_shader_ != INVALID_SHADER_MODULE) {
    renderer_->DestroyShaderModule(masked_depth_fragment_shader_);
  }
  if (masked_instanced_depth_shader_ != INVALID_SHADER_MODULE) {
    renderer_->DestroyShaderModule(masked_instanced_depth_shader_);
  }
  if (masked_depth_shader_ != INVALID_SHADER_MODULE) {
    renderer_->DestroyShaderModule(masked_depth_shader_);
  }
  if (instanced_depth_pipeline_ != INVALID_TECHNIQUE) {
    renderer_->DestroyTechnique(instanced_depth_pipeline_);
  }
  if (instanced_depth_shader_ != INVALID_SHADER_MODULE) {
    renderer_->DestroyShaderModule(instanced_depth_shader_);
  }
  if (depth_pipeline_ != INVALID_TECHNIQUE) {
    renderer_->DestroyTechnique(depth_pipeline_);
  }
  if (depth_shader_ != INVALID_SHADER_MODULE) {
    renderer_->DestroyShaderModule(depth_shader_);
  }
  if (texture_handle_ != INVALID_TEXTURE) {
    renderer_->DestroyTexture(texture_handle_);
  }
  for (BufferHandle handle : data_buffer_handles_) {
    if (handle != INVALID_BUFFER)
      renderer_->DestroyBuffer(handle);
  }
}

void CascadedShadowMap::ResetState() {
  depth_pipeline_ = INVALID_TECHNIQUE;
  instanced_depth_pipeline_ = INVALID_TECHNIQUE;
  masked_depth_pipeline_ = INVALID_TECHNIQUE;
  masked_instanced_depth_pipeline_ = INVALID_TECHNIQUE;
  depth_shader_ = INVALID_SHADER_MODULE;
  instanced_depth_shader_ = INVALID_SHADER_MODULE;
  masked_depth_shader_ = INVALID_SHADER_MODULE;
  masked_instanced_depth_shader_ = INVALID_SHADER_MODULE;
  masked_depth_fragment_shader_ = INVALID_SHADER_MODULE;
  texture_handle_ = INVALID_TEXTURE;
  data_buffer_handles_.clear();
  current_data_buffer_handle_ = INVALID_BUFFER;
  depth_sampler_.reset();
  depth_texture_.reset();
  depth_layers_initialized_ = false;
  gpu_data_ = GPUData{};
  renderer_ = nullptr;
  device_ = nullptr;
}

void CascadedShadowMap::Cleanup() {
  ReleaseGpuResources();
  ResetState();
}

void CascadedShadowMap::Update(const Mat4 &view_matrix,
                               float vertical_fov_radians, float aspect_ratio,
                               float near_plane, float far_plane,
                               const Vec3 &light_direction,
                               uint32_t frame_index) {
  if (!renderer_ || data_buffer_handles_.empty())
    return;
  current_data_buffer_handle_ =
      data_buffer_handles_[frame_index % data_buffer_handles_.size()];

  const uint32_t cascade_count =
      std::clamp(config_.cascade_count, 1u, kMaxShadowCascades);
  const float shadow_far =
      std::max(near_plane + 0.01f, std::min(far_plane, config_.max_distance));

  float previous_split = near_plane;
  for (uint32_t cascade = 0; cascade < cascade_count; ++cascade) {
    const float ratio =
        static_cast<float>(cascade + 1) / static_cast<float>(cascade_count);
    const float logarithmic =
        near_plane * std::pow(shadow_far / near_plane, ratio);
    const float uniform = near_plane + (shadow_far - near_plane) * ratio;
    const float split =
        Mix(uniform, logarithmic, std::clamp(config_.split_lambda, 0.0f, 1.0f));

    cascade_splits_[cascade] = split;
    const auto corners = FrustumCorners(view_matrix, vertical_fov_radians,
                                        aspect_ratio, previous_split, split);
    light_view_proj_[cascade] =
        FitDirectionalLight(corners, light_direction, config_.resolution,
                            std::max(0.0f, config_.depth_padding));
    previous_split = split;
  }

  for (uint32_t cascade = cascade_count; cascade < kMaxShadowCascades;
       ++cascade) {
    cascade_splits_[cascade] = shadow_far;
    light_view_proj_[cascade] = Mat4(1.0f);
  }

  for (uint32_t i = 0; i < kMaxShadowCascades; ++i) {
    gpu_data_.light_view_proj[i] = light_view_proj_[i];
    gpu_data_.cascade_splits[i] = cascade_splits_[i];
  }
  gpu_data_.view_matrix = view_matrix;
  gpu_data_.shadow_params = Vec4(config_.bias, config_.normal_bias,
                                 static_cast<float>(config_.resolution), 1.0f);
  gpu_data_.shadow_options = IVec4(static_cast<int32_t>(cascade_count),
                                   config_.visualize_cascades ? 1 : 0, 1, 0);
  renderer_->UpdateBuffer(current_data_buffer_handle_, &gpu_data_,
                          sizeof(gpu_data_));
}

void CascadedShadowMap::UpdateDisabled(uint32_t frame_index) {
  if (!HasCasterResources() || !renderer_ || data_buffer_handles_.empty())
    return;
  current_data_buffer_handle_ =
      data_buffer_handles_[frame_index % data_buffer_handles_.size()];
  gpu_data_.shadow_params.w = 0.0f;
  gpu_data_.shadow_options = IVec4(0);
  renderer_->UpdateBuffer(current_data_buffer_handle_, &gpu_data_,
                          sizeof(gpu_data_));
}

bool CascadedShadowMap::Render(IRHICommandBuffer *command_buffer,
                               const RenderFrameData &frame_data) {
  if (!renderer_ || !depth_texture_ || depth_pipeline_ == INVALID_TECHNIQUE) {
    return false;
  }

  const uint32_t cascade_count =
      std::clamp(config_.cascade_count, 1u, kMaxShadowCascades);
  const uint32_t render_count =
      depth_layers_initialized_ ? cascade_count : kMaxShadowCascades;
  const bool has_instanced_pipeline =
      instanced_depth_pipeline_ != INVALID_TECHNIQUE;
  for (uint32_t cascade = 0; cascade < render_count; ++cascade) {
    PassParameters parameters;
    parameters.SetMatrix4(leisure::ParameterId::Literal("lightViewProjMatrix"),
                          light_view_proj_[cascade]);
    DepthRenderPassDesc desc;
    desc.technique = depth_pipeline_;
    desc.instanced_technique =
        has_instanced_pipeline ? instanced_depth_pipeline_ : INVALID_TECHNIQUE;
    desc.masked_technique = masked_depth_pipeline_;
    desc.masked_instanced_technique = masked_instanced_depth_pipeline_;
    desc.depth_texture = depth_texture_.get();
    desc.layer = cascade;
    desc.width = config_.resolution;
    desc.height = config_.resolution;
    desc.draws = &frame_data.draws;
    desc.frustum_culling = config_.enable_caster_culling;
    desc.culling_view_projection = light_view_proj_[cascade];
    desc.pass_parameters = parameters;
    if (!renderer_->RenderDepthPass(command_buffer, desc)) {
      return false;
    }
  }
  depth_layers_initialized_ = true;
  return true;
}

void CascadedShadowMap::AddInactiveDepthInitialization(RenderGraph &graph) {
  if (depth_layers_initialized_)
    return;
  graph.AddPass(
      "Initialize inactive directional shadow layers",
      [this](RenderGraphPassBuilder &builder) {
        builder.WriteDepth(texture_handle_,
                           RenderGraphAttachmentOps::ClearDepthStore(1.0f));
        builder.SetSideEffect();
      },
      [this](const RenderGraphContext &context) {
        for (uint32_t layer = 0; layer < kMaxShadowCascades; ++layer) {
          if (!context.command_buffer->BeginDepthRendering(
                  depth_texture_.get(), layer, config_.resolution,
                  config_.resolution, 1.0f) ||
              !context.command_buffer->EndDepthRendering(depth_texture_.get(),
                                                         layer)) {
            return false;
          }
        }
        depth_layers_initialized_ = true;
        return true;
      });
}

bool CascadedShadowMap::AddRenderGraphPasses(
    RenderGraph &graph, const RenderFrameData &frame_data) {
  if (!renderer_ || !depth_texture_ || depth_pipeline_ == INVALID_TECHNIQUE) {
    return false;
  }

  const uint32_t cascade_count =
      std::clamp(config_.cascade_count, 1u, kMaxShadowCascades);
  const uint32_t render_count =
      depth_layers_initialized_ ? cascade_count : kMaxShadowCascades;
  const bool has_instanced_pipeline =
      instanced_depth_pipeline_ != INVALID_TECHNIQUE;
  for (uint32_t cascade = 0; cascade < render_count; ++cascade) {
    graph.AddPass(
        "Directional Shadow Cascade " + std::to_string(cascade),
        [this](RenderGraphPassBuilder &builder) {
          builder.WriteDepth(texture_handle_,
                             RenderGraphAttachmentOps::ClearDepthStore(1.0f));
        },
        [this, cascade, render_count, &frame_data,
         has_instanced_pipeline](const RenderGraphContext &context) {
          PassParameters parameters;
          parameters.SetMatrix4(
              leisure::ParameterId::Literal("lightViewProjMatrix"),
              light_view_proj_[cascade]);
          DepthRenderPassDesc desc;
          desc.technique = depth_pipeline_;
          desc.instanced_technique = has_instanced_pipeline
                                         ? instanced_depth_pipeline_
                                         : INVALID_TECHNIQUE;
          desc.masked_technique = masked_depth_pipeline_;
          desc.masked_instanced_technique =
              masked_instanced_depth_pipeline_;
          desc.depth_texture = depth_texture_.get();
          desc.layer = cascade;
          desc.width = config_.resolution;
          desc.height = config_.resolution;
          desc.draws = &frame_data.draws;
          desc.frustum_culling = config_.enable_caster_culling;
          desc.culling_view_projection = light_view_proj_[cascade];
          desc.pass_parameters = parameters;
          desc.depth_attachment_ops = context.GetAttachmentOps(
              RenderGraphResource::Texture(texture_handle_),
              RenderGraphTextureAccess::DepthWrite,
              RenderGraphAttachmentOps::ClearDepthStore(1.0f));
          if (!renderer_->RenderDepthPass(context.command_buffer, desc)) {
            return false;
          }
          if (cascade + 1 == render_count) {
            depth_layers_initialized_ = true;
          }
          return true;
        });
  }
  return true;
}

void CascadedShadowMap::SetInactiveBindings(RenderFrameData &frame) const {
  frame.inactive_directional_shadow_map = texture_handle_;
  frame.inactive_directional_shadow_data = current_data_buffer_handle_;
}

void CascadedShadowMap::ApplyToParameters(
    ShaderParameterBlock *material) const {
  if (!material)
    return;
  material->SetTexture(leisure::ParameterId::Literal("gShadowMap"),
                       texture_handle_);
  material->SetBuffer(leisure::ParameterId::Literal("gShadowData"),
                      current_data_buffer_handle_);
}

} // namespace leisure
