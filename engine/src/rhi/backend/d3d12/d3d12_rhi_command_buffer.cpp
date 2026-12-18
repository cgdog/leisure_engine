#include "d3d12_rhi_internal.h"
#include "rhi/image_readback.h"
#include "leisure/core/logger.h"

namespace leisure::d3d12_detail {

namespace {
class FrameImageReadback final : public IRHIImageReadback {
public:
  TemporaryResource storage;
  detail::ImageReadbackLayout layout;
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
  UINT64 bytes = 0;

  bool Read(RHISwapchainCapture &out) override {
    void *mapped = nullptr;
    const D3D12_RANGE range{static_cast<SIZE_T>(footprint.Offset),
                            static_cast<SIZE_T>(bytes)};
    if (FAILED(storage.resource->Map(0, &range, &mapped)))
      return false;
    const bool ok = mapped && layout.Copy(
        static_cast<const uint8_t *>(mapped) + footprint.Offset,
        static_cast<size_t>(bytes - footprint.Offset),
        footprint.Footprint.RowPitch, out);
    const D3D12_RANGE written{0, 0};
    storage.resource->Unmap(0, &written);
    return ok;
  }
};
} // namespace

std::unique_ptr<IRHIImageReadback> D3D12RHICommandBuffer::RecordImageReadback(
    const RHIImageReadbackSource &source) {
  if (!recording_ || desc_.level != RHICommandBufferLevel::Primary ||
      active_swapchain_ || !active_color_textures_.empty() || active_depth_texture_ ||
      bool(source.texture) == bool(source.swapchain))
    return {};
  auto copy = std::make_unique<FrameImageReadback>();
  ID3D12Resource *image = nullptr;
  if (source.swapchain) {
    auto *sc = AsD3D12<D3D12RHISwapchain>(source.swapchain);
    if (!sc || source.image_index >= sc->GetImageCount() ||
        sc->State(source.image_index) != RHITextureState::Present ||
        !copy->layout.Set(sc->GetWidth(), sc->GetHeight(), sc->GetColorFormat()))
      return {};
    image = sc->Backbuffer(source.image_index);
  } else {
    auto *tex = AsD3D12<D3D12RHITexture>(source.texture);
    if (!tex || !tex->SupportsReadback() || tex->GetLayerCount() != 1 ||
        tex->GetMipLevels() != 1 || tex->GetState(0, 0) != RHITextureState::CopySource ||
        !copy->layout.Set(tex->GetWidth(), tex->GetHeight(), tex->GetFormat()))
      return {};
    image = tex->NativeResource();
  }
  if (!image)
    return {};
  const auto desc = image->GetDesc();
  device_->NativeDevice()->GetCopyableFootprints(
      &desc, 0, 1, 0, &copy->footprint, nullptr, nullptr, &copy->bytes);
  if (!copy->bytes || copy->bytes == UINT64_MAX ||
      !CreateTemporaryBuffer(device_, static_cast<size_t>(copy->bytes),
                             D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST,
                             &copy->storage))
    return {};

  D3D12_RESOURCE_BARRIER barrier{};
  barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
  barrier.Transition.pResource = image;
  barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
  barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
  if (source.swapchain)
    list_->ResourceBarrier(1, &barrier);
  D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
  dst.pResource = copy->storage.resource.Get();
  dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
  dst.PlacedFootprint = copy->footprint;
  src.pResource = image;
  src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
  list_->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
  if (source.swapchain) {
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list_->ResourceBarrier(1, &barrier);
  }
  return copy;
}

std::unique_ptr<IRHICommandBuffer> D3D12RHIDevice::CreateCommandBuffer(
    const RHICommandBufferDesc &desc) {
  auto result = std::make_unique<D3D12RHICommandBuffer>(this, desc);
  return result->NativeList() ? std::move(result) : nullptr;
}
bool D3D12RHICommandBuffer::BeginSwapchainRendering(
    IRHISwapchain *swapchain, uint32_t image_index, const float *clear_color,
    bool use_depth_attachment, RHIRenderingContents contents) {
  RHIAttachmentOps color_ops = RHIAttachmentOps::LoadStore();
  if (clear_color) {
    color_ops = RHIAttachmentOps::ClearColorStore(
        clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
  }
  return BeginSwapchainRendering(
      swapchain, image_index, color_ops, use_depth_attachment,
      RHIAttachmentOps::ClearDepthStore(1.0f), contents);
}

bool D3D12RHICommandBuffer::BeginSwapchainRendering(
    IRHISwapchain *swapchain, uint32_t image_index,
    const RHIAttachmentOps &color_ops, bool use_depth_attachment,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  auto *native = AsD3D12<D3D12RHISwapchain>(swapchain);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !native || !native->IsValid() ||
      image_index >= native->GetImageCount() ||
      native->State(image_index) != RHITextureState::ColorAttachment) {
    return false;
  }
  active_color_textures_.clear();
  active_depth_texture_ = nullptr;
  active_swapchain_ = native;
  active_swapchain_image_ = image_index;
  active_swapchain_rtv_ = native->RTV(image_index);
  active_rendering_contents_ = contents;
  discard_swapchain_color_on_end_ =
      color_ops.store_op == RHIAttachmentStoreOp::DontCare;
  discard_swapchain_depth_on_end_ =
      depth_ops.store_op == RHIAttachmentStoreOp::DontCare;

  const bool bind_depth = use_depth_attachment && swapchain_depth_enabled_;
  D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
  if (bind_depth) {
    if (!native->DepthResource() || native->DSV().ptr == 0) {
      return false;
    }
    const D3D12_RESOURCE_STATES before =
        ToD3D12TextureState(native->DepthState());
    if (before != D3D12_RESOURCE_STATE_DEPTH_WRITE) {
      D3D12_RESOURCE_BARRIER barrier{};
      barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
      barrier.Transition.pResource = native->DepthResource();
      barrier.Transition.StateBefore = before;
      barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_DEPTH_WRITE;
      barrier.Transition.Subresource = 0;
      list_->ResourceBarrier(1, &barrier);
      native->SetDepthState(RHITextureState::DepthWrite);
    }
    dsv = native->DSV();
  }
  list_->OMSetRenderTargets(1, &active_swapchain_rtv_, FALSE,
                            bind_depth ? &dsv : nullptr);
  if (color_ops.load_op == RHIAttachmentLoadOp::Clear) {
    list_->ClearRenderTargetView(active_swapchain_rtv_,
                                 color_ops.clear_value.color.data(), 0,
                                 nullptr);
  } else if (color_ops.load_op == RHIAttachmentLoadOp::DontCare) {
    list_->DiscardResource(native->Backbuffer(image_index), nullptr);
  }
  if (bind_depth) {
    if (depth_ops.load_op == RHIAttachmentLoadOp::Clear) {
      list_->ClearDepthStencilView(
          dsv, D3D12_CLEAR_FLAG_DEPTH, depth_ops.clear_value.depth,
          static_cast<UINT8>(depth_ops.clear_value.stencil), 0, nullptr);
    } else if (depth_ops.load_op == RHIAttachmentLoadOp::DontCare) {
      list_->DiscardResource(native->DepthResource(), nullptr);
    }
  } else {
    discard_swapchain_depth_on_end_ = false;
  }
  return true;
}

bool D3D12RHICommandBuffer::EndSwapchainRendering(IRHISwapchain *swapchain,
                                                   uint32_t image_index) {
  auto *native = AsD3D12<D3D12RHISwapchain>(swapchain);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      native != active_swapchain_ ||
      image_index != active_swapchain_image_) {
    return false;
  }
  if (discard_swapchain_color_on_end_) {
    list_->DiscardResource(native->Backbuffer(image_index), nullptr);
  }
  if (discard_swapchain_depth_on_end_) {
    list_->DiscardResource(native->DepthResource(), nullptr);
  }
  active_swapchain_ = nullptr;
  active_swapchain_rtv_ = {};
  discard_swapchain_color_on_end_ = false;
  discard_swapchain_depth_on_end_ = false;
  active_rendering_contents_ = RHIRenderingContents::Inline;
  return true;
}

