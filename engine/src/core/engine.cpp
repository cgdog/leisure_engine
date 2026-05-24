#include "leisure/core/engine.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include <spdlog/spdlog.h>
#include <vulkan/vulkan.h>
#include <algorithm>
#include <chrono>

namespace leisure {
    Engine::Engine() {
    }

    Engine::~Engine() {
        // 1. Wait for GPU first (before destroying any Vulkan resources)
        if (rhi_device_) {
            rhi_device_->WaitIdle();
        }
        
        // 2. Clear scene
        if (scene_) {
            scene_->Clear();
        }
        
        // 3. Cleanup renderer
        if (renderer_) {
            renderer_->Cleanup();
        }
        
        // 4. Cleanup sync objects
        CleanupSyncObjects();

        if (window_) {
            window_.reset();
        }
        
        SPDLOG_INFO("Engine destroyed");
    }

    bool Engine::Initialize(const EngineConfig& config) {
        SPDLOG_INFO("Engine Initialize()");

        config_ = config;

        WindowConfig window_config;
        window_config.title = config.window_title;
        window_config.width = config.window_width;
        window_config.height = config.window_height;
        window_config.resizable = true;
        window_config.vsync = config.vsync;

        window_ = CreateWindow(window_config);
        
        if (!window_->Initialize()) {
            SPDLOG_ERROR("Failed to initialize window");
            return false;
        }

        window_->SetResizeCallback([this](int width, int height) {
            SPDLOG_INFO("Window resized: {}x{}", width, height);
            if (width > 0 && height > 0 && swapchain_) {
                // Wait for GPU before recreating swapchain
                renderer_->WaitIdle();
                
                // Recreate swapchain with new dimensions
                if (swapchain_->Recreate(static_cast<uint32_t>(width), static_cast<uint32_t>(height))) {
                    SPDLOG_INFO("Swapchain recreated: {}x{}", width, height);
                    
                    // Recreate sync objects to match new image count
                    CleanupSyncObjects();
                    if (!CreateSyncObjects()) {
                        SPDLOG_ERROR("Failed to recreate sync objects after resize");
                    }
                } else {
                    SPDLOG_ERROR("Failed to recreate swapchain on resize");
                }
            }
        });

        window_->SetCloseCallback([]() {
            SPDLOG_INFO("Window close requested");
        });

        RHIDeviceConfig rhi_config;
        rhi_config.application_name = "Leisure Engine";
        rhi_config.application_version = 1;
        rhi_config.validation_layers = true;

        rhi_device_ = CreateRHIDevice(rhi_config);
        
        if (!rhi_device_->Initialize()) {
            SPDLOG_ERROR("Failed to initialize RHI device");
            return false;
        }

        SPDLOG_INFO("RHI device: {}", rhi_device_->GetDeviceName());

        // Initialize swapchain
        SwapchainConfig swapchain_config;
        swapchain_config.width = static_cast<uint32_t>(window_->GetWidth());
        swapchain_config.height = static_cast<uint32_t>(window_->GetHeight());
        swapchain_config.vsync = window_config.vsync;

        swapchain_ = CreateRHISwapchain();
        
        if (!swapchain_->Initialize(rhi_device_.get(), window_.get(), swapchain_config)) {
            SPDLOG_ERROR("Failed to initialize swapchain");
            return false;
        }

        SPDLOG_INFO("Swapchain initialized: {}x{}", swapchain_->GetWidth(), swapchain_->GetHeight());
        
        // Initialize renderer
        renderer_ = rhi_device_->CreateRenderer();
        if (!renderer_->Initialize(rhi_device_.get(), swapchain_.get())) {
            SPDLOG_ERROR("Failed to initialize renderer");
            return false;
        }
        
        SPDLOG_INFO("Renderer initialized successfully");
        
        // Initialize scene manager
        scene_ = std::make_unique<Scene>();
        SPDLOG_INFO("Scene manager initialized");
        
        // Create synchronization objects
        if (!CreateSyncObjects()) {
            SPDLOG_ERROR("Failed to create synchronization objects");
            return false;
        }
        
        return true;
    }

