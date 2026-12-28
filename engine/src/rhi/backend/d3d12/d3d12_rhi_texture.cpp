#include "d3d12_rhi_internal.h"
#include <cstring>

namespace leisure::d3d12_detail {

bool D3D12RHITexture::CreateViews() {
  if (HasFlag(usage_, RHITextureUsage::ColorAttachment) &&
      !CreateRenderTargetViews()) {
    return false;
  }
  if (HasFlag(usage_, RHITextureUsage::DepthAttachment) &&
      !CreateDepthStencilViews()) {
    return false;
  }
  if (HasFlag(usage_, RHITextureUsage::Sampled) &&
      !CreateShaderResourceView()) {
    return false;
  }
  if (HasFlag(usage_, RHITextureUsage::Storage) &&
      !CreateUnorderedAccessViews()) {
    return false;
  }
  return true;
}

bool D3D12RHITexture::CreateRenderTargetViews() {
  ID3D12Device *device = device_->NativeDevice();
  const size_t subresource_count =
      static_cast<size_t>(layers_) * mip_levels_;
  rtvs_.resize(subresource_count);
  for (uint32_t layer = 0; layer < layers_; ++layer) {
    for (uint32_t mip = 0; mip < mip_levels_; ++mip) {
      DescriptorAllocation allocation = device_->RTVArena().Allocate();
      if (!allocation) {
        return false;
      }
      D3D12_RENDER_TARGET_VIEW_DESC view{};
      view.Format = ToDXGIFormat(format_);
      if (layers_ > 1) {
        view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
        view.Texture2DArray.MipSlice = mip;
        view.Texture2DArray.FirstArraySlice = layer;
        view.Texture2DArray.ArraySize = 1;
      } else {
        view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        view.Texture2D.MipSlice = mip;
      }
      device->CreateRenderTargetView(resource_.Get(), &view, allocation.cpu);
      rtvs_[SubresourceIndex(layer, mip)] = allocation;
    }
  }
  return true;
}

bool D3D12RHITexture::CreateDepthStencilViews() {
  ID3D12Device *device = device_->NativeDevice();
  const size_t subresource_count =
      static_cast<size_t>(layers_) * mip_levels_;
  dsvs_.resize(subresource_count);
  read_only_dsvs_.resize(subresource_count);
  for (uint32_t layer = 0; layer < layers_; ++layer) {
    for (uint32_t mip = 0; mip < mip_levels_; ++mip) {
      DescriptorAllocation allocation = device_->DSVArena().Allocate();
      if (!allocation) {
        return false;
      }
      D3D12_DEPTH_STENCIL_VIEW_DESC view{};
      view.Format = DXGI_FORMAT_D32_FLOAT;
      if (layers_ > 1) {
        view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
        view.Texture2DArray.MipSlice = mip;
        view.Texture2DArray.FirstArraySlice = layer;
        view.Texture2DArray.ArraySize = 1;
      } else {
        view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        view.Texture2D.MipSlice = mip;
      }
      device->CreateDepthStencilView(resource_.Get(), &view, allocation.cpu);
      dsvs_[SubresourceIndex(layer, mip)] = allocation;
      auto read_only = device_->DSVArena().Allocate();
      if (!read_only) return false;
      view.Flags = D3D12_DSV_FLAG_READ_ONLY_DEPTH;
      device->CreateDepthStencilView(resource_.Get(), &view, read_only.cpu);
      read_only_dsvs_[SubresourceIndex(layer, mip)] = read_only;
    }
  }
  return true;
}

bool D3D12RHITexture::CreateShaderResourceView() {
  ID3D12Device *device = device_->NativeDevice();
  srv_ = device_->ResourceViewArena().Allocate();
  if (!srv_) {
    return false;
  }
  D3D12_SHADER_RESOURCE_VIEW_DESC view{};
  view.Format = format_ == RHIFormat::D32_SFLOAT
                    ? DXGI_FORMAT_R32_FLOAT
                    : ToDXGIFormat(format_);
  view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
  if (cube_compatible_ && layers_ == 6) {
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
    view.TextureCube.MipLevels = mip_levels_;
  } else if (layers_ > 1) {
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    view.Texture2DArray.MipLevels = mip_levels_;
    view.Texture2DArray.ArraySize = layers_;
  } else {
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels = mip_levels_;
  }
  device->CreateShaderResourceView(resource_.Get(), &view, srv_.cpu);
  return true;
}

bool D3D12RHITexture::CreateUnorderedAccessViews() {
  ID3D12Device *device = device_->NativeDevice();
  const size_t subresource_count =
      static_cast<size_t>(layers_) * mip_levels_;
  uavs_.resize(subresource_count);
  for (uint32_t layer = 0; layer < layers_; ++layer) {
    for (uint32_t mip = 0; mip < mip_levels_; ++mip) {
      DescriptorAllocation allocation =
          device_->ResourceViewArena().Allocate();
      if (!allocation) {
        return false;
      }
      D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
      view.Format = ToDXGIFormat(format_);
      if (layers_ > 1) {
        view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
        view.Texture2DArray.MipSlice = mip;
        view.Texture2DArray.FirstArraySlice = layer;
        view.Texture2DArray.ArraySize = 1;
      } else {
        view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        view.Texture2D.MipSlice = mip;
      }
      device->CreateUnorderedAccessView(resource_.Get(), nullptr, &view,
                                        allocation.cpu);
      uavs_[SubresourceIndex(layer, mip)] = allocation;
    }
  }
  return true;
}

D3D12TextureUpload::D3D12TextureUpload(D3D12RHIDevice *device,
                                       const RHITextureDataDesc &desc)
    : texture_(std::make_unique<D3D12RHITexture>(device, desc)) {
  if (!texture_->IsValid()) {
    return;
  }
  if (desc.subresources.empty()) {
    status_ = RHITextureUploadStatus::Complete;
    return;
  }
  submission_ = texture_->SubmitUpload(desc.subresources, staging_);
  if (submission_) {
    status_ = RHITextureUploadStatus::InProgress;
  }
}

RHITextureUploadStatus D3D12TextureUpload::Poll() {
  if (status_ != RHITextureUploadStatus::InProgress) {
    return status_;
  }
  const uint64_t completed = submission_->CompletedValue();
  if (completed == 0) {
    return status_;
  }
  status_ = completed == UINT64_MAX ? RHITextureUploadStatus::Failed
                                    : RHITextureUploadStatus::Complete;
  submission_.reset();
  return status_;
}

bool D3D12TextureUpload::Wait() {
  if (submission_ && !submission_->Wait()) {
    return false;
  }
  return Poll() == RHITextureUploadStatus::Complete;
}

std::unique_ptr<IRHITexture> D3D12TextureUpload::TakeTexture() {
  if (status_ != RHITextureUploadStatus::Complete) {
    return nullptr;
  }
  return std::move(texture_);
}

std::unique_ptr<D3D12ImmediateSubmission> D3D12RHITexture::SubmitUpload(
    const std::vector<RHITextureSubresourceData> &subresources,
    TemporaryResource &staging) {
  const D3D12_RESOURCE_DESC resource_desc = resource_->GetDesc();
  D3D12UploadLayout layout;
  if (!BuildUploadLayout(subresources, resource_desc, &layout)) {
    return nullptr;
  }
  if (!CreateTemporaryBuffer(device_, static_cast<size_t>(layout.total_size),
                             D3D12_HEAP_TYPE_UPLOAD,
                             D3D12_RESOURCE_STATE_GENERIC_READ, &staging)) {
    return nullptr;
  }
  if (!StageUploadRows(subresources, layout, staging.resource.Get())) {
    return nullptr;
  }
  auto submission = device_->SubmitImmediate([&](ID3D12GraphicsCommandList *list) {
    return RecordUploadCopyCommands(list, layout, staging.resource.Get());
  });
  if (!submission) {
    return nullptr;
  }
  std::fill(states_.begin(), states_.end(), RHITextureState::ShaderRead);
  for (const auto &source : subresources) {
    MarkInitialized(source.array_layer, source.mip_level);
  }
  return submission;
}

bool D3D12RHITexture::BuildUploadLayout(
    const std::vector<RHITextureSubresourceData> &subresources,
    const D3D12_RESOURCE_DESC &resource_desc,
    D3D12UploadLayout *layout) const {
  layout->footprints.resize(subresources.size());
  std::vector<UINT> row_counts(subresources.size());
  std::vector<UINT64> row_sizes(subresources.size());
  layout->native_indices.clear();
  layout->native_indices.reserve(subresources.size());
  for (const auto &source : subresources) {
    if (!source.data || source.array_layer >= layers_ ||
        source.mip_level >= mip_levels_) {
      return false;
    }
    layout->native_indices.push_back(
        NativeSubresource(source.array_layer, source.mip_level));
  }

  UINT64 cursor = 0;
  for (size_t i = 0; i < subresources.size(); ++i) {
    UINT64 required = 0;
    device_->NativeDevice()->GetCopyableFootprints(
        &resource_desc, layout->native_indices[i], 1, cursor,
        &layout->footprints[i],
        &row_counts[i], &row_sizes[i], &required);
    cursor = layout->footprints[i].Offset + required;
  }
  layout->total_size = cursor;
  return true;
}

bool D3D12RHITexture::StageUploadRows(
    const std::vector<RHITextureSubresourceData> &subresources,
    const D3D12UploadLayout &layout, ID3D12Resource *upload_resource) const {
  uint8_t *mapped = nullptr;
  D3D12_RANGE read_range{0, 0};
  if (FAILED(upload_resource->Map(0, &read_range,
                                  reinterpret_cast<void **>(&mapped)))) {
    return false;
  }
  for (size_t i = 0; i < subresources.size(); ++i) {
    const auto &source = subresources[i];
    const uint32_t width = source.width != 0
                               ? source.width
                               : std::max(1u, width_ >> source.mip_level);
    const uint32_t height = source.height != 0
                                ? source.height
                                : std::max(1u, height_ >> source.mip_level);
    const size_t tight_row_bytes =
        IsBlockCompressed(format_)
            ? static_cast<size_t>((width + 3u) / 4u) *
                  FormatBytesPerBlock(format_)
            : static_cast<size_t>(width) * FormatBytesPerBlock(format_);
    const uint32_t rows =
        IsBlockCompressed(format_) ? (height + 3u) / 4u : height;
    if (source.data_size != 0 &&
        source.data_size < tight_row_bytes * rows) {
      upload_resource->Unmap(0, nullptr);
      return false;
    }
    auto *destination = mapped + layout.footprints[i].Offset;
    const auto *source_bytes = static_cast<const uint8_t *>(source.data);
    for (uint32_t row = 0; row < rows; ++row) {
      std::memcpy(destination +
                      static_cast<size_t>(row) *
                          layout.footprints[i].Footprint.RowPitch,
                  source_bytes + static_cast<size_t>(row) * tight_row_bytes,
                  tight_row_bytes);
    }
  }
  upload_resource->Unmap(0, nullptr);

  return true;
}

bool D3D12RHITexture::RecordUploadCopyCommands(
    ID3D12GraphicsCommandList *list, const D3D12UploadLayout &layout,
    ID3D12Resource *upload_resource) const {
  D3D12_RESOURCE_BARRIER to_copy{};
  to_copy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  to_copy.Transition.pResource = resource_.Get();
  to_copy.Transition.StateBefore = D3D12_RESOURCE_STATE_COMMON;
  to_copy.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
  to_copy.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
  list->ResourceBarrier(1, &to_copy);
  for (size_t i = 0; i < layout.native_indices.size(); ++i) {
    D3D12_TEXTURE_COPY_LOCATION destination{};
    destination.pResource = resource_.Get();
    destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    destination.SubresourceIndex = layout.native_indices[i];
    D3D12_TEXTURE_COPY_LOCATION source{};
    source.pResource = upload_resource;
    source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    source.PlacedFootprint = layout.footprints[i];
    list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
  }
  D3D12_RESOURCE_BARRIER to_read = to_copy;
  to_read.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
  to_read.Transition.StateAfter =
      D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
      D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  list->ResourceBarrier(1, &to_read);
  return true;
}

void D3D12RHITexture::RecordReadbackCopyCommands(
    ID3D12GraphicsCommandList *list, uint32_t subresource,
    D3D12_RESOURCE_STATES before,
    const D3D12_PLACED_SUBRESOURCE_FOOTPRINT &footprint,
    ID3D12Resource *readback_resource) const {
  if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = resource_.Get();
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    barrier.Transition.Subresource = subresource;
    list->ResourceBarrier(1, &barrier);
  }
  D3D12_TEXTURE_COPY_LOCATION destination{};
  destination.pResource = readback_resource;
  destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  destination.PlacedFootprint = footprint;
  D3D12_TEXTURE_COPY_LOCATION source{};
  source.pResource = resource_.Get();
  source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  source.SubresourceIndex = subresource;
  list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
  if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = resource_.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
    barrier.Transition.StateAfter = before;
    barrier.Transition.Subresource = subresource;
    list->ResourceBarrier(1, &barrier);
  }
}

