#include "leisure/rhi/rhi_factory.h"

#include "leisure/rhi/rhi_environment.h"

#include <leisure/core/logger.h>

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

namespace leisure {
namespace {

[[maybe_unused]] std::string NotCompiledMessage(RHIBackend backend) {
    return std::string(GetRHIBackendName(backend)) +
        " RHI backend is not compiled into this build.";
}

bool ValidateDevice(const IRHIDevice* device,
                    [[maybe_unused]] const char* resource_name) {
    if (device) {
        return true;
    }
    LOG_ERROR("Cannot create {} without an RHI device", resource_name);
    return false;
}

class ImmediateRHITextureUpload final : public IRHITextureUpload {
public:
    explicit ImmediateRHITextureUpload(
        std::unique_ptr<IRHITexture> texture)
        : texture_(std::move(texture)) {}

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
        case RHIBackend::Vulkan:
            return "Vulkan";
        case RHIBackend::Metal:
            return "Metal";
        case RHIBackend::D3D12:
            return "D3D12";
        default:
            return "Unknown";
    }
}

std::string GetRHIBackendSupportError(RHIBackend backend) {
    switch (backend) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return {};
#else
            return NotCompiledMessage(backend);
#endif
        case RHIBackend::Metal:
#if !defined(__APPLE__)
            return "Metal RHI backend is only supported on Apple platforms.";
#elif defined(LEISURE_RHI_METAL)
            return {};
#else
            return NotCompiledMessage(backend);
#endif
        case RHIBackend::D3D12:
#if !defined(_WIN32)
            return
                "D3D12 RHI backend is only supported on Windows.";
#elif defined(LEISURE_RHI_D3D12)
            return {};
#else
            return NotCompiledMessage(backend);
#endif
        default:
            return "Unknown RHI backend.";
    }
}

bool IsRHIBackendSupported(RHIBackend backend) {
    return GetRHIBackendSupportError(backend).empty();
}

std::vector<RHIBackend> GetSupportedRHIBackends() {
    std::vector<RHIBackend> backends;
    for (RHIBackend backend :
         {RHIBackend::Vulkan, RHIBackend::Metal, RHIBackend::D3D12}) {
        if (IsRHIBackendSupported(backend)) {
            backends.push_back(backend);
        }
    }
    return backends;
}

std::unique_ptr<IRHIDevice> CreateRHIDevice(const RHIDeviceConfig& config) {
    const std::string support_error =
        GetRHIBackendSupportError(config.backend);
    if (!support_error.empty()) {
        LOG_ERROR("{}", support_error);
        return nullptr;
    }

    switch (config.backend) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHIDevice>(config);
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return std::make_unique<MetalRHIDevice>(config);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHIDevice(config);
#else
            break;
#endif
    }
    LOG_ERROR("No implementation is available for {} RHI backend",
              GetRHIBackendName(config.backend));
    return nullptr;
}

std::unique_ptr<IRHISwapchain> CreateRHISwapchain(RHIBackend backend) {
    const std::string support_error = GetRHIBackendSupportError(backend);
    if (!support_error.empty()) {
        LOG_ERROR("{}", support_error);
        return nullptr;
    }

    switch (backend) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHISwapchain>();
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return std::make_unique<MetalRHISwapchain>();
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHISwapchain();
#else
            break;
#endif
    }
    LOG_ERROR("No swapchain implementation is available for {} RHI backend",
              GetRHIBackendName(backend));
    return nullptr;
}

std::unique_ptr<IRHIBuffer> CreateRHIBuffer(
    IRHIDevice* device, const RHIBufferDesc& desc) {
    if (!ValidateDevice(device, "RHI buffer")) {
        return nullptr;
    }
    switch (device->GetBackend()) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHIBuffer>(device, desc);
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return std::make_unique<MetalRHIBuffer>(device, desc);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHIBuffer(device, desc);
#else
            break;
#endif
    }
    return nullptr;
}

