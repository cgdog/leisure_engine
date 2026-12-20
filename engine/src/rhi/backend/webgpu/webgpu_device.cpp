#include <leisure/core/logger.h>

#include <algorithm>
#include <string_view>
#include <utility>

#include "webgpu_commands.h"
#include "webgpu_interop.h"

namespace leisure::webgpu {
namespace {

std::string AdapterName(const wgpu::Adapter& adapter) {
  // Browsers may withhold the model or ignore the requested power preference.
  // Report only the identity actually returned by the selected adapter.
  wgpu::AdapterInfo info;
  if (adapter.GetInfo(&info) != wgpu::Status::Success) return "WebGPU";
  std::string name(std::string_view{info.description});
  if (name.empty()) {
    name = std::string_view{info.vendor};
    const std::string_view architecture = info.architecture;
    if (!architecture.empty()) {
      if (!name.empty()) name += ' ';
      name += architecture;
    }
  }
  return name.empty() ? "WebGPU" : "WebGPU (" + name + ")";
}

class Fence final : public Object<Fence, IRHITimelineFence> {
 public:
  Fence(Queue& queue, uint64_t initial)
      : queue(queue), last(initial), completed_(initial) {}
  void Signal(uint64_t serial, uint64_t value) {
    points_.push_back({serial, value});
    last = value;
    GetCompletedValue();
  }
  uint64_t GetCompletedValue() const override {
    const auto serial = queue.Completed();
    while (!points_.empty() && points_.front().serial <= serial) {
      completed_ = points_.front().value;
      points_.pop_front();
    }
    return completed_;
  }
  bool Wait(uint64_t value, uint64_t timeout) override {
    if (value <= GetCompletedValue()) return true;
    for (const auto& point : points_) {
      if (point.value >= value) return queue.Wait(point.serial, timeout);
    }
    return false;
  }

  Queue& queue;
  uint64_t last;