bool D3D12RHICommandBuffer::ExecuteSecondaryCommandBuffers(
    const std::vector<IRHICommandBuffer *> &command_buffers) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      active_rendering_contents_ !=
          RHIRenderingContents::SecondaryCommandBuffers ||
      command_buffers.empty()) {
    return false;
  }
  for (IRHICommandBuffer *command_buffer : command_buffers) {
    auto *secondary = AsD3D12<D3D12RHICommandBuffer>(command_buffer);
    if (!secondary || secondary->device_ != device_ ||
        secondary->GetLevel() != RHICommandBufferLevel::Secondary ||
        !secondary->IsClosed()) {
      return false;
    }
  }
  for (IRHICommandBuffer *command_buffer : command_buffers) {
    auto *secondary = static_cast<D3D12RHICommandBuffer *>(command_buffer);
    if (secondary->has_bundle_viewport_) {
      list_->RSSetViewports(1, &secondary->bundle_viewport_);
    }
    if (secondary->has_bundle_scissor_) {
      list_->RSSetScissorRects(1, &secondary->bundle_scissor_);
    }
    if (secondary->bundle_descriptor_heap_count_ > 0) {
      list_->SetDescriptorHeaps(secondary->bundle_descriptor_heap_count_,
                                secondary->bundle_descriptor_heaps_.data());
    }
    list_->ExecuteBundle(secondary->NativeList());
  }
  return true;
}

