#include <leisure/editor/editor_runtime_inspection.h>

#include <memory>

#include <leisure/core/camera.h>
#include <leisure/core/transform.h>
#include <leisure/physics/physics_world.h>
#include <leisure/render/handles.h>
#include <leisure/scene/camera_component.h>
#include <leisure/scene/light_component.h>
#include <leisure/scene/mesh_renderer.h>
#include <leisure/scene/node.h>

namespace leisure::editor {
namespace {

Vec3 NormalizeMatrixAxis(const Vec3& axis, const Vec3& fallback) {
    const float length = Length(axis);
    if (length <= 0.000001f) {
        return fallback;
    }
    return axis / length;
}

Vec3 ExtractEulerRotation(const Mat4& matrix) {
    Mat3 rotation(1.0f);
    rotation[0] = NormalizeMatrixAxis(Vec3(matrix[0]), Vec3(1.0f, 0.0f, 0.0f));
    rotation[1] = NormalizeMatrixAxis(Vec3(matrix[1]), Vec3(0.0f, 1.0f, 0.0f));
    rotation[2] = NormalizeMatrixAxis(Vec3(matrix[2]), Vec3(0.0f, 0.0f, 1.0f));
    return EulerAngles(QuatCast(rotation));
}

EditorRuntimeLightType ToEditorRuntimeLightType(LightComponentType type) {
    switch (type) {
    case LightComponentType::Ambient:
        return EditorRuntimeLightType::Ambient;
    case LightComponentType::Directional:
        return EditorRuntimeLightType::Directional;
    case LightComponentType::Point:
        return EditorRuntimeLightType::Point;
    case LightComponentType::Spot:
        return EditorRuntimeLightType::Spot;
    case LightComponentType::Area:
        return EditorRuntimeLightType::Area;
    }
    return EditorRuntimeLightType::None;
}

Vec3 RuntimeForward(const Transform& transform) {
    return Normalize(transform.GetWorldRotation() * Vec3(0.0f, 0.0f, -1.0f));
}

void AccumulateRuntimeMeshRendererSnapshot(
    const SceneNode* node, EditorRuntimeMeshRendererSnapshot* snapshot) {
    if (!node || !snapshot) {
        return;
    }

    const MeshRenderer* renderer = node->GetMeshRenderer();
    if (renderer) {
        snapshot->present = true;
        ++snapshot->renderer_count;
        for (size_t slot_index = 0;
             slot_index < renderer->GetSubmeshCount(); ++slot_index) {
            const MeshRenderer::SubmeshSlot* slot =
                renderer->GetSubmeshSlot(slot_index);
            if (!slot) {
                continue;
            }

            ++snapshot->submesh_slot_count;
            if (slot->visible) {
                ++snapshot->visible_submesh_count;
                snapshot->instance_count += slot->instance_count;
            }
            const DrawCall draw = renderer->CreateDrawCall(
                node->GetTransform(), node->GetLayerMask(), false,
                slot_index);
            if (slot->visible && draw.mesh != INVALID_MESH &&
                draw.pipeline != INVALID_PIPELINE) {
                ++snapshot->renderable_submesh_count;
            }

            if (const Material* material =
                    renderer->GetSubmeshMaterial(slot_index)) {
                ++snapshot->material_count;
                snapshot->material_value_count += static_cast<uint32_t>(
                    material->GetParameters().GetValues().size());
                snapshot->material_texture_count += static_cast<uint32_t>(
                    material->GetParameters().GetTextures().size());
            }
            snapshot->material_value_count += static_cast<uint32_t>(
                slot->material_parameters.GetValues().size());
            snapshot->material_texture_count += static_cast<uint32_t>(
                slot->material_parameters.GetTextures().size());
        }
    }

    node->ForEachChild(
        [snapshot](const SceneNode& child) {
            AccumulateRuntimeMeshRendererSnapshot(&child, snapshot);
        });
}

void CaptureRuntimeCameraSnapshot(
    const CameraComponent& camera,
    EditorRuntimeCameraSnapshot* snapshot) {
    if (!snapshot) {
        return;
    }

    const Camera::Config& config = camera.GetConfig();
    snapshot->present = true;
    snapshot->projection =
        config.type == CameraType::Orthographic ?
            EditorRuntimeCameraProjection::Orthographic :
            EditorRuntimeCameraProjection::Perspective;
    snapshot->fov = config.fov;
    snapshot->ortho_size = config.ortho_size;
    snapshot->aspect_ratio = config.aspect_ratio;
    snapshot->near_plane = config.near_plane;
    snapshot->far_plane = config.far_plane;
    snapshot->layer_mask = config.layer_mask;
    snapshot->auto_aspect_ratio = camera.IsAutoAspectRatioEnabled();
}

void CaptureRuntimeLightSnapshot(
    const LightComponent& light, const Transform& transform,
    EditorRuntimeLightSnapshot* snapshot) {
    if (!snapshot) {
        return;
    }

    snapshot->present = true;
    snapshot->type = ToEditorRuntimeLightType(light.GetType());
    snapshot->uses_node_transform = light.UsesNodeTransform();

    switch (light.GetType()) {
    case LightComponentType::Ambient:
        snapshot->color = light.Ambient().color;
        snapshot->intensity = light.Ambient().intensity;
        break;
    case LightComponentType::Directional:
        snapshot->color = light.Directional().color;
        snapshot->intensity = light.Directional().intensity;
        snapshot->direction = light.UsesNodeTransform() ?
            RuntimeForward(transform) : light.Directional().direction;
        break;
    case LightComponentType::Point:
        snapshot->color = light.Point().color;
        snapshot->intensity = light.Point().intensity;
        snapshot->position = light.UsesNodeTransform() ?
            transform.GetWorldPosition() : light.Point().position;
        snapshot->range = light.Point().range;
        snapshot->casts_shadow = light.Point().casts_shadow;
        break;
    case LightComponentType::Spot:
        snapshot->color = light.Spot().color;
        snapshot->intensity = light.Spot().intensity;
        snapshot->position = light.UsesNodeTransform() ?
            transform.GetWorldPosition() : light.Spot().position;
        snapshot->direction = light.UsesNodeTransform() ?
            RuntimeForward(transform) : light.Spot().direction;
        snapshot->range = light.Spot().range;
        snapshot->casts_shadow = light.Spot().casts_shadow;
        break;
    case LightComponentType::Area:
        snapshot->color = light.Area().color;
        snapshot->intensity = light.Area().intensity;
        snapshot->position = light.UsesNodeTransform() ?
            transform.GetWorldPosition() : light.Area().position;
        snapshot->direction = light.UsesNodeTransform() ?
            RuntimeForward(transform) : light.Area().direction;
        snapshot->range = light.Area().range;
        snapshot->casts_shadow = light.Area().casts_shadow;
        break;
    }
}

}  // namespace

bool CaptureEditorRuntimeTransform(
    SceneNode* node, EditorRuntimeTransformSnapshot* snapshot) {
    if (!node || !snapshot) {
        return false;
    }

    Transform& transform = node->GetTransform();
    transform.Update();

    snapshot->local_position = transform.GetLocalPosition();
    snapshot->local_rotation = transform.GetLocalRotation();
    snapshot->local_scale = transform.GetLocalScale();
    snapshot->world_position = transform.GetWorldPosition();
    snapshot->world_rotation = ExtractEulerRotation(transform.GetWorldMatrix());
    snapshot->world_scale = transform.GetWorldScale();
    return true;
}

bool CaptureEditorRuntimeComponents(
    SceneNode* node, EditorRuntimeComponentSnapshot* snapshot) {
    if (!node || !snapshot) {
        return false;
    }

    *snapshot = {};
    node->GetTransform().Update();

    AccumulateRuntimeMeshRendererSnapshot(node, &snapshot->mesh);

    if (const CameraComponent* camera =
            node->GetComponent<CameraComponent>()) {
        CaptureRuntimeCameraSnapshot(*camera, &snapshot->camera);
    }

    if (const LightComponent* light = node->GetComponent<LightComponent>()) {
        CaptureRuntimeLightSnapshot(
            *light, node->GetTransform(), &snapshot->light);
    }

    return true;
}

bool CaptureEditorRuntimePhysicsBody(
    PhysicsWorld* world, PhysicsBodyHandle body,
    EditorRuntimePhysicsBodySnapshot* snapshot) {
    if (!world || body == kInvalidPhysicsBody || !snapshot) {
        return false;
    }

    *snapshot = {};
    snapshot->present = true;
    snapshot->handle = body;
    snapshot->valid = world->IsBodyValid(body);
    if (!snapshot->valid) {
        return true;
    }

    const PhysicsTransform transform = world->GetBodyTransform(body);
    snapshot->position = transform.position;
    snapshot->rotation = EulerAngles(transform.rotation);
    snapshot->linear_velocity = world->GetLinearVelocity(body);
    return true;
}

}  // namespace leisure::editor