std::unique_ptr<IRHIShader> CreateRHIShader(
    IRHIDevice* device, const RHIShaderArtifact& artifact) {
    if (!ValidateDevice(device, "RHI shader")) {
        return nullptr;
    }
    switch (device->GetBackend()) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHIShader>(
                device, artifact);
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return std::make_unique<MetalRHIShader>(
                device, artifact);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHIShader(device, artifact);
#else
            break;
#endif
    }
    return nullptr;
}

std::unique_ptr<IRHIPipeline> CreateRHIPipeline(
    IRHIDevice* device, const RHIPipelineDesc& desc) {
    if (!ValidateDevice(device, "RHI pipeline")) {
        return nullptr;
    }
    switch (device->GetBackend()) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHIPipeline>(device, desc);
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return std::make_unique<MetalRHIPipeline>(device, desc);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHIPipeline(device, desc);
#else
            break;
#endif
    }
    return nullptr;
}

std::unique_ptr<IRHITexture> CreateRHITexture(
    IRHIDevice* device,
    uint32_t width,
    uint32_t height,
    RHIFormat format,
    RHITextureUsage usage,
    const void* data) {
    if (!ValidateDevice(device, "RHI texture")) {
        return nullptr;
    }
    switch (device->GetBackend()) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHITexture>(
                device, width, height, format, usage, data);
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return std::make_unique<MetalRHITexture>(
                device, width, height, format, usage, data);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHITexture2D(
                device, width, height, format, usage, data);
#else
            break;
#endif
    }
    return nullptr;
}

std::unique_ptr<IRHITexture> CreateRHICubeMap(
    IRHIDevice* device,
    uint32_t face_size,
    RHIFormat format,
    RHITextureUsage usage,
    uint32_t mip_levels,
    const CubeMapFaceData* faces) {
    if (!ValidateDevice(device, "RHI cube map")) {
        return nullptr;
    }
    switch (device->GetBackend()) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHITexture>(
                device, face_size, format, usage, mip_levels, faces);
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return std::make_unique<MetalRHITexture>(
                device, face_size, format, usage, mip_levels, faces);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHICubeMap(
                device, face_size, format, usage, mip_levels, faces);
#else
            break;
#endif
    }
    return nullptr;
}

std::unique_ptr<IRHITexture> CreateRHITexture(
    IRHIDevice* device,
    const RHITextureDataDesc& desc) {
    if (!ValidateDevice(device, "RHI texture")) {
        return nullptr;
    }
    switch (device->GetBackend()) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHITexture>(device, desc);
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return std::make_unique<MetalRHITexture>(device, desc);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHITexture(device, desc);
#else
            break;
#endif
    }
    return nullptr;
}

std::unique_ptr<IRHITextureUpload> BeginRHITextureUpload(
    IRHIDevice* device,
    const RHITextureDataDesc& desc) {
    if (!ValidateDevice(device, "RHI texture upload")) {
        return nullptr;
    }
    if (device->GetBackend() == RHIBackend::Vulkan) {
#ifdef LEISURE_RHI_VULKAN
        return BeginVulkanRHITextureUpload(device, desc);
#endif
    }
    return std::make_unique<ImmediateRHITextureUpload>(
        CreateRHITexture(device, desc));
}

std::unique_ptr<IRHITexture> CreateRHITextureArray(
    IRHIDevice* device,
    uint32_t width,
    uint32_t height,
    uint32_t layers,
    RHIFormat format,
    RHITextureUsage usage) {
    if (!ValidateDevice(device, "RHI texture array")) {
        return nullptr;
    }
    switch (device->GetBackend()) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHITexture>(
                device, width, height, layers, format, usage);
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return std::make_unique<MetalRHITexture>(
                device, width, height, layers, format, usage);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHITextureArray(
                device, width, height, layers, format, usage);
#else
            break;
#endif
    }
    return nullptr;
}

std::unique_ptr<IRHISampler> CreateRHISampler(
    IRHIDevice* device, const RHISamplerDesc& desc) {
    if (!ValidateDevice(device, "RHI sampler")) {
        return nullptr;
    }
    switch (device->GetBackend()) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHISampler>(device, desc);
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return std::make_unique<MetalRHISampler>(device, desc);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHISampler(device, desc);
#else
            break;
#endif
    }
    return nullptr;
}

