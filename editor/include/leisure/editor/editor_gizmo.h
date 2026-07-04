#pragma once

#include <span>

#include <leisure/editor/editor_bounds.h>
#include <leisure/math/math.h>

namespace leisure::editor {

enum class EditorGizmoAxis {
    None = -1,
    X = 0,
    Y = 1,
    Z = 2,
};

struct EditorTranslateGizmoDesc {
    Vec3 origin = Vec3(0.0f);
    float length = 1.0f;
    float pick_radius = 0.08f;
};

struct EditorTranslateGizmoHit {
    EditorGizmoAxis axis = EditorGizmoAxis::None;
    float ray_distance = 0.0f;
    float axis_parameter = 0.0f;
};

struct EditorTranslateGizmoScreenSegment {
    EditorGizmoAxis axis = EditorGizmoAxis::None;
    Vec2 from = Vec2(0.0f);
    Vec2 to = Vec2(0.0f);
    bool visible = false;
};

struct EditorTranslateGizmoScreenHit {
    EditorGizmoAxis axis = EditorGizmoAxis::None;
    float distance_pixels = 0.0f;
    float normalized_axis_parameter = 0.0f;
    bool handle = false;
};

Vec3 EditorGizmoAxisVector(EditorGizmoAxis axis);

bool PickEditorTranslateGizmo(const EditorRay& ray,
                              const EditorTranslateGizmoDesc& gizmo,
                              EditorTranslateGizmoHit* hit);

bool PickEditorTranslateGizmoScreen(
    const Vec2& mouse_position,
    std::span<const EditorTranslateGizmoScreenSegment> segments,
    float line_pick_radius,
    float handle_pick_radius,
    EditorTranslateGizmoScreenHit* hit);

bool ProjectRayOnEditorGizmoAxis(const EditorRay& ray,
                                 const Vec3& origin,
                                 EditorGizmoAxis axis,
                                 float* axis_parameter);
bool ProjectRayOnEditorPlane(const EditorRay& ray,
                             const Vec3& plane_origin,
                             const Vec3& plane_normal,
                             Vec3* world_position);

float ComputeEditorGizmoLength(const Vec3& origin,
                               const Vec3& camera_position);

bool ProjectEditorWorldPointToViewport(const Mat4& view_projection,
                                       const Vec3& world_position,
                                       const Vec2& viewport_min,
                                       const Vec2& viewport_max,
                                       Vec2* screen_position);

bool ProjectEditorWorldPointToViewportUnclipped(
    const Mat4& view_projection,
    const Vec3& world_position,
    const Vec2& viewport_min,
    const Vec2& viewport_max,
    Vec2* screen_position);

bool ClipEditorScreenSegmentToViewport(const Vec2& viewport_min,
                                       const Vec2& viewport_max,
                                       Vec2* from,
                                       Vec2* to);

bool HasEditorGizmoDragExceededThreshold(const Vec2& start,
                                         const Vec2& current,
                                         float threshold_pixels);

}  // namespace leisure::editor