void D3D12RHICommandBuffer::SetSwapchainDepthAttachment(
    IRHISwapchain *swapchain, bool enabled) {
  if (desc_.level != RHICommandBufferLevel::Primary) {
    return;
  }
  if (!swapchain) {
    swapchain_depth_enabled_ = enabled;
    return;
  }
  swapchain_depth_enabled_ =
      AsD3D12<D3D12RHISwapchain>(swapchain) != nullptr && enabled;
}

void RecordTextureTransition(ID3D12GraphicsCommandList *list,
                             D3D12RHITexture *texture, uint32_t layer,
                             uint32_t mip, RHITextureState after) {
  const RHITextureState before = texture->GetState(layer, mip);
  const D3D12_RESOURCE_STATES native_before = ToD3D12TextureState(before);
  const D3D12_RESOURCE_STATES native_after = ToD3D12TextureState(after);
  if (native_before != native_after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = texture->NativeResource();
    barrier.Transition.StateBefore = native_before;
    barrier.Transition.StateAfter = native_after;
    barrier.Transition.Subresource = texture->NativeSubresource(layer, mip);
    list->ResourceBarrier(1, &barrier);
  } else if (native_after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = texture->NativeResource();
    list->ResourceBarrier(1, &barrier);
  }
  texture->SetState(after, layer, mip);
}

void DiscardTextureSubresource(ID3D12GraphicsCommandList *list,
                               D3D12RHITexture *texture, uint32_t layer,
                               uint32_t mip) {
  D3D12_DISCARD_REGION region{};
  region.FirstSubresource = texture->NativeSubresource(layer, mip);
  region.NumSubresources = 1;
  list->DiscardResource(texture->NativeResource(), &region);
}
bool D3D12RHICommandBuffer::Clear(const float clear_color[4]) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !clear_color ||
      (active_color_textures_.empty() && !active_swapchain_)) {
    return false;
  }
  if (active_swapchain_) {
    list_->ClearRenderTargetView(active_swapchain_rtv_, clear_color, 0,
                                 nullptr);
  }
  for (D3D12RHITexture *texture : active_color_textures_) {
    list_->ClearRenderTargetView(texture->RTV(), clear_color, 0, nullptr);
    texture->MarkInitialized();
  }
  return true;
}

bool D3D12RHICommandBuffer::BeginTextureRendering(
    IRHITexture *color_texture, IRHITexture *depth_texture, uint32_t width,
    uint32_t height, const float *clear_color, float clear_depth,
    RHIRenderingContents contents) {
  std::vector<IRHITexture *> colors;
  if (color_texture) {
    colors.push_back(color_texture);
  }
  RHIAttachmentOps color_ops = RHIAttachmentOps::LoadStore();
  if (clear_color) {
    color_ops = RHIAttachmentOps::ClearColorStore(
        clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
  }
  return BeginTextureRendering(
      colors, depth_texture, width, height, color_ops,
      RHIAttachmentOps::ClearDepthStore(clear_depth), contents);
}

bool D3D12RHICommandBuffer::BeginTextureRendering(
    IRHITexture *color_texture, IRHITexture *depth_texture, uint32_t width,
    uint32_t height, const RHIAttachmentOps &color_ops,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  std::vector<IRHITexture *> colors;
  if (color_texture) {
    colors.push_back(color_texture);
  }
  return BeginTextureRendering(colors, depth_texture, width, height, color_ops,
                               depth_ops, contents);
}

bool D3D12RHICommandBuffer::BeginTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture, uint32_t width, uint32_t height,
    const float *clear_color, float clear_depth,
    RHIRenderingContents contents) {
  RHIAttachmentOps color_ops = RHIAttachmentOps::LoadStore();
  if (clear_color) {
    color_ops = RHIAttachmentOps::ClearColorStore(
        clear_color[0], clear_color[1], clear_color[2], clear_color[3]);
  }
  return BeginTextureRendering(
      color_textures, depth_texture, width, height, color_ops,
      RHIAttachmentOps::ClearDepthStore(clear_depth), contents);
}

