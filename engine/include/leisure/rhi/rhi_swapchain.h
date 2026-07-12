#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "leisure/rhi/rhi_device.h"
#include "leisure/rhi/rhi_texture.h"

namespace leisure {
    class IRHISemaphore;
    class IRHIFence;

    enum class RHINativeSurfaceType {
        Unknown,
        GLFW,
        MacOSMetalLayer,
    };

    struct RHINativeSurface {
        RHINativeSurfaceType type = RHINativeSurfaceType::Unknown;
        void* handle = nullptr;

        bool IsValid() const {
            return type != RHINativeSurfaceType::Unknown && handle != nullptr;
        }
    };

    /**
     * @brief Swapchain configuration structure.
     */
    struct SwapchainConfig {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t max_frames_in_flight = 3;
        bool vsync = true;
    };

    /**
     * @brief CPU-readable RGBA8 snapshot of a rendered swapchain image.
     *
     * This is intended for development tooling, screenshots, documentation
     * generation, and automated visual checks. It may stall the GPU.
     */
    struct RHISwapchainCapture {
        uint32_t width = 0;
        uint32_t height = 0;
        std::vector<uint8_t> rgba8;
    };

    /**
     * @brief Abstract interface for swapchain management.
     * 
     * Provides a backend-independent abstraction for:
     * - Swapchain creation and recreation
     * - Image acquisition and presentation
     * - Window resize handling
     * - Surface format selection
     * 
     * Backend-specific implementations should inherit from this interface.
     * 
     * Note: This interface only manages swapchain images and synchronization primitives.
     * Command buffers, frame indexing, and rendering logic are managed by Engine/Renderer layers.
     */
    class IRHISwapchain {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHISwapchain() = default;

        /**
         * @brief Initializes the swapchain with the given native surface.
         * 
         * @param device RHI device instance.
         * @param surface Native surface descriptor.
         * @param config Swapchain configuration parameters.
         * @return true if initialization succeeds, false otherwise.
         */
        virtual bool Initialize(IRHIDevice* device,
                                const RHINativeSurface& surface,
                                const SwapchainConfig& config) = 0;

        /**
         * @brief Recreates the swapchain (e.g., after window resize).
         * 
         * @param new_width New swapchain width.
         * @param new_height New swapchain height.
         * @return true if recreation succeeds, false otherwise.
         */
        virtual bool Recreate(uint32_t new_width, uint32_t new_height) = 0;

        /**
         * @brief Acquires the next image from the swapchain.
         * 
         * @param image_index Output parameter for the acquired image index.
         * @param semaphore_to_signal Optional semaphore to signal when image is acquired (can be nullptr).
         * @param fence_to_signal Optional fence to signal when image is acquired (can be nullptr).
         * @return true if acquisition succeeds, false otherwise.
         */
        virtual bool AcquireNextImage(uint32_t& image_index, IRHISemaphore* semaphore_to_signal = nullptr, IRHIFence* fence_to_signal = nullptr) = 0;

        /**
         * @brief Presents the acquired image to the screen.
         * 
         * @param image_index Index of the image to present.
         * @param wait_semaphore Semaphore to wait on before presenting (can be nullptr).
         * @return true if presentation succeeds, false otherwise.
         */
        virtual bool Present(uint32_t image_index, IRHISemaphore* wait_semaphore = nullptr) = 0;

        /**
         * @brief Returns whether the backend swapchain was created successfully.
         */
        virtual bool IsValid() const = 0;

        /**
         * @brief Captures a rendered swapchain image into CPU-readable RGBA8.
         *
         * The image must have completed rendering and be in present layout.
         * Implementations may perform a synchronous GPU readback.
         */
        virtual bool CaptureImage(uint32_t image_index,
                                  RHISwapchainCapture* out_capture) = 0;

        /**
         * @brief Gets the number of images in the swapchain.
         * 
         * @return uint32_t Number of swapchain images.
         */
        virtual uint32_t GetImageCount() const = 0;

        /**
         * @brief Gets the current swapchain width.
         * 
         * @return uint32_t Current width in pixels.
         */
        virtual uint32_t GetWidth() const = 0;

        /**
         * @brief Gets the current swapchain height.
         * 
         * @return uint32_t Current height in pixels.
         */
        virtual uint32_t GetHeight() const = 0;

        virtual RHITextureFormat GetColorFormat() const = 0;

    protected:
        IRHISwapchain() = default;
    };

    /**
     * @brief Factory function to create a backend-specific swapchain instance.
     * 
     * @return std::unique_ptr<IRHISwapchain> Backend-specific swapchain implementation.
     */
    std::unique_ptr<IRHISwapchain> CreateRHISwapchain(RHIBackend backend);
    std::unique_ptr<IRHISwapchain> CreateRHISwapchain();
}
