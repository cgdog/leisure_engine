#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace leisure {

/** Semantic reduction rule used while reducing an RGBA8 image into mip levels. */
enum class TextureMipSemantic : uint8_t {
  Linear,
  Srgb,
  /** Decode RGB to [-1, 1], average, and renormalize each output texel. */
  NormalMap,
};

/** Owned RGBA8 pixels for one level of a 2D mip chain. */
struct TextureMipLevelRGBA8 {
  uint32_t width = 0;
  uint32_t height = 0;
  std::vector<uint8_t> pixels;
};

/**
 * Builds a complete 2D RGBA8 mip chain down to 1x1.
 *
 * RGB channels are averaged in linear light for sRGB inputs. Tangent-space
 * normal maps are decoded, averaged, and renormalized at every level. Alpha is
 * always averaged linearly. Invalid dimensions or insufficient source data
 * return an empty chain.
 */
std::vector<TextureMipLevelRGBA8>
BuildTextureMipChainRGBA8(const uint8_t *pixels, size_t data_size,
                          uint32_t width, uint32_t height,
                          TextureMipSemantic semantic);

} // namespace leisure
