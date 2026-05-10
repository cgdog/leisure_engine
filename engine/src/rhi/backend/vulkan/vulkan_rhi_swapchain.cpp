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
         * @brief Recreates the swapchain.
         * 
         * @param new_width New width.
         * @param new_height New height.
         * @return true if recreation succeeds.
         */
        bool Recreate(uint32_t new_width, uint32_t new_height) {
            CleanupSwapchainOnly();
            
            config_.width = new_width;
            config_.height = new_height;

            return CreateSwapchain();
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

            VkResult result = vkAcquireNextImageKHR(
                logical_device_,
                swapchain_,
                UINT64_MAX,
                VK_NULL_HANDLE,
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
