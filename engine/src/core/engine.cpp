#include "leisure/core/engine.h"
#include <spdlog/spdlog.h>

namespace leisure {
    bool Engine::Initialize() {
        spdlog::set_level(spdlog::level::debug);
        SPDLOG_INFO("Engine Initialize()");
        SPDLOG_DEBUG("Some debug message");
        return true;
    }

    void Engine::Run() {
        SPDLOG_DEBUG("Engine Run()");
    }
}