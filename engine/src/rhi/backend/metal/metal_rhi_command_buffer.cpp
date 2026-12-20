#include "metal_rhi_backend.h"
#include "metal_rhi_utils.h"

#include <algorithm>
#include <vector>

namespace leisure {

MetalRHICommandBuffer::MetalRHICommandBuffer(
    MetalRHIDevice *device, const RHICommandBufferDesc &desc)
    : device_(device), desc_(desc) {}

MetalRHICommandBuffer::~MetalRHICommandBuffer() {
  Reset();
  DrainAutoreleasePool();
}

bool MetalRHICommandBuffer::Begin(
    const RHICommandBufferBeginInfo &begin_info) {
  if (recording_) {
    return false;
  }
  if (desc_.level == RHICommandBufferLevel::Secondary) {
    auto *primary = AsMetal<MetalRHICommandBuffer>(begin_info.primary);
    if (!primary || primary == this ||
        primary->GetLevel() != RHICommandBufferLevel::Primary ||
        primary->device_ != device_ || !primary->recording_) {
      return false;
    }
    render_encoder_ = primary->CreateSecondaryRenderEncoder(this);
    if (!render_encoder_) {
      return false;
    }
    primary_owner_ = primary;
    current_pipeline_ = nullptr;
    index_buffer_ = nullptr;
    index_buffer_offset_ = 0;
    recording_ = true;
    return true;
  }

  if (begin_info.primary || !device_ || !device_->NativeQueue()) {
    return false;
  }
  DrainAutoreleasePool();
  autorelease_pool_ = NS::AutoreleasePool::alloc()->init();
  command_buffer_.reset(device_->NativeQueue()->commandBuffer());
  if (!command_buffer_) {
    return false;
  }
  command_buffer_->retain();
  should_present_current_drawable_ = false;
  active_secondaries_.clear();
  executed_secondary_count_ = 0;
  recording_ = true;
  return true;
}

bool MetalRHICommandBuffer::End() {
  if (!recording_) {
    return false;
  }
  if (desc_.level == RHICommandBufferLevel::Secondary) {
    if (!render_encoder_) {
      return false;
    }
    render_encoder_->endEncoding();
    render_encoder_ = nullptr;
    recording_ = false;
    return true;
  }
  if (parallel_render_encoder_ &&
      executed_secondary_count_ != active_secondaries_.size()) {
    return false;
  }
  EndCurrentEncoder();
  if (should_present_current_drawable_ && device_->CurrentDrawable() &&
      command_buffer_) {
    command_buffer_->presentDrawable(device_->CurrentDrawable());
  }
  recording_ = false;
  // Autorelease pools are thread-local and must be drained in stack order;
  // multiple command buffers may be recorded before any of them are submitted.
  DrainAutoreleasePool();
  return command_buffer_.get() != nullptr;
}

bool MetalRHICommandBuffer::Clear(const float clear_color[4]) {
  if (desc_.level != RHICommandBufferLevel::Primary) {
    return false;
  }
  MTL::Texture *texture = device_ ? device_->CurrentDrawableTexture() : nullptr;
  if (!texture) {
    return false;
  }
  return BeginNativeRendering(
             texture, texture, static_cast<uint32_t>(texture->width()),
             static_cast<uint32_t>(texture->height()), clear_color) &&
         EndNativeRendering(texture);
}

bool MetalRHICommandBuffer::BeginDebugLabel(std::string_view) { return true; }

bool MetalRHICommandBuffer::EndDebugLabel() { return true; }

bool MetalRHICommandBuffer::BeginNativeRendering(void *image_view, void *,
                                                 uint32_t width,
                                                 uint32_t height,
                                                 const float clear_color[4],
                                                 RHIRenderingContents contents) {
  return BeginNativeRendering(image_view, nullptr, width, height,
                              ColorOpsFromClear(clear_color),
                              RHIAttachmentOps::ClearDepthStore(1.0f),
                              contents);
}

bool MetalRHICommandBuffer::BeginNativeRendering(
    void *image_view, void *, uint32_t width, uint32_t height,
    const RHIAttachmentOps &color_ops, const RHIAttachmentOps &depth_ops,
    RHIRenderingContents contents) {
  std::vector<MTL::Texture *> colors = {TextureFromImageView(image_view)};
  return BeginRenderPassWithTextures(
      colors, TextureFromImageView(depth_image_view_), width, height, color_ops,
      depth_ops, false, contents);
}

bool MetalRHICommandBuffer::EndNativeRendering(void *image) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  if (parallel_render_encoder_ &&
      executed_secondary_count_ != active_secondaries_.size()) {
    return false;
  }
  EndCurrentEncoder();
  if (device_ && image == device_->CurrentDrawableTexture()) {
    should_present_current_drawable_ = true;
  }
  return true;
}