bool D3D12RHICommandBuffer::BeginTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture, uint32_t width, uint32_t height,
    const RHIAttachmentOps &color_ops, const RHIAttachmentOps &depth_ops,
    RHIRenderingContents contents) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      width == 0 || height == 0 ||
      color_textures.size() > D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT ||
      (color_textures.empty() && !depth_texture)) {
    return false;
  }
  active_color_textures_.clear();
  discard_texture_colors_on_end_ =
      color_ops.store_op == RHIAttachmentStoreOp::DontCare;
  discard_texture_depth_on_end_ =
      depth_ops.store_op == RHIAttachmentStoreOp::DontCare;
  active_rendering_contents_ = contents;
  std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> rtvs;
  rtvs.reserve(color_textures.size());
  for (IRHITexture *texture : color_textures) {
    auto *native = AsD3D12<D3D12RHITexture>(texture);
    if (!native || native->RTV().ptr == 0) {
      active_color_textures_.clear();
      return false;
    }
    RecordTextureTransition(list_.Get(), native, 0, 0,
                            RHITextureState::ColorAttachment);
    active_color_textures_.push_back(native);
    rtvs.push_back(native->RTV());
  }
  active_depth_texture_ = AsD3D12<D3D12RHITexture>(depth_texture);
  active_depth_layer_ = 0;
  if (depth_texture &&
      (!active_depth_texture_ || active_depth_texture_->DSV().ptr == 0)) {
    active_color_textures_.clear();
    active_depth_texture_ = nullptr;
    return false;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
  if (active_depth_texture_) {
    RecordTextureTransition(list_.Get(), active_depth_texture_, 0, 0,
                            depth_ops.depth_read_only ? RHITextureState::DepthRead : RHITextureState::DepthWrite);
    if (depth_ops.depth_read_only &&
        (depth_ops.load_op != RHIAttachmentLoadOp::Load ||
         depth_ops.store_op != RHIAttachmentStoreOp::Store ||
         !active_depth_texture_->IsInitialized())) return false;
    dsv = active_depth_texture_->DSV(0, 0, depth_ops.depth_read_only);
  }
  list_->OMSetRenderTargets(static_cast<UINT>(rtvs.size()), rtvs.data(), FALSE,
                            active_depth_texture_ ? &dsv : nullptr);

  for (size_t index = 0; index < active_color_textures_.size(); ++index) {
    D3D12RHITexture *texture = active_color_textures_[index];
    if (color_ops.load_op == RHIAttachmentLoadOp::Clear) {
      list_->ClearRenderTargetView(rtvs[index],
                                   color_ops.clear_value.color.data(), 0,
                                   nullptr);
    } else if (color_ops.load_op == RHIAttachmentLoadOp::DontCare ||
               !texture->IsInitialized()) {
      // Loading a newly allocated render target has no defined contents. A
      // discard establishes D3D12 initialization without inventing pixel data.
      DiscardTextureSubresource(list_.Get(), texture);
    }
    texture->MarkInitialized();
  }
  if (active_depth_texture_) {
    if (depth_ops.load_op == RHIAttachmentLoadOp::Clear) {
      list_->ClearDepthStencilView(
          dsv, D3D12_CLEAR_FLAG_DEPTH, depth_ops.clear_value.depth,
          static_cast<UINT8>(depth_ops.clear_value.stencil), 0, nullptr);
    } else if (depth_ops.load_op == RHIAttachmentLoadOp::DontCare ||
               !active_depth_texture_->IsInitialized()) {
      DiscardTextureSubresource(list_.Get(), active_depth_texture_);
    }
    active_depth_texture_->MarkInitialized();
  } else {
    discard_texture_depth_on_end_ = false;
  }
  return true;
}

bool D3D12RHICommandBuffer::EndTextureRendering(
    IRHITexture *color_texture, IRHITexture *depth_texture) {
  std::vector<IRHITexture *> colors;
  if (color_texture) {
    colors.push_back(color_texture);
  }
  return EndTextureRendering(colors, depth_texture);
}

bool D3D12RHICommandBuffer::EndTextureRendering(
    const std::vector<IRHITexture *> &color_textures,
    IRHITexture *depth_texture) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  for (IRHITexture *texture : color_textures) {
    auto *native = AsD3D12<D3D12RHITexture>(texture);
    if (!native) {
      return false;
    }
    if (discard_texture_colors_on_end_) {
      DiscardTextureSubresource(list_.Get(), native);
    }
    RecordTextureTransition(list_.Get(), native, 0, 0,
                            RHITextureState::ShaderRead);
  }
  if (depth_texture) {
    auto *native = AsD3D12<D3D12RHITexture>(depth_texture);
    if (!native) {
      return false;
    }
    if (discard_texture_depth_on_end_) {
      DiscardTextureSubresource(list_.Get(), native);
    }
    RecordTextureTransition(list_.Get(), native, 0, 0,
                            RHITextureState::DepthRead);
  }
  active_color_textures_.clear();
  active_depth_texture_ = nullptr;
  discard_texture_colors_on_end_ = false;
  discard_texture_depth_on_end_ = false;
  active_rendering_contents_ = RHIRenderingContents::Inline;
  return true;
}

