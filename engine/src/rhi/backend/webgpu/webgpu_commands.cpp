#include "webgpu_commands.h"

#include <algorithm>
#include <cstring>

#include "webgpu_interop.h"

namespace leisure::webgpu {
namespace {

RHIAttachmentOps ColorOps(const float* color) {
  return color ? RHIAttachmentOps::ClearColorStore(color[0], color[1], color[2],
                                                   color[3])
               : RHIAttachmentOps::LoadStore();
}

wgpu::LoadOp Load(const RHIAttachmentOps& ops) {
  return ops.load_op == RHIAttachmentLoadOp::Load ? wgpu::LoadOp::Load
                                                  : wgpu::LoadOp::Clear;
}

wgpu::StoreOp Store(const RHIAttachmentOps& ops) {
  return ops.store_op == RHIAttachmentStoreOp::Store ? wgpu::StoreOp::Store
                                                     : wgpu::StoreOp::Discard;
}
}  // namespace

RHICommandBufferLevel Commands::GetLevel() const {
  return RHICommandBufferLevel::Primary;
}

bool Commands::ExecuteSecondaryCommandBuffers(
    const std::vector<IRHICommandBuffer*>&) {
  return false;
}

void Commands::Reset() {
  pass = nullptr;
  compute_ = nullptr;
  encoder_ = nullptr;
  result = nullptr;
  pipeline_ = nullptr;
  colors_.clear();
  depth_ = {};
  page_index_ = 0;
  for (auto& page : pages_) page.bytes.clear();
}

bool Commands::Begin(const RHICommandBufferBeginInfo& begin_info) {
  if (encoder_ || begin_info.primary || device.failed) return false;
  Reset();
  encoder_ = device.handle.CreateCommandEncoder();
  return bool(encoder_);
}

void Commands::EndCompute() {
  if (compute_) {
    compute_.End();
    compute_ = nullptr;
    pipeline_ = nullptr;
  }
}

bool Commands::End() {
  if (!encoder_ || pass) return false;
  EndCompute();
  result = encoder_.Finish();
  encoder_ = nullptr;
  // One upload per used page. Reusing this command buffer is safe after
  // submission because writeBuffer and submit run on the same ordered queue.
  for (const auto& page : pages_) {
    if (page.bytes.empty()) break;
    device.queue.handle.WriteBuffer(page.buffer, 0, page.bytes.data(),
                                    page.bytes.size());
  }
  return bool(result);
}

bool Commands::BeginDebugLabel(std::string_view label) {
  if (!encoder_) return false;
  // RHI labels may span multiple passes, while WebGPU debug groups may not.
  if (pass)
    pass.InsertDebugMarker(label);
  else if (compute_)
    compute_.InsertDebugMarker(label);
  else
    encoder_.InsertDebugMarker(label);
  return true;
}

bool Commands::EndDebugLabel() { return bool(encoder_); }

bool Commands::BeginPass(std::span<const wgpu::TextureView> colors,
                         const wgpu::TextureView& depth,
                         const RHIAttachmentOps& color_ops,
                         const RHIAttachmentOps& depth_ops) {
  if (!encoder_ || pass || (colors.empty() && !depth)) return false;
  EndCompute();
  colors_.resize(colors.size());
  const auto& c = color_ops.clear_value.color;
  for (size_t i = 0; i < colors.size(); ++i) {
    if (!colors[i]) return false;
    auto& attachment = colors_[i];
    attachment.view = colors[i];
    attachment.loadOp = Load(color_ops);
    attachment.storeOp = Store(color_ops);
    attachment.clearValue = {c[0], c[1], c[2], c[3]};
  }
  wgpu::RenderPassDescriptor desc;
  desc.colorAttachmentCount = colors_.size();
  desc.colorAttachments = colors_.data();
  if (depth) {
    depth_.view = depth;
    depth_.depthReadOnly = depth_ops.depth_read_only;
    // Emdawn forwards this WebIDL float even for read-only depth attachments.
    depth_.depthClearValue = depth_ops.clear_value.depth;
    if (!depth_ops.depth_read_only) {
      depth_.depthLoadOp = Load(depth_ops);
      depth_.depthStoreOp = Store(depth_ops);
    }
    desc.depthStencilAttachment = &depth_;
  }
  pass = encoder_.BeginRenderPass(&desc);
  return bool(pass);
}

bool Commands::Clear(const float clear_color[4]) {
  if (!pass || !clear_color || colors_.empty() || pipeline_) return false;
  pass.End();
  for (auto& color : colors_) {
    color.loadOp = wgpu::LoadOp::Clear;
    color.clearValue = {clear_color[0], clear_color[1], clear_color[2],
                        clear_color[3]};
  }
  wgpu::RenderPassDescriptor desc;
  desc.colorAttachmentCount = colors_.size();
  desc.colorAttachments = colors_.data();
  if (depth_.view) desc.depthStencilAttachment = &depth_;
  pass = encoder_.BeginRenderPass(&desc);
  return bool(pass);
}

bool Commands::EndPass() {
  if (!pass) return false;
  pass.End();
  pass = nullptr;
  pipeline_ = nullptr;
  colors_.clear();
  depth_ = {};
  return true;
}

void Commands::SetSwapchainDepthAttachment(IRHISwapchain* swapchain,
                                           bool enabled) {
  use_depth_ = enabled && (!swapchain || Cast<Swapchain>(swapchain));
}

bool Commands::BeginSwapchainRendering(IRHISwapchain* swapchain,
                                       uint32_t image_index,
                                       const float clear_color[4],
                                       bool use_depth_attachment,
                                       RHIRenderingContents contents) {
  return BeginSwapchainRendering(
      swapchain, image_index, ColorOps(clear_color), use_depth_attachment,
      RHIAttachmentOps::ClearDepthStore(1), contents);
}

bool Commands::BeginSwapchainRendering(IRHISwapchain* swapchain,
                                       uint32_t image_index,
                                       const RHIAttachmentOps& color_ops,
                                       bool use_depth_attachment,
                                       const RHIAttachmentOps& depth_ops,
                                       RHIRenderingContents contents) {
  auto* chain = Cast<Swapchain>(swapchain);
  if (!chain || chain->slot != image_index ||
      contents != RHIRenderingContents::Inline)
    return false;
  return BeginPass({&chain->view, 1},
                   use_depth_attachment && use_depth_ ? chain->depth : nullptr,
                   color_ops, depth_ops);
}

bool Commands::EndSwapchainRendering(IRHISwapchain* swapchain,
                                     uint32_t image_index) {
  auto* chain = Cast<Swapchain>(swapchain);
  return chain && chain->slot == image_index && EndPass();
}

bool Commands::BeginDepthRendering(IRHITexture* texture, uint32_t layer,
                                   uint32_t width, uint32_t height,
                                   float clear_depth,
                                   RHIRenderingContents contents) {
  return BeginDepthRendering(texture, layer, width, height,
                             RHIAttachmentOps::ClearDepthStore(clear_depth),
                             contents);
}

bool Commands::BeginDepthRendering(IRHITexture* texture, uint32_t layer,
                                   uint32_t width, uint32_t height,
                                   const RHIAttachmentOps& depth_ops,
                                   RHIRenderingContents contents) {
  auto* depth = Cast<Texture>(texture);
  return depth && contents == RHIRenderingContents::Inline && width && height &&
         BeginPass({}, depth->Attachment(layer), {}, depth_ops);
}

bool Commands::EndDepthRendering(IRHITexture* texture, uint32_t layer) {
  return texture && layer < texture->GetLayerCount() && EndPass();
}

bool Commands::BeginTextureRendering(IRHITexture* color_texture,
                                     IRHITexture* depth_texture, uint32_t width,
                                     uint32_t height,
                                     const float clear_color[4],
                                     float clear_depth,
                                     RHIRenderingContents contents) {
  return BeginTextureRendering(
      color_texture, depth_texture, width, height, ColorOps(clear_color),
      RHIAttachmentOps::ClearDepthStore(clear_depth), contents);
}

bool Commands::BeginTextureRendering(IRHITexture* color_texture,
                                     IRHITexture* depth_texture, uint32_t width,
                                     uint32_t height,
                                     const RHIAttachmentOps& color_ops,
                                     const RHIAttachmentOps& depth_ops,
                                     RHIRenderingContents contents) {
  auto* color = Cast<Texture>(color_texture);
  auto* depth = Cast<Texture>(depth_texture);
  if (!width || !height || !color || (depth_texture && !depth) ||
      contents != RHIRenderingContents::Inline)
    return false;
  auto view = color->Attachment();
  return BeginPass({&view, 1}, depth ? depth->Attachment() : nullptr, color_ops,
                   depth_ops);
}

bool Commands::BeginTextureRendering(
    const std::vector<IRHITexture*>& color_textures, IRHITexture* depth_texture,
    uint32_t width, uint32_t height, const float clear_color[4],
    float clear_depth, RHIRenderingContents contents) {
  return BeginTextureRendering(
      color_textures, depth_texture, width, height, ColorOps(clear_color),
      RHIAttachmentOps::ClearDepthStore(clear_depth), contents);
}

bool Commands::BeginTextureRendering(
    const std::vector<IRHITexture*>& color_textures, IRHITexture* depth_texture,
    uint32_t width, uint32_t height, const RHIAttachmentOps& color_ops,
    const RHIAttachmentOps& depth_ops, RHIRenderingContents contents) {
  auto* depth = Cast<Texture>(depth_texture);
  if (!width || !height || (depth_texture && !depth) ||
      contents != RHIRenderingContents::Inline)
    return false;
  std::vector<wgpu::TextureView> views;
  views.reserve(color_textures.size());
  for (auto* texture : color_textures) {
    auto* color = Cast<Texture>(texture);
    if (!color) return false;
    views.push_back(color->Attachment());
  }
  return BeginPass(views, depth ? depth->Attachment() : nullptr, color_ops,
                   depth_ops);
}

bool Commands::EndTextureRendering(IRHITexture*, IRHITexture*) {
  return EndPass();
}

bool Commands::EndTextureRendering(const std::vector<IRHITexture*>&,
                                   IRHITexture*) {
  return EndPass();
}

bool Commands::BindPipeline(IRHIPipeline* pipeline) {
  auto* value = Cast<Pipeline>(pipeline);
  if (!encoder_ || !value || !value->IsValid()) return false;
  if (value->compute) {
    if (pass) return false;
    if (!compute_) compute_ = encoder_.BeginComputePass();
    compute_.SetPipeline(value->compute);
  } else {
    if (!pass) return false;
    pass.SetPipeline(value->render);
  }
  pipeline_ = value;
  dirty_ = value->transient_size != 0;
  parameters_.assign(value->transient_size, 0);
  return !value->empty_group || Bind(0, value->empty_group);
}

bool Commands::Bind(uint32_t index, const wgpu::BindGroup& group,
                    const uint32_t* offset) {
  if (!group) return false;
  if (pass)
    pass.SetBindGroup(index, group, offset ? 1 : 0, offset);
  else if (compute_)
    compute_.SetBindGroup(index, group, offset ? 1 : 0, offset);
  else
    return false;
  return true;
}

bool Commands::BindBindGroup(IRHIPipeline* pipeline, IRHIBindGroup* bind_group,
                             uint32_t set_index) {
  auto* group = Cast<Group>(bind_group);
  return group && pipeline_ && pipeline_ == pipeline && set_index == 0 &&
         Bind(0, group->Resolve(device));
}

bool Commands::SetTransientShaderData(IRHIPipeline* pipeline, uint32_t,
                                      uint32_t offset, uint32_t size,
                                      const void* data) {
  if (!data || !pipeline_ || pipeline != pipeline_ ||
      offset > parameters_.size() || size > parameters_.size() - offset)
    return false;
  std::memcpy(parameters_.data() + offset, data, size);
  dirty_ = true;
  return true;
}

bool Commands::UploadParameters() {
  if (!dirty_) return true;
  constexpr uint32_t page_size = 256 * 1024;
  const uint32_t alignment = device.limits.minUniformBufferOffsetAlignment;
  const uint32_t bytes =
      (parameters_.size() + alignment - 1) & ~(alignment - 1);
  if (page_index_ < pages_.size() &&
      pages_[page_index_].bytes.size() + bytes > page_size)
    ++page_index_;
  if (page_index_ == pages_.size()) {
    // One binding covers every shader. A guard range keeps the final
    // dynamic offset valid even for the largest allowed uniform block.
    auto& page = pages_.emplace_back();
    wgpu::BufferDescriptor desc;
    desc.size = page_size + device.limits.maxUniformBufferBindingSize;
    desc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
    page.buffer = device.handle.CreateBuffer(&desc);
    page.bytes.reserve(page_size);
    wgpu::BindGroupEntry entry;
    entry.buffer = page.buffer;
    entry.size = device.limits.maxUniformBufferBindingSize;
    wgpu::BindGroupDescriptor group;
    group.layout = device.transient_layout;
    group.entryCount = 1;
    group.entries = &entry;
    page.group = device.handle.CreateBindGroup(&group);
  }
  auto& page = pages_[page_index_];
  const uint32_t offset = page.bytes.size();
  page.bytes.resize(offset + bytes);
  std::memcpy(page.bytes.data() + offset, parameters_.data(),
              parameters_.size());
  dirty_ = false;
  return Bind(1, page.group, &offset);
}

bool Commands::BindVertexBuffer(uint32_t binding, IRHIBuffer* buffer,
                                uint64_t offset) {
  auto* vertex = Cast<Buffer>(buffer);
  if (!pass || !vertex || offset >= vertex->GetSize()) return false;
  pass.SetVertexBuffer(binding, vertex->handle, offset);
  return true;
}

bool Commands::BindIndexBuffer(IRHIBuffer* buffer, uint64_t offset) {
  auto* index = Cast<Buffer>(buffer);
  if (!pass || !index || offset >= index->GetSize()) return false;
  pass.SetIndexBuffer(index->handle, wgpu::IndexFormat::Uint32, offset);
  return true;
}

bool Commands::SetViewport(float x, float y, float width, float height,
                           float min_depth, float max_depth) {
  if (!pass || width < 0 || height < 0) return false;
  pass.SetViewport(x, y, width, height, min_depth, max_depth);
  return true;
}

bool Commands::SetScissor(int32_t x, int32_t y, uint32_t width,
                          uint32_t height) {
  if (!pass || x < 0 || y < 0) return false;
  pass.SetScissorRect(x, y, width, height);
  return true;
}

bool Commands::Draw(uint32_t vertex_count, uint32_t instance_count,
                    uint32_t first_vertex, uint32_t first_instance) {
  if (!pass || !pipeline_ || !UploadParameters()) return false;
  pass.Draw(vertex_count, instance_count, first_vertex, first_instance);
  return true;
}

bool Commands::DrawIndexed(uint32_t index_count, uint32_t instance_count,
                           uint32_t first_index, int32_t vertex_offset,
                           uint32_t first_instance) {
  if (!pass || !pipeline_ || !UploadParameters()) return false;
  pass.DrawIndexed(index_count, instance_count, first_index, vertex_offset,
                   first_instance);
  return true;
}

bool Commands::Dispatch(uint32_t group_count_x, uint32_t group_count_y,
                        uint32_t group_count_z) {
  if (!compute_ || !pipeline_ || !UploadParameters()) return false;
  compute_.DispatchWorkgroups(group_count_x, group_count_y, group_count_z);
  return true;
}

bool Commands::ComputeMemoryBarrier() {
  // Each WebGPU dispatch is a separate usage scope. Storage dependencies
  // between dispatches do not require ending the compute pass.
  return bool(encoder_) && !pass;
}

bool Commands::ResourceBarrier(
    const std::vector<RHITextureBarrier>& texture_barriers,
    const std::vector<RHIBufferBarrier>& buffer_barriers,
    const std::vector<RHIBackbufferBarrier>& backbuffer_barriers) {
  if (!encoder_) return false;
  for (const auto& barrier : buffer_barriers)
    if (!Cast<Buffer>(barrier.buffer)) return false;
  for (const auto& barrier : backbuffer_barriers)
    if (!Cast<Swapchain>(barrier.swapchain)) return false;
  // WebGPU inserts native transitions. Keep the engine's per-subresource
  // tracking coherent for RenderGraph and subsequent command buffers.
  for (const auto& barrier : texture_barriers) {
    auto* texture = Cast<Texture>(barrier.texture);
    if (!texture || barrier.base_mip >= texture->GetMipLevels() ||
        barrier.base_layer >= texture->GetLayerCount())
      return false;
    auto mips = texture->GetMipLevels() - barrier.base_mip;
    auto layers = texture->GetLayerCount() - barrier.base_layer;
    if (barrier.mip_count > mips || barrier.layer_count > layers) return false;
    if (barrier.mip_count) mips = barrier.mip_count;
    if (barrier.layer_count) layers = barrier.layer_count;
    for (uint32_t i = 0; i < layers; ++i)
      for (uint32_t j = 0; j < mips; ++j)
        texture->SetState(barrier.after_state, barrier.base_layer + i,
                          barrier.base_mip + j);
  }
  return true;
}

std::unique_ptr<IRHIImageReadback> Commands::RecordImageReadback(
    const RHIImageReadbackSource& source) {
  if (!encoder_ || pass) return nullptr;
  EndCompute();
  if (auto* texture = Cast<Texture>(source.texture))
    return RecordReadback(device, encoder_, texture->handle,
                          texture->GetFormat());
  auto* chain = Cast<Swapchain>(source.swapchain);
  if (!chain || chain->slot != source.image_index) return nullptr;
  return RecordReadback(device, encoder_, chain->current,
                        chain->GetColorFormat());
}

}  // namespace leisure::webgpu

namespace leisure {
WGPURenderPassEncoder GetWebGPURenderPass(IRHICommandBuffer* command) {
  auto* backend = webgpu::Cast<webgpu::Commands>(command);
  return backend ? backend->pass.Get() : nullptr;
}
}  // namespace leisure
