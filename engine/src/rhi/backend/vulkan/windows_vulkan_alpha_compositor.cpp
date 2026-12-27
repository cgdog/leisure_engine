#include "windows_vulkan_alpha_compositor.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <iterator>
#include <limits>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <leisure/core/logger.h>
#include "core/startup_trace.h"

namespace leisure::vulkan_detail {
namespace {

using Microsoft::WRL::ComPtr;

bool FitsUnsignedInt(std::size_t value) {
  return value <= static_cast<std::size_t>(
      std::numeric_limits<unsigned int>::max());
}

}  // namespace

class WindowsVulkanAlphaCompositor::Impl {
 public:
  explicit Impl(void* native_window)
      : window_(static_cast<HWND>(native_window)) {}

  ~Impl() { Disable(); }

  bool Prepare(uint32_t width, uint32_t height) {
    if (!DrainQueue())
      return false;
    detail::WriteStartupTrace(
        "vulkan.windows_alpha.prepare.begin",
        "window_valid=" + std::to_string(window_ && IsWindow(window_)) +
            ";width=" + std::to_string(width) +
            ";height=" + std::to_string(height));
    if (!window_ || !IsWindow(window_) || width == 0 || height == 0) {
      return false;
    }
    if (!EnsureDevice()) {
      detail::WriteStartupTrace("vulkan.windows_alpha.prepare.device_failed",
                                {});
      return false;
    }
    if (!EnsureSurface(width, height)) {
      detail::WriteStartupTrace("vulkan.windows_alpha.prepare.surface_failed",
                                {});
      return false;
    }
    const HRESULT result = composition_device_->Commit();
    if (FAILED(result)) {
      LOG_ERROR("DirectComposition initial Vulkan alpha commit failed: "
                "0x{:08x}",
                static_cast<unsigned int>(result));
      detail::WriteStartupTrace(
          "vulkan.windows_alpha.prepare.commit_failed",
          "result=" + std::to_string(static_cast<long long>(result)));
      return false;
    }
    detail::WriteStartupTrace("vulkan.windows_alpha.prepare.succeeded", {});
    return true;
  }

  bool Present(uint32_t width, uint32_t height, std::span<const uint8_t> pixels,
               bool source_bgra) {
    return DrainQueue() && Draw(width, height, pixels, source_bgra);
  }

  bool QueuePresent(uint32_t width, uint32_t height,
                    std::span<const uint8_t> pixels, bool source_bgra) {
    std::unique_lock lock(queue_mutex_);
    if (upload_failed_)
      return false;
    pending_.width = width;
    pending_.height = height;
    pending_.source_bgra = source_bgra;
    pending_.pixels.assign(pixels.begin(), pixels.end());
    has_pending_ = true;
    if (upload_active_)
      return true;
    upload_active_ = true;
    if (TrySubmitThreadpoolCallback(RunUpload, this, nullptr))
      return true;
    // No work was scheduled. The caller still owns a valid readback span.
    has_pending_ = upload_active_ = false;
    lock.unlock();
    return Draw(width, height, pixels, source_bgra);
  }

  bool IsOperational() const {
    const std::scoped_lock lock(queue_mutex_);
    return !upload_failed_;
  }

 private:
  struct PendingFrame {
    std::vector<uint8_t> pixels;
    uint32_t width = 0;
    uint32_t height = 0;
    bool source_bgra = false;
  };

  static void CALLBACK RunUpload(PTP_CALLBACK_INSTANCE, void* context) {
    static_cast<Impl*>(context)->UploadPendingFrames();
  }

