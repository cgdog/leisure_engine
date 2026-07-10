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
    /** Returns a stable display name for an RHI backend. */
    const char* GetRHIBackendName(RHIBackend backend);
    /** Returns whether the current build implements the requested backend. */
    bool IsRHIBackendSupported(RHIBackend backend);
    /** Returns a diagnostic explaining why a backend is unavailable. */
    std::string GetRHIBackendSupportError(RHIBackend backend);
    /** Returns every RHI backend implemented by the current build. */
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
    /** Creates a swapchain for the build's default backend. */
    std::unique_ptr<IRHISwapchain> CreateRHISwapchain();
}
