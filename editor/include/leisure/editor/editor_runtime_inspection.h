#pragma once

#include <cstdint>

#include <leisure/math/math.h>
#include <leisure/physics/physics_types.h>

namespace leisure {
class PhysicsWorld;
class SceneNode;
}  // namespace leisure

namespace leisure::editor {

enum class EditorRuntimeCameraProjection {
    Perspective,
    Orthographic,
};

enum class EditorRuntimeLightType {
    None,
    Ambient,
    Directional,
    Point,
    Spot,
    Area,
};

struct EditorRuntimeTransformSnapshot {
    Vec3 local_position = Vec3(0.0f);
    Vec3 local_rotation = Vec3(0.0f);
    Vec3 local_scale = Vec3(1.0f);
    Vec3 world_position = Vec3(0.0f);
    Vec3 world_rotation = Vec3(0.0f);
    Vec3 world_scale = Vec3(1.0f);
};

struct EditorRuntimeMeshRendererSnapshot {
    bool present = false;
    uint32_t renderer_count = 0;
    uint32_t submesh_slot_count = 0;
    uint32_t visible_submesh_count = 0;
    uint32_t renderable_submesh_count = 0;
    uint32_t material_count = 0;
    uint32_t material_value_count = 0;
    uint32_t material_texture_count = 0;
    uint32_t instance_count = 0;
};

struct EditorRuntimeCameraSnapshot {
    bool present = false;
    EditorRuntimeCameraProjection projection =
        EditorRuntimeCameraProjection::Perspective;
    float fov = 0.0f;
    float ortho_size = 0.0f;
    float aspect_ratio = 1.0f;
    float near_plane = 0.0f;
    float far_plane = 0.0f;
    uint32_t layer_mask = 0;
    bool auto_aspect_ratio = false;
};

struct EditorRuntimeLightSnapshot {
    bool present = false;
    EditorRuntimeLightType type = EditorRuntimeLightType::None;
    Vec3 color = Vec3(1.0f);
    float intensity = 0.0f;
    Vec3 position = Vec3(0.0f);
    Vec3 direction = Vec3(0.0f, -1.0f, 0.0f);
    float range = 0.0f;
    bool uses_node_transform = false;
    bool casts_shadow = false;
};

struct EditorRuntimePhysicsBodySnapshot {
    bool present = false;
    bool valid = false;
    PhysicsBodyHandle handle = kInvalidPhysicsBody;
    Vec3 position = Vec3(0.0f);
    Vec3 rotation = Vec3(0.0f);
    Vec3 linear_velocity = Vec3(0.0f);
};

struct EditorRuntimeComponentSnapshot {
    EditorRuntimeMeshRendererSnapshot mesh;
    EditorRuntimeCameraSnapshot camera;
    EditorRuntimeLightSnapshot light;
};

bool CaptureEditorRuntimeTransform(
    SceneNode* node, EditorRuntimeTransformSnapshot* snapshot);
bool CaptureEditorRuntimeComponents(
    SceneNode* node, EditorRuntimeComponentSnapshot* snapshot);
bool CaptureEditorRuntimePhysicsBody(
    PhysicsWorld* world, PhysicsBodyHandle body,
    EditorRuntimePhysicsBodySnapshot* snapshot);

}  // namespace leisure::editor
