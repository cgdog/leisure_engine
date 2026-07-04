#include <leisure/editor/editor_light_visualization.h>

#include <algorithm>
#include <limits>

namespace leisure::editor {
namespace {

constexpr float kLightVisualizationEpsilon = 0.0001f;

struct ClosestPointSegment2DResult {
    float distance = 0.0f;
};

Vec3 NormalizeOrDefaultLightAxis(const Vec3& value, const Vec3& fallback) {
    return Length(value) > kLightVisualizationEpsilon ?
        Normalize(value) : Normalize(fallback);
}

bool ClosestPointSegment2D(
    const Vec2& point, const Vec2& from, const Vec2& to,
    ClosestPointSegment2DResult* result) {
    if (!result) {
        return false;
    }
    const Vec2 segment = to - from;
    const float length_squared = Dot(segment, segment);
    if (length_squared <= kLightVisualizationEpsilon) {
        return false;
    }
    const float parameter =
        Clamp(Dot(point - from, segment) / length_squared, 0.0f, 1.0f);
    const Vec2 closest = from + segment * parameter;
    result->distance = Length(point - closest);
    return true;
}

}  // namespace

float ComputeEditorLightVisualLength(float range, float reference_length) {
    const float safe_reference = std::max(reference_length, 0.25f);
    const float safe_range = std::max(range, 0.0f);
    if (safe_range <= kLightVisualizationEpsilon) {
        return safe_reference;
    }
    return Clamp(safe_reference, 0.25f, safe_range);
}

EditorLightOverlay BuildEditorLightOverlay(
    const EditorLightOverlayDesc& desc) {
    EditorLightOverlay overlay;
    overlay.origin = desc.origin;
    const float visual_length =
        ComputeEditorLightVisualLength(desc.range, desc.visual_length);

    switch (desc.type) {
    case EditorLightType::Directional: {
        const Vec3 direction = NormalizeOrDefaultLightAxis(
            desc.direction, Vec3(0.0f, -1.0f, 0.0f));
        overlay.lines[0] = EditorLightOverlayLine{
            .from = desc.origin - direction * visual_length * 0.5f,
            .to = desc.origin + direction * visual_length * 0.5f,
            .visible = true,
        };
        break;
    }
    case EditorLightType::Spot:
    case EditorLightType::Area: {
        const Vec3 direction = NormalizeOrDefaultLightAxis(
            desc.direction, Vec3(0.0f, -1.0f, 0.0f));
        overlay.lines[0] = EditorLightOverlayLine{
            .from = desc.origin,
            .to = desc.origin + direction * visual_length,
            .visible = true,
        };
        break;
    }
    case EditorLightType::Point:
        overlay.lines[0] = EditorLightOverlayLine{
            .from = desc.origin,
            .to = desc.origin + Vec3(visual_length, 0.0f, 0.0f),
            .visible = true,
        };
        break;
    case EditorLightType::Ambient:
    default:
        break;
    }

    return overlay;
}

bool PickEditorLightOverlayScreen(
    const Vec2& mouse_position,
    const Vec2& origin_position,
    bool origin_visible,
    std::span<const EditorLightOverlayScreenLine> lines,
    float line_pick_radius,
    float origin_pick_radius,
    EditorLightOverlayScreenHit* hit) {
    if (!hit || line_pick_radius <= 0.0f || origin_pick_radius <= 0.0f) {
        return false;
    }

    EditorLightOverlayScreenHit best_hit;
    float best_distance = std::numeric_limits<float>::max();
    if (origin_visible) {
        const float origin_distance = Length(mouse_position - origin_position);
        if (origin_distance <= origin_pick_radius) {
            best_distance = origin_distance;
            best_hit.distance_pixels = origin_distance;
            best_hit.origin = true;
        }
    }

    for (const EditorLightOverlayScreenLine& line : lines) {
        if (!line.visible) {
            continue;
        }

        ClosestPointSegment2DResult closest;
        if (!ClosestPointSegment2D(
                mouse_position, line.from, line.to, &closest)) {
            continue;
        }
        if (closest.distance <= line_pick_radius &&
            closest.distance < best_distance) {
            best_distance = closest.distance;
            best_hit.distance_pixels = closest.distance;
            best_hit.origin = false;
        }
    }

    if (best_distance == std::numeric_limits<float>::max()) {
        return false;
    }
    *hit = best_hit;
    return true;
}

bool PickEditorLightOverlayOriginScreen(
    const Vec2& mouse_position,
    const Vec2& origin_position,
    bool origin_visible,
    std::span<const EditorLightOverlayScreenLine>,
    float,
    float origin_pick_radius,
    EditorLightOverlayScreenHit* hit) {
    if (!hit || origin_pick_radius <= 0.0f || !origin_visible) {
        return false;
    }

    const float origin_distance = Length(mouse_position - origin_position);
    if (origin_distance > origin_pick_radius) {
        return false;
    }

    hit->distance_pixels = origin_distance;
    hit->origin = true;
    return true;
}

bool PickEditorLightOverlayDirectionHandleScreen(
    const Vec2& mouse_position,
    std::span<const EditorLightOverlayScreenLine> lines,
    float handle_pick_radius,
    EditorLightOverlayScreenHit* hit) {
    if (!hit || handle_pick_radius <= 0.0f) {
        return false;
    }

    EditorLightOverlayScreenHit best_hit;
    float best_distance = std::numeric_limits<float>::max();
    for (const EditorLightOverlayScreenLine& line : lines) {
        if (!line.visible) {
            continue;
        }

        const float handle_distance = Length(mouse_position - line.to);
        if (handle_distance <= handle_pick_radius &&
            handle_distance < best_distance) {
            best_distance = handle_distance;
            best_hit.distance_pixels = handle_distance;
            best_hit.origin = false;
        }
    }

    if (best_distance == std::numeric_limits<float>::max()) {
        return false;
    }
    *hit = best_hit;
    return true;
}

}  // namespace leisure::editor
