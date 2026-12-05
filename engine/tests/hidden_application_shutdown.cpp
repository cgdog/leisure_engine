#include <leisure/core/engine.h>
#include <leisure/rhi/rhi_factory.h>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <utility>

namespace {

bool CheckHiddenShutdown(leisure::RHIBackend backend, bool tick,
                         const std::filesystem::path& runtime_root) {
    leisure::Engine engine;
    leisure::EngineConfig config;
    config.application_name = "leisure_hidden_shutdown_test";
    config.window_initially_visible = false;
    config.window_width = 96;
    config.window_height = 64;
    config.graphics_backend = backend;
    config.enable_graphics_debug_validation = false;
    if (!runtime_root.empty()) config.runtime_path_overrides.runtime_root = runtime_root;
    const auto initialized = engine.Initialize(config);
    if (!initialized) {
        std::cerr << initialized.message << '\n';
        return false;
    }
    int suspended = 0;
    int stopped = 0;
    leisure::ApplicationCallbacks callbacks;
    callbacks.on_suspended_tick = [&] {
        ++suspended;
        engine.RequestShutdown();
    };
    callbacks.on_shutdown = [&](leisure::Engine&) { ++stopped; };
    leisure::Application app(std::move(callbacks));
    bool tick_returned = false;
    if (tick) tick_returned = engine.Tick(app);
    else engine.Run(app);
    const int stopped_before_return = stopped;
    // Keep the application alive through explicit teardown also on a regression.
    engine.Shutdown();
    std::cout << (tick ? "Tick" : "Run") << " backend=" << leisure::GetRHIBackendName(backend)
              << " suspended=" << suspended << " stopped_before_return=" << stopped_before_return
              << " stopped_after_teardown=" << stopped << " tick_returned=" << tick_returned << '\n';
    return !tick_returned && suspended == 1 && stopped_before_return == 1 && stopped == 1;
}

}  // namespace

int main(int argc, char** argv) {
    const std::filesystem::path root = argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path{};
    const auto backends = leisure::GetSupportedRHIBackends();
    bool passed = !backends.empty();
    for (const auto backend : backends) {
        for (const bool tick : {false, true}) {
            if (!CheckHiddenShutdown(backend, tick, root)) passed = false;
        }
    }
    return passed ? EXIT_SUCCESS : EXIT_FAILURE;
}
