#include "vulkan_rhi_swapchain.h"
#include "vulkan_rhi_device.h"
#include "vulkan_rhi_sync.h"
#include "leisure/core/window.h"
#include <spdlog/spdlog.h>
#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>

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

            if (!CreateSurface()) {
                SPDLOG_ERROR("Failed to create surface");
                return false;
            }

            if (!CreateSwapchain()) {
                SPDLOG_ERROR("Failed to create swapchain");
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
            vkDeviceWaitIdle(logical_device_);
            
            // Clean up existing swapchain resources
            CleanupSwapchainOnly();
            
            config_.width = new_width;
            config_.height = new_height;

            if (!CreateSwapchain()) {
                return false;
            }

            SPDLOG_INFO("Swapchain recreated: {}x{}", new_width, new_height);
            return true;
        }

        /**
         * @brief Acquires next image.
         * 
         * @param image_index Output image index.
         * @param signal_semaphore Semaphore to signal when image is acquired (can be nullptr).
         * @return true if acquisition succeeds.
         */
        bool AcquireNextImage(uint32_t& image_index,  IRHISemaphore* semaphore_to_signal = nullptr, IRHIFence* fence_to_signal = nullptr) {
            if (!swapchain_) {
                SPDLOG_ERROR("AcquireNextImage: swapchain is null");
                return false;
            }

            VkSemaphore semaphore = VK_NULL_HANDLE;
            if (semaphore_to_signal) {
                semaphore = static_cast<VulkanRHISemaphore*>(semaphore_to_signal)->NativeHandle();
            }

            VkFence fence = VK_NULL_HANDLE;
            if (fence_to_signal) {
                fence = static_cast<VulkanRHIFence*>(fence_to_signal)->NativeHandle();
            }

            VkResult result = vkAcquireNextImageKHR(
                logical_device_,
                swapchain_,
                UINT64_MAX,
                semaphore,  // Signal this semaphore when image is ready
                fence,
                &image_index
            );

            // SPDLOG_DEBUG("AcquireNextImage: result={}, image_index={}, swapchain_images_size={}", 
            //              static_cast<int>(result), image_index, swapchain_images_.size());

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
         * @brief Presents an image.
         * 
         * @param image_index Image index to present.
         * @param wait_semaphore Semaphore to wait on before presenting.
         * @return true if presentation succeeds.
         */
        bool Present(uint32_t image_index, IRHISemaphore* wait_semaphore = nullptr) {
            VkPresentInfoKHR present_info{};
            present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            present_info.swapchainCount = 1;
            present_info.pSwapchains = &swapchain_;
            present_info.pImageIndices = &image_index;
            
            // Wait for render to finish before presenting (if semaphore provided)
            VkSemaphore semaphore = ToVulkanSemaphore(wait_semaphore);
            if (semaphore) {
                present_info.waitSemaphoreCount = 1;
                present_info.pWaitSemaphores = &semaphore;
            }

            VkResult result = vkQueuePresentKHR(present_queue_, &present_info);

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

        /**
         * @brief Gets the native image handle for a specific image index.
         * 
         * @param image_index Index of the swapchain image.
         * @return void* Native image handle (VkImage for Vulkan).
         */
        void* GetNativeImage(uint32_t image_index) const {
            if (image_index >= swapchain_images_.size()) {
                SPDLOG_ERROR("GetNativeImage: image_index {} out of range (size={})", 
                             image_index, swapchain_images_.size());
                return nullptr;
            }
            VkImage image = swapchain_images_[image_index];
            // SPDLOG_DEBUG("GetNativeImage: image_index={}, image={}", image_index, (void*)image);
            return image;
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
         * @brief Gets the native depth image handle.
         */
        void* GetDepthImage() const { return depth_image_; }

        /**
         * @brief Gets the native depth image view handle.
         */
        void* GetDepthImageView() const { return depth_image_view_; }
        RHITextureFormat GetColorFormat() const { return color_format_; }

    private:
        /**
         * @brief Creates the surface from window.
         * 
         * @return true if surface creation succeeds.
         */
        bool CreateSurface() {
#ifdef LEISURE_PLATFORM_DESKTOP
            GLFWwindow* glfw_window = static_cast<GLFWwindow*>(window_->GetNativeWindow());
            
            if (glfwCreateWindowSurface(instance_, glfw_window, nullptr, &surface_) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create window surface");
                return false;
            }
#elif defined(LEISURE_PLATFORM_ANDROID)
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
            VkSurfaceFormatKHR surface_format = ChooseSwapSurfaceFormat();
            color_format_ = static_cast<RHITextureFormat>(surface_format.format);
            
            // Choose present mode
            VkPresentModeKHR present_mode = ChooseSwapPresentMode();
            
            // Choose extent
            VkExtent2D extent = ChooseSwapExtent(capabilities);

            // Determine image count
            uint32_t image_count = std::clamp(config_.max_frames_in_flight, capabilities.minImageCount, capabilities.maxImageCount);
            if (capabilities.maxImageCount > 0 && image_count > capabilities.maxImageCount) {
                image_count = capabilities.maxImageCount;
            }

            // Create swapchain
            VkSwapchainCreateInfoKHR create_info{};
            create_info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
            create_info.surface = surface_;
            create_info.minImageCount = image_count;
            create_info.imageFormat = surface_format.format;
            create_info.imageColorSpace = surface_format.colorSpace;
            create_info.imageExtent = extent;
            create_info.imageArrayLayers = 1;
            create_info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
            create_info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            create_info.preTransform = capabilities.currentTransform;
            create_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
            create_info.presentMode = present_mode;
            create_info.clipped = VK_TRUE;
            create_info.oldSwapchain = VK_NULL_HANDLE;

            if (vkCreateSwapchainKHR(logical_device_, &create_info, nullptr, &swapchain_) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create swapchain");
                return false;
            }

            // Get swapchain images
            vkGetSwapchainImagesKHR(logical_device_, swapchain_, &image_count, nullptr);
            swapchain_images_.resize(image_count);
            vkGetSwapchainImagesKHR(logical_device_, swapchain_, &image_count, swapchain_images_.data());
            swapchain_image_count_ = image_count;
            SPDLOG_INFO("swapchain_image_count_: {}", swapchain_image_count_);

            // Create image views
            image_views_.resize(image_count);
            for (uint32_t i = 0; i < image_count; ++i) {
                image_views_[i] = CreateImageView(swapchain_images_[i], surface_format.format, VK_IMAGE_ASPECT_COLOR_BIT);
                if (image_views_[i] == VK_NULL_HANDLE) {
                    SPDLOG_ERROR("Failed to create image view {}", i);
                    return false;
                }
            }

            // Create depth buffer
            if (!CreateDepthBuffer(extent.width, extent.height)) {
                SPDLOG_ERROR("Failed to create depth buffer");
                return false;
            }

            config_.width = extent.width;
            config_.height = extent.height;

            SPDLOG_INFO("Swapchain created with {} images", image_count);
            return true;
        }

        /**
         * @brief Chooses swap surface format.
         * 
         * @return VkSurfaceFormatKHR Chosen format.
         */
        VkSurfaceFormatKHR ChooseSwapSurfaceFormat() {
            uint32_t format_count;
            vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &format_count, nullptr);
            
            std::vector<VkSurfaceFormatKHR> formats(format_count);
            vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &format_count, formats.data());

            for (const auto& format : formats) {
                if (format.format == VK_FORMAT_B8G8R8A8_SRGB && 
                    format.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                    return format;
                }
            }

            return formats[0];
        }

        /**
         * @brief Chooses swap present mode.
         * 
         * @return VkPresentModeKHR Chosen present mode.
         */
        VkPresentModeKHR ChooseSwapPresentMode() {
            uint32_t present_mode_count;
            vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_, &present_mode_count, nullptr);
            
            std::vector<VkPresentModeKHR> present_modes(present_mode_count);
            vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_, &present_mode_count, present_modes.data());

            // Prefer MAILBOX for low latency without tearing
            for (const auto& mode : present_modes) {
                if (mode == VK_PRESENT_MODE_MAILBOX_KHR) {
                    return mode;
                }
            }

            // Fallback to FIFO (vsync)
            return VK_PRESENT_MODE_FIFO_KHR;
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
                std::clamp(config_.width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width),
                std::clamp(config_.height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height)
            };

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
        VkImageView CreateImageView(VkImage image, VkFormat format, VkImageAspectFlags aspect_mask = VK_IMAGE_ASPECT_COLOR_BIT) {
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
            if (vkCreateImageView(logical_device_, &create_info, nullptr, &image_view) != VK_SUCCESS) {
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
            vkGetPhysicalDeviceFormatProperties(physical_device_, depth_format, &props);
            if (!(props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) {
                // Fallback to D24S8
                depth_format = VK_FORMAT_D24_UNORM_S8_UINT;
                vkGetPhysicalDeviceFormatProperties(physical_device_, depth_format, &props);
                if (!(props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) {
                    SPDLOG_ERROR("No suitable depth format found");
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

            VmaAllocator vma_allocator = static_cast<VmaAllocator>(vulkan_device_->GetVmaAllocator());
            if (vmaCreateImage(vma_allocator, &image_info, &alloc_info,
                               &depth_image_, &depth_allocation_, nullptr) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create depth image");
                return false;
            }

            depth_image_view_ = CreateImageView(depth_image_, depth_format, VK_IMAGE_ASPECT_DEPTH_BIT);
            if (depth_image_view_ == VK_NULL_HANDLE) {
                SPDLOG_ERROR("Failed to create depth image view");
                return false;
            }

            depth_format_ = depth_format;
            SPDLOG_INFO("Depth buffer created: {}x{}", width, height);
            return true;
        }

        /**
         * @brief Cleans up all resources.
         */
        void Cleanup() {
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
            // Destroy depth resources
            if (depth_image_view_ != VK_NULL_HANDLE) {
                vkDestroyImageView(logical_device_, depth_image_view_, nullptr);
                depth_image_view_ = VK_NULL_HANDLE;
            }
            if (depth_image_ != VK_NULL_HANDLE) {
                vmaDestroyImage(static_cast<VmaAllocator>(vulkan_device_->GetVmaAllocator()), depth_image_, depth_allocation_);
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
        
        // Surface and Swapchain
        VkSurfaceKHR surface_ = VK_NULL_HANDLE;
        VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
        std::vector<VkImage> swapchain_images_;
        std::vector<VkImageView> image_views_;
        uint32_t swapchain_image_count_ = 0;

        // Depth buffer
        VkImage depth_image_ = VK_NULL_HANDLE;
        VkImageView depth_image_view_ = VK_NULL_HANDLE;
        VmaAllocation depth_allocation_ = VK_NULL_HANDLE;
        VkFormat depth_format_ = VK_FORMAT_D32_SFLOAT;
        RHITextureFormat color_format_ = RHITextureFormat::B8G8R8A8_SRGB;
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

    bool VulkanRHISwapchain::AcquireNextImage(uint32_t& image_index, IRHISemaphore* semaphore_to_signal, IRHIFence* fence_to_signal) {
        return impl_->AcquireNextImage(image_index, semaphore_to_signal, fence_to_signal);
    }

    bool VulkanRHISwapchain::Present(uint32_t image_index, IRHISemaphore* wait_semaphore) {
        return impl_->Present(image_index, wait_semaphore);
    }

    void* VulkanRHISwapchain::GetNativeImage(uint32_t image_index) const {
        return impl_->GetNativeImage(image_index);
    }

    void* VulkanRHISwapchain::GetNativeImageView(uint32_t image_index) const {
        return impl_->GetNativeImageView(image_index);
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

    void* VulkanRHISwapchain::GetDepthImage() const {
        return impl_->GetDepthImage();
    }

    void* VulkanRHISwapchain::GetDepthImageView() const {
        return impl_->GetDepthImageView();
    }

    RHITextureFormat VulkanRHISwapchain::GetColorFormat() const {
        return impl_->GetColorFormat();
    }
}
