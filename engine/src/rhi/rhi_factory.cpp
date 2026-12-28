#include "leisure/rhi/rhi_factory.h"

#include "leisure/rhi/rhi_environment.h"

#include <leisure/core/logger.h>

#include <type_traits>
#include <utility>

#ifdef LEISURE_RHI_VULKAN
#include "backend/vulkan/vulkan_ibl_baker.h"
#include "backend/vulkan/vulkan_rhi_buffer.h"
#include "backend/vulkan/vulkan_rhi_descriptor.h"
#include "backend/vulkan/vulkan_rhi_device.h"
#include "backend/vulkan/vulkan_rhi_pipeline.h"
#include "backend/vulkan/vulkan_rhi_shader.h"
#include "backend/vulkan/vulkan_rhi_swapchain.h"
#include "backend/vulkan/vulkan_rhi_sync.h"
#include "backend/vulkan/vulkan_rhi_texture.h"
#endif

#ifdef LEISURE_RHI_METAL
#include "backend/metal/metal_ibl_baker.h"
#include "backend/metal/metal_rhi_backend.h"
#endif

#ifdef LEISURE_RHI_D3D12
#include "backend/d3d12/d3d12_rhi_backend.h"
#endif

#ifdef LEISURE_RHI_WEBGPU
#include "backend/webgpu/webgpu_backend.h"
#endif

namespace leisure {
namespace {

// Backend selection happens only at construction. Recording and submission
// continue to use the device's native implementation directly.
struct BackendFactory {
    decltype(&CreateRHIDevice) device;
    std::unique_ptr<IRHISwapchain> (*swapchain)();
    decltype(&CreateRHIBuffer) buffer;
    decltype(&CreateRHIShader) shader;
    decltype(&CreateRHIPipeline) pipeline;
    std::unique_ptr<IRHITexture> (*texture)(IRHIDevice*, const RHITextureDataDesc&);
    std::unique_ptr<IRHITexture> (*texture_2d)(
        IRHIDevice*, uint32_t, uint32_t, RHIFormat, RHITextureUsage, const void*);
    decltype(&CreateRHICubeMap) cube;
    decltype(&CreateRHITextureArray) array;
    decltype(&CreateRHISampler) sampler;
    decltype(&CreateRHIBindGroupLayout) layout;
    decltype(&CreateRHIBindGroupPool) pool;
    decltype(&BakeEnvironmentIBL) bake;
    decltype(&BeginRHITextureUpload) begin_upload = nullptr;
};

template <class Implementation, class Interface, class... Args>
std::unique_ptr<Interface> Construct(Args... args) {
    auto object = std::make_unique<Implementation>(args...);
    // Swapchains have a separate Initialize step. Resources that already
    // failed construction must never enter the renderer's handle registry.
    if constexpr (!std::is_same_v<Interface, IRHISwapchain> &&
                  requires(Interface& resource) { resource.IsValid(); }) {
        if (!object->IsValid()) return nullptr;
    }
    return object;
}

#ifdef LEISURE_RHI_VULKAN
constexpr BackendFactory kVulkan{
    .device = Construct<VulkanRHIDevice>,
    .swapchain = Construct<VulkanRHISwapchain>,
    .buffer = Construct<VulkanRHIBuffer>,
    .shader = Construct<VulkanRHIShader>,
    .pipeline = Construct<VulkanRHIPipeline>,
    .texture = Construct<VulkanRHITexture>,
    .texture_2d = Construct<VulkanRHITexture>,
    .cube = Construct<VulkanRHITexture>,
    .array = Construct<VulkanRHITexture>,
    .sampler = Construct<VulkanRHISampler>,
    .layout = Construct<VulkanRHIBindGroupLayout>,
    .pool = Construct<VulkanRHIBindGroupPool>,
    .bake = BakeEnvironmentIBLWithVulkan,
    .begin_upload = BeginVulkanRHITextureUpload,
};
#endif

#ifdef LEISURE_RHI_METAL
constexpr BackendFactory kMetal{
    .device = Construct<MetalRHIDevice>,
    .swapchain = Construct<MetalRHISwapchain>,
    .buffer = Construct<MetalRHIBuffer>,
    .shader = Construct<MetalRHIShader>,
    .pipeline = Construct<MetalRHIPipeline>,
    .texture = Construct<MetalRHITexture>,
    .texture_2d = Construct<MetalRHITexture>,
    .cube = Construct<MetalRHITexture>,
    .array = Construct<MetalRHITexture>,
    .sampler = Construct<MetalRHISampler>,
    .layout = [](IRHIDevice*, const std::vector<RHIBindGroupLayoutBinding>& bindings)
        -> std::unique_ptr<IRHIBindGroupLayout> {
        return std::make_unique<MetalRHIBindGroupLayout>(bindings);
    },
    .pool = Construct<MetalRHIBindGroupPool>,
    .bake = BakeEnvironmentIBLWithMetal,
};
#endif

#ifdef LEISURE_RHI_D3D12
constexpr BackendFactory kD3D12{
    .device = CreateD3D12RHIDevice,
    .swapchain = CreateD3D12RHISwapchain,
    .buffer = CreateD3D12RHIBuffer,
    .shader = CreateD3D12RHIShader,
    .pipeline = CreateD3D12RHIPipeline,
    .texture = CreateD3D12RHITexture,
    .texture_2d = CreateD3D12RHITexture2D,
    .cube = CreateD3D12RHICubeMap,
    .array = CreateD3D12RHITextureArray,
    .sampler = CreateD3D12RHISampler,
    .layout = CreateD3D12RHIBindGroupLayout,
    .pool = CreateD3D12RHIBindGroupPool,
    .bake = BakeEnvironmentIBLWithD3D12,
    .begin_upload = BeginD3D12RHITextureUpload,
};
#endif

#ifdef LEISURE_RHI_WEBGPU
constexpr BackendFactory kWebGPU{
    .device = Construct<webgpu::Device>,
    .swapchain = Construct<webgpu::Swapchain>,
    .buffer = Construct<webgpu::Buffer>,
    .shader = Construct<webgpu::Shader>,
    .pipeline = Construct<webgpu::Pipeline>,
    .texture = Construct<webgpu::Texture>,
    .texture_2d = Construct<webgpu::Texture>,
    .cube = Construct<webgpu::Texture>,
    .array = Construct<webgpu::Texture>,
    .sampler = Construct<webgpu::Sampler>,
    .layout = Construct<webgpu::Layout>,
    .pool = Construct<webgpu::Pool>,
    .bake = webgpu::BakeIBL,
};
#endif

const BackendFactory* Factory(RHIBackend backend) {
    switch (backend) {
#ifdef LEISURE_RHI_D3D12
        case RHIBackend::D3D12: return &kD3D12;
#endif
#ifdef LEISURE_RHI_METAL
        case RHIBackend::Metal: return &kMetal;
#endif
#ifdef LEISURE_RHI_VULKAN
        case RHIBackend::Vulkan: return &kVulkan;
#endif
#ifdef LEISURE_RHI_WEBGPU
        case RHIBackend::WebGPU: return &kWebGPU;
#endif
        default: return nullptr;
    }
}

const BackendFactory* Factory(IRHIDevice* device) {
    if (!device) {
        LOG_ERROR("Cannot create an RHI resource without a device");
        return nullptr;
    }
    return Factory(device->GetBackend());
}

class ImmediateRHITextureUpload final : public IRHITextureUpload {
public:
    explicit ImmediateRHITextureUpload(
        std::unique_ptr<IRHITexture> texture)
        : texture_(std::move(texture)) {
        if (texture_ && !texture_->IsValid()) texture_.reset();
    }

