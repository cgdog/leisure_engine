#pragma once

#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_descriptor.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_pipeline.h"
#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "leisure/rhi/rhi_sync.h"
#include "leisure/rhi/rhi_texture.h"

#include <Metal/Metal.hpp>
#include <QuartzCore/QuartzCore.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace leisure {

template <typename Target, typename Interface>
Target *AsMetal(Interface *object) noexcept {
  return RHIBackendCast<Target, RHIBackend::Metal>(object);
}

template <typename Target, typename Interface>
const Target *AsMetal(const Interface *object) noexcept {
  return RHIBackendCast<Target, RHIBackend::Metal>(object);
}

template <typename T> class MetalPtr {
public:
  MetalPtr() = default;
  explicit MetalPtr(T *ptr) : ptr_(ptr) {}
  MetalPtr(const MetalPtr &) = delete;
  MetalPtr &operator=(const MetalPtr &) = delete;

  MetalPtr(MetalPtr &&other) noexcept : ptr_(other.ptr_) {
    other.ptr_ = nullptr;
  }

  MetalPtr &operator=(MetalPtr &&other) noexcept {
    if (this != &other) {
      reset(other.release());
    }
    return *this;
  }

  ~MetalPtr() { reset(); }

  T *get() const { return ptr_; }
  T *operator->() const { return ptr_; }
  explicit operator bool() const { return ptr_ != nullptr; }

  T *release() {
    T *ptr = ptr_;
    ptr_ = nullptr;
    return ptr;
  }

  void reset(T *ptr = nullptr) {
    if (ptr_) {
      ptr_->release();
    }
    ptr_ = ptr;
  }

private:
  T *ptr_ = nullptr;
};

class MetalRHIDevice;
class MetalRHICommandBuffer;
class MetalRHISwapchain;

class MetalRHITimelineFence final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHITimelineFence,
                              IRHITimelineFence> {
public:
  MetalRHITimelineFence(MTL::Device *device, uint64_t initial_value);
  uint64_t GetCompletedValue() const override;
  bool Wait(uint64_t value, uint64_t timeout = UINT64_MAX) override;
  MTL::SharedEvent *NativeEvent() const { return event_.get(); }
  bool IsValid() const { return event_.get() != nullptr; }

private:
  MetalPtr<MTL::SharedEvent> event_;
};

class MetalRHICommandQueue final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHICommandQueue,
                              IRHICommandQueue> {
public:
  explicit MetalRHICommandQueue(MetalRHIDevice *device) : device_(device) {}
  RHIQueueType GetType() const override { return RHIQueueType::Graphics; }
  bool Submit(const RHISubmitInfo &submit_info) override;
  bool WaitIdle() override;

private:
  MetalRHIDevice *device_ = nullptr;
};

class MetalRHIPresentToken final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHIPresentToken,
                              IRHIPresentToken> {
public:
  MetalRHIPresentToken(MetalRHISwapchain *owner, uint32_t image_index)
      : owner_(owner), image_index_(image_index) {}

private:
  friend class MetalRHICommandQueue;
  friend class MetalRHISwapchain;
  MetalRHISwapchain *owner_ = nullptr;
  uint32_t image_index_ = 0;
  bool submitted_ = false;
};

class MetalRHIDevice final : public IRHIDevice {
public:
  explicit MetalRHIDevice(const RHIDeviceConfig &config);
  ~MetalRHIDevice() override;

  bool Initialize() override;
  RHIBackend GetBackend() const noexcept override { return RHIBackend::Metal; }
  TypeToken GetImplementationType() const noexcept override {
    return GetRHIImplementationType<MetalRHIDevice>();
  }
  void WaitIdle() override;
  std::string GetDeviceName() const override;
  IRHICommandQueue *GetQueue(RHIQueueType type) const override;
  std::unique_ptr<IRHITimelineFence>
  CreateTimelineFence(uint64_t initial_value = 0) override;
  bool SupportsTextureFormat(RHIFormat format) const override;
  RHITextureFormatFeatureFlags
  GetTextureFormatFeatures(RHIFormat format) const override;
  RHIBackendCapabilities GetCapabilities() const override;
  RHIMemorySnapshot GetMemorySnapshot() const override;
  std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer(
      const RHICommandBufferDesc &desc = {}) override;
  MTL::Device *NativeDevice() const { return device_.get(); }
  MTL::CommandQueue *NativeQueue() const { return command_queue_.get(); }
  void TrackSubmittedCommandBuffer(MTL::CommandBuffer *command_buffer);
  void SetCurrentDrawable(CA::MetalDrawable *drawable);
  CA::MetalDrawable *CurrentDrawable() const { return current_drawable_; }
  MTL::Texture *CurrentDrawableTexture() const;
  void ClearCurrentDrawable();

private:
  RHIDeviceConfig config_;
  MetalPtr<MTL::Device> device_;
  MetalPtr<MTL::CommandQueue> command_queue_;
  std::unique_ptr<MetalRHICommandQueue> graphics_queue_;
  std::string device_name_ = "Metal Device";
  std::vector<MetalPtr<MTL::CommandBuffer>> submitted_command_buffers_;
  CA::MetalDrawable *current_drawable_ = nullptr;
};