bool MetalRHICommandBuffer::BeginSwapchainRendering(IRHISwapchain *swapchain,
                                                    uint32_t image_index,
                                                    const float clear_color[4],
                                                    bool use_depth_attachment,
                                                    RHIRenderingContents contents) {
  return BeginSwapchainRendering(
      swapchain, image_index, ColorOpsFromClear(clear_color),
      use_depth_attachment, RHIAttachmentOps::ClearDepthStore(1.0f), contents);
}

bool MetalRHICommandBuffer::BeginSwapchainRendering(
    IRHISwapchain *swapchain, uint32_t image_index,
    const RHIAttachmentOps &color_ops, bool use_depth_attachment,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  auto *metal_swapchain = AsMetal<MetalRHISwapchain>(swapchain);
  if (!metal_swapchain || !metal_swapchain->IsValid()) {
    return false;
  }
  SetSwapchainDepthAttachment(swapchain, use_depth_attachment);
  return BeginNativeRendering(metal_swapchain->NativeImageView(image_index),
                              metal_swapchain->NativeImage(image_index),
                              swapchain->GetWidth(), swapchain->GetHeight(),
                              color_ops, depth_ops, contents);
}

bool MetalRHICommandBuffer::EndSwapchainRendering(IRHISwapchain *swapchain,
                                                  uint32_t image_index) {
  auto *metal_swapchain = AsMetal<MetalRHISwapchain>(swapchain);
  if (!metal_swapchain || !metal_swapchain->IsValid()) {
    return false;
  }
  return EndNativeRendering(metal_swapchain->NativeImage(image_index));
}

bool MetalRHICommandBuffer::ExecuteSecondaryCommandBuffers(
    const std::vector<IRHICommandBuffer *> &command_buffers) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !parallel_render_encoder_ || command_buffers.empty() ||
      executed_secondary_count_ + command_buffers.size() >
          active_secondaries_.size()) {
    return false;
  }
  for (size_t index = 0; index < command_buffers.size(); ++index) {
    auto *secondary =
        AsMetal<MetalRHICommandBuffer>(command_buffers[index]);
    if (!secondary || secondary->device_ != device_ ||
        secondary->GetLevel() != RHICommandBufferLevel::Secondary ||
        secondary->primary_owner_ != this || secondary->recording_ ||
        active_secondaries_[executed_secondary_count_ + index] != secondary) {
      return false;
    }
  }
  // Metal executes child render encoders in creation order when the parallel
  // encoder ends; this call advances the backend-neutral ordered-execution
  // contract after validating every child has finished recording.
  executed_secondary_count_ += command_buffers.size();
  return true;
}

bool MetalRHICommandBuffer::BindNativePipeline(
    void *pipeline, RHIPipelineBindPoint bind_point) {
  current_pipeline_ = static_cast<MetalRHIPipeline *>(pipeline);
  if (!current_pipeline_) {
    return false;
  }
  if (bind_point == RHIPipelineBindPoint::Compute) {
    if (desc_.level != RHICommandBufferLevel::Primary || !command_buffer_) {
      return false;
    }
    EndCurrentEncoder();
    compute_encoder_ = command_buffer_->computeCommandEncoder();
    if (!compute_encoder_ || !current_pipeline_->NativeComputePipeline()) {
      return false;
    }
    compute_encoder_->setComputePipelineState(
        current_pipeline_->NativeComputePipeline());
    return true;
  }
  if (!render_encoder_ || !current_pipeline_->NativeRenderPipeline()) {
    return false;
  }
  render_encoder_->setRenderPipelineState(
      current_pipeline_->NativeRenderPipeline());
  render_encoder_->setDepthStencilState(
      current_pipeline_->NativeDepthStencilState());
  render_encoder_->setCullMode(current_pipeline_->CullMode());
  render_encoder_->setFrontFacingWinding(
      current_pipeline_->FrontFacingWinding());
  return true;
}

