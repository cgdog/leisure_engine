#pragma once

#include <cstdint>

namespace leisure {

/** Bit mask selecting one or more scene/render layers. */
using LayerMask = uint64_t;

/** Number of addressable layer bits. */
constexpr uint32_t kMaxLayers = 64;
/** Default layer assigned to new scene nodes. */
constexpr LayerMask kDefaultLayer = LayerMask{1};
/** Mask selecting every valid layer. */
constexpr LayerMask kAllLayers = ~LayerMask{0};

/** Returns one layer bit, or zero when layer is out of range. */
constexpr LayerMask LayerBit(uint32_t layer) {
    return layer < kMaxLayers ? (LayerMask{1} << layer) : LayerMask{0};
}

}  // namespace leisure
