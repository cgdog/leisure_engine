#pragma once

#include "d3d12_rhi_texture.h"

namespace leisure::d3d12_detail {

class D3D12RHISwapchain final
    : public RHIBackendObject<RHIBackend::D3D12, D3D12RHISwapchain,
                              IRHISwapchain> {
public:
  ~D3D12RHISwapchain() override {
    if (device_ && swapchain_) {
      device_->WaitIdle();
    }
    ReleaseBuffers();
    if (uses_direct_composition_ && composition_device_) {
      if (composition_visual_) {
        composition_visual_->SetContent(nullptr);
      }
      if (composition_target_) {
        composition_target_->SetRoot(nullptr);
      }
      composition_device_->Commit();
    }
    swapchain_.Reset();
    composition_visual_.Reset();
    composition_target_.Reset();
    composition_device_.Reset();
  }

  bool Initialize(IRHIDevice *device, const RHINativeSurface &surface,
                  const SwapchainConfig &config) override {
    device_ = AsD3D12<D3D12RHIDevice>(device);
    if (!device_ || !device_->NativeFactory() ||
        surface.type != RHINativeSurfaceType::GLFW || !surface.handle) {
      return false;
    }
    auto *window = static_cast<GLFWwindow *>(surface.handle);
    hwnd_ = glfwGetWin32Window(window);
    if (!hwnd_ || !IsWindow(hwnd_)) {
      LOG_ERROR("D3D12 swapchain requires a valid GLFW Win32 window");
      return false;
    }

    config_ = config;
    config_.width = std::max(1u, config_.width);
    config_.height = std::max(1u, config_.height);
    buffer_count_ = std::clamp(std::max(2u, config_.max_frames_in_flight),
                               2u, static_cast<uint32_t>(
                                       DXGI_MAX_SWAP_CHAIN_BUFFERS));
    BOOL allow_tearing = FALSE;
    if (config_.presentation_policy ==
            PresentationPolicy::UncappedAllowTearing &&
        SUCCEEDED(device_->NativeFactory()->CheckFeatureSupport(
            DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing,
            sizeof(allow_tearing))) &&
        allow_tearing) {
      swapchain_flags_ |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
      allow_tearing_ = true;
    }

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = config_.width;
    desc.Height = config_.height;
    desc.Format = native_format_;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = buffer_count_;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    const bool transparent_surface =
        glfwGetWindowAttrib(window, GLFW_TRANSPARENT_FRAMEBUFFER) == GLFW_TRUE;
    desc.AlphaMode = transparent_surface ? DXGI_ALPHA_MODE_PREMULTIPLIED
                                         : DXGI_ALPHA_MODE_IGNORE;
    desc.Flags = swapchain_flags_;
    ComPtr<IDXGISwapChain1> base_swapchain;
    if (transparent_surface) {
      if (!CheckHR(device_->NativeFactory()->CreateSwapChainForComposition(
                       device_->NativeGraphicsQueue(), &desc, nullptr,
                       &base_swapchain),
                   "transparent composition swapchain creation") ||
          !CheckHR(DCompositionCreateDevice(
                       nullptr, IID_PPV_ARGS(&composition_device_)),
                   "DirectComposition device creation") ||
          !CheckHR(composition_device_->CreateTargetForHwnd(
                       hwnd_, TRUE, &composition_target_),
                   "DirectComposition target creation") ||
          !CheckHR(composition_device_->CreateVisual(&composition_visual_),
                   "DirectComposition visual creation") ||
          !CheckHR(composition_visual_->SetContent(base_swapchain.Get()),
                   "DirectComposition swapchain binding") ||
          !CheckHR(composition_target_->SetRoot(composition_visual_.Get()),
                   "DirectComposition root binding") ||
          !CheckHR(composition_device_->Commit(),
                   "DirectComposition initial commit")) {
        return false;
      }
      SetWindowLongPtrW(
          hwnd_, GWL_EXSTYLE,
          GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) | WS_EX_NOREDIRECTIONBITMAP);
      uses_direct_composition_ = true;
      LOG_INFO("D3D12 transparent DirectComposition swapchain enabled");
    } else if (!CheckHR(device_->NativeFactory()->CreateSwapChainForHwnd(
                            device_->NativeGraphicsQueue(), hwnd_, &desc,
                            nullptr, nullptr, &base_swapchain),
                        "swapchain creation")) {
      return false;
    }
    if (
        !CheckHR(base_swapchain.As(&swapchain_),
                 "IDXGISwapChain3 query")) {
      return false;
    }
    if (!uses_direct_composition_) {
      device_->NativeFactory()->MakeWindowAssociation(
          hwnd_, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    }
    buffers_valid_ = CreateBuffers();
    return buffers_valid_;
  }

  bool Recreate(uint32_t new_width, uint32_t new_height) override {
    SwapchainConfig requested = config_;
    requested.width = new_width;
    requested.height = new_height;
    return Reconfigure(requested);
  }

  bool Reconfigure(const SwapchainConfig &requested) override {
    const uint32_t new_width = requested.width;
    const uint32_t new_height = requested.height;
    if (!swapchain_ || !device_ || new_width == 0 || new_height == 0) {
      return false;
    }
    // A transparency-capable Win32 window already owns one premultiplied
    // DirectComposition surface. Active logical transparency does not require
    // replacing that HWND/DComp chain; only extent changes touch buffers.
    if (new_width == config_.width && new_height == config_.height) {
      config_.transparent = requested.transparent;
      config_.allow_present_clipping = requested.allow_present_clipping;
      config_.presentation_policy = requested.presentation_policy;
      return true;
    }
    device_->WaitIdle();
    if (std::any_of(acquired_.begin(), acquired_.end(),
                    [](bool value) { return value; })) {
      LOG_ERROR("Cannot recreate D3D12 swapchain with acquired images");
      return false;
    }
    ReleaseBuffers();
    buffers_valid_ = false;
    const HRESULT resize_result = swapchain_->ResizeBuffers(
        buffer_count_, new_width, new_height, native_format_,
        swapchain_flags_);
    if (!CheckHR(resize_result, "swapchain resize")) {
      LogD3D12DeviceRemovedDiagnostics(device_->NativeDevice(),
                                       "swapchain resize", resize_result);
      // ResizeBuffers rejected the transaction. Reacquire the previous
      // buffers when possible and never publish the requested config.
      buffers_valid_ = CreateBuffers();
      return false;
    }
    config_ = requested;
    config_.width = new_width;
    config_.height = new_height;
    buffers_valid_ = CreateBuffers();
    if (!buffers_valid_) {
      // ResizeBuffers already committed the new native extent. This is not a
      // recoverable rejection: make the incomplete object observably invalid
      // so Engine cannot claim that the prior presentation survived.
      ReleaseBuffers();
    }
    return buffers_valid_;
  }

  bool AcquireNextImage(RHIAcquiredImage *out_image) override {
    if (!out_image || !swapchain_) {
      return false;
    }
    const uint32_t index = swapchain_->GetCurrentBackBufferIndex();
    if (index >= backbuffers_.size() || acquired_[index]) {
      LOG_ERROR("D3D12 swapchain image {} is already acquired", index);
      return false;
    }
    acquired_[index] = true;
    out_image->image_index = index;
    out_image->present_token =
        std::make_unique<D3D12RHIPresentToken>(this, index);
    return true;
  }

  bool Present(RHIAcquiredImage &&image) override {
    auto *token = AsD3D12<D3D12RHIPresentToken>(image.present_token.get());
    if (!token || token->Owner() != this ||
        token->ImageIndex() != image.image_index || !token->Submitted() ||
        image.image_index >= acquired_.size() ||
        !acquired_[image.image_index] ||
        states_[image.image_index] != RHITextureState::Present) {
      LOG_ERROR("Cannot present an invalid, unsubmitted, or unready D3D12 image");
      return false;
    }
    const UINT interval =
        config_.presentation_policy == PresentationPolicy::Synchronized
            ? 1u
            : 0u;
    const UINT flags =
        config_.presentation_policy ==
                    PresentationPolicy::UncappedAllowTearing &&
                allow_tearing_
            ? DXGI_PRESENT_ALLOW_TEARING
            : 0u;
    const HRESULT result = swapchain_->Present(interval, flags);
    if (FAILED(result)) {
      CheckHR(result, "swapchain present");
      LogD3D12DeviceRemovedDiagnostics(device_->NativeDevice(),
                                       "swapchain present", result);
      return false;
    }
    acquired_[image.image_index] = false;
    token->Consume();
    image.present_token.reset();
    return true;
  }

  bool IsValid() const override {
    return swapchain_ && buffers_valid_ &&
           backbuffers_.size() == buffer_count_ &&
           rtvs_.size() == buffer_count_ &&
           states_.size() == buffer_count_ &&
           acquired_.size() == buffer_count_ &&
           std::all_of(backbuffers_.begin(), backbuffers_.end(),
                       [](const auto &buffer) { return buffer != nullptr; }) &&
           std::all_of(rtvs_.begin(), rtvs_.end(),
                       [](D3D12_CPU_DESCRIPTOR_HANDLE handle) {
                         return handle.ptr != 0;
                       }) &&
           rtv_arena_.Heap() && depth_resource_ && depth_allocation_ &&
           dsv_arena_.Heap() && static_cast<bool>(dsv_);
  }

  bool CaptureImage(uint32_t image_index,
                    RHISwapchainCapture *out_capture) override {
    if (!device_ || !out_capture || image_index >= backbuffers_.size()) {
      return false;
    }
    const auto resource_desc = backbuffers_[image_index]->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT row_count = 0;
    UINT64 row_size = 0;
    UINT64 total_size = 0;
    device_->NativeDevice()->GetCopyableFootprints(
        &resource_desc, 0, 1, 0, &footprint, &row_count, &row_size,
        &total_size);
    TemporaryResource readback;
    if (!CreateTemporaryBuffer(device_, static_cast<size_t>(total_size),
                               D3D12_HEAP_TYPE_READBACK,
                               D3D12_RESOURCE_STATE_COPY_DEST, &readback)) {
      return false;
    }
    const D3D12_RESOURCE_STATES before =
        ToD3D12TextureState(states_[image_index]);
    if (!device_->ExecuteImmediate([&](ID3D12GraphicsCommandList *list) {
          if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = backbuffers_[image_index].Get();
            barrier.Transition.StateBefore = before;
            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
            barrier.Transition.Subresource = 0;
            list->ResourceBarrier(1, &barrier);
          }
          D3D12_TEXTURE_COPY_LOCATION destination{};
          destination.pResource = readback.resource.Get();
          destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
          destination.PlacedFootprint = footprint;
          D3D12_TEXTURE_COPY_LOCATION source{};
          source.pResource = backbuffers_[image_index].Get();
          source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
          source.SubresourceIndex = 0;
          list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
          if (before != D3D12_RESOURCE_STATE_COPY_SOURCE) {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = backbuffers_[image_index].Get();
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
            barrier.Transition.StateAfter = before;
            barrier.Transition.Subresource = 0;
            list->ResourceBarrier(1, &barrier);
          }
          return true;
        })) {
      return false;
    }
    const uint8_t *mapped = nullptr;
    D3D12_RANGE read_range{0, static_cast<SIZE_T>(total_size)};
    if (FAILED(readback.resource->Map(
            0, &read_range,
            reinterpret_cast<void **>(const_cast<uint8_t **>(&mapped))))) {
      return false;
    }
    out_capture->width = config_.width;
    out_capture->height = config_.height;
    out_capture->rgba8.resize(static_cast<size_t>(config_.width) *
                              config_.height * 4u);
    for (uint32_t y = 0; y < config_.height; ++y) {
      const uint8_t *source_row =
          mapped + footprint.Offset +
          static_cast<size_t>(y) * footprint.Footprint.RowPitch;
      uint8_t *destination_row =
          out_capture->rgba8.data() + static_cast<size_t>(y) * config_.width * 4u;
      for (uint32_t x = 0; x < config_.width; ++x) {
        destination_row[x * 4u + 0u] = source_row[x * 4u + 2u];
        destination_row[x * 4u + 1u] = source_row[x * 4u + 1u];
        destination_row[x * 4u + 2u] = source_row[x * 4u + 0u];
        destination_row[x * 4u + 3u] = source_row[x * 4u + 3u];
      }
    }
    D3D12_RANGE written{0, 0};
    readback.resource->Unmap(0, &written);
    return true;
  }