bool MetalRHICommandBuffer::BindPipeline(IRHIPipeline *pipeline) {
  auto *metal_pipeline = AsMetal<MetalRHIPipeline>(pipeline);
  if (!metal_pipeline) {
    return false;
  }
  return BindNativePipeline(metal_pipeline->NativePipelineHandle(),
                            metal_pipeline->GetBindPoint());
}

bool MetalRHICommandBuffer::BindVertexBuffer(uint32_t binding,
                                             IRHIBuffer *buffer,
                                             uint64_t offset) {
  if (!render_encoder_) {
    return false;
  }
  auto *metal_buffer = AsMetalBuffer(buffer);
  if (!metal_buffer || !metal_buffer->NativeBuffer()) {
    return false;
  }
  render_encoder_->setVertexBuffer(metal_buffer->NativeBuffer(), offset,
                                   kMetalVertexBufferSlotBase + binding);
  return true;
}

bool MetalRHICommandBuffer::BindIndexBuffer(IRHIBuffer *buffer,
                                            uint64_t offset) {
  index_buffer_ = AsMetalBuffer(buffer);
  index_buffer_offset_ = offset;
  return index_buffer_ != nullptr;
}

bool MetalRHICommandBuffer::SetViewport(float x, float y, float width,
                                        float height, float min_depth,
                                        float max_depth) {
  if (!render_encoder_) {
    return false;
  }
  MTL::Viewport viewport{
      .originX = x,
      .originY = y,
      .width = width,
      .height = height,
      .znear = min_depth,
      .zfar = max_depth,
  };
  render_encoder_->setViewport(viewport);
  return true;
}

bool MetalRHICommandBuffer::SetScissor(int32_t x, int32_t y, uint32_t width,
                                       uint32_t height) {
  if (!render_encoder_) {
    return false;
  }
  MTL::ScissorRect rect{
      .x = static_cast<NS::UInteger>(std::max(0, x)),
      .y = static_cast<NS::UInteger>(std::max(0, y)),
      .width = width,
      .height = height,
  };
  render_encoder_->setScissorRect(rect);
  return true;
}

bool MetalRHICommandBuffer::PushNativeConstants(uint32_t stage_flags,
                                                uint32_t offset, uint32_t size,
                                                const void *data) {
  if (!data || offset != 0 || size == 0) {
    return false;
  }
  if (render_encoder_) {
    if (stage_flags & ShaderStage::Vertex) {
      const uint32_t binding =
          current_pipeline_ ? current_pipeline_->VertexPushConstantBinding()
                            : 0;
      render_encoder_->setVertexBytes(data, size, binding);
    }
    if (stage_flags & ShaderStage::Fragment) {
      const uint32_t binding =
          current_pipeline_ ? current_pipeline_->FragmentPushConstantBinding()
                            : 0;
      render_encoder_->setFragmentBytes(data, size, binding);
    }
  } else if (compute_encoder_) {
    const uint32_t binding =
        current_pipeline_ ? current_pipeline_->ComputePushConstantBinding() : 0;
    compute_encoder_->setBytes(data, size, binding);
  }
  return true;
}

bool MetalRHICommandBuffer::SetTransientShaderData(
    IRHIPipeline *pipeline, uint32_t stage_flags, uint32_t offset,
    uint32_t size, const void *data) {
  if (!pipeline) {
    return false;
  }
  return PushNativeConstants(stage_flags, offset, size, data);
}

bool MetalRHICommandBuffer::Draw(uint32_t vertex_count, uint32_t instance_count,
                                 uint32_t first_vertex,
                                 uint32_t first_instance) {
  if (!render_encoder_ || !current_pipeline_) {
    return false;
  }
  render_encoder_->drawPrimitives(current_pipeline_->PrimitiveType(),
                                  first_vertex, vertex_count, instance_count,
                                  first_instance);
  return true;
}