bool D3D12RHITexture::CopyReadbackRows(
    ID3D12Resource *readback_resource,
    const D3D12_PLACED_SUBRESOURCE_FOOTPRINT &footprint, UINT64 total_size,
    void *out_data, uint32_t rows, size_t tight_row_bytes,
    size_t destination_row_bytes) const {
  const uint8_t *mapped = nullptr;
  D3D12_RANGE read_range{0, static_cast<SIZE_T>(total_size)};
  if (FAILED(readback_resource->Map(
          0, &read_range,
          reinterpret_cast<void **>(const_cast<uint8_t **>(&mapped))))) {
    return false;
  }
  auto *destination = static_cast<uint8_t *>(out_data);
  for (uint32_t row = 0; row < rows; ++row) {
    std::memcpy(destination + static_cast<size_t>(row) * destination_row_bytes,
                mapped + footprint.Offset +
                    static_cast<size_t>(row) * footprint.Footprint.RowPitch,
                tight_row_bytes);
  }
  D3D12_RANGE written{0, 0};
  readback_resource->Unmap(0, &written);
  return true;
}

bool D3D12RHITexture::ReadData(void *out_data, size_t data_size,
                               size_t row_bytes, uint32_t layer,
                               uint32_t mip_level) const {
  if (!IsValid() || !out_data ||
      !HasFlag(usage_, RHITextureUsage::TransferSrc) || layer >= layers_ ||
      mip_level >= mip_levels_) {
    return false;
  }
  const uint32_t width = std::max(1u, width_ >> mip_level);
  const uint32_t height = std::max(1u, height_ >> mip_level);
  const size_t tight_row_bytes =
      IsBlockCompressed(format_)
          ? static_cast<size_t>((width + 3u) / 4u) *
                FormatBytesPerBlock(format_)
          : static_cast<size_t>(width) * FormatBytesPerBlock(format_);
  const uint32_t rows =
      IsBlockCompressed(format_) ? (height + 3u) / 4u : height;
  const size_t destination_row_bytes =
      row_bytes == 0 ? tight_row_bytes : row_bytes;
  if (destination_row_bytes < tight_row_bytes ||
      data_size < destination_row_bytes * rows) {
    return false;
  }

  D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
  UINT row_count = 0;
  UINT64 row_size = 0;
  UINT64 total_size = 0;
  const D3D12_RESOURCE_DESC resource_desc = resource_->GetDesc();
  const uint32_t subresource = NativeSubresource(layer, mip_level);
  device_->NativeDevice()->GetCopyableFootprints(
      &resource_desc, subresource, 1, 0, &footprint, &row_count, &row_size,
      &total_size);
  TemporaryResource readback;
  if (!CreateTemporaryBuffer(device_, static_cast<size_t>(total_size),
                             D3D12_HEAP_TYPE_READBACK,
                             D3D12_RESOURCE_STATE_COPY_DEST, &readback)) {
    return false;
  }
  const RHITextureState logical_state = GetState(layer, mip_level);
  const D3D12_RESOURCE_STATES before = ToD3D12TextureState(logical_state);
  if (!device_->ExecuteImmediate([&](ID3D12GraphicsCommandList *list) {
        RecordReadbackCopyCommands(list, subresource, before, footprint,
                                   readback.resource.Get());
        return true;
      })) {
    return false;
  }
  return CopyReadbackRows(readback.resource.Get(), footprint, total_size,
                          out_data, rows, tight_row_bytes,
                          destination_row_bytes);
}


} // namespace leisure::d3d12_detail
