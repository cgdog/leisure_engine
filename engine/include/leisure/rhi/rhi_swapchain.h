#pragma once

#include <memory>
#include <vector>

namespace leisure {
    class IRHIDevice;
    class IWindow;

    /**
     * @brief Swapchain configuration structure.
     */
    struct SwapchainConfig {
        uint32_t width = 0;
        uint32_t height = 0;
        bool vsync = true;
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
     */
    class IRHISwapchain {
    public:
        /**
         * @brief Virtual destructor.
         */
        virtual ~IRHISwapchain() = default;

        /**
         * @brief Initializes the swapchain with the given window surface.
         * 
         * @param device RHI device instance.
         * @param window Window instance providing the surface.
         * @param config Swapchain configuration parameters.
         * @return true if initialization succeeds, false otherwise.
         */
        virtual bool Initialize(IRHIDevice* device, IWindow* window, const SwapchainConfig& config) = 0;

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
         * @return true if acquisition succeeds, false otherwise.
         */
        virtual bool AcquireNextImage(uint32_t& image_index) = 0;

        /**
         * @brief Presents the acquired image to the screen.
         * 
         * @param image_index Index of the image to present.
         * @return true if presentation succeeds, false otherwise.
         */
        virtual bool Present(uint32_t image_index) = 0;

        /**
         * @brief Clears the acquired image with specified color.
         * 
         * @param image_index Image index to clear.
         * @param clear_color Clear color (RGBA), default is dark blue {0.2f, 0.4f, 0.6f, 1.0f}.
         * @return true if clearing succeeds, false otherwise.
         */
        virtual bool Clear(uint32_t image_index, const float* clear_color = nullptr) = 0;

        /**
         * @brief Gets the native image handle for a specific image index.
         * 
         * @param image_index Index of the swapchain image.
         * @return void* Native image handle (VkImage for Vulkan).
         */
        virtual void* GetNativeImage(uint32_t image_index) const = 0;

        /**
         * @brief Gets the native image view handle for a specific image index.
         * 
         * @param image_index Index of the swapchain image.
         * @return void* Native image view handle (VkImageView for Vulkan).
         */
        virtual void* GetNativeImageView(uint32_t image_index) const = 0;

        /**
         * @brief Gets the image available semaphore for a specific frame.
         * 
         * @param image_index Index of the swapchain image/frame.
         * @return void* Native semaphore handle (VkSemaphore for Vulkan).
         */
        virtual void* GetImageAvailableSemaphore(uint32_t image_index) const = 0;

        /**
         * @brief Gets the render finished semaphore for a specific frame.
         * 
         * @param image_index Index of the swapchain image/frame.
         * @return void* Native semaphore handle (VkSemaphore for Vulkan).
         */
        virtual void* GetRenderFinishedSemaphore(uint32_t image_index) const = 0;

        /**
         * @brief Gets the in-flight fence for a specific frame.
         * 
         * @param image_index Index of the swapchain image/frame.
         * @return void* Native fence handle (VkFence for Vulkan).
         */
        virtual void* GetInFlightFence(uint32_t image_index) const = 0;

        /**
         * @brief Gets the native command buffer for a specific frame.
         * 
         * @param frame_index Frame index (0 to MAX_FRAMES_IN_FLIGHT-1).
         * @return void* Native VkCommandBuffer handle.
         */
        virtual void* GetNativeCommandBuffer(uint32_t frame_index) const = 0;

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

        /**
         * @brief Gets the current frame index for synchronization.
         * 
         * @return uint32_t Current frame index (0 to MAX_FRAMES_IN_FLIGHT-1).
         */
        virtual uint32_t GetCurrentFrameIndex() const = 0;

    protected:
        IRHISwapchain() = default;
    };

    /**
     * @brief Factory function to create a backend-specific swapchain instance.
     * 
     * @return std::unique_ptr<IRHISwapchain> Backend-specific swapchain implementation.
     */
    std::unique_ptr<IRHISwapchain> CreateRHISwapchain();
}