bool MetalRHICommandBuffer::DrawIndexed(uint32_t index_count,
                                        uint32_t instance_count,
                                        uint32_t first_index,
                                        int32_t vertex_offset,
                                        uint32_t first_instance) {
  if (!render_encoder_ || !current_pipeline_ || !index_buffer_ ||
      !index_buffer_->NativeBuffer()) {
    return false;
  }
  const uint64_t offset = index_buffer_offset_ +
                          static_cast<uint64_t>(first_index) * sizeof(uint32_t);
  render_encoder_->drawIndexedPrimitives(
      current_pipeline_->PrimitiveType(), index_count, MTL::IndexTypeUInt32,
      index_buffer_->NativeBuffer(), offset, instance_count, vertex_offset,
      first_instance);
  return true;
}

bool MetalRHICommandBuffer::BindBindGroup(IRHIPipeline *pipeline,
                                          IRHIBindGroup *bind_group, uint32_t) {
  auto *metal_bind_group = AsMetal<MetalRHIBindGroup>(bind_group);
  if (!pipeline || !metal_bind_group || !metal_bind_group->IsValid()) {
    return false;
  }
  ApplyDescriptorSet(metal_bind_group->NativeDescriptorSet(),
                     pipeline->GetBindPoint());
  return true;
}

bool MetalRHICommandBuffer::Dispatch(uint32_t group_count_x,
                                     uint32_t group_count_y,
                                     uint32_t group_count_z) {
  if (desc_.level != RHICommandBufferLevel::Primary || !compute_encoder_) {
    return false;
  }
  compute_encoder_->dispatchThreadgroups(
      MTL::Size::Make(group_count_x, group_count_y, group_count_z),
      MTL::Size::Make(8, 8, 1));
  return true;
}

bool MetalRHICommandBuffer::ComputeMemoryBarrier() {
  if (desc_.level != RHICommandBufferLevel::Primary) {
    return false;
  }
  if (compute_encoder_) {
    compute_encoder_->memoryBarrier(MTL::BarrierScopeBuffers |
                                    MTL::BarrierScopeTextures);
  }
  return true;
}

bool MetalRHICommandBuffer::ResourceBarrier(
    const std::vector<RHITextureBarrier> &texture_barriers,
    const std::vector<RHIBufferBarrier> &buffer_barriers,
    const std::vector<RHIBackbufferBarrier> &backbuffer_barriers) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  if (compute_encoder_ &&
      (!texture_barriers.empty() || !buffer_barriers.empty() ||
       !backbuffer_barriers.empty())) {
    compute_encoder_->memoryBarrier(MTL::BarrierScopeBuffers |
                                    MTL::BarrierScopeTextures);
  }
  for (const RHITextureBarrier &barrier : texture_barriers) {
    if (!barrier.texture) {
      return false;
    }
    if (barrier.base_layer >= barrier.texture->GetLayerCount()) {
      return false;
    }
    const uint32_t layer_count =
        barrier.layer_count == 0
            ? barrier.texture->GetLayerCount() - barrier.base_layer
            : barrier.layer_count;
    if (barrier.base_mip >= barrier.texture->GetMipLevels()) {
      return false;
    }
    const uint32_t mip_count =
        barrier.mip_count == 0
            ? barrier.texture->GetMipLevels() - barrier.base_mip
            : barrier.mip_count;
    if (barrier.base_layer + layer_count > barrier.texture->GetLayerCount() ||
        barrier.base_mip + mip_count > barrier.texture->GetMipLevels()) {
      return false;
    }
    for (uint32_t layer = barrier.base_layer;
         layer < barrier.base_layer + layer_count; ++layer) {
      for (uint32_t mip = barrier.base_mip; mip < barrier.base_mip + mip_count;
           ++mip) {
        barrier.texture->SetState(barrier.after_state, layer, mip);
      }
    }
  }
  for (const RHIBufferBarrier &barrier : buffer_barriers) {
    if (!barrier.buffer || !barrier.buffer->IsValid() ||
        barrier.offset >= barrier.buffer->GetSize()) {
      return false;
    }
    const size_t barrier_size = barrier.size == 0
                                    ? barrier.buffer->GetSize() - barrier.offset
                                    : barrier.size;
    if (barrier_size == 0 ||
        barrier_size > barrier.buffer->GetSize() - barrier.offset) {
      return false;
    }
  }
  for (const RHIBackbufferBarrier &barrier : backbuffer_barriers) {
    if (!barrier.swapchain ||
        barrier.image_index >= barrier.swapchain->GetImageCount()) {
      return false;
    }
  }
  return true;
}