 private:
  struct Point {
    uint64_t serial, value;
  };
  mutable uint64_t completed_;
  mutable std::deque<Point> points_;
};

class PresentToken final : public Object<PresentToken, IRHIPresentToken> {
 public:
  explicit PresentToken(Swapchain* owner) : owner(owner) {}
  Swapchain* owner;
  bool submitted = false;
};

}  // namespace

Device::~Device() {
  if (handle) {
    WaitIdle();
    handle.Destroy();
  }
}

bool Device::Initialize() {
  if (config_.adapter_index.value_or(0) != 0) {
    LOG_ERROR("WebGPU exposes only the browser-selected adapter at index 0");
    return false;
  }
  const auto timed = wgpu::InstanceFeatureName::TimedWaitAny;
  wgpu::InstanceDescriptor instance_desc;
  instance_desc.requiredFeatures = &timed;
  instance_desc.requiredFeatureCount = 1;
  instance = wgpu::CreateInstance(&instance_desc);
  if (!instance) return false;

  wgpu::RequestAdapterOptions options;
  if (config_.adapter_preference == RHIAdapterPreference::HighPerformance)
    options.powerPreference = wgpu::PowerPreference::HighPerformance;
  if (config_.adapter_preference == RHIAdapterPreference::MinimumPower)
    options.powerPreference = wgpu::PowerPreference::LowPower;
  options.forceFallbackAdapter =
      config_.adapter_preference == RHIAdapterPreference::Software;
  // Timed waits suspend the Wasm stack through JSPI. No browser event loop is
  // blocked.
  auto requested = instance.RequestAdapter(
      &options, wgpu::CallbackMode::WaitAnyOnly,
      [this](wgpu::RequestAdapterStatus status, wgpu::Adapter value,
             wgpu::StringView message) {
        if (status == wgpu::RequestAdapterStatus::Success)
          adapter = std::move(value);
        else
          LOG_ERROR("WebGPU adapter request failed: {}",
                    std::string_view(message));
      });
  if (instance.WaitAny(requested, UINT64_MAX) != wgpu::WaitStatus::Success ||
      !adapter)
    return false;
  name_ = AdapterName(adapter);
  wgpu::Limits available;
  if (adapter.GetLimits(&available) != wgpu::Status::Success) return false;
  wgpu::Limits required;
  required.maxBufferSize = available.maxBufferSize;
  required.maxStorageBufferBindingSize = available.maxStorageBufferBindingSize;
  required.maxStorageBuffersPerShaderStage =
      available.maxStorageBuffersPerShaderStage;
  required.maxColorAttachmentBytesPerSample =
      available.maxColorAttachmentBytesPerSample;
  required.maxTextureDimension2D = available.maxTextureDimension2D;
  std::vector<wgpu::FeatureName> features;
  for (auto feature : {wgpu::FeatureName::Float32Filterable,
                       wgpu::FeatureName::TextureCompressionBC,
                       wgpu::FeatureName::TextureCompressionETC2,
                       wgpu::FeatureName::TextureCompressionASTC}) {
    if (adapter.HasFeature(feature)) features.push_back(feature);
  }
  wgpu::DeviceDescriptor desc;
  desc.requiredLimits = &required;
  desc.requiredFeatureCount = features.size();
  desc.requiredFeatures = features.data();
  desc.SetUncapturedErrorCallback(
      [](const wgpu::Device&, wgpu::ErrorType type, wgpu::StringView message) {
        LOG_ERROR("WebGPU error {}: {}", static_cast<int>(type),
                  std::string_view(message));
      });
  desc.SetDeviceLostCallback(
      wgpu::CallbackMode::WaitAnyOnly,
      [](const wgpu::Device&, wgpu::DeviceLostReason reason,
         wgpu::StringView message) {
        if (reason == wgpu::DeviceLostReason::Unknown)
          LOG_ERROR("WebGPU device lost: {}", std::string_view(message));
      });
  auto created = adapter.RequestDevice(
      &desc, wgpu::CallbackMode::WaitAnyOnly,
      [this](wgpu::RequestDeviceStatus status, wgpu::Device value,
             wgpu::StringView message) {
        if (status == wgpu::RequestDeviceStatus::Success)
          handle = std::move(value);
        else
          LOG_ERROR("WebGPU device request failed: {}",
                    std::string_view(message));
      });
  if (instance.WaitAny(created, UINT64_MAX) != wgpu::WaitStatus::Success ||
      !handle || handle.GetLimits(&limits) != wgpu::Status::Success)
    return false;
  queue.handle = handle.GetQueue();
  wgpu::BindGroupLayoutEntry entry;
  entry.visibility = wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment |
                     wgpu::ShaderStage::Compute;
  entry.buffer.type = wgpu::BufferBindingType::Uniform;
  entry.buffer.hasDynamicOffset = true;
  wgpu::BindGroupLayoutDescriptor params;
  params.entryCount = 1;
  params.entries = &entry;
  transient_layout = handle.CreateBindGroupLayout(&params);
  nearest = handle.CreateSampler();
  LOG_INFO("WebGPU initialized, max storage binding {} bytes",
           limits.maxStorageBufferBindingSize);
  return queue.handle && transient_layout && nearest;
}

IRHICommandQueue* Device::GetQueue(RHIQueueType type) const {
  return type == RHIQueueType::Graphics ? &queue : nullptr;
}

void Device::WaitIdle() {
  if (queue.handle && !failed) queue.WaitIdle();
}

std::unique_ptr<IRHITimelineFence> Device::CreateTimelineFence(
    uint64_t initial) {
  return std::make_unique<Fence>(queue, initial);
}

std::unique_ptr<IRHICommandBuffer> Device::CreateCommandBuffer(
    const RHICommandBufferDesc& desc) {
  if (desc.level != RHICommandBufferLevel::Primary) return nullptr;
  return std::make_unique<Commands>(*this);
}

RHIBackendCapabilities Device::GetCapabilities() const {
  RHIBackendCapabilities caps;
  if (!handle) return caps;
  caps.supports_compute = true;
  caps.supports_buffer_readback = true;
  caps.supports_texture_readback = true;
  caps.supports_depth_sampling = true;
  caps.supports_mrt = limits.maxColorAttachments > 1;
  caps.supports_swapchain_capture = true;
  caps.supports_compressed_texture_family_bc =
      handle.HasFeature(wgpu::FeatureName::TextureCompressionBC);
  caps.supports_compressed_texture_family_etc2 =
      handle.HasFeature(wgpu::FeatureName::TextureCompressionETC2);
  caps.supports_compressed_texture_family_astc =
      handle.HasFeature(wgpu::FeatureName::TextureCompressionASTC);
  caps.max_color_attachments = limits.maxColorAttachments;
  caps.max_texture_dimension_2d = limits.maxTextureDimension2D;
  caps.max_storage_buffer_range = limits.maxStorageBufferBindingSize;
  caps.min_storage_buffer_offset_alignment =
      limits.minStorageBufferOffsetAlignment;
  return caps;
}

uint64_t Queue::TrackSubmission() {
  auto& submission = pending_.emplace_back();
  submission.serial = ++submitted_;
  submission.future = handle.OnSubmittedWorkDone(
      wgpu::CallbackMode::WaitAnyOnly,
      [&submission](wgpu::QueueWorkDoneStatus status, wgpu::StringView) {
        // An instance may cancel outstanding callbacks after the queue is gone.
        if (status != wgpu::QueueWorkDoneStatus::CallbackCancelled)
          submission.status = status;
      });
  return submitted_;
}

uint64_t Queue::Completed() {
  if (!device.failed && device.instance.WaitAny(device.handle.GetLostFuture(),
                                                0) == wgpu::WaitStatus::Success)
    device.failed = true;
  while (!pending_.empty() && !device.failed) {
    auto& point = pending_.front();
    if (device.instance.WaitAny(point.future, 0) != wgpu::WaitStatus::Success)
      break;
    if (point.status != wgpu::QueueWorkDoneStatus::Success) {
      device.failed = true;
      break;
    }
    completed_ = point.serial;
    pending_.pop_front();
  }
  return completed_;
}

bool Queue::Wait(uint64_t serial, uint64_t timeout) {
  if (serial <= Completed()) return true;
  if (device.failed || serial > submitted_ || timeout == 0) return false;
  // Work-done promises resolve in queue order. Wait once for the requested
  // serial, then retire all earlier futures with non-suspending polls.
  auto future = pending_[serial - completed_ - 1].future;
  return device.instance.WaitAny(future, timeout) ==
             wgpu::WaitStatus::Success &&
         serial <= Completed();
}

bool Queue::WaitIdle() {
  return !device.failed && Wait(TrackSubmission(), UINT64_MAX);
}

bool Queue::Submit(const RHISubmitInfo& info) {
  if (!handle || device.failed) return false;
  auto* token = Cast<PresentToken>(info.present_token);
  if (info.present_token &&
      (!token || token->submitted || token->owner->device != &device))
    return false;
  // All work is ordered on the single WebGPU queue. Future, unsignalled
  // dependencies would deadlock, and are rejected before consuming commands.
  for (const auto& point : info.wait_fences) {
    auto* fence = Cast<Fence>(point.fence);
    if (!fence || &fence->queue != this || point.value > fence->last)
      return false;
  }
  for (size_t i = 0; i < info.signal_fences.size(); ++i) {
    const auto& point = info.signal_fences[i];
    auto* fence = Cast<Fence>(point.fence);
    if (!fence || &fence->queue != this || point.value <= fence->last)
      return false;
    for (size_t j = 0; j < i; ++j) {
      const auto& earlier = info.signal_fences[j];
      if (point.fence == earlier.fence && point.value <= earlier.value)
        return false;
    }
  }
  std::vector<wgpu::CommandBuffer> buffers;
  buffers.reserve(info.command_buffers.size());
  for (auto* buffer : info.command_buffers) {
    auto* commands = Cast<Commands>(buffer);
    if (!commands || &commands->device != &device || !commands->result ||
        std::any_of(buffers.begin(), buffers.end(), [&](const auto& value) {
          return value.Get() == commands->result.Get();
        }))
      return false;
    buffers.push_back(commands->result);
  }
  handle.Submit(buffers.size(), buffers.data());
  for (auto* buffer : info.command_buffers)
    Cast<Commands>(buffer)->result = nullptr;
  if (token) token->submitted = true;
  if (!info.signal_fences.empty()) {
    const auto serial = TrackSubmission();
    for (const auto& point : info.signal_fences)
      Cast<Fence>(point.fence)->Signal(serial, point.value);
  }
  return true;
}

bool Swapchain::Initialize(IRHIDevice* owner, const RHINativeSurface& native,
                           const SwapchainConfig& config) {
  device = Cast<Device>(owner);
  if (!device || !native.IsValid() ||
      native.type != RHINativeSurfaceType::WebCanvas)
    return false;
  wgpu::EmscriptenSurfaceSourceCanvasHTMLSelector source;
  source.selector = static_cast<const char*>(native.handle);
  wgpu::SurfaceDescriptor desc;
  desc.nextInChain = &source;
  surface_ = device->instance.CreateSurface(&desc);
  wgpu::SurfaceCapabilities caps;
  if (!surface_ ||
      surface_.GetCapabilities(device->adapter, &caps) !=
          wgpu::Status::Success ||
      !caps.formatCount)
    return false;
  format_ = caps.formats[0];
  if (format_ == wgpu::TextureFormat::BGRA8Unorm)
    color_ = RHIFormat::B8G8R8A8_SRGB;
  else if (format_ == wgpu::TextureFormat::RGBA8Unorm)
    color_ = RHIFormat::R8G8B8A8_SRGB;
  else
    return false;
  return Reconfigure(config);
}

bool Swapchain::Recreate(uint32_t width, uint32_t height) {
  auto config = config_;
  config.width = width;
  config.height = height;
  return Reconfigure(config);
}

bool Swapchain::Reconfigure(const SwapchainConfig& config) {
  if (!surface_ || !config.width || !config.height || current || device->failed ||
      std::max(config.width, config.height) > device->limits.maxTextureDimension2D)
    return false;
  const auto srgb = Format(color_);
  wgpu::SurfaceConfiguration surface;
  surface.device = device->handle;
  surface.format = format_;
  surface.width = config.width;
  surface.height = config.height;
  surface.usage =
      wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc;
  surface.viewFormatCount = 1;
  surface.viewFormats = &srgb;
  surface.alphaMode = config.transparent
                          ? wgpu::CompositeAlphaMode::Premultiplied
                          : wgpu::CompositeAlphaMode::Opaque;
  wgpu::TextureDescriptor desc;
  desc.size = {config.width, config.height, 1};
  desc.format = wgpu::TextureFormat::Depth32Float;
  desc.usage = wgpu::TextureUsage::RenderAttachment;
  auto texture = device->handle.CreateTexture(&desc);
  if (!texture) return false;
  auto replacement = texture.CreateView();
  if (!replacement) return false;
  surface_.Configure(&surface);
  depth = std::move(replacement);
  config_ = config;
  config_.max_frames_in_flight = std::max(1u, config.max_frames_in_flight);
  next_slot_ = 0;
  return IsValid();
}

bool Swapchain::AcquireNextImage(RHIAcquiredImage* out) {
  if (!out || !IsValid() || current) return false;
  wgpu::SurfaceTexture acquired;
  surface_.GetCurrentTexture(&acquired);
  if (acquired.status != wgpu::SurfaceGetCurrentTextureStatus::SuccessOptimal &&
      acquired.status !=
          wgpu::SurfaceGetCurrentTextureStatus::SuccessSuboptimal)
    return false;
  wgpu::TextureViewDescriptor desc;
  desc.format = Format(color_);
  if (!acquired.texture) return false;
  view = acquired.texture.CreateView(&desc);
  if (!view) return false;
  current = std::move(acquired.texture);
  slot = next_slot_;
  next_slot_ = (slot + 1) % GetImageCount();
  *out = {slot, std::make_unique<PresentToken>(this)};
  return bool(view);
}

bool Swapchain::Present(RHIAcquiredImage&& image) {
  auto* token = Cast<PresentToken>(image.present_token.get());
  if (!token || token->owner != this || !token->submitted ||
      image.image_index != slot || !current)
    return false;
  // The browser presents at the animation-frame boundary. Canvas textures
  // expire there and must never be cached as physical swapchain images.
  image.present_token.reset();
  current = nullptr;
  view = nullptr;
  return true;
}

bool Swapchain::CaptureImage(uint32_t index, RHISwapchainCapture* out) {
  if (!out || !current || slot != index) return false;
  auto encoder = device->handle.CreateCommandEncoder();
  auto capture = RecordReadback(*device, encoder, current, color_);
  if (!capture) return false;
  auto command = encoder.Finish();
  device->queue.handle.Submit(1, &command);
  return capture->Read(*out);
}

}  // namespace leisure::webgpu

namespace leisure {
WGPUDevice GetWebGPUDevice(IRHIDevice* device) {
  auto* backend = webgpu::Cast<webgpu::Device>(device);
  return backend ? backend->handle.Get() : nullptr;
}
}  // namespace leisure
