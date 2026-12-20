#pragma once

#include "webgpu_backend.h"

namespace leisure::webgpu {

class Commands final : public Object<Commands, IRHICommandBuffer> {
 public:
  explicit Commands(Device& owner) : device(owner) {}
  bool Begin(const RHICommandBufferBeginInfo& begin_info) override;
  RHICommandBufferLevel GetLevel() const override;
  bool End() override;
  bool Clear(const float clear_color[4]) override;
  bool BeginDebugLabel(std::string_view label) override;
  bool EndDebugLabel() override;
  bool BeginSwapchainRendering(IRHISwapchain* swapchain, uint32_t image_index,
                               const float clear_color[4],
                               bool use_depth_attachment,
                               RHIRenderingContents contents) override;
  bool BeginSwapchainRendering(IRHISwapchain* swapchain, uint32_t image_index,
                               const RHIAttachmentOps& color_ops,
                               bool use_depth_attachment,
                               const RHIAttachmentOps& depth_ops,
                               RHIRenderingContents contents) override;
  bool EndSwapchainRendering(IRHISwapchain* swapchain,
                             uint32_t image_index) override;
  bool ExecuteSecondaryCommandBuffers(
      const std::vector<IRHICommandBuffer*>& command_buffers) override;
  void SetSwapchainDepthAttachment(IRHISwapchain* swapchain,
                                   bool enabled) override;
  bool BindPipeline(IRHIPipeline* pipeline) override;
  bool BindVertexBuffer(uint32_t binding, IRHIBuffer* buffer,
                        uint64_t offset) override;
  bool BindIndexBuffer(IRHIBuffer* buffer, uint64_t offset) override;
  bool SetViewport(float x, float y, float width, float height, float min_depth,
                   float max_depth) override;
  bool SetScissor(int32_t x, int32_t y, uint32_t width,
                  uint32_t height) override;
  bool SetTransientShaderData(IRHIPipeline* pipeline, uint32_t stage_flags,
                              uint32_t offset, uint32_t size,
                              const void* data) override;
  bool Draw(uint32_t vertex_count, uint32_t instance_count,
            uint32_t first_vertex, uint32_t first_instance) override;
  bool DrawIndexed(uint32_t index_count, uint32_t instance_count,
                   uint32_t first_index, int32_t vertex_offset,
                   uint32_t first_instance) override;
  bool BindBindGroup(IRHIPipeline* pipeline, IRHIBindGroup* bind_group,
                     uint32_t set_index) override;
  bool Dispatch(uint32_t group_count_x, uint32_t group_count_y,
                uint32_t group_count_z) override;
  bool ComputeMemoryBarrier() override;
  bool ResourceBarrier(
      const std::vector<RHITextureBarrier>& texture_barriers,
      const std::vector<RHIBufferBarrier>& buffer_barriers,
      const std::vector<RHIBackbufferBarrier>& backbuffer_barriers) override;
  bool BeginDepthRendering(IRHITexture* texture, uint32_t layer, uint32_t width,
                           uint32_t height, float clear_depth,
                           RHIRenderingContents contents) override;
  bool BeginDepthRendering(IRHITexture* texture, uint32_t layer, uint32_t width,
                           uint32_t height, const RHIAttachmentOps& depth_ops,
                           RHIRenderingContents contents) override;
  bool EndDepthRendering(IRHITexture* texture, uint32_t layer) override;
  bool BeginTextureRendering(IRHITexture* color_texture,
                             IRHITexture* depth_texture, uint32_t width,
                             uint32_t height, const float clear_color[4],
                             float clear_depth,
                             RHIRenderingContents contents) override;
  bool BeginTextureRendering(IRHITexture* color_texture,
                             IRHITexture* depth_texture, uint32_t width,
                             uint32_t height, const RHIAttachmentOps& color_ops,
                             const RHIAttachmentOps& depth_ops,
                             RHIRenderingContents contents) override;
  bool BeginTextureRendering(const std::vector<IRHITexture*>& color_textures,
                             IRHITexture* depth_texture, uint32_t width,
                             uint32_t height, const float clear_color[4],
                             float clear_depth,
                             RHIRenderingContents contents) override;
  bool BeginTextureRendering(const std::vector<IRHITexture*>& color_textures,
                             IRHITexture* depth_texture, uint32_t width,
                             uint32_t height, const RHIAttachmentOps& color_ops,
                             const RHIAttachmentOps& depth_ops,
                             RHIRenderingContents contents) override;
  bool EndTextureRendering(IRHITexture* color_texture,
                           IRHITexture* depth_texture) override;
  bool EndTextureRendering(const std::vector<IRHITexture*>& color_textures,
                           IRHITexture* depth_texture) override;
  void Reset() override;
  std::unique_ptr<IRHIImageReadback> RecordImageReadback(
      const RHIImageReadbackSource&) override;

  bool BeginPass(std::span<const wgpu::TextureView> colors,
                 const wgpu::TextureView& depth,
                 const RHIAttachmentOps& color_ops,
                 const RHIAttachmentOps& depth_ops);
  bool EndPass();
  Device& device;
  wgpu::RenderPassEncoder pass;
  wgpu::CommandBuffer result;

 private:
  void EndCompute();
  bool Bind(uint32_t index, const wgpu::BindGroup& group,
            const uint32_t* offset = nullptr);
  bool UploadParameters();

  struct Page {
    wgpu::Buffer buffer;
    wgpu::BindGroup group;
    std::vector<uint8_t> bytes;
  };
  std::vector<Page> pages_;
  size_t page_index_ = 0;
  std::vector<uint8_t> parameters_;
  bool dirty_ = false;
  wgpu::CommandEncoder encoder_;
  wgpu::ComputePassEncoder compute_;
  Pipeline* pipeline_ = nullptr;
  bool use_depth_ = true;
  std::vector<wgpu::RenderPassColorAttachment> colors_;
  wgpu::RenderPassDepthStencilAttachment depth_;
};

}  // namespace leisure::webgpu