    bool Engine::CreateSyncObjects() {
        uint32_t max_frames = config_.max_frames_in_flight;
        uint32_t swapchain_image_count = swapchain_->GetImageCount();
        
        // Use the minimum of configured value and swapchain image count
        max_frames = std::min(max_frames, swapchain_image_count);
        
        SPDLOG_INFO("Frame pacing: configured={}, swapchain={}, using {}", 
                   config_.max_frames_in_flight, swapchain_image_count, max_frames);
        
        // Create command buffers
        command_buffers_.resize(max_frames);
        for (uint32_t i = 0; i < max_frames; ++i) {
            command_buffers_[i] = rhi_device_->CreateCommandBuffer();
        }
        
        // Get native device for creating Vulkan sync objects
        VkDevice logical_device = static_cast<VkDevice>(rhi_device_->GetNativeDevice());
        
        // Create semaphores and fences
        image_available_semaphores_.resize(max_frames);
        render_finished_semaphores_.resize(max_frames);
        in_flight_fences_.resize(max_frames);
        images_in_flight_.resize(swapchain_image_count, nullptr);
        
        VkSemaphoreCreateInfo semaphore_info{};
        semaphore_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        
        VkFenceCreateInfo fence_info{};
        fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;  // Start signaled so first frame can proceed
        
        for (size_t i = 0; i < max_frames; ++i) {
            if (vkCreateSemaphore(logical_device, &semaphore_info, nullptr, 
                                 reinterpret_cast<VkSemaphore*>(&image_available_semaphores_[i])) != VK_SUCCESS ||
                vkCreateSemaphore(logical_device, &semaphore_info, nullptr, 
                                 reinterpret_cast<VkSemaphore*>(&render_finished_semaphores_[i])) != VK_SUCCESS ||
                vkCreateFence(logical_device, &fence_info, nullptr, 
                             reinterpret_cast<VkFence*>(&in_flight_fences_[i])) != VK_SUCCESS) {
                SPDLOG_ERROR("Failed to create synchronization objects for frame {}", i);
                CleanupSyncObjects();
                return false;
            }
        }
        
        current_frame_ = 0;
        SPDLOG_INFO("Created {} frames in flight", max_frames);
        return true;
    }

    void Engine::CleanupSyncObjects() {
        VkDevice logical_device = static_cast<VkDevice>(rhi_device_->GetNativeDevice());
        
        for (size_t i = 0; i < image_available_semaphores_.size(); ++i) {
            if (image_available_semaphores_[i]) {
                vkDestroySemaphore(logical_device, 
                                  static_cast<VkSemaphore>(image_available_semaphores_[i]), nullptr);
                image_available_semaphores_[i] = nullptr;
            }
            
            if (render_finished_semaphores_[i]) {
                vkDestroySemaphore(logical_device, 
                                  static_cast<VkSemaphore>(render_finished_semaphores_[i]), nullptr);
                render_finished_semaphores_[i] = nullptr;
            }
            
            if (in_flight_fences_[i]) {
                vkDestroyFence(logical_device, 
                              static_cast<VkFence>(in_flight_fences_[i]), nullptr);
                in_flight_fences_[i] = nullptr;
            }
        }
        
        command_buffers_.clear();
        images_in_flight_.clear();
    }

