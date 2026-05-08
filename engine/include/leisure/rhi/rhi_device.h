#pragma once

#include <memory>
#include <string>

namespace leisure {
    /**
     * @brief RHI Device configuration structure.
     */
    struct RHIDeviceConfig {
        std::string application_name = "Leisure Engine";
        uint32_t application_version = 1;
        bool validation_layers = true;
    };

    /**
     * @brief RHI Device class that encapsulates Vulkan device management.
     * 
     * Provides abstraction for:
     * - Vulkan Instance creation
     * - Physical device selection
     * - Logical device creation
     * - Queue management
     * 
     * Implementation details are hidden using Pimpl idiom.
     */
    class RHIDevice {
    public:
        /**
         * @brief Constructs a RHIDevice object.
         * 
         * @param config Device configuration parameters.
         */
        explicit RHIDevice(const RHIDeviceConfig& config);

        /**
         * @brief Destroys the RHIDevice object and cleans up resources.
         */
        ~RHIDevice();

        /**
         * @brief Initializes the Vulkan instance and device.
         * 
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize();

        /**
         * @brief Waits for all GPU operations to complete.
         */
        void WaitIdle();

        /**
         * @brief Gets the name of the selected physical device.
         * 
         * @return The device name.
         */
        std::string GetDeviceName() const;

    private:
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