    RHITextureUploadStatus Poll() override {
        return texture_ ? RHITextureUploadStatus::Complete
                        : RHITextureUploadStatus::Failed;
    }

    std::unique_ptr<IRHITexture> TakeTexture() override {
        return std::move(texture_);
    }

private:
    std::unique_ptr<IRHITexture> texture_;
};

}  // namespace

const char* GetRHIBackendName(RHIBackend backend) {
    switch (backend) {
        case RHIBackend::Vulkan: return "Vulkan";
        case RHIBackend::Metal: return "Metal";
        case RHIBackend::D3D12: return "D3D12";
        case RHIBackend::WebGPU: return "WebGPU";
        default: return "Unknown";
    }
}

std::string GetRHIBackendSupportError(RHIBackend backend) {
    if (Factory(backend)) return {};
#if !defined(__APPLE__)
    if (backend == RHIBackend::Metal)
        return "Metal RHI backend is only supported on Apple platforms.";
#endif
#if !defined(_WIN32)
    if (backend == RHIBackend::D3D12)
        return "D3D12 RHI backend is only supported on Windows.";
#endif
    const std::string name = GetRHIBackendName(backend);
    if (name == "Unknown") return "Unknown RHI backend.";
    return name + " RHI backend is not compiled into this build.";
}

bool IsRHIBackendSupported(RHIBackend backend) {
    return Factory(backend) != nullptr;
}

std::vector<RHIBackend> GetSupportedRHIBackends() {
    std::vector<RHIBackend> backends;
    for (RHIBackend backend : {RHIBackend::Vulkan, RHIBackend::Metal,
                               RHIBackend::D3D12, RHIBackend::WebGPU}) {
        if (Factory(backend)) backends.push_back(backend);
    }
    return backends;
}

std::unique_ptr<IRHIDevice> CreateRHIDevice(const RHIDeviceConfig& config) {
    if (auto factory = Factory(config.backend)) return factory->device(config);
    LOG_ERROR("{}", GetRHIBackendSupportError(config.backend));
    return nullptr;
}

std::unique_ptr<IRHISwapchain> CreateRHISwapchain(RHIBackend backend) {
    if (auto factory = Factory(backend)) return factory->swapchain();
    LOG_ERROR("{}", GetRHIBackendSupportError(backend));
    return nullptr;
}

std::unique_ptr<IRHIBuffer> CreateRHIBuffer(
    IRHIDevice* device, const RHIBufferDesc& desc) {
    auto factory = Factory(device);
    return factory ? factory->buffer(device, desc) : nullptr;
}

std::unique_ptr<IRHIShader> CreateRHIShader(
    IRHIDevice* device, const RHIShaderArtifact& artifact) {
    auto factory = Factory(device);
    return factory ? factory->shader(device, artifact) : nullptr;
}

std::unique_ptr<IRHIPipeline> CreateRHIPipeline(
    IRHIDevice* device, const RHIPipelineDesc& desc) {
    auto factory = Factory(device);
    return factory ? factory->pipeline(device, desc) : nullptr;
}

std::unique_ptr<IRHITexture> CreateRHITexture(
    IRHIDevice* device, uint32_t width, uint32_t height, RHIFormat format,
    RHITextureUsage usage, const void* data) {
    auto factory = Factory(device);
    return factory ? factory->texture_2d(device, width, height, format, usage, data)
                   : nullptr;
}

std::unique_ptr<IRHITexture> CreateRHICubeMap(
    IRHIDevice* device, uint32_t face_size, RHIFormat format,
    RHITextureUsage usage, uint32_t mip_levels, const CubeMapFaceData* faces) {
    auto factory = Factory(device);
    return factory ? factory->cube(device, face_size, format, usage, mip_levels, faces)
                   : nullptr;
}

std::unique_ptr<IRHITexture> CreateRHITexture(
    IRHIDevice* device, const RHITextureDataDesc& desc) {
    auto factory = Factory(device);
    return factory ? factory->texture(device, desc) : nullptr;
}

std::unique_ptr<IRHITextureUpload> BeginRHITextureUpload(
    IRHIDevice* device, const RHITextureDataDesc& desc) {
    auto factory = Factory(device);
    if (!factory) return nullptr;
    if (factory->begin_upload) return factory->begin_upload(device, desc);
    return std::make_unique<ImmediateRHITextureUpload>(factory->texture(device, desc));
}

std::unique_ptr<IRHITexture> CreateRHITextureArray(
    IRHIDevice* device, uint32_t width, uint32_t height, uint32_t layers,
    RHIFormat format, RHITextureUsage usage) {
    auto factory = Factory(device);
    return factory ? factory->array(device, width, height, layers, format, usage)
                   : nullptr;
}

std::unique_ptr<IRHISampler> CreateRHISampler(
    IRHIDevice* device, const RHISamplerDesc& desc) {
    auto factory = Factory(device);
    return factory ? factory->sampler(device, desc) : nullptr;
}

std::unique_ptr<IRHIBindGroupLayout> CreateRHIBindGroupLayout(
    IRHIDevice* device, const std::vector<RHIBindGroupLayoutBinding>& bindings) {
    auto factory = Factory(device);
    return factory ? factory->layout(device, bindings) : nullptr;
}

std::unique_ptr<IRHIBindGroupPool> CreateRHIBindGroupPool(
    IRHIDevice* device, uint32_t max_sets,
    const std::vector<RHIDescriptorType>& pool_types) {
    auto factory = Factory(device);
    return factory ? factory->pool(device, max_sets, pool_types) : nullptr;
}

bool BakeEnvironmentIBL(IRHIDevice* device,
                        const std::string& engine_shader_directory,
                        const float* hdr_data, int hdr_width, int hdr_height,
                        uint32_t env_cube_size,
                        RHIEnvironmentIBLBakeResult* out_result) {
    auto factory = Factory(device);
    if (!factory || !out_result) return false;
    RHIEnvironmentIBLBakeResult result;
    if (!factory->bake(device, engine_shader_directory, hdr_data, hdr_width,
                       hdr_height, env_cube_size, &result)) return false;
    *out_result = std::move(result);
    return true;
}

}  // namespace leisure
