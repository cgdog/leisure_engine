#include "vulkan_rhi_device.h"
#include "vulkan_rhi_command_buffer.h"
#include "leisure/render/renderer.h"
#include <GLFW/glfw3.h>
#include <leisure/core/logger.h>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <set>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

// Forward declaration for Renderer (defined in renderer_impl.h)
namespace leisure {
    class Renderer;
}

// VMA implementation - must be included before vk_mem_alloc.h
#define VMA_IMPLEMENTATION
#include <vk_mem_alloc.h>

// Include renderer implementation for CreateRenderer
#include "leisure/render/renderer_impl.h"

namespace leisure {
    namespace {
#ifdef __APPLE__
        void ConfigureBundledVulkanDriver() {
            if (std::getenv("VK_DRIVER_FILES") ||
                std::getenv("VK_ICD_FILENAMES")) {
                return;
            }

            uint32_t size = 0;
            _NSGetExecutablePath(nullptr, &size);
            std::string buffer(size, '\0');
            if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
                return;
            }

            std::error_code error;
            auto executable =
                std::filesystem::weakly_canonical(buffer.c_str(), error);
            if (error) {
                executable = std::filesystem::path(buffer.c_str());
            }
            const auto manifest =
                executable.parent_path() / "MoltenVK_icd.json";
            if (!std::filesystem::is_regular_file(manifest, error)) {
                return;
            }

