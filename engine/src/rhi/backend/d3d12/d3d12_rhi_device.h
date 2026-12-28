#pragma once

#include "d3d12_rhi_sync.h"

namespace leisure::d3d12_detail {

// Keep the command allocator and list alive until this submission retires.
class D3D12ImmediateSubmission {
public:
  ~D3D12ImmediateSubmission();
  bool Wait() const;
  uint64_t CompletedValue() const { return fence_->GetCompletedValue(); }

private:
  friend class D3D12RHIDevice;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  std::unique_ptr<D3D12RHITimelineFence> fence_;
  bool submitted_ = false;
};

class D3D12RHIDevice final : public IRHIDevice {
public:
  explicit D3D12RHIDevice(RHIDeviceConfig config)
      : config_(std::move(config)) {}
  ~D3D12RHIDevice() override {
    if (graphics_queue_) {
      graphics_queue_->WaitIdle();
    }
    graphics_queue_.reset();
    if (allocator_) {
      allocator_->Release();
      allocator_ = nullptr;
    }
    if (info_queue_ && info_queue_callback_registered_) {
      info_queue_->UnregisterMessageCallback(info_queue_callback_cookie_);
      info_queue_callback_registered_ = false;
    }
    info_queue_.Reset();
  }

  bool Initialize() override;
  RHIBackend GetBackend() const noexcept override {
    return RHIBackend::D3D12;
  }
  TypeToken GetImplementationType() const noexcept override {
    return GetRHIImplementationType<D3D12RHIDevice>();
  }
  void WaitIdle() override {
    if (graphics_queue_) {
      graphics_queue_->WaitIdle();
    }
  }
  std::string GetDeviceName() const override { return device_name_; }
  IRHICommandQueue *GetQueue(RHIQueueType type) const override {
    return type == RHIQueueType::Graphics ? graphics_queue_.get() : nullptr;
  }
  std::unique_ptr<IRHITimelineFence>
  CreateTimelineFence(uint64_t initial_value) override {
    auto fence =
        std::make_unique<D3D12RHITimelineFence>(device_.Get(), initial_value);
    return fence->IsValid() ? std::move(fence) : nullptr;
  }
  bool SupportsTextureFormat(RHIFormat format) const override {
    return HasTextureFormatFeatures(
        GetTextureFormatFeatures(format),
        TextureFormatFeature(RHITextureFormatFeature::Sampled));
  }
  RHITextureFormatFeatureFlags
  GetTextureFormatFeatures(RHIFormat format) const override;
  RHIBackendCapabilities GetCapabilities() const override;
  RHIMemorySnapshot GetMemorySnapshot() const override;
  std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer(
      const RHICommandBufferDesc &desc = {}) override;
  std::unique_ptr<IRHITimestampQueryPool>
  CreateTimestampQueryPool(uint32_t query_count) override;
  bool ExecuteImmediate(
      const std::function<bool(ID3D12GraphicsCommandList *)> &record) const;
  std::unique_ptr<D3D12ImmediateSubmission> SubmitImmediate(
      const std::function<bool(ID3D12GraphicsCommandList *)> &record) const;
  bool CreateAllocatedResource(const D3D12MA::ALLOCATION_DESC &allocation_desc,
                               const D3D12_RESOURCE_DESC &resource_desc,
                               D3D12_RESOURCE_STATES initial_state,
                               D3D12MA::Allocation **out_allocation,
                               ID3D12Resource **out_resource,
                               const D3D12_CLEAR_VALUE *optimized_clear_value =
                                   nullptr) const {
    return allocator_ &&
           CheckHR(allocator_->CreateResource(
                       &allocation_desc, &resource_desc, initial_state,
                       optimized_clear_value, out_allocation,
                       IID_PPV_ARGS(out_resource)),
                   "D3D12MA resource creation");
  }

  ID3D12Device *NativeDevice() const { return device_.Get(); }
  IDXGIFactory6 *NativeFactory() const { return factory_.Get(); }
  IDXGIAdapter1 *NativeAdapter() const { return adapter_.Get(); }
  ID3D12CommandQueue *NativeGraphicsQueue() const {
    return graphics_queue_ ? graphics_queue_->NativeQueue() : nullptr;
  }
  DescriptorArena &RTVArena() { return rtv_arena_; }
  DescriptorArena &DSVArena() { return dsv_arena_; }
  DescriptorArena &ResourceViewArena() { return resource_view_arena_; }
  DescriptorArena &SamplerArena() { return sampler_arena_; }

private:
  bool CreateDevice();
  bool CreateGraphicsQueue();
  bool CreateAllocator();
  bool InitializeDescriptorArenas();
  RHIDeviceConfig config_;
  ComPtr<IDXGIFactory6> factory_;
  ComPtr<IDXGIAdapter1> adapter_;
  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12InfoQueue1> info_queue_;
  DWORD info_queue_callback_cookie_ = 0;
  bool info_queue_callback_registered_ = false;
  D3D12MA::Allocator *allocator_ = nullptr;
  std::unique_ptr<D3D12RHICommandQueue> graphics_queue_;
  DescriptorArena rtv_arena_;
  DescriptorArena dsv_arena_;
  DescriptorArena resource_view_arena_;
  DescriptorArena sampler_arena_;
  std::string device_name_;
  uint64_t timestamp_frequency_ = 0;
};

} // namespace leisure::d3d12_detail