std::unique_ptr<IRHIBindGroupLayout> CreateRHIBindGroupLayout(
    IRHIDevice* device,
    const std::vector<RHIBindGroupLayoutBinding>& bindings) {
    if (!ValidateDevice(device, "RHI bind group layout")) {
        return nullptr;
    }
    switch (device->GetBackend()) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHIBindGroupLayout>(
                device, bindings);
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            (void)device;
            return std::make_unique<MetalRHIBindGroupLayout>(bindings);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHIBindGroupLayout(device, bindings);
#else
            break;
#endif
    }
    return nullptr;
}

std::unique_ptr<IRHIBindGroupPool> CreateRHIBindGroupPool(
    IRHIDevice* device,
    uint32_t max_sets,
    const std::vector<RHIDescriptorType>& pool_types) {
    if (!ValidateDevice(device, "RHI bind group pool")) {
        return nullptr;
    }
    switch (device->GetBackend()) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
            return std::make_unique<VulkanRHIBindGroupPool>(
                device, max_sets, pool_types);
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return std::make_unique<MetalRHIBindGroupPool>(
                device, max_sets, pool_types);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return CreateD3D12RHIBindGroupPool(
                device, max_sets, pool_types);
#else
            break;
#endif
    }
    return nullptr;
}

bool BakeEnvironmentIBL(IRHIDevice* device,
                        const std::string& engine_shader_directory,
                        const float* hdr_data,
                        int hdr_width,
                        int hdr_height,
                        uint32_t env_cube_size,
                        RHIEnvironmentIBLBakeResult* out_result) {
    if (!ValidateDevice(device, "environment IBL bake")) {
        return false;
    }
    if (!out_result) {
        return false;
    }

    switch (device->GetBackend()) {
        case RHIBackend::Vulkan:
#ifdef LEISURE_RHI_VULKAN
        {
            VulkanIBLBakeResult vulkan_result;
            if (!BakeEnvironmentIBLWithVulkan(
                    device, engine_shader_directory, hdr_data,
                    hdr_width, hdr_height,
                    env_cube_size, &vulkan_result)) {
                return false;
            }

            out_result->skybox_texture =
                std::move(vulkan_result.skybox_texture);
            out_result->skybox_sampler =
                std::move(vulkan_result.skybox_sampler);
            out_result->skybox_size = vulkan_result.skybox_size;
            out_result->irradiance_texture =
                std::move(vulkan_result.irradiance_texture);
            out_result->irradiance_sampler =
                std::move(vulkan_result.irradiance_sampler);
            out_result->irradiance_size = vulkan_result.irradiance_size;
            out_result->prefiltered_texture =
                std::move(vulkan_result.prefiltered_texture);
            out_result->prefiltered_sampler =
                std::move(vulkan_result.prefiltered_sampler);
            out_result->prefiltered_size = vulkan_result.prefiltered_size;
            out_result->prefiltered_mip_levels =
                vulkan_result.prefiltered_mip_levels;
            out_result->brdf_lut_texture =
                std::move(vulkan_result.brdf_lut_texture);
            out_result->brdf_lut_sampler =
                std::move(vulkan_result.brdf_lut_sampler);
            out_result->brdf_lut_size = vulkan_result.brdf_lut_size;
            return true;
        }
#else
            break;
#endif
        case RHIBackend::Metal:
#ifdef LEISURE_RHI_METAL
            return BakeEnvironmentIBLWithMetal(
                device, engine_shader_directory, hdr_data,
                hdr_width, hdr_height,
                env_cube_size, out_result);
#else
            break;
#endif
        case RHIBackend::D3D12:
#ifdef LEISURE_RHI_D3D12
            return BakeEnvironmentIBLWithD3D12(
                device, engine_shader_directory, hdr_data, hdr_width,
                hdr_height, env_cube_size, out_result);
#else
            break;
#endif
    }
    return false;
}

}  // namespace leisure
