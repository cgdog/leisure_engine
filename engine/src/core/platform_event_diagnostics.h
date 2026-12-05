#pragma once

#include <chrono>
#include <cmath>
#include <cstdint>
#include <utility>

#include <spdlog/spdlog.h>

namespace leisure::detail {

// Private, backend-neutral event-call measurement. The optional clocks make
// duration/UTC boundaries testable without sleeping or changing system time.
// UTC brackets the monotonic interval; it is never used to compute duration.
template <typename SteadyClock = std::chrono::steady_clock,
          typename WallClock = std::chrono::system_clock,
          typename Callable>
bool MeasurePlatformEventCall(double threshold_ms, uint64_t& sequence,
                              const char* source, double* elapsed_ms,
                              Callable&& operation) {
    const bool diagnose = std::isfinite(threshold_ms) && threshold_ms > 0.0;
    if (!diagnose && !elapsed_ms) {
        return std::forward<Callable>(operation)();
    }
    const uint64_t event_id = diagnose ? ++sequence : 0;
    const auto wall_begin = diagnose ? WallClock::now() : typename WallClock::time_point{};
    const auto begin = SteadyClock::now();
    const bool success = std::forward<Callable>(operation)();
    const auto end = SteadyClock::now();
    const auto wall_end = diagnose ? WallClock::now() : typename WallClock::time_point{};
    const double duration_ms =
        std::chrono::duration<double, std::milli>(end - begin).count();
    if (elapsed_ms) *elapsed_ms = duration_ms;
    if (diagnose && duration_ms >= threshold_ms) {
        const auto unix_begin_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            wall_begin.time_since_epoch()).count();
        const auto unix_end_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            wall_end.time_since_epoch()).count();
        // Runtime severity filtering still applies when Release compiles
        // general LOG_* macros out. This describes elapsed time, not CPU busy
        // time, successful Presents, or a diagnosed OS/GPU cause.
        spdlog::info("Platform event long call source={} event_id={} "
                     "elapsed_ms={:.4f} utc_begin_unix_ms={} utc_end_unix_ms={} "
                     "success={} threshold_ms={:.4f}",
                     source, event_id, duration_ms, unix_begin_ms, unix_end_ms,
                     success, threshold_ms);
    }
    return success;
}

} // namespace leisure::detail