class MetalRHISwapchain final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHISwapchain,
                              IRHISwapchain> {
public:
  MetalRHISwapchain();
  ~MetalRHISwapchain() override;

  bool Initialize(IRHIDevice *device, const RHINativeSurface &surface,
                  const SwapchainConfig &config) override;
  bool Recreate(uint32_t new_width, uint32_t new_height) override;
  bool Reconfigure(const SwapchainConfig &config) override;
  bool AcquireNextImage(RHIAcquiredImage *out_image) override;
  bool Present(RHIAcquiredImage &&image) override;
  bool IsValid() const override;
  void *NativeImage(uint32_t image_index) const;
  void *NativeImageView(uint32_t image_index) const;
  bool CaptureImage(uint32_t image_index,
                    RHISwapchainCapture *out_capture) override;
  uint32_t GetImageCount() const override;
  uint32_t GetWidth() const override;
  uint32_t GetHeight() const override;
  void *NativeDepthImage() const;
  void *NativeDepthImageView() const;
  RHIFormat GetColorFormat() const override;

private:
  bool CreateDepthTexture();
  void ReleaseCurrentDrawable();
  void ResizeLayerDrawable();

  MetalRHIDevice *device_ = nullptr;
  void *glfw_window_ = nullptr;
  CA::MetalLayer *layer_ = nullptr;
  CA::MetalDrawable *current_drawable_ = nullptr;
  MetalPtr<MTL::Texture> depth_texture_;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  bool display_sync_enabled_ = true;
  bool external_layer_ = false;
  bool valid_ = false;
  SwapchainConfig config_{};
};

class MetalRHIBuffer final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHIBuffer,
                              IRHIBuffer> {
public:
  MetalRHIBuffer(IRHIDevice *device, const RHIBufferDesc &desc);
  size_t GetSize() const override { return size_; }
  bool UpdateData(const void *data, size_t size, size_t offset = 0) override;
  bool ReadData(void *out_data, size_t size, size_t offset = 0) const override;
  bool IsValid() const override { return buffer_.get() != nullptr; }
  MTL::Buffer *NativeBuffer() const { return buffer_.get(); }

private:
  bool CopyBuffer(MTL::Buffer *source, size_t source_offset,
                  MTL::Buffer *destination, size_t destination_offset,
                  size_t size) const;

  MetalRHIDevice *device_ = nullptr;
  MetalPtr<MTL::Buffer> buffer_;
  size_t size_ = 0;
  RHIMemoryClass memory_class_ = RHIMemoryClass::GpuOnly;
};