  void UploadPendingFrames() {
    std::unique_lock lock(queue_mutex_);
    while (has_pending_ && !upload_failed_) {
      std::swap(pending_, uploading_);
      has_pending_ = false;
      lock.unlock();
      const bool trace = detail::IsStartupTraceEnabled();
      const auto began = trace ? std::chrono::steady_clock::now()
                               : std::chrono::steady_clock::time_point{};
      const bool ok = Draw(uploading_.width, uploading_.height,
                           uploading_.pixels, uploading_.source_bgra);
      if (trace) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - began).count();
        detail::WriteStartupTrace("vulkan.windows_alpha.upload",
                                  "elapsed_us=" + std::to_string(elapsed) +
                                  ";ok=" + std::to_string(ok));
      }
      lock.lock();
      upload_failed_ = !ok;
    }
    upload_active_ = false;
    queue_idle_.notify_all();
  }

  bool DrainQueue() {
    std::unique_lock lock(queue_mutex_);
    has_pending_ = false;
    queue_idle_.wait(lock, [&] { return !upload_active_; });
    return !upload_failed_;
  }

  bool Draw(uint32_t width, uint32_t height, std::span<const uint8_t> pixels,
            bool source_bgra) {
    if (!window_ || !IsWindow(window_) || width == 0 ||
        height == 0) {
      LOG_ERROR("Windows Vulkan alpha compositor received an invalid frame");
      return false;
    }
    const std::size_t row_bytes =
        static_cast<std::size_t>(width) * 4u;
    if (height >
        std::numeric_limits<std::size_t>::max() / row_bytes) {
      LOG_ERROR("Windows Vulkan alpha compositor frame size overflows");
      return false;
    }
    const std::size_t byte_count =
        row_bytes * static_cast<std::size_t>(height);
    if (pixels.size() != byte_count ||
        !FitsUnsignedInt(row_bytes)) {
      LOG_ERROR("Windows Vulkan alpha compositor frame size is inconsistent");
      return false;
    }
    if (!EnsureDevice() || !EnsureSurface(width, height)) {
      return false;
    }

    if (!source_bgra) {
      bgra8_.resize(byte_count);
      for (std::size_t offset = 0; offset < byte_count; offset += 4u) {
        bgra8_[offset] = pixels[offset + 2];
        bgra8_[offset + 1] = pixels[offset + 1];
        bgra8_[offset + 2] = pixels[offset];
        bgra8_[offset + 3] = pixels[offset + 3];
      }
      pixels = bgra8_;
    }

    ComPtr<IDXGISurface> draw_surface;
    POINT update_offset{};
    HRESULT result = surface_->BeginDraw(
        nullptr, IID_PPV_ARGS(draw_surface.GetAddressOf()), &update_offset);
    if (FAILED(result)) {
      LOG_ERROR("DirectComposition BeginDraw failed for Vulkan alpha frame: "
                "0x{:08x}",
                static_cast<unsigned int>(result));
      return false;
    }

    ComPtr<ID3D11Texture2D> draw_texture;
    result = draw_surface.As(&draw_texture);
    if (SUCCEEDED(result)) {
      const unsigned int left =
          static_cast<unsigned int>(std::max(0L, update_offset.x));
      const unsigned int top =
          static_cast<unsigned int>(std::max(0L, update_offset.y));
      D3D11_BOX destination{
          .left = left,
          .top = top,
          .front = 0,
          .right = left + width,
          .bottom = top + height,
          .back = 1,
      };
      d3d_context_->UpdateSubresource(
          draw_texture.Get(), 0, &destination, pixels.data(),
          static_cast<unsigned int>(row_bytes), 0);
      d3d_context_->Flush();
    } else {
      LOG_ERROR("DirectComposition draw surface is not a D3D11 texture: "
                "0x{:08x}",
                static_cast<unsigned int>(result));
    }

    const HRESULT end_result = surface_->EndDraw();
    if (FAILED(result) || FAILED(end_result)) {
      if (FAILED(end_result)) {
        LOG_ERROR("DirectComposition EndDraw failed for Vulkan alpha frame: "
                  "0x{:08x}",
                  static_cast<unsigned int>(end_result));
      }
      return false;
    }

    result = composition_device_->Commit();
    if (FAILED(result)) {
      LOG_ERROR("DirectComposition Commit failed for Vulkan alpha frame: "
                "0x{:08x}",
                static_cast<unsigned int>(result));
      return false;
    }
    return true;
  }

 public:
  bool Disable() {
    (void)DrainQueue();
    if (!composition_target_) {
      const bool restored = RestoreWindowRedirectionPolicy();
      ResetCompositionObjects();
      return restored;
    }
    HRESULT result = composition_target_->SetRoot(nullptr);
    if (SUCCEEDED(result) && composition_device_) {
      result = composition_device_->Commit();
    }
    if (SUCCEEDED(result) && composition_device_) {
      result = composition_device_->WaitForCommitCompletion();
    }
    if (FAILED(result)) {
      LOG_ERROR("Failed to detach the Windows Vulkan alpha compositor: "
                "0x{:08x}",
                static_cast<unsigned int>(result));
      return false;
    }
    if (!RestoreWindowRedirectionPolicy()) {
      return false;
    }
    ResetCompositionObjects();
    return true;
  }

 private:
  bool CreateD3D11Device() {
    constexpr D3D_FEATURE_LEVEL feature_levels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };
    D3D_FEATURE_LEVEL selected_feature_level = D3D_FEATURE_LEVEL_10_0;
    HRESULT result = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT, feature_levels,
        static_cast<unsigned int>(std::size(feature_levels)),
        D3D11_SDK_VERSION, d3d_device_.GetAddressOf(),
        &selected_feature_level, d3d_context_.GetAddressOf());
    if (FAILED(result)) {
      result = D3D11CreateDevice(
          nullptr, D3D_DRIVER_TYPE_WARP, nullptr,
          D3D11_CREATE_DEVICE_BGRA_SUPPORT, feature_levels,
          static_cast<unsigned int>(std::size(feature_levels)),
          D3D11_SDK_VERSION, d3d_device_.GetAddressOf(),
          &selected_feature_level, d3d_context_.GetAddressOf());
    }
    if (FAILED(result)) {
      LOG_ERROR("Failed to create the D3D11 device for Vulkan alpha "
                "composition: 0x{:08x}",
                static_cast<unsigned int>(result));
      ResetCompositionObjects();
      return false;
    }

    return true;
  }

  bool CreateCompositionTarget() {
    HRESULT result = S_OK;
    ComPtr<IDXGIDevice> dxgi_device;
    result = d3d_device_.As(&dxgi_device);
    if (FAILED(result)) {
      LOG_ERROR("Failed to query IDXGIDevice for Vulkan alpha composition: "
                "0x{:08x}",
                static_cast<unsigned int>(result));
      ResetCompositionObjects();
      return false;
    }
    result = DCompositionCreateDevice(
        dxgi_device.Get(), IID_PPV_ARGS(composition_device_.GetAddressOf()));
    if (FAILED(result)) {
      LOG_ERROR("Failed to create DirectComposition for Vulkan alpha: "
                "0x{:08x}",
                static_cast<unsigned int>(result));
      ResetCompositionObjects();
      return false;
    }
    result = composition_device_->CreateTargetForHwnd(
        window_, TRUE, composition_target_.GetAddressOf());
    if (FAILED(result)) {
      LOG_ERROR("Failed to bind DirectComposition to the Vulkan HWND: "
                "0x{:08x}",
                static_cast<unsigned int>(result));
      ResetCompositionObjects();
      return false;
    }
    result = composition_device_->CreateVisual(visual_.GetAddressOf());
    if (FAILED(result)) {
      LOG_ERROR("Failed to create the Vulkan alpha composition visual: "
                "0x{:08x}",
                static_cast<unsigned int>(result));
      ResetCompositionObjects();
      return false;
    }
    return true;
  }

  bool EnsureDevice() {
    if (d3d_device_ && d3d_context_ && composition_device_ &&
        composition_target_ && visual_) {
      return true;
    }
    if (!window_ || !IsWindow(window_)) {
      return false;
    }
    ResetCompositionObjects();

    if (!CreateD3D11Device()) {
      return false;
    }
    if (!CreateCompositionTarget()) {
      return false;
    }
    return true;
  }


  bool EnsureSurface(uint32_t width, uint32_t height) {
    if (surface_ && surface_width_ == width && surface_height_ == height) {
      return true;
    }
    ComPtr<IDCompositionSurface> candidate;
    HRESULT result = composition_device_->CreateSurface(
        width, height, DXGI_FORMAT_B8G8R8A8_UNORM,
        DXGI_ALPHA_MODE_PREMULTIPLIED, candidate.GetAddressOf());
    if (FAILED(result)) {
      LOG_ERROR("Failed to create the Vulkan alpha composition surface: "
                "0x{:08x}",
                static_cast<unsigned int>(result));
      detail::WriteStartupTrace(
          "vulkan.windows_alpha.surface.create_failed",
          "result=" + std::to_string(static_cast<long long>(result)));
      return false;
    }
    result = visual_->SetContent(candidate.Get());
    if (SUCCEEDED(result)) {
      result = composition_target_->SetRoot(visual_.Get());
    }
    if (FAILED(result)) {
      LOG_ERROR("Failed to attach the Vulkan alpha composition surface: "
                "0x{:08x}",
                static_cast<unsigned int>(result));
      detail::WriteStartupTrace(
          "vulkan.windows_alpha.surface.attach_failed",
          "result=" + std::to_string(static_cast<long long>(result)));
      return false;
    }
    if (!EnableWindowCompositionPolicy()) {
      detail::WriteStartupTrace(
          "vulkan.windows_alpha.surface.window_policy_failed", {});
      (void)Disable();
      return false;
    }
    surface_ = std::move(candidate);
    surface_width_ = width;
    surface_height_ = height;
    return true;
  }

  bool EnableWindowCompositionPolicy() {
    if (redirection_policy_applied_) {
      return true;
    }
    SetLastError(ERROR_SUCCESS);
    const LONG_PTR previous_style = GetWindowLongPtrW(window_, GWL_EXSTYLE);
    const DWORD read_error = GetLastError();
    detail::WriteStartupTrace(
        "vulkan.windows_alpha.window_policy.read",
        "style=" + std::to_string(static_cast<long long>(previous_style)) +
            ";error=" + std::to_string(read_error));
    if (previous_style == 0 && read_error != ERROR_SUCCESS) {
      LOG_ERROR("Failed to read the Vulkan HWND extended style: {}",
                read_error);
      return false;
    }
    if ((previous_style & WS_EX_NOREDIRECTIONBITMAP) == 0) {
      detail::WriteStartupTrace(
          "vulkan.windows_alpha.window_policy.missing_at_creation", {});
      LOG_ERROR("Vulkan alpha composition requires the main HWND to be "
                "created with WS_EX_NOREDIRECTIONBITMAP");
      return false;
    }
    redirection_policy_applied_ = true;
    return true;
  }

  bool RestoreWindowRedirectionPolicy() {
    if (!redirection_policy_applied_) {
      return true;
    }
    redirection_policy_applied_ = false;
    return true;
  }

  void ResetCompositionObjects() {
    surface_.Reset();
    visual_.Reset();
    composition_target_.Reset();
    composition_device_.Reset();
    d3d_context_.Reset();
    d3d_device_.Reset();
    surface_width_ = 0;
    surface_height_ = 0;
    bgra8_.clear();
  }

  HWND window_ = nullptr;
  ComPtr<ID3D11Device> d3d_device_;
  ComPtr<ID3D11DeviceContext> d3d_context_;
  ComPtr<IDCompositionDevice> composition_device_;
  ComPtr<IDCompositionTarget> composition_target_;
  ComPtr<IDCompositionVisual> visual_;
  ComPtr<IDCompositionSurface> surface_;
  std::vector<uint8_t> bgra8_;
  uint32_t surface_width_ = 0;
  uint32_t surface_height_ = 0;
  bool redirection_policy_applied_ = false;
  mutable std::mutex queue_mutex_;
  std::condition_variable queue_idle_;
  PendingFrame pending_;
  PendingFrame uploading_;
  bool has_pending_ = false;
  bool upload_active_ = false;
  bool upload_failed_ = false;
};

WindowsVulkanAlphaCompositor::WindowsVulkanAlphaCompositor(
    void* native_window)
    : impl_(std::make_unique<Impl>(native_window)) {}

WindowsVulkanAlphaCompositor::~WindowsVulkanAlphaCompositor() = default;

bool WindowsVulkanAlphaCompositor::Prepare(uint32_t width, uint32_t height) {
  return impl_ && impl_->Prepare(width, height);
}

bool WindowsVulkanAlphaCompositor::Present(
    uint32_t width, uint32_t height, std::span<const uint8_t> pixels,
    bool source_bgra) {
  return impl_ && impl_->Present(width, height, pixels, source_bgra);
}

bool WindowsVulkanAlphaCompositor::QueuePresent(
    uint32_t width, uint32_t height, std::span<const uint8_t> pixels,
    bool source_bgra) {
  return impl_ && impl_->QueuePresent(width, height, pixels, source_bgra);
}

bool WindowsVulkanAlphaCompositor::IsOperational() const {
  return impl_ && impl_->IsOperational();
}

bool WindowsVulkanAlphaCompositor::Disable() {
  return !impl_ || impl_->Disable();
}

}  // namespace leisure::vulkan_detail