bool D3D12RHICommandBuffer::BeginDepthRendering(IRHITexture *texture,
                                                 uint32_t layer,
                                                 uint32_t width,
                                                 uint32_t height,
                                                 float clear_depth,
                                                 RHIRenderingContents contents) {
  return BeginDepthRendering(
      texture, layer, width, height,
      RHIAttachmentOps::ClearDepthStore(clear_depth), contents);
}

bool D3D12RHICommandBuffer::BeginDepthRendering(
    IRHITexture *texture, uint32_t layer, uint32_t width, uint32_t height,
    const RHIAttachmentOps &depth_ops, RHIRenderingContents contents) {
  auto *native = AsD3D12<D3D12RHITexture>(texture);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ || !native ||
      width == 0 || height == 0 ||
      layer >= native->GetLayerCount() || native->DSV(layer).ptr == 0) {
    return false;
  }
  active_color_textures_.clear();
  active_depth_texture_ = native;
  active_depth_layer_ = layer;
  discard_texture_colors_on_end_ = false;
  discard_texture_depth_on_end_ =
      depth_ops.store_op == RHIAttachmentStoreOp::DontCare;
  active_rendering_contents_ = contents;
  RecordTextureTransition(list_.Get(), native, layer, 0,
                          RHITextureState::DepthWrite);
  D3D12_CPU_DESCRIPTOR_HANDLE dsv = native->DSV(layer);
  list_->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
  if (depth_ops.load_op == RHIAttachmentLoadOp::Clear) {
    list_->ClearDepthStencilView(
        dsv, D3D12_CLEAR_FLAG_DEPTH, depth_ops.clear_value.depth,
        static_cast<UINT8>(depth_ops.clear_value.stencil), 0, nullptr);
  } else if (depth_ops.load_op == RHIAttachmentLoadOp::DontCare ||
             !native->IsInitialized(layer)) {
    DiscardTextureSubresource(list_.Get(), native, layer);
  }
  native->MarkInitialized(layer);
  return true;
}

bool D3D12RHICommandBuffer::EndDepthRendering(IRHITexture *texture,
                                               uint32_t layer) {
  auto *native = AsD3D12<D3D12RHITexture>(texture);
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ || !native ||
      layer >= native->GetLayerCount()) {
    return false;
  }
  if (discard_texture_depth_on_end_) {
    DiscardTextureSubresource(list_.Get(), native, layer);
  }
  RecordTextureTransition(list_.Get(), native, layer, 0,
                          RHITextureState::DepthRead);
  active_depth_texture_ = nullptr;
  discard_texture_depth_on_end_ = false;
  active_rendering_contents_ = RHIRenderingContents::Inline;
  return true;
}
bool D3D12RHICommandBuffer::AllocateTransient(
    uint32_t size, TransientAllocation *out) {
  if (!device_ || !out || size == 0) {
    return false;
  }
  constexpr size_t kAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
  constexpr size_t kDefaultPageSize = 1024u * 1024u;
  const size_t allocation_size = (static_cast<size_t>(size) + kAlignment - 1) &
                                 ~(kAlignment - 1);
  for (auto &page : transient_pages_) {
    const size_t offset = (page->cursor + kAlignment - 1) & ~(kAlignment - 1);
    if (offset <= page->capacity &&
        allocation_size <= page->capacity - offset) {
      page->cursor = offset + allocation_size;
      out->cpu = page->mapped + offset;
      out->gpu = page->resource->GetGPUVirtualAddress() + offset;
      out->size = size;
      return true;
    }
  }

  auto page = std::make_unique<TransientPage>();
  page->capacity = std::max(kDefaultPageSize, allocation_size);
  D3D12_RESOURCE_DESC resource_desc{};
  resource_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
  resource_desc.Width = page->capacity;
  resource_desc.Height = 1;
  resource_desc.DepthOrArraySize = 1;
  resource_desc.MipLevels = 1;
  resource_desc.SampleDesc.Count = 1;
  resource_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
  D3D12MA::ALLOCATION_DESC allocation_desc{};
  allocation_desc.HeapType = D3D12_HEAP_TYPE_UPLOAD;
  if (!device_->CreateAllocatedResource(
          allocation_desc, resource_desc, D3D12_RESOURCE_STATE_GENERIC_READ,
          &page->allocation, page->resource.ReleaseAndGetAddressOf())) {
    return false;
  }
  page->resource->SetName(L"Leisure frame-local transient shader data");
  D3D12_RANGE read_range{0, 0};
  void *mapped = nullptr;
  if (FAILED(page->resource->Map(0, &read_range, &mapped))) {
    return false;
  }
  page->mapped = static_cast<uint8_t *>(mapped);
  page->cursor = allocation_size;
  out->cpu = page->mapped;
  out->gpu = page->resource->GetGPUVirtualAddress();
  out->size = size;
  transient_pages_.push_back(std::move(page));
  return true;
}

