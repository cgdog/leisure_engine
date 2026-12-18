#pragma once

#include "d3d12_rhi_device.h"

namespace leisure::d3d12_detail {

class D3D12RHICommandBuffer final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHICommandBuffer,
                              IRHICommandBuffer> {
public:
  D3D12RHICommandBuffer(D3D12RHIDevice *device,
                        const RHICommandBufferDesc &desc)
      : device_(device), desc_(desc) {
    const D3D12_COMMAND_LIST_TYPE native_type =
        desc_.level == RHICommandBufferLevel::Secondary
            ? D3D12_COMMAND_LIST_TYPE_BUNDLE
            : D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (!device_ ||
        FAILED(device_->NativeDevice()->CreateCommandAllocator(
            native_type, IID_PPV_ARGS(&allocator_))) ||
        FAILED(device_->NativeDevice()->CreateCommandList(
            0, native_type, allocator_.Get(), nullptr,
            IID_PPV_ARGS(&list_)))) {
      return;
    }
    list_->Close();
  }
  ~D3D12RHICommandBuffer() override = default;

  bool Begin(const RHICommandBufferBeginInfo &begin_info = {}) override {
    if (recording_) {
      return false;
    }
    if (desc_.level == RHICommandBufferLevel::Primary) {
      if (begin_info.primary) {
        return false;
      }
    } else {
      auto *primary = AsD3D12<D3D12RHICommandBuffer>(begin_info.primary);
      if (!primary || primary == this ||
          primary->GetLevel() != RHICommandBufferLevel::Primary ||
          primary->device_ != device_ || !primary->recording_ ||
          primary->active_rendering_contents_ !=
              RHIRenderingContents::SecondaryCommandBuffers) {
        return false;
      }
    }
    if (!allocator_ || !list_ || FAILED(allocator_->Reset()) ||
        FAILED(list_->Reset(allocator_.Get(), nullptr))) {
      return false;
    }
    recording_ = true;
    closed_ = false;
    current_pipeline_ = nullptr;
    active_color_textures_.clear();
    active_depth_texture_ = nullptr;
    active_swapchain_ = nullptr;
    active_swapchain_rtv_ = {};
    discard_texture_colors_on_end_ = false;
    discard_texture_depth_on_end_ = false;
    active_rendering_contents_ = RHIRenderingContents::Inline;
    debug_label_depth_ = 0;
    has_bundle_viewport_ = false;
    has_bundle_scissor_ = false;
    bundle_descriptor_heap_count_ = 0;
    transient_allocations_.clear();
    for (auto &page : transient_pages_) {
      page->cursor = 0;
    }
    return true;
  }
  RHICommandBufferLevel GetLevel() const override { return desc_.level; }
  std::unique_ptr<IRHIImageReadback>
  RecordImageReadback(const RHIImageReadbackSource &source) override;
  bool End() override {
    if (!recording_ || debug_label_depth_ != 0 ||
        !CheckHR(list_->Close(), desc_.level == RHICommandBufferLevel::Secondary
                                     ? "D3D12 bundle close"
                                     : "D3D12 command list close")) {
      return false;
    }
    recording_ = false;
    closed_ = true;
    return true;
  }
  bool Clear(const float clear_color[4]) override;
  bool BeginDebugLabel(std::string_view label) override {
    if (!recording_ || !list_ || label.empty()) {
      return false;
    }
    const std::string label_text(label);
    list_->BeginEvent(1u, label_text.c_str(),
                      static_cast<UINT>(label_text.size() + 1u));
    ++debug_label_depth_;
    return true;
  }
  bool EndDebugLabel() override {
    if (!recording_ || !list_ || debug_label_depth_ == 0) {
      return false;
    }
    list_->EndEvent();
    --debug_label_depth_;
    return true;
  }
  bool BeginSwapchainRendering(IRHISwapchain *swapchain, uint32_t image_index,
                               const float *clear_color,
                               bool use_depth_attachment,
                               RHIRenderingContents contents) override;
  bool BeginSwapchainRendering(
      IRHISwapchain *swapchain, uint32_t image_index,
      const RHIAttachmentOps &color_ops, bool use_depth_attachment,
      const RHIAttachmentOps &depth_ops,
      RHIRenderingContents contents) override;
  bool EndSwapchainRendering(IRHISwapchain *swapchain,
                             uint32_t image_index) override;
  bool ExecuteSecondaryCommandBuffers(
      const std::vector<IRHICommandBuffer *> &command_buffers) override;
  void SetSwapchainDepthAttachment(IRHISwapchain *swapchain,
                                   bool enabled) override;
  bool BindPipeline(IRHIPipeline *pipeline) override;
  bool BindVertexBuffer(uint32_t binding, IRHIBuffer *buffer,
                        uint64_t offset) override;
  bool BindIndexBuffer(IRHIBuffer *buffer, uint64_t offset) override;
  bool SetViewport(float x, float y, float width, float height,
                   float min_depth, float max_depth) override;
  bool SetScissor(int32_t x, int32_t y, uint32_t width,
                  uint32_t height) override;
  bool SetTransientShaderData(IRHIPipeline *pipeline, uint32_t stage_flags,
                              uint32_t offset, uint32_t size,
                              const void *data) override;
  bool Draw(uint32_t vertex_count, uint32_t instance_count,
            uint32_t first_vertex, uint32_t first_instance) override;
  bool DrawIndexed(uint32_t index_count, uint32_t instance_count,
                   uint32_t first_index, int32_t vertex_offset,
                   uint32_t first_instance) override;
  bool BindBindGroup(IRHIPipeline *pipeline, IRHIBindGroup *bind_group,
                     uint32_t set_index) override;
  bool Dispatch(uint32_t group_count_x, uint32_t group_count_y,
                uint32_t group_count_z) override;
  bool ComputeMemoryBarrier() override {
    if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
      return false;
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = nullptr;
    list_->ResourceBarrier(1, &barrier);
    return true;
  }
  bool ResourceBarrier(
      const std::vector<RHITextureBarrier> &texture_barriers,
      const std::vector<RHIBufferBarrier> &buffer_barriers,
      const std::vector<RHIBackbufferBarrier> &backbuffer_barriers) override;
  bool ResetTimestampQueries(IRHITimestampQueryPool *, uint32_t,
                             uint32_t) override {
    return desc_.level == RHICommandBufferLevel::Primary && recording_;
  }
  bool WriteTimestamp(IRHITimestampQueryPool *query_pool,
                      uint32_t query_index) override;
  bool ResolveTimestampQueries(IRHITimestampQueryPool *query_pool,
                               uint32_t first_query,
                               uint32_t query_count) override;
  bool BeginDepthRendering(IRHITexture *texture, uint32_t layer,
                           uint32_t width, uint32_t height,
                           float clear_depth,
                           RHIRenderingContents contents) override;
  bool BeginDepthRendering(IRHITexture *texture, uint32_t layer,
                           uint32_t width, uint32_t height,
                           const RHIAttachmentOps &depth_ops,
                           RHIRenderingContents contents) override;
  bool EndDepthRendering(IRHITexture *texture, uint32_t layer) override;
  bool BeginTextureRendering(IRHITexture *color_texture,
                             IRHITexture *depth_texture, uint32_t width,
                             uint32_t height, const float *clear_color,
                             float clear_depth,
                             RHIRenderingContents contents) override;
  bool BeginTextureRendering(IRHITexture *color_texture,
                             IRHITexture *depth_texture, uint32_t width,
                             uint32_t height,
                             const RHIAttachmentOps &color_ops,
                             const RHIAttachmentOps &depth_ops,
                             RHIRenderingContents contents) override;
  bool BeginTextureRendering(
      const std::vector<IRHITexture *> &color_textures,
      IRHITexture *depth_texture, uint32_t width, uint32_t height,
      const float *clear_color, float clear_depth,
      RHIRenderingContents contents) override;
  bool BeginTextureRendering(
      const std::vector<IRHITexture *> &color_textures,
      IRHITexture *depth_texture, uint32_t width, uint32_t height,
      const RHIAttachmentOps &color_ops,
      const RHIAttachmentOps &depth_ops,
      RHIRenderingContents contents) override;
  bool EndTextureRendering(IRHITexture *color_texture,
                           IRHITexture *depth_texture) override;
  bool EndTextureRendering(
      const std::vector<IRHITexture *> &color_textures,
      IRHITexture *depth_texture) override;
  void Reset() override {
    recording_ = false;
    closed_ = false;
    debug_label_depth_ = 0;
  }

  bool IsClosed() const { return closed_ && list_; }
  ID3D12GraphicsCommandList *NativeList() const { return list_.Get(); }

private:
  struct TransientPage {
    D3D12MA::Allocation *allocation = nullptr;
    ComPtr<ID3D12Resource> resource;
    uint8_t *mapped = nullptr;
    size_t capacity = 0;
    size_t cursor = 0;
    ~TransientPage() {
      if (resource && mapped) {
        resource->Unmap(0, nullptr);
      }
      resource.Reset();
      if (allocation) {
        allocation->Release();
      }
    }
  };
  struct TransientAllocation {
    uint8_t *cpu = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
    uint32_t size = 0;
  };
  bool AllocateTransient(uint32_t size, TransientAllocation *out);

  D3D12RHIDevice *device_ = nullptr;
  RHICommandBufferDesc desc_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  std::vector<D3D12RHITexture *> active_color_textures_;
  D3D12RHITexture *active_depth_texture_ = nullptr;
  uint32_t active_depth_layer_ = 0;
  D3D12RHISwapchain *active_swapchain_ = nullptr;
  uint32_t active_swapchain_image_ = 0;
  D3D12_CPU_DESCRIPTOR_HANDLE active_swapchain_rtv_{};
  bool swapchain_depth_enabled_ = true;
  bool discard_swapchain_color_on_end_ = false;
  bool discard_swapchain_depth_on_end_ = false;
  bool discard_texture_colors_on_end_ = false;
  bool discard_texture_depth_on_end_ = false;
  D3D12RHIPipeline *current_pipeline_ = nullptr;
  std::vector<std::unique_ptr<TransientPage>> transient_pages_;
  std::unordered_map<D3D12RHIPipeline *, TransientAllocation>
      transient_allocations_;
  bool recording_ = false;
  bool closed_ = false;
  uint32_t debug_label_depth_ = 0;
  bool has_bundle_viewport_ = false;
  bool has_bundle_scissor_ = false;
  D3D12_VIEWPORT bundle_viewport_{};
  D3D12_RECT bundle_scissor_{};
  std::array<ID3D12DescriptorHeap *, 2> bundle_descriptor_heaps_{};
  UINT bundle_descriptor_heap_count_ = 0;
  RHIRenderingContents active_rendering_contents_ =
      RHIRenderingContents::Inline;
};

} // namespace leisure::d3d12_detail
