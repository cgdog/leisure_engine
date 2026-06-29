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
         * @param semaphore_to_signal Optional semaphore to signal when image is acquired (can be nullptr).
         * @param fence_to_signal Optional fence to signal when image is acquired (can be nullptr).
         * @return true if acquisition succeeds, false otherwise.
         */
        bool AcquireNextImage(uint32_t& image_index, IRHISemaphore* semaphore_to_signal = nullptr, IRHIFence* fence_to_signal = nullptr) override;

        /**
         * @brief Presents the acquired image to the screen.
         * 
         * @param image_index Index of the image to present.
         * @param wait_semaphore Semaphore to wait on before presenting (can be nullptr).
         * @return true if presentation succeeds, false otherwise.
         */
        bool Present(uint32_t image_index, IRHISemaphore* wait_semaphore = nullptr) override;

        /**
         * @brief Gets the native image handle for a specific image index.
         * 
         * @param image_index Index of the swapchain image.
         * @return void* Native image handle (VkImage for Vulkan).
         */
        void* GetNativeImage(uint32_t image_index) const override;

        /**
         * @brief Gets the native image view handle for a specific image index.
         * 
         * @param image_index Index of the swapchain image.
         * @return void* Native image view handle (VkImageView for Vulkan).
         */
        void* GetNativeImageView(uint32_t image_index) const override;
        bool CaptureImage(uint32_t image_index,
                          RHISwapchainCapture* out_capture) override;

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

        /**
         * @brief Gets the native depth image handle.
         */
        void* GetDepthImage() const override;

        /**
         * @brief Gets the native depth image view handle.
         */
        void* GetDepthImageView() const override;
        RHITextureFormat GetColorFormat() const override;

    private:
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
