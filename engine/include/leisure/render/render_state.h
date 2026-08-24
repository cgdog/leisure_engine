#pragma once

#include <cstddef>
#include <cstdint>

#include "leisure/rhi/rhi_constants.h"

namespace leisure {

enum class DepthCompareOp : uint32_t {
    Never = 0, Less = 1, Equal = 2, LessOrEqual = 3,
    Greater = 4, NotEqual = 5, GreaterOrEqual = 6, Always = 7,
};

enum class BlendFactor : uint32_t {
    Zero, One, SourceColor, OneMinusSourceColor, DestinationColor,
    OneMinusDestinationColor, SourceAlpha, OneMinusSourceAlpha,
    DestinationAlpha, OneMinusDestinationAlpha,
};

enum class BlendOp : uint32_t {
    Add, Subtract, ReverseSubtract, Min, Max,
};

/** Material-selected scene ordering. */
enum class RenderQueue : uint8_t {
    Opaque, Skybox, Transparent,
};

/** Complete backend-independent fixed-function state owned by a Material. */
struct RenderState {
    RenderQueue render_queue = RenderQueue::Opaque;
    uint32_t topology = Topology::TriangleList;
    uint32_t polygon_mode = PolygonMode::Fill;
    uint32_t cull_mode = CullMode::Back;
    uint32_t front_face = FrontFace::CounterClockwise;
    uint32_t color_write_mask = ColorComponent::RGBA;
    bool depth_test_enable = true;
    bool depth_write_enable = true;
    DepthCompareOp depth_compare_op = DepthCompareOp::Less;
    bool blend_enable = false;
    BlendFactor source_color_blend_factor = BlendFactor::SourceAlpha;
    BlendFactor destination_color_blend_factor =
        BlendFactor::OneMinusSourceAlpha;
    BlendOp color_blend_op = BlendOp::Add;
    BlendFactor source_alpha_blend_factor = BlendFactor::One;
    BlendFactor destination_alpha_blend_factor =
        BlendFactor::OneMinusSourceAlpha;
    BlendOp alpha_blend_op = BlendOp::Add;

    bool operator==(const RenderState&) const = default;
};

constexpr RenderQueue ResolveRenderQueue(
    RenderQueue declared_queue, bool blend_enabled) {
    if (declared_queue == RenderQueue::Skybox) return RenderQueue::Skybox;
    return declared_queue == RenderQueue::Transparent || blend_enabled
        ? RenderQueue::Transparent : RenderQueue::Opaque;
}

constexpr uint8_t RenderQueueOrder(RenderQueue queue) {
    return static_cast<uint8_t>(queue);
}

/** Stable ordering shared by serial and parallel transparent preparation. */
constexpr bool TransparentDrawOrderBefore(
    int32_t lhs_priority, float lhs_distance_sq, size_t lhs_source_index,
    int32_t rhs_priority, float rhs_distance_sq, size_t rhs_source_index) {
    if (lhs_priority != rhs_priority) {
        return lhs_priority < rhs_priority;
    }
    if (lhs_distance_sq != rhs_distance_sq) {
        return lhs_distance_sq > rhs_distance_sq;
    }
    return lhs_source_index < rhs_source_index;
}

/**
 * A priority layer has one renderer-owned scene-color meaning.
 *
 * Both semantics use the portable gSceneColor binding, so mixing them within
 * one priority would make otherwise distance-sorted draws observe different
 * inputs only by accident. Put those materials in distinct priorities.
 */
constexpr bool TransparentPriorityFrameInputsAdmit(
    bool uses_opaque_scene_color, bool uses_composited_scene_color) {
    return !(uses_opaque_scene_color && uses_composited_scene_color);
}

}  // namespace leisure
