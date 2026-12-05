// Deterministic regression for the real private platform-call helper.
// Simulated clock reversal never changes host time; no sleep or window is used.
#include "core/platform_event_diagnostics.h"
#include <spdlog/sinks/ostream_sink.h>
#include <algorithm>
#include <array>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <vector>

static_assert(SPDLOG_ACTIVE_LEVEL == SPDLOG_LEVEL_OFF);
struct FakeSteady {
    using duration = std::chrono::nanoseconds;
    using time_point = std::chrono::time_point<FakeSteady, duration>;
    static inline int calls = 0;
    static inline int64_t elapsed_ns = 0;
    static time_point now() { return time_point(duration(calls++ == 0 ? 0 : elapsed_ns)); }
};
struct FakeWall {
    using duration = std::chrono::milliseconds;
    using time_point = std::chrono::time_point<FakeWall, duration>;
    static inline int calls = 0;
    static inline int64_t begin_ms = 1000000, end_ms = 1000900;
    static time_point now() { return time_point(duration(calls++ == 0 ? begin_ms : end_ms)); }
};

int main() {
    std::ostringstream records;
    auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(records);
    auto logger = std::make_shared<spdlog::logger>("platform-actual-header", sink);
    logger->set_pattern("%v");
    spdlog::set_default_logger(logger);
    spdlog::set_level(spdlog::level::info);
    unsigned pass = 0, fail = 0, invocations = 0;
    auto check = [&](bool ok, const char* text) {
        std::cout << (ok ? "PASS " : "FAIL ") << text << '\n';
        ok ? ++pass : ++fail;
    };
    auto reset = [&](int64_t ns) {
        records.str(""); records.clear(); FakeSteady::calls = FakeWall::calls = 0;
        FakeSteady::elapsed_ns = ns;
        FakeWall::begin_ms = 1000000; FakeWall::end_ms = 1000900;
        invocations = 0;
    };
    uint64_t sequence = 7;
    for (const double threshold : {0., -1., std::numeric_limits<double>::quiet_NaN(),
                                  std::numeric_limits<double>::infinity()}) {
        reset(825000000);
        const bool result = leisure::detail::MeasurePlatformEventCall<FakeSteady, FakeWall>(
            threshold, sequence, "window_update.normal", nullptr,
            [&] { ++invocations; return false; });
        check(!result && invocations == 1 && sequence == 7 && records.str().empty() &&
              FakeSteady::calls == 0 && FakeWall::calls == 0,
              "disabled invalid/zero threshold preserves one false call and no timer/log");
    }
    reset(825387400);
    double elapsed = -1;
    bool result = leisure::detail::MeasurePlatformEventCall<FakeSteady, FakeWall>(
        0., sequence, "window_update.normal", &elapsed, [&] { ++invocations; return true; });
    check(result && invocations == 1 && std::abs(elapsed - 825.3874) < 1e-9 &&
          records.str().empty() && sequence == 7 && FakeSteady::calls == 2 && FakeWall::calls == 0,
          "scope-only records monotonic duration without UTC, diagnostics or sequence");
    reset(49000000);
    leisure::detail::MeasurePlatformEventCall<FakeSteady, FakeWall>(
        50., sequence, "window_update.normal", nullptr, [] { return true; });
    check(records.str().empty() && sequence == 8, "below-threshold call counted but not logged");
    reset(50000000);
    leisure::detail::MeasurePlatformEventCall<FakeSteady, FakeWall>(
        50., sequence, "presentation_changes", &elapsed, [] { return false; });
    check(records.str().find("source=presentation_changes event_id=9 elapsed_ms=50.0000") != std::string::npos &&
          records.str().find("success=false threshold_ms=50.0000") != std::string::npos,
          "threshold inclusive and false result attributed to actual presentation invocation");
    reset(825387400);
    FakeWall::end_ms = 999000; // Simulated wall clock adjustment; no OS time change.
    result = leisure::detail::MeasurePlatformEventCall<FakeSteady, FakeWall>(
        50., sequence, "window_update.hidden", &elapsed, [&] { ++invocations; return true; });
    const std::string long_record = records.str();
    check(result && invocations == 1 && std::abs(elapsed - 825.3874) < 1e-9 &&
          long_record.find("utc_begin_unix_ms=1000000 utc_end_unix_ms=999000") != std::string::npos,
          "wall clock reversal retained honestly; elapsed uses independent steady clock");
    check(long_record.find("source=window_update.hidden event_id=10") != std::string::npos &&
          std::count(long_record.begin(), long_record.end(), '\n') == 1,
          "one hidden call emits one source-specific record with independent invocation ID");
    reset(900000000);
    spdlog::set_level(spdlog::level::warn);
    leisure::detail::MeasurePlatformEventCall<FakeSteady, FakeWall>(
        50., sequence, "window_update.normal", &elapsed, [] { return true; });
    check(records.str().empty() && sequence == 11 && elapsed == 900.,
          "Release runtime warning filter suppresses info without changing measurement");
    spdlog::set_level(spdlog::level::info);
    reset(100000000);
    bool propagated = false;
    try {
        leisure::detail::MeasurePlatformEventCall<FakeSteady, FakeWall>(
            50., sequence, "window_update.normal", nullptr, []() -> bool { throw std::runtime_error("sentinel"); });
    } catch (const std::runtime_error& e) { propagated = std::string(e.what()) == "sentinel"; }
    check(propagated && records.str().empty(), "operation exception propagates; no fabricated completion record");
    std::cout << "checks " << pass << " pass " << fail << " fail\n";
    std::cout << "captured_long_record\n" << long_record;
    return fail ? 1 : 0;
}
