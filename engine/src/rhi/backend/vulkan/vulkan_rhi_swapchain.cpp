#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <Windows.h>
#endif

#include "vulkan_rhi_swapchain.h"
#include "vulkan_swapchain_policy.h"
#include "vulkan_swapchain_readback.h"
#include "vulkan_rhi_device.h"
#include "vulkan_rhi_format.h"
#include "vulkan_rhi_object.h"
#include "core/startup_trace.h"
#if defined(_WIN32)
#include "windows_vulkan_alpha_compositor.h"
#endif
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
#if defined(_WIN32)
    #define GLFW_EXPOSE_NATIVE_WIN32
    #include <GLFW/glfw3native.h>
#endif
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
         * Complete set of resources whose lifetime is tied to one native
         * swapchain. Reconfiguration builds one of these off to the side and
         * only exchanges it with the live members after every dependent
         * resource has been created successfully.
         */
        struct SwapchainBundle {
            SwapchainConfig config{};
            std::vector<PresentationSync> presentation_sync;
            size_t next_presentation_sync = 0;

            VkSwapchainKHR swapchain = VK_NULL_HANDLE;
            std::vector<VkImage> images;
            std::vector<VkImageView> image_views;
            std::vector<RHITextureState> image_states;
            uint32_t image_count = 0;
            VkFormat swapchain_format = VK_FORMAT_B8G8R8A8_SRGB;
            VkCompositeAlphaFlagBitsKHR composite_alpha =
                VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
            bool software_alpha_composition = false;
            bool capture_supported = false;

            VkImage depth_image = VK_NULL_HANDLE;
            VkImageView depth_image_view = VK_NULL_HANDLE;
            VmaAllocation depth_allocation = VK_NULL_HANDLE;
            VkFormat depth_format = VK_FORMAT_D32_SFLOAT;
            RHIFormat color_format = RHIFormat::B8G8R8A8_SRGB;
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
            // Get native Vulkan handles from RHIDevice
            instance_ = vulkan_device_->NativeInstance();
            physical_device_ = vulkan_device_->NativePhysicalDevice();
            logical_device_ = vulkan_device_->NativeDevice();
            present_queue_ = vulkan_device_->NativeGraphicsQueue();

            if (!CreateSurface(config.width, config.height)) {
                LOG_ERROR("Failed to create surface");
                return false;
            }

            SwapchainBundle initial;
            if (!CreateSwapchainBundle(config, VK_NULL_HANDLE, &initial)) {
                LOG_ERROR("Failed to create swapchain");
                return false;
            }
            if (initial.software_alpha_composition &&
                !PrepareWindowsSoftwareAlphaComposition(
                    initial.config.width, initial.config.height)) {
                DestroySwapchainBundle(initial);
                LOG_ERROR("Failed to prepare Windows Vulkan alpha "
                          "composition before the initial reveal");
                return false;
            }
            SwapWithCurrentBundle(initial);
            ++swapchain_generation_;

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
            SwapchainConfig requested = config_;
            requested.width = new_width;
            requested.height = new_height;
            return Reconfigure(requested);
        }

        bool ValidateReconfigureSurface(const SwapchainConfig& requested) {
            VkSurfaceCapabilitiesKHR capabilities{};
            if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
                    physical_device_, surface_, &capabilities) != VK_SUCCESS) {
                LOG_ERROR("Failed to query Vulkan surface capabilities for "
                          "swapchain reconfiguration");
                return false;
            }
            detail::WriteStartupTrace(
                "vulkan.swapchain.surface_capabilities",
                "requested_transparent=" +
                    std::to_string(requested.transparent) +
                    ";supported_composite_alpha=" +
                    std::to_string(static_cast<std::uint32_t>(
                        capabilities.supportedCompositeAlpha)));
            if (!vulkan_detail::SelectCompositeAlpha(
                    requested.transparent,
                    capabilities.supportedCompositeAlpha,
                    AllowsWindowsSoftwareAlphaComposition())) {
                LOG_ERROR("Vulkan surface cannot satisfy the requested {} "
                          "composite-alpha presentation (supported mask={})",
                          requested.transparent ? "transparent" : "opaque",
                          static_cast<std::uint32_t>(
                              capabilities.supportedCompositeAlpha));
                return false;
            }
            if (vkDeviceWaitIdle(logical_device_) != VK_SUCCESS) {
                LOG_ERROR("Vulkan device did not become idle before swapchain "
                          "reconfiguration");
                return false;
            }

            return true;
        }

        bool CreateSwapchainCandidate(const SwapchainConfig& requested,
                                      SwapchainBundle* candidate,
                                      bool* restore_window) {
            *restore_window = false;
            if (!CreateSwapchainBundle(requested, swapchain_, candidate)) {
                // CreateSwapchainBundle owns and destroys only candidate
                // resources on failure. The currently installed images,
                // views, depth target, and presentation semaphores are never
                // moved or destroyed by the failed transaction.
                LOG_ERROR("Requested Vulkan swapchain transaction failed; "
                          "the previous bundle remains installed");
                // With oldSwapchain set, a successful native create may retire
                // the prior handle before later candidate resources fail.
                // Installed C++ objects remain owned, but acquire capability
                // is no longer guaranteed, so never report this as a safe
                // rollback to Engine.
                if (candidate_creation_retired_old_swapchain_) {
                    presentation_valid_ = false;
                }
                *restore_window = true;
                return false;
            }
            if (candidate->software_alpha_composition &&
                !PrepareWindowsSoftwareAlphaComposition(
                    candidate->config.width, candidate->config.height)) {
                DestroySwapchainBundle(*candidate);
                // A successfully created replacement retires oldSwapchain,
                // even if preparing its presentation bridge subsequently
                // fails. Never let Engine continue against that retired
                // installed bundle.
                presentation_valid_ = false;
                LOG_ERROR("Failed to prepare Windows Vulkan alpha "
                          "composition for swapchain reconfiguration");
                return false;
            }

            // candidate becomes current in one member exchange; candidate now
            // owns the previous bundle, which is retired only after the new
            // swapchain and every dependent object are known to be complete.
            return true;
        }

        bool CommitSwapchainCandidate(
            SwapchainBundle& candidate,
            bool previous_software_alpha_composition) {
            SwapWithCurrentBundle(candidate);
            ++swapchain_generation_;
            bool compositor_transition_succeeded = true;
#if defined(_WIN32)
            if (previous_software_alpha_composition &&
                !software_alpha_composition_ &&
                software_alpha_compositor_) {
                compositor_transition_succeeded =
                    software_alpha_compositor_->Disable();
            }
#endif
            DestroySwapchainBundle(candidate);
            if (!compositor_transition_succeeded) {
                presentation_valid_ = false;
                LOG_ERROR("Vulkan swapchain changed alpha mode, but the "
                          "previous DirectComposition visual could not be "
                          "detached");
                return false;
            }
            presentation_valid_ = true;

            LOG_INFO("Swapchain recreated: {}x{}, transparent={}, "
                     "software_alpha={}",
                     config_.width, config_.height, config_.transparent,
                     software_alpha_composition_);
            return true;
        }

        bool Reconfigure(const SwapchainConfig& requested) {
            if (requested.width == 0 || requested.height == 0) {
                return false;
            }
            candidate_creation_retired_old_swapchain_ = false;
#if defined(_WIN32) && defined(LEISURE_PLATFORM_DESKTOP)
            const uint32_t previous_width = config_.width;
            const uint32_t previous_height = config_.height;
            bool software_presentation_window_resized = false;
            const auto fail_reconfiguration = [&]() {
                if (software_presentation_window_resized &&
                    !candidate_creation_retired_old_swapchain_ &&
                    !ResizeWindowsSoftwarePresentationWindow(
                        previous_width, previous_height)) {
                    presentation_valid_ = false;
                    LOG_ERROR("Failed to restore the hidden Vulkan WSI window "
                              "after swapchain reconfiguration failed");
                }
                return false;
            };
            if (software_presentation_window_ &&
                !ResizeWindowsSoftwarePresentationWindow(
                    requested.width, requested.height)) {
                LOG_ERROR("Failed to resize the hidden Vulkan WSI window for "
                          "alpha composition");
                return false;
            }
            software_presentation_window_resized =
                software_presentation_window_ != nullptr;
#else
            const auto fail_reconfiguration = []() { return false; };
#endif
            if (!ValidateReconfigureSurface(requested)) {
                return fail_reconfiguration();
            }

            const bool previous_software_alpha_composition =
                software_alpha_composition_;
            SwapchainBundle candidate;
            bool restore_window = false;
            if (!CreateSwapchainCandidate(requested, &candidate,
                                          &restore_window)) {
                return restore_window ? fail_reconfiguration() : false;
            }
            return CommitSwapchainCandidate(
                candidate, previous_software_alpha_composition);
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
        bool Present(uint32_t image_index, VkSemaphore wait_semaphore,
                     bool allow_deferred_composition) {
            const bool trace = detail::IsStartupTraceEnabled();
            using Clock = std::chrono::steady_clock;
            const auto began = trace ? Clock::now() : Clock::time_point{};
            auto native_begin = began;
            auto native_end = began;
            auto composition_begin = began;
            auto composition_end = began;
            Clock::duration publish_duration{};
            bool enqueued_compositor_copy = false;
            bool published_compositor_copy = false;
#if defined(_WIN32) && defined(LEISURE_PLATFORM_DESKTOP)
            VkSemaphore copy_finished = VK_NULL_HANDLE;
            if (software_alpha_composition_) {
                if (image_index >= swapchain_images_.size() ||
                    !alpha_readback_.Ensure(logical_device_, present_queue_,
                        vulkan_device_->NativeVmaAllocator(),
                        static_cast<VkCommandPool>(vulkan_device_->NativeCommandPool()),
                        {config_.width, config_.height}, swapchain_images_.size()) ||
                    !alpha_readback_.Submit(image_index, swapchain_images_[image_index],
                                            wait_semaphore, allow_deferred_composition,
                                            &copy_finished)) {
                    LOG_ERROR("Failed to enqueue the Vulkan frame for Windows composition");
                    presentation_valid_ = false;
                    return false;
                }
                // The transfer consumes render-finished and signals the WSI
                // semaphore associated with this particular swapchain image.
                enqueued_compositor_copy = copy_finished != wait_semaphore;
                wait_semaphore = copy_finished;
            }
#endif

            VkPresentInfoKHR present_info{};
            present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            present_info.swapchainCount = 1;
            present_info.pSwapchains = &swapchain_;
            present_info.pImageIndices = &image_index;
            
            if (wait_semaphore != VK_NULL_HANDLE) {
                present_info.waitSemaphoreCount = 1;
                present_info.pWaitSemaphores = &wait_semaphore;
            }

            const std::uint64_t serial = ++present_serial_;
            if (trace) native_begin = Clock::now();
            VkResult result = vkQueuePresentKHR(present_queue_, &present_info);
            if (trace) native_end = Clock::now();
            detail::WriteStartupTrace(
                "vulkan.present",
                "serial=" + std::to_string(serial) + ";result=" +
                    std::to_string(static_cast<int>(result)) +
                    ";composite_alpha=" +
                    std::to_string(
                        static_cast<std::uint32_t>(composite_alpha_)) +
                    ";software_alpha=" +
                    std::to_string(software_alpha_composition_) +
                    ";swapchain_generation=" +
                    std::to_string(swapchain_generation_));

            if (result == VK_ERROR_OUT_OF_DATE_KHR) {
                LOG_WARN("Swapchain out of date during present");
                return false;
            }
            if (!vulkan_detail::IsSuccessfulPresentResult(result)) {
                LOG_ERROR("Failed to present image: {}", static_cast<int>(result));
                return false;
            }
            if (result == VK_SUBOPTIMAL_KHR) {
                LOG_WARN("Swapchain suboptimal after a successful present");
            }

#if defined(_WIN32) && defined(LEISURE_PLATFORM_DESKTOP)
            if (software_alpha_composition_) {
                if (trace) composition_begin = Clock::now();
                auto* compositor = GetWindowsSoftwareAlphaCompositor();
                const bool source_bgra = swapchain_format_ == VK_FORMAT_B8G8R8A8_SRGB ||
                                         swapchain_format_ == VK_FORMAT_B8G8R8A8_UNORM;
                if (!compositor || !compositor->IsOperational() || !alpha_readback_.PublishReady(
                        allow_deferred_composition,
                        [&](std::span<const uint8_t> pixels, bool defer_upload) {
                            const auto start = trace ? Clock::now() : Clock::time_point{};
                            const bool published = defer_upload
                                ? compositor->QueuePresent(config_.width, config_.height,
                                                           pixels, source_bgra)
                                : compositor->Present(config_.width, config_.height,
                                                      pixels, source_bgra);
                            published_compositor_copy = published;
                            if (trace) publish_duration = Clock::now() - start;
                            return published;
                        })) {
                    LOG_ERROR("Failed to publish the Vulkan frame through the Windows compositor");
                    presentation_valid_ = false;
                    return false;
                }
                if (trace) composition_end = Clock::now();
            }
#else
            (void)allow_deferred_composition;
#endif
            if (trace) {
                const auto us = [](Clock::duration duration) {
                    return std::chrono::duration_cast<std::chrono::microseconds>(
                        duration).count();
                };
                detail::WriteStartupTrace(
                    "vulkan.present_timing",
                    "serial=" + std::to_string(serial) +
                    ";copy_submit_us=" + std::to_string(us(native_begin - began)) +
                    ";native_present_us=" + std::to_string(us(native_end - native_begin)) +
                    ";compose_us=" + std::to_string(us(composition_end - composition_begin)) +
                    ";upload_us=" + std::to_string(us(publish_duration)) +
                    ";copy=" + std::to_string(enqueued_compositor_copy) +
                    ";publish=" + std::to_string(published_compositor_copy) +
                    ";defer=" + std::to_string(allow_deferred_composition));
            }

            return true;
        }

        bool CreatePresentationSync(SwapchainBundle* bundle) {
            if (!bundle) {
                return false;
            }
            const uint32_t count = std::max(1u, bundle->image_count);
            bundle->presentation_sync.resize(count);
            VkSemaphoreCreateInfo create_info{};
            create_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            for (PresentationSync& sync : bundle->presentation_sync) {
                if (vkCreateSemaphore(logical_device_, &create_info, nullptr,
                                      &sync.acquire_semaphore) != VK_SUCCESS ||
                    vkCreateSemaphore(logical_device_, &create_info, nullptr,
                                      &sync.render_finished_semaphore) !=
                        VK_SUCCESS) {
                    return false;
                }
            }
            bundle->next_presentation_sync = 0;
            return true;
        }

        /**
         * @brief Gets image count.
         * 
         * @return uint32_t Number of images.
         */
        uint32_t GetImageCount() const {
            return presentation_valid_ ? swapchain_image_count_ : 0;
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

        bool SupportsCapture() const { return capture_supported_; }

        bool CaptureImage(uint32_t image_index,
                          RHISwapchainCapture* out_capture) {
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
                vulkan_detail::RecordSwapchainReadback(
                    command_buffer, image, staging_buffer, width, height);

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
                void* mapped = nullptr;
                if (vmaMapMemory(allocator, staging_allocation, &mapped) !=
                    VK_SUCCESS) {
                    LOG_ERROR("CaptureImage: failed to map staging buffer");
                    ok = false;
                } else if (vmaInvalidateAllocation(allocator, staging_allocation,
                                                   0, byte_size) != VK_SUCCESS) {
                    vmaUnmapMemory(allocator, staging_allocation);
                    LOG_ERROR("CaptureImage: failed to invalidate staging buffer");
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
        bool AllowsWindowsSoftwareAlphaComposition() const {
#if defined(_WIN32) && defined(LEISURE_PLATFORM_DESKTOP)
            if (native_surface_.type != RHINativeSurfaceType::GLFW ||
                native_surface_.handle == nullptr) {
                return false;
            }
            auto* glfw_window =
                static_cast<GLFWwindow*>(native_surface_.handle);
            return glfwGetWindowAttrib(
                       glfw_window, GLFW_TRANSPARENT_FRAMEBUFFER) ==
                   GLFW_TRUE;
#else
            return false;
#endif
        }

        bool PrepareWindowsSoftwareAlphaComposition(uint32_t width,
                                                    uint32_t height) {
#if defined(_WIN32) && defined(LEISURE_PLATFORM_DESKTOP)
            auto* compositor = GetWindowsSoftwareAlphaCompositor();
            return compositor && compositor->Prepare(width, height);
#else
            (void)width;
            (void)height;
            return false;
#endif
        }

#if defined(_WIN32) && defined(LEISURE_PLATFORM_DESKTOP)
        vulkan_detail::WindowsVulkanAlphaCompositor*
        GetWindowsSoftwareAlphaCompositor() {
            if (!AllowsWindowsSoftwareAlphaComposition()) {
                return nullptr;
            }
            if (!software_alpha_compositor_) {
                auto* glfw_window =
                    static_cast<GLFWwindow*>(native_surface_.handle);
                HWND window = glfwGetWin32Window(glfw_window);
                if (!window) {
                    LOG_ERROR("Vulkan alpha composition requires a Win32 HWND");
                    return nullptr;
                }
                software_alpha_compositor_ =
                    std::make_unique<
                        vulkan_detail::WindowsVulkanAlphaCompositor>(window);
            }
            return software_alpha_compositor_.get();
        }
#endif

        bool ResizeWindowsSoftwarePresentationWindow(uint32_t width,
                                                      uint32_t height) {
#if defined(_WIN32) && defined(LEISURE_PLATFORM_DESKTOP)
            if (!software_presentation_window_ || width == 0 || height == 0) {
                return false;
            }
            return SetWindowPos(
                       software_presentation_window_, nullptr, 0, 0,
                       static_cast<int>(width), static_cast<int>(height),
                       SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
#else
            (void)width;
            (void)height;
            return false;
#endif
        }

#if defined(_WIN32) && defined(LEISURE_PLATFORM_DESKTOP)
        bool CreateWindowsSoftwarePresentationSurface(uint32_t width,
                                                       uint32_t height,
                                                       VkResult* out_result) {
            if (!out_result || width == 0 || height == 0) {
                return false;
            }
            const HINSTANCE module = GetModuleHandleW(nullptr);
            software_presentation_window_ = CreateWindowExW(
                WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC",
                L"Leisure Vulkan WSI Surface", WS_POPUP, 0, 0,
                static_cast<int>(width), static_cast<int>(height), nullptr,
                nullptr, module, nullptr);
            if (!software_presentation_window_) {
                LOG_ERROR("Failed to create the hidden Vulkan WSI window for "
                          "alpha composition: {}",
                          GetLastError());
                return false;
            }

            VkWin32SurfaceCreateInfoKHR create_info{};
            create_info.sType =
                VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
            create_info.hinstance = module;
            create_info.hwnd = software_presentation_window_;
            *out_result = vkCreateWin32SurfaceKHR(
                instance_, &create_info, nullptr, &surface_);
            if (*out_result != VK_SUCCESS) {
                DestroyWindow(software_presentation_window_);
                software_presentation_window_ = nullptr;
                return false;
            }
            detail::WriteStartupTrace(
                "vulkan.windows_alpha.wsi_surrogate.created",
                "width=" + std::to_string(width) +
                    ";height=" + std::to_string(height));
            return true;
        }
#endif

        /**
         * @brief Creates the surface from window.
         * 
         * @return true if surface creation succeeds.
         */
        bool CreateSurface(uint32_t width, uint32_t height) {
#ifdef LEISURE_PLATFORM_DESKTOP
            if (!native_surface_.handle) {
                LOG_ERROR("Vulkan swapchain requires a valid native surface");
                return false;
            }
            VkResult result = VK_ERROR_EXTENSION_NOT_PRESENT;
            if (native_surface_.type == RHINativeSurfaceType::GLFW) {
#if defined(_WIN32)
                if (AllowsWindowsSoftwareAlphaComposition()) {
                    if (!CreateWindowsSoftwarePresentationSurface(
                            width, height, &result)) {
                        LOG_ERROR("Failed to create the hidden Vulkan WSI "
                                  "surface for alpha composition");
                        return false;
                    }
                } else
#endif
                {
                    GLFWwindow* glfw_window =
                        static_cast<GLFWwindow*>(native_surface_.handle);
                    result = glfwCreateWindowSurface(instance_, glfw_window,
                                                     nullptr, &surface_);
                }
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

        /** Builds a complete candidate without mutating the installed bundle. */
        bool CreateSwapchainBundle(const SwapchainConfig& requested,
                                   VkSwapchainKHR old_swapchain,
                                   SwapchainBundle* out_bundle) {
            if (!out_bundle) {
                return false;
            }
            SwapchainBundle candidate;
            candidate.config = requested;
            candidate_creation_retired_old_swapchain_ = false;

            const auto fail = [&]() {
                DestroySwapchainBundle(candidate);
                return false;
            };

            // Query surface capabilities
            VkSurfaceCapabilitiesKHR capabilities{};
            if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
                    physical_device_, surface_, &capabilities) != VK_SUCCESS) {
                LOG_ERROR("Failed to query surface capabilities");
                return fail();
            }

            // Choose surface format
            const std::optional<VkSurfaceFormatKHR> surface_format =
                ChooseSwapSurfaceFormat();
            if (!surface_format) {
                LOG_ERROR("Vulkan surface exposes no supported sRGB format");
                return fail();
            }
            candidate.swapchain_format = surface_format->format;
            if (!FromVulkanFormat(surface_format->format,
                                  &candidate.color_format)) {
                LOG_ERROR("Unsupported Vulkan swapchain format: {}",
                          static_cast<uint32_t>(surface_format->format));
                return fail();
            }
            
            // Choose present mode
            VkPresentModeKHR present_mode =
                ChooseSwapPresentMode(requested);
            
            // Choose extent
            VkExtent2D extent = ChooseSwapExtent(capabilities, requested);

            // Determine image count
            uint32_t image_count = vulkan_detail::SelectImageCount(
                requested.max_frames_in_flight, capabilities.minImageCount,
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
            candidate.capture_supported =
                (capabilities.supportedUsageFlags &
                 VK_IMAGE_USAGE_TRANSFER_SRC_BIT) != 0;
            if (candidate.capture_supported) {
                create_info.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            } else {
                LOG_WARN("Swapchain capture is disabled: surface does not support "
                    "TRANSFER_SRC usage");
            }
            create_info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
            create_info.preTransform = capabilities.currentTransform;
            const auto composite_alpha =
                vulkan_detail::SelectCompositeAlpha(
                    requested.transparent,
                    capabilities.supportedCompositeAlpha,
                    AllowsWindowsSoftwareAlphaComposition());
            if (!composite_alpha) {
                LOG_ERROR("Vulkan surface cannot satisfy the requested {} "
                          "composite-alpha presentation (supported mask={})",
                          requested.transparent ? "transparent" : "opaque",
                          static_cast<std::uint32_t>(
                              capabilities.supportedCompositeAlpha));
                return fail();
            }
            create_info.compositeAlpha = composite_alpha->native_mode;
            candidate.composite_alpha = composite_alpha->native_mode;
            candidate.software_alpha_composition =
                composite_alpha->software_premultiplied_composition;
            if (candidate.software_alpha_composition) {
                if (!candidate.capture_supported) {
                    LOG_ERROR("Vulkan Win32 software alpha composition "
                              "requires TRANSFER_SRC swapchain images");
                    return fail();
                }
                LOG_INFO("Vulkan Win32 alpha-capable presentation is using "
                         "the DirectComposition premultiplied alpha bridge");
            }
            create_info.presentMode = present_mode;
            create_info.clipped = vulkan_detail::SelectClipped(
                requested.allow_present_clipping);
            create_info.oldSwapchain = old_swapchain;

            if (vkCreateSwapchainKHR(logical_device_, &create_info, nullptr,
                                     &candidate.swapchain) != VK_SUCCESS) {
                LOG_ERROR("Failed to create swapchain");
                return fail();
            }
            candidate_creation_retired_old_swapchain_ =
                old_swapchain != VK_NULL_HANDLE;

            // Get swapchain images
            image_count = 0;
            if (vkGetSwapchainImagesKHR(logical_device_, candidate.swapchain,
                                        &image_count, nullptr) != VK_SUCCESS ||
                image_count == 0) {
                LOG_ERROR("Failed to query Vulkan swapchain image count");
                return fail();
            }
            candidate.images.resize(image_count);
            if (vkGetSwapchainImagesKHR(logical_device_, candidate.swapchain,
                                        &image_count,
                                        candidate.images.data()) != VK_SUCCESS ||
                image_count == 0) {
                LOG_ERROR("Failed to retrieve Vulkan swapchain images");
                return fail();
            }
            candidate.images.resize(image_count);
            candidate.image_count = image_count;
            candidate.image_states.assign(image_count,
                                          RHITextureState::Undefined);
            LOG_INFO("swapchain_image_count_: {}", candidate.image_count);

            // Create image views
            candidate.image_views.resize(image_count);
            for (uint32_t i = 0; i < image_count; ++i) {
                candidate.image_views[i] = CreateImageView(
                    candidate.images[i], surface_format->format,
                    VK_IMAGE_ASPECT_COLOR_BIT);
                if (candidate.image_views[i] == VK_NULL_HANDLE) {
                    LOG_ERROR("Failed to create image view {}", i);
                    return fail();
                }
            }

            // Create depth buffer
            if (!CreateDepthBuffer(extent.width, extent.height, &candidate)) {
                LOG_ERROR("Failed to create depth buffer");
                return fail();
            }

            if (!CreatePresentationSync(&candidate)) {
                LOG_ERROR("Failed to create swapchain synchronization");
                return fail();
            }

            candidate.config.width = extent.width;
            candidate.config.height = extent.height;

            LOG_INFO("Swapchain created with {} images", image_count);
            *out_bundle = std::move(candidate);
            candidate_creation_retired_old_swapchain_ = false;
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
        VkPresentModeKHR ChooseSwapPresentMode(
            const SwapchainConfig& config) {
            uint32_t present_mode_count;
            vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_,
                                                      &present_mode_count, nullptr);
            
            std::vector<VkPresentModeKHR> present_modes(present_mode_count);
            vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_,
                                                      &present_mode_count,
                                                      present_modes.data());

            return vulkan_detail::SelectPresentMode(
                config.presentation_policy, present_modes);
        }

        /**
         * @brief Chooses swap extent.
         * 
         * @param capabilities Surface capabilities.
         * @return VkExtent2D Chosen extent.
         */
        VkExtent2D ChooseSwapExtent(
            const VkSurfaceCapabilitiesKHR& capabilities,
            const SwapchainConfig& config) {
            if (capabilities.currentExtent.width != UINT32_MAX) {
                return capabilities.currentExtent;
            }

            VkExtent2D actual_extent = {
                std::clamp(config.width, capabilities.minImageExtent.width,
                           capabilities.maxImageExtent.width),
                std::clamp(config.height, capabilities.minImageExtent.height,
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
        bool CreateDepthBuffer(uint32_t width, uint32_t height,
                               SwapchainBundle* bundle) {
            if (!bundle) {
                return false;
            }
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
                               &bundle->depth_image,
                               &bundle->depth_allocation,
                               nullptr) != VK_SUCCESS) {
                LOG_ERROR("Failed to create depth image");
                return false;
            }

            bundle->depth_image_view = CreateImageView(
                bundle->depth_image, depth_format,
                VK_IMAGE_ASPECT_DEPTH_BIT);
            if (bundle->depth_image_view == VK_NULL_HANDLE) {
                LOG_ERROR("Failed to create depth image view");
                return false;
            }

            bundle->depth_format = depth_format;
            LOG_INFO("Depth buffer created: {}x{}", width, height);
            return true;
        }

        /**
         * @brief Cleans up all resources.
         */
        void Cleanup() {
#if defined(_WIN32)
            if (software_alpha_compositor_) {
                software_alpha_compositor_->Disable();
                software_alpha_compositor_.reset();
            }
#endif
            SwapchainBundle current;
            SwapWithCurrentBundle(current);
            DestroySwapchainBundle(current);

            if (surface_ != VK_NULL_HANDLE) {
                vkDestroySurfaceKHR(instance_, surface_, nullptr);
                surface_ = VK_NULL_HANDLE;
            }
#if defined(_WIN32) && defined(LEISURE_PLATFORM_DESKTOP)
            if (software_presentation_window_) {
                DestroyWindow(software_presentation_window_);
                software_presentation_window_ = nullptr;
            }
#endif
        }

        void DestroySwapchainBundle(SwapchainBundle& bundle) {
            for (PresentationSync& sync : bundle.presentation_sync) {
                if (sync.acquire_semaphore != VK_NULL_HANDLE) {
                    vkDestroySemaphore(logical_device_, sync.acquire_semaphore,
                                       nullptr);
                    sync.acquire_semaphore = VK_NULL_HANDLE;
                }
                if (sync.render_finished_semaphore != VK_NULL_HANDLE) {
                    vkDestroySemaphore(logical_device_,
                                       sync.render_finished_semaphore, nullptr);
                    sync.render_finished_semaphore = VK_NULL_HANDLE;
                }
            }
            bundle.presentation_sync.clear();
            bundle.next_presentation_sync = 0;

            // Destroy depth resources
            if (bundle.depth_image_view != VK_NULL_HANDLE) {
                vkDestroyImageView(logical_device_, bundle.depth_image_view,
                                   nullptr);
                bundle.depth_image_view = VK_NULL_HANDLE;
            }
            if (bundle.depth_image != VK_NULL_HANDLE) {
                vmaDestroyImage(vulkan_device_->NativeVmaAllocator(),
                                bundle.depth_image,
                                bundle.depth_allocation);
                bundle.depth_image = VK_NULL_HANDLE;
                bundle.depth_allocation = VK_NULL_HANDLE;
            }

            // Destroy image views
            for (auto& image_view : bundle.image_views) {
                if (image_view != VK_NULL_HANDLE) {
                    vkDestroyImageView(logical_device_, image_view, nullptr);
                    image_view = VK_NULL_HANDLE;
                }
            }
            bundle.image_views.clear();

            bundle.images.clear();
            bundle.image_states.clear();
            
            if (bundle.swapchain != VK_NULL_HANDLE) {
                vkDestroySwapchainKHR(logical_device_, bundle.swapchain,
                                      nullptr);
                bundle.swapchain = VK_NULL_HANDLE;
            }
            bundle.image_count = 0;
            bundle.capture_supported = false;
            bundle.software_alpha_composition = false;
        }

        /** Exchanges every installed swapchain-dependent member as one unit. */
        void SwapWithCurrentBundle(SwapchainBundle& bundle) {
#if defined(_WIN32) && defined(LEISURE_PLATFORM_DESKTOP)
            alpha_readback_.Release();
#endif
            using std::swap;
            swap(config_, bundle.config);
            swap(presentation_sync_, bundle.presentation_sync);
            swap(next_presentation_sync_, bundle.next_presentation_sync);
            swap(swapchain_, bundle.swapchain);
            swap(swapchain_images_, bundle.images);
            swap(image_views_, bundle.image_views);
            swap(image_states_, bundle.image_states);
            swap(swapchain_image_count_, bundle.image_count);
            swap(swapchain_format_, bundle.swapchain_format);
            swap(composite_alpha_, bundle.composite_alpha);
            swap(software_alpha_composition_,
                 bundle.software_alpha_composition);
            swap(capture_supported_, bundle.capture_supported);
            swap(depth_image_, bundle.depth_image);
            swap(depth_image_view_, bundle.depth_image_view);
            swap(depth_allocation_, bundle.depth_allocation);
            swap(depth_format_, bundle.depth_format);
            swap(color_format_, bundle.color_format);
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
        VkCompositeAlphaFlagBitsKHR composite_alpha_ =
            VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        bool software_alpha_composition_ = false;
#if defined(_WIN32)
        std::unique_ptr<vulkan_detail::WindowsVulkanAlphaCompositor>
            software_alpha_compositor_;
#if defined(LEISURE_PLATFORM_DESKTOP)
        vulkan_detail::WindowsAlphaReadbackQueue alpha_readback_;
        HWND software_presentation_window_ = nullptr;
#endif
#endif
        std::uint64_t present_serial_ = 0;
        std::uint64_t swapchain_generation_ = 0;
        bool capture_supported_ = false;
        bool presentation_valid_ = true;
        bool candidate_creation_retired_old_swapchain_ = false;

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

    bool VulkanRHISwapchain::Reconfigure(const SwapchainConfig& config) {
        return impl_->Reconfigure(config);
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
        out_image->allow_deferred_composition = false;
        out_image->present_token = std::make_unique<VulkanRHIPresentToken>(
            this, image_index, acquire_semaphore, render_finished_semaphore);
        return true;
    }

    bool VulkanRHISwapchain::Present(RHIAcquiredImage&& image) {
        auto* token =
            AsVulkan<VulkanRHIPresentToken>(image.present_token.get());
        if (!token || token->owner_ != this ||
            token->image_index_ != image.image_index || !token->submitted_) {
            LOG_ERROR("Cannot present an invalid or unsubmitted Vulkan image");
            return false;
        }
        const bool presented = impl_->Present(
            image.image_index, token->render_finished_semaphore_,
            image.allow_deferred_composition);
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

    bool VulkanRHISwapchain::SupportsCapture() const {
        return impl_->SupportsCapture();
    }

    RHIFormat VulkanRHISwapchain::GetColorFormat() const {
        return impl_->GetColorFormat();
    }
} // namespace leisure
