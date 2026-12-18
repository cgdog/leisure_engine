#pragma once

#include "leisure/rhi/rhi_image_readback.h"
#include "leisure/rhi/rhi_swapchain.h"
#include <cstring>
#include <limits>

namespace leisure::detail {
struct ImageReadbackLayout {
  uint32_t width = 0;
  uint32_t height = 0;
  bool bgra = false;

  bool Set(uint32_t w, uint32_t h, RHIFormat format) {
    bgra = format == RHIFormat::B8G8R8A8_SRGB ||
           format == RHIFormat::B8G8R8A8_UNORM;
    if ((!bgra && format != RHIFormat::R8G8B8A8_SRGB &&
         format != RHIFormat::R8G8B8A8_UNORM) ||
        !w || !h || size_t(w) > (std::numeric_limits<size_t>::max)() / h / 4)
      return false;
    width = w;
    height = h;
    return true;
  }

  size_t RowSize() const { return size_t(width) * 4; }
  size_t Size() const { return RowSize() * height; }

  bool Copy(const uint8_t *src, size_t bytes, size_t pitch, RHISwapchainCapture &out) const {
    if (!src || !width || !height || pitch < RowSize() || bytes < RowSize() ||
        (bytes - RowSize()) / pitch < height - 1u)
      return false;
    out.width = width;
    out.height = height;
    out.rgba8.resize(Size());
    for (uint32_t y = 0; y < height; ++y) {
      const auto *row = src + y * pitch;
      auto *dst = out.rgba8.data() + y * RowSize();
      if (!bgra) {
        std::memcpy(dst, row, RowSize());
        continue;
      }
      for (size_t i = 0; i < RowSize(); i += 4) {
        dst[i] = row[i + 2];
        dst[i + 1] = row[i + 1];
        dst[i + 2] = row[i];
        dst[i + 3] = row[i + 3];
      }
    }
    return true;
  }
};
} // namespace leisure::detail
