#include "vulkan_rhi_swapchain.h"
#include "vulkan_swapchain_policy.h"
#include "vulkan_rhi_device.h"
#include "vulkan_rhi_format.h"
#include <leisure/core/logger.h>
#include <vk_mem_alloc.h>
#include <vulkan/vulkan.h>
#ifdef __APPLE__
#include <vulkan/vulkan_metal.h>
#endif

#include <algorithm>
#include <cstdint>
#include <cstring>

#ifdef LEISURE_PLATFORM_DESKTOP
    #include <GLFW/glfw3.h>
#endif

namespace leisure {
    /**
     * @brief Implementation class that hides Vulkan swapchain details.
     */
    class VulkanRHISwapchain::Impl {
    public:
        struct PresentationSync {
            VkSemaphore acquire_semaphore = VK_NULL_HANDLE;
            VkSemaphore render_finished_semaphore = VK_NULL_HANDLE;
        };

        /**
         * @brief Constructs the implementation.
         */
        Impl() = default;

        /**
         * @brief Destroys the implementation and cleans up resources.
         */
        ~Impl() {
            Cleanup();
        }

        /**
         * @brief Initializes the swapchain.
         * 
         * @param device RHI device instance.
         * @param surface Native surface descriptor.
         * @param config Swapchain configuration parameters.
         * @return true if initialization succeeds.
         */
        bool Initialize(IRHIDevice* device, const RHINativeSurface& surface,
                        const SwapchainConfig& config) {
            vulkan_device_ = static_cast<VulkanRHIDevice*>(device);
            native_surface_ = surface;
            config_ = config;

            // Get native Vulkan handles from RHIDevice
            instance_ = vulkan_device_->NativeInstance();
            physical_device_ = vulkan_device_->NativePhysicalDevice();
            logical_device_ = vulkan_device_->NativeDevice();
            present_queue_ = vulkan_device_->NativeGraphicsQueue();

            if (!CreateSurface()) {
                LOG_ERROR("Failed to create surface");
                return false;
            }

            if (!CreateSwapchain()) {
                LOG_ERROR("Failed to create swapchain");
                return false;
            }
            if (!CreatePresentationSync()) {
                LOG_ERROR("Failed to create swapchain synchronization");
                return false;
            }

            LOG_INFO("Swapchain created: {}x{}", config_.width, config_.height);
            return true;
        }

        /**
         * @brief Recreates the swapchain with new dimensions.
         * 
         * @param new_width New width.
         * @param new_height New height.
         * @return true if recreation succeeds.
         */
        bool Recreate(uint32_t new_width, uint32_t new_height) {
            // Wait for all in-flight frames to complete before recreating swapchain
            vkDeviceWaitIdle(logical_device_);
            DestroyPresentationSync();

            // Clean up existing swapchain resources
            CleanupSwapchainOnly();
            
            config_.width = new_width;
            config_.height = new_height;

            if (!CreateSwapchain()) {
                return false;
            }
            if (!CreatePresentationSync()) {
                return false;
            }

            LOG_INFO("Swapchain recreated: {}x{}", new_width, new_height);
            return true;
        }

        /**
         * @brief Acquires next image.
         * 
         * @param image_index Output image index.
         * @param signal_semaphore Semaphore to signal when image is acquired (can
         * be nullptr).
         * @return true if acquisition succeeds.
         */
        bool AcquireNextImage(uint32_t& image_index,
                              VkSemaphore* out_acquire_semaphore,
                              VkSemaphore* out_render_finished_semaphore) {
            if (!swapchain_) {
                LOG_ERROR("AcquireNextImage: swapchain is null");
                return false;
            }
            if (!out_acquire_semaphore || !out_render_finished_semaphore ||
                presentation_sync_.empty()) {
                return false;
            }
            PresentationSync& acquire_sync =
                presentation_sync_[next_presentation_sync_];
            next_presentation_sync_ =
                (next_presentation_sync_ + 1) % presentation_sync_.size();

            VkResult result = vkAcquireNextImageKHR(
                logical_device_, swapchain_, UINT64_MAX,
                acquire_sync.acquire_semaphore, VK_NULL_HANDLE, &image_index);

            // LOG_DEBUG("AcquireNextImage: result={}, image_index={},
            // swapchain_images_size={}",
            //              static_cast<int>(result), image_index,
            //              swapchain_images_.size());

            if (result == VK_ERROR_OUT_OF_DATE_KHR) {
                LOG_WARN("Swapchain out of date during acquire");
                return false;
            } else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
                LOG_ERROR("Failed to acquire swapchain image: {}",
                          static_cast<int>(result));
                return false;
            }

