#include "leisure/core/engine.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include <spdlog/spdlog.h>
#include <vulkan/vulkan.h>

namespace leisure {
    Engine::Engine() {
    }

    Engine::~Engine() {
        if (renderer_) {
            renderer_->Cleanup();
        }
        
        if (rhi_device_) {
            rhi_device_->WaitIdle();
        }
        SPDLOG_INFO("Engine destroyed");
    }

    bool Engine::Initialize() {
        spdlog::set_level(spdlog::level::debug);
        SPDLOG_INFO("Engine Initialize()");

        WindowConfig window_config;
        window_config.title = "Leisure Engine - Primitives";
        window_config.width = 1280;
        window_config.height = 720;
        window_config.resizable = true;
        window_config.vsync = true;

        window_ = CreateWindow(window_config);
        
        if (!window_->Initialize()) {
            SPDLOG_ERROR("Failed to initialize window");
            return false;
        }

        window_->SetResizeCallback([this](int width, int height) {
            SPDLOG_INFO("Window resized: {}x{}", width, height);
            if (width > 0 && height > 0 && swapchain_) {
                // Recreate swapchain with new dimensions
                if (!swapchain_->Recreate(static_cast<uint32_t>(width), static_cast<uint32_t>(height))) {
                    SPDLOG_ERROR("Failed to recreate swapchain on resize");
                } else {
                    SPDLOG_INFO("Swapchain recreated: {}x{}", width, height);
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

        SPDLOG_INFO("Vulkan device: {}", rhi_device_->GetDeviceName());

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
        
        return true;
    }

    void Engine::Run() {
        SPDLOG_DEBUG("Engine Run()");

        // Create command buffers for each frame in flight (3 frames)
        const uint32_t MAX_FRAMES_IN_FLIGHT = 3;
        std::vector<std::unique_ptr<IRHICommandBuffer>> command_buffers;
        for (uint32_t i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
            command_buffers.push_back(rhi_device_->CreateCommandBuffer());
        }

        while (window_->Update()) {
            // Acquire next image from swapchain (swapchain handles fence waiting internally)
            uint32_t image_index = 0;
            if (!swapchain_->AcquireNextImage(image_index)) {
                SPDLOG_WARN("Failed to acquire swapchain image");
                continue;
            }

            // Get current frame index for synchronization
            uint32_t frame_index = swapchain_->GetCurrentFrameIndex();

            // Get the command buffer for this frame
            auto& command_buffer = command_buffers[frame_index];

            // Get synchronization objects using frame_index
            void* wait_semaphore = swapchain_->GetImageAvailableSemaphore(frame_index);
            void* signal_semaphore = swapchain_->GetRenderFinishedSemaphore(frame_index);
            void* fence = swapchain_->GetInFlightFence(frame_index);

            // Render frame using renderer
            if (!renderer_->RenderFrame(command_buffer.get(), image_index)) {
                SPDLOG_WARN("Failed to render frame");
            }

            // Submit command buffer with proper synchronization
            command_buffer->Submit(wait_semaphore, signal_semaphore, fence);

            // Present the frame
            if (!swapchain_->Present(image_index)) {
                SPDLOG_WARN("Failed to present frame");
            }
        }

        // Wait for GPU to finish before cleanup
        if (renderer_) {
            renderer_->WaitIdle();
        }

        SPDLOG_INFO("Engine loop ended");
    }
}
