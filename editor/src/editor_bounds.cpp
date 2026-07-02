#include <leisure/editor/editor_bounds.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace leisure::editor {
namespace {

constexpr float kHalfExtent = 0.5f;
constexpr float kThinPickExtent = 0.001f;
constexpr float kRayEpsilon = 0.000001f;

EditorLocalBounds BoundsFromExtents(const Vec3& extents) {
    return {
        .min = -extents,
        .max = extents,
    };
}

float AxisValue(const Vec3& value, int axis) {
    switch (axis) {
    case 0:
        return value.x;
    case 1:
        return value.y;
    case 2:
    default:
        return value.z;
    }
}

std::array<Vec3, 8> BoundsCorners(const EditorLocalBounds& bounds) {
    return {
        Vec3(bounds.min.x, bounds.min.y, bounds.min.z),
        Vec3(bounds.max.x, bounds.min.y, bounds.min.z),
        Vec3(bounds.min.x, bounds.max.y, bounds.min.z),
        Vec3(bounds.max.x, bounds.max.y, bounds.min.z),
        Vec3(bounds.min.x, bounds.min.y, bounds.max.z),
        Vec3(bounds.max.x, bounds.min.y, bounds.max.z),
        Vec3(bounds.min.x, bounds.max.y, bounds.max.z),
        Vec3(bounds.max.x, bounds.max.y, bounds.max.z),
    };
}

}  // namespace

bool GetEditorMeshLocalBounds(
    const EditorMeshComponentData& mesh,
    EditorLocalBounds* bounds) {
    if (!bounds) {
        return false;
    }

    if (mesh.kind == "gltf") {
        *bounds = BoundsFromExtents(Vec3(1.5f));
        return true;
    }

    if (mesh.kind != "procedural") {
        return false;
    }

    if (mesh.name == "sphere" || mesh.name == "icosphere") {
        *bounds = BoundsFromExtents(Vec3(kHalfExtent));
        return true;
    }
    if (mesh.name == "quad" || mesh.name == "plane") {
        *bounds = {
            .min = Vec3(-kHalfExtent, -kHalfExtent, -kThinPickExtent),
            .max = Vec3(kHalfExtent, kHalfExtent, kThinPickExtent),
        };
        return true;
    }
    if (mesh.name == "capsule") {
        *bounds = BoundsFromExtents(
            Vec3(kHalfExtent, kHalfExtent * 2.0f, kHalfExtent));
        return true;
    }
    if (mesh.name == "cube" || mesh.name == "cylinder" ||
        mesh.name == "cone") {
        *bounds = BoundsFromExtents(Vec3(kHalfExtent));
        return true;
    }

    return false;
}

bool ComputeEditorWorldBounds(
    const Mat4& world_from_local,
    const EditorLocalBounds& local_bounds,
    EditorWorldBounds* world_bounds) {
    if (!world_bounds) {
        return false;
    }

    const std::array<Vec3, 8> corners = BoundsCorners(local_bounds);
    Vec3 world_min(std::numeric_limits<float>::max());
    Vec3 world_max(std::numeric_limits<float>::lowest());
    for (const Vec3& corner : corners) {
        const Vec3 world_corner =
            Vec3(world_from_local * Vec4(corner, 1.0f));
        world_min = Min(world_min, world_corner);
        world_max = Max(world_max, world_corner);
    }

    world_bounds->center = (world_min + world_max) * 0.5f;
    world_bounds->radius = 0.0f;
    for (const Vec3& corner : corners) {
        const Vec3 world_corner =
            Vec3(world_from_local * Vec4(corner, 1.0f));
        world_bounds->radius = std::max(
            world_bounds->radius,
            Length(world_corner - world_bounds->center));
    }
    return world_bounds->radius > kRayEpsilon;
}

float ComputeEditorFrameDistance(
    float bounds_radius,
    float vertical_fov_radians,
    float aspect_ratio,
    float padding) {
    const float safe_radius = std::max(bounds_radius, 0.1f);
    const float safe_padding = std::max(padding, 1.0f);
    const float safe_aspect = std::max(aspect_ratio, 0.001f);
    const float half_vertical_fov =
        Clamp(vertical_fov_radians * 0.5f, 0.01f, HalfPi<float>() - 0.01f);
    const float half_horizontal_fov =
        std::atan(std::tan(half_vertical_fov) * safe_aspect);
    const float half_fov =
        std::max(0.01f, std::min(half_vertical_fov, half_horizontal_fov));
    return std::max(0.25f, safe_radius * safe_padding / std::sin(half_fov));
}

bool IntersectEditorRayBounds(
    const EditorRay& ray,
    const Mat4& world_from_local,
    const EditorLocalBounds& bounds,
    float* world_distance) {
    if (!world_distance || Length(ray.direction) <= kRayEpsilon) {
        return false;
    }
    if (Length(Vec3(world_from_local[0])) <= kRayEpsilon ||
        Length(Vec3(world_from_local[1])) <= kRayEpsilon ||
        Length(Vec3(world_from_local[2])) <= kRayEpsilon) {
        return false;
    }

    const Mat4 local_from_world = Inverse(world_from_local);
    const Vec3 local_origin =
        Vec3(local_from_world * Vec4(ray.origin, 1.0f));
    Vec3 local_direction =
        Vec3(local_from_world * Vec4(Normalize(ray.direction), 0.0f));
    if (Length(local_direction) <= kRayEpsilon) {
        return false;
    }
    local_direction = Normalize(local_direction);

    float t_min = 0.0f;
    float t_max = std::numeric_limits<float>::max();
    for (int axis = 0; axis < 3; ++axis) {
        const float origin = AxisValue(local_origin, axis);
        const float direction = AxisValue(local_direction, axis);
        const float min_value = AxisValue(bounds.min, axis);
        const float max_value = AxisValue(bounds.max, axis);

        if (std::abs(direction) <= kRayEpsilon) {
            if (origin < min_value || origin > max_value) {
                return false;
            }
            continue;
        }

        float t1 = (min_value - origin) / direction;
        float t2 = (max_value - origin) / direction;
        if (t1 > t2) {
            std::swap(t1, t2);
        }
        t_min = std::max(t_min, t1);
        t_max = std::min(t_max, t2);
        if (t_min > t_max) {
            return false;
        }
    }

    const Vec3 local_hit = local_origin + local_direction * t_min;
    const Vec3 world_hit =
        Vec3(world_from_local * Vec4(local_hit, 1.0f));
    *world_distance = Length(world_hit - ray.origin);
    return true;
}

}  // namespace leisure::editor
