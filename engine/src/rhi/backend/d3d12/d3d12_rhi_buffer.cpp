#include "d3d12_rhi_internal.h"
#include <cstring>

namespace leisure::d3d12_detail {

bool CreateTemporaryBuffer(D3D12RHIDevice *device, size_t size,
                           D3D12_HEAP_TYPE heap_type,
                           D3D12_RESOURCE_STATES initial_state,
                           TemporaryResource *out) {
  if (!device || !out || size == 0) {
    return false;
  }
  D3D12_RESOURCE_DESC resource_desc{};
  resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  resource_desc.Width = static_cast<UINT64>(size);
  resource_desc.Height = 1;
  resource_desc.DepthOrArraySize = 1;
  resource_desc.MipLevels = 1;
  resource_desc.SampleDesc.Count = 1;
  resource_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  D3D12MA::ALLOCATION_DESC allocation_desc{};
  allocation_desc.HeapType = heap_type;
  return device->CreateAllocatedResource(
      allocation_desc, resource_desc, initial_state, &out->allocation,
      out->resource.ReleaseAndGetAddressOf());
}

static void RecordBufferTransition(ID3D12GraphicsCommandList *list,
                                   ID3D12Resource *resource,
                                   D3D12_RESOURCE_STATES before,
                                   D3D12_RESOURCE_STATES after) {
  D3D12_RESOURCE_BARRIER barrier{};
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  barrier.Transition.pResource = resource;
  barrier.Transition.StateBefore = before;
  barrier.Transition.StateAfter = after;
  barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  list->ResourceBarrier(1, &barrier);
}

bool D3D12RHIBuffer::UpdateCpuToGpuData(const void *data, size_t size,
                                        size_t offset) {
  void *mapped = nullptr;
  D3D12_RANGE read_range{0, 0};
  if (FAILED(resource_->Map(0, &read_range, &mapped))) {
    return false;
  }
  std::memcpy(static_cast<uint8_t *>(mapped) + offset, data, size);
  D3D12_RANGE written{offset, offset + size};
  resource_->Unmap(0, &written);
  return true;
}

bool D3D12RHIBuffer::UpdateStagedData(const void *data, size_t size,
                                      size_t offset) {
  TemporaryResource upload;
  if (!CreateTemporaryBuffer(device_, size, D3D12_HEAP_TYPE_UPLOAD,
                             D3D12_RESOURCE_STATE_GENERIC_READ, &upload)) {
    return false;
  }
  void *mapped = nullptr;
  D3D12_RANGE read_range{0, 0};
  if (FAILED(upload.resource->Map(0, &read_range, &mapped))) {
    return false;
  }
  std::memcpy(mapped, data, size);
  D3D12_RANGE written{0, size};
  upload.resource->Unmap(0, &written);

  const D3D12_RESOURCE_STATES before = native_state_;
  return device_->ExecuteImmediate([&](ID3D12GraphicsCommandList *list) {
    if (before != D3D12_RESOURCE_STATE_COPY_DEST) {
      RecordBufferTransition(list, resource_.Get(), before,
                             D3D12_RESOURCE_STATE_COPY_DEST);
    }
    list->CopyBufferRegion(resource_.Get(), offset, upload.resource.Get(), 0,
                           size);
    if (before != D3D12_RESOURCE_STATE_COPY_DEST) {
      RecordBufferTransition(list, resource_.Get(),
                             D3D12_RESOURCE_STATE_COPY_DEST, before);
    }
    return true;
  });
}

bool D3D12RHIBuffer::UpdateData(const void *data, size_t size, size_t offset) {
  if (!IsValid() || !data || size == 0 || offset > size_ ||
      size > size_ - offset) {
    return false;
  }
  if (memory_class_ == RHIMemoryClass::CpuToGpu) {
    return UpdateCpuToGpuData(data, size, offset);
  }
  return UpdateStagedData(data, size, offset);
}

bool D3D12RHIBuffer::ReadData(void *out_data, size_t size,
                              size_t offset) const {
  if (!IsValid() || !out_data || size == 0 || offset > size_ ||
      size > size_ - offset) {
    return false;
  }
  if (memory_class_ != RHIMemoryClass::GpuOnly) {
    void *mapped = nullptr;
    D3D12_RANGE read_range{offset, offset + size};
    if (FAILED(resource_->Map(0, &read_range, &mapped))) {
      return false;
    }
    std::memcpy(out_data, static_cast<const uint8_t *>(mapped) + offset, size);
    D3D12_RANGE written{0, 0};
    resource_->Unmap(0, &written);
    return true;
  }

  TemporaryResource readback;
  if (!CreateTemporaryBuffer(device_, size, D3D12_HEAP_TYPE_READBACK,
                             D3D12_RESOURCE_STATE_COPY_DEST, &readback)) {
    return false;
  }
  const D3D12_RESOURCE_STATES before = native_state_;
  if (!device_->ExecuteImmediate([&](ID3D12GraphicsCommandList *list) {
        if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
          D3D12_RESOURCE_BARRIER barrier{};
          barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          barrier.Transition.pResource = resource_.Get();
          barrier.Transition.StateBefore = before;
          barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
          barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
          list->ResourceBarrier(1, &barrier);
        }
        list->CopyBufferRegion(readback.resource.Get(), 0, resource_.Get(),
                               offset, size);
        if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
          D3D12_RESOURCE_BARRIER barrier{};
          barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          barrier.Transition.pResource = resource_.Get();
          barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
          barrier.Transition.StateAfter = before;
          barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
          list->ResourceBarrier(1, &barrier);
        }
        return true;
      })) {
    return false;
  }
  void *mapped = nullptr;
  D3D12_RANGE read_range{0, size};
  if (FAILED(readback.resource->Map(0, &read_range, &mapped))) {
    return false;
  }
  std::memcpy(out_data, mapped, size);
  D3D12_RANGE written{0, 0};
  readback.resource->Unmap(0, &written);
  return true;
}

} // namespace leisure::d3d12_detail
