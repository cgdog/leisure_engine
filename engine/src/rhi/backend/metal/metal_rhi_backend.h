#pragma once

#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include "leisure/rhi/rhi_descriptor.h"
#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_pipeline.h"
#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_sync.h"
#include "leisure/rhi/rhi_swapchain.h"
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

template <typename T>
class MetalPtr {
public:
    MetalPtr() = default;
    explicit MetalPtr(T* ptr) : ptr_(ptr) {}
    MetalPtr(const MetalPtr&) = delete;
    MetalPtr& operator=(const MetalPtr&) = delete;

    MetalPtr(MetalPtr&& other) noexcept : ptr_(other.ptr_) {
        other.ptr_ = nullptr;
    }

    MetalPtr& operator=(MetalPtr&& other) noexcept {
        if (this != &other) {
            reset(other.release());
        }
        return *this;
    }

    ~MetalPtr() { reset(); }

    T* get() const { return ptr_; }
    T* operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

    T* release() {
        T* ptr = ptr_;
        ptr_ = nullptr;
        return ptr;
    }

    void reset(T* ptr = nullptr) {
        if (ptr_) {
            ptr_->release();
        }
        ptr_ = ptr;
    }

private:
    T* ptr_ = nullptr;
};

class MetalRHIFence;

class MetalRHIDevice final : public IRHIDevice {
public:
    explicit MetalRHIDevice(const RHIDeviceConfig& config);
    ~MetalRHIDevice() override;

    bool Initialize() override;
    RHIBackend GetBackend() const override { return RHIBackend::Metal; }
    void WaitIdle() override;
    std::string GetDeviceName() const override;
    void* GetNativeInstance() const override;
    void* GetNativeDevice() const override;
    void* GetNativeGraphicsQueue() const override;
    void* GetNativePhysicalDevice() const override;
    void* GetNativeCommandPool() const override;
    uint32_t GetGraphicsQueueFamilyIndex() const override;
    bool SupportsTextureFormat(RHITextureFormat format) const override;
    std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer() override;
    std::unique_ptr<IRenderer> CreateRenderer() override;
    void* GetVmaAllocator() const override;

    MTL::Device* NativeDevice() const { return device_.get(); }
    MTL::CommandQueue* NativeQueue() const { return command_queue_.get(); }
    void TrackSubmittedCommandBuffer(MTL::CommandBuffer* command_buffer);
    void SetCurrentDrawable(CA::MetalDrawable* drawable);
    CA::MetalDrawable* CurrentDrawable() const { return current_drawable_; }
    MTL::Texture* CurrentDrawableTexture() const;
    void ClearCurrentDrawable();

private:
    RHIDeviceConfig config_;
    MetalPtr<MTL::Device> device_;
    MetalPtr<MTL::CommandQueue> command_queue_;
    std::string device_name_ = "Metal Device";
    std::vector<MetalPtr<MTL::CommandBuffer>> submitted_command_buffers_;
    CA::MetalDrawable* current_drawable_ = nullptr;
};

class MetalRHISwapchain final : public IRHISwapchain {
public:
    MetalRHISwapchain();
    ~MetalRHISwapchain() override;

    bool Initialize(IRHIDevice* device, IWindow* window,
                    const SwapchainConfig& config) override;
    bool Recreate(uint32_t new_width, uint32_t new_height) override;
    bool AcquireNextImage(uint32_t& image_index,
                          IRHISemaphore* semaphore_to_signal = nullptr,
                          IRHIFence* fence_to_signal = nullptr) override;
    bool Present(uint32_t image_index,
                 IRHISemaphore* wait_semaphore = nullptr) override;
    void* GetNativeImage(uint32_t image_index) const override;
    void* GetNativeImageView(uint32_t image_index) const override;
    bool CaptureImage(uint32_t image_index,
                      RHISwapchainCapture* out_capture) override;
    uint32_t GetImageCount() const override;
    uint32_t GetWidth() const override;
    uint32_t GetHeight() const override;
    void* GetDepthImage() const override;
    void* GetDepthImageView() const override;
    RHITextureFormat GetColorFormat() const override;

private:
    bool CreateDepthTexture();
    void ReleaseCurrentDrawable();
    void ResizeLayerDrawable();

