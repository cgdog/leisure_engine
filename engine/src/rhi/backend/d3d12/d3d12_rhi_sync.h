#pragma once

#include "d3d12_rhi_shared.h"

namespace leisure::d3d12_detail {

class D3D12RHIPresentToken final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHIPresentToken,
                              IRHIPresentToken> {
public:
  D3D12RHIPresentToken(D3D12RHISwapchain *owner, uint32_t image_index)
      : owner_(owner), image_index_(image_index) {}
  ~D3D12RHIPresentToken() override;

  D3D12RHISwapchain *Owner() const { return owner_; }
  uint32_t ImageIndex() const { return image_index_; }
  bool Submitted() const { return submitted_; }
  bool MarkSubmitted() {
    if (submitted_) {
      return false;
    }
    submitted_ = true;
    return true;
  }
  void Consume() { owner_ = nullptr; }

private:
  D3D12RHISwapchain *owner_ = nullptr;
  uint32_t image_index_ = 0;
  bool submitted_ = false;
};

class D3D12RHITimelineFence final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHITimelineFence,
                              IRHITimelineFence> {
public:
  D3D12RHITimelineFence(ID3D12Device *device, uint64_t initial_value) {
    if (!device || FAILED(device->CreateFence(initial_value,
                                               D3D12_FENCE_FLAG_NONE,
                                               IID_PPV_ARGS(&fence_)))) {
      return;
    }
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event_) {
      fence_.Reset();
    }
  }
  ~D3D12RHITimelineFence() override {
    if (event_) {
      CloseHandle(event_);
    }
  }

  uint64_t GetCompletedValue() const override {
    return fence_ ? fence_->GetCompletedValue() : 0;
  }
  bool Wait(uint64_t value, uint64_t timeout) override {
    if (!fence_ || !event_) {
      return false;
    }
    const uint64_t completed = fence_->GetCompletedValue();
    if (completed == std::numeric_limits<uint64_t>::max()) {
      return false;
    }
    if (d3d12_detail::IsUsableCompletedFenceValue(completed, value)) {
      return true;
    }
    if (FAILED(fence_->SetEventOnCompletion(value, event_))) {
      return false;
    }
    const DWORD milliseconds = timeout == UINT64_MAX
                                   ? INFINITE
                                   : static_cast<DWORD>(std::min<uint64_t>(
                                         timeout, std::numeric_limits<DWORD>::max()));
    if (WaitForSingleObject(event_, milliseconds) != WAIT_OBJECT_0) {
      return false;
    }
    return d3d12_detail::IsUsableCompletedFenceValue(
        fence_->GetCompletedValue(), value);
  }
  bool IsValid() const { return fence_ && event_; }
  ID3D12Fence *NativeFence() const { return fence_.Get(); }

private:
  ComPtr<ID3D12Fence> fence_;
  HANDLE event_ = nullptr;
};

class D3D12RHICommandQueue final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHICommandQueue,
                              IRHICommandQueue> {
public:
  D3D12RHICommandQueue(D3D12RHIDevice *device,
                       ComPtr<ID3D12CommandQueue> queue)
      : device_(device), queue_(std::move(queue)) {}

  RHIQueueType GetType() const override { return RHIQueueType::Graphics; }
  bool Submit(const RHISubmitInfo &submit_info) override;
  bool WaitIdle() override;
  bool SampleClock(RHIQueueClockSample &out) override;
  ID3D12CommandQueue *NativeQueue() const { return queue_.Get(); }

private:
  D3D12RHIDevice *device_ = nullptr;
  ComPtr<ID3D12CommandQueue> queue_;
};

class D3D12RHITimestampQueryPool final
    : public RHIBackendObject<RHIBackend::D3D12,
                              D3D12RHITimestampQueryPool,
                              IRHITimestampQueryPool> {
public:
  D3D12RHITimestampQueryPool(D3D12RHIDevice *device, uint32_t query_count);

  uint32_t GetQueryCount() const override { return query_count_; }
  double GetTimestampPeriodNanoseconds() const override {
    return period_nanoseconds_;
  }
  bool GetResults(std::vector<uint64_t> *out_ticks, uint32_t first_query,
                  uint32_t query_count) override;
  bool IsValid() const { return query_heap_ && readback_; }
  ID3D12QueryHeap *NativeHeap() const { return query_heap_.Get(); }
  ID3D12Resource *ReadbackResource() const { return readback_.Get(); }

private:
  ComPtr<ID3D12QueryHeap> query_heap_;
  ComPtr<ID3D12Resource> readback_;
  uint32_t query_count_ = 0;
  double period_nanoseconds_ = 1.0;
};

} // namespace leisure::d3d12_detail
