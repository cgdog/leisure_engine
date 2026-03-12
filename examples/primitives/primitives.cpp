#include <leisure/core/engine.h>
#include <spdlog/spdlog.h>

int main() {
    SPDLOG_INFO("Primitives example.");
    leisure::Engine engine;
    engine.Initialize();
    engine.Run();
    return 0;
}