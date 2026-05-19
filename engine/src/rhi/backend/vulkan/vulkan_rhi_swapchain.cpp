#include "vulkan_rhi_swapchain.h"
#include "vulkan_rhi_device.h"
#include "leisure/core/window.h"
#include <spdlog/spdlog.h>
#include <vulkan/vulkan.h>

#ifdef LEISURE_PLATFORM_DESKTOP
    #include <GLFW/glfw3.h>
#endif

namespace leisure {
    /**
     * @brief Implementation class that hides Vulkan swapchain details.
     */
    class VulkanRHISwapchain::Impl {
    public:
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
         * @param window Window instance providing the surface.
         * @param config Swapchain configuration parameters.
         * @return true if initialization succeeds.
         */
        bool Initialize(IRHIDevice* device, IWindow* window, const SwapchainConfig& config) {
            vulkan_device_ = static_cast<VulkanRHIDevice*>(device);
            window_ = window;
            config_ = config;

            // Get native Vulkan handles from RHIDevice
            instance_ = static_cast<VkInstance>(vulkan_device_->GetNativeInstance());
            physical_device_ = static_cast<VkPhysicalDevice>(vulkan_device_->GetNativePhysicalDevice());
            logical_device_ = static_cast<VkDevice>(vulkan_device_->GetNativeDevice());
            present_queue_ = static_cast<VkQueue>(vulkan_device_->GetNativeGraphicsQueue());
            command_pool_ = static_cast<VkCommandPool>(vulkan_device_->GetNativeCommandPool());

            if (!CreateSurface()) {
                SPDLOG_ERROR("Failed to create surface");
                return false;
            }

            if (!CreateSwapchain()) {
                SPDLOG_ERROR("Failed to create swapchain");
                return false;
            }

            if (!CreateSyncObjects()) {
                SPDLOG_ERROR("Failed to create synchronization objects");
                return false;
            }

            if (!CreateCommandBuffers()) {
                SPDLOG_ERROR("Failed to create command buffers");
                return false;
            }

            SPDLOG_INFO("Swapchain created: {}x{}", config_.width, config_.height);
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
            // This ensures no command buffers are in use when we destroy them
            vkDeviceWaitIdle(logical_device_);
            
            // Clean up existing swapchain resources including command buffers
            CleanupSwapchainOnly();
            
            // Clean up sync objects as their count might depend on image count
            for (size_t i = 0; i < swapchain_image_count_; ++i) {
                if (image_available_semaphores_[i] != VK_NULL_HANDLE) {
                    vkDestroySemaphore(logical_device_, image_available_semaphores_[i], nullptr);
                    image_available_semaphores_[i] = VK_NULL_HANDLE;
                }
                
                if (render_finished_semaphores_[i] != VK_NULL_HANDLE) {
                    vkDestroySemaphore(logical_device_, render_finished_semaphores_[i], nullptr);
                    render_finished_semaphores_[i] = VK_NULL_HANDLE;
                }
                
                if (in_flight_fences_[i] != VK_NULL_HANDLE) {
                    vkDestroyFence(logical_device_, in_flight_fences_[i], nullptr);
                    in_flight_fences_[i] = VK_NULL_HANDLE;
                }
            }
            image_available_semaphores_.clear();
            render_finished_semaphores_.clear();
            in_flight_fences_.clear();
            
            config_.width = new_width;
            config_.height = new_height;

            if (!CreateSwapchain()) {
                return false;
            }

            if (!CreateSyncObjects()) {
                return false;
            }

            if (!CreateCommandBuffers()) {
                return false;
            }

            SPDLOG_INFO("Swapchain recreated: {}x{}", new_width, new_height);
            return true;
        }

        /**
         * @brief Acquires next image.
         * 
         * @param image_index Output image index.
         * @return true if acquisition succeeds.
         */
        bool AcquireNextImage(uint32_t& image_index) {
            if (!swapchain_) {
                return false;
            }

            // Wait for the fence to ensure previous frame is complete
            vkWaitForFences(logical_device_, 1, &in_flight_fences_[current_frame_], VK_TRUE, UINT64_MAX);
            
            // Reset fence before using it
            vkResetFences(logical_device_, 1, &in_flight_fences_[current_frame_]);

            VkResult result = vkAcquireNextImageKHR(
                logical_device_,
                swapchain_,
                UINT64_MAX,
                image_available_semaphores_[current_frame_],
                VK_NULL_HANDLE,
                &image_index
            );

            if (result == VK_ERROR_OUT_OF_DATE_KHR) {
                SPDLOG_WARN("Swapchain out of date during acquire");
                return false;
            } else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
                SPDLOG_ERROR("Failed to acquire swapchain image: {}", static_cast<int>(result));
                return false;
            }