bool D3D12RHICommandBuffer::BindPipeline(IRHIPipeline *pipeline) {
  auto *native = AsD3D12<D3D12RHIPipeline>(pipeline);
  if (!recording_ || !native || !native->IsValid()) {
    return false;
  }
  if (desc_.level == RHICommandBufferLevel::Secondary &&
      native->GetBindPoint() != RHIPipelineBindPoint::Graphics) {
    return false;
  }
  list_->SetPipelineState(native->NativePipelineState());
  if (native->GetBindPoint() == RHIPipelineBindPoint::Compute) {
    list_->SetComputeRootSignature(native->NativeRootSignature());
  } else {
    list_->SetGraphicsRootSignature(native->NativeRootSignature());
    list_->IASetPrimitiveTopology(native->NativeTopology());
  }
  current_pipeline_ = native;
  return true;
}

bool D3D12RHICommandBuffer::BindVertexBuffer(uint32_t binding,
                                             IRHIBuffer *buffer,
                                             uint64_t offset) {
  auto *native = AsD3D12<D3D12RHIBuffer>(buffer);
  if (!recording_ || !current_pipeline_ ||
      current_pipeline_->GetBindPoint() != RHIPipelineBindPoint::Graphics ||
      !native || !native->IsValid() || offset >= native->GetSize()) {
    return false;
  }
  const auto stride = current_pipeline_->VertexStride(binding);
  if (!stride || *stride == 0) {
    return false;
  }
  D3D12_VERTEX_BUFFER_VIEW view{};
  view.BufferLocation = native->GPUAddress() + offset;
  view.SizeInBytes = static_cast<UINT>(std::min<size_t>(
      native->GetSize() - static_cast<size_t>(offset), UINT_MAX));
  view.StrideInBytes = *stride;
  list_->IASetVertexBuffers(binding, 1, &view);
  return true;
}

bool D3D12RHICommandBuffer::BindIndexBuffer(IRHIBuffer *buffer,
                                            uint64_t offset) {
  auto *native = AsD3D12<D3D12RHIBuffer>(buffer);
  if (!recording_ || !native || !native->IsValid() ||
      offset >= native->GetSize()) {
    return false;
  }
  D3D12_INDEX_BUFFER_VIEW view{};
  view.BufferLocation = native->GPUAddress() + offset;
  view.SizeInBytes = static_cast<UINT>(std::min<size_t>(
      native->GetSize() - static_cast<size_t>(offset), UINT_MAX));
  view.Format = DXGI_FORMAT_R32_UINT;
  list_->IASetIndexBuffer(&view);
  return true;
}

bool D3D12RHICommandBuffer::SetViewport(float x, float y, float width,
                                        float height, float min_depth,
                                        float max_depth) {
  if (!recording_ || width < 0.0f || height < 0.0f || min_depth < 0.0f ||
      max_depth > 1.0f || min_depth > max_depth) {
    return false;
  }
  const D3D12_VIEWPORT viewport{x, y, width, height, min_depth, max_depth};
  if (desc_.level == RHICommandBufferLevel::Secondary) {
    if (has_bundle_viewport_ &&
        std::memcmp(&bundle_viewport_, &viewport, sizeof(viewport)) != 0) {
      return false;
    }
    bundle_viewport_ = viewport;
    has_bundle_viewport_ = true;
    return true;
  }
  list_->RSSetViewports(1, &viewport);
  return true;
}

bool D3D12RHICommandBuffer::SetScissor(int32_t x, int32_t y, uint32_t width,
                                       uint32_t height) {
  if (!recording_) {
    return false;
  }
  const int64_t right = static_cast<int64_t>(x) + width;
  const int64_t bottom = static_cast<int64_t>(y) + height;
  if (right > LONG_MAX || bottom > LONG_MAX) {
    return false;
  }
  const D3D12_RECT scissor{x, y, static_cast<LONG>(right),
                           static_cast<LONG>(bottom)};
  if (desc_.level == RHICommandBufferLevel::Secondary) {
    if (has_bundle_scissor_ &&
        std::memcmp(&bundle_scissor_, &scissor, sizeof(scissor)) != 0) {
      return false;
    }
    bundle_scissor_ = scissor;
    has_bundle_scissor_ = true;
    return true;
  }
  list_->RSSetScissorRects(1, &scissor);
  return true;
}

