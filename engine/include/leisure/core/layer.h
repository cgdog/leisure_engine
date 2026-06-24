#pragma once

#include <cstdint>

namespace leisure {

using LayerMask = uint64_t;

constexpr uint32_t kMaxLayers = 64;
constexpr LayerMask kDefaultLayer = LayerMask{1};
constexpr LayerMask kAllLayers = ~LayerMask{0};

constexpr LayerMask LayerBit(uint32_t layer) {
    return layer < kMaxLayers ? (LayerMask{1} << layer) : LayerMask{0};
}

}  // namespace leisure