class MetalRHITexture final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHITexture,
                              IRHITexture> {
public:
  MetalRHITexture(IRHIDevice *device, uint32_t width, uint32_t height,
                  RHIFormat format, RHITextureUsage usage,
                  const void *data);
  MetalRHITexture(IRHIDevice *device, uint32_t face_size,
                  RHIFormat format, RHITextureUsage usage,
                  uint32_t mip_levels, const CubeMapFaceData *faces);
  MetalRHITexture(IRHIDevice *device, const RHITextureDataDesc &desc);
  MetalRHITexture(IRHIDevice *device, uint32_t width, uint32_t height,
                  uint32_t layers, RHIFormat format,
                  RHITextureUsage usage);
  ~MetalRHITexture() override;

  uint32_t GetWidth() const override { return width_; }
  uint32_t GetHeight() const override { return height_; }
  RHIFormat GetFormat() const override { return format_; }
  bool IsValid() const override { return texture_.get() != nullptr; }
  MTL::Texture *NativeLayerTexture(uint32_t layer) const;
  uint32_t GetLayerCount() const override { return layer_count_; }
  uint32_t GetMipLevels() const override { return mip_levels_; }
  RHITextureState GetState(uint32_t layer = 0,
                           uint32_t mip_level = 0) const override;
  void SetState(RHITextureState state, uint32_t layer = 0,
                uint32_t mip_level = 0) override;
  bool ReadData(void *out_data, size_t data_size, size_t row_bytes = 0,
                uint32_t layer = 0, uint32_t mip_level = 0) const override;
  MTL::Texture *NativeTexture() const { return texture_.get(); }

private:
  void CreateTexture(IRHIDevice *device, RHITextureUsage usage,
                     uint32_t mip_levels, bool cube);
  void Upload2D(const void *data);
  void UploadCubeFaces(const CubeMapFaceData *faces);
  void UploadSubresources(const RHITextureDataDesc &desc);
  void GenerateMipmaps();

  MetalRHIDevice *device_ = nullptr;
  MetalPtr<MTL::Texture> texture_;
  std::vector<MetalPtr<MTL::Texture>> layer_views_;
  uint32_t width_ = 0;
  uint32_t height_ = 0;
  uint32_t layer_count_ = 1;
  uint32_t mip_levels_ = 1;
  RHIFormat format_ = RHIFormat::R8G8B8A8_UNORM;
  RHITextureUsage usage_ = RHITextureUsage::Sampled;
  std::vector<RHITextureState> states_{RHITextureState::Undefined};
};

class MetalRHISampler final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHISampler,
                              IRHISampler> {
public:
  MetalRHISampler(IRHIDevice *device, const RHISamplerDesc &desc);
  bool IsValid() const override { return sampler_.get() != nullptr; }
  MTL::SamplerState *NativeSampler() const { return sampler_.get(); }

private:
  MetalPtr<MTL::SamplerState> sampler_;
};

class MetalRHIShader final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHIShader,
                              IRHIShader> {
public:
  MetalRHIShader(IRHIDevice *device, const RHIShaderArtifact &artifact);
  RHIShaderStage GetStage() const override { return stage_; }
  bool IsValid() const override { return function_.get() != nullptr; }
  MTL::Function *NativeFunction() const { return function_.get(); }

private:
  MetalPtr<MTL::Library> library_;
  MetalPtr<MTL::Function> function_;
  RHIShaderStage stage_ = RHIShaderStage::Vertex;
};

class MetalRHIBindGroupLayout final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHIBindGroupLayout,
                              IRHIBindGroupLayout> {
public:
  explicit MetalRHIBindGroupLayout(
      std::vector<RHIBindGroupLayoutBinding> bindings);
  bool IsValid() const override { return true; }
  MetalRHIBindGroupLayout *NativeLayout() { return this; }
  const std::vector<RHIBindGroupLayoutBinding> &GetBindings() const override {
    return bindings_;
  }
  const std::vector<RHIBindGroupLayoutBinding> &Bindings() const {
    return bindings_;
  }

private:
  std::vector<RHIBindGroupLayoutBinding> bindings_;
};

struct MetalDescriptorResource {
  uint32_t binding = 0;
  RHIDescriptorType type = RHIDescriptorType::CombinedImageSampler;
  IRHITexture *texture = nullptr;
  IRHISampler *sampler = nullptr;
  IRHIBuffer *buffer = nullptr;
  size_t offset = 0;
  size_t range = 0;
};

class MetalDescriptorSet {
public:
  explicit MetalDescriptorSet(MetalRHIBindGroupLayout *layout)
      : layout_(layout) {}

  MetalRHIBindGroupLayout *layout() const { return layout_; }
  std::unordered_map<uint64_t, MetalDescriptorResource> &resources() {
    return resources_;
  }
  const std::unordered_map<uint64_t, MetalDescriptorResource> &
  resources() const {
    return resources_;
  }

private:
  MetalRHIBindGroupLayout *layout_ = nullptr;
  std::unordered_map<uint64_t, MetalDescriptorResource> resources_;
};

class MetalRHIBindGroup final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHIBindGroup,
                              IRHIBindGroup> {
public:
  explicit MetalRHIBindGroup(MetalDescriptorSet *descriptor_set)
      : descriptor_set_(descriptor_set) {}

  bool IsValid() const override { return descriptor_set_ != nullptr; }
  MetalDescriptorSet *NativeDescriptorSet() const { return descriptor_set_; }
  MetalDescriptorSet *ReleaseNativeDescriptorSet() {
    MetalDescriptorSet *descriptor_set = descriptor_set_;
    descriptor_set_ = nullptr;
    return descriptor_set;
  }

private:
  MetalDescriptorSet *descriptor_set_ = nullptr;
};

