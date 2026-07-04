#include <leisure/editor/editor_gizmo.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace leisure::editor {
namespace {

constexpr float kGizmoEpsilon = 0.000001f;
constexpr float kDefaultScreenScale = 0.18f;
constexpr float kMinimumGizmoLength = 0.65f;
constexpr float kMaximumGizmoLength = 8.0f;

struct ClosestRaySegmentResult {
    float ray_parameter = 0.0f;
    float segment_parameter = 0.0f;
    float distance = 0.0f;
};

struct ClosestPointSegment2DResult {
    float parameter = 0.0f;
    float distance = 0.0f;
};

bool ClosestRaySegment(
    const EditorRay& ray, const Vec3& segment_origin,
    const Vec3& segment_direction, float segment_length,
    ClosestRaySegmentResult* result) {
    if (!result || segment_length <= kGizmoEpsilon ||
        Length(ray.direction) <= kGizmoEpsilon ||
        Length(segment_direction) <= kGizmoEpsilon) {
        return false;
    }

    const Vec3 ray_direction = Normalize(ray.direction);
    const Vec3 axis = Normalize(segment_direction);
    const Vec3 w = ray.origin - segment_origin;
    const float a = Dot(ray_direction, ray_direction);
    const float b = Dot(ray_direction, axis);
    const float c = Dot(axis, axis);
    const float d = Dot(ray_direction, w);
    const float e = Dot(axis, w);
    const float denominator = a * c - b * b;

    float ray_parameter = 0.0f;
    float segment_parameter = 0.0f;
    if (std::abs(denominator) <= kGizmoEpsilon) {
        segment_parameter = Clamp(e, 0.0f, segment_length);
    } else {
        ray_parameter = (b * e - c * d) / denominator;
        segment_parameter = (a * e - b * d) / denominator;
        if (ray_parameter < 0.0f) {
            ray_parameter = 0.0f;
        }
        segment_parameter =
            Clamp(segment_parameter, 0.0f, segment_length);
    }

    const Vec3 segment_point =
        segment_origin + axis * segment_parameter;
    ray_parameter = std::max(
        0.0f, Dot(segment_point - ray.origin, ray_direction));
    const Vec3 ray_point = ray.origin + ray_direction * ray_parameter;
    segment_parameter =
        Clamp(Dot(ray_point - segment_origin, axis), 0.0f,
              segment_length);
    const Vec3 refined_segment_point =
        segment_origin + axis * segment_parameter;
    ray_parameter = std::max(
        0.0f, Dot(refined_segment_point - ray.origin, ray_direction));
    const Vec3 refined_ray_point =
        ray.origin + ray_direction * ray_parameter;

    result->ray_parameter = ray_parameter;
    result->segment_parameter = segment_parameter;
    result->distance = Length(refined_ray_point - refined_segment_point);
    return true;
}

bool ClosestPointSegment2D(
    const Vec2& point, const Vec2& from, const Vec2& to,
    ClosestPointSegment2DResult* result) {
    if (!result) {
        return false;
    }
    const Vec2 segment = to - from;
    const float length_squared = Dot(segment, segment);
    if (length_squared <= kGizmoEpsilon) {
        return false;
    }
    const float parameter =
        Clamp(Dot(point - from, segment) / length_squared, 0.0f, 1.0f);
    const Vec2 closest = from + segment * parameter;
    result->parameter = parameter;
    result->distance = Length(point - closest);
    return true;
}

}  // namespace

Vec3 EditorGizmoAxisVector(EditorGizmoAxis axis) {
    switch (axis) {
    case EditorGizmoAxis::X:
        return Vec3(1.0f, 0.0f, 0.0f);
    case EditorGizmoAxis::Y:
        return Vec3(0.0f, 1.0f, 0.0f);
    case EditorGizmoAxis::Z:
        return Vec3(0.0f, 0.0f, 1.0f);
    case EditorGizmoAxis::None:
    default:
        return Vec3(0.0f);
    }
}

