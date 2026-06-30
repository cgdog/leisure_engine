#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "leisure/rhi/rhi_texture.h"

namespace leisure {
    enum class RHIBackend {
        Vulkan,
        Metal,
        D3D12,
    };

    class IRHICommandBuffer;
    class IRenderer;

    /**
     * @brief RHI Device configuration structure.
     */
    struct RHIDeviceConfig {
        RHIBackend backend =
#if defined(LEISURE_DEFAULT_RHI_BACKEND_METAL)
            RHIBackend::Metal;
#elif defined(LEISURE_DEFAULT_RHI_BACKEND_D3D12)
            RHIBackend::D3D12;
#else
            RHIBackend::Vulkan;
#endif
        std::string application_name = "Leisure Engine";
        uint32_t application_version = 1;
        bool validation_layers = true;
    };

    /**
     * @brief Abstract interface for RHI device management.
     * 
     * Provides a backend-independent abstraction for:
     * - Graphics API instance creation (Vulkan/Metal/D3D12)
     * - Physical/adapter device selection
     * - Logical device creation
     * - Queue/command queue management
     * 
     * Backend-specific implementations should inherit from this interface.
     */
    class IRHIDevice {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHIDevice() = default;

        /**
         * @brief Initializes the graphics API instance and device.
         * 
         * @return true if initialization succeeds, false otherwise.
         */
        virtual bool Initialize() = 0;

        virtual RHIBackend GetBackend() const = 0;

        /**
         * @brief Waits for all GPU operations to complete.
         */
        virtual void WaitIdle() = 0;

        /**
         * @brief Gets the name of the selected physical/adapter device.
         * 
         * @return std::string device name.
         */
        virtual std::string GetDeviceName() const = 0;

        /**
         * @brief Gets the native graphics API instance handle (backend-specific).
         * 
         * @return void* Native instance handle (VkInstance for Vulkan, MTLDevice for Metal, etc.).
         */
        virtual void* GetNativeInstance() const = 0;

        /**
         * @brief Gets the native logical device handle (backend-specific).
         * 
         * @return void* Native device handle (VkDevice for Vulkan, id<MTLDevice> for Metal, etc.).
         */
        virtual void* GetNativeDevice() const = 0;

        /**
         * @brief Gets the native graphics queue handle (backend-specific).
         * 
         * @return void* Native queue handle (VkQueue for Vulkan, id<MTLCommandQueue> for Metal, etc.).
         */
        virtual void* GetNativeGraphicsQueue() const = 0;

        /**
         * @brief Gets the native physical device/adapter handle (backend-specific).
         * 
         * @return void* Native physical device handle (VkPhysicalDevice for Vulkan, MTLDevice for Metal, etc.).
         */
        virtual void* GetNativePhysicalDevice() const = 0;

        /**
         * @brief Gets the native command pool handle (backend-specific).
         * 
         * @return void* Native command pool handle (VkCommandPool for Vulkan, etc.).
         */
        virtual void* GetNativeCommandPool() const = 0;

        virtual uint32_t GetGraphicsQueueFamilyIndex() const = 0;

        /**
         * @brief Returns whether the backend can sample from this texture format.
         */
        virtual bool SupportsTextureFormat(RHITextureFormat format) const = 0;

        /**
         * @brief Creates a new command buffer.
         * 
         * @return std::unique_ptr<IRHICommandBuffer> New command buffer instance.
         */
        virtual std::unique_ptr<IRHICommandBuffer> CreateCommandBuffer() = 0;

        /**
         * @brief Creates a new renderer.
         * 
         * @return std::unique_ptr<IRenderer> New renderer instance.
         */
        virtual std::unique_ptr<IRenderer> CreateRenderer() = 0;

        /**
         * @brief Gets the VMA allocator handle (backend-specific).
         * 
         * @return void* VMA allocator pointer (VmaAllocator for Vulkan).
         */
        virtual void* GetVmaAllocator() const = 0;

    protected:
        IRHIDevice() = default;
    };

    /**
     * @brief Factory function to create a backend-specific RHI device instance.
     * 
     * @param config Device configuration parameters.
     * @return std::unique_ptr<IRHIDevice> Backend-specific device implementation.
     */
    std::unique_ptr<IRHIDevice> CreateRHIDevice(const RHIDeviceConfig& config);
}
