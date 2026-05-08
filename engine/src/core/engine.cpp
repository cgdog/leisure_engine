#include "leisure/core/engine.h"
#include <spdlog/spdlog.h>

namespace leisure {
    Engine::Engine() {
    }

    Engine::~Engine() {
        SPDLOG_INFO("Engine destroyed");
    }

    bool Engine::Initialize() {
        SPDLOG_INFO("Engine Initialize()");
        WindowConfig window_config;
        window_config.title = "Leisure Engine - Primitives";
        window_config.width = 1280;
        window_config.height = 720;
        window_config.resizable = true;
        window_config.vsync = true;

        window_ = std::make_unique<Window>(window_config);
        
        if (!window_->Initialize()) {
            SPDLOG_ERROR("Failed to initialize window");
            return false;
        }

        window_->SetResizeCallback([](int width, int height) {
            SPDLOG_INFO("Window resized: {}x{}", width, height);
        });

        window_->SetCloseCallback([]() {
            SPDLOG_INFO("Window close requested");
        });
        
        return true;
    }

    void Engine::Run() {
        SPDLOG_DEBUG("Engine Run()");

        while (window_->Update()) {
            window_->SwapBuffers();
        }

        SPDLOG_INFO("Engine loop ended");
    }
}