bool MetalRHICommandBuffer::BeginDepthRendering(IRHITexture *texture,
                                                uint32_t layer, uint32_t width,
                                                uint32_t height,
                                                float clear_depth,
                                                RHIRenderingContents contents) {
  return BeginDepthRendering(texture, layer, width, height,
                             RHIAttachmentOps::ClearDepthStore(clear_depth),
                             contents);
}

bool MetalRHICommandBuffer::BeginDepthRendering(
    IRHITexture *texture, uint32_t layer, uint32_t width, uint32_t height,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  auto *metal_texture = AsMetalTexture(texture);
  if (!metal_texture) {
    return false;
  }
  auto *depth_texture = metal_texture->NativeLayerTexture(layer);
  return BeginRenderPassWithTextures({}, depth_texture, width, height,
                                     RHIAttachmentOps::DontCare(), depth_ops,
                                     true, contents);
}

bool MetalRHICommandBuffer::EndDepthRendering(IRHITexture *texture,
                                              uint32_t layer) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  if (parallel_render_encoder_ &&
      executed_secondary_count_ != active_secondaries_.size()) {
    return false;
  }
  EndCurrentEncoder();
  if (texture) {
    texture->SetState(RHITextureState::ShaderRead, layer);
  }
  return true;
}

bool MetalRHICommandBuffer::BeginTextureRendering(
    IRHITexture *color_texture, IRHITexture *depth_texture, uint32_t width,
    uint32_t height, const float clear_color[4], float clear_depth,
    RHIRenderingContents contents) {
  return BeginTextureRendering(color_texture, depth_texture, width, height,
                               ColorOpsFromClear(clear_color),
                               RHIAttachmentOps::ClearDepthStore(clear_depth),
                               contents);
}

bool MetalRHICommandBuffer::BeginTextureRendering(
    IRHITexture *color_texture, IRHITexture *depth_texture, uint32_t width,
    uint32_t height, const RHIAttachmentOps &color_ops,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  std::vector<IRHITexture *> color_textures;
  if (color_texture) {
    color_textures.push_back(color_texture);
  }
  return BeginTextureRendering(color_textures, depth_texture, width, height,
                               color_ops, depth_ops, contents);
}

bool MetalRHICommandBuffer::BeginTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture, uint32_t width, uint32_t height,
    const float clear_color[4], float clear_depth,
    RHIRenderingContents contents) {
  return BeginTextureRendering(color_textures, depth_texture, width, height,
                               ColorOpsFromClear(clear_color),
                               RHIAttachmentOps::ClearDepthStore(clear_depth),
                               contents);
}

bool MetalRHICommandBuffer::BeginTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture, uint32_t width, uint32_t height,
    const RHIAttachmentOps &color_ops, const RHIAttachmentOps &depth_ops,
    RHIRenderingContents contents) {
  std::vector<MTL::Texture *> metal_colors;
  metal_colors.reserve(color_textures.size());
  for (IRHITexture *texture : color_textures) {
    auto *metal_texture = AsMetalTexture(texture);
    if (metal_texture) {
      metal_colors.push_back(metal_texture->NativeTexture());
    }
  }
  MTL::Texture *metal_depth = nullptr;
  if (auto *depth = AsMetalTexture(depth_texture)) {
    metal_depth = depth->NativeTexture();
  }
  return BeginRenderPassWithTextures(metal_colors, metal_depth, width, height,
                                     color_ops, depth_ops,
                                     metal_colors.empty(), contents);
}

bool MetalRHICommandBuffer::EndTextureRendering(IRHITexture *color_texture,
                                                IRHITexture *depth_texture) {
  std::vector<IRHITexture *> colors;
  if (color_texture) {
    colors.push_back(color_texture);
  }
  return EndTextureRendering(colors, depth_texture);
}

