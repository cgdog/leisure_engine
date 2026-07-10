#pragma once

#include <spdlog/spdlog.h>

namespace leisure {

/** Global severity threshold for Leisure logging macros. */
enum class LogLevel {
    Trace,
    Debug,
    Info,
    Warn,
    Error,
    Critical,
    Off,
};

/** Changes the process-wide logging severity threshold. */
inline void SetLogLevel(LogLevel level) {
    spdlog::level::level_enum mapped_level = spdlog::level::info;
    switch (level) {
        case LogLevel::Trace:
            mapped_level = spdlog::level::trace;
            break;
        case LogLevel::Debug:
            mapped_level = spdlog::level::debug;
            break;
        case LogLevel::Info:
            mapped_level = spdlog::level::info;
            break;
        case LogLevel::Warn:
            mapped_level = spdlog::level::warn;
            break;
        case LogLevel::Error:
            mapped_level = spdlog::level::err;
            break;
        case LogLevel::Critical:
            mapped_level = spdlog::level::critical;
            break;
        case LogLevel::Off:
            mapped_level = spdlog::level::off;
            break;
    }
    spdlog::set_level(mapped_level);
}

}  // namespace leisure

#define LOG_TRACE SPDLOG_TRACE
#define LOG_DEBUG SPDLOG_DEBUG
#define LOG_INFO SPDLOG_INFO
#define LOG_WARN SPDLOG_WARN
#define LOG_ERROR SPDLOG_ERROR
#define LOG_CRITICAL SPDLOG_CRITICAL
