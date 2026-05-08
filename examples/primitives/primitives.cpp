#include <leisure/core/engine.h>
#include <spdlog/spdlog.h>

int main() {
    spdlog::set_level(spdlog::level::debug);
    SPDLOG_INFO("Primitives example.");
    
    leisure::Engine engine;
    
    if (!engine.Initialize()) {
        SPDLOG_ERROR("Failed to initialize engine");
        return -1;
    }
    
    engine.Run();
    
    SPDLOG_INFO("Application exited successfully");
    return 0;
}
