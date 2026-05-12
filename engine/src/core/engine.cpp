#include "leisure/core/engine.h"
#include "leisure/rhi/rhi_command_buffer.h"
#include <spdlog/spdlog.h>

namespace leisure {
    Engine::Engine() {
    }

    Engine::~Engine() {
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
        
        return true;
    }

    void Engine::Run() {
        SPDLOG_DEBUG("Engine Run()");

        while (window_->Update()) {
            // Render frame using swapchain
            uint32_t image_index = 0;
            if (swapchain_->AcquireNextImage(image_index)) {
                // Clear the screen with dark blue color using swapchain's internal command buffer
                float clear_color[4] = {0.2f, 0.4f, 0.6f, 1.0f};
                if (!swapchain_->Clear(image_index, clear_color)) {
                    SPDLOG_WARN("Failed to clear frame");
                }
                
                // Present the frame
                if (!swapchain_->Present(image_index)) {
                    SPDLOG_WARN("Failed to present frame");
                }
            }
        }

        SPDLOG_INFO("Engine loop ended");
    }
}
