#include "d3d12_rhi_internal.h"
#include "leisure/core/logger.h"

namespace leisure::d3d12_detail {

bool D3D12RHICommandQueue::Submit(const RHISubmitInfo &submit_info) {
  if (!queue_ || submit_info.command_buffers.empty()) {
    return false;
  }
  auto *present_token =
      AsD3D12<D3D12RHIPresentToken>(submit_info.present_token);
  if (submit_info.present_token &&
      (!present_token || present_token->Submitted())) {
    return false;
  }
  for (const RHIFencePoint &point : submit_info.wait_fences) {
    auto *fence = AsD3D12<D3D12RHITimelineFence>(point.fence);
    if (!fence || !fence->IsValid()) {
      return false;
    }
    const HRESULT result = queue_->Wait(fence->NativeFence(), point.value);
    if (FAILED(result)) {
      LogD3D12DeviceRemovedDiagnostics(device_->NativeDevice(),
                                       "queue fence wait", result);
      return false;
    }
  }
  std::vector<ID3D12CommandList *> lists;
  lists.reserve(submit_info.command_buffers.size());
  for (IRHICommandBuffer *command_buffer : submit_info.command_buffers) {
    auto *native = AsD3D12<D3D12RHICommandBuffer>(command_buffer);
    if (!native || native->GetLevel() != RHICommandBufferLevel::Primary ||
        !native->IsClosed()) {
      return false;
    }
    lists.push_back(native->NativeList());
  }
  queue_->ExecuteCommandLists(static_cast<UINT>(lists.size()), lists.data());
  for (const RHIFencePoint &point : submit_info.signal_fences) {
    auto *fence = AsD3D12<D3D12RHITimelineFence>(point.fence);
    if (!fence || !fence->IsValid()) {
      return false;
    }
    const HRESULT result = queue_->Signal(fence->NativeFence(), point.value);
    if (FAILED(result)) {
      LogD3D12DeviceRemovedDiagnostics(device_->NativeDevice(),
                                       "queue fence signal", result);
      return false;
    }
  }
  return !present_token || present_token->MarkSubmitted();
}

bool D3D12RHICommandQueue::SampleClock(RHIQueueClockSample &out) {
  UINT64 device_tick = 0;
  UINT64 host_tick = 0;
  if (!queue_ || FAILED(queue_->GetClockCalibration(&device_tick, &host_tick)))
    return false;
  out = {.device_tick = device_tick, .host_tick = host_tick,
         .device_valid_bits = 64};
  return true;
}

bool D3D12RHICommandQueue::WaitIdle() {
  if (!queue_ || !device_) {
    return false;
  }
  auto fence = device_->CreateTimelineFence(0);
  auto *native = AsD3D12<D3D12RHITimelineFence>(fence.get());
  if (!native) {
    return false;
  }
  const HRESULT result = queue_->Signal(native->NativeFence(), 1);
  if (FAILED(result)) {
    LogD3D12DeviceRemovedDiagnostics(device_->NativeDevice(),
                                     "queue idle signal", result);
    return false;
  }
  return native->Wait(1, UINT64_MAX);
}
D3D12RHITimestampQueryPool::D3D12RHITimestampQueryPool(
    D3D12RHIDevice *device, uint32_t query_count)
    : query_count_(query_count) {
  if (!device || query_count == 0) {
    return;
  }
  D3D12_QUERY_HEAP_DESC heap_desc{};
  heap_desc.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
  heap_desc.Count = query_count;
  if (FAILED(device->NativeDevice()->CreateQueryHeap(
          &heap_desc, IID_PPV_ARGS(&query_heap_)))) {
    return;
  }
  D3D12_RESOURCE_DESC resource_desc{};
  resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  resource_desc.Width = static_cast<UINT64>(query_count) * sizeof(uint64_t);
  resource_desc.Height = 1;
  resource_desc.DepthOrArraySize = 1;
  resource_desc.MipLevels = 1;
  resource_desc.SampleDesc.Count = 1;
  resource_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  D3D12_HEAP_PROPERTIES heap_properties{};
  heap_properties.Type = D3D12_HEAP_TYPE_READBACK;
  if (FAILED(device->NativeDevice()->CreateCommittedResource(
          &heap_properties, D3D12_HEAP_FLAG_NONE, &resource_desc,
          D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
          IID_PPV_ARGS(&readback_)))) {
    query_heap_.Reset();
    return;
  }
  UINT64 frequency = 0;
  if (device->NativeGraphicsQueue() &&
      SUCCEEDED(device->NativeGraphicsQueue()->GetTimestampFrequency(
          &frequency)) &&
      frequency != 0) {
    period_nanoseconds_ = 1.0e9 / static_cast<double>(frequency);
  }
}

bool D3D12RHITimestampQueryPool::GetResults(std::vector<uint64_t> *out_ticks,
                                            uint32_t first_query,
                                            uint32_t query_count) {
  if (!out_ticks || first_query >= query_count_) {
    return false;
  }
  if (query_count == 0) {
    query_count = query_count_ - first_query;
  }
  if (query_count > query_count_ - first_query) {
    return false;
  }
  D3D12_RANGE range{static_cast<SIZE_T>(first_query) * sizeof(uint64_t),
                    static_cast<SIZE_T>(first_query + query_count) *
                        sizeof(uint64_t)};
  const uint64_t *mapped = nullptr;
  if (FAILED(readback_->Map(0, &range,
                            reinterpret_cast<void **>(
                                const_cast<uint64_t **>(&mapped))))) {
    return false;
  }
  out_ticks->assign(mapped + first_query, mapped + first_query + query_count);
  D3D12_RANGE written{0, 0};
  readback_->Unmap(0, &written);
  return true;
}

std::unique_ptr<IRHITimestampQueryPool>
D3D12RHIDevice::CreateTimestampQueryPool(uint32_t query_count) {
  auto result =
      std::make_unique<D3D12RHITimestampQueryPool>(this, query_count);
  return result->IsValid() ? std::move(result) : nullptr;
}
bool D3D12RHICommandBuffer::WriteTimestamp(IRHITimestampQueryPool *query_pool,
                                            uint32_t query_index) {
  auto *native = AsD3D12<D3D12RHITimestampQueryPool>(query_pool);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ || !native ||
      query_index >= native->GetQueryCount()) {
    return false;
  }
  list_->EndQuery(native->NativeHeap(), D3D12_QUERY_TYPE_TIMESTAMP,
                  query_index);
  return true;
}

bool D3D12RHICommandBuffer::ResolveTimestampQueries(
    IRHITimestampQueryPool *query_pool, uint32_t first_query,
    uint32_t query_count) {
  auto *native = AsD3D12<D3D12RHITimestampQueryPool>(query_pool);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ || !native ||
      first_query >= native->GetQueryCount()) {
    return false;
  }
  const uint32_t resolved_count =
      query_count == 0 ? native->GetQueryCount() - first_query : query_count;
  if (resolved_count == 0 ||
      resolved_count > native->GetQueryCount() - first_query) {
    return false;
  }
  list_->ResolveQueryData(native->NativeHeap(), D3D12_QUERY_TYPE_TIMESTAMP,
                          first_query, resolved_count,
                          native->ReadbackResource(),
                          static_cast<UINT64>(first_query) * sizeof(uint64_t));
  return true;
}
D3D12RHIPresentToken::~D3D12RHIPresentToken() {
  if (owner_) {
    owner_->Abandon(image_index_);
  }
}

} // namespace leisure::d3d12_detail
