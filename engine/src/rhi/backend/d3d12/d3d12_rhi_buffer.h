#pragma once

#include "d3d12_rhi_command_buffer.h"

namespace leisure::d3d12_detail {

class D3D12RHIBuffer final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHIBuffer,
                              IRHIBuffer> {
public:
  D3D12RHIBuffer(D3D12RHIDevice *device, const RHIBufferDesc &desc)
      : device_(device), size_(desc.size), usage_(desc.usage),
        memory_class_(desc.memory_class), structure_stride_(desc.structure_stride) {
    if (!device_ || size_ == 0) {
      return;
    }
    D3D12_RESOURCE_DESC resource_desc{};
    resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    resource_desc.Width = HasFlag(usage_, RHIBufferUsage::Uniform)
                              ? static_cast<UINT64>((size_ + 255u) & ~255u)
                              : static_cast<UINT64>(size_);
    resource_desc.Height = 1;
    resource_desc.DepthOrArraySize = 1;
    resource_desc.MipLevels = 1;
    resource_desc.SampleDesc.Count = 1;
    resource_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (HasFlag(usage_, RHIBufferUsage::Storage) &&
        memory_class_ == RHIMemoryClass::GpuOnly) {
      resource_desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    }

    D3D12MA::ALLOCATION_DESC allocation_desc{};
    switch (memory_class_) {
    case RHIMemoryClass::CpuToGpu:
      allocation_desc.HeapType = D3D12_HEAP_TYPE_UPLOAD;
      native_state_ = D3D12_RESOURCE_STATE_GENERIC_READ;
      break;
    case RHIMemoryClass::GpuToCpu:
      allocation_desc.HeapType = D3D12_HEAP_TYPE_READBACK;
      native_state_ = D3D12_RESOURCE_STATE_COPY_DEST;
      break;
    case RHIMemoryClass::GpuOnly:
    default:
      allocation_desc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
      // DirectX 12 buffers on default heaps are created in COMMON. Explicit
      // RHI barriers move them to UAV/read/copy states when first consumed.
      native_state_ = D3D12_RESOURCE_STATE_COMMON;
      break;
    }
    if (!device_->CreateAllocatedResource(
            allocation_desc, resource_desc, native_state_, &allocation_,
            resource_.ReleaseAndGetAddressOf())) {
      return;
    }
    if (!desc.debug_name.empty()) {
      resource_->SetName(ToWide(desc.debug_name).c_str());
      allocation_->SetName(ToWide(desc.debug_name).c_str());
    }
    if (desc.initial_data) {
      const size_t bytes =
          desc.initial_data_size == 0 ? size_ : desc.initial_data_size;
      if (!UpdateData(desc.initial_data, bytes, 0)) {
        resource_.Reset();
        allocation_->Release();
        allocation_ = nullptr;
      }
    }
  }

  ~D3D12RHIBuffer() override {
    resource_.Reset();
    if (allocation_) {
      allocation_->Release();
    }
  }

  size_t GetSize() const override { return size_; }
  bool UpdateData(const void *data, size_t size, size_t offset) override;
  bool ReadData(void *out_data, size_t size, size_t offset) const override;
  bool IsValid() const override { return resource_ && allocation_; }

  ID3D12Resource *NativeResource() const { return resource_.Get(); }
  D3D12_GPU_VIRTUAL_ADDRESS GPUAddress() const {
    return resource_ ? resource_->GetGPUVirtualAddress() : 0;
  }
  uint32_t StructureStride() const { return structure_stride_; }
  RHIBufferUsage Usage() const { return usage_; }
  D3D12_RESOURCE_STATES NativeState() const { return native_state_; }
  void SetNativeState(D3D12_RESOURCE_STATES state) const {
    native_state_ = state;
  }

private:
  bool UpdateCpuToGpuData(const void *data, size_t size, size_t offset);
  bool UpdateStagedData(const void *data, size_t size, size_t offset);
  D3D12RHIDevice *device_ = nullptr;
  size_t size_ = 0;
  RHIBufferUsage usage_ = RHIBufferUsage::Storage;
  RHIMemoryClass memory_class_ = RHIMemoryClass::GpuOnly;
  uint32_t structure_stride_ = 0;
  D3D12MA::Allocation *allocation_ = nullptr;
  ComPtr<ID3D12Resource> resource_;
  mutable D3D12_RESOURCE_STATES native_state_ = D3D12_RESOURCE_STATE_COMMON;
};

} // namespace leisure::d3d12_detail