  uint32_t GetImageCount() const override {
    return static_cast<uint32_t>(backbuffers_.size());
  }
  uint32_t GetWidth() const override { return config_.width; }
  uint32_t GetHeight() const override { return config_.height; }
  RHIFormat GetColorFormat() const override {
    return RHIFormat::B8G8R8A8_SRGB;
  }

  ID3D12Resource *Backbuffer(uint32_t index) const {
    return index < backbuffers_.size() ? backbuffers_[index].Get() : nullptr;
  }
  D3D12_CPU_DESCRIPTOR_HANDLE RTV(uint32_t index) const {
    return index < rtvs_.size() ? rtvs_[index]
                                : D3D12_CPU_DESCRIPTOR_HANDLE{};
  }
  RHITextureState State(uint32_t index) const {
    return index < states_.size() ? states_[index] : RHITextureState::Undefined;
  }
  void SetState(uint32_t index, RHITextureState state) {
    if (index < states_.size()) {
      states_[index] = state;
    }
  }
  ID3D12Resource *DepthResource() const { return depth_resource_.Get(); }
  D3D12_CPU_DESCRIPTOR_HANDLE DSV() const { return dsv_.cpu; }
  RHITextureState DepthState() const { return depth_state_; }
  void SetDepthState(RHITextureState state) { depth_state_ = state; }
  void Abandon(uint32_t image_index) {
    if (image_index < acquired_.size()) {
      acquired_[image_index] = false;
    }
  }

private:
  bool CreateBuffers() {
    buffers_valid_ = false;
    backbuffers_.resize(buffer_count_);
    rtvs_.resize(buffer_count_);
    states_.assign(buffer_count_, RHITextureState::Present);
    acquired_.assign(buffer_count_, false);
    if (!rtv_arena_.Initialize(device_->NativeDevice(),
                               D3D12_DESCRIPTOR_HEAP_TYPE_RTV, buffer_count_,
                               false)) {
      return false;
    }
    for (uint32_t index = 0; index < buffer_count_; ++index) {
      if (!CheckHR(swapchain_->GetBuffer(
                       index, IID_PPV_ARGS(&backbuffers_[index])),
                   "swapchain buffer query")) {
        return false;
      }
      const DescriptorAllocation rtv = rtv_arena_.Allocate();
      if (!rtv) {
        return false;
      }
      // Flip-model swapchains require a non-sRGB resource format, but the RTV
      // may use the compatible sRGB view. The renderer writes canonical linear
      // color, so this view performs the same presentation encoding as the
      // Vulkan sRGB swapchain and Metal drawable path.
      D3D12_RENDER_TARGET_VIEW_DESC view{};
      view.Format = DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
      view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
      view.Texture2D.MipSlice = 0;
      view.Texture2D.PlaneSlice = 0;
      device_->NativeDevice()->CreateRenderTargetView(
          backbuffers_[index].Get(), &view, rtv.cpu);
      rtvs_[index] = rtv.cpu;
    }

    D3D12_RESOURCE_DESC depth_desc{};
    depth_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    depth_desc.Width = config_.width;
    depth_desc.Height = config_.height;
    depth_desc.DepthOrArraySize = 1;
    depth_desc.MipLevels = 1;
    depth_desc.Format = DXGI_FORMAT_D32_FLOAT;
    depth_desc.SampleDesc.Count = 1;
    depth_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    depth_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    D3D12MA::ALLOCATION_DESC allocation_desc{};
    allocation_desc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_CLEAR_VALUE optimized_clear{};
    optimized_clear.Format = DXGI_FORMAT_D32_FLOAT;
    optimized_clear.DepthStencil.Depth = 1.0f;
    if (!device_->CreateAllocatedResource(
            allocation_desc, depth_desc, D3D12_RESOURCE_STATE_DEPTH_WRITE,
            &depth_allocation_, depth_resource_.ReleaseAndGetAddressOf(),
            &optimized_clear) ||
        !dsv_arena_.Initialize(device_->NativeDevice(),
                               D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, false)) {
      return false;
    }
    dsv_ = dsv_arena_.Allocate();
    if (!dsv_) {
      return false;
    }
    device_->NativeDevice()->CreateDepthStencilView(depth_resource_.Get(),
                                                     nullptr, dsv_.cpu);
    depth_state_ = RHITextureState::DepthWrite;
    buffers_valid_ = true;
    return true;
  }

