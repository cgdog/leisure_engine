#include "metal_rhi_backend.h"
#include "metal_rhi_utils.h"

#include "core/utf8_path.h"
#include "platform/macos/macos_glfw_metal_surface_bridge.h"

#include <leisure/core/logger.h>

#include <GLFW/glfw3.h>

#include <algorithm>
#include <vector>

namespace leisure {
namespace {

constexpr uint32_t kMetalSwapchainImageCount = 3;

MetalPtr<MTL::Device> SelectMetalDevice(RHIAdapterPreference preference) {
  if (preference == RHIAdapterPreference::HighPerformance ||
      preference == RHIAdapterPreference::MinimumPower) {
    const bool low_power = preference == RHIAdapterPreference::MinimumPower;
    MetalPtr<NS::Array> devices(MTL::CopyAllDevices());
    if (devices) {
      for (NS::UInteger i = 0; i < devices->count(); ++i) {
        auto *candidate = devices->object<MTL::Device>(i);
        if (candidate->isLowPower() == low_power) {
          // The array owns the borrowed device until it goes out of scope.
          return MetalPtr<MTL::Device>(candidate->retain());
        }
      }
    }
  }
  return MetalPtr<MTL::Device>(MTL::CreateSystemDefaultDevice());
}

} // namespace

MetalRHIDevice::MetalRHIDevice(const RHIDeviceConfig &config)
    : config_(config) {}

MetalRHIDevice::~MetalRHIDevice() {
  WaitIdle();
  ClearCurrentDrawable();
}

bool MetalRHIDevice::Initialize() {
  if (config_.adapter_preference == RHIAdapterPreference::Software) {
    LOG_ERROR("Metal does not expose a software graphics adapter");
    return false;
  }
  if (config_.adapter_index && *config_.adapter_index != 0u) {
    LOG_ERROR("Metal exposes the selected adapter as index 0; "
              "requested index {}", *config_.adapter_index);
    return false;
  }
  device_ = SelectMetalDevice(config_.adapter_preference);
  if (!device_) {
    LOG_ERROR("Failed to select a Metal device");
    return false;
  }
  command_queue_.reset(device_->newCommandQueue());
  if (!command_queue_) {
    LOG_ERROR("Failed to create Metal command queue");
    return false;
  }
  graphics_queue_ = std::make_unique<MetalRHICommandQueue>(this);
  device_name_ = ToString(device_->name());
  LOG_INFO("Metal device initialized: {}", device_name_);
  return true;
}

void MetalRHIDevice::WaitIdle() {
  for (auto &command_buffer : submitted_command_buffers_) {
    if (command_buffer) {
      command_buffer->waitUntilCompleted();
    }
  }
  submitted_command_buffers_.clear();
}

std::string MetalRHIDevice::GetDeviceName() const { return device_name_; }

IRHICommandQueue *MetalRHIDevice::GetQueue(RHIQueueType type) const {
  return type == RHIQueueType::Graphics ? graphics_queue_.get() : nullptr;
}

std::unique_ptr<IRHITimelineFence>
MetalRHIDevice::CreateTimelineFence(uint64_t initial_value) {
  auto fence =
      std::make_unique<MetalRHITimelineFence>(device_.get(), initial_value);
  return fence->IsValid() ? std::move(fence) : nullptr;
}

bool MetalRHIDevice::SupportsTextureFormat(RHIFormat format) const {
  return HasTextureFormatFeatures(
      GetTextureFormatFeatures(format),
      TextureFormatFeature(RHITextureFormatFeature::Sampled));
}

RHITextureFormatFeatureFlags
MetalRHIDevice::GetTextureFormatFeatures(RHIFormat format) const {
  if (!SupportsMetalPixelFormat(format)) {
    return 0;
  }
  if (IsBCTextureFormat(format)) {
    if (!device_ || !device_->supportsBCTextureCompression()) {
      return 0;
    }
  } else if (IsASTCTextureFormat(format) || IsETC2TextureFormat(format)) {
    if (!SupportsAppleTextureCompression(device_.get())) {
      return 0;
    }
  }

  RHITextureFormatFeatureFlags features =
      TextureFormatFeature(RHITextureFormatFeature::Sampled) |
      TextureFormatFeature(RHITextureFormatFeature::TransferSrc) |
      TextureFormatFeature(RHITextureFormatFeature::TransferDst) |
      TextureFormatFeature(RHITextureFormatFeature::BlitSrc) |
      TextureFormatFeature(RHITextureFormatFeature::BlitDst);

  if (format == RHIFormat::D32_SFLOAT) {
    return features |
           TextureFormatFeature(RHITextureFormatFeature::DepthAttachment);
  }

  const bool compressed = IsBCTextureFormat(format) ||
                          IsASTCTextureFormat(format) ||
                          IsETC2TextureFormat(format);
  if (!compressed) {
    features |= TextureFormatFeature(RHITextureFormatFeature::LinearFiltering);
    switch (format) {
    case RHIFormat::R8_UNORM:
    case RHIFormat::R8G8B8A8_UNORM:
    case RHIFormat::R8G8B8A8_SRGB:
    case RHIFormat::B8G8R8A8_UNORM:
    case RHIFormat::B8G8R8A8_SRGB:
    case RHIFormat::R16G16_SFLOAT:
    case RHIFormat::R16G16B16A16_SFLOAT:
      features |=
          TextureFormatFeature(RHITextureFormatFeature::ColorAttachment);
      break;
    default:
      break;
    }

    switch (format) {
    case RHIFormat::R8_UNORM:
    case RHIFormat::R8G8B8A8_UNORM:
    case RHIFormat::B8G8R8A8_UNORM:
    case RHIFormat::R16G16_SFLOAT:
    case RHIFormat::R16G16B16A16_SFLOAT:
    case RHIFormat::R32G32B32A32_SFLOAT:
      features |= TextureFormatFeature(RHITextureFormatFeature::Storage);
      break;
    default:
      break;
    }
  }
  return features;
}

RHIBackendCapabilities MetalRHIDevice::GetCapabilities() const {
  RHIBackendCapabilities capabilities{};
  if (!device_) {
    return capabilities;
  }

  capabilities.supports_compute = true;
  capabilities.supports_buffer_readback = true;
  capabilities.supports_texture_readback = true;
  capabilities.supports_depth_sampling =
      SupportsTextureFormat(RHIFormat::D32_SFLOAT);
  capabilities.supports_mrt = true;
  capabilities.supports_secondary_command_buffers = true;
  capabilities.supports_swapchain_capture = true;
  capabilities.supports_compressed_texture_family_bc =
      device_->supportsBCTextureCompression();
  capabilities.supports_compressed_texture_family_etc2 =
      SupportsTextureFormat(RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK);
  capabilities.supports_compressed_texture_family_astc =
      SupportsTextureFormat(RHIFormat::ASTC_4x4_UNORM_BLOCK);
  capabilities.max_color_attachments = 8;
  capabilities.max_texture_dimension_2d =
      device_->supportsFamily(MTL::GPUFamilyMac1) ||
              device_->supportsFamily(MTL::GPUFamilyMac2) ||
              device_->supportsFamily(MTL::GPUFamilyMetal3) ||
              device_->supportsFamily(MTL::GPUFamilyMetal4)
          ? 16384
          : 8192;
  capabilities.max_storage_buffer_range =
      static_cast<uint64_t>(device_->maxBufferLength());
  capabilities.min_storage_buffer_offset_alignment = 1;
  return capabilities;
}

RHIMemorySnapshot MetalRHIDevice::GetMemorySnapshot() const {
  RHIMemorySnapshot snapshot;
  if (!device_) {
    return snapshot;
  }
  snapshot.available = true;
  snapshot.usage_bytes =
      static_cast<uint64_t>(device_->currentAllocatedSize());
  snapshot.budget_bytes = device_->recommendedMaxWorkingSetSize();
  return snapshot;
}

std::unique_ptr<IRHICommandBuffer> MetalRHIDevice::CreateCommandBuffer(
    const RHICommandBufferDesc &desc) {
  return std::make_unique<MetalRHICommandBuffer>(this, desc);
}

void MetalRHIDevice::TrackSubmittedCommandBuffer(
    MTL::CommandBuffer *command_buffer) {
  if (command_buffer) {
    command_buffer->retain();
    submitted_command_buffers_.emplace_back(command_buffer);
  }
}

void MetalRHIDevice::SetCurrentDrawable(CA::MetalDrawable *drawable) {
  current_drawable_ = drawable;
}

MTL::Texture *MetalRHIDevice::CurrentDrawableTexture() const {
  return current_drawable_ ? current_drawable_->texture() : nullptr;
}

void MetalRHIDevice::ClearCurrentDrawable() { current_drawable_ = nullptr; }

MetalRHISwapchain::MetalRHISwapchain() = default;

MetalRHISwapchain::~MetalRHISwapchain() {
  ReleaseCurrentDrawable();
  if (device_) {
    device_->ClearCurrentDrawable();
  }
}

bool MetalRHISwapchain::Initialize(IRHIDevice *device,
                                   const RHINativeSurface &surface,
                                   const SwapchainConfig &config) {
  device_ = AsMetalDevice(device);
  if (!device_ || !surface.IsValid()) {
    return false;
  }
  width_ = std::max(1u, config.width);
  height_ = std::max(1u, config.height);
  config_ = config;
  config_.width = width_;
  config_.height = height_;
  display_sync_enabled_ =
      config.presentation_policy !=
      PresentationPolicy::UncappedAllowTearing;
  if (surface.type == RHINativeSurfaceType::MacOSMetalLayer) {
    external_layer_ = true;
    layer_ = static_cast<CA::MetalLayer *>(surface.handle);
    layer_->setDevice(device_->NativeDevice());
    layer_->setPixelFormat(MTL::PixelFormatBGRA8Unorm_sRGB);
    layer_->setFramebufferOnly(false);
    layer_->setDisplaySyncEnabled(display_sync_enabled_);
    layer_->setDrawableSize(CGSizeMake(width_, height_));
  } else if (surface.type == RHINativeSurfaceType::GLFW) {
    glfw_window_ = surface.handle;
    auto *glfw_window = static_cast<GLFWwindow *>(glfw_window_);
    platform::GLFWMetalLayerDesc layer_desc;
    layer_desc.mtl_device = device_->NativeDevice();
    layer_desc.width = width_;
    layer_desc.height = height_;
    layer_desc.srgb = true;
    layer_desc.framebuffer_only = false;
    layer_desc.display_sync_enabled = display_sync_enabled_;
    layer_ = static_cast<CA::MetalLayer *>(
        platform::CreateOrGetMetalLayerFromGLFWWindow(glfw_window, layer_desc));
  } else {
    LOG_ERROR("Metal swapchain requires GLFW or a macOS CAMetalLayer");
    return false;
  }
  if (!layer_) {
    LOG_ERROR("Failed to create CAMetalLayer for GLFW window");
    return false;
  }
  layer_->setMaximumDrawableCount(kMetalSwapchainImageCount);
  if (!CreateDepthTexture()) {
    return false;
  }
  valid_ = true;
  LOG_INFO("Metal swapchain initialized: {}x{}", width_, height_);
  return true;
}

bool MetalRHISwapchain::Recreate(uint32_t new_width, uint32_t new_height) {
  SwapchainConfig requested = config_;
  requested.width = new_width;
  requested.height = new_height;
  return Reconfigure(requested);
}

bool MetalRHISwapchain::Reconfigure(const SwapchainConfig &config) {
  if (config.width == width_ && config.height == height_) {
    config_ = config;
    return valid_;
  }
  const uint32_t previous_width = width_;
  const uint32_t previous_height = height_;
  const SwapchainConfig previous_config = config_;
  width_ = std::max(1u, config.width);
  height_ = std::max(1u, config.height);
  ReleaseCurrentDrawable();
  ResizeLayerDrawable();
  if (!CreateDepthTexture()) {
    width_ = previous_width;
    height_ = previous_height;
    config_ = previous_config;
    ResizeLayerDrawable();
    valid_ = CreateDepthTexture();
    return false;
  }
  config_ = config;
  config_.width = width_;
  config_.height = height_;
  valid_ = true;
  return true;
}

bool MetalRHISwapchain::AcquireNextImage(RHIAcquiredImage *out_image) {
  if (!out_image || !layer_ || !device_) {
    return false;
  }
  ReleaseCurrentDrawable();
  ResizeLayerDrawable();
  NS::AutoreleasePool *pool = NS::AutoreleasePool::alloc()->init();
  current_drawable_ = layer_->nextDrawable();
  if (!current_drawable_) {
    pool->drain();
    LOG_WARN("CAMetalLayer nextDrawable returned null");
    return false;
  }
  current_drawable_->retain();
  pool->drain();
  device_->SetCurrentDrawable(current_drawable_);
  out_image->image_index = 0;
  out_image->present_token =
      std::make_unique<MetalRHIPresentToken>(this, 0);
  return true;
}

bool MetalRHISwapchain::Present(RHIAcquiredImage &&image) {
  auto *token = AsMetal<MetalRHIPresentToken>(image.present_token.get());
  if (!token || token->owner_ != this ||
      token->image_index_ != image.image_index || !token->submitted_) {
    return false;
  }
  ReleaseCurrentDrawable();
  if (device_) {
    device_->ClearCurrentDrawable();
  }
  return true;
}

bool MetalRHISwapchain::IsValid() const {
  return valid_ && layer_ != nullptr && width_ > 0 && height_ > 0;
}

void *MetalRHISwapchain::NativeImage(uint32_t) const {
  return current_drawable_ ? current_drawable_->texture() : nullptr;
}

void *MetalRHISwapchain::NativeImageView(uint32_t) const {
  return current_drawable_ ? current_drawable_->texture() : nullptr;
}

bool MetalRHISwapchain::CaptureImage(uint32_t,
                                     RHISwapchainCapture *out_capture) {
  if (!out_capture || !current_drawable_) {
    return false;
  }
  MTL::Texture *texture = current_drawable_->texture();
  if (!texture) {
    return false;
  }
  out_capture->width = width_;
  out_capture->height = height_;
  out_capture->rgba8.assign(static_cast<size_t>(width_) * height_ * 4, 0);

  std::vector<uint8_t> bgra(out_capture->rgba8.size());
  texture->getBytes(bgra.data(), static_cast<NS::UInteger>(width_ * 4),
                    MTL::Region::Make2D(0, 0, width_, height_), 0);
  for (size_t i = 0; i + 3 < bgra.size(); i += 4) {
    out_capture->rgba8[i + 0] = bgra[i + 2];
    out_capture->rgba8[i + 1] = bgra[i + 1];
    out_capture->rgba8[i + 2] = bgra[i + 0];
    out_capture->rgba8[i + 3] = bgra[i + 3];
  }
  return true;
}

uint32_t MetalRHISwapchain::GetImageCount() const {
  return kMetalSwapchainImageCount;
}

uint32_t MetalRHISwapchain::GetWidth() const { return width_; }

uint32_t MetalRHISwapchain::GetHeight() const { return height_; }

void *MetalRHISwapchain::NativeDepthImage() const {
  return depth_texture_.get();
}

void *MetalRHISwapchain::NativeDepthImageView() const {
  return depth_texture_.get();
}

RHIFormat MetalRHISwapchain::GetColorFormat() const {
  return RHIFormat::B8G8R8A8_SRGB;
}

bool MetalRHISwapchain::CreateDepthTexture() {
  if (!device_) {
    return false;
  }
  MTL::TextureDescriptor *desc = MTL::TextureDescriptor::texture2DDescriptor(
      MTL::PixelFormatDepth32Float, width_, height_, false);
  desc->setUsage(MTL::TextureUsageRenderTarget);
  desc->setStorageMode(MTL::StorageModePrivate);
  depth_texture_.reset(device_->NativeDevice()->newTexture(desc));
  return depth_texture_.get() != nullptr;
}

void MetalRHISwapchain::ReleaseCurrentDrawable() {
  if (current_drawable_) {
    current_drawable_->release();
    current_drawable_ = nullptr;
  }
}

void MetalRHISwapchain::ResizeLayerDrawable() {
  if (external_layer_ && layer_) {
    layer_->setDrawableSize(CGSizeMake(width_, height_));
    return;
  }
  if (!glfw_window_ || !layer_) {
    return;
  }
  platform::ResizeMetalLayerForGLFWWindow(
      static_cast<GLFWwindow *>(glfw_window_), layer_);
}

MetalRHITimelineFence::MetalRHITimelineFence(MTL::Device *device,
                                             uint64_t initial_value) {
  if (device) {
    event_.reset(device->newSharedEvent());
  }
  if (event_) {
    event_->setSignaledValue(initial_value);
  }
}

uint64_t MetalRHITimelineFence::GetCompletedValue() const {
  return event_ ? event_->signaledValue() : 0;
}

bool MetalRHITimelineFence::Wait(uint64_t value, uint64_t timeout) {
  if (!event_) {
    return false;
  }
  const uint64_t timeout_ms =
      timeout == UINT64_MAX
          ? UINT64_MAX
          : timeout / 1000000u + (timeout % 1000000u != 0 ? 1u : 0u);
  return event_->waitUntilSignaledValue(value, timeout_ms);
}

bool MetalRHICommandQueue::Submit(const RHISubmitInfo &submit_info) {
  if (!device_ || submit_info.command_buffers.empty()) {
    return false;
  }
  std::vector<MetalRHICommandBuffer *> command_buffers;
  command_buffers.reserve(submit_info.command_buffers.size());
  for (IRHICommandBuffer *command_buffer : submit_info.command_buffers) {
    auto *metal_command_buffer = AsMetal<MetalRHICommandBuffer>(command_buffer);
    if (!metal_command_buffer ||
        metal_command_buffer->GetLevel() != RHICommandBufferLevel::Primary ||
        metal_command_buffer->recording_ ||
        !metal_command_buffer->command_buffer_) {
      return false;
    }
    command_buffers.push_back(metal_command_buffer);
  }

  MTL::CommandBuffer *first = command_buffers.front()->command_buffer_.get();
  MTL::CommandBuffer *last = command_buffers.back()->command_buffer_.get();
  for (const RHIFencePoint &point : submit_info.wait_fences) {
    auto *fence = AsMetal<MetalRHITimelineFence>(point.fence);
    if (!fence || !fence->IsValid()) {
      return false;
    }
    first->encodeWait(fence->NativeEvent(), point.value);
  }
  for (const RHIFencePoint &point : submit_info.signal_fences) {
    auto *fence = AsMetal<MetalRHITimelineFence>(point.fence);
    if (!fence || !fence->IsValid()) {
      return false;
    }
    last->encodeSignalEvent(fence->NativeEvent(), point.value);
  }

  MetalRHIPresentToken *present_token = nullptr;
  if (submit_info.present_token) {
    present_token = AsMetal<MetalRHIPresentToken>(submit_info.present_token);
    if (!present_token || present_token->submitted_) {
      return false;
    }
  }

  for (MetalRHICommandBuffer *command_buffer : command_buffers) {
    device_->TrackSubmittedCommandBuffer(command_buffer->command_buffer_.get());
    command_buffer->command_buffer_->commit();
    command_buffer->DrainAutoreleasePool();
  }
  if (present_token) {
    present_token->submitted_ = true;
  }
  return true;
}

bool MetalRHICommandQueue::WaitIdle() {
  if (!device_) {
    return false;
  }
  device_->WaitIdle();
  return true;
}

} // namespace leisure