class MetalRHIBindGroupPool final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHIBindGroupPool,
                              IRHIBindGroupPool> {
public:
  MetalRHIBindGroupPool(IRHIDevice *device, uint32_t max_sets,
                        const std::vector<RHIDescriptorType> &pool_types);
  ~MetalRHIBindGroupPool() override;

  std::unique_ptr<IRHIBindGroup>
  AllocateBindGroup(IRHIBindGroupLayout *layout) override;
  std::unique_ptr<IRHIBindGroup> AllocateBindGroup(IRHIPipeline *pipeline,
                                                   uint32_t set_index) override;
  void WriteImageSampler(IRHIBindGroup *bind_group, uint32_t binding,
                         IRHITexture *texture, IRHISampler *sampler) override;
  void WriteBuffer(IRHIBindGroup *bind_group, uint32_t binding,
                   IRHIBuffer *buffer, size_t offset, size_t range,
                   RHIDescriptorType descriptor_type) override;
  void FreeBindGroup(IRHIBindGroup *bind_group) override;
  void Reset() override;

private:
  std::unique_ptr<IRHIBindGroup>
  AllocateBindGroupWithNativeLayout(MetalRHIBindGroupLayout *layout);
  MetalDescriptorSet *AllocateDescriptorSet(MetalRHIBindGroupLayout *layout);
  void WriteImageSampler(MetalDescriptorSet *descriptor_set, uint32_t binding,
                         IRHITexture *texture, IRHISampler *sampler);
  void WriteBuffer(MetalDescriptorSet *descriptor_set, uint32_t binding,
                   IRHIBuffer *buffer, size_t offset, size_t range,
                   RHIDescriptorType descriptor_type);
  void FreeDescriptorSet(MetalDescriptorSet *descriptor_set);

  std::vector<std::unique_ptr<MetalDescriptorSet>> allocated_sets_;
};

class MetalRHIPipeline final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHIPipeline,
                              IRHIPipeline> {
public:
  MetalRHIPipeline(IRHIDevice *device, const RHIPipelineDesc &desc);
  ~MetalRHIPipeline() override;

  bool IsValid() const override;
  void *NativePipelineHandle() const;
  MetalRHIBindGroupLayout *NativeBindGroupLayout(uint32_t set_index) const;
  RHIPipelineBindPoint GetBindPoint() const override { return bind_point_; }
  MTL::RenderPipelineState *NativeRenderPipeline() const {
    return render_pipeline_.get();
  }
  MTL::ComputePipelineState *NativeComputePipeline() const {
    return compute_pipeline_.get();
  }
  MTL::DepthStencilState *NativeDepthStencilState() const {
    return depth_stencil_state_.get();
  }
  MTL::PrimitiveType PrimitiveType() const { return primitive_type_; }
  MTL::CullMode CullMode() const { return cull_mode_; }
  MTL::Winding FrontFacingWinding() const { return front_facing_winding_; }
  uint32_t VertexPushConstantBinding() const {
    return vertex_push_constant_binding_;
  }
  uint32_t FragmentPushConstantBinding() const {
    return fragment_push_constant_binding_;
  }
  uint32_t ComputePushConstantBinding() const {
    return compute_push_constant_binding_;
  }

private:
  MetalPtr<MTL::RenderPipelineState> render_pipeline_;
  MetalPtr<MTL::ComputePipelineState> compute_pipeline_;
  MetalPtr<MTL::DepthStencilState> depth_stencil_state_;
  std::vector<std::unique_ptr<MetalRHIBindGroupLayout>> descriptor_layouts_;
  RHIPipelineBindPoint bind_point_ = RHIPipelineBindPoint::Graphics;
  MTL::PrimitiveType primitive_type_ = MTL::PrimitiveTypeTriangle;
  MTL::CullMode cull_mode_ = MTL::CullModeBack;
  MTL::Winding front_facing_winding_ = MTL::WindingClockwise;
  uint32_t vertex_push_constant_binding_ = 0;
  uint32_t fragment_push_constant_binding_ = 0;
  uint32_t compute_push_constant_binding_ = 0;
};

