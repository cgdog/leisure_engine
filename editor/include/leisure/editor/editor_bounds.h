#pragma once

#include <leisure/editor/editor_document.h>
#include <leisure/math/math.h>

namespace leisure::editor {

struct EditorLocalBounds {
    Vec3 min = Vec3(0.0f);
    Vec3 max = Vec3(0.0f);
};

struct EditorRay {
    Vec3 origin = Vec3(0.0f);
    Vec3 direction = Vec3(0.0f, 0.0f, -1.0f);
};

struct EditorWorldBounds {
    Vec3 center = Vec3(0.0f);
    float radius = 0.0f;
};

bool GetEditorMeshLocalBounds(
    const EditorMeshComponentData& mesh,
    EditorLocalBounds* bounds);

bool ComputeEditorWorldBounds(
    const Mat4& world_from_local,
    const EditorLocalBounds& local_bounds,
    EditorWorldBounds* world_bounds);

float ComputeEditorFrameDistance(
    float bounds_radius,
    float vertical_fov_radians,
    float aspect_ratio,
    float padding = 1.35f);

bool IntersectEditorRayBounds(
    const EditorRay& ray,
    const Mat4& world_from_local,
    const EditorLocalBounds& bounds,
    float* world_distance);

}  // namespace leisure::editor
