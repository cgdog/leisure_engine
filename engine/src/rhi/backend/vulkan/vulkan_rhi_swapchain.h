#pragma once

#include "leisure/rhi/rhi_swapchain.h"
#include <memory>

namespace leisure {
    /**
     * @brief Vulkan-based swapchain implementation.
     * 
     * Implements IRHISwapchain interface using Vulkan API.
     * Supports Dynamic Rendering and modern Vulkan features.
     */
    class VulkanRHISwapchain : public IRHISwapchain {
    public:
        /**
         * @brief Constructs a VulkanRHISwapchain object.
         */
        VulkanRHISwapchain();

        /**
         * @brief Destroys the VulkanRHISwapchain object and cleans up resources.
         */
        ~VulkanRHISwapchain() override;

        /**
         * @brief Initializes the swapchain with the given window surface.
         * 
         * @param device RHI device instance.
         * @param window Window instance providing the surface.
         * @param config Swapchain configuration parameters.
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize(IRHIDevice* device, IWindow* window, const SwapchainConfig& config) override;

        /**
         * @brief Recreates the swapchain (e.g., after window resize).
         * 
         * @param new_width New swapchain width.
         * @param new_height New swapchain height.
         * @return true if recreation succeeds, false otherwise.
         */
        bool Recreate(uint32_t new_width, uint32_t new_height) override;

        /**
         * @brief Acquires the next image from the swapchain.
         * 
         * @param image_index Output parameter for the acquired image index.
         * @return true if acquisition succeeds, false otherwise.
         */
        bool AcquireNextImage(uint32_t& image_index) override;

        /**
         * @brief Presents the acquired image to the screen.
         * 
         * @param image_index Index of the image to present.
         * @return true if presentation succeeds, false otherwise.
         */
        bool Present(uint32_t image_index) override;

        /**
         * @brief Clears the acquired image with specified color.
         * 
         * @param image_index Image index to clear.
         * @param clear_color Clear color (RGBA), default is dark blue {0.2f, 0.4f, 0.6f, 1.0f}.
         * @return true if clearing succeeds, false otherwise.
         */
        bool Clear(uint32_t image_index, const float* clear_color = nullptr) override;

        /**
         * @brief Gets the native image view handle for a specific image index.
         * 
         * @param image_index Index of the swapchain image.
         * @return void* Native image view handle (VkImageView for Vulkan).
         */
        void* GetNativeImageView(uint32_t image_index) const override;

        /**
         * @brief Gets the number of images in the swapchain.
         * 
         * @return uint32_t Number of swapchain images.
         */
        uint32_t GetImageCount() const override;

        /**
         * @brief Gets the current swapchain width.
         * 
         * @return uint32_t Current width in pixels.
         */
        uint32_t GetWidth() const override;

        /**
         * @brief Gets the current swapchain height.
         * 
         * @return uint32_t Current height in pixels.
         */
        uint32_t GetHeight() const override;

    private:
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
