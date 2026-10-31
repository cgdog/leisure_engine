#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace leisure {

// Internal boundary helpers. Engine-facing path strings are UTF-8; filesystem
// operations retain the native path. Avoid locale-dependent path.string().
inline std::filesystem::path PathFromUtf8(std::string_view value) {
    return std::filesystem::path(std::u8string(value.begin(), value.end()));
}

inline std::string PathToUtf8(const std::filesystem::path& value) {
    const auto utf8 = value.u8string();
    return std::string(utf8.begin(), utf8.end());
}

inline std::string GenericPathToUtf8(const std::filesystem::path& value) {
    const auto utf8 = value.generic_u8string();
    return std::string(utf8.begin(), utf8.end());
}

}  // namespace leisure
