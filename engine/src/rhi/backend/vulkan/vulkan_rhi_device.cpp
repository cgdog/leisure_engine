#include "vulkan_rhi_device.h"
#include "vulkan_rhi_sync.h"
#include "vulkan_rhi_command_buffer.h"
#include "vulkan_rhi_format.h"
#include "leisure/render/renderer.h"
#include <GLFW/glfw3.h>
#include <leisure/core/logger.h>
#include <leisure/core/runtime_paths.h>
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <filesystem>
#include <set>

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

            const auto paths = RuntimePaths::Discover(
                "Leisure Engine", RuntimePathOverrides{});
            if (!paths) {
                return;
            }

            std::error_code error;
            const auto manifest =
                paths->ExecutableDirectory() / "MoltenVK_icd.json";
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

        VkInstance NativeInstance() const {
            return instance_;
        }

        VkDevice NativeDevice() const {
            return device_;
        }

        VkQueue NativeGraphicsQueue() const {
            return graphics_queue_;
        }

        VmaAllocator NativeVmaAllocator() const {
            return allocator_;
        }

        VkPhysicalDevice NativePhysicalDevice() const {
            return physical_device_;
        }

        VkCommandPool NativeCommandPool() const {
            return command_pool_;
        }

        uint32_t GetGraphicsQueueFamilyIndex() const {
            return graphics_queue_family_index_;
        }

        bool SupportsTextureFormat(RHIFormat format) const {
            return HasTextureFormatFeatures(
                GetTextureFormatFeatures(format),
                TextureFormatFeature(RHITextureFormatFeature::Sampled));
        }

        RHITextureFormatFeatureFlags GetTextureFormatFeatures(
            RHIFormat format) const {
            if (physical_device_ == VK_NULL_HANDLE) {
                return 0;
            }
            const VkFormat vk_format = ToVulkanFormat(format);
            if (vk_format == VK_FORMAT_UNDEFINED) {
                return 0;
            }
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(
                physical_device_, vk_format, &properties);
            const VkFormatFeatureFlags features =
                properties.optimalTilingFeatures;

            RHITextureFormatFeatureFlags result = 0;
            if ((features & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0) {
                result |=
                    TextureFormatFeature(RHITextureFormatFeature::Sampled);
            }
            if ((features & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) != 0) {
                result |= TextureFormatFeature(
                    RHITextureFormatFeature::ColorAttachment);
            }
            if ((features &
                 VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0) {
                result |= TextureFormatFeature(
                    RHITextureFormatFeature::DepthAttachment);
            }
            if ((features & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT) != 0) {
                result |=
                    TextureFormatFeature(RHITextureFormatFeature::Storage);
            }
            if ((features & VK_FORMAT_FEATURE_TRANSFER_SRC_BIT) != 0) {
                result |=
                    TextureFormatFeature(RHITextureFormatFeature::TransferSrc);
            }
            if ((features & VK_FORMAT_FEATURE_TRANSFER_DST_BIT) != 0) {
                result |=
                    TextureFormatFeature(RHITextureFormatFeature::TransferDst);
            }
            if ((features &
                 VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0) {
                result |= TextureFormatFeature(
                    RHITextureFormatFeature::LinearFiltering);
            }
            if ((features & VK_FORMAT_FEATURE_BLIT_SRC_BIT) != 0) {
                result |=
                    TextureFormatFeature(RHITextureFormatFeature::BlitSrc);
            }
            if ((features & VK_FORMAT_FEATURE_BLIT_DST_BIT) != 0) {
                result |=
                    TextureFormatFeature(RHITextureFormatFeature::BlitDst);
            }
            return result;
        }

        RHIBackendCapabilities GetCapabilities() const {
            RHIBackendCapabilities capabilities{};
            if (physical_device_ == VK_NULL_HANDLE) {
                return capabilities;
            }

            VkPhysicalDeviceProperties properties{};
            vkGetPhysicalDeviceProperties(physical_device_, &properties);

            VkPhysicalDeviceVulkan12Features vulkan12_features{};
            vulkan12_features.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
            VkPhysicalDeviceFeatures2 features{};
            features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            features.pNext = &vulkan12_features;
            vkGetPhysicalDeviceFeatures2(physical_device_, &features);

            uint32_t queue_family_count = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(
                physical_device_, &queue_family_count, nullptr);
            std::vector<VkQueueFamilyProperties> queue_families(
                queue_family_count);
            vkGetPhysicalDeviceQueueFamilyProperties(
                physical_device_, &queue_family_count, queue_families.data());
            if (graphics_queue_family_index_ < queue_families.size()) {
                capabilities.supports_compute =
                    (queue_families[graphics_queue_family_index_].queueFlags &
                     VK_QUEUE_COMPUTE_BIT) != 0;
            }

            capabilities.supports_depth_sampling =
                SupportsTextureFormat(RHIFormat::D32_SFLOAT);
            capabilities.supports_buffer_readback = true;
            capabilities.supports_texture_readback = true;
            capabilities.supports_mrt =
                properties.limits.maxColorAttachments >= 2;
            capabilities.supports_timestamp_queries =
                properties.limits.timestampComputeAndGraphics == VK_TRUE;
            capabilities.supports_secondary_command_buffers = true;
            capabilities.supports_descriptor_indexing =
                vulkan12_features.descriptorIndexing == VK_TRUE;
            capabilities.supports_bindless_resources =
                vulkan12_features.descriptorBindingVariableDescriptorCount ==
                    VK_TRUE &&
                vulkan12_features.runtimeDescriptorArray == VK_TRUE &&
                vulkan12_features.descriptorBindingPartiallyBound == VK_TRUE;
            capabilities.supports_swapchain_capture =
                config_.enable_presentation;
            capabilities.supports_compressed_texture_family_bc =
                SupportsTextureFormat(
                    RHIFormat::BC1_RGBA_UNORM_BLOCK);
            capabilities.supports_compressed_texture_family_etc2 =
                SupportsTextureFormat(
                    RHIFormat::ETC2_R8G8B8A8_UNORM_BLOCK);
            capabilities.supports_compressed_texture_family_astc =
                SupportsTextureFormat(
                    RHIFormat::ASTC_4x4_UNORM_BLOCK);
            capabilities.max_color_attachments =
                properties.limits.maxColorAttachments;
            capabilities.max_texture_dimension_2d =
                properties.limits.maxImageDimension2D;
            capabilities.max_storage_buffer_range =
                properties.limits.maxStorageBufferRange;
            capabilities.min_storage_buffer_offset_alignment =
                properties.limits.minStorageBufferOffsetAlignment;
            return capabilities;
        }

    private:
        /**
         * @brief Checks if validation layers are available.
         * 
         * @return true if all required validation layers are available.
         */
        bool CheckValidationLayerSupport() {
            if (!config_.enable_debug_validation) {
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
        bool GetRequiredExtensions(std::vector<const char*>* extensions) {
            if (!extensions) {
                return false;
            }
            extensions->clear();

            if (config_.enable_presentation) {
                uint32_t glfw_extension_count = 0;
                const char** glfw_extensions =
                    glfwGetRequiredInstanceExtensions(&glfw_extension_count);

                if (!glfw_extensions) {
                    LOG_ERROR("Failed to get GLFW required instance extensions");
                    return false;
                }

                extensions->insert(
                    extensions->end(), glfw_extensions,
                    glfw_extensions + glfw_extension_count);
            }

#ifdef __APPLE__
            extensions->push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
#endif

            uint32_t extension_count = 0;
            if (vkEnumerateInstanceExtensionProperties(
                    nullptr, &extension_count, nullptr) != VK_SUCCESS) {
                LOG_ERROR("Failed to enumerate Vulkan instance extensions");
                return false;
            }
            std::vector<VkExtensionProperties> available_extensions(
                extension_count);
            if (extension_count > 0 &&
                vkEnumerateInstanceExtensionProperties(
                    nullptr, &extension_count, available_extensions.data()) !=
                    VK_SUCCESS) {
                LOG_ERROR("Failed to query Vulkan instance extensions");
                return false;
            }
            const bool debug_utils_available = std::any_of(
                available_extensions.begin(), available_extensions.end(),
                [](const VkExtensionProperties& extension) {
                    return strcmp(extension.extensionName,
                                  VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0;
                });
            if (debug_utils_available) {
                extensions->push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            } else if (config_.enable_debug_validation) {
                LOG_ERROR("Vulkan debug validation requires {}",
                          VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
                return false;
            }

            return true;
        }

        /**
         * @brief Creates the Vulkan instance.
         * 
         * @return true if instance creation succeeds.
         */
        bool CreateInstance() {
            if (config_.enable_debug_validation && !CheckValidationLayerSupport()) {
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

            std::vector<const char*> extensions;
            if (!GetRequiredExtensions(&extensions)) {
                LOG_ERROR("Failed to get required instance extensions");
                return false;
            }

            create_info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
            create_info.ppEnabledExtensionNames =
                extensions.empty() ? nullptr : extensions.data();

            if (config_.enable_debug_validation) {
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
            if (FindGraphicsQueueFamily(device) == UINT32_MAX) {
                LOG_DEBUG("Device has no graphics queue family");
                return false;
            }

            uint32_t extension_count = 0;
            vkEnumerateDeviceExtensionProperties(
                device, nullptr, &extension_count, nullptr);
            std::vector<VkExtensionProperties> available_extensions(
                extension_count);
            vkEnumerateDeviceExtensionProperties(
                device, nullptr, &extension_count,
                available_extensions.data());
            for (const char* required : GetDeviceExtensions()) {
                const bool found = std::any_of(
                    available_extensions.begin(), available_extensions.end(),
                    [required](const VkExtensionProperties& extension) {
                        return std::strcmp(extension.extensionName,
                                           required) == 0;
                    });
                if (!found) {
                    LOG_DEBUG("Device is missing required extension {}",
                              required);
                    return false;
                }
            }

            VkPhysicalDeviceVulkan11Features vulkan11{};
            vulkan11.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
            VkPhysicalDeviceVulkan12Features vulkan12{};
            vulkan12.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
            vulkan12.pNext = &vulkan11;
            VkPhysicalDeviceDynamicRenderingFeatures dynamic_rendering{};
            dynamic_rendering.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES;
            dynamic_rendering.pNext = &vulkan12;
            VkPhysicalDeviceSynchronization2Features synchronization2{};
            synchronization2.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES;
            synchronization2.pNext = &dynamic_rendering;
            VkPhysicalDeviceFeatures2 features{};
            features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            features.pNext = &synchronization2;
            vkGetPhysicalDeviceFeatures2(device, &features);
            return features.features.fillModeNonSolid &&
                   vulkan11.shaderDrawParameters &&
                   vulkan12.descriptorIndexing &&
                   vulkan12.shaderSampledImageArrayNonUniformIndexing &&
                   vulkan12.descriptorBindingVariableDescriptorCount &&
                   vulkan12.runtimeDescriptorArray &&
                   vulkan12.bufferDeviceAddress &&
                   vulkan12.descriptorBindingPartiallyBound &&
                   vulkan12.descriptorBindingSampledImageUpdateAfterBind &&
                   vulkan12.timelineSemaphore &&
                   dynamic_rendering.dynamicRendering &&
                   synchronization2.synchronization2;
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

            struct Candidate {
                VkPhysicalDevice device = VK_NULL_HANDLE;
                uint32_t native_index = 0;
                VkPhysicalDeviceProperties properties{};
                uint32_t preference_rank = 0;
            };
            auto preference_rank = [this](VkPhysicalDeviceType type) {
                // Default preserves the loader/driver order. On hybrid
                // Windows systems this keeps presentation on the adapter
                // chosen by the platform instead of forcing a cross-adapter
                // path to the discrete GPU.
                if (config_.adapter_preference ==
                    RHIAdapterPreference::Default) {
                    return 0u;
                }
                if (config_.adapter_preference ==
                    RHIAdapterPreference::MinimumPower) {
                    switch (type) {
                        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 0u;
                        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 1u;
                        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return 2u;
                        case VK_PHYSICAL_DEVICE_TYPE_CPU: return 3u;
                        default: return 4u;
                    }
                }
                switch (type) {
                    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 0u;
                    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 1u;
                    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return 2u;
                    case VK_PHYSICAL_DEVICE_TYPE_CPU: return 3u;
                    default: return 4u;
                }
            };
            std::vector<Candidate> candidates;
            for (uint32_t native_index = 0;
                 native_index < static_cast<uint32_t>(devices.size());
                 ++native_index) {
                VkPhysicalDeviceProperties properties{};
                vkGetPhysicalDeviceProperties(devices[native_index],
                                              &properties);
                if (config_.adapter_preference == RHIAdapterPreference::Software &&
                    properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU) {
                    continue;
                }
                if (!IsDeviceSuitable(devices[native_index])) {
                    LOG_DEBUG("Vulkan device {} is not compatible",
                              native_index);
                    continue;
                }
                candidates.push_back({devices[native_index], native_index,
                                      properties,
                                      preference_rank(properties.deviceType)});
            }
            std::stable_sort(
                candidates.begin(), candidates.end(),
                [](const Candidate& left, const Candidate& right) {
                    if (left.preference_rank != right.preference_rank) {
                        return left.preference_rank < right.preference_rank;
                    }
                    return left.native_index < right.native_index;
                });
            for (std::size_t index = 0; index < candidates.size(); ++index) {
                LOG_INFO("Vulkan compatible adapter [{}]: {} ({}, native {})",
                         index, candidates[index].properties.deviceName,
                         GetDeviceTypeString(
                             candidates[index].properties.deviceType),
                         candidates[index].native_index);
            }
            const std::size_t selected_index = config_.adapter_index
                ? static_cast<std::size_t>(*config_.adapter_index)
                : 0u;
            if (selected_index >= candidates.size()) {
                if (config_.adapter_index) {
                    LOG_ERROR("Vulkan compatible adapter index {} was not found",
                              *config_.adapter_index);
                } else {
                    LOG_ERROR("Failed to find a suitable Vulkan GPU");
                }
                return false;
            }
            physical_device_ = candidates[selected_index].device;
            LOG_INFO("Selected Vulkan adapter [{}]: {}",
                     selected_index,
                     candidates[selected_index].properties.deviceName);
            return true;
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

            if (config_.enable_presentation) {
                extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
            }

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
            VkPhysicalDeviceVulkan12Features supported_vulkan12_features{};
            supported_vulkan12_features.sType =
                VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
            supported_vulkan11_features.pNext =
                &supported_vulkan12_features;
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
            if (!supported_vulkan12_features.timelineSemaphore) {
                LOG_ERROR("Selected device does not support timeline semaphores");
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
            vulkan12_features.timelineSemaphore = VK_TRUE;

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
            enabled_features.features.samplerAnisotropy =
                supported_features.features.samplerAnisotropy;

            VkDeviceCreateInfo create_info{};
            create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
            create_info.pNext = &enabled_features;
            create_info.queueCreateInfoCount = 1;
            create_info.pQueueCreateInfos = &queue_create_info;
            create_info.enabledExtensionCount = static_cast<uint32_t>(device_extensions.size());
            create_info.ppEnabledExtensionNames = device_extensions.data();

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
                "Synchronization2, Timeline Semaphores, Buffer Device Address, Descriptor "
                "Indexing, Shader Draw Parameters, Non-solid Polygon Mode, "
                "and optional Sampler Anisotropy support");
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
        if (!impl_->Initialize()) {
            return false;
        }
        graphics_queue_ = std::make_unique<VulkanRHICommandQueue>(
            this, NativeGraphicsQueue());
        return true;
    }

    void VulkanRHIDevice::WaitIdle() {
        impl_->WaitIdle();
    }

    std::string VulkanRHIDevice::GetDeviceName() const {
        return impl_->GetDeviceName();
    }

    IRHICommandQueue* VulkanRHIDevice::GetQueue(RHIQueueType type) const {
        return type == RHIQueueType::Graphics ? graphics_queue_.get() : nullptr;
    }

    std::unique_ptr<IRHITimelineFence>
    VulkanRHIDevice::CreateTimelineFence(uint64_t initial_value) {
        auto fence = std::make_unique<VulkanRHITimelineFence>(
            NativeDevice(), initial_value);
        return fence->IsValid() ? std::move(fence) : nullptr;
    }

    bool VulkanRHIDevice::SupportsTextureFormat(RHIFormat format) const {
        return impl_->SupportsTextureFormat(format);
    }

    RHITextureFormatFeatureFlags VulkanRHIDevice::GetTextureFormatFeatures(
        RHIFormat format) const {
        return impl_->GetTextureFormatFeatures(format);
    }

    RHIBackendCapabilities VulkanRHIDevice::GetCapabilities() const {
        return impl_->GetCapabilities();
    }

    RHIMemorySnapshot VulkanRHIDevice::GetMemorySnapshot() const {
        RHIMemorySnapshot snapshot;
        const VmaAllocator allocator = NativeVmaAllocator();
        const VkPhysicalDevice physical_device = NativePhysicalDevice();
        if (!allocator || physical_device == VK_NULL_HANDLE) {
            return snapshot;
        }
        VkPhysicalDeviceMemoryProperties properties{};
        vkGetPhysicalDeviceMemoryProperties(physical_device, &properties);
        std::vector<VmaBudget> budgets(properties.memoryHeapCount);
        vmaGetHeapBudgets(allocator, budgets.data());
        snapshot.available = true;
        snapshot.allocator_details_available = true;
        for (uint32_t i = 0; i < properties.memoryHeapCount; ++i) {
            if ((properties.memoryHeaps[i].flags &
                 VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) == 0) {
                continue;
            }
            const VmaBudget &budget = budgets[i];
            snapshot.usage_bytes += budget.usage;
            snapshot.budget_bytes += budget.budget;
            snapshot.allocator_block_bytes += budget.statistics.blockBytes;
            snapshot.allocator_allocation_bytes +=
                budget.statistics.allocationBytes;
            snapshot.allocation_count += budget.statistics.allocationCount;
            snapshot.block_count += budget.statistics.blockCount;
        }
        return snapshot;
    }

    VulkanRHITimestampQueryPool::VulkanRHITimestampQueryPool(
        VkDevice device, double timestamp_period_nanoseconds,
        uint32_t query_count)
        : device_(device),
          timestamp_period_nanoseconds_(timestamp_period_nanoseconds),
          query_count_(query_count) {
        if (device_ == VK_NULL_HANDLE || query_count_ == 0) {
            return;
        }

        VkQueryPoolCreateInfo create_info{};
        create_info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        create_info.queryType = VK_QUERY_TYPE_TIMESTAMP;
        create_info.queryCount = query_count_;
        if (vkCreateQueryPool(
                device_, &create_info, nullptr, &query_pool_) !=
            VK_SUCCESS) {
            query_pool_ = VK_NULL_HANDLE;
        }
    }

    VulkanRHITimestampQueryPool::~VulkanRHITimestampQueryPool() {
        if (device_ != VK_NULL_HANDLE && query_pool_ != VK_NULL_HANDLE) {
            vkDestroyQueryPool(device_, query_pool_, nullptr);
            query_pool_ = VK_NULL_HANDLE;
        }
    }

    bool VulkanRHITimestampQueryPool::Reset(
        uint32_t first_query, uint32_t query_count) {
        if (query_pool_ == VK_NULL_HANDLE || first_query >= query_count_ ||
            query_count == 0 || query_count > query_count_ - first_query) {
            return false;
        }
        // A query pool belongs to one frame slot and the engine waits for that
        // slot's timeline value before ResetBindGroupPool reaches this call.
        // Host reset therefore avoids an otherwise unnecessary GPU command
        // and keeps timestamp instrumentation off the critical queue path.
        vkResetQueryPool(device_, query_pool_, first_query, query_count);
        return true;
    }

    bool VulkanRHITimestampQueryPool::GetResults(
        std::vector<uint64_t>* out_ticks,
        uint32_t first_query, uint32_t query_count) {
        if (!out_ticks || query_pool_ == VK_NULL_HANDLE ||
            first_query >= query_count_) {
            return false;
        }
        const uint32_t resolved_count =
            query_count == 0 ? query_count_ - first_query : query_count;
        if (resolved_count == 0 ||
            first_query + resolved_count > query_count_) {
            return false;
        }

        out_ticks->assign(resolved_count, 0);
        const VkResult result = vkGetQueryPoolResults(
            device_, query_pool_, first_query, resolved_count,
            sizeof(uint64_t) * out_ticks->size(), out_ticks->data(),
            sizeof(uint64_t),
            VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
        return result == VK_SUCCESS;
    }

    std::unique_ptr<IRHICommandBuffer> VulkanRHIDevice::CreateCommandBuffer(
        const RHICommandBufferDesc& desc) {
        return std::make_unique<VulkanRHICommandBuffer>(this, desc);
    }

    std::unique_ptr<IRHITimestampQueryPool>
    VulkanRHIDevice::CreateTimestampQueryPool(uint32_t query_count) {
        if (query_count == 0) {
            return nullptr;
        }
        const RHIBackendCapabilities capabilities = GetCapabilities();
        if (!capabilities.supports_timestamp_queries) {
            return nullptr;
        }

        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(NativePhysicalDevice(), &properties);
        auto query_pool = std::make_unique<VulkanRHITimestampQueryPool>(
            NativeDevice(), properties.limits.timestampPeriod, query_count);
        if (!query_pool->IsValid()) {
            return nullptr;
        }
        return query_pool;
    }

    VkInstance VulkanRHIDevice::NativeInstance() const {
        return impl_->NativeInstance();
    }

    VkDevice VulkanRHIDevice::NativeDevice() const {
        return impl_->NativeDevice();
    }

    VkQueue VulkanRHIDevice::NativeGraphicsQueue() const {
        return impl_->NativeGraphicsQueue();
    }

    uint32_t VulkanRHIDevice::NativeGraphicsQueueFamilyIndex() const {
        return impl_->GetGraphicsQueueFamilyIndex();
    }

    VkPhysicalDevice VulkanRHIDevice::NativePhysicalDevice() const {
        return impl_->NativePhysicalDevice();
    }

    VkCommandPool VulkanRHIDevice::NativeCommandPool() const {
        return impl_->NativeCommandPool();
    }

    VmaAllocator VulkanRHIDevice::NativeVmaAllocator() const {
        return impl_->NativeVmaAllocator();
    }

    VkResult VulkanRHIDevice::SubmitGraphics(
        const VkSubmitInfo& submit_info, VkFence fence) {
        std::scoped_lock lock(graphics_queue_mutex_);
        return vkQueueSubmit(
            NativeGraphicsQueue(), 1, &submit_info, fence);
    }

    VkResult VulkanRHIDevice::SubmitGraphics(
        const VkSubmitInfo2& submit_info, VkFence fence) {
        std::scoped_lock lock(graphics_queue_mutex_);
        return vkQueueSubmit2(
            NativeGraphicsQueue(), 1, &submit_info, fence);
    }

    VkResult VulkanRHIDevice::WaitGraphicsQueueIdle() {
        std::scoped_lock lock(graphics_queue_mutex_);
        return vkQueueWaitIdle(NativeGraphicsQueue());
    }
}