    MetalRHIDevice* device_ = nullptr;
    IWindow* window_ = nullptr;
    void* glfw_window_ = nullptr;
    CA::MetalLayer* layer_ = nullptr;
    CA::MetalDrawable* current_drawable_ = nullptr;
    MetalPtr<MTL::Texture> depth_texture_;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    bool vsync_ = true;
};

class MetalRHISemaphore final : public IRHISemaphore {
public:
    explicit MetalRHISemaphore(IRHIDevice* device);
};

class MetalRHIFence final : public IRHIFence {
public:
    MetalRHIFence(IRHIDevice* device, bool signaled);
    ~MetalRHIFence() override;

    bool Wait(uint64_t timeout = UINT64_MAX) override;
    void Reset() override;
    void Track(MTL::CommandBuffer* command_buffer);

private:
    MetalPtr<MTL::CommandBuffer> command_buffer_;
    bool signaled_ = false;
};

class MetalRHIBuffer final : public IRHIBuffer {
public:
    MetalRHIBuffer(IRHIDevice* device, size_t size, RHIBufferUsage usage,
                   const void* data);
    size_t GetSize() const override { return size_; }
    bool UpdateData(const void* data, size_t size,
                    size_t offset = 0) override;
    void* GetNativeHandle() const override { return buffer_.get(); }
    MTL::Buffer* NativeBuffer() const { return buffer_.get(); }

private:
    MetalPtr<MTL::Buffer> buffer_;
    size_t size_ = 0;
};

class MetalRHITexture final : public IRHITexture {
public:
    MetalRHITexture(IRHIDevice* device, uint32_t width, uint32_t height,
                    RHITextureFormat format, RHITextureUsage usage,
                    const void* data);
    MetalRHITexture(IRHIDevice* device, uint32_t face_size,
                    RHITextureFormat format, RHITextureUsage usage,
                    uint32_t mip_levels, const CubeMapFaceData* faces);
    MetalRHITexture(IRHIDevice* device, const RHITextureDataDesc& desc);
    MetalRHITexture(IRHIDevice* device, uint32_t width, uint32_t height,
                    uint32_t layers, RHITextureFormat format,
                    RHITextureUsage usage);
    ~MetalRHITexture() override;

    uint32_t GetWidth() const override { return width_; }
    uint32_t GetHeight() const override { return height_; }
    RHITextureFormat GetFormat() const override { return format_; }
    void* GetNativeImage() const override { return texture_.get(); }
    void* GetNativeImageView() const override { return texture_.get(); }
    void* GetNativeLayerView(uint32_t layer) const override;
    uint32_t GetLayerCount() const override { return layer_count_; }
    RHITextureState GetState(uint32_t layer = 0) const override;
    void SetState(RHITextureState state, uint32_t layer = 0) override;
    MTL::Texture* NativeTexture() const { return texture_.get(); }

private:
    void CreateTexture(IRHIDevice* device, RHITextureUsage usage,
                       uint32_t mip_levels, bool cube);
    void Upload2D(const void* data);
    void UploadCubeFaces(const CubeMapFaceData* faces);
    void UploadSubresources(const RHITextureDataDesc& desc);
    void GenerateMipmaps();

    MetalRHIDevice* device_ = nullptr;
    MetalPtr<MTL::Texture> texture_;
    std::vector<MetalPtr<MTL::Texture>> layer_views_;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    uint32_t layer_count_ = 1;
    uint32_t mip_levels_ = 1;
    RHITextureFormat format_ = RHITextureFormat::R8G8B8A8_UNORM;
    std::vector<RHITextureState> states_{RHITextureState::Undefined};
};

class MetalRHISampler final : public IRHISampler {
public:
    MetalRHISampler(IRHIDevice* device, const RHISamplerDesc& desc);
    void* GetNativeHandle() const override { return sampler_.get(); }
    MTL::SamplerState* NativeSampler() const { return sampler_.get(); }

private:
    MetalPtr<MTL::SamplerState> sampler_;
};

class MetalRHIShader final : public IRHIShader {
public:
    MetalRHIShader(IRHIDevice* device, const std::string& file_path,
                   RHIShaderStage stage);
    RHIShaderStage GetStage() const override { return stage_; }
    void* GetNativeHandle() const override { return function_.get(); }
    MTL::Function* NativeFunction() const { return function_.get(); }

private:
    MetalPtr<MTL::Library> library_;
    MetalPtr<MTL::Function> function_;
    RHIShaderStage stage_ = RHIShaderStage::Vertex;
};

