#pragma once

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace leisure::detail {

// Match the engine's original stb LDR-to-float transfer. Alpha is coverage.
inline std::vector<float> LinearizeLdrImageRgba(std::span<const uint8_t> rgba) {
    assert(rgba.size() % 4 == 0);
    static const auto linear_rgb = [] {
        std::array<float, 256> values{};
        for (std::size_t value = 0; value < values.size(); ++value) {
            values[value] = std::pow(static_cast<float>(value) / 255.0f, 2.2f);
        }
        return values;
    }();

    std::vector<float> pixels(rgba.size());
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        pixels[i] = linear_rgb[rgba[i]];
        pixels[i + 1] = linear_rgb[rgba[i + 1]];
        pixels[i + 2] = linear_rgb[rgba[i + 2]];
        pixels[i + 3] = static_cast<float>(rgba[i + 3]) / 255.0f;
    }
    return pixels;
}

} // namespace leisure::detail
