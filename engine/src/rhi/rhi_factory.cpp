#include "leisure/rhi/rhi_device.h"

#ifdef LEISURE_RHI_VULKAN
    #include "backend/vulkan/vulkan_rhi_device.h"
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
}