class MetalRHIDescriptorSetLayout final : public IRHIDescriptorSetLayout {
public:
    explicit MetalRHIDescriptorSetLayout(
        std::vector<RHIDescriptorSetLayoutBinding> bindings);
    void* GetNativeHandle() const override {
        return const_cast<MetalRHIDescriptorSetLayout*>(this);
    }
    const std::vector<RHIDescriptorSetLayoutBinding>& Bindings() const {
        return bindings_;
    }

private:
    std::vector<RHIDescriptorSetLayoutBinding> bindings_;
};

struct MetalDescriptorResource {
    RHIDescriptorType type = RHIDescriptorType::CombinedImageSampler;
    IRHITexture* texture = nullptr;
    IRHISampler* sampler = nullptr;
    IRHIBuffer* buffer = nullptr;
    size_t offset = 0;
    size_t range = 0;
};

class MetalDescriptorSet {
public:
    explicit MetalDescriptorSet(MetalRHIDescriptorSetLayout* layout)
        : layout_(layout) {}

    MetalRHIDescriptorSetLayout* layout() const { return layout_; }
    std::unordered_map<uint32_t, MetalDescriptorResource>& resources() {
        return resources_;
    }
    const std::unordered_map<uint32_t, MetalDescriptorResource>& resources()
        const {
        return resources_;
    }

private:
    MetalRHIDescriptorSetLayout* layout_ = nullptr;
    std::unordered_map<uint32_t, MetalDescriptorResource> resources_;
};

class MetalRHIDescriptorPool final : public IRHIDescriptorPool {
public:
    MetalRHIDescriptorPool(IRHIDevice* device, uint32_t max_sets,
                           const std::vector<RHIDescriptorType>& pool_types);
    ~MetalRHIDescriptorPool() override;

    void* AllocateDescriptorSet(IRHIDescriptorSetLayout* layout) override;
    void* AllocateDescriptorSetWithRawLayout(void* raw_layout) override;
    void WriteImageSampler(void* descriptor_set, uint32_t binding,
                           IRHITexture* texture,
                           IRHISampler* sampler) override;
    void WriteBuffer(void* descriptor_set, uint32_t binding,
                     IRHIBuffer* buffer, size_t offset, size_t range,
                     RHIDescriptorType descriptor_type) override;
    void Reset() override;
    void FreeDescriptorSet(void* descriptor_set) override;

private:
    std::vector<std::unique_ptr<MetalDescriptorSet>> allocated_sets_;
};

class MetalRHIPipeline final : public IRHIPipeline {
public:
    MetalRHIPipeline(IRHIDevice* device, const RHIPipelineDesc& desc);
    ~MetalRHIPipeline() override;

    void* GetNativeHandle() const override;
    void* GetNativePipelineLayout() const override {
        return const_cast<MetalRHIPipeline*>(this);
    }
    void* GetNativeDescriptorSetLayout() const override;
    void* GetNativeDescriptorSetLayout(uint32_t set_index) const override;
    RHIPipelineBindPoint GetBindPoint() const override { return bind_point_; }
    MTL::RenderPipelineState* NativeRenderPipeline() const {
        return render_pipeline_.get();
    }
    MTL::ComputePipelineState* NativeComputePipeline() const {
        return compute_pipeline_.get();
    }
    MTL::DepthStencilState* NativeDepthStencilState() const {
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
    std::vector<std::unique_ptr<MetalRHIDescriptorSetLayout>>
        descriptor_layouts_;
    RHIPipelineBindPoint bind_point_ = RHIPipelineBindPoint::Graphics;
    MTL::PrimitiveType primitive_type_ = MTL::PrimitiveTypeTriangle;
    MTL::CullMode cull_mode_ = MTL::CullModeBack;
    MTL::Winding front_facing_winding_ = MTL::WindingClockwise;
    uint32_t vertex_push_constant_binding_ = 0;
    uint32_t fragment_push_constant_binding_ = 0;
    uint32_t compute_push_constant_binding_ = 0;
};

class MetalRHICommandBuffer final : public IRHICommandBuffer {
public:
    explicit MetalRHICommandBuffer(MetalRHIDevice* device);
    ~MetalRHICommandBuffer() override;

