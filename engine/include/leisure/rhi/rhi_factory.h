#pragma once

#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_swapchain.h"
#include "leisure/rhi/rhi_sync.h"
#include "leisure/rhi/rhi_buffer.h"
#include "leisure/rhi/rhi_shader.h"
#include "leisure/rhi/rhi_pipeline.h"
#include "leisure/rhi/rhi_texture.h"
#include "leisure/rhi/rhi_descriptor.h"

#include <string>
#include <vector>

namespace leisure {
    const char* GetRHIBackendName(RHIBackend backend);
    bool IsRHIBackendSupported(RHIBackend backend);
    std::string GetRHIBackendSupportError(RHIBackend backend);
    std::vector<RHIBackend> GetSupportedRHIBackends();

    /**
     * @brief Factory function to create a backend-specific RHI device instance.
     * 
     * @param config Device configuration parameters.
     * @return std::unique_ptr<IRHIDevice> Backend-specific device implementation.
     */
    std::unique_ptr<IRHIDevice> CreateRHIDevice(const RHIDeviceConfig& config);

    /**
     * @brief Factory function to create a backend-specific swapchain instance.
     * 
     * @return std::unique_ptr<IRHISwapchain> Backend-specific swapchain implementation.
     */
    std::unique_ptr<IRHISwapchain> CreateRHISwapchain(RHIBackend backend);
    std::unique_ptr<IRHISwapchain> CreateRHISwapchain();
}
