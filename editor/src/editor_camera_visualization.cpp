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
    const float visual_near =
        std::min(std::max(desc.near_plane, 0.001f), visual_far - 0.0005f);

    float far_half_height = 0.0f;
    float near_half_height = 0.0f;
    if (desc.orthographic) {
        far_half_height = std::max(desc.orthographic_size, 0.001f) * 0.5f;
        near_half_height = far_half_height;
    } else {
        const float half_fov_tangent = std::tan(vertical_fov * 0.5f);
        far_half_height = half_fov_tangent * visual_far;
        near_half_height = half_fov_tangent * visual_near;
    }
    const float far_half_width = far_half_height * aspect_ratio;
    const float near_half_width = near_half_height * aspect_ratio;

    const Vec3 far_center = desc.origin + forward * visual_far;
    const Vec3 far_top_left =
        far_center - right * far_half_width + up * far_half_height;
    const Vec3 far_top_right =
        far_center + right * far_half_width + up * far_half_height;
    const Vec3 far_bottom_right =
        far_center + right * far_half_width - up * far_half_height;
    const Vec3 far_bottom_left =
        far_center - right * far_half_width - up * far_half_height;

    const Vec3 near_center = desc.origin + forward * visual_near;
    const Vec3 near_top_left =
        near_center - right * near_half_width + up * near_half_height;
    const Vec3 near_top_right =
        near_center + right * near_half_width + up * near_half_height;
    const Vec3 near_bottom_right =
        near_center + right * near_half_width - up * near_half_height;
    const Vec3 near_bottom_left =
        near_center - right * near_half_width - up * near_half_height;

    if (desc.orthographic) {
        return {
            EditorCameraFrustumLine{near_top_left, far_top_left},
            EditorCameraFrustumLine{near_top_right, far_top_right},
            EditorCameraFrustumLine{near_bottom_right, far_bottom_right},
            EditorCameraFrustumLine{near_bottom_left, far_bottom_left},
            EditorCameraFrustumLine{far_top_left, far_top_right},
            EditorCameraFrustumLine{far_top_right, far_bottom_right},
            EditorCameraFrustumLine{far_bottom_right, far_bottom_left},
            EditorCameraFrustumLine{far_bottom_left, far_top_left},
            EditorCameraFrustumLine{near_top_left, near_top_right},
            EditorCameraFrustumLine{near_top_right, near_bottom_right},
            EditorCameraFrustumLine{near_bottom_right, near_bottom_left},
            EditorCameraFrustumLine{near_bottom_left, near_top_left},
        };
    }

    return {
        EditorCameraFrustumLine{desc.origin, far_top_left},
        EditorCameraFrustumLine{desc.origin, far_top_right},
        EditorCameraFrustumLine{desc.origin, far_bottom_right},
        EditorCameraFrustumLine{desc.origin, far_bottom_left},
        EditorCameraFrustumLine{far_top_left, far_top_right},
        EditorCameraFrustumLine{far_top_right, far_bottom_right},
        EditorCameraFrustumLine{far_bottom_right, far_bottom_left},
        EditorCameraFrustumLine{far_bottom_left, far_top_left},
        EditorCameraFrustumLine{near_top_left, near_top_right},
        EditorCameraFrustumLine{near_top_right, near_bottom_right},
        EditorCameraFrustumLine{near_bottom_right, near_bottom_left},
        EditorCameraFrustumLine{near_bottom_left, near_top_left},
    };
}

Vec3 BuildEditorCameraFrustumAimHandle(
    const EditorCameraFrustumDesc& desc) {
    const Vec3 forward =
        NormalizeAxisOrDefault(desc.forward, Vec3(0.0f, 0.0f, -1.0f));
    const float visual_far = ComputeEditorCameraFrustumVisualFarPlane(
        desc.near_plane, desc.far_plane, desc.visual_far_plane);
    return desc.origin + forward * visual_far;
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

bool PickEditorCameraFrustumAimHandleScreen(
    const Vec2& mouse_position,
    const Vec2& handle_position,
    bool handle_visible,
    float handle_pick_radius,
    EditorCameraFrustumScreenHit* hit) {
    if (!hit || handle_pick_radius <= 0.0f || !handle_visible) {
        return false;
    }

    const float handle_distance = Length(mouse_position - handle_position);
    if (handle_distance > handle_pick_radius) {
        return false;
    }

    hit->distance_pixels = handle_distance;
    hit->origin = false;
    return true;
}

}  // namespace leisure::editor
