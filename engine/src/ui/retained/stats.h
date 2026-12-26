#pragma once

#include <leisure/ui/overlay_ui.h>

#include <algorithm>
#include <chrono>

namespace leisure::retained {

inline double NowMilliseconds() {
    using Clock = std::chrono::steady_clock;
    return std::chrono::duration<double, std::milli>(
               Clock::now().time_since_epoch())
        .count();
}

inline void AddElapsedMilliseconds(float& target, double start_ms) {
    target += static_cast<float>(std::max(0.0, NowMilliseconds() - start_ms));
}

class ScopedStatsTimer {
public:
    explicit ScopedStatsTimer(float& target)
        : target_(&target), start_ms_(NowMilliseconds()) {}

    ~ScopedStatsTimer() {
        if (target_) {
            AddElapsedMilliseconds(*target_, start_ms_);
        }
    }

    ScopedStatsTimer(const ScopedStatsTimer&) = delete;
    ScopedStatsTimer& operator=(const ScopedStatsTimer&) = delete;

private:
    float* target_ = nullptr;
    double start_ms_ = 0.0;
};

}  // namespace leisure::retained