            return true;
        }

        /**
         * @brief Clears the acquired image with specified color.
         * 
         * @param image_index Image index to clear.
         * @param clear_color Clear color (RGBA), default is dark blue.
         * @return true if clearing succeeds.
         */
        bool Clear(uint32_t image_index, const float clear_color[4] = nullptr) {
            // Default clear color: dark blue
            float default_color[4] = {0.2f, 0.4f, 0.6f, 1.0f};
            const float* color = clear_color ? clear_color : default_color;

            // Reset command buffer before recording (use current frame index, not image index)
            vkResetCommandBuffer(command_buffers_[current_frame_], 0);

            if (!RecordClearCommand(current_frame_, color)) {
                SPDLOG_ERROR("Failed to record clear command");
                return false;
            }

            // Submit the command buffer
            VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
            
            VkSubmitInfo submit_info{};
            submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
            submit_info.waitSemaphoreCount = 1;
            submit_info.pWaitSemaphores = &image_available_semaphores_[current_frame_];
            submit_info.pWaitDstStageMask = &wait_stage;
            submit_info.commandBufferCount = 1;
            submit_info.pCommandBuffers = &command_buffers_[current_frame_];
            submit_info.signalSemaphoreCount = 1;
            submit_info.pSignalSemaphores = &render_finished_semaphores_[current_frame_];

            if (vkQueueSubmit(present_queue_, 1, &submit_info, in_flight_fences_[current_frame_]) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to submit command buffer");
                return false;
            }

            return true;
        }

        /**
         * @brief Presents an image.
         * 
         * @param image_index Image index to present.
         * @return true if presentation succeeds.
         */
        bool Present(uint32_t image_index) {
            VkPresentInfoKHR present_info{};
            present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            present_info.swapchainCount = 1;
            present_info.pSwapchains = &swapchain_;
            present_info.pImageIndices = &image_index;
            
            // Wait for render to finish before presenting
            present_info.waitSemaphoreCount = 1;
            present_info.pWaitSemaphores = &render_finished_semaphores_[current_frame_];

            VkResult result = vkQueuePresentKHR(present_queue_, &present_info);

            // Move to next frame after present completes
            current_frame_ = (current_frame_ + 1) % swapchain_image_count_;

            if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
                SPDLOG_WARN("Swapchain out of date or suboptimal during present");
                return false;
            } else if (result != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to present image: {}", static_cast<int>(result));
                return false;
            }

