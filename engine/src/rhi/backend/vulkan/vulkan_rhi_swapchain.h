#pragma once

#include "leisure/rhi/rhi_swapchain.h"
#include <memory>
#include <vulkan/vulkan.h>

namespace leisure {
    class VulkanRHICommandQueue;
    class VulkanRHISwapchain;

    /** Vulkan acquire/present synchronization hidden behind the RHI token. */
    class VulkanRHIPresentToken final
        : public RHIBackendObject<RHIBackend::Vulkan,
                                  VulkanRHIPresentToken,
                                  IRHIPresentToken> {
    public:
        VulkanRHIPresentToken(VulkanRHISwapchain* owner, uint32_t image_index,
                              VkSemaphore acquire_semaphore,
                              VkSemaphore render_finished_semaphore)
            : owner_(owner), image_index_(image_index),
              acquire_semaphore_(acquire_semaphore),
              render_finished_semaphore_(render_finished_semaphore) {}
        uint32_t ImageIndex() const { return image_index_; }
        VkSemaphore AcquireSemaphore() const { return acquire_semaphore_; }
        VkSemaphore RenderFinishedSemaphore() const {
            return render_finished_semaphore_;
        }

    private:
        friend class VulkanRHICommandQueue;
        friend class VulkanRHISwapchain;
        VulkanRHISwapchain* owner_ = nullptr;
        uint32_t image_index_ = 0;
        VkSemaphore acquire_semaphore_ = VK_NULL_HANDLE;
        VkSemaphore render_finished_semaphore_ = VK_NULL_HANDLE;
        bool submitted_ = false;
    };

    /**
     * @brief Vulkan-based swapchain implementation.
     * 
     * Implements IRHISwapchain interface using Vulkan API.
     * Supports Dynamic Rendering and modern Vulkan features.
     */
    class VulkanRHISwapchain
        : public RHIBackendObject<RHIBackend::Vulkan, VulkanRHISwapchain,
                                  IRHISwapchain> {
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
         * @brief Initializes the swapchain with the given native surface.
         * 
         * @param device RHI device instance.
         * @param surface Native surface descriptor.
         * @param config Swapchain configuration parameters.
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize(IRHIDevice* device,
                        const RHINativeSurface& surface,
                        const SwapchainConfig& config) override;

        /**
         * @brief Recreates the swapchain (e.g., after window resize).
         * 
         * @param new_width New swapchain width.
         * @param new_height New swapchain height.
         * @return true if recreation succeeds, false otherwise.
         */
        bool Recreate(uint32_t new_width, uint32_t new_height) override;
        bool Reconfigure(const SwapchainConfig& config) override;

        bool AcquireNextImage(RHIAcquiredImage* out_image) override;

        bool Present(RHIAcquiredImage&& image) override;

        bool IsValid() const override;
        void* NativeImage(uint32_t image_index) const;
        void* NativeImageView(uint32_t image_index) const;
        RHITextureState GetImageState(uint32_t image_index) const;
        bool SupportsCapture() const;
        void SetImageState(uint32_t image_index, RHITextureState state);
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
        void* NativeDepthImage() const;

        /**
         * @brief Gets the native depth image view handle.
         */
        void* NativeDepthImageView() const;
        RHIFormat GetColorFormat() const override;

    private:
        class Impl;
        std::unique_ptr<Impl> impl_;
    };
}