  void ReleaseBuffers() {
    backbuffers_.clear();
    rtvs_.clear();
    states_.clear();
    acquired_.clear();
    depth_resource_.Reset();
    if (depth_allocation_) {
      depth_allocation_->Release();
      depth_allocation_ = nullptr;
    }
    dsv_ = {};
  }

  D3D12RHIDevice *device_ = nullptr;
  HWND hwnd_ = nullptr;
  SwapchainConfig config_{};
  uint32_t buffer_count_ = 0;
  UINT swapchain_flags_ = 0;
  bool allow_tearing_ = false;
  bool uses_direct_composition_ = false;
  bool buffers_valid_ = false;
  const DXGI_FORMAT native_format_ = DXGI_FORMAT_B8G8R8A8_UNORM;
  ComPtr<IDXGISwapChain3> swapchain_;
  ComPtr<IDCompositionDevice> composition_device_;
  ComPtr<IDCompositionTarget> composition_target_;
  ComPtr<IDCompositionVisual> composition_visual_;
  std::vector<ComPtr<ID3D12Resource>> backbuffers_;
  std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> rtvs_;
  std::vector<RHITextureState> states_;
  std::vector<bool> acquired_;
  DescriptorArena rtv_arena_;
  D3D12MA::Allocation *depth_allocation_ = nullptr;
  ComPtr<ID3D12Resource> depth_resource_;
  DescriptorArena dsv_arena_;
  DescriptorAllocation dsv_;
  RHITextureState depth_state_ = RHITextureState::Undefined;
};

} // namespace leisure::d3d12_detail