            if (image_index >= presentation_sync_.size()) {
                LOG_ERROR("Acquired swapchain image index {} exceeds sync "
                          "object count {}",
                          image_index, presentation_sync_.size());
                return false;
            }
            *out_acquire_semaphore = acquire_sync.acquire_semaphore;
            // Presentation waits may outlive the submitting frame slot. Key
            // render-finished semaphores by swapchain image so a semaphore is
            // reused only after that image has been acquired again.
            *out_render_finished_semaphore =
                presentation_sync_[image_index].render_finished_semaphore;
            return true;
        }

        /**
         * @brief Presents an image.
         * 
         * @param image_index Image index to present.
         * @param wait_semaphore Semaphore to wait on before presenting.
         * @return true if presentation succeeds.
         */
        bool Present(uint32_t image_index, VkSemaphore wait_semaphore) {
            VkPresentInfoKHR present_info{};
            present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            present_info.swapchainCount = 1;
            present_info.pSwapchains = &swapchain_;
            present_info.pImageIndices = &image_index;
            
            // Wait for render to finish before presenting (if semaphore provided)
            if (wait_semaphore != VK_NULL_HANDLE) {
                present_info.waitSemaphoreCount = 1;
                present_info.pWaitSemaphores = &wait_semaphore;
            }

            VkResult result = vkQueuePresentKHR(present_queue_, &present_info);

            if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
                LOG_WARN("Swapchain out of date or suboptimal during present");
                return false;
            } else if (result != VK_SUCCESS) {
                LOG_ERROR("Failed to present image: {}", static_cast<int>(result));
                return false;
            }