bool MetalRHICommandBuffer::EndTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  if (parallel_render_encoder_ &&
      executed_secondary_count_ != active_secondaries_.size()) {
    return false;
  }
  EndCurrentEncoder();
  for (IRHITexture *texture : color_textures) {
    if (texture) {
      texture->SetState(RHITextureState::ShaderRead);
    }
  }
  if (depth_texture) {
    depth_texture->SetState(RHITextureState::ShaderRead);
  }
  return true;
}

void MetalRHICommandBuffer::SetNativeDepthAttachment(void *depth_image,
                                                     void *depth_image_view) {
  depth_image_ = depth_image;
  depth_image_view_ = depth_image_view;
}

void MetalRHICommandBuffer::SetSwapchainDepthAttachment(
    IRHISwapchain *swapchain, bool enabled) {
  if (desc_.level != RHICommandBufferLevel::Primary) {
    return;
  }
  auto *metal_swapchain = AsMetal<MetalRHISwapchain>(swapchain);
  SetNativeDepthAttachment(
      enabled && metal_swapchain ? metal_swapchain->NativeDepthImage()
                                 : nullptr,
      enabled && metal_swapchain ? metal_swapchain->NativeDepthImageView()
                                 : nullptr);
}

void MetalRHICommandBuffer::Reset() {
  EndCurrentEncoder();
  command_buffer_.reset();
  current_pipeline_ = nullptr;
  index_buffer_ = nullptr;
  index_buffer_offset_ = 0;
  should_present_current_drawable_ = false;
  primary_owner_ = nullptr;
  active_secondaries_.clear();
  executed_secondary_count_ = 0;
  recording_ = false;
  DrainAutoreleasePool();
}

void MetalRHICommandBuffer::DrainAutoreleasePool() {
  if (autorelease_pool_) {
    autorelease_pool_->drain();
    autorelease_pool_ = nullptr;
  }
}

bool MetalRHICommandBuffer::BeginRenderPassWithTextures(
    const std::vector<MTL::Texture *> &color_textures,
    MTL::Texture *depth_texture, uint32_t width, uint32_t height,
    const float clear_color[4], float clear_depth, bool depth_only,
    RHIRenderingContents contents) {
  return BeginRenderPassWithTextures(
      color_textures, depth_texture, width, height,
      ColorOpsFromClear(clear_color),
      RHIAttachmentOps::ClearDepthStore(clear_depth), depth_only, contents);
}

bool MetalRHICommandBuffer::BeginRenderPassWithTextures(
    const std::vector<MTL::Texture *> &color_textures,
    MTL::Texture *depth_texture, uint32_t width, uint32_t height,
    const RHIAttachmentOps &color_ops, const RHIAttachmentOps &depth_ops,
    bool depth_only, RHIRenderingContents contents) {
  // Metal's depth write permission is in the PSO; no separate read-only view.
  // Load/Store preserves the attachment while the Gaussian PSO disables writes.
  if (depth_ops.depth_read_only && (depth_ops.load_op != RHIAttachmentLoadOp::Load ||
      depth_ops.store_op != RHIAttachmentStoreOp::Store)) return false;
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !command_buffer_) {
    return false;
  }
  EndCurrentEncoder();
  MTL::RenderPassDescriptor *desc =
      MTL::RenderPassDescriptor::renderPassDescriptor();
  if (!desc) {
    return false;
  }
  for (size_t i = 0; i < color_textures.size(); ++i) {
    if (!color_textures[i]) {
      continue;
    }
    auto *attachment = desc->colorAttachments()->object(i);
    attachment->setTexture(color_textures[i]);
    attachment->setLoadAction(ToMetalLoadAction(color_ops.load_op));
    attachment->setStoreAction(ToMetalStoreAction(color_ops.store_op));
    if (color_ops.load_op == RHIAttachmentLoadOp::Clear) {
      attachment->setClearColor(MTL::ClearColor::Make(
          color_ops.clear_value.color[0], color_ops.clear_value.color[1],
          color_ops.clear_value.color[2], color_ops.clear_value.color[3]));
    }
  }
  if (depth_texture) {
    auto *attachment = desc->depthAttachment();
    attachment->setTexture(depth_texture);
    attachment->setLoadAction(ToMetalLoadAction(depth_ops.load_op));
    attachment->setStoreAction(ToMetalStoreAction(depth_ops.store_op));
    attachment->setClearDepth(depth_ops.clear_value.depth);
  }
  active_secondaries_.clear();
  executed_secondary_count_ = 0;
  if (contents == RHIRenderingContents::SecondaryCommandBuffers) {
    parallel_render_encoder_ =
        command_buffer_->parallelRenderCommandEncoder(desc);
    if (!parallel_render_encoder_) {
      return false;
    }
  } else {
    render_encoder_ = command_buffer_->renderCommandEncoder(desc);
    if (!render_encoder_) {
      return false;
    }
    SetViewport(0.0f, 0.0f, static_cast<float>(width),
                static_cast<float>(height), 0.0f, 1.0f);
    SetScissor(0, 0, width, height);
  }
  (void)depth_only;
  return true;
}

