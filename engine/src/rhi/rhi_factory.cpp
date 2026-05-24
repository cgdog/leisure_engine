#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "leisure/rhi/rhi_sync.h"
#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_pipeline.h"

#ifdef LEISURE_RHI_VULKAN
    #include "backend/vulkan/vulkan_rhi_device.h"
    #include "backend/vulkan/vulkan_rhi_swapchain.h"
    #include "backend/vulkan/vulkan_rhi_sync.h"
    #include "backend/vulkan/vulkan_rhi_buffer.h"
    #include "backend/vulkan/vulkan_rhi_shader.h"
    #include "backend/vulkan/vulkan_rhi_pipeline.h"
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
        // TODO: Implement Metal backend
        // return std::make_unique<MetalRHIDevice>(config);
        return nullptr;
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
        // TODO: Implement Metal backend
        // return std::make_unique<MetalRHISwapchain>();
        return nullptr;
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
        // TODO: Implement Metal backend
        // return std::make_unique<MetalRHISemaphore>(device);
        return nullptr;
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
        // TODO: Implement Metal backend
        // return std::make_unique<MetalRHIFence>(device, signaled);
        return nullptr;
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
        // TODO: Implement Metal backend
        // return std::make_unique<MetalRHIBuffer>(device, size, usage, data);
        return nullptr;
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
        // TODO: Implement Metal backend
        // return std::make_unique<MetalRHIShader>(device, file_path, stage);
        return nullptr;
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
        // TODO: Implement Metal backend
        // return std::make_unique<MetalRHIPipeline>(device, desc);
        return nullptr;
#elif defined(LEISURE_RHI_D3D12)
        // TODO: Implement D3D12 backend
        // return std::make_unique<D3D12RHIPipeline>(device, desc);
        return nullptr;
#else
        #error "No RHI backend selected"
#endif
    }
}
