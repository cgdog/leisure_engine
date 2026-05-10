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
            // Placeholder implementation
            // Real implementation would:
            // 1. Query surface capabilities
            // 2. Choose surface format
            // 3. Choose present mode
            // 4. Create swapchain with appropriate extent
            
            swapchain_image_count_ = 3; // Triple buffering
            swapchain_images_.resize(swapchain_image_count_);
            
            SPDLOG_DEBUG("Swapchain creation (placeholder)");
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