    bool Begin() override;
    bool End() override;
    bool Clear(const float clear_color[4]) override;
    bool ClearImageView(void* image_view, uint32_t width, uint32_t height,
                        const float clear_color[4]) override;
    bool BeginRendering(void* image_view, void* image, uint32_t width,
                        uint32_t height,
                        const float clear_color[4] = nullptr) override;
    bool EndRendering(void* image) override;
    bool BindPipeline(void* pipeline,
                      RHIPipelineBindPoint bind_point) override;
    bool BindVertexBuffer(uint32_t binding, IRHIBuffer* buffer,
                          uint64_t offset) override;
    bool BindIndexBuffer(IRHIBuffer* buffer, uint64_t offset) override;
    bool SetViewport(float x, float y, float width, float height,
                     float min_depth = 0.0f,
                     float max_depth = 1.0f) override;
    bool SetScissor(int32_t x, int32_t y, uint32_t width,
                    uint32_t height) override;
    bool PushConstants(void* pipeline_layout, uint32_t stage_flags,
                       uint32_t offset, uint32_t size,
                       const void* data) override;
    bool Draw(uint32_t vertex_count, uint32_t instance_count = 1,
              uint32_t first_vertex = 0,
              uint32_t first_instance = 0) override;
    bool DrawIndexed(uint32_t index_count, uint32_t instance_count = 1,
                     uint32_t first_index = 0, int32_t vertex_offset = 0,
                     uint32_t first_instance = 0) override;
    bool BindDescriptorSet(void* pipeline_layout, void* descriptor_set,
                           RHIPipelineBindPoint bind_point,
                           uint32_t set_index = 0) override;
    bool Dispatch(uint32_t group_count_x, uint32_t group_count_y,
                  uint32_t group_count_z) override;
    bool ComputeMemoryBarrier() override;
    bool BeginDepthRendering(IRHITexture* texture, uint32_t layer,
                             uint32_t width, uint32_t height,
                             float clear_depth = 1.0f) override;
    bool EndDepthRendering(IRHITexture* texture, uint32_t layer) override;
    bool BeginTextureRendering(IRHITexture* color_texture,
                               IRHITexture* depth_texture, uint32_t width,
                               uint32_t height,
                               const float clear_color[4] = nullptr,
                               float clear_depth = 1.0f) override;
    bool BeginTextureRendering(
        const std::vector<IRHITexture*>& color_textures,
        IRHITexture* depth_texture, uint32_t width, uint32_t height,
        const float clear_color[4] = nullptr,
        float clear_depth = 1.0f) override;
    bool EndTextureRendering(IRHITexture* color_texture,
                             IRHITexture* depth_texture) override;
    bool EndTextureRendering(
        const std::vector<IRHITexture*>& color_textures,
        IRHITexture* depth_texture) override;
    bool Submit(IRHISemaphore* wait_semaphore,
                IRHISemaphore* semaphore_to_signal,
                IRHIFence* fence_to_signal) override;
    void SetDepthAttachment(void* depth_image, void* depth_image_view) override;
    void Reset() override;

    MTL::CommandBuffer* NativeCommandBuffer() const {
        return command_buffer_.get();
    }
    MTL::RenderCommandEncoder* NativeRenderEncoder() const {
        return render_encoder_;
    }

private:
    bool BeginRenderPassWithTextures(
        const std::vector<MTL::Texture*>& color_textures,
        MTL::Texture* depth_texture, uint32_t width, uint32_t height,
        const float clear_color[4], float clear_depth, bool depth_only);
    void EndCurrentEncoder();
    void ApplyDescriptorSet(MetalDescriptorSet* set,
                            RHIPipelineBindPoint bind_point);

    MetalRHIDevice* device_ = nullptr;
    MetalPtr<MTL::CommandBuffer> command_buffer_;
    MTL::RenderCommandEncoder* render_encoder_ = nullptr;
    MTL::ComputeCommandEncoder* compute_encoder_ = nullptr;
    MTL::BlitCommandEncoder* blit_encoder_ = nullptr;
    MetalRHIPipeline* current_pipeline_ = nullptr;
    MetalRHIBuffer* index_buffer_ = nullptr;
    uint64_t index_buffer_offset_ = 0;
    void* depth_image_ = nullptr;
    void* depth_image_view_ = nullptr;
    bool should_present_current_drawable_ = false;
};

MTL::PixelFormat ToMetalPixelFormat(RHITextureFormat format);
MTL::PixelFormat ToMetalPixelFormat(uint32_t format);
uint32_t BytesPerPixel(RHITextureFormat format);

}  // namespace leisure
