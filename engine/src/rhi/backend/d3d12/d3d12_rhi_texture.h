#pragma once

#include "d3d12_rhi_buffer.h"

namespace leisure::d3d12_detail {

class D3D12RHITexture final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHITexture,
                              IRHITexture> {
public:
  D3D12RHITexture(D3D12RHIDevice *device, const RHITextureDataDesc &desc)
      : device_(device), width_(desc.width), height_(desc.height),
        layers_(std::max(1u, desc.layers)),
        mip_levels_(std::max(1u, desc.mip_levels)), format_(desc.format),
        usage_(desc.usage), cube_compatible_(desc.cube_compatible) {
    if (!device_ || width_ == 0 || height_ == 0 ||
        ToDXGIFormat(format_) == DXGI_FORMAT_UNKNOWN) {
      return;
    }
    states_.assign(static_cast<size_t>(layers_) * mip_levels_,
                   RHITextureState::Undefined);
    initialized_.assign(static_cast<size_t>(layers_) * mip_levels_, false);

    D3D12_RESOURCE_DESC resource_desc{};
    resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    resource_desc.Width = width_;
    resource_desc.Height = height_;
    resource_desc.DepthOrArraySize = static_cast<UINT16>(layers_);
    resource_desc.MipLevels = static_cast<UINT16>(mip_levels_);
    resource_desc.Format = format_ == RHIFormat::D32_SFLOAT
                               ? DXGI_FORMAT_R32_TYPELESS
                               : ToDXGIFormat(format_);
    resource_desc.SampleDesc.Count = 1;
    resource_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    if (HasFlag(usage_, RHITextureUsage::ColorAttachment)) {
      resource_desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    }
    if (HasFlag(usage_, RHITextureUsage::DepthAttachment)) {
      resource_desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    }
    if (HasFlag(usage_, RHITextureUsage::Storage)) {
      resource_desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    }

    D3D12MA::ALLOCATION_DESC allocation_desc{};
    allocation_desc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_CLEAR_VALUE optimized_clear{};
    const D3D12_CLEAR_VALUE *optimized_clear_ptr = nullptr;
    if (desc.optimized_clear_value) {
      if (HasFlag(usage_, RHITextureUsage::DepthAttachment)) {
        optimized_clear.Format = DXGI_FORMAT_D32_FLOAT;
        optimized_clear.DepthStencil.Depth =
            desc.optimized_clear_value->depth;
        optimized_clear.DepthStencil.Stencil = static_cast<UINT8>(
            std::min(desc.optimized_clear_value->stencil, 255u));
        optimized_clear_ptr = &optimized_clear;
      } else if (HasFlag(usage_, RHITextureUsage::ColorAttachment)) {
        optimized_clear.Format = ToDXGIFormat(format_);
        std::copy(desc.optimized_clear_value->color.begin(),
                  desc.optimized_clear_value->color.end(),
                  optimized_clear.Color);
        optimized_clear_ptr = &optimized_clear;
      }
    }
    if (!device_->CreateAllocatedResource(
            allocation_desc, resource_desc, D3D12_RESOURCE_STATE_COMMON,
            &allocation_, resource_.ReleaseAndGetAddressOf(),
            optimized_clear_ptr)) {
      return;
    }

    if (!CreateViews()) {
      resource_.Reset();
      allocation_->Release();
      allocation_ = nullptr;
      return;
    }
  }

  ~D3D12RHITexture() override {
    resource_.Reset();
    if (allocation_) {
      allocation_->Release();
    }
  }

  uint32_t GetWidth() const override { return width_; }
  uint32_t GetHeight() const override { return height_; }
  RHIFormat GetFormat() const override { return format_; }
  bool IsValid() const override { return resource_ && allocation_; }
  uint32_t GetLayerCount() const override { return layers_; }
  uint32_t GetMipLevels() const override { return mip_levels_; }
  RHITextureState GetState(uint32_t layer, uint32_t mip_level) const override {
    const size_t index = SubresourceIndex(layer, mip_level);
    return index < states_.size() ? states_[index]
                                  : RHITextureState::Undefined;
  }
  void SetState(RHITextureState state, uint32_t layer,
                uint32_t mip_level) override {
    const size_t index = SubresourceIndex(layer, mip_level);
    if (index < states_.size()) {
      states_[index] = state;
    }
  }
  bool ReadData(void *out_data, size_t data_size, size_t row_bytes,
                uint32_t layer, uint32_t mip_level) const override;

  ID3D12Resource *NativeResource() const { return resource_.Get(); }
  bool SupportsReadback() const { return HasFlag(usage_, RHITextureUsage::TransferSrc); }
  uint32_t NativeSubresource(uint32_t layer, uint32_t mip) const {
    return mip + layer * mip_levels_;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE RTV(uint32_t layer = 0,
                                  uint32_t mip = 0) const {
    const size_t index = SubresourceIndex(layer, mip);
    return index < rtvs_.size() ? rtvs_[index].cpu
                                : D3D12_CPU_DESCRIPTOR_HANDLE{};
  }
  D3D12_CPU_DESCRIPTOR_HANDLE DSV(uint32_t layer = 0,
                                  uint32_t mip = 0, bool read_only = false) const {
    const size_t index = SubresourceIndex(layer, mip);
    const auto &views = read_only ? read_only_dsvs_ : dsvs_;
    return index < views.size() ? views[index].cpu
                                : D3D12_CPU_DESCRIPTOR_HANDLE{};
  }
  D3D12_CPU_DESCRIPTOR_HANDLE SRV() const { return srv_.cpu; }
  D3D12_CPU_DESCRIPTOR_HANDLE UAV(uint32_t layer = 0,
                                  uint32_t mip = 0) const {
    const size_t index = SubresourceIndex(layer, mip);
    return index < uavs_.size() ? uavs_[index].cpu
                                : D3D12_CPU_DESCRIPTOR_HANDLE{};
  }
  bool HasSRV() const { return static_cast<bool>(srv_); }
  bool IsInitialized(uint32_t layer = 0, uint32_t mip = 0) const {
    const size_t index = SubresourceIndex(layer, mip);
    return index < initialized_.size() && initialized_[index];
  }
  void MarkInitialized(uint32_t layer = 0, uint32_t mip = 0) {
    const size_t index = SubresourceIndex(layer, mip);
    if (index < initialized_.size()) {
      initialized_[index] = true;
    }
  }

private:
  friend class D3D12TextureUpload;
  size_t SubresourceIndex(uint32_t layer, uint32_t mip) const {
    if (layer >= layers_ || mip >= mip_levels_) {
      return states_.size();
    }
    return static_cast<size_t>(layer) * mip_levels_ + mip;
  }
  bool CreateViews();
  std::unique_ptr<D3D12ImmediateSubmission> SubmitUpload(
      const std::vector<RHITextureSubresourceData> &subresources,
      TemporaryResource &staging);
  struct D3D12UploadLayout {
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints;
    std::vector<uint32_t> native_indices;
    UINT64 total_size = 0;
  };
  bool BuildUploadLayout(
      const std::vector<RHITextureSubresourceData> &subresources,
      const D3D12_RESOURCE_DESC &resource_desc,
      D3D12UploadLayout *layout) const;
  bool StageUploadRows(
      const std::vector<RHITextureSubresourceData> &subresources,
      const D3D12UploadLayout &layout,
      ID3D12Resource *upload_resource) const;
  bool RecordUploadCopyCommands(
      ID3D12GraphicsCommandList *list, const D3D12UploadLayout &layout,
      ID3D12Resource *upload_resource) const;
  bool CreateRenderTargetViews();
  bool CreateDepthStencilViews();
  bool CreateShaderResourceView();
  bool CreateUnorderedAccessViews();
  void RecordReadbackCopyCommands(
      ID3D12GraphicsCommandList *list, uint32_t subresource,
      D3D12_RESOURCE_STATES before,
      const D3D12_PLACED_SUBRESOURCE_FOOTPRINT &footprint,
      ID3D12Resource *readback_resource) const;
  bool CopyReadbackRows(
      ID3D12Resource *readback_resource,
      const D3D12_PLACED_SUBRESOURCE_FOOTPRINT &footprint, UINT64 total_size,
      void *out_data, uint32_t rows, size_t tight_row_bytes,
      size_t destination_row_bytes) const;

  D3D12RHIDevice *device_ = nullptr;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  uint32_t layers_ = 1;
  uint32_t mip_levels_ = 1;
  RHIFormat format_ = RHIFormat::Undefined;
  RHITextureUsage usage_ = RHITextureUsage::Sampled;
  bool cube_compatible_ = false;
  D3D12MA::Allocation *allocation_ = nullptr;
  ComPtr<ID3D12Resource> resource_;
  std::vector<RHITextureState> states_;
  std::vector<bool> initialized_;
  std::vector<DescriptorAllocation> rtvs_;
  std::vector<DescriptorAllocation> dsvs_;
  std::vector<DescriptorAllocation> read_only_dsvs_;
  std::vector<DescriptorAllocation> uavs_;
  DescriptorAllocation srv_;
};

class D3D12TextureUpload final : public IRHITextureUpload {
public:
  D3D12TextureUpload(D3D12RHIDevice *device, const RHITextureDataDesc &desc);
  RHITextureUploadStatus Poll() override;
  std::unique_ptr<IRHITexture> TakeTexture() override;
  bool Wait();

private:
  std::unique_ptr<D3D12RHITexture> texture_;
  TemporaryResource staging_;
  // Destroy the submission first so cancellation cannot free a live copy.
  std::unique_ptr<D3D12ImmediateSubmission> submission_;
  RHITextureUploadStatus status_ = RHITextureUploadStatus::Failed;
};

void RecordTextureTransition(ID3D12GraphicsCommandList *list,
                             D3D12RHITexture *texture, uint32_t layer,
                             uint32_t mip, RHITextureState after);
void DiscardTextureSubresource(ID3D12GraphicsCommandList *list,
                               D3D12RHITexture *texture, uint32_t layer = 0,
                               uint32_t mip = 0);

} // namespace leisure::d3d12_detail