bool PickEditorTranslateGizmo(
    const EditorRay& ray, const EditorTranslateGizmoDesc& gizmo,
    EditorTranslateGizmoHit* hit) {
    if (!hit || gizmo.length <= kGizmoEpsilon ||
        gizmo.pick_radius <= kGizmoEpsilon) {
        return false;
    }

    const std::array<EditorGizmoAxis, 3> axes = {
        EditorGizmoAxis::X,
        EditorGizmoAxis::Y,
        EditorGizmoAxis::Z,
    };
    EditorTranslateGizmoHit best_hit;
    float best_distance = std::numeric_limits<float>::max();
    for (EditorGizmoAxis axis : axes) {
        ClosestRaySegmentResult result;
        if (!ClosestRaySegment(ray, gizmo.origin,
                               EditorGizmoAxisVector(axis), gizmo.length,
                               &result)) {
            continue;
        }
        if (result.distance > gizmo.pick_radius ||
            result.ray_parameter >= best_distance) {
            continue;
        }
        best_distance = result.ray_parameter;
        best_hit.axis = axis;
        best_hit.ray_distance = result.ray_parameter;
        best_hit.axis_parameter = result.segment_parameter;
    }

    if (best_hit.axis == EditorGizmoAxis::None) {
        return false;
    }
    *hit = best_hit;
    return true;
}

bool PickEditorTranslateGizmoScreen(
    const Vec2& mouse_position,
    std::span<const EditorTranslateGizmoScreenSegment> segments,
    float line_pick_radius,
    float handle_pick_radius,
    EditorTranslateGizmoScreenHit* hit) {
    if (!hit || line_pick_radius <= 0.0f || handle_pick_radius <= 0.0f) {
        return false;
    }

    EditorTranslateGizmoScreenHit best_hit;
    float best_score = std::numeric_limits<float>::max();
    for (const EditorTranslateGizmoScreenSegment& segment : segments) {
        if (!segment.visible || segment.axis == EditorGizmoAxis::None) {
            continue;
        }

        const float handle_distance = Length(mouse_position - segment.to);
        if (handle_distance <= handle_pick_radius &&
            handle_distance < best_score) {
            best_score = handle_distance;
            best_hit.axis = segment.axis;
            best_hit.distance_pixels = handle_distance;
            best_hit.normalized_axis_parameter = 1.0f;
            best_hit.handle = true;
        }

        ClosestPointSegment2DResult closest;
        if (!ClosestPointSegment2D(
                mouse_position, segment.from, segment.to, &closest)) {
            continue;
        }
        if (closest.distance <= line_pick_radius &&
            closest.distance < best_score) {
            best_score = closest.distance;
            best_hit.axis = segment.axis;
            best_hit.distance_pixels = closest.distance;
            best_hit.normalized_axis_parameter = closest.parameter;
            best_hit.handle = false;
        }
    }

    if (best_hit.axis == EditorGizmoAxis::None) {
        return false;
    }
    *hit = best_hit;
    return true;
}

bool ProjectRayOnEditorGizmoAxis(
    const EditorRay& ray, const Vec3& origin, EditorGizmoAxis axis,
    float* axis_parameter) {
    if (!axis_parameter || axis == EditorGizmoAxis::None ||
        Length(ray.direction) <= kGizmoEpsilon) {
        return false;
    }

    const Vec3 ray_direction = Normalize(ray.direction);
    const Vec3 axis_direction = EditorGizmoAxisVector(axis);
    const Vec3 w = ray.origin - origin;
    const float a = Dot(ray_direction, ray_direction);
    const float b = Dot(ray_direction, axis_direction);
    const float c = Dot(axis_direction, axis_direction);
    const float d = Dot(ray_direction, w);
    const float e = Dot(axis_direction, w);
    const float denominator = a * c - b * b;
    if (std::abs(denominator) <= kGizmoEpsilon) {
        return false;
    }

    *axis_parameter = (a * e - b * d) / denominator;
    return true;
}