            setenv("VK_DRIVER_FILES", manifest.c_str(), 0);
            LOG_DEBUG(
                "Using bundled Vulkan driver manifest: {}",
                manifest.string());
        }
#endif
    }  // namespace

    /**
     * @brief Implementation class that hides Vulkan device details.
     */
    class VulkanRHIDevice::Impl {
    public:
        /**
         * @brief Constructs the implementation with device configuration.
         * 
         * @param config Device configuration parameters.
         */
        explicit Impl(const RHIDeviceConfig& config)
            : config_(config) {
        }

        /**
         * @brief Destroys the implementation and cleans up Vulkan resources.
         */
        ~Impl() {
            if (command_pool_) {
                vkDestroyCommandPool(device_, command_pool_, nullptr);
                command_pool_ = VK_NULL_HANDLE;
            }

            if (allocator_) {
                vmaDestroyAllocator(allocator_);
                allocator_ = nullptr;
            }

            if (device_) {
                vkDestroyDevice(device_, nullptr);
                device_ = VK_NULL_HANDLE;
            }

            if (instance_) {
                vkDestroyInstance(instance_, nullptr);
                instance_ = VK_NULL_HANDLE;
            }
        }

        /**
         * @brief Initializes Vulkan instance, physical device, and logical device.
         * 
         * @return true if initialization succeeds, false otherwise.
         */
        bool Initialize() {
#ifdef __APPLE__
            ConfigureBundledVulkanDriver();
#endif
            if (!CreateInstance()) {
                return false;
            }

            if (!PickPhysicalDevice()) {
                return false;
            }

            if (!CreateLogicalDevice()) {
                return false;
            }

            LOG_INFO("Vulkan device initialized successfully");
            return true;
        }

        /**
         * @brief Waits for all GPU operations to complete.
         */
        void WaitIdle() {
            if (device_) {
                vkDeviceWaitIdle(device_);
            }
        }

        /**
         * @brief Gets the name of the physical device.
         * 
         * @return std::string Name of the physical device.
         */
        std::string GetDeviceName() const {
            VkPhysicalDeviceProperties device_properties;
            vkGetPhysicalDeviceProperties(physical_device_, &device_properties);
            return device_properties.deviceName;
        }

        void* GetNativeInstance() const {
            return instance_;
        }

        void* GetNativeDevice() const {
            return device_;
        }

        void* GetNativeGraphicsQueue() const {
            return graphics_queue_;
        }

        VmaAllocator GetVmaAllocator() const {
            return allocator_;
        }

        void* GetNativePhysicalDevice() const {
            return physical_device_;
        }

        void* GetNativeCommandPool() const {
            return command_pool_;
        }

        uint32_t GetGraphicsQueueFamilyIndex() const {
            return graphics_queue_family_index_;
        }

        bool SupportsTextureFormat(RHITextureFormat format) const {
            if (physical_device_ == VK_NULL_HANDLE) {
                return false;
            }
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(
                physical_device_, static_cast<VkFormat>(format),
                &properties);
            return (properties.optimalTilingFeatures &
                    VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
        }

    private:
        /**
         * @brief Checks if validation layers are available.
         * 
         * @return true if all required validation layers are available.
         */
        bool CheckValidationLayerSupport() {
            if (!config_.validation_layers) {
                return true;
            }

            uint32_t layer_count;
            vkEnumerateInstanceLayerProperties(&layer_count, nullptr);

            std::vector<VkLayerProperties> available_layers(layer_count);
            vkEnumerateInstanceLayerProperties(&layer_count, available_layers.data());

            for (const char* layer_name : validation_layers_) {
                bool layer_found = false;

                for (const auto& layer_properties : available_layers) {
                    if (strcmp(layer_name, layer_properties.layerName) == 0) {
                        layer_found = true;
                        break;
                    }
                }

                if (!layer_found) {
                    return false;
                }
            }

            return true;
        }

        /**
         * @brief Gets required extensions based on platform and validation layers.
         * 
         * @return std::vector<const char*> list of required extension names.
         */
        std::vector<const char*> GetRequiredExtensions() {
            uint32_t glfw_extension_count = 0;
            const char** glfw_extensions = nullptr;
            glfw_extensions = glfwGetRequiredInstanceExtensions(&glfw_extension_count);

            if (!glfw_extensions) {
                LOG_ERROR("Failed to get GLFW required instance extensions");
                return {};
            }

            std::vector<const char*> extensions(glfw_extensions, glfw_extensions + glfw_extension_count);

#ifdef __APPLE__
            extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
#endif

            if (config_.validation_layers) {
                extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            }

            return extensions;
        }

        /**
         * @brief Creates the Vulkan instance.
         * 
         * @return true if instance creation succeeds.
         */
        bool CreateInstance() {
            if (config_.validation_layers && !CheckValidationLayerSupport()) {
                LOG_ERROR("Validation layers requested but not available");
                return false;
            }

            VkApplicationInfo app_info{};
            app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
            app_info.pApplicationName = config_.application_name.c_str();
            app_info.applicationVersion = config_.application_version;
            app_info.pEngineName = "Leisure Engine";
            app_info.engineVersion = VK_MAKE_VERSION(0, 0, 1);
            app_info.apiVersion = VK_API_VERSION_1_3;

            VkInstanceCreateInfo create_info{};
            create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
            create_info.pApplicationInfo = &app_info;

#ifdef __APPLE__
            create_info.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
#endif

            auto extensions = GetRequiredExtensions();
            if (extensions.empty()) {
                LOG_ERROR("Failed to get required instance extensions");
                return false;
            }

            create_info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
            create_info.ppEnabledExtensionNames = extensions.data();

            if (config_.validation_layers) {
                create_info.enabledLayerCount = static_cast<uint32_t>(validation_layers_.size());
                create_info.ppEnabledLayerNames = validation_layers_.data();
            } else {
                create_info.enabledLayerCount = 0;
            }

            VkResult result = vkCreateInstance(&create_info, nullptr, &instance_);
            if (result != VK_SUCCESS) {
                LOG_ERROR("Failed to create Vulkan instance: {}", static_cast<int>(result));
                return false;
            }

            LOG_INFO("Vulkan instance created successfully");
            return true;
        }

        /**
         * @brief Checks if a physical device is suitable for rendering.
         * 
         * @param device Physical device to check.
         * @return true if device meets requirements.
         */
        bool IsDeviceSuitable(VkPhysicalDevice device) {
            // TODO: optimize device selection criteria (e.g. check for required features, queue families, etc.)
            VkPhysicalDeviceProperties device_properties;
            VkPhysicalDeviceFeatures device_features;
            vkGetPhysicalDeviceProperties(device, &device_properties);
            vkGetPhysicalDeviceFeatures(device, &device_features);

            if (!device_features.fillModeNonSolid) {
                LOG_DEBUG("Device does not support non-solid polygon modes");
                return false;
            }

#ifdef __APPLE__
            return true;
#else
            bool has_discrete_gpu = device_properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
            
            if (!has_discrete_gpu) {
                LOG_DEBUG("Device is not discrete GPU");
            }
            
            return has_discrete_gpu;
#endif
        }

        /**
         * @brief Converts device type enum to string.
         * 
         * @param type Device type to convert.
         * @return const char* String representation of device type.
         */
        const char* GetDeviceTypeString(VkPhysicalDeviceType type) {
            switch (type) {
                case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
                    return "Integrated GPU";
                case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
                    return "Discrete GPU";
                case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
                    return "Virtual GPU";
                case VK_PHYSICAL_DEVICE_TYPE_CPU:
                    return "CPU";
                default:
                    return "Unknown";
            }
        }

        /**
         * @brief Prints detailed information about all available devices.
         * 
         * @param devices Vector of physical devices to print.
         */
        void PrintDeviceDetails(const std::vector<VkPhysicalDevice>& devices) {
            LOG_INFO("=== Available Devices Details ===");
            for (size_t i = 0; i < devices.size(); ++i) {
                VkPhysicalDeviceProperties properties;
                VkPhysicalDeviceFeatures features;
                vkGetPhysicalDeviceProperties(devices[i], &properties);
                vkGetPhysicalDeviceFeatures(devices[i], &features);

                LOG_INFO("Device {}: {}", i, properties.deviceName);
                LOG_INFO("  Type: {}", GetDeviceTypeString(properties.deviceType));
                LOG_INFO("  API Version: {}.{}.{}", 
                    VK_VERSION_MAJOR(properties.apiVersion),
                    VK_VERSION_MINOR(properties.apiVersion),
                    VK_VERSION_PATCH(properties.apiVersion));
                LOG_INFO("  Driver Version: {}.{}.{}", 
                    VK_VERSION_MAJOR(properties.driverVersion),
                    VK_VERSION_MINOR(properties.driverVersion),
                    VK_VERSION_PATCH(properties.driverVersion));
                LOG_INFO("  Geometry Shader: {}", features.geometryShader ? "Supported" : "Not Supported");
                LOG_INFO("  Non-solid Polygon Modes: {}", features.fillModeNonSolid ? "Supported" : "Not Supported");
            }
            LOG_INFO("===================================");
        }

        /**
         * @brief Selects a suitable physical device.
         * 
         * @return true if a suitable device is found.
         */
        bool PickPhysicalDevice() {
            uint32_t device_count = 0;
            vkEnumeratePhysicalDevices(instance_, &device_count, nullptr);

            if (device_count == 0) {
                LOG_ERROR("Failed to find GPUs with Vulkan support");
                return false;
            }

            LOG_INFO("Found {} physical device(s)", device_count);

            std::vector<VkPhysicalDevice> devices(device_count);
            vkEnumeratePhysicalDevices(instance_, &device_count, devices.data());

            PrintDeviceDetails(devices);

            for (size_t i = 0; i < devices.size(); ++i) {
                VkPhysicalDeviceProperties properties;
                vkGetPhysicalDeviceProperties(devices[i], &properties);

                if (IsDeviceSuitable(devices[i])) {
                    physical_device_ = devices[i];
                    LOG_INFO("Selected physical device {}: {}", i, properties.deviceName);
                    return true;
                } else {
                    LOG_DEBUG("Device {} is not suitable", i);
                }
            }

            LOG_ERROR("Failed to find a suitable GPU");
            return false;
        }

        /**
         * @brief Finds a queue family that supports graphics operations.
         * 
         * @param device Physical device to query.
         * @return uint32_t Queue family index, or UINT32_MAX if not found.
         */
        uint32_t FindGraphicsQueueFamily(VkPhysicalDevice device) {
            uint32_t queue_family_count = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(device, &queue_family_count, nullptr);

            std::vector<VkQueueFamilyProperties> queue_families(queue_family_count);
            vkGetPhysicalDeviceQueueFamilyProperties(device, &queue_family_count, queue_families.data());

            for (uint32_t i = 0; i < queue_family_count; ++i) {
                if (queue_families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
                    return i;
                }
            }

            return UINT32_MAX;
        }

        /**
         * @brief Gets the list of extensions to enable for the logical device.
         * 
         * @return std::vector<const char*> List of device extension names.
         */
        std::vector<const char*> GetDeviceExtensions() {
            std::vector<const char*> extensions;

#ifdef __APPLE__
            extensions.push_back("VK_KHR_portability_subset");
#endif

            // Swapchain extension is required for presentation
            extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

            return extensions;
        }

        /**
         * @brief Creates the logical device and queues.
         * 
         * @return true if logical device creation succeeds.
         */
        bool CreateLogicalDevice() {
            uint32_t graphics_queue_family = FindGraphicsQueueFamily(physical_device_);
            if (graphics_queue_family == UINT32_MAX) {
                LOG_ERROR("Failed to find graphics queue family");
                return false;
            }
            graphics_queue_family_index_ = graphics_queue_family;

            float queue_priority = 1.0f;
            VkDeviceQueueCreateInfo queue_create_info{};
            queue_create_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
            queue_create_info.queueFamilyIndex = graphics_queue_family;
            queue_create_info.queueCount = 1;
            queue_create_info.pQueuePriorities = &queue_priority;

            auto device_extensions = GetDeviceExtensions();

            // SV_InstanceID generated by Slang uses the Vulkan 1.1
            // shaderDrawParameters feature.
            VkPhysicalDeviceVulkan11Features supported_vulkan11_features{};
            supported_vulkan11_features.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
            VkPhysicalDeviceFeatures2 supported_features{};
            supported_features.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            supported_features.pNext = &supported_vulkan11_features;
            vkGetPhysicalDeviceFeatures2(physical_device_, &supported_features);
            if (!supported_vulkan11_features.shaderDrawParameters) {
                LOG_ERROR(
                    "Selected device does not support shaderDrawParameters");
                return false;
            }
            if (!supported_features.features.fillModeNonSolid) {
                LOG_ERROR(
                    "Selected device does not support non-solid polygon modes");
                return false;
            }

            VkPhysicalDeviceVulkan11Features vulkan11_features{};
            vulkan11_features.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
            vulkan11_features.shaderDrawParameters = VK_TRUE;

            // Enable Descriptor Indexing features (Vulkan 1.2)
            VkPhysicalDeviceVulkan12Features vulkan12_features{};
            vulkan12_features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
            vulkan12_features.pNext = &vulkan11_features;
            vulkan12_features.descriptorIndexing = VK_TRUE;
            vulkan12_features.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
            vulkan12_features.descriptorBindingVariableDescriptorCount = VK_TRUE;
            vulkan12_features.runtimeDescriptorArray = VK_TRUE;
            vulkan12_features.bufferDeviceAddress = VK_TRUE;
            vulkan12_features.descriptorBindingPartiallyBound = VK_TRUE;
            vulkan12_features.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;

            // Enable Dynamic Rendering feature
            VkPhysicalDeviceDynamicRenderingFeatures dynamic_rendering_feature{};
            dynamic_rendering_feature.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES;
            dynamic_rendering_feature.pNext = &vulkan12_features;
            dynamic_rendering_feature.dynamicRendering = VK_TRUE;

            // Enable Synchronization2 feature
            VkPhysicalDeviceSynchronization2Features sync2_feature{};
            sync2_feature.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES;
            sync2_feature.pNext = &dynamic_rendering_feature;
            sync2_feature.synchronization2 = VK_TRUE;

            VkPhysicalDeviceFeatures2 enabled_features{};
            enabled_features.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            enabled_features.pNext = &sync2_feature;
            enabled_features.features.fillModeNonSolid = VK_TRUE;

            VkDeviceCreateInfo create_info{};
            create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
            create_info.pNext = &enabled_features;
            create_info.queueCreateInfoCount = 1;
            create_info.pQueueCreateInfos = &queue_create_info;
            create_info.enabledExtensionCount = static_cast<uint32_t>(device_extensions.size());
            create_info.ppEnabledExtensionNames = device_extensions.data();

            if (config_.validation_layers) {
                create_info.enabledLayerCount = static_cast<uint32_t>(validation_layers_.size());
                create_info.ppEnabledLayerNames = validation_layers_.data();
            } else {
                create_info.enabledLayerCount = 0;
            }

            if (vkCreateDevice(physical_device_, &create_info, nullptr, &device_) != VK_SUCCESS) {
                LOG_ERROR("Failed to create logical device");
                return false;
            }

            vkGetDeviceQueue(device_, graphics_queue_family, 0, &graphics_queue_);

            // Create VMA allocator
            if (!CreateVmaAllocator()) {
                LOG_ERROR("Failed to create VMA allocator");
                return false;
            }

            // Create command pool
            if (!CreateCommandPool(graphics_queue_family)) {
                LOG_ERROR("Failed to create command pool");
                return false;
            }

            LOG_INFO(
                "Logical device created with Dynamic Rendering, "
                "Synchronization2, Buffer Device Address, Descriptor "
                "Indexing, Shader Draw Parameters, and Non-solid Polygon "
                "Mode support");
            return true;
        }

        /**
         * @brief Creates the command pool.
         * 
         * @param queue_family_index Graphics queue family index.
         * @return true if command pool creation succeeds.
         */
        bool CreateCommandPool(uint32_t queue_family_index) {
            VkCommandPoolCreateInfo pool_info{};
            pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
            pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            pool_info.queueFamilyIndex = queue_family_index;

            if (vkCreateCommandPool(device_, &pool_info, nullptr, &command_pool_) != VK_SUCCESS) {
                LOG_ERROR("Failed to create command pool");
                return false;
            }

            LOG_DEBUG("Command pool created successfully");
            return true;
        }

        /**
         * @brief Creates the VMA allocator.
         * 
         * @return true if allocator creation succeeds.
         */
        bool CreateVmaAllocator() {
            VmaAllocatorCreateInfo allocator_info{};
            allocator_info.vulkanApiVersion = VK_API_VERSION_1_3;
            allocator_info.physicalDevice = physical_device_;
            allocator_info.device = device_;
            allocator_info.instance = instance_;

            if (vmaCreateAllocator(&allocator_info, &allocator_) != VK_SUCCESS) {
                LOG_ERROR("Failed to create VMA allocator");
                return false;
            }

            LOG_DEBUG("VMA allocator created successfully");
            return true;
        }

        RHIDeviceConfig config_;
        VkInstance instance_ = VK_NULL_HANDLE;
        VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
        VkDevice device_ = VK_NULL_HANDLE;
        VkQueue graphics_queue_ = VK_NULL_HANDLE;
        VkCommandPool command_pool_ = VK_NULL_HANDLE;
        uint32_t graphics_queue_family_index_ = UINT32_MAX;
        VmaAllocator allocator_ = nullptr;

        const std::vector<const char*> validation_layers_ = {
            "VK_LAYER_KHRONOS_validation"
        };
    };

    VulkanRHIDevice::VulkanRHIDevice(const RHIDeviceConfig& config)
        : impl_(std::make_unique<Impl>(config)) {
    }

    VulkanRHIDevice::~VulkanRHIDevice() = default;

    bool VulkanRHIDevice::Initialize() {
        return impl_->Initialize();
    }

    void VulkanRHIDevice::WaitIdle() {
        impl_->WaitIdle();
    }

    std::string VulkanRHIDevice::GetDeviceName() const {
        return impl_->GetDeviceName();
    }

    void* VulkanRHIDevice::GetNativeInstance() const {
        return impl_->GetNativeInstance();
    }

    void* VulkanRHIDevice::GetNativeDevice() const {
        return impl_->GetNativeDevice();
    }

    void* VulkanRHIDevice::GetNativeGraphicsQueue() const {
        return impl_->GetNativeGraphicsQueue();
    }

    void* VulkanRHIDevice::GetNativePhysicalDevice() const {
        return impl_->GetNativePhysicalDevice();
    }

    void* VulkanRHIDevice::GetNativeCommandPool() const {
        return impl_->GetNativeCommandPool();
    }

    uint32_t VulkanRHIDevice::GetGraphicsQueueFamilyIndex() const {
        return impl_->GetGraphicsQueueFamilyIndex();
    }

    bool VulkanRHIDevice::SupportsTextureFormat(RHITextureFormat format) const {
        return impl_->SupportsTextureFormat(format);
    }

    std::unique_ptr<IRHICommandBuffer> VulkanRHIDevice::CreateCommandBuffer() {
        return std::make_unique<VulkanRHICommandBuffer>(this, impl_->GetNativeCommandPool());
    }

    std::unique_ptr<IRenderer> VulkanRHIDevice::CreateRenderer() {
        return std::make_unique<Renderer>();
    }

    void* VulkanRHIDevice::GetVmaAllocator() const {
        return static_cast<void*>(impl_->GetVmaAllocator());
    }

    VmaAllocator VulkanRHIDevice::GetVmaAllocatorInternal() const {
        return impl_->GetVmaAllocator();
    }
}