bool D3D12RHICommandBuffer::SetTransientShaderData(
    IRHIPipeline *pipeline, uint32_t stage_flags, uint32_t offset,
    uint32_t size, const void *data) {
  auto *native = AsD3D12<D3D12RHIPipeline>(pipeline);
  if (!recording_ || native != current_pipeline_ || !data || size == 0 ||
      native->TransientDataRootParameter() < 0 ||
      offset > native->TransientDataSize() ||
      size > native->TransientDataSize() - offset) {
    return false;
  }
  (void)stage_flags;
  TransientAllocation next;
  if (!AllocateTransient(native->TransientDataSize(), &next)) {
    return false;
  }
  std::memset(next.cpu, 0, next.size);
  if (const auto previous = transient_allocations_.find(native);
      previous != transient_allocations_.end()) {
    std::memcpy(next.cpu, previous->second.cpu,
                std::min(next.size, previous->second.size));
  }
  std::memcpy(next.cpu + offset, data, size);
  transient_allocations_[native] = next;
  const UINT parameter =
      static_cast<UINT>(native->TransientDataRootParameter());
  if (native->GetBindPoint() == RHIPipelineBindPoint::Compute) {
    list_->SetComputeRootConstantBufferView(parameter, next.gpu);
  } else {
    list_->SetGraphicsRootConstantBufferView(parameter, next.gpu);
  }
  return true;
}

bool D3D12RHICommandBuffer::Draw(uint32_t vertex_count,
                                 uint32_t instance_count,
                                 uint32_t first_vertex,
                                 uint32_t first_instance) {
  if (!recording_ || !current_pipeline_ ||
      current_pipeline_->GetBindPoint() != RHIPipelineBindPoint::Graphics) {
    return false;
  }
  list_->DrawInstanced(vertex_count, instance_count, first_vertex,
                       first_instance);
  return true;
}

bool D3D12RHICommandBuffer::DrawIndexed(uint32_t index_count,
                                        uint32_t instance_count,
                                        uint32_t first_index,
                                        int32_t vertex_offset,
                                        uint32_t first_instance) {
  if (!recording_ || !current_pipeline_ ||
      current_pipeline_->GetBindPoint() != RHIPipelineBindPoint::Graphics) {
    return false;
  }
  list_->DrawIndexedInstanced(index_count, instance_count, first_index,
                              vertex_offset, first_instance);
  return true;
}

bool D3D12RHICommandBuffer::BindBindGroup(IRHIPipeline *pipeline,
                                          IRHIBindGroup *bind_group,
                                          uint32_t set_index) {
  auto *native_pipeline = AsD3D12<D3D12RHIPipeline>(pipeline);
  auto *group = AsD3D12<D3D12RHIBindGroup>(bind_group);
  if (!recording_ || native_pipeline != current_pipeline_ || !group ||
      !group->IsValid() || group->Set() != set_index) {
    return false;
  }
  const auto *layout = native_pipeline->SetLayout(set_index);
  if (!layout) {
    return false;
  }
  std::array<ID3D12DescriptorHeap *, 2> heaps{};
  UINT heap_count = 0;
  heaps[heap_count++] = group->Pool()->ResourceHeap();
  if (group->Pool()->SamplerHeap()) {
    heaps[heap_count++] = group->Pool()->SamplerHeap();
  }
  if (desc_.level == RHICommandBufferLevel::Secondary) {
    if (bundle_descriptor_heap_count_ > 0 &&
        (bundle_descriptor_heap_count_ != heap_count ||
         !std::equal(heaps.begin(), heaps.begin() + heap_count,
                     bundle_descriptor_heaps_.begin()))) {
      return false;
    }
    bundle_descriptor_heaps_ = heaps;
    bundle_descriptor_heap_count_ = heap_count;
  }
  list_->SetDescriptorHeaps(heap_count, heaps.data());
  if (native_pipeline->GetBindPoint() == RHIPipelineBindPoint::Compute) {
    if (layout->resource_parameter >= 0) {
      list_->SetComputeRootDescriptorTable(layout->resource_parameter,
                                           group->Resources().gpu);
    }
    for (const auto &[binding, root_parameter] :
         layout->sampler_parameters) {
      const auto sampler = group->Sampler(binding);
      if (!sampler) {
        return false;
      }
      list_->SetComputeRootDescriptorTable(root_parameter, *sampler);
    }
  } else {
    if (layout->resource_parameter >= 0) {
      list_->SetGraphicsRootDescriptorTable(layout->resource_parameter,
                                            group->Resources().gpu);
    }
    for (const auto &[binding, root_parameter] :
         layout->sampler_parameters) {
      const auto sampler = group->Sampler(binding);
      if (!sampler) {
        return false;
      }
      list_->SetGraphicsRootDescriptorTable(root_parameter, *sampler);
    }
  }
  return true;
}