bool ProjectRayOnEditorPlane(const EditorRay& ray,
                             const Vec3& plane_origin,
                             const Vec3& plane_normal,
                             Vec3* world_position) {
    if (!world_position || Length(ray.direction) <= kGizmoEpsilon ||
        Length(plane_normal) <= kGizmoEpsilon) {
        return false;
    }

    const Vec3 ray_direction = Normalize(ray.direction);
    const Vec3 normal = Normalize(plane_normal);
    const float denominator = Dot(ray_direction, normal);
    if (std::abs(denominator) <= kGizmoEpsilon) {
        return false;
    }

    const float ray_parameter =
        Dot(plane_origin - ray.origin, normal) / denominator;
    if (ray_parameter < 0.0f) {
        return false;
    }

    *world_position = ray.origin + ray_direction * ray_parameter;
    return true;
}

float ComputeEditorGizmoLength(
    const Vec3& origin, const Vec3& camera_position) {
    const float distance = Length(origin - camera_position);
    return Clamp(distance * kDefaultScreenScale,
                 kMinimumGizmoLength, kMaximumGizmoLength);
}

bool ProjectEditorWorldPointToViewport(
    const Mat4& view_projection, const Vec3& world_position,
    const Vec2& viewport_min, const Vec2& viewport_max,
    Vec2* screen_position) {
    Vec2 projected;
    if (!ProjectEditorWorldPointToViewportUnclipped(
            view_projection, world_position, viewport_min, viewport_max,
            &projected)) {
        return false;
    }
    if (projected.x < viewport_min.x || projected.x > viewport_max.x ||
        projected.y < viewport_min.y || projected.y > viewport_max.y) {
        return false;
    }
    if (screen_position) {
        *screen_position = projected;
    }
    return true;
}

bool ProjectEditorWorldPointToViewportUnclipped(
    const Mat4& view_projection, const Vec3& world_position,
    const Vec2& viewport_min, const Vec2& viewport_max,
    Vec2* screen_position) {
    if (!screen_position ||
        viewport_max.x <= viewport_min.x ||
        viewport_max.y <= viewport_min.y) {
        return false;
    }

    Vec4 clip = view_projection * Vec4(world_position, 1.0f);
    if (clip.w <= kGizmoEpsilon) {
        return false;
    }
    const Vec3 ndc = Vec3(clip) / clip.w;
    if (ndc.z < 0.0f || ndc.z > 1.0f) {
        return false;
    }

    const Vec2 viewport_size = viewport_max - viewport_min;
    *screen_position = Vec2(
        viewport_min.x + (ndc.x * 0.5f + 0.5f) * viewport_size.x,
        viewport_min.y + (1.0f - (ndc.y * 0.5f + 0.5f)) *
            viewport_size.y);
    return true;
}

bool ClipEditorScreenSegmentToViewport(
    const Vec2& viewport_min, const Vec2& viewport_max,
    Vec2* from, Vec2* to) {
    if (!from || !to ||
        viewport_max.x <= viewport_min.x ||
        viewport_max.y <= viewport_min.y) {
        return false;
    }

    const Vec2 start = *from;
    const Vec2 delta = *to - *from;
    float enter = 0.0f;
    float exit = 1.0f;
    auto clip_edge = [&enter, &exit](float p, float q) {
        if (std::abs(p) <= kGizmoEpsilon) {
            return q >= 0.0f;
        }
        const float t = q / p;
        if (p < 0.0f) {
            if (t > exit) {
                return false;
            }
            enter = std::max(enter, t);
        } else {
            if (t < enter) {
                return false;
            }
            exit = std::min(exit, t);
        }
        return true;
    };

    if (!clip_edge(-delta.x, from->x - viewport_min.x) ||
        !clip_edge(delta.x, viewport_max.x - from->x) ||
        !clip_edge(-delta.y, from->y - viewport_min.y) ||
        !clip_edge(delta.y, viewport_max.y - from->y) ||
        enter > exit) {
        return false;
    }

    *from = start + delta * enter;
    *to = start + delta * exit;
    return Length(*to - *from) > kGizmoEpsilon;
}

bool HasEditorGizmoDragExceededThreshold(
    const Vec2& start, const Vec2& current, float threshold_pixels) {
    if (threshold_pixels <= 0.0f) {
        return true;
    }
    const Vec2 delta = current - start;
    return Dot(delta, delta) >= threshold_pixels * threshold_pixels;
}

}  // namespace leisure::editor
