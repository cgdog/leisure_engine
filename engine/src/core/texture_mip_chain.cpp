#include "leisure/core/texture_mip_chain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace leisure {
namespace {

const std::array<float, 256> &SrgbToLinearTable() {
  static const std::array<float, 256> table = [] {
    std::array<float, 256> values{};
    for (size_t index = 0; index < values.size(); ++index) {
      const float encoded = static_cast<float>(index) / 255.0f;
      values[index] = encoded <= 0.04045f
                          ? encoded / 12.92f
                          : std::pow((encoded + 0.055f) / 1.055f, 2.4f);
    }
    return values;
  }();
  return table;
}

const std::array<uint8_t, 4097> &LinearToSrgbTable() {
  static const std::array<uint8_t, 4097> table = [] {
    std::array<uint8_t, 4097> values{};
    for (size_t index = 0; index < values.size(); ++index) {
      const float linear = static_cast<float>(index) /
                           static_cast<float>(values.size() - 1);
      const float encoded = linear <= 0.0031308f
                                ? linear * 12.92f
                                : 1.055f * std::pow(linear, 1.0f / 2.4f) -
                                      0.055f;
      values[index] = static_cast<uint8_t>(std::lround(
          std::clamp(encoded, 0.0f, 1.0f) * 255.0f));
    }
    return values;
  }();
  return table;
}

uint8_t AverageLinearBytes(const uint8_t a, const uint8_t b,
                           const uint8_t c, const uint8_t d) {
  return static_cast<uint8_t>((static_cast<uint32_t>(a) + b + c + d + 2u) /
                              4u);
}

uint8_t AverageSrgbBytes(const uint8_t a, const uint8_t b, const uint8_t c,
                         const uint8_t d) {
  const auto &decode = SrgbToLinearTable();
  const auto &encode = LinearToSrgbTable();
  const float average = (decode[a] + decode[b] + decode[c] + decode[d]) * 0.25f;
  const size_t index = static_cast<size_t>(std::lround(
      std::clamp(average, 0.0f, 1.0f) *
      static_cast<float>(encode.size() - 1)));
  return encode[index];
}

float DecodeNormalByte(uint8_t value) {
  return static_cast<float>(value) * (2.0f / 255.0f) - 1.0f;
}

uint8_t EncodeNormalComponent(float value) {
  return static_cast<uint8_t>(std::lround(
      std::clamp(value * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f));
}

} // namespace

std::vector<TextureMipLevelRGBA8>
BuildTextureMipChainRGBA8(const uint8_t *pixels, size_t data_size,
                          uint32_t width, uint32_t height,
                          TextureMipSemantic semantic) {
  if (!pixels || width == 0 || height == 0 ||
      width > std::numeric_limits<size_t>::max() / 4u / height) {
    return {};
  }
  const size_t base_size = static_cast<size_t>(width) * height * 4u;
  if (data_size < base_size) {
    return {};
  }

  std::vector<TextureMipLevelRGBA8> levels;
  TextureMipLevelRGBA8 base;
  base.width = width;
  base.height = height;
  base.pixels.assign(pixels, pixels + base_size);
  levels.push_back(std::move(base));

  while (levels.back().width > 1 || levels.back().height > 1) {
    const TextureMipLevelRGBA8 &source = levels.back();
    TextureMipLevelRGBA8 target;
    target.width = std::max(1u, source.width / 2u);
    target.height = std::max(1u, source.height / 2u);
    target.pixels.resize(static_cast<size_t>(target.width) * target.height *
                         4u);

    for (uint32_t y = 0; y < target.height; ++y) {
      const uint32_t y0 = std::min(source.height - 1u, y * 2u);
      const uint32_t y1 = std::min(source.height - 1u, y0 + 1u);
      for (uint32_t x = 0; x < target.width; ++x) {
        const uint32_t x0 = std::min(source.width - 1u, x * 2u);
        const uint32_t x1 = std::min(source.width - 1u, x0 + 1u);
        const size_t offsets[4] = {
            (static_cast<size_t>(y0) * source.width + x0) * 4u,
            (static_cast<size_t>(y0) * source.width + x1) * 4u,
            (static_cast<size_t>(y1) * source.width + x0) * 4u,
            (static_cast<size_t>(y1) * source.width + x1) * 4u,
        };
        const size_t destination =
            (static_cast<size_t>(y) * target.width + x) * 4u;
        if (semantic == TextureMipSemantic::NormalMap) {
          std::array<float, 3> normal{};
          for (const size_t offset : offsets) {
            for (size_t channel = 0; channel < normal.size(); ++channel) {
              normal[channel] +=
                  DecodeNormalByte(source.pixels[offset + channel]);
            }
          }
          const float length_squared = normal[0] * normal[0] +
                                       normal[1] * normal[1] +
                                       normal[2] * normal[2];
          if (length_squared > 1.0e-12f) {
            const float inverse_length = 1.0f / std::sqrt(length_squared);
            for (float &component : normal) {
              component *= inverse_length;
            }
          } else {
            normal = {0.0f, 0.0f, 1.0f};
          }
          for (size_t channel = 0; channel < normal.size(); ++channel) {
            target.pixels[destination + channel] =
                EncodeNormalComponent(normal[channel]);
          }
        } else {
          for (size_t channel = 0; channel < 3; ++channel) {
            const uint8_t a = source.pixels[offsets[0] + channel];
            const uint8_t b = source.pixels[offsets[1] + channel];
            const uint8_t c = source.pixels[offsets[2] + channel];
            const uint8_t d = source.pixels[offsets[3] + channel];
            target.pixels[destination + channel] =
                semantic == TextureMipSemantic::Srgb
                    ? AverageSrgbBytes(a, b, c, d)
                    : AverageLinearBytes(a, b, c, d);
          }
        }
        target.pixels[destination + 3] = AverageLinearBytes(
            source.pixels[offsets[0] + 3], source.pixels[offsets[1] + 3],
            source.pixels[offsets[2] + 3], source.pixels[offsets[3] + 3]);
      }
    }
    levels.push_back(std::move(target));
  }
  return levels;
}

} // namespace leisure
