#pragma once

#include <cstdint>

namespace leisure {

/** Maximum cascade count supported by the built-in shadow shaders. */
constexpr uint32_t kMaxShadowCascades = 4;

/**
 * @brief Quality and fitting settings for engine-managed directional shadows.
 *
 * The defaults provide a balanced four-cascade setup for typical indoor and
 * outdoor scenes. Increase resolution or distance only when the scene needs
 * it, because both increase shadow rendering cost or reduce texel density.
 */
struct CascadedShadowConfig {
    /** Colors each cascade differently for debugging. */
    bool visualize_cascades = false;
    /**
     * Rejects shadow casters outside each cascade's light-space volume.
     *
     * Draws that explicitly disable frustum culling remain conservative and
     * are submitted to every active cascade.
     */
    bool enable_caster_culling = true;
    /** Width and height, in texels, of each cascade layer. */
    uint32_t resolution = 2048;
    /** Active cascade count in the range [1, kMaxShadowCascades]. */
    uint32_t cascade_count = 4;
    /** Maximum camera distance covered by directional shadows. */
    float max_distance = 60.0f;
    /** Blend between uniform (0) and logarithmic (1) cascade splits. */
    float split_lambda = 0.75f;
    /** Extra light-space depth range used to retain off-frustum casters. */
    float depth_padding = 20.0f;
    /** Constant receiver depth bias used to reduce shadow acne. */
    float bias = 0.0012f;
    /** Surface-normal bias used to reduce grazing-angle artifacts. */
    float normal_bias = 0.0025f;
};

}  // namespace leisure