MTL::RenderCommandEncoder *MetalRHICommandBuffer::CreateSecondaryRenderEncoder(
    MetalRHICommandBuffer *secondary) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !parallel_render_encoder_ || !secondary) {
    return nullptr;
  }
  MTL::RenderCommandEncoder *encoder =
      parallel_render_encoder_->renderCommandEncoder();
  if (encoder) {
    active_secondaries_.push_back(secondary);
  }
  return encoder;
}

void MetalRHICommandBuffer::EndCurrentEncoder() {
  if (render_encoder_) {
    render_encoder_->endEncoding();
    render_encoder_ = nullptr;
  }
  if (compute_encoder_) {
    compute_encoder_->endEncoding();
    compute_encoder_ = nullptr;
  }
  if (blit_encoder_) {
    blit_encoder_->endEncoding();
    blit_encoder_ = nullptr;
  }
  if (parallel_render_encoder_) {
    parallel_render_encoder_->endEncoding();
    parallel_render_encoder_ = nullptr;
  }
}

void MetalRHICommandBuffer::ApplyDescriptorSet(
    MetalDescriptorSet *set, RHIPipelineBindPoint bind_point) {
  if (!set) {
    return;
  }
  for (const auto &[key, resource] : set->resources()) {
    (void)key;
    const uint32_t native_binding = resource.binding;
    if (resource.type == RHIDescriptorType::CombinedImageSampler) {
      auto *texture = AsMetalTexture(resource.texture);
      auto *sampler = AsMetalSampler(resource.sampler);
      if (bind_point == RHIPipelineBindPoint::Graphics && render_encoder_) {
        render_encoder_->setVertexTexture(
            texture ? texture->NativeTexture() : nullptr, native_binding);
        render_encoder_->setFragmentTexture(
            texture ? texture->NativeTexture() : nullptr, native_binding);
        render_encoder_->setVertexSamplerState(
            sampler ? sampler->NativeSampler() : nullptr, native_binding);
        render_encoder_->setFragmentSamplerState(
            sampler ? sampler->NativeSampler() : nullptr, native_binding);
      } else if (bind_point == RHIPipelineBindPoint::Compute &&
                 compute_encoder_) {
        compute_encoder_->setTexture(
            texture ? texture->NativeTexture() : nullptr, native_binding);
        compute_encoder_->setSamplerState(
            sampler ? sampler->NativeSampler() : nullptr, native_binding);
      }
    } else {
      auto *buffer = AsMetalBuffer(resource.buffer);
      if (bind_point == RHIPipelineBindPoint::Graphics && render_encoder_) {
        render_encoder_->setVertexBuffer(buffer ? buffer->NativeBuffer()
                                                : nullptr,
                                         resource.offset, native_binding);
        render_encoder_->setFragmentBuffer(buffer ? buffer->NativeBuffer()
                                                  : nullptr,
                                           resource.offset, native_binding);
      } else if (bind_point == RHIPipelineBindPoint::Compute &&
                 compute_encoder_) {
        compute_encoder_->setBuffer(buffer ? buffer->NativeBuffer() : nullptr,
                                    resource.offset, native_binding);
      }
    }
  }
}

} // namespace leisure
