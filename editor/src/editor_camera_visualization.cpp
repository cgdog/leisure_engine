#include <leisure/editor/editor_camera_visualization.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace leisure::editor {
namespace {

constexpr float kCameraVisualizationEpsilon = 0.0001f;

struct ClosestPointSegment2DResult {
    float distance = 0.0f;
};

Vec3 NormalizeAxisOrDefault(const Vec3& axis, const Vec3& fallback) {
    return Length(axis) > kCameraVisualizationEpsilon ?
        Normalize(axis) : fallback;
}

Vec3 PerpendicularAxis(const Vec3& axis) {
    const Vec3 reference =
        std::abs(axis.y) < 0.95f ? Vec3(0.0f, 1.0f, 0.0f) :
                                   Vec3(1.0f, 0.0f, 0.0f);
    return Normalize(Cross(reference, axis));
}

bool ClosestPointSegment2D(
    const Vec2& point, const Vec2& from, const Vec2& to,
    ClosestPointSegment2DResult* result) {
    if (!result) {
        return false;
    }
    const Vec2 segment = to - from;
    const float length_squared = Dot(segment, segment);
    if (length_squared <= kCameraVisualizationEpsilon) {
        return false;
    }
    const float parameter =
        Clamp(Dot(point - from, segment) / length_squared, 0.0f, 1.0f);
    const Vec2 closest = from + segment * parameter;
    result->distance = Length(point - closest);
    return true;
}

}  // namespace

float ComputeEditorCameraFrustumVisualFarPlane(
    float near_plane, float far_plane, float reference_length) {
    const float safe_near = std::max(near_plane, 0.001f);
    const float safe_far = std::max(far_plane, safe_near + 0.001f);
    const float safe_reference =
        std::max(reference_length, safe_near * 4.0f);
    return Clamp(safe_reference, safe_near + 0.001f, safe_far);
}

std::array<EditorCameraFrustumLine, kEditorCameraFrustumLineCount>
BuildEditorCameraFrustumLines(const EditorCameraFrustumDesc& desc) {
    const Vec3 forward =
        NormalizeAxisOrDefault(desc.forward, Vec3(0.0f, 0.0f, -1.0f));
    Vec3 right = desc.right - forward * Dot(desc.right, forward);
    right = NormalizeAxisOrDefault(right, PerpendicularAxis(forward));
    Vec3 up = desc.up - forward * Dot(desc.up, forward) -
        right * Dot(desc.up, right);
    up = NormalizeAxisOrDefault(up, Normalize(Cross(right, forward)));

    const float vertical_fov =
        Clamp(desc.vertical_fov, Radians(1.0f), Radians(175.0f));
    const float aspect_ratio = std::max(desc.aspect_ratio, 0.001f);
    const float visual_far = ComputeEditorCameraFrustumVisualFarPlane(
        desc.near_plane, desc.far_plane, desc.visual_far_plane);
    const float half_height =
        std::tan(vertical_fov * 0.5f) * visual_far;
    const float half_width = half_height * aspect_ratio;
    const Vec3 center = desc.origin + forward * visual_far;

    const Vec3 top_left =
        center - right * half_width + up * half_height;
    const Vec3 top_right =
        center + right * half_width + up * half_height;
    const Vec3 bottom_right =
        center + right * half_width - up * half_height;
    const Vec3 bottom_left =
        center - right * half_width - up * half_height;

    return {
        EditorCameraFrustumLine{desc.origin, top_left},
        EditorCameraFrustumLine{desc.origin, top_right},
        EditorCameraFrustumLine{desc.origin, bottom_right},
        EditorCameraFrustumLine{desc.origin, bottom_left},
        EditorCameraFrustumLine{top_left, top_right},
        EditorCameraFrustumLine{top_right, bottom_right},
        EditorCameraFrustumLine{bottom_right, bottom_left},
        EditorCameraFrustumLine{bottom_left, top_left},
    };
}

bool PickEditorCameraFrustumScreen(
    const Vec2& mouse_position,
    const Vec2& origin_position,
    bool origin_visible,
    std::span<const EditorCameraFrustumScreenLine> lines,
    float line_pick_radius,
    float origin_pick_radius,
    EditorCameraFrustumScreenHit* hit) {
    if (!hit || line_pick_radius <= 0.0f || origin_pick_radius <= 0.0f) {
        return false;
    }

    EditorCameraFrustumScreenHit best_hit;
    float best_distance = std::numeric_limits<float>::max();
    if (origin_visible) {
        const float origin_distance = Length(mouse_position - origin_position);
        if (origin_distance <= origin_pick_radius) {
            best_distance = origin_distance;
            best_hit.distance_pixels = origin_distance;
            best_hit.origin = true;
        }
    }

    for (const EditorCameraFrustumScreenLine& line : lines) {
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

}  // namespace leisure::editor
