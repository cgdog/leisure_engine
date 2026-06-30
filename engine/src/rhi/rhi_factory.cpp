#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "leisure/rhi/rhi_sync.h"
#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_pipeline.h"
#include "leisure/rhi/rhi_texture.h"
#include "leisure/rhi/rhi_descriptor.h"
#include "leisure/rhi/rhi_environment.h"

#ifdef LEISURE_RHI_VULKAN
    #include "backend/vulkan/vulkan_rhi_device.h"
    #include "backend/vulkan/vulkan_rhi_swapchain.h"
    #include "backend/vulkan/vulkan_rhi_sync.h"
    #include "backend/vulkan/vulkan_rhi_buffer.h"
    #include "backend/vulkan/vulkan_rhi_shader.h"
    #include "backend/vulkan/vulkan_rhi_pipeline.h"
    #include "backend/vulkan/vulkan_rhi_texture.h"
    #include "backend/vulkan/vulkan_rhi_descriptor.h"
    #include "backend/vulkan/vulkan_ibl_baker.h"
#endif
#ifdef LEISURE_RHI_METAL
    #include "backend/metal/metal_rhi_backend.h"
    #include "backend/metal/metal_ibl_baker.h"
#endif

namespace leisure {
    /**
     * @brief Factory function to create a backend-specific RHI device instance.
     * 
     * @param config Device configuration parameters.
     * @return std::unique_ptr<IRHIDevice> Backend-specific device implementation.
     */
    std::unique_ptr<IRHIDevice> CreateRHIDevice(const RHIDeviceConfig& config) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHIDevice>(config);
#elif defined(LEISURE_RHI_METAL)
        return std::make_unique<MetalRHIDevice>(config);
#elif defined(LEISURE_RHI_D3D12)
        // TODO: Implement D3D12 backend
        // return std::make_unique<D3D12RHIDevice>(config);
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    /**
     * @brief Factory function to create a backend-specific swapchain instance.
     * 
     * @return std::unique_ptr<IRHISwapchain> Backend-specific swapchain implementation.
     */
    std::unique_ptr<IRHISwapchain> CreateRHISwapchain() {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHISwapchain>();
#elif defined(LEISURE_RHI_METAL)
        return std::make_unique<MetalRHISwapchain>();
#elif defined(LEISURE_RHI_D3D12)
        // TODO: Implement D3D12 backend
        // return std::make_unique<D3D12RHISwapchain>();
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    /**
     * @brief Factory function to create a backend-specific semaphore.
     * 
     * @param device RHI device for resource creation.
     * @return std::unique_ptr<IRHISemaphore> Backend-specific semaphore implementation.
     */
    std::unique_ptr<IRHISemaphore> CreateRHISemaphore(IRHIDevice* device) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHISemaphore>(device);
#elif defined(LEISURE_RHI_METAL)
        return std::make_unique<MetalRHISemaphore>(device);
#elif defined(LEISURE_RHI_D3D12)
        // TODO: Implement D3D12 backend
        // return std::make_unique<D3D12RHISemaphore>(device);
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    /**
     * @brief Factory function to create a backend-specific fence.
     * 
     * @param device RHI device for resource creation.
     * @param signaled Initial state of the fence.
     * @return std::unique_ptr<IRHIFence> Backend-specific fence implementation.
     */
    std::unique_ptr<IRHIFence> CreateRHIFence(IRHIDevice* device, bool signaled) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHIFence>(device, signaled);
#elif defined(LEISURE_RHI_METAL)
        return std::make_unique<MetalRHIFence>(device, signaled);
#elif defined(LEISURE_RHI_D3D12)
        // TODO: Implement D3D12 backend
        // return std::make_unique<D3D12RHIFence>(device, signaled);
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    /**
     * @brief Factory function to create a backend-specific buffer.
     * 
     * @param device RHI device for resource creation.
     * @param size Buffer size in bytes.
     * @param usage Buffer usage flags.
     * @param data Initial data (can be nullptr for uninitialized buffer).
     * @return std::unique_ptr<IRHIBuffer> Backend-specific buffer implementation.
     */
    std::unique_ptr<IRHIBuffer> CreateRHIBuffer(IRHIDevice* device, size_t size, RHIBufferUsage usage, const void* data) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHIBuffer>(device, size, usage, data);
#elif defined(LEISURE_RHI_METAL)
        return std::make_unique<MetalRHIBuffer>(device, size, usage, data);
#elif defined(LEISURE_RHI_D3D12)
        // TODO: Implement D3D12 backend
        // return std::make_unique<D3D12RHIBuffer>(device, size, usage, data);
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    /**
     * @brief Factory function to create a backend-specific shader from compiled SPIRV/Slang binary.
     * 
     * @param device RHI device for resource creation.
     * @param file_path Path to compiled shader binary (.spv or .slangbin).
     * @param stage Shader stage.
     * @return std::unique_ptr<IRHIShader> Backend-specific shader implementation.
     */
    std::unique_ptr<IRHIShader> CreateRHIShader(IRHIDevice* device, const std::string& file_path, RHIShaderStage stage) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHIShader>(device, file_path, stage);
#elif defined(LEISURE_RHI_METAL)
        return std::make_unique<MetalRHIShader>(device, file_path, stage);
#elif defined(LEISURE_RHI_D3D12)
        // TODO: Implement D3D12 backend
        // return std::make_unique<D3D12RHIShader>(device, file_path, stage);
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    /**
     * @brief Factory function to create a backend-specific graphics pipeline.
     * 
     * @param device RHI device for resource creation.
     * @param desc Pipeline creation description.
     * @return std::unique_ptr<IRHIPipeline> Backend-specific pipeline implementation.
     */
    std::unique_ptr<IRHIPipeline> CreateRHIPipeline(IRHIDevice* device, const RHIPipelineDesc& desc) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHIPipeline>(device, desc);
#elif defined(LEISURE_RHI_METAL)
        return std::make_unique<MetalRHIPipeline>(device, desc);
#elif defined(LEISURE_RHI_D3D12)
        // TODO: Implement D3D12 backend
        // return std::make_unique<D3D12RHIPipeline>(device, desc);
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    /**
     * @brief Factory function to create a backend-specific texture.
     */
    std::unique_ptr<IRHITexture> CreateRHITexture(
        IRHIDevice* device,
        uint32_t width,
        uint32_t height,
        RHITextureFormat format,
        RHITextureUsage usage,
        const void* data) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHITexture>(device, width, height, format, usage, data);
#elif defined(LEISURE_RHI_METAL)
        return std::make_unique<MetalRHITexture>(
            device, width, height, format, usage, data);
#elif defined(LEISURE_RHI_D3D12)
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    std::unique_ptr<IRHITexture> CreateRHITexture(
        IRHIDevice* device,
        const RHITextureDataDesc& desc) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHITexture>(device, desc);
#elif defined(LEISURE_RHI_METAL)
        if (desc.subresources.empty()) {
            return std::make_unique<MetalRHITexture>(
                device, desc.width, desc.height, desc.format, desc.usage,
                nullptr);
        }
        if (desc.layers == 1 && desc.mip_levels == 1 &&
            !desc.cube_compatible) {
            return std::make_unique<MetalRHITexture>(
                device, desc.width, desc.height, desc.format, desc.usage,
                desc.subresources.front().data);
        }
        return nullptr;
#elif defined(LEISURE_RHI_D3D12)
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    std::unique_ptr<IRHITexture> CreateRHITextureArray(
        IRHIDevice* device,
        uint32_t width,
        uint32_t height,
        uint32_t layers,
        RHITextureFormat format,
        RHITextureUsage usage) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHITexture>(
            device, width, height, layers, format, usage);
#elif defined(LEISURE_RHI_METAL)
        return std::make_unique<MetalRHITexture>(
            device, width, height, layers, format, usage);
#elif defined(LEISURE_RHI_D3D12)
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    /**
     * @brief Factory function to create a backend-specific sampler.
     */
    std::unique_ptr<IRHISampler> CreateRHISampler(
        IRHIDevice* device,
        const RHISamplerDesc& desc) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHISampler>(device, desc);
#elif defined(LEISURE_RHI_METAL)
        return std::make_unique<MetalRHISampler>(device, desc);
#elif defined(LEISURE_RHI_D3D12)
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    /**
     * @brief Factory function to create a descriptor set layout.
     */
    std::unique_ptr<IRHIDescriptorSetLayout> CreateRHIDescriptorSetLayout(
        IRHIDevice* device,
        const std::vector<RHIDescriptorSetLayoutBinding>& bindings) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHIDescriptorSetLayout>(device, bindings);
#elif defined(LEISURE_RHI_METAL)
        (void)device;
        return std::make_unique<MetalRHIDescriptorSetLayout>(bindings);
#elif defined(LEISURE_RHI_D3D12)
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    /**
     * @brief Factory function to create a descriptor pool.
     */
    std::unique_ptr<IRHIDescriptorPool> CreateRHIDescriptorPool(
        IRHIDevice* device,
        uint32_t max_sets,
        const std::vector<RHIDescriptorType>& pool_types) {
#ifdef LEISURE_RHI_VULKAN
        return std::make_unique<VulkanRHIDescriptorPool>(device, max_sets, pool_types);
#elif defined(LEISURE_RHI_METAL)
        return std::make_unique<MetalRHIDescriptorPool>(
            device, max_sets, pool_types);
#elif defined(LEISURE_RHI_D3D12)
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }

    bool BakeEnvironmentIBL(IRHIDevice* device,
                            const std::string& hdr_path,
                            const float* hdr_data,
                            int hdr_width,
                            int hdr_height,
                            uint32_t env_cube_size,
                            RHIEnvironmentIBLBakeResult* out_result) {
#ifdef LEISURE_RHI_VULKAN
        if (!out_result) {
            return false;
        }
        VulkanIBLBakeResult vulkan_result;
        if (!BakeEnvironmentIBLWithVulkan(device, hdr_path, hdr_data, hdr_width, hdr_height,
                                          env_cube_size, &vulkan_result)) {
            return false;
        }

        out_result->skybox_texture = std::move(vulkan_result.skybox_texture);
        out_result->skybox_sampler = std::move(vulkan_result.skybox_sampler);
        out_result->skybox_size = vulkan_result.skybox_size;
        out_result->irradiance_texture = std::move(vulkan_result.irradiance_texture);
        out_result->irradiance_sampler = std::move(vulkan_result.irradiance_sampler);
        out_result->irradiance_size = vulkan_result.irradiance_size;
        out_result->prefiltered_texture = std::move(vulkan_result.prefiltered_texture);
        out_result->prefiltered_sampler = std::move(vulkan_result.prefiltered_sampler);
        out_result->prefiltered_size = vulkan_result.prefiltered_size;
        out_result->prefiltered_mip_levels = vulkan_result.prefiltered_mip_levels;
        out_result->brdf_lut_texture = std::move(vulkan_result.brdf_lut_texture);
        out_result->brdf_lut_sampler = std::move(vulkan_result.brdf_lut_sampler);
        out_result->brdf_lut_size = vulkan_result.brdf_lut_size;
        return true;
#elif defined(LEISURE_RHI_METAL)
        if (!out_result) {
            return false;
        }
        return BakeEnvironmentIBLWithMetal(
            device, hdr_path, hdr_data, hdr_width, hdr_height, env_cube_size,
            out_result);
#elif defined(LEISURE_RHI_D3D12)
        return false;
#else
        #error "No RHI backend selected"
#endif
    }
}