            return true;
        }

        bool CreatePresentationSync() {
            const uint32_t count = std::max(1u, swapchain_image_count_);
            presentation_sync_.resize(count);
            VkSemaphoreCreateInfo create_info{};
            create_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            for (PresentationSync& sync : presentation_sync_) {
                if (vkCreateSemaphore(logical_device_, &create_info, nullptr,
                                      &sync.acquire_semaphore) != VK_SUCCESS ||
                    vkCreateSemaphore(logical_device_, &create_info, nullptr,
                                      &sync.render_finished_semaphore) !=
                        VK_SUCCESS) {
                    return false;
                }
            }
            next_presentation_sync_ = 0;
            return true;
        }

        void DestroyPresentationSync() {
            for (PresentationSync& sync : presentation_sync_) {
                if (sync.acquire_semaphore != VK_NULL_HANDLE) {
                    vkDestroySemaphore(logical_device_, sync.acquire_semaphore,
                                       nullptr);
                }
                if (sync.render_finished_semaphore != VK_NULL_HANDLE) {
                    vkDestroySemaphore(logical_device_,
                                       sync.render_finished_semaphore, nullptr);
                }
            }
            presentation_sync_.clear();
            next_presentation_sync_ = 0;
        }

        /**
         * @brief Gets image count.
         * 
         * @return uint32_t Number of images.
         */
        uint32_t GetImageCount() const {
            return swapchain_image_count_;
        }

        /**
         * @brief Gets width.
         * 
         * @return uint32_t Current width.
         */
        uint32_t GetWidth() const {
            return config_.width;
        }

        /**
         * @brief Gets height.
         * 
         * @return uint32_t Current height.
         */
        uint32_t GetHeight() const {
            return config_.height;
        }

        void* NativeImage(uint32_t image_index) const {
            if (image_index >= swapchain_images_.size()) {
                LOG_ERROR("NativeImage: image_index {} out of range (size={})",
                             image_index, swapchain_images_.size());
                return nullptr;
            }
            VkImage image = swapchain_images_[image_index];
            return image;
        }

        void* NativeImageView(uint32_t image_index) const {
            if (image_index >= image_views_.size()) {
                return nullptr;
            }
            return image_views_[image_index];
        }

        RHITextureState GetImageState(uint32_t image_index) const {
            if (image_index >= image_states_.size()) {
                return RHITextureState::Undefined;
            }
            return image_states_[image_index];
        }

        void SetImageState(uint32_t image_index, RHITextureState state) {
            if (image_index < image_states_.size()) {
                image_states_[image_index] = state;
            }
        }

        void* NativeDepthImage() const {
            return depth_image_;
        }
        void* NativeDepthImageView() const {
            return depth_image_view_;
        }
        RHIFormat GetColorFormat() const {
            return color_format_;
        }

        bool CaptureImage(uint32_t image_index, RHISwapchainCapture* out_capture) {
            if (!out_capture) {
                LOG_ERROR("CaptureImage: output capture is null");
                return false;
            }
            if (!capture_supported_) {
                LOG_ERROR("CaptureImage: swapchain was not created with transfer "
                    "source usage");
                return false;
            }
            if (image_index >= swapchain_images_.size()) {
                LOG_ERROR("CaptureImage: image_index {} out of range (size={})",
                          image_index, swapchain_images_.size());
                return false;
            }

            const uint32_t width = std::max(1u, config_.width);
            const uint32_t height = std::max(1u, config_.height);
            const VkDeviceSize byte_size = static_cast<VkDeviceSize>(width) *
                static_cast<VkDeviceSize>(height) * 4;

            VmaAllocator allocator = vulkan_device_->NativeVmaAllocator();
            VkBuffer staging_buffer = VK_NULL_HANDLE;
            VmaAllocation staging_allocation = VK_NULL_HANDLE;

            VkBufferCreateInfo buffer_info{};
            buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
            buffer_info.size = byte_size;
            buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

            VmaAllocationCreateInfo alloc_info{};
            alloc_info.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
            alloc_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;

            if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
                                &staging_buffer, &staging_allocation,
                                nullptr) != VK_SUCCESS) {
                LOG_ERROR("CaptureImage: failed to create staging buffer");
                return false;
            }

            VkCommandBuffer command_buffer = VK_NULL_HANDLE;
            VkCommandBufferAllocateInfo cmd_alloc_info{};
            cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            cmd_alloc_info.commandPool =
                static_cast<VkCommandPool>(vulkan_device_->NativeCommandPool());
            cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            cmd_alloc_info.commandBufferCount = 1;

            bool ok = true;
            if (vkAllocateCommandBuffers(logical_device_, &cmd_alloc_info,
                                         &command_buffer) != VK_SUCCESS) {
                LOG_ERROR("CaptureImage: failed to allocate command buffer");
                ok = false;
            }

            if (ok) {
                VkCommandBufferBeginInfo begin_info{};
                begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
                begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
                if (vkBeginCommandBuffer(command_buffer, &begin_info) !=
                    VK_SUCCESS) {
                    LOG_ERROR("CaptureImage: failed to begin command buffer");
                    ok = false;
                }
            }

            VkImage image = swapchain_images_[image_index];
            if (ok) {
                VkImageMemoryBarrier to_transfer{};
                to_transfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
                to_transfer.srcAccessMask = 0;
                to_transfer.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                to_transfer.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
                to_transfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                to_transfer.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                to_transfer.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                to_transfer.image = image;
                to_transfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                to_transfer.subresourceRange.baseMipLevel = 0;
                to_transfer.subresourceRange.levelCount = 1;
                to_transfer.subresourceRange.baseArrayLayer = 0;
                to_transfer.subresourceRange.layerCount = 1;

                vkCmdPipelineBarrier(command_buffer,
                    VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                     VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr,
                                     0, nullptr, 1, &to_transfer);

                VkBufferImageCopy region{};
                region.bufferOffset = 0;
                region.bufferRowLength = 0;
                region.bufferImageHeight = 0;
                region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                region.imageSubresource.mipLevel = 0;
                region.imageSubresource.baseArrayLayer = 0;
                region.imageSubresource.layerCount = 1;
                region.imageOffset = {0, 0, 0};
                region.imageExtent = {width, height, 1};

                vkCmdCopyImageToBuffer(command_buffer, image,
                                       VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                       staging_buffer, 1, &region);

                VkImageMemoryBarrier to_present = to_transfer;
                to_present.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
                to_present.dstAccessMask = 0;
                to_present.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                to_present.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

                vkCmdPipelineBarrier(command_buffer, VK_PIPELINE_STAGE_TRANSFER_BIT,
                                     VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0,
                                     nullptr, 0, nullptr, 1, &to_present);

                if (vkEndCommandBuffer(command_buffer) != VK_SUCCESS) {
                    LOG_ERROR("CaptureImage: failed to end command buffer");
                    ok = false;
                }
            }

            if (ok) {
                VkSubmitInfo submit_info{};
                submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
                submit_info.commandBufferCount = 1;
                submit_info.pCommandBuffers = &command_buffer;
                if (vkQueueSubmit(present_queue_, 1, &submit_info,
                                  VK_NULL_HANDLE) != VK_SUCCESS) {
                    LOG_ERROR("CaptureImage: failed to submit readback copy");
                    ok = false;
                } else if (vkQueueWaitIdle(present_queue_) != VK_SUCCESS) {
                    LOG_ERROR("CaptureImage: readback queue did not become idle");
                    ok = false;
                }
            }

            if (ok) {
                vmaInvalidateAllocation(allocator, staging_allocation, 0,
                                        byte_size);
                void* mapped = nullptr;
                if (vmaMapMemory(allocator, staging_allocation, &mapped) !=
                    VK_SUCCESS) {
                    LOG_ERROR("CaptureImage: failed to map staging buffer");
                    ok = false;
                } else {
                    const auto* src = static_cast<const uint8_t*>(mapped);
                    out_capture->width = width;
                    out_capture->height = height;
                    out_capture->rgba8.resize(static_cast<size_t>(byte_size));

                    const bool bgra =
                        swapchain_format_ == VK_FORMAT_B8G8R8A8_SRGB ||
                        swapchain_format_ == VK_FORMAT_B8G8R8A8_UNORM;
                    for (uint32_t y = 0; y < height; ++y) {
                        for (uint32_t x = 0; x < width; ++x) {
                            const size_t offset =
                                (static_cast<size_t>(y) * width + x) * 4;
                            if (bgra) {
                                out_capture->rgba8[offset + 0] = src[offset + 2];
                                out_capture->rgba8[offset + 1] = src[offset + 1];
                                out_capture->rgba8[offset + 2] = src[offset + 0];
                                out_capture->rgba8[offset + 3] = src[offset + 3];
                            } else {
                                out_capture->rgba8[offset + 0] = src[offset + 0];
                                out_capture->rgba8[offset + 1] = src[offset + 1];
                                out_capture->rgba8[offset + 2] = src[offset + 2];
                                out_capture->rgba8[offset + 3] = src[offset + 3];
                            }
                        }
                    }
                    vmaUnmapMemory(allocator, staging_allocation);
                }
            }

            if (command_buffer != VK_NULL_HANDLE) {
                vkFreeCommandBuffers(logical_device_, cmd_alloc_info.commandPool, 1,
                                     &command_buffer);
            }
            vmaDestroyBuffer(allocator, staging_buffer, staging_allocation);
            return ok;
        }

    private:
        /**
         * @brief Creates the surface from window.
         * 
         * @return true if surface creation succeeds.
         */
        bool CreateSurface() {
#ifdef LEISURE_PLATFORM_DESKTOP
            if (!native_surface_.handle) {
                LOG_ERROR("Vulkan swapchain requires a valid native surface");
                return false;
            }
            VkResult result = VK_ERROR_EXTENSION_NOT_PRESENT;
            if (native_surface_.type == RHINativeSurfaceType::GLFW) {
                GLFWwindow* glfw_window =
                    static_cast<GLFWwindow*>(native_surface_.handle);
                result = glfwCreateWindowSurface(instance_, glfw_window,
                                                 nullptr, &surface_);
#ifdef __APPLE__
            } else if (native_surface_.type ==
                       RHINativeSurfaceType::MacOSMetalLayer) {
                VkMetalSurfaceCreateInfoEXT create_info{};
                create_info.sType =
                    VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT;
                create_info.pLayer = native_surface_.handle;
                const auto create_metal_surface =
                    reinterpret_cast<PFN_vkCreateMetalSurfaceEXT>(
                        vkGetInstanceProcAddr(instance_,
                                              "vkCreateMetalSurfaceEXT"));
                if (create_metal_surface) {
                    result = create_metal_surface(instance_, &create_info,
                                                  nullptr, &surface_);
                }
#endif
            }
            if (result != VK_SUCCESS) {
                LOG_ERROR("Failed to create window surface");
                return false;
            }
#elif defined(LEISURE_PLATFORM_ANDROID)
            LOG_ERROR("Android platform not yet implemented");
            return false;
#else
            #error "Unsupported platform for Vulkan surface creation"
#endif

            LOG_DEBUG("Surface created successfully");
            return true;
        }

        /**
         * @brief Creates the swapchain.
         * 
         * @return true if swapchain creation succeeds.
         */
        bool CreateSwapchain() {
            // Query surface capabilities
            VkSurfaceCapabilitiesKHR capabilities;
            if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
                    physical_device_, surface_, &capabilities) != VK_SUCCESS) {
                LOG_ERROR("Failed to query surface capabilities");
                return false;
            }

            // Choose surface format
            const std::optional<VkSurfaceFormatKHR> surface_format =
                ChooseSwapSurfaceFormat();
            if (!surface_format) {
                LOG_ERROR("Vulkan surface exposes no supported sRGB format");
                return false;
            }
            swapchain_format_ = surface_format->format;
            if (!FromVulkanFormat(surface_format->format, &color_format_)) {
                LOG_ERROR("Unsupported Vulkan swapchain format: {}",
                          static_cast<uint32_t>(surface_format->format));
                return false;
            }
            
            // Choose present mode
            VkPresentModeKHR present_mode = ChooseSwapPresentMode();
            
            // Choose extent
            VkExtent2D extent = ChooseSwapExtent(capabilities);

            // Determine image count
            uint32_t image_count = vulkan_detail::SelectImageCount(
                config_.max_frames_in_flight, capabilities.minImageCount,
                capabilities.maxImageCount);

            // Create swapchain
            VkSwapchainCreateInfoKHR create_info{};
            create_info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
            create_info.surface = surface_;
            create_info.minImageCount = image_count;
            create_info.imageFormat = surface_format->format;
            create_info.imageColorSpace = surface_format->colorSpace;
            create_info.imageExtent = extent;
            create_info.imageArrayLayers = 1;
            create_info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
            capture_supported_ = (capabilities.supportedUsageFlags &
                 VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
            if (capture_supported_) {
                create_info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            } else {
                LOG_WARN("Swapchain capture is disabled: surface does not support "
                    "TRANSFER_SRC usage");
            }
            create_info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            create_info.preTransform = capabilities.currentTransform;
            create_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
            if (config_.transparent) {
                if ((capabilities.supportedCompositeAlpha &
                     VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR) != 0) {
                    create_info.compositeAlpha =
                        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
                } else {
                    LOG_WARN("Vulkan surface exposes no alpha composite mode; "
                             "transparent presentation will be opaque");
                }
            }
            create_info.presentMode = present_mode;
            create_info.clipped = VK_TRUE;
            create_info.oldSwapchain = VK_NULL_HANDLE;

            if (vkCreateSwapchainKHR(logical_device_, &create_info, nullptr,
                                     &swapchain_) != VK_SUCCESS) {
                LOG_ERROR("Failed to create swapchain");
                return false;
            }

            // Get swapchain images
            vkGetSwapchainImagesKHR(logical_device_, swapchain_, &image_count,
                                    nullptr);
            swapchain_images_.resize(image_count);
            vkGetSwapchainImagesKHR(logical_device_, swapchain_, &image_count,
                                    swapchain_images_.data());
            swapchain_image_count_ = image_count;
            image_states_.assign(image_count, RHITextureState::Undefined);
            LOG_INFO("swapchain_image_count_: {}", swapchain_image_count_);

            // Create image views
            image_views_.resize(image_count);
            for (uint32_t i = 0; i < image_count; ++i) {
                image_views_[i] =
                    CreateImageView(swapchain_images_[i], surface_format->format,
                                    VK_IMAGE_ASPECT_COLOR_BIT);
                if (image_views_[i] == VK_NULL_HANDLE) {
                    LOG_ERROR("Failed to create image view {}", i);
                    return false;
                }
            }

            // Create depth buffer
            if (!CreateDepthBuffer(extent.width, extent.height)) {
                LOG_ERROR("Failed to create depth buffer");
                return false;
            }

            config_.width = extent.width;
            config_.height = extent.height;

            LOG_INFO("Swapchain created with {} images", image_count);
            return true;
        }

        /**
         * @brief Chooses swap surface format.
         * 
         * @return VkSurfaceFormatKHR Chosen format.
         */
        std::optional<VkSurfaceFormatKHR> ChooseSwapSurfaceFormat() {
            uint32_t format_count;
            vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_,
                                                 &format_count, nullptr);
            
            std::vector<VkSurfaceFormatKHR> formats(format_count);
            vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_,
                                                 &format_count, formats.data());

            return vulkan_detail::SelectSrgbSurfaceFormat(formats);
        }

        /**
         * @brief Chooses swap present mode.
         * 
         * @return VkPresentModeKHR Chosen present mode.
         */
        VkPresentModeKHR ChooseSwapPresentMode() {
            uint32_t present_mode_count;
            vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_,
                                                      &present_mode_count, nullptr);
            
            std::vector<VkPresentModeKHR> present_modes(present_mode_count);
            vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_,
                                                      &present_mode_count,
                                                      present_modes.data());

            return vulkan_detail::SelectPresentMode(
                config_.presentation_policy,
                                                     present_modes);
        }

        /**
         * @brief Chooses swap extent.
         * 
         * @param capabilities Surface capabilities.
         * @return VkExtent2D Chosen extent.
         */
        VkExtent2D ChooseSwapExtent(const VkSurfaceCapabilitiesKHR& capabilities) {
            if (capabilities.currentExtent.width != UINT32_MAX) {
                return capabilities.currentExtent;
            }

            VkExtent2D actual_extent = {
                std::clamp(config_.width, capabilities.minImageExtent.width,
                           capabilities.maxImageExtent.width),
                std::clamp(config_.height, capabilities.minImageExtent.height,
                           capabilities.maxImageExtent.height)};

            return actual_extent;
        }

        /**
         * @brief Creates an image view.
         * 
         * @param image Image to create view for.
         * @param format Image format.
         * @param aspect_mask Aspect mask for the image view.
         * @return VkImageView Created image view.
         */
        VkImageView CreateImageView(
            VkImage image, VkFormat format,
            VkImageAspectFlags aspect_mask = VK_IMAGE_ASPECT_COLOR_BIT) {
            VkImageViewCreateInfo create_info{};
            create_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
            create_info.image = image;
            create_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
            create_info.format = format;
            create_info.components.r = VK_COMPONENT_SWIZZLE_IDENTITY;
            create_info.components.g = VK_COMPONENT_SWIZZLE_IDENTITY;
            create_info.components.b = VK_COMPONENT_SWIZZLE_IDENTITY;
            create_info.components.a = VK_COMPONENT_SWIZZLE_IDENTITY;
            create_info.subresourceRange.aspectMask = aspect_mask;
            create_info.subresourceRange.baseMipLevel = 0;
            create_info.subresourceRange.levelCount = 1;
            create_info.subresourceRange.baseArrayLayer = 0;
            create_info.subresourceRange.layerCount = 1;

            VkImageView image_view;
            if (vkCreateImageView(logical_device_, &create_info, nullptr,
                                  &image_view) != VK_SUCCESS) {
                return VK_NULL_HANDLE;
            }

            return image_view;
        }

        /**
         * @brief Creates the depth buffer image and image view.
         */
        bool CreateDepthBuffer(uint32_t width, uint32_t height) {
            // Find a suitable depth format
            VkFormat depth_format = VK_FORMAT_D32_SFLOAT;
            VkFormatProperties props;
            vkGetPhysicalDeviceFormatProperties(physical_device_, depth_format,
                                                &props);
            if (!(props.optimalTilingFeatures &
                  VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) {
                // Fallback to D24S8
                depth_format = VK_FORMAT_D24_UNORM_S8_UINT;
                vkGetPhysicalDeviceFormatProperties(physical_device_, depth_format,
                                                    &props);
                if (!(props.optimalTilingFeatures &
                      VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) {
                    LOG_ERROR("No suitable depth format found");
                    return false;
                }
            }

            VkImageCreateInfo image_info{};
            image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
            image_info.imageType = VK_IMAGE_TYPE_2D;
            image_info.format = depth_format;
            image_info.extent.width = width;
            image_info.extent.height = height;
            image_info.extent.depth = 1;
            image_info.mipLevels = 1;
            image_info.arrayLayers = 1;
            image_info.samples = VK_SAMPLE_COUNT_1_BIT;
            image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
            image_info.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
            image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

            VmaAllocationCreateInfo alloc_info{};
            alloc_info.usage = VMA_MEMORY_USAGE_GPU_ONLY;

            VmaAllocator vma_allocator = vulkan_device_->NativeVmaAllocator();
            if (vmaCreateImage(vma_allocator, &image_info, &alloc_info,
                               &depth_image_, &depth_allocation_,
                               nullptr) != VK_SUCCESS) {
                LOG_ERROR("Failed to create depth image");
                return false;
            }

            depth_image_view_ = CreateImageView(depth_image_, depth_format,
                                                VK_IMAGE_ASPECT_DEPTH_BIT);
            if (depth_image_view_ == VK_NULL_HANDLE) {
                LOG_ERROR("Failed to create depth image view");
                return false;
            }

            depth_format_ = depth_format;
            LOG_INFO("Depth buffer created: {}x{}", width, height);
            return true;
        }

        /**
         * @brief Cleans up all resources.
         */
        void Cleanup() {
            CleanupSwapchainOnly();

            DestroyPresentationSync();

            if (surface_ != VK_NULL_HANDLE) {
                vkDestroySurfaceKHR(instance_, surface_, nullptr);
                surface_ = VK_NULL_HANDLE;
            }
        }

        /**
         * @brief Cleans up only swapchain-related resources.
         */
        void CleanupSwapchainOnly() {
            // Destroy depth resources
            if (depth_image_view_ != VK_NULL_HANDLE) {
                vkDestroyImageView(logical_device_, depth_image_view_, nullptr);
                depth_image_view_ = VK_NULL_HANDLE;
            }
            if (depth_image_ != VK_NULL_HANDLE) {
                vmaDestroyImage(vulkan_device_->NativeVmaAllocator(), depth_image_,
                                depth_allocation_);
                depth_image_ = VK_NULL_HANDLE;
                depth_allocation_ = VK_NULL_HANDLE;
            }

            // Destroy image views
            for (auto& image_view : image_views_) {
                if (image_view != VK_NULL_HANDLE) {
                    vkDestroyImageView(logical_device_, image_view, nullptr);
                    image_view = VK_NULL_HANDLE;
                }
            }
            image_views_.clear();

            swapchain_images_.clear();
            image_states_.clear();
            
            if (swapchain_ != VK_NULL_HANDLE) {
                vkDestroySwapchainKHR(logical_device_, swapchain_, nullptr);
                swapchain_ = VK_NULL_HANDLE;
            }
        }

        // Configuration
        SwapchainConfig config_;
        
        // Dependencies (obtained from RHIDevice)
        VulkanRHIDevice* vulkan_device_ = nullptr;
        RHINativeSurface native_surface_;
        
        // Vulkan handles (would be obtained from RHIDevice)
        VkInstance instance_ = VK_NULL_HANDLE;
        VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkQueue present_queue_ = VK_NULL_HANDLE;

        std::vector<PresentationSync> presentation_sync_;
        size_t next_presentation_sync_ = 0;
        
        // Surface and Swapchain
        VkSurfaceKHR surface_ = VK_NULL_HANDLE;
        VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
        std::vector<VkImage> swapchain_images_;
        std::vector<VkImageView> image_views_;
        std::vector<RHITextureState> image_states_;
        uint32_t swapchain_image_count_ = 0;
        VkFormat swapchain_format_ = VK_FORMAT_B8G8R8A8_SRGB;
        bool capture_supported_ = false;

        // Depth buffer
        VkImage depth_image_ = VK_NULL_HANDLE;
        VkImageView depth_image_view_ = VK_NULL_HANDLE;
        VmaAllocation depth_allocation_ = VK_NULL_HANDLE;
        VkFormat depth_format_ = VK_FORMAT_D32_SFLOAT;
        RHIFormat color_format_ = RHIFormat::B8G8R8A8_SRGB;
    };

    VulkanRHISwapchain::VulkanRHISwapchain() : impl_(std::make_unique<Impl>()) {
    }

    VulkanRHISwapchain::~VulkanRHISwapchain() = default;

    bool VulkanRHISwapchain::Initialize(IRHIDevice* device,
                                        const RHINativeSurface& surface,
                                        const SwapchainConfig& config) {
        return impl_->Initialize(device, surface, config);
    }

    bool VulkanRHISwapchain::Recreate(uint32_t new_width, uint32_t new_height) {
        return impl_->Recreate(new_width, new_height);
    }

    bool VulkanRHISwapchain::AcquireNextImage(RHIAcquiredImage* out_image) {
        if (!out_image) {
            return false;
        }
        uint32_t image_index = 0;
        VkSemaphore acquire_semaphore = VK_NULL_HANDLE;
        VkSemaphore render_finished_semaphore = VK_NULL_HANDLE;
        if (!impl_->AcquireNextImage(image_index, &acquire_semaphore,
                                     &render_finished_semaphore)) {
            return false;
        }
        out_image->image_index = image_index;
        out_image->present_token = std::make_unique<VulkanRHIPresentToken>(
            this, image_index, acquire_semaphore, render_finished_semaphore);
        return true;
    }

    bool VulkanRHISwapchain::Present(RHIAcquiredImage&& image) {
        auto* token =
            dynamic_cast<VulkanRHIPresentToken*>(image.present_token.get());
        if (!token || token->owner_ != this ||
            token->image_index_ != image.image_index || !token->submitted_) {
            LOG_ERROR("Cannot present an invalid or unsubmitted Vulkan image");
            return false;
        }
        const bool presented = impl_->Present(
            image.image_index, token->render_finished_semaphore_);
        image.present_token.reset();
        return presented;
    }

    bool VulkanRHISwapchain::IsValid() const {
        return impl_ && impl_->GetImageCount() > 0;
    }

    void* VulkanRHISwapchain::NativeImage(uint32_t image_index) const {
        return impl_->NativeImage(image_index);
    }

    void* VulkanRHISwapchain::NativeImageView(uint32_t image_index) const {
        return impl_->NativeImageView(image_index);
    }

    RHITextureState VulkanRHISwapchain::GetImageState(
        uint32_t image_index) const {
        return impl_->GetImageState(image_index);
    }

    void VulkanRHISwapchain::SetImageState(
        uint32_t image_index, RHITextureState state) {
        impl_->SetImageState(image_index, state);
    }

    bool VulkanRHISwapchain::CaptureImage(uint32_t image_index,
                                          RHISwapchainCapture* out_capture) {
        return impl_->CaptureImage(image_index, out_capture);
    }

    uint32_t VulkanRHISwapchain::GetImageCount() const {
        return impl_->GetImageCount();
    }

    uint32_t VulkanRHISwapchain::GetWidth() const {
        return impl_->GetWidth();
    }

    uint32_t VulkanRHISwapchain::GetHeight() const {
        return impl_->GetHeight();
    }

    void* VulkanRHISwapchain::NativeDepthImage() const {
        return impl_->NativeDepthImage();
    }

    void* VulkanRHISwapchain::NativeDepthImageView() const {
        return impl_->NativeDepthImageView();
    }

    RHIFormat VulkanRHISwapchain::GetColorFormat() const {
        return impl_->GetColorFormat();
    }
} // namespace leisure
