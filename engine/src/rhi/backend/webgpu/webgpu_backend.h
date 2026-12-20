#pragma once

#include <webgpu/webgpu_cpp.h>

#include <deque>
#include <span>

#include "leisure/rhi/rhi_environment.h"
#include "leisure/rhi/rhi_factory.h"

namespace leisure::webgpu {

template <class T, class Interface>
using Object = RHIBackendObject<RHIBackend::WebGPU, T, Interface>;

template <class T, class Interface>
T* Cast(Interface* object) {
  return RHIBackendCast<T, RHIBackend::WebGPU>(object);
}

class Device;
class Commands;

class Queue final : public Object<Queue, IRHICommandQueue> {
 public:
  explicit Queue(Device& owner) : device(owner) {}
  RHIQueueType GetType() const override { return RHIQueueType::Graphics; }
  bool Submit(const RHISubmitInfo&) override;
  bool WaitIdle() override;
  bool Wait(uint64_t serial, uint64_t timeout);
  uint64_t Completed();
  Device& device;
  wgpu::Queue handle;

 private:
  struct Submission {
    uint64_t serial;
    wgpu::Future future;
    wgpu::QueueWorkDoneStatus status{};
  };
  uint64_t TrackSubmission();
  uint64_t submitted_ = 0;
  uint64_t completed_ = 0;
  std::deque<Submission> pending_;
};

class Device final : public Object<Device, IRHIDevice> {
 public:
  explicit Device(const RHIDeviceConfig& config) : config_(config) {}
  ~Device() override;
  bool Initialize() override;
  void WaitIdle() override;
  std::string GetDeviceName() const override { return name_; }
  IRHICommandQueue* GetQueue(RHIQueueType type) const override;
  std::unique_ptr<IRHITimelineFence> CreateTimelineFence(uint64_t) override;
  bool SupportsTextureFormat(RHIFormat format) const override;
  RHITextureFormatFeatureFlags GetTextureFormatFeatures(
      RHIFormat) const override;
  RHIBackendCapabilities GetCapabilities() const override;
  std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer(
      const RHICommandBufferDesc&) override;

  wgpu::Instance instance;
  wgpu::Adapter adapter;
  wgpu::Device handle;
  wgpu::Limits limits;
  wgpu::BindGroupLayout transient_layout;
  wgpu::Sampler nearest;
  mutable Queue queue{*this};
  bool failed = false;

 private:
  RHIDeviceConfig config_;
  std::string name_ = "WebGPU";
};

class Swapchain final : public Object<Swapchain, IRHISwapchain> {
 public:
  bool Initialize(IRHIDevice*, const RHINativeSurface&,
                  const SwapchainConfig&) override;
  bool Recreate(uint32_t width, uint32_t height) override;
  bool Reconfigure(const SwapchainConfig&) override;
  bool AcquireNextImage(RHIAcquiredImage*) override;
  bool Present(RHIAcquiredImage&&) override;
  bool IsValid() const override { return surface_ && depth && !device->failed; }
  bool CaptureImage(uint32_t, RHISwapchainCapture*) override;
  uint32_t GetImageCount() const override {
    return config_.max_frames_in_flight;
  }
  uint32_t GetWidth() const override { return config_.width; }
  uint32_t GetHeight() const override { return config_.height; }
  RHIFormat GetColorFormat() const override { return color_; }
  Device* device = nullptr;
  wgpu::Texture current;
  wgpu::TextureView view;
  wgpu::TextureView depth;
  uint32_t slot = 0;

 private:
  SwapchainConfig config_{};
  RHIFormat color_ = RHIFormat::Undefined;
  wgpu::TextureFormat format_{};
  wgpu::Surface surface_;
  uint32_t next_slot_ = 0;
};

class Buffer final : public Object<Buffer, IRHIBuffer> {
 public:
  Buffer(IRHIDevice*, const RHIBufferDesc&);
  size_t GetSize() const override { return size_; }
  bool UpdateData(const void*, size_t, size_t) override;
  bool ReadData(void*, size_t, size_t) const override;
  bool IsValid() const override { return bool(handle); }
  wgpu::Buffer handle;