            return true;
        }

        /**
         * @brief Gets image count.
         * 
         * @return uint32_t Number of images.
         */
        uint32_t GetImageCount() const {
            return static_cast<uint32_t>(swapchain_images_.size());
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

        /**
         * @brief Gets the native image handle for a specific image index.
         * 
         * @param image_index Index of the swapchain image.
         * @return void* Native image handle (VkImage for Vulkan).
         */
        void* GetNativeImage(uint32_t image_index) const {
            if (image_index >= swapchain_images_.size()) {
                return nullptr;
            }
            return swapchain_images_[image_index];
        }

        /**
         * @brief Gets the native image view handle for a specific image index.
         * 
         * @param image_index Index of the swapchain image.
         * @return void* Native image view handle (VkImageView for Vulkan).
         */
        void* GetNativeImageView(uint32_t image_index) const {
            if (image_index >= image_views_.size()) {
                return nullptr;
            }
            return image_views_[image_index];
        }

        /**
         * @brief Gets the image available semaphore for a specific frame.
         * 
         * @param image_index Index of the swapchain image/frame.
         * @return void* Native semaphore handle (VkSemaphore for Vulkan).
         */
        void* GetImageAvailableSemaphore(uint32_t image_index) const {
            if (image_index >= image_available_semaphores_.size()) {
                return nullptr;
            }
            return image_available_semaphores_[image_index];
        }

        /**
         * @brief Gets the render finished semaphore for a specific frame.
         * 
         * @param image_index Index of the swapchain image/frame.
         * @return void* Native semaphore handle (VkSemaphore for Vulkan).
         */
        void* GetRenderFinishedSemaphore(uint32_t image_index) const {
            if (image_index >= render_finished_semaphores_.size()) {
                return nullptr;
            }
            return render_finished_semaphores_[image_index];
        }

        /**
         * @brief Gets the in-flight fence for a specific frame.
         * 
         * @param image_index Index of the swapchain image/frame.
         * @return void* Native fence handle (VkFence for Vulkan).
         */
        void* GetInFlightFence(uint32_t image_index) const {
            if (image_index >= in_flight_fences_.size()) {
                return nullptr;
            }
            return in_flight_fences_[image_index];
        }

        /**
         * @brief Gets the current frame index for synchronization.
         * 
         * @return uint32_t Current frame index (0 to MAX_FRAMES_IN_FLIGHT-1).
         */
        uint32_t GetCurrentFrameIndex() const {
            return static_cast<uint32_t>(current_frame_);
        }

        /**
         * @brief Gets the native command buffer for a specific frame.
         * 
         * @param frame_index Frame index (0 to MAX_FRAMES_IN_FLIGHT-1).
         * @return void* Native VkCommandBuffer handle.
         */
        void* GetNativeCommandBuffer(uint32_t frame_index) const {
            if (frame_index >= command_buffers_.size()) {
                return nullptr;
            }
            return command_buffers_[frame_index];
        }

    private:
        /**
         * @brief Creates the surface from window.
         * 
         * @return true if surface creation succeeds.
         */
        bool CreateSurface() {
            // Get native handles from device and window
            instance_ = static_cast<VkInstance>(vulkan_device_->GetNativeInstance());
            
#ifdef LEISURE_PLATFORM_DESKTOP
            // Desktop platforms: use GLFW to create surface
            GLFWwindow* glfw_window = static_cast<GLFWwindow*>(window_->GetNativeWindow());
            
            if (glfwCreateWindowSurface(instance_, glfw_window, nullptr, &surface_) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create window surface");
                return false;
            }
#elif defined(LEISURE_PLATFORM_ANDROID)
            // Android platform: use ANativeWindow to create surface
            // TODO: Implement Android surface creation
            // ANativeWindow* android_window = static_cast<ANativeWindow*>(window_->GetNativeWindow());
            // VkAndroidSurfaceCreateInfoKHR create_info{};
            // create_info.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
            // create_info.window = android_window;
            // if (vkCreateAndroidSurfaceKHR(instance_, &create_info, nullptr, &surface_) != VK_SUCCESS) {
            //     return false;
            // }
            SPDLOG_ERROR("Android platform not yet implemented");
            return false;
#else
            #error "Unsupported platform for Vulkan surface creation"
#endif

            SPDLOG_DEBUG("Surface created successfully");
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
            if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device_, surface_, &capabilities) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to query surface capabilities");
                return false;
            }

            // Choose surface format
            VkSurfaceFormatKHR surface_format = ChooseSurfaceFormat();
            
            // Choose present mode
            VkPresentModeKHR present_mode = ChoosePresentMode();

            // Determine swapchain extent
            VkExtent2D extent = ChooseSwapExtent(capabilities);

            // Determine image count
            uint32_t image_count = capabilities.minImageCount + 1;
            if (capabilities.maxImageCount > 0 && image_count > capabilities.maxImageCount) {
                image_count = capabilities.maxImageCount;
            }

            // Create swapchain
            VkSwapchainCreateInfoKHR swapchain_create_info{};
            swapchain_create_info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
            swapchain_create_info.surface = surface_;
            swapchain_create_info.minImageCount = image_count;
            swapchain_create_info.imageFormat = surface_format.format;
            swapchain_create_info.imageColorSpace = surface_format.colorSpace;
            swapchain_create_info.imageExtent = extent;
            swapchain_create_info.imageArrayLayers = 1;
            swapchain_create_info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
            swapchain_create_info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            swapchain_create_info.preTransform = capabilities.currentTransform;
            swapchain_create_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
            swapchain_create_info.presentMode = present_mode;
            swapchain_create_info.clipped = VK_TRUE;
            swapchain_create_info.oldSwapchain = VK_NULL_HANDLE;

            if (vkCreateSwapchainKHR(logical_device_, &swapchain_create_info, nullptr, &swapchain_) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create swapchain");
                return false;
            }

            // Get swapchain images
            if (vkGetSwapchainImagesKHR(logical_device_, swapchain_, &image_count, nullptr) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to get swapchain image count");
                return false;
            }

            swapchain_images_.resize(image_count);
            if (vkGetSwapchainImagesKHR(logical_device_, swapchain_, &image_count, swapchain_images_.data()) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to get swapchain images");
                return false;
            }

            swapchain_image_count_ = image_count;
            config_.width = extent.width;
            config_.height = extent.height;

            // Create image views for each swapchain image
            if (!CreateImageViews(surface_format.format)) {
                SPDLOG_ERROR("Failed to create image views");
                return false;
            }

            SPDLOG_DEBUG("Swapchain created with {} images", image_count);
            return true;
        }

        /**
         * @brief Chooses the surface format.
         * 
         * @return VkSurfaceFormatKHR Selected surface format.
         */
        VkSurfaceFormatKHR ChooseSurfaceFormat() {
            uint32_t format_count;
            vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &format_count, nullptr);
            
            if (format_count == 0) {
                SPDLOG_ERROR("No surface formats available");
                return {VK_FORMAT_UNDEFINED, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
            }

            std::vector<VkSurfaceFormatKHR> formats(format_count);
            vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &format_count, formats.data());

            // Prefer SRGB format
            for (const auto& format : formats) {
                if (format.format == VK_FORMAT_B8G8R8A8_SRGB && 
                    format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                    return format;
                }
            }

            // Fallback to first available format
            return formats[0];
        }

        /**
         * @brief Chooses the present mode.
         * 
         * @return VkPresentModeKHR Selected present mode.
         */
        VkPresentModeKHR ChoosePresentMode() {
            uint32_t mode_count;
            vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_, &mode_count, nullptr);
            
            if (mode_count == 0) {
                SPDLOG_ERROR("No present modes available");
                return VK_PRESENT_MODE_FIFO_KHR;
            }

            std::vector<VkPresentModeKHR> modes(mode_count);
            vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_, &mode_count, modes.data());

            // Prefer MAILBOX for low latency without tearing
            for (const auto& mode : modes) {
                if (mode == VK_PRESENT_MODE_MAILBOX_KHR) {
                    return mode;
                }
            }

            // Fallback to FIFO (VSync)
            return VK_PRESENT_MODE_FIFO_KHR;
        }

        /**
         * @brief Chooses the swapchain extent.
         * 
         * @param capabilities Surface capabilities.
         * @return VkExtent2D Selected extent.
         */
        VkExtent2D ChooseSwapExtent(const VkSurfaceCapabilitiesKHR& capabilities) {
            if (capabilities.currentExtent.width != UINT32_MAX) {
                return capabilities.currentExtent;
            }

            VkExtent2D actual_extent = {config_.width, config_.height};
            actual_extent.width = std::clamp(actual_extent.width, 
                                            capabilities.minImageExtent.width, 
                                            capabilities.maxImageExtent.width);
            actual_extent.height = std::clamp(actual_extent.height, 
                                             capabilities.minImageExtent.height, 
                                             capabilities.maxImageExtent.height);
            return actual_extent;
        }

        /**
         * @brief Creates image views for all swapchain images.
         * 
         * @param format Image format.
         * @return true if image view creation succeeds.
         */
        bool CreateImageViews(VkFormat format) {
            image_views_.resize(swapchain_image_count_);

            for (uint32_t i = 0; i < swapchain_image_count_; ++i) {
                VkImageViewCreateInfo view_info{};
                view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
                view_info.image = swapchain_images_[i];
                view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
                view_info.format = format;
                view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                view_info.subresourceRange.baseMipLevel = 0;
                view_info.subresourceRange.levelCount = 1;
                view_info.subresourceRange.baseArrayLayer = 0;
                view_info.subresourceRange.layerCount = 1;

                if (vkCreateImageView(logical_device_, &view_info, nullptr, &image_views_[i]) != VK_SUCCESS) {
                    SPDLOG_ERROR("Failed to create image view {}", i);
                    return false;
                }
            }

            SPDLOG_DEBUG("Created {} image views", swapchain_image_count_);
            return true;
        }

        /**
         * @brief Creates synchronization objects for frame management.
         * 
         * @return true if sync object creation succeeds.
         */
        bool CreateSyncObjects() {
            // Create semaphores for image acquisition and rendering completion
            VkSemaphoreCreateInfo semaphore_info{};
            semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

            VkFenceCreateInfo fence_info{};
            fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT; // Start signaled so first frame can proceed

            // Create per-frame sync objects (triple buffering)
            image_available_semaphores_.resize(swapchain_image_count_);
            render_finished_semaphores_.resize(swapchain_image_count_);
            in_flight_fences_.resize(swapchain_image_count_);

            for (size_t i = 0; i < swapchain_image_count_; ++i) {
                if (vkCreateSemaphore(logical_device_, &semaphore_info, nullptr, &image_available_semaphores_[i]) != VK_SUCCESS ||
                    vkCreateSemaphore(logical_device_, &semaphore_info, nullptr, &render_finished_semaphores_[i]) != VK_SUCCESS ||
                    vkCreateFence(logical_device_, &fence_info, nullptr, &in_flight_fences_[i]) != VK_SUCCESS) {
                    
                    SPDLOG_ERROR("Failed to create synchronization objects for frame {}", i);
                    return false;
                }
            }

            current_frame_ = 0;
            SPDLOG_DEBUG("Created {} sets of synchronization objects", swapchain_image_count_);
            return true;
        }

        /**
         * @brief Creates command buffers for each swapchain image.
         * 
         * @return true if command buffer creation succeeds.
         */
        bool CreateCommandBuffers() {
            command_buffers_.resize(swapchain_image_count_);

            VkCommandBufferAllocateInfo alloc_info{};
            alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
            alloc_info.commandPool = command_pool_;
            alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            alloc_info.commandBufferCount = static_cast<uint32_t>(command_buffers_.size());

            if (vkAllocateCommandBuffers(logical_device_, &alloc_info, command_buffers_.data()) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to allocate command buffers");
                return false;
            }

            SPDLOG_DEBUG("Allocated {} command buffers", command_buffers_.size());
            return true;
        }

        /**
         * @brief Records clear commands into a command buffer.
         * 
         * @param frame_index Frame index (for accessing correct command buffer and image view).
         * @param clear_color Clear color (RGBA).
         * @return true if recording succeeds.
         */
        bool RecordClearCommand(uint32_t frame_index, const float clear_color[4]) {
            VkCommandBufferBeginInfo begin_info{};
            begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;

            if (vkBeginCommandBuffer(command_buffers_[frame_index], &begin_info) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to begin command buffer");
                return false;
            }

            // Transition image layout from UNDEFINED to COLOR_ATTACHMENT_OPTIMAL
            VkImageMemoryBarrier barrier{};
            barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
            barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = swapchain_images_[frame_index];
            barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            barrier.subresourceRange.baseMipLevel = 0;
            barrier.subresourceRange.levelCount = 1;
            barrier.subresourceRange.baseArrayLayer = 0;
            barrier.subresourceRange.layerCount = 1;
            barrier.srcAccessMask = 0;
            barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

            vkCmdPipelineBarrier(
                command_buffers_[frame_index],
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                0,
                0, nullptr,
                0, nullptr,
                1, &barrier
            );

            // Begin rendering with dynamic rendering API
            VkRenderingAttachmentInfo color_attachment{};
            color_attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            color_attachment.imageView = image_views_[frame_index];
            color_attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            color_attachment.clearValue.color = {{clear_color[0], clear_color[1], clear_color[2], clear_color[3]}};

            VkRenderingInfo rendering_info{};
            rendering_info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            rendering_info.flags = 0;
            rendering_info.renderArea.offset = {0, 0};
            rendering_info.renderArea.extent = {config_.width, config_.height};
            rendering_info.layerCount = 1;
            rendering_info.viewMask = 0;
            rendering_info.colorAttachmentCount = 1;
            rendering_info.pColorAttachments = &color_attachment;

            vkCmdBeginRendering(command_buffers_[frame_index], &rendering_info);
            vkCmdEndRendering(command_buffers_[frame_index]);

            // Transition image layout from COLOR_ATTACHMENT_OPTIMAL to PRESENT_SRC_KHR
            barrier.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
            barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            barrier.dstAccessMask = 0;

            vkCmdPipelineBarrier(
                command_buffers_[frame_index],
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                0,
                0, nullptr,
                0, nullptr,
                1, &barrier
            );

            if (vkEndCommandBuffer(command_buffers_[frame_index]) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to end command buffer");
                return false;
            }

            return true;
        }

        /**
         * @brief Cleans up all resources.
         */
        void Cleanup() {
            // Destroy synchronization objects
            for (size_t i = 0; i < swapchain_image_count_; ++i) {
                if (image_available_semaphores_[i] != VK_NULL_HANDLE) {
                    vkDestroySemaphore(logical_device_, image_available_semaphores_[i], nullptr);
                    image_available_semaphores_[i] = VK_NULL_HANDLE;
                }
                
                if (render_finished_semaphores_[i] != VK_NULL_HANDLE) {
                    vkDestroySemaphore(logical_device_, render_finished_semaphores_[i], nullptr);
                    render_finished_semaphores_[i] = VK_NULL_HANDLE;
                }
                
                if (in_flight_fences_[i] != VK_NULL_HANDLE) {
                    vkDestroyFence(logical_device_, in_flight_fences_[i], nullptr);
                    in_flight_fences_[i] = VK_NULL_HANDLE;
                }
            }

            image_available_semaphores_.clear();
            render_finished_semaphores_.clear();
            in_flight_fences_.clear();

            CleanupSwapchainOnly();
            
            if (surface_ != VK_NULL_HANDLE) {
                vkDestroySurfaceKHR(instance_, surface_, nullptr);
                surface_ = VK_NULL_HANDLE;
            }
        }

        /**
         * @brief Cleans up only swapchain-related resources.
         */
        void CleanupSwapchainOnly() {
            // Free command buffers
            if (!command_buffers_.empty() && command_pool_ != VK_NULL_HANDLE) {
                vkFreeCommandBuffers(logical_device_, command_pool_, static_cast<uint32_t>(command_buffers_.size()), command_buffers_.data());
                command_buffers_.clear();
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
            
            if (swapchain_ != VK_NULL_HANDLE) {
                vkDestroySwapchainKHR(logical_device_, swapchain_, nullptr);
                swapchain_ = VK_NULL_HANDLE;
            }
        }

        // Configuration
        SwapchainConfig config_;
        
        // Dependencies (obtained from RHIDevice)
        VulkanRHIDevice* vulkan_device_ = nullptr;
        IWindow* window_ = nullptr;
        
        // Vulkan handles (would be obtained from RHIDevice)
        VkInstance instance_ = VK_NULL_HANDLE;
        VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
        VkDevice logical_device_ = VK_NULL_HANDLE;
        VkQueue present_queue_ = VK_NULL_HANDLE;
        VkCommandPool command_pool_ = VK_NULL_HANDLE;
        
        // Surface and Swapchain
        VkSurfaceKHR surface_ = VK_NULL_HANDLE;
        VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
        std::vector<VkImage> swapchain_images_;
        std::vector<VkImageView> image_views_;
        uint32_t swapchain_image_count_ = 0;

        // Synchronization
        std::vector<VkSemaphore> image_available_semaphores_;
        std::vector<VkSemaphore> render_finished_semaphores_;
        std::vector<VkFence> in_flight_fences_;
        std::vector<VkFence> images_in_flight_;
        size_t current_frame_ = 0;

        // Command Buffers
        std::vector<VkCommandBuffer> command_buffers_;
    };

    VulkanRHISwapchain::VulkanRHISwapchain()
        : impl_(std::make_unique<Impl>()) {
    }

    VulkanRHISwapchain::~VulkanRHISwapchain() = default;

    bool VulkanRHISwapchain::Initialize(IRHIDevice* device, IWindow* window, const SwapchainConfig& config) {
        return impl_->Initialize(device, window, config);
    }

    bool VulkanRHISwapchain::Recreate(uint32_t new_width, uint32_t new_height) {
        return impl_->Recreate(new_width, new_height);
    }

    bool VulkanRHISwapchain::AcquireNextImage(uint32_t& image_index) {
        return impl_->AcquireNextImage(image_index);
    }

    bool VulkanRHISwapchain::Present(uint32_t image_index) {
        return impl_->Present(image_index);
    }

    bool VulkanRHISwapchain::Clear(uint32_t image_index, const float* clear_color) {
        return impl_->Clear(image_index, clear_color);
    }

    void* VulkanRHISwapchain::GetNativeImage(uint32_t image_index) const {
        return impl_->GetNativeImage(image_index);
    }

    void* VulkanRHISwapchain::GetNativeImageView(uint32_t image_index) const {
        return impl_->GetNativeImageView(image_index);
    }

    void* VulkanRHISwapchain::GetImageAvailableSemaphore(uint32_t image_index) const {
        return impl_->GetImageAvailableSemaphore(image_index);
    }

    void* VulkanRHISwapchain::GetRenderFinishedSemaphore(uint32_t image_index) const {
        return impl_->GetRenderFinishedSemaphore(image_index);
    }

    void* VulkanRHISwapchain::GetInFlightFence(uint32_t image_index) const {
        return impl_->GetInFlightFence(image_index);
    }

    uint32_t VulkanRHISwapchain::GetCurrentFrameIndex() const {
        return impl_->GetCurrentFrameIndex();
    }

    void* VulkanRHISwapchain::GetNativeCommandBuffer(uint32_t frame_index) const {
        return impl_->GetNativeCommandBuffer(frame_index);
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
}