bool D3D12RHICommandBuffer::Dispatch(uint32_t group_count_x,
                                     uint32_t group_count_y,
                                     uint32_t group_count_z) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_ ||
      !current_pipeline_ ||
      current_pipeline_->GetBindPoint() != RHIPipelineBindPoint::Compute ||
      group_count_x == 0 || group_count_y == 0 || group_count_z == 0) {
    return false;
  }
  list_->Dispatch(group_count_x, group_count_y, group_count_z);
  return true;
}
bool D3D12RHICommandBuffer::ResourceBarrier(
    const std::vector<RHITextureBarrier> &texture_barriers,
    const std::vector<RHIBufferBarrier> &buffer_barriers,
    const std::vector<RHIBackbufferBarrier> &backbuffer_barriers) {
  if (desc_.level != RHICommandBufferLevel::Primary || !recording_) {
    return false;
  }
  std::vector<D3D12_RESOURCE_BARRIER> native_barriers;
  native_barriers.reserve(texture_barriers.size() + buffer_barriers.size() +
                          backbuffer_barriers.size());
  for (const RHITextureBarrier &barrier : texture_barriers) {
    auto *texture = AsD3D12<D3D12RHITexture>(barrier.texture);
    if (!texture || !texture->IsValid() ||
        barrier.base_mip >= texture->GetMipLevels() ||
        barrier.base_layer >= texture->GetLayerCount()) {
      return false;
    }
    const uint32_t mip_count =
        barrier.mip_count == 0
            ? texture->GetMipLevels() - barrier.base_mip
            : barrier.mip_count;
    const uint32_t layer_count =
        barrier.layer_count == 0
            ? texture->GetLayerCount() - barrier.base_layer
            : barrier.layer_count;
    if (mip_count > texture->GetMipLevels() - barrier.base_mip ||
        layer_count > texture->GetLayerCount() - barrier.base_layer) {
      return false;
    }
    for (uint32_t layer = barrier.base_layer;
         layer < barrier.base_layer + layer_count; ++layer) {
      for (uint32_t mip = barrier.base_mip;
           mip < barrier.base_mip + mip_count; ++mip) {
        const D3D12_RESOURCE_STATES before = ToD3D12TextureState(
            texture->GetState(layer, mip));
        const D3D12_RESOURCE_STATES after =
            ToD3D12TextureState(barrier.after_state);
        if (before == after) {
          if (after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
            D3D12_RESOURCE_BARRIER native{};
            native.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            native.UAV.pResource = texture->NativeResource();
            native_barriers.push_back(native);
          }
        } else {
          D3D12_RESOURCE_BARRIER native{};
          native.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
          native.Transition.pResource = texture->NativeResource();
          native.Transition.StateBefore = before;
          native.Transition.StateAfter = after;
          native.Transition.Subresource =
              texture->NativeSubresource(layer, mip);
          native_barriers.push_back(native);
        }
        texture->SetState(barrier.after_state, layer, mip);
      }
    }
  }
  for (const RHIBufferBarrier &barrier : buffer_barriers) {
    auto *buffer = AsD3D12<D3D12RHIBuffer>(barrier.buffer);
    if (!buffer || !buffer->IsValid()) {
      return false;
    }
    const D3D12_RESOURCE_STATES before = buffer->NativeState();
    const D3D12_RESOURCE_STATES after = ToD3D12BufferState(barrier.after_state);
    if (before == after) {
      if (after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
        D3D12_RESOURCE_BARRIER native{};
        native.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        native.UAV.pResource = buffer->NativeResource();
        native_barriers.push_back(native);
      }
      continue;
    }
    D3D12_RESOURCE_BARRIER native{};
    native.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    native.Transition.pResource = buffer->NativeResource();
    native.Transition.StateBefore = before;
    native.Transition.StateAfter = after;
    native.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    native_barriers.push_back(native);
    buffer->SetNativeState(after);
  }
  for (const RHIBackbufferBarrier &barrier : backbuffer_barriers) {
    auto *swapchain = AsD3D12<D3D12RHISwapchain>(barrier.swapchain);
    if (!swapchain || barrier.image_index >= swapchain->GetImageCount() ||
        !swapchain->Backbuffer(barrier.image_index) ||
        swapchain->State(barrier.image_index) != barrier.before_state) {
      return false;
    }
    const D3D12_RESOURCE_STATES before =
        ToD3D12TextureState(barrier.before_state);
    const D3D12_RESOURCE_STATES after =
        ToD3D12TextureState(barrier.after_state);
    if (before != after) {
      D3D12_RESOURCE_BARRIER native{};
      native.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
      native.Transition.pResource =
          swapchain->Backbuffer(barrier.image_index);
      native.Transition.StateBefore = before;
      native.Transition.StateAfter = after;
      native.Transition.Subresource = 0;
      native_barriers.push_back(native);
    }
    swapchain->SetState(barrier.image_index, barrier.after_state);
  }
  if (!native_barriers.empty()) {
    list_->ResourceBarrier(static_cast<UINT>(native_barriers.size()),
                           native_barriers.data());
  }
  return true;
}

} // namespace leisure::d3d12_detail