 private:
  Device* device_;
  size_t size_;
};

wgpu::TextureFormat Format(RHIFormat format);

class Texture final : public Object<Texture, IRHITexture> {
 public:
  Texture(IRHIDevice*, const RHITextureDataDesc&);
  Texture(IRHIDevice*, uint32_t width, uint32_t height, RHIFormat,
          RHITextureUsage, const void*);
  Texture(IRHIDevice*, uint32_t width, uint32_t height, uint32_t layers,
          RHIFormat, RHITextureUsage);
  Texture(IRHIDevice*, uint32_t size, RHIFormat, RHITextureUsage,
          uint32_t levels, const CubeMapFaceData*);
  uint32_t GetWidth() const override { return width_; }
  uint32_t GetHeight() const override { return height_; }
  uint32_t GetLayerCount() const override { return layers_; }
  uint32_t GetMipLevels() const override { return levels_; }
  RHIFormat GetFormat() const override { return format_; }
  bool IsValid() const override { return bool(view); }
  RHITextureState GetState(uint32_t layer, uint32_t mip) const override;
  void SetState(RHITextureState, uint32_t layer, uint32_t mip) override;
  bool ReadData(void*, size_t, size_t, uint32_t, uint32_t) const override;
  wgpu::TextureView Attachment(uint32_t layer = 0, uint32_t mip = 0);
  wgpu::TextureView SampledView(RHISampledTextureDimension);
  wgpu::Texture handle;
  wgpu::TextureView view;

 private:
  Device* device_;
  uint32_t width_, height_, layers_, levels_;
  RHIFormat format_;
  std::vector<RHITextureState> states_;
  std::vector<wgpu::TextureView> attachments_;
  wgpu::TextureView array_view_;
};

std::unique_ptr<IRHIImageReadback> RecordReadback(Device&,
                                                  const wgpu::CommandEncoder&,
                                                  const wgpu::Texture&,
                                                  RHIFormat);

class Sampler final : public Object<Sampler, IRHISampler> {
 public:
  Sampler(IRHIDevice*, const RHISamplerDesc&);
  bool IsValid() const override { return bool(handle); }
  wgpu::Sampler handle;
};

class Shader final : public Object<Shader, IRHIShader> {
 public:
  Shader(IRHIDevice*, const RHIShaderArtifact&);
  RHIShaderStage GetStage() const override { return stage_; }
  bool IsValid() const override { return bool(handle); }
  wgpu::ShaderModule handle;
  std::string entry;

 private:
  RHIShaderStage stage_;
};

class Layout final : public Object<Layout, IRHIBindGroupLayout> {
 public:
  Layout(IRHIDevice*, const std::vector<RHIBindGroupLayoutBinding>&);
  bool IsValid() const override { return bool(handle); }
  const std::vector<RHIBindGroupLayoutBinding>& GetBindings() const override {
    return bindings_;
  }
  wgpu::BindGroupLayout handle;

 private:
  std::vector<RHIBindGroupLayoutBinding> bindings_;
};

class Pipeline final : public Object<Pipeline, IRHIPipeline> {
 public:
  Pipeline(IRHIDevice*, const RHIPipelineDesc&);
  bool IsValid() const override { return render || compute; }
  RHIPipelineBindPoint GetBindPoint() const override {
    return compute ? RHIPipelineBindPoint::Compute
                   : RHIPipelineBindPoint::Graphics;
  }
  wgpu::RenderPipeline render;
  wgpu::ComputePipeline compute;
  Layout layout;
  wgpu::BindGroup empty_group;
  uint32_t transient_size;
};

class Group final : public Object<Group, IRHIBindGroup> {
 public:
  explicit Group(Layout& layout);
  bool IsValid() const override { return bool(layout_); }
  wgpu::BindGroupEntry* Entry(uint32_t binding);
  const wgpu::BindGroup& Resolve(Device&);
  const RHIBindGroupLayoutBinding* Find(uint32_t binding) const;

 private:
  wgpu::BindGroupLayout layout_;
  std::vector<RHIBindGroupLayoutBinding> bindings_;
  std::vector<wgpu::BindGroupEntry> entries_;
  wgpu::BindGroup handle_;
};

class Pool final : public Object<Pool, IRHIBindGroupPool> {
 public:
  Pool(IRHIDevice* device, uint32_t, const std::vector<RHIDescriptorType>&)
      : device_(Cast<Device>(device)) {}
  std::unique_ptr<IRHIBindGroup> AllocateBindGroup(
      IRHIBindGroupLayout*) override;
  std::unique_ptr<IRHIBindGroup> AllocateBindGroup(IRHIPipeline*,
                                                   uint32_t) override;
  void WriteImageSampler(IRHIBindGroup*, uint32_t, IRHITexture*,
                         IRHISampler*) override;
  void WriteBuffer(IRHIBindGroup*, uint32_t, IRHIBuffer*, size_t, size_t,
                   RHIDescriptorType) override;
  // Each group owns its WebGPU references and is retired by the renderer.
  void Reset() override {}
  void FreeBindGroup(IRHIBindGroup*) override {}

 private:
  Device* device_;
};

bool BakeIBL(IRHIDevice*, const std::string&, const float*, int, int, uint32_t,
             RHIEnvironmentIBLBakeResult*);

}  // namespace leisure::webgpu