    void Engine::Run() {
        SPDLOG_DEBUG("Engine Run()");

        auto last_time = std::chrono::high_resolution_clock::now();

        while (window_->Update()) {
            // Calculate delta time
            auto current_time = std::chrono::high_resolution_clock::now();
            float delta_time = std::chrono::duration<float>(current_time - last_time).count();
            last_time = current_time;
            
            uint32_t max_frames = static_cast<uint32_t>(command_buffers_.size());

            // Wait for the previous frame to finish
            vkWaitForFences(
                static_cast<VkDevice>(rhi_device_->GetNativeDevice()),
                1,
                reinterpret_cast<VkFence*>(&in_flight_fences_[current_frame_]),
                VK_TRUE,
                UINT64_MAX
            );

            // Reset fence before using it
            vkResetFences(
                static_cast<VkDevice>(rhi_device_->GetNativeDevice()),
                1,
                reinterpret_cast<VkFence*>(&in_flight_fences_[current_frame_])
            );

            // Acquire next image from swapchain (signal semaphore when ready)
            uint32_t image_index = 0;
            if (!swapchain_->AcquireNextImage(image_index, image_available_semaphores_[current_frame_])) {
                SPDLOG_WARN("Failed to acquire swapchain image");
                continue;
            }

            // Note: We don't need to check images_in_flight_ here because:
            // 1. We already waited for in_flight_fences_[current_frame_] above
            // 2. The fence is now reset and ready for reuse
            // 3. Checking images_in_flight_ would cause double-wait deadlock
            
            // Mark this image as in use by current frame
            images_in_flight_[image_index] = in_flight_fences_[current_frame_];

            // Get the command buffer for this frame
            auto& command_buffer = command_buffers_[current_frame_];

            // Reset command buffer before recording new commands
            command_buffer->Reset();

            // Begin command buffer recording
            if (!command_buffer->Begin()) {
                SPDLOG_ERROR("Failed to begin command buffer");
                continue;
            }

            // Call application render callback FIRST
            // Application updates scene logic and submits draw calls
            if (render_callback_) {
                render_callback_(delta_time);
            }
            
            // Update scene (call update callbacks on all nodes)
            if (scene_) {
                scene_->Update(delta_time);
                
                // Submit all visible nodes' draw calls to renderer
                scene_->SubmitDrawCalls(renderer_.get());
            }

            // Render the frame (process all pending draw calls)
            if (!renderer_->RenderFrame(command_buffer.get(), image_index)) {
                SPDLOG_ERROR("Failed to render frame");
                continue;
            }

            // End command buffer recording
            if (!command_buffer->End()) {
                SPDLOG_ERROR("Failed to end command buffer");
                continue;
            }

            // Submit command buffer with proper synchronization
            command_buffer->Submit(
                image_available_semaphores_[current_frame_],
                render_finished_semaphores_[current_frame_],
                in_flight_fences_[current_frame_]
            );

            // Present the frame
            if (!swapchain_->Present(image_index, render_finished_semaphores_[current_frame_])) {
                SPDLOG_WARN("Failed to present frame");
            }

            // Move to next frame
            current_frame_ = (current_frame_ + 1) % max_frames;
        }

        // Wait for GPU to finish before cleanup
        if (renderer_) {
            renderer_->WaitIdle();
        }

        SPDLOG_INFO("Engine loop ended");
    }
    
    void Engine::Shutdown() {
        SPDLOG_INFO("Engine Shutdown()");
        
        // 1. First, wait for all GPU operations to complete
        // This ensures no command buffers or resources are in use
        if (rhi_device_) {
            rhi_device_->WaitIdle();
        }
        
        // 2. Clear scene (destroy all nodes)
        if (scene_) {
            scene_->Clear();
            scene_.reset();
        }
        
        // 3. Cleanup renderer resources (shaders, meshes, pipelines, etc.)
        if (renderer_) {
            renderer_->Cleanup();
            renderer_.reset();
        }
        
        // 4. Cleanup synchronization objects (semaphores, fences)
        CleanupSyncObjects();
        
        // 5. Destroy swapchain
        swapchain_.reset();
        
        // 6. Destroy RHI device
        if (rhi_device_) {
            rhi_device_.reset();
        }
        
        // 7. Destroy window
        window_.reset();
        
        SPDLOG_INFO("Engine shutdown complete");
    }
}