class MetalRHICommandBuffer final
    : public RHIBackendObject<RHIBackend::Metal, MetalRHICommandBuffer,
                              IRHICommandBuffer> {
public:
  MetalRHICommandBuffer(MetalRHIDevice *device,
                        const RHICommandBufferDesc &desc);
  ~MetalRHICommandBuffer() override;

  bool Begin(const RHICommandBufferBeginInfo &begin_info = {}) override;
  RHICommandBufferLevel GetLevel() const override { return desc_.level; }
  bool End() override;
  bool Clear(const float clear_color[4]) override;
  bool BeginDebugLabel(std::string_view label) override;
  bool EndDebugLabel() override;
  bool BeginSwapchainRendering(IRHISwapchain *swapchain, uint32_t image_index,
                               const float clear_color[4] = nullptr,
                               bool use_depth_attachment = false,
                               RHIRenderingContents contents =
                                   RHIRenderingContents::Inline) override;
  bool
  BeginSwapchainRendering(IRHISwapchain *swapchain, uint32_t image_index,
                          const RHIAttachmentOps &color_ops,
                          bool use_depth_attachment = false,
                          const RHIAttachmentOps &depth_ops =
                              RHIAttachmentOps::ClearDepthStore(1.0f),
                          RHIRenderingContents contents =
                              RHIRenderingContents::Inline) override;
  bool EndSwapchainRendering(IRHISwapchain *swapchain,
                             uint32_t image_index) override;
  bool ExecuteSecondaryCommandBuffers(
      const std::vector<IRHICommandBuffer *> &command_buffers) override;
  void SetSwapchainDepthAttachment(IRHISwapchain *swapchain,
                                   bool enabled = true) override;
  bool BindPipeline(IRHIPipeline *pipeline) override;
  bool BindVertexBuffer(uint32_t binding, IRHIBuffer *buffer,
                        uint64_t offset) override;
  bool BindIndexBuffer(IRHIBuffer *buffer, uint64_t offset) override;
  bool SetViewport(float x, float y, float width, float height,
                   float min_depth = 0.0f, float max_depth = 1.0f) override;
  bool SetScissor(int32_t x, int32_t y, uint32_t width,
                  uint32_t height) override;
  bool SetTransientShaderData(IRHIPipeline *pipeline, uint32_t stage_flags,
                              uint32_t offset, uint32_t size,
                              const void *data) override;
  bool Draw(uint32_t vertex_count, uint32_t instance_count = 1,
            uint32_t first_vertex = 0, uint32_t first_instance = 0) override;
  bool DrawIndexed(uint32_t index_count, uint32_t instance_count = 1,
                   uint32_t first_index = 0, int32_t vertex_offset = 0,
                   uint32_t first_instance = 0) override;
  bool BindBindGroup(IRHIPipeline *pipeline, IRHIBindGroup *bind_group,
                     uint32_t set_index = 0) override;
  bool Dispatch(uint32_t group_count_x, uint32_t group_count_y,
                uint32_t group_count_z) override;
  bool ComputeMemoryBarrier() override;
  bool ResourceBarrier(
      const std::vector<RHITextureBarrier> &texture_barriers,
      const std::vector<RHIBufferBarrier> &buffer_barriers,
      const std::vector<RHIBackbufferBarrier> &backbuffer_barriers) override;
  bool BeginDepthRendering(IRHITexture *texture, uint32_t layer, uint32_t width,
                           uint32_t height, float clear_depth = 1.0f,
                           RHIRenderingContents contents =
                               RHIRenderingContents::Inline) override;
  bool BeginDepthRendering(IRHITexture *texture, uint32_t layer, uint32_t width,
                           uint32_t height,
                           const RHIAttachmentOps &depth_ops,
                           RHIRenderingContents contents =
                               RHIRenderingContents::Inline) override;
  bool EndDepthRendering(IRHITexture *texture, uint32_t layer) override;
  bool BeginTextureRendering(IRHITexture *color_texture,
                             IRHITexture *depth_texture, uint32_t width,
                             uint32_t height,
                             const float clear_color[4] = nullptr,
                             float clear_depth = 1.0f,
                             RHIRenderingContents contents =
                                 RHIRenderingContents::Inline) override;
  bool
  BeginTextureRendering(IRHITexture *color_texture, IRHITexture *depth_texture,
                        uint32_t width, uint32_t height,
                        const RHIAttachmentOps &color_ops,
                        const RHIAttachmentOps &depth_ops =
                            RHIAttachmentOps::ClearDepthStore(1.0f),
                        RHIRenderingContents contents =
                            RHIRenderingContents::Inline) override;
  bool BeginTextureRendering(const std::vector<IRHITexture *> &color_textures,
                             IRHITexture *depth_texture, uint32_t width,
                             uint32_t height,
                             const float clear_color[4] = nullptr,
                             float clear_depth = 1.0f,
                             RHIRenderingContents contents =
                                 RHIRenderingContents::Inline) override;
  bool
  BeginTextureRendering(const std::vector<IRHITexture *> &color_textures,
                        IRHITexture *depth_texture, uint32_t width,
                        uint32_t height, const RHIAttachmentOps &color_ops,
                        const RHIAttachmentOps &depth_ops =
                            RHIAttachmentOps::ClearDepthStore(1.0f),
                        RHIRenderingContents contents =
                            RHIRenderingContents::Inline) override;
  bool EndTextureRendering(IRHITexture *color_texture,
                           IRHITexture *depth_texture) override;
  bool EndTextureRendering(const std::vector<IRHITexture *> &color_textures,
                           IRHITexture *depth_texture) override;
  void Reset() override;

  MTL::CommandBuffer *NativeCommandBuffer() const {
    return command_buffer_.get();
  }
  MTL::RenderCommandEncoder *NativeRenderEncoder() const {
    return render_encoder_;
  }

private:
  friend class MetalRHICommandQueue;
  bool BindNativePipeline(void *pipeline, RHIPipelineBindPoint bind_point);
  bool PushNativeConstants(uint32_t stage_flags, uint32_t offset, uint32_t size,
                           const void *data);
  bool BeginNativeRendering(void *image_view, void *image, uint32_t width,
                            uint32_t height,
                            const float clear_color[4] = nullptr,
                            RHIRenderingContents contents =
                                RHIRenderingContents::Inline);
  bool BeginNativeRendering(void *image_view, void *image, uint32_t width,
                            uint32_t height, const RHIAttachmentOps &color_ops,
                            const RHIAttachmentOps &depth_ops =
                                RHIAttachmentOps::ClearDepthStore(1.0f),
                            RHIRenderingContents contents =
                                RHIRenderingContents::Inline);
  bool EndNativeRendering(void *image);
  void SetNativeDepthAttachment(void *depth_image, void *depth_image_view);
  bool
  BeginRenderPassWithTextures(const std::vector<MTL::Texture *> &color_textures,
                              MTL::Texture *depth_texture, uint32_t width,
                              uint32_t height, const float clear_color[4],
                              float clear_depth, bool depth_only,
                              RHIRenderingContents contents);
  bool BeginRenderPassWithTextures(
      const std::vector<MTL::Texture *> &color_textures,
      MTL::Texture *depth_texture, uint32_t width, uint32_t height,
      const RHIAttachmentOps &color_ops, const RHIAttachmentOps &depth_ops,
      bool depth_only, RHIRenderingContents contents);
  MTL::RenderCommandEncoder *CreateSecondaryRenderEncoder(
      MetalRHICommandBuffer *secondary);
  void EndCurrentEncoder();
  void DrainAutoreleasePool();
  void ApplyDescriptorSet(MetalDescriptorSet *set,
                          RHIPipelineBindPoint bind_point);

  MetalRHIDevice *device_ = nullptr;
  RHICommandBufferDesc desc_;
  MetalPtr<MTL::CommandBuffer> command_buffer_;
  MTL::RenderCommandEncoder *render_encoder_ = nullptr;
  MTL::ParallelRenderCommandEncoder *parallel_render_encoder_ = nullptr;
  MTL::ComputeCommandEncoder *compute_encoder_ = nullptr;
  MTL::BlitCommandEncoder *blit_encoder_ = nullptr;
  MetalRHIPipeline *current_pipeline_ = nullptr;
  MetalRHIBuffer *index_buffer_ = nullptr;
  uint64_t index_buffer_offset_ = 0;
  void *depth_image_ = nullptr;
  void *depth_image_view_ = nullptr;
  bool should_present_current_drawable_ = false;
  NS::AutoreleasePool *autorelease_pool_ = nullptr;
  MetalRHICommandBuffer *primary_owner_ = nullptr;
  std::vector<MetalRHICommandBuffer *> active_secondaries_;
  size_t executed_secondary_count_ = 0;
  bool recording_ = false;
};

MTL::PixelFormat ToMetalPixelFormat(RHIFormat format);
MTL::PixelFormat ToMetalPixelFormat(RHIFormat format);
uint32_t BytesPerPixel(RHIFormat format);

} // namespace leisure
